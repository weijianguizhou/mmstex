#include "build/BuildService.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTextCodec>

namespace mmstex {
namespace {

constexpr int kCapturedLogLimit = 2 * 1024 * 1024;
constexpr int kPendingFlushLimit = 64 * 1024;
constexpr int kMaxMirrorDepth = 16;

QString decodeOutput(const QByteArray &bytes)
{
    if (bytes.isEmpty())
        return {};
    QTextCodec *utf8 = QTextCodec::codecForName("UTF-8");
    if (!utf8)
        return QString::fromLocal8Bit(bytes);

    QTextCodec::ConverterState state;
    const QString decoded = utf8->toUnicode(bytes.constData(), bytes.size(), &state);
    if (state.invalidChars == 0)
        return decoded;
    return QTextCodec::codecForLocale()->toUnicode(bytes);
}

bool isSupportedEngine(const QString &engine)
{
    return engine == QLatin1String("xelatex")
        || engine == QLatin1String("lualatex")
        || engine == QLatin1String("pdflatex");
}

// \include{chapters/ch1} writes chapters/ch1.aux relative to the output
// directory, so mirror every non-hidden source subdirectory into it.
void mirrorDirectories(const QDir &sourceRoot,
                       const QString &relativePath,
                       const QDir &outputRoot,
                       int depth)
{
    if (depth > kMaxMirrorDepth)
        return;
    const QDir current(sourceRoot.filePath(relativePath));
    const QFileInfoList entries = current.entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    for (const QFileInfo &entry : entries) {
        if (entry.fileName().startsWith(QLatin1Char('.')))
            continue;
        const QString relative = relativePath.isEmpty()
                                     ? entry.fileName()
                                     : relativePath + QLatin1Char('/') + entry.fileName();
        QDir().mkpath(outputRoot.filePath(relative));
        mirrorDirectories(sourceRoot, relative, outputRoot, depth + 1);
    }
}

QString prependSearchPath(const QString &variable, const QString &directory)
{
    const QString existing = QProcessEnvironment::systemEnvironment().value(variable);
    if (existing.isEmpty())
        return directory + QLatin1Char(';');
    return directory + QLatin1Char(';') + existing;
}

} // namespace

QString BuildService::phaseName() const
{
    switch (m_phase) {
    case Phase::Bibtex:
        return QStringLiteral("bibtex");
    case Phase::Biber:
        return QStringLiteral("biber");
    case Phase::Makeindex:
        return QStringLiteral("makeindex");
    case Phase::EnginePass:
        return QStringLiteral("TeX");
    case Phase::Idle:
        break;
    }
    return QStringLiteral("TeX");
}

BuildService::BuildService(QObject *parent)
    : QObject(parent)
    , m_process(new QProcess(this))
{
    qRegisterMetaType<mmstex::Issue>("mmstex::Issue");
    qRegisterMetaType<mmstex::BuildResult>("mmstex::BuildResult");

    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::started, this, &BuildService::onProcessStarted);
    connect(m_process, &QProcess::readyReadStandardOutput,
            this, &BuildService::readAvailableOutput);
    connect(m_process,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
                onProcessFinished(exitCode, static_cast<int>(status));
            });
    connect(m_process, &QProcess::errorOccurred,
            this, [this](QProcess::ProcessError error) {
                onProcessError(static_cast<int>(error));
            });
}

BuildService::~BuildService()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->disconnect(this);
        cancel();
        m_process->waitForFinished(2000);
    }
    cleanupJob();
}

bool BuildService::isRunning() const
{
    return m_running;
}

QString BuildService::lastError() const
{
    return m_lastError;
}

