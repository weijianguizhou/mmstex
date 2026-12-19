#include "preview/SyncTex.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QStandardPaths>
#include <QTextCodec>

#include <cmath>

namespace mmstex::synctex {

namespace {

constexpr int kCliTimeoutMs = 5000;

QString decodeCliBytes(const QByteArray &bytes)
{
    QTextCodec *utf8 = QTextCodec::codecForName("UTF-8");
    QTextCodec::ConverterState state;
    const QString decoded = utf8->toUnicode(bytes.constData(), bytes.size(), &state);
    if (state.invalidChars == 0)
        return decoded;
    // On Windows synctex.exe echoes paths in the system ANSI code page.
    return QString::fromLocal8Bit(bytes);
}

bool runCli(const QString &program, const QStringList &arguments, const QString &workDir,
            QString *output, QString *error, int timeoutMs = kCliTimeoutMs)
{
    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    process.setWorkingDirectory(workDir);
    process.start();
    if (!process.waitForStarted(2000)) {
        if (error)
            *error = QStringLiteral("无法启动 synctex.exe：%1").arg(process.errorString());
        return false;
    }
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(500);
        if (error)
            *error = QStringLiteral("synctex.exe 执行超时");
        return false;
    }
    const QByteArray stdoutBytes = process.readAllStandardOutput();
    const QByteArray stderrBytes = process.readAllStandardError();
    const QString decodedStdout = decodeCliBytes(stdoutBytes);
    const QString text = decodedStdout.trimmed();
    const QString errText = decodeCliBytes(stderrBytes).trimmed();
    if (output)
        *output = decodedStdout;
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        QString message = errText.isEmpty() ? text : errText;
        if (message.isEmpty())
            message = QStringLiteral("synctex.exe 退出代码 %1").arg(process.exitCode());
        if (error)
            *error = message;
        return false;
    }
    if (text.contains(QLatin1String("SyncTeX ERROR"), Qt::CaseInsensitive)) {
        if (error)
            *error = text;
        return false;
    }
    return true;
}

bool samePath(const QString &a, const QString &b)
{
    const QString cleanA = QDir::cleanPath(QDir::fromNativeSeparators(a));
    const QString cleanB = QDir::cleanPath(QDir::fromNativeSeparators(b));
#ifdef Q_OS_WIN
    return QString::compare(cleanA, cleanB, Qt::CaseInsensitive) == 0;
#else
    return cleanA == cleanB;
#endif
}

bool relativeWithinBase(const QString &baseDir, const QString &absoluteFile, QString *relative,
                        QString *error)
{
    const QString cleanBase = QDir::cleanPath(baseDir);
    const QString cleanFile = QDir::cleanPath(absoluteFile);
    const QString rel = QDir(cleanBase).relativeFilePath(cleanFile);
    if (QDir::isAbsolutePath(rel)) {
        if (error) {
            *error = QStringLiteral("文件不在项目目录内：%1")
                         .arg(QDir::toNativeSeparators(cleanFile));
        }
        return false;
    }
    if (relative)
        *relative = QDir::fromNativeSeparators(rel);
    return true;
}

} // namespace

bool ViewBox::isUsable() const
{
    return page >= 1 && std::isfinite(x) && std::isfinite(y) && std::isfinite(h)
           && std::isfinite(v) && std::isfinite(width) && std::isfinite(height)
           && width > 0.0 && height > 0.0;
}

bool ViewBox::sameGeometryAs(const ViewBox &other) const
{
    return geometryKey() == other.geometryKey();
}

QString ViewBox::geometryKey() const
{
    return QStringLiteral("%1:%2:%3:%4:%5:%6:%7")
        .arg(page)
        .arg(x, 0, 'f', 2)
        .arg(y, 0, 'f', 2)
        .arg(h, 0, 'f', 2)
        .arg(v, 0, 'f', 2)
        .arg(width, 0, 'f', 2)
        .arg(height, 0, 'f', 2);
}

QVector<ViewBox> parseViewOutput(const QString &output)
{
    QVector<ViewBox> boxes;
    bool inBlock = false;
    bool hasRecord = false;
    ViewBox current;

    const auto flush = [&]() {
        if (hasRecord && current.page >= 1)
            boxes.append(current);
        current = ViewBox();
        hasRecord = false;
    };

    const QStringList lines = output.split(QLatin1Char('\n'));
    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        const QString trimmed = line.trimmed();
        if (trimmed == QLatin1String("SyncTeX result begin")) {
            flush();
            inBlock = true;
            continue;
        }
        if (trimmed == QLatin1String("SyncTeX result end")) {
            flush();
            inBlock = false;
            continue;
        }
        if (!inBlock)
            continue;
        const int colon = trimmed.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            continue;
        const QString key = trimmed.left(colon);
        const QString value = trimmed.mid(colon + 1);

        if (key == QLatin1String("Output")) {
            flush();
            hasRecord = true;
        } else if (key == QLatin1String("Page")) {
            if (current.page >= 1)
                flush();
            hasRecord = true;
            current.page = value.toInt();
        } else if (key == QLatin1String("x")) {
            current.x = value.toDouble();
            hasRecord = true;
        } else if (key == QLatin1String("y")) {
            current.y = value.toDouble();
            hasRecord = true;
        } else if (key == QLatin1String("h")) {
            current.h = value.toDouble();
            hasRecord = true;
        } else if (key == QLatin1String("v")) {
            current.v = value.toDouble();
            hasRecord = true;
        } else if (key == QLatin1String("W")) {
            current.width = value.toDouble();
            hasRecord = true;
        } else if (key == QLatin1String("H")) {
            current.height = value.toDouble();
            hasRecord = true;
        }
    }
    flush();
    return boxes;
}

