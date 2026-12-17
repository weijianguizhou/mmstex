#include "build/BuildService.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTextCodec>

namespace mmstex {
namespace {

constexpr int kCapturedLogLimit = 2 * 1024 * 1024;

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

} // namespace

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
    m_captureTruncated = false;
    m_cancelRequested = false;
    m_lastError.clear();
    m_rootFile = rootFile;
    m_baseDirectory = baseDirectory;
    m_pdfFile = QDir(outputDirectory).absoluteFilePath(outputStem + QStringLiteral(".pdf"));
    m_timer.start();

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

    m_running = true;
    m_process->setWorkingDirectory(baseDirectory);
    m_process->setProcessEnvironment(environment);
    m_process->setProgram(program);
    m_process->setArguments(arguments);
    m_process->start();
    return true;
}

void BuildService::cancel()
{
    if (!m_running)
        return;
    m_cancelRequested = true;

#ifdef Q_OS_WIN
    if (m_processInJob && m_jobHandle) {
        if (TerminateJobObject(static_cast<HANDLE>(m_jobHandle), 1))
            return;
    }
#endif
    m_process->kill();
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
    if (m_cancelRequested) {
        if (m_processInJob && m_jobHandle)
            TerminateJobObject(static_cast<HANDLE>(m_jobHandle), 1);
        else
            m_process->kill();
    }
#endif
}

void BuildService::readAvailableOutput()
{
    const QByteArray chunk = m_process->readAllStandardOutput();
    if (chunk.isEmpty())
        return;

    if (m_output.size() < kCapturedLogLimit) {
        const int keep = qMin(chunk.size(), kCapturedLogLimit - m_output.size());
        m_output.append(chunk.constData(), keep);
        if (keep < chunk.size())
            m_captureTruncated = true;
    }
    emit outputReady(decodeOutput(chunk));
}

void BuildService::onProcessFinished(int exitCode, int exitStatus)
{
    if (!m_running)
        return;

    readAvailableOutput();
    const bool canceled = m_cancelRequested;
    cleanupJob();

    BuildResult result;
    result.canceled = canceled;
    result.exitCode = exitCode;
    result.elapsedMs = m_timer.elapsed();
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

    const bool pdfExists = QFileInfo::exists(m_pdfFile);
    if (canceled) {
        result.success = false;
        result.errorMessage = tr("编译已取消。");
    } else if (exitStatus != static_cast<int>(QProcess::NormalExit)) {
        result.success = false;
        result.errorMessage = tr("TeX 引擎异常退出（退出码 %1）。").arg(exitCode);
    } else if (exitCode != 0 || hasErrors) {
        result.success = false;
        result.errorMessage = tr("编译失败（退出码 %1）。").arg(exitCode);
    } else if (!pdfExists) {
        result.success = false;
        result.errorMessage = tr("引擎已退出，但没有生成 PDF：%1").arg(m_pdfFile);
    } else {
        result.success = true;
        result.pdfFile = QDir::cleanPath(m_pdfFile);
    }

    m_running = false;
    m_cancelRequested = false;
    emit finished(result);
}

void BuildService::onProcessError(int error)
{
    if (!m_running || error != static_cast<int>(QProcess::FailedToStart))
        return;

    cleanupJob();
    BuildResult result;
    result.canceled = m_cancelRequested;
    result.elapsedMs = m_timer.elapsed();
    result.errorMessage = tr("无法启动 TeX 引擎：%1").arg(m_process->errorString());
    m_running = false;
    m_cancelRequested = false;
    emit finished(result);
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

} // namespace mmstex