bool BuildService::start(const BuildRequest &request)
{
    if (m_running) {
        m_lastError = tr("已有一个编译任务正在进行。");
        return false;
    }

    if (!isSupportedEngine(request.engine)) {
        m_lastError = tr("不支持的 TeX 引擎：%1").arg(request.engine);
        return false;
    }

    const QFileInfo rootInfo(request.rootFile);
    if (!rootInfo.exists() || !rootInfo.isFile()) {
        m_lastError = tr("找不到要编译的源文件：%1").arg(request.rootFile);
        return false;
    }

    const QString program = QStandardPaths::findExecutable(request.engine);
    if (program.isEmpty()) {
        m_lastError = tr("找不到 TeX 引擎 %1，请确认 TeX 发行版已加入 PATH。")
                          .arg(request.engine);
        return false;
    }

    const QString baseDirectory = rootInfo.absolutePath();
    const QString outputDirectory =
        QDir(baseDirectory).absoluteFilePath(QStringLiteral(".mmstex/build"));
    if (!QDir().mkpath(outputDirectory)) {
        m_lastError = tr("无法创建编译输出目录：%1").arg(outputDirectory);
        return false;
    }
    mirrorDirectories(QDir(baseDirectory), QString(), QDir(outputDirectory), 0);

    const QString rootFile = rootInfo.absoluteFilePath();
    const QString outputStem = rootInfo.completeBaseName();

    QStringList arguments;
    arguments << QStringLiteral("-synctex=1")
              << QStringLiteral("-interaction=nonstopmode")
              << QStringLiteral("-file-line-error")
              << QStringLiteral("-halt-on-error")
              << QStringLiteral("-output-directory=%1")
                     .arg(QDir::toNativeSeparators(outputDirectory));
    if (request.engine == QLatin1String("lualatex"))
        arguments << QStringLiteral("--no-shell-escape");
    else
        arguments << QStringLiteral("-no-shell-escape");
    arguments << rootInfo.fileName();

    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    // Keep diagnostic lines unwrapped so file:line parsing stays reliable.
    environment.insert(QStringLiteral("max_print_line"), QStringLiteral("1000"));
    environment.insert(QStringLiteral("error_line"), QStringLiteral("254"));
    environment.insert(QStringLiteral("half_error_line"), QStringLiteral("238"));

    cleanupJob();
    m_output.clear();
    m_pendingOutput.clear();
    m_captureTruncated = false;
    m_cancelRequested = false;
    m_lastError.clear();
    m_rootFile = rootFile;
    m_baseDirectory = baseDirectory;
    m_outputDirectory = outputDirectory;
    m_outputStem = outputStem;
    m_pdfFile = QDir(outputDirectory).absoluteFilePath(outputStem + QStringLiteral(".pdf"));
    m_engineProgram = program;
    m_engineArguments = arguments;
    m_engineEnvironment = environment;
    m_phase = Phase::Idle;
    m_pass = 0;
    m_maxPasses = qBound(1, request.maxPasses, 10);
    m_bibDone = false;
    m_indexDone = false;
    m_forceRerun = false;
    m_lastEngineOk = false;
    m_lastEngineExit = -1;
    m_timer.start();

    m_running = true;
    startEnginePass();
    return true;
}

void BuildService::cancel()
{
    if (!m_running)
        return;
    m_cancelRequested = true;
    terminateCurrentProcessTree();
}

void BuildService::startEnginePass()
{
    ++m_pass;
    if (m_pass > 1)
        appendNotice(tr("\n── 第 %1 遍编译 ──\n").arg(m_pass));
    m_phase = Phase::EnginePass;
    launchProcess(m_engineProgram, m_engineArguments, m_baseDirectory, m_engineEnvironment);
}