QString normalizeInputPath(const QString &input, const QString &baseDir)
{
    if (input.isEmpty())
        return {};
    QString path = QDir::fromNativeSeparators(input.trimmed());
    if (QDir::isRelativePath(path) && !baseDir.isEmpty())
        path = QDir(baseDir).absoluteFilePath(path);
    path = QDir::cleanPath(path);
    return QDir::toNativeSeparators(path);
}

QVector<EditResult> parseEditOutputs(const QString &output, const QString &baseDir)
{
    QVector<EditResult> results;
    bool inBlock = false;
    QString input;
    int line = 0;
    int column = -1;

    const auto flush = [&]() {
        if (!input.isEmpty() && line > 0) {
            EditResult result;
            result.valid = true;
            result.input = normalizeInputPath(input, baseDir);
            result.line = line;
            result.column = column;
            results.append(result);
        }
        input.clear();
        line = 0;
        column = -1;
    };

    const QStringList lines = output.split(QLatin1Char('\n'));
    for (QString lineText : lines) {
        if (lineText.endsWith(QLatin1Char('\r')))
            lineText.chop(1);
        const QString trimmed = lineText.trimmed();
        if (trimmed == QLatin1String("SyncTeX result begin")) {
            flush();
            inBlock = true;
            continue;
        }
        if (trimmed == QLatin1String("SyncTeX result end")) {
            flush();
            inBlock = false;
            continue;
        }
        if (!inBlock)
            continue;
        const int colon = trimmed.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            continue;
        const QString key = trimmed.left(colon);
        const QString value = trimmed.mid(colon + 1);
        if (key == QLatin1String("Output")) {
            flush();
        } else if (key == QLatin1String("Input")) {
            if (!input.isEmpty())
                flush();
            input = value.trimmed();
        } else if (key == QLatin1String("Line")) {
            if (line == 0)
                line = value.toInt();
        } else if (key == QLatin1String("Column")) {
            if (column == -1)
                column = value.toInt();
        }
    }
    flush();
    return results;
}

EditResult parseEditOutput(const QString &output, const QString &baseDir)
{
    const QVector<EditResult> results = parseEditOutputs(output, baseDir);
    return results.isEmpty() ? EditResult() : results.last();
}

QString findSyncTexExecutable()
{
    return QStandardPaths::findExecutable(QStringLiteral("synctex"));
}

ForwardOutcome resolveForwardLine(
    int requestedLine,
    const std::function<QVector<ViewBox>(int)> &queryLine,
    const std::function<QVector<int>(const ViewBox &)> &actualLinesFor,
    int maxFallbackLines)
{
    ForwardOutcome outcome;
    if (requestedLine < 1) {
        outcome.error = QStringLiteral("无效的行号");
        return outcome;
    }
    if (!queryLine) {
        outcome.error = QStringLiteral("该位置没有对应的 PDF 内容");
        return outcome;
    }

    QHash<QString, QVector<int>> geometryLines;
    const auto tryLine = [&](int line) -> bool {
        const QVector<ViewBox> boxes = queryLine(line);
        for (const ViewBox &box : boxes) {
            if (!box.isUsable())
                continue;
            const QString key = box.geometryKey();
            QVector<int> actualLines;
            const auto cached = geometryLines.constFind(key);
            if (cached != geometryLines.constEnd()) {
                actualLines = cached.value();
            } else {
                actualLines = actualLinesFor ? actualLinesFor(box) : QVector<int>();
                geometryLines.insert(key, actualLines);
            }
            if (actualLines.contains(line)) {
                outcome.valid = true;
                outcome.queriedLine = line;
                outcome.hit = box;
                return true;
            }
        }
        return false;
    };

    if (tryLine(requestedLine))
        return outcome;

    const int limit = qMax(0, maxFallbackLines);
    for (int line = requestedLine - 1; line >= 1 && line >= requestedLine - limit; --line) {
        if (tryLine(line))
            return outcome;
    }
    for (int line = requestedLine + 1; line <= requestedLine + limit; ++line) {
        if (tryLine(line))
            return outcome;
    }

    outcome.error = QStringLiteral("该位置没有对应的 PDF 内容");
    return outcome;
}