void BuildService::advanceAfterEnginePass()
{
    const bool rerunNeeded = engineLogNeedsRerun(engineLogText());

    if (!m_bibDone) {
        const QString bcf = QDir(m_outputDirectory).absoluteFilePath(
            m_outputStem + QStringLiteral(".bcf"));
        if (QFileInfo::exists(bcf)) {
            m_bibDone = true;
            m_forceRerun = true;
            startBiber();
            return;
        }
        if (auxRequestsBibtex()) {
            m_bibDone = true;
            m_forceRerun = true;
            startBibtex();
            return;
        }
    }

    if (!m_indexDone) {
        const QString idx = QDir(m_outputDirectory).absoluteFilePath(
            m_outputStem + QStringLiteral(".idx"));
        const QFileInfo idxInfo(idx);
        if (idxInfo.exists() && idxInfo.size() > 0) {
            m_indexDone = true;
            m_forceRerun = true;
            startMakeindex();
            return;
        }
    }

    if ((rerunNeeded || m_forceRerun) && m_pass < m_maxPasses) {
        m_forceRerun = false;
        startEnginePass();
        return;
    }
    finishSuccessfulChain();
}

void BuildService::advanceAfterAuxTool()
{
    if (!m_indexDone) {
        const QString idx = QDir(m_outputDirectory).absoluteFilePath(
            m_outputStem + QStringLiteral(".idx"));
        const QFileInfo idxInfo(idx);
        if (idxInfo.exists() && idxInfo.size() > 0) {
            m_indexDone = true;
            m_forceRerun = true;
            startMakeindex();
            return;
        }
    }
    if (m_pass < m_maxPasses) {
        m_forceRerun = false;
        startEnginePass();
        return;
    }
    finishSuccessfulChain();
}

void BuildService::startBibtex()
{
    const QString program = QStandardPaths::findExecutable(QStringLiteral("bibtex"));
    if (program.isEmpty()) {
        appendNotice(tr("\n[MMSTex] 未找到 bibtex，跳过参考文献处理。\n"));
        advanceAfterAuxTool();
        return;
    }
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("BIBINPUTS"),
                       prependSearchPath(QStringLiteral("BIBINPUTS"), m_baseDirectory));
    environment.insert(QStringLiteral("BSTINPUTS"),
                       prependSearchPath(QStringLiteral("BSTINPUTS"), m_baseDirectory));
    m_phase = Phase::Bibtex;
    appendNotice(tr("\n── bibtex（参考文献）──\n"));
    launchProcess(program, {m_outputStem}, m_outputDirectory, environment);
}

void BuildService::startBiber()
{
    const QString program = QStandardPaths::findExecutable(QStringLiteral("biber"));
    if (program.isEmpty()) {
        appendNotice(tr("\n[MMSTex] 未找到 biber，跳过参考文献处理。\n"));
        advanceAfterAuxTool();
        return;
    }
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("BIBINPUTS"),
                       prependSearchPath(QStringLiteral("BIBINPUTS"), m_baseDirectory));
    m_phase = Phase::Biber;
    appendNotice(tr("\n── biber（参考文献）──\n"));
    launchProcess(program,
                  {QStringLiteral("--input-directory"), m_baseDirectory, m_outputStem},
                  m_outputDirectory, environment);
}

void BuildService::startMakeindex()
{
    const QString program = QStandardPaths::findExecutable(QStringLiteral("makeindex"));
    if (program.isEmpty()) {
        appendNotice(tr("\n[MMSTex] 未找到 makeindex，跳过索引处理。\n"));
        advanceAfterAuxTool();
        return;
    }
    m_phase = Phase::Makeindex;
    appendNotice(tr("\n── makeindex（索引）──\n"));
    launchProcess(program, {m_outputStem + QStringLiteral(".idx")},
                  m_outputDirectory, QProcessEnvironment::systemEnvironment());
}

void BuildService::launchProcess(const QString &program,
                                 const QStringList &arguments,
                                 const QString &workingDirectory,
                                 const QProcessEnvironment &environment)
{
    cleanupJob();
    createJob();
    m_processInJob = false;
    m_process->setWorkingDirectory(workingDirectory);
    m_process->setProcessEnvironment(environment);
    m_process->setProgram(program);
    m_process->setArguments(arguments);
    m_process->start();
}

void BuildService::finishSuccessfulChain()
{
    if (!QFileInfo::exists(m_pdfFile)) {
        finishBuild(false, m_lastEngineExit,
                    tr("引擎已退出，但没有生成 PDF：%1")
                        .arg(QDir::toNativeSeparators(m_pdfFile)));
        return;
    }
    finishBuild(true, m_lastEngineExit, QString());
}

void BuildService::finishBuild(bool success, int exitCode, const QString &errorMessage)
{
    BuildResult result;
    result.canceled = m_cancelRequested;
    result.exitCode = exitCode;
    result.elapsedMs = m_timer.elapsed();
    result.passes = m_pass;
    result.rootFile = m_rootFile;
    result.log = decodeOutput(m_output);
    if (m_captureTruncated) {
        result.log += tr("\n[日志超过 2 MiB，界面只保留开头部分；完整日志见 .mmstex/build 下的 .log 文件]\n");
    }
    result.issues = LogParser::parse(result.log, m_baseDirectory, m_rootFile);

    bool hasErrors = false;
    for (const Issue &issue : result.issues) {
        if (issue.severity == IssueSeverity::Error) {
            hasErrors = true;
            break;
        }
    }

    if (result.canceled) {
        result.success = false;
        result.errorMessage = errorMessage;
    } else if (!success) {
        result.success = false;
        result.errorMessage = errorMessage;
    } else if (hasErrors) {
        result.success = false;
        result.errorMessage = tr("编译日志中发现错误。");
    } else {
        result.success = true;
        result.pdfFile = QDir::cleanPath(m_pdfFile);
    }

    m_running = false;
    m_phase = Phase::Idle;
    m_cancelRequested = false;
    emit finished(result);
}

void BuildService::appendNotice(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    appendCaptured(bytes);
    emit outputReady(text);
}

void BuildService::appendCaptured(const QByteArray &bytes)
{
    if (m_output.size() < kCapturedLogLimit) {
        const int keep = qMin(bytes.size(), kCapturedLogLimit - m_output.size());
        m_output.append(bytes.constData(), keep);
        if (keep < bytes.size())
            m_captureTruncated = true;
    }
}

void BuildService::flushPendingOutput()
{
    if (m_pendingOutput.isEmpty())
        return;
    const QByteArray remaining = m_pendingOutput;
    m_pendingOutput.clear();
    emit outputReady(decodeOutput(remaining));
}

QString BuildService::engineLogText() const
{
    QFile file(QDir(m_outputDirectory).absoluteFilePath(m_outputStem + QStringLiteral(".log")));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return decodeOutput(file.readAll());
}

bool BuildService::engineLogNeedsRerun(const QString &logText) const
{
    if (logText.isEmpty())
        return false;
    const QString lower = logText.toLower();
    static const QStringList patterns = {
        QStringLiteral("rerun to get cross-references right"),
        QStringLiteral("label(s) may have changed"),
        QStringLiteral("rerun latex"),
        QStringLiteral("please rerun latex"),
        QStringLiteral("rerunfilecheck warning")
    };
    for (const QString &pattern : patterns) {
        if (lower.contains(pattern))
            return true;
    }
    return false;
}

bool BuildService::auxRequestsBibtex() const
{
    QFile file(QDir(m_outputDirectory).absoluteFilePath(m_outputStem + QStringLiteral(".aux")));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    return file.readAll().contains("\\bibdata");
}

void BuildService::onProcessStarted()
{
#ifdef Q_OS_WIN
    HANDLE process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE
                                     | PROCESS_QUERY_LIMITED_INFORMATION,
                                 FALSE,
                                 static_cast<DWORD>(m_process->processId()));
    if (process) {
        if (m_jobHandle
            && AssignProcessToJobObject(static_cast<HANDLE>(m_jobHandle), process)) {
            m_processInJob = true;
        }
        CloseHandle(process);
    }
#endif
    if (m_cancelRequested)
        terminateCurrentProcessTree();
}