ForwardOutcome forwardSearch(const ForwardRequest &request, int maxFallbackLines)
{
    ForwardOutcome outcome;
    const QString program = request.program.isEmpty() ? findSyncTexExecutable()
                                                      : request.program;
    if (program.isEmpty()) {
        outcome.error = QStringLiteral("未找到 synctex.exe，请确认 TeX 发行版已加入 PATH");
        return outcome;
    }
    if (request.baseDir.isEmpty() || !QDir(request.baseDir).exists()) {
        outcome.error = QStringLiteral("项目目录不存在");
        return outcome;
    }
    if (!QFileInfo::exists(request.pdfFile)) {
        outcome.error = QStringLiteral("找不到 PDF 文件，请先成功编译一次");
        return outcome;
    }
    if (!QFileInfo::exists(request.sourceFile)) {
        outcome.error = QStringLiteral("找不到源文件");
        return outcome;
    }

    QString pdfRel;
    QString sourceRel;
    if (!relativeWithinBase(request.baseDir, request.pdfFile, &pdfRel, &outcome.error))
        return outcome;
    if (!relativeWithinBase(request.baseDir, request.sourceFile, &sourceRel, &outcome.error))
        return outcome;

    const QFileInfo pdfInfo(request.pdfFile);
    QString syncBase = pdfInfo.absolutePath() + QLatin1Char('/') + pdfInfo.completeBaseName();
    if (!QFileInfo::exists(syncBase + QStringLiteral(".synctex.gz"))
        && !QFileInfo::exists(syncBase + QStringLiteral(".synctex"))) {
        outcome.error = QStringLiteral("未找到 SyncTeX 数据，请重新编译");
        return outcome;
    }

    QString cliError;
    const QString expectedSource = normalizeInputPath(request.sourceFile, request.baseDir);

    const std::function<QVector<ViewBox>(int)> queryLine = [&](int line) {
        if (!cliError.isEmpty())
            return QVector<ViewBox>();
        QString output;
        QString error;
        const QStringList arguments = {
            QStringLiteral("view"),
            QStringLiteral("-i"),
            QStringLiteral("%1:0:%2").arg(line).arg(sourceRel),
            QStringLiteral("-o"),
            pdfRel
        };
        if (!runCli(program, arguments, request.baseDir, &output, &error)) {
            cliError = error;
            return QVector<ViewBox>();
        }
        return parseViewOutput(output);
    };

    const std::function<QVector<int>(const ViewBox &)> actualLinesFor =
        [&](const ViewBox &box) {
            if (!cliError.isEmpty())
                return QVector<int>();
            if (box.page < 1 || !std::isfinite(box.x) || !std::isfinite(box.y))
                return QVector<int>();
            QString output;
            QString error;
            const QStringList arguments = {
                QStringLiteral("edit"),
                QStringLiteral("-o"),
                QStringLiteral("%1:%2:%3:%4")
                    .arg(box.page)
                    .arg(box.x, 0, 'f', 3)
                    .arg(box.y, 0, 'f', 3)
                    .arg(pdfRel)
            };
            if (!runCli(program, arguments, request.baseDir, &output, &error)) {
                cliError = error;
                return QVector<int>();
            }
            QVector<int> lines;
            const QVector<EditResult> edits = parseEditOutputs(output, request.baseDir);
            for (const EditResult &edit : edits) {
                if (edit.valid && samePath(edit.input, expectedSource)
                    && !lines.contains(edit.line)) {
                    lines.append(edit.line);
                }
            }
            return lines;
        };

    outcome = resolveForwardLine(request.line, queryLine, actualLinesFor, maxFallbackLines);
    if (!outcome.valid && !cliError.isEmpty())
        outcome.error = cliError;
    return outcome;
}

EditResult reverseSearch(const QString &program, const QString &baseDir,
                         const QString &pdfFile, int page, double x, double y,
                         QString *error, int timeoutMs)
{
    if (error)
        error->clear();
    EditResult empty;
    const QString executable = program.isEmpty() ? findSyncTexExecutable() : program;
    if (executable.isEmpty()) {
        if (error)
            *error = QStringLiteral("未找到 synctex.exe，请确认 TeX 发行版已加入 PATH");
        return empty;
    }
    if (page < 1 || !std::isfinite(x) || !std::isfinite(y)) {
        if (error)
            *error = QStringLiteral("无效的 PDF 位置");
        return empty;
    }
    if (baseDir.isEmpty() || !QDir(baseDir).exists()) {
        if (error)
            *error = QStringLiteral("项目目录不存在");
        return empty;
    }
    if (!QFileInfo::exists(pdfFile)) {
        if (error)
            *error = QStringLiteral("找不到 PDF 文件");
        return empty;
    }
    QString pdfRel;
    if (!relativeWithinBase(baseDir, pdfFile, &pdfRel, error))
        return empty;

    QString output;
    const QStringList arguments = {
        QStringLiteral("edit"),
        QStringLiteral("-o"),
        QStringLiteral("%1:%2:%3:%4")
            .arg(page)
            .arg(x, 0, 'f', 3)
            .arg(y, 0, 'f', 3)
            .arg(pdfRel)
    };
    if (!runCli(executable, arguments, baseDir, &output, error, timeoutMs))
        return empty;
    const EditResult result = parseEditOutput(output, baseDir);
    if (!result.valid) {
        if (error)
            *error = QStringLiteral("没有找到对应的源码位置");
        return empty;
    }
    return result;
}

} // namespace mmstex::synctex