void BuildService::readAvailableOutput()
{
    const QByteArray chunk = m_process->readAllStandardOutput();
    if (chunk.isEmpty())
        return;

    appendCaptured(chunk);
    m_pendingOutput.append(chunk);

    // Decode only complete lines so a multi-byte character split across two
    // readyRead chunks is never decoded as an invalid partial sequence.
    const int newline = m_pendingOutput.lastIndexOf('\n');
    if (newline >= 0) {
        const QByteArray complete = m_pendingOutput.left(newline + 1);
        m_pendingOutput.remove(0, newline + 1);
        emit outputReady(decodeOutput(complete));
    } else if (m_pendingOutput.size() >= kPendingFlushLimit) {
        const QByteArray complete = m_pendingOutput;
        m_pendingOutput.clear();
        emit outputReady(decodeOutput(complete));
    }
}

void BuildService::onProcessFinished(int exitCode, int exitStatus)
{
    if (!m_running)
        return;

    readAvailableOutput();
    flushPendingOutput();
    const bool canceled = m_cancelRequested;
    cleanupJob();
    if (canceled) {
        finishBuild(false, exitCode, tr("编译已取消。"));
        return;
    }

    const bool normal = exitStatus == static_cast<int>(QProcess::NormalExit) && exitCode == 0;
    if (m_phase == Phase::EnginePass) {
        m_lastEngineExit = exitCode;
        m_lastEngineOk = normal;
        if (!normal) {
            const QString message = exitStatus != static_cast<int>(QProcess::NormalExit)
                                        ? tr("TeX 引擎异常退出（退出码 %1）。").arg(exitCode)
                                        : tr("编译失败（退出码 %1）。").arg(exitCode);
            finishBuild(false, exitCode, message);
            return;
        }
        advanceAfterEnginePass();
        return;
    }

    if (!normal) {
        appendNotice(tr("\n[MMSTex] %1 退出码 %2，继续后续步骤。\n")
                         .arg(phaseName())
                         .arg(exitCode));
    }
    advanceAfterAuxTool();
}

void BuildService::onProcessError(int error)
{
    if (!m_running || error != static_cast<int>(QProcess::FailedToStart))
        return;

    cleanupJob();
    if (m_phase == Phase::EnginePass) {
        finishBuild(false, -1, tr("无法启动 TeX 引擎：%1").arg(m_process->errorString()));
        return;
    }
    appendNotice(tr("\n[MMSTex] 无法启动 %1：%2，跳过该步骤。\n")
                     .arg(phaseName(), m_process->errorString()));
    advanceAfterAuxTool();
}

void BuildService::createJob()
{
#ifdef Q_OS_WIN
    m_jobHandle = CreateJobObjectW(nullptr, nullptr);
    if (m_jobHandle) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(static_cast<HANDLE>(m_jobHandle),
                                     JobObjectExtendedLimitInformation,
                                     &limits,
                                     sizeof(limits))) {
            CloseHandle(static_cast<HANDLE>(m_jobHandle));
            m_jobHandle = nullptr;
        }
    }
#endif
}

void BuildService::cleanupJob()
{
#ifdef Q_OS_WIN
    if (m_jobHandle) {
        // KILL_ON_JOB_CLOSE also reaps helper processes left by the engine.
        CloseHandle(static_cast<HANDLE>(m_jobHandle));
        m_jobHandle = nullptr;
    }
#endif
    m_processInJob = false;
}

void BuildService::terminateCurrentProcessTree()
{
#ifdef Q_OS_WIN
    if (m_processInJob && m_jobHandle) {
        if (TerminateJobObject(static_cast<HANDLE>(m_jobHandle), 1))
            return;
    }
    const qint64 pid = m_process->processId();
    if (pid > 0) {
        QProcess::startDetached(QStringLiteral("taskkill"),
                                {QStringLiteral("/T"), QStringLiteral("/F"),
                                 QStringLiteral("/PID"), QString::number(pid)});
    }
#endif
    m_process->kill();
}

} // namespace mmstex
