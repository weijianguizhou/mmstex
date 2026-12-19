#include "build/LogParser.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

namespace mmstex {
namespace {

QString normalizedPath(const QString &rawPath, const QString &baseDirectory)
{
    QString path = rawPath.trimmed();
    if (path.size() >= 2 && path.startsWith(QLatin1Char('"'))
        && path.endsWith(QLatin1Char('"'))) {
        path = path.mid(1, path.size() - 2);
    }
    if (path.isEmpty())
        return {};
    if (QDir::isAbsolutePath(path))
        return QDir::cleanPath(path);
    return QDir::cleanPath(QDir(baseDirectory).absoluteFilePath(path));
}

bool hasTexExtension(const QString &token)
{
    const QString lower = token.toLower();
    return lower.endsWith(QLatin1String(".tex")) || lower.endsWith(QLatin1String(".ltx"));
}

bool looksLikeFilePath(const QString &token)
{
    if (token.isEmpty())
        return false;
    static const QSet<QString> extensions = {
        QStringLiteral("tex"), QStringLiteral("ltx"), QStringLiteral("sty"),
        QStringLiteral("cls"), QStringLiteral("def"), QStringLiteral("clo"),
        QStringLiteral("cfg"), QStringLiteral("fd"), QStringLiteral("aux"),
        QStringLiteral("log"), QStringLiteral("toc"), QStringLiteral("out"),
        QStringLiteral("lof"), QStringLiteral("lot"), QStringLiteral("bbl"),
        QStringLiteral("blg"), QStringLiteral("idx"), QStringLiteral("ind"),
        QStringLiteral("ilg"), QStringLiteral("ldf"), QStringLiteral("map"),
        QStringLiteral("enc"), QStringLiteral("pfb"), QStringLiteral("pfa"),
        QStringLiteral("ttf"), QStringLiteral("otf"), QStringLiteral("lua"),
        QStringLiteral("dat"), QStringLiteral("bib"), QStringLiteral("bst"),
        QStringLiteral("bcf"), QStringLiteral("xml"), QStringLiteral("nav"),
        QStringLiteral("snm")
    };
    const QString suffix = QFileInfo(token).suffix().toLower();
    if (extensions.contains(suffix))
        return true;
    return suffix.size() > 0 && (token.contains(QLatin1Char('/'))
                                 || token.contains(QLatin1Char('\\')));
}

} // namespace

QVector<Issue> LogParser::parse(const QString &log,
                                const QString &baseDirectory,
                                const QString &rootFile)
{
    static const QRegularExpression fileLineError(
        QStringLiteral("^(.+?):(\\d+):\\s*(.*)$"));
    static const QRegularExpression bangError(QStringLiteral("^!\\s*(.*)$"));
    static const QRegularExpression contextLine(QStringLiteral("^l\\.(\\d+)\\s"));
    static const QRegularExpression warningStart(
        QStringLiteral("^(?:LaTeX(?: Font)? Warning:|(?:Package|Class) \\S+ Warning:|"
                       "pdfTeX warning\\b|LuaTeX warning\\b|XeTeX warning\\b)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression packageWarning(
        QStringLiteral("^(?:Package|Class)\\s+(\\S+)\\s+Warning:"));
    static const QRegularExpression continuationLine(
        QStringLiteral("^\\(([A-Za-z0-9_.+-]+)\\)\\s+(.*)$"));
    static const QRegularExpression inputLine(
        QStringLiteral("(?:on\\s+input\\s+line|at\\s+lines?)\\s+(\\d+)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression warningWord(
        QStringLiteral("\\bWarning\\b"), QRegularExpression::CaseInsensitiveOption);

    const QString base = QDir(baseDirectory.isEmpty() ? QDir::currentPath() : baseDirectory)
                             .absolutePath();
    const QString root = rootFile.isEmpty() ? QString() : normalizedPath(rootFile, base);

    QVector<Issue> issues;
    int pendingBangIssue = -1;
    int pendingWarningIssue = -1;
    QString pendingWarningPackage;

    struct ParenFrame {
        bool isTex = false;
        QString file;
    };
    QVector<ParenFrame> stack;

    const auto currentSource = [&stack, &root]() {
        for (int i = stack.size() - 1; i >= 0; --i) {
            if (stack.at(i).isTex)
                return stack.at(i).file;
        }
        return root;
    };

    const auto updateFileStack = [&stack, &base](const QString &line) {
        for (int i = 0; i < line.size(); ++i) {
            const QChar ch = line.at(i);
            if (ch == QLatin1Char('(')) {
                int j = i + 1;
                QString token;
                if (j < line.size() && line.at(j) == QLatin1Char('"')) {
                    const int endQuote = line.indexOf(QLatin1Char('"'), j + 1);
                    if (endQuote > j) {
                        token = line.mid(j + 1, endQuote - j - 1);
                        i = endQuote;
                    }
                }
                if (token.isEmpty()) {
                    int k = j;
                    while (k < line.size() && !line.at(k).isSpace()
                           && line.at(k) != QLatin1Char('(')
                           && line.at(k) != QLatin1Char(')')) {
                        ++k;
                    }
                    if (k > j) {
                        token = line.mid(j, k - j);
                        i = k - 1;
                    }
                }
                if (looksLikeFilePath(token)) {
                    const bool isTex = hasTexExtension(token);
                    stack.append({isTex, isTex ? normalizedPath(token, base) : QString()});
                } else {
                    stack.append({false, QString()});
                }
            } else if (ch == QLatin1Char(')')) {
                if (!stack.isEmpty())
                    stack.removeLast();
            }
        }
    };

    const QStringList lines = log.split(QLatin1Char('\n'));
    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        if (line.isEmpty())
            continue;

        updateFileStack(line);

        if (pendingWarningIssue >= 0) {
            const QRegularExpressionMatch continuation = continuationLine.match(line);
            if (continuation.hasMatch() && !pendingWarningPackage.isEmpty()
                && continuation.captured(1) == pendingWarningPackage) {
                Issue &issue = issues[pendingWarningIssue];
                const QString extra = continuation.captured(2).trimmed();
                if (!extra.isEmpty()) {
                    if (!issue.message.isEmpty())
                        issue.message += QLatin1Char(' ');
                    issue.message += extra;
                }
                if (issue.line == 0) {
                    const QRegularExpressionMatch input = inputLine.match(extra);
                    if (input.hasMatch())
                        issue.line = input.captured(1).toInt();
                }
                continue;
            }
            pendingWarningIssue = -1;
            pendingWarningPackage.clear();
        }

        const QRegularExpressionMatch located = fileLineError.match(line);
        if (located.hasMatch()) {
            const QString message = located.captured(3).trimmed();
            Issue issue;
            issue.severity = warningWord.match(message).hasMatch()
                                 ? IssueSeverity::Warning
                                 : IssueSeverity::Error;
            issue.file = normalizedPath(located.captured(1), base);
            issue.line = located.captured(2).toInt();
            issue.message = message;
            issues.append(issue);
            pendingBangIssue = -1;
            continue;
        }

        const QString trimmed = line.trimmed();
        if (warningStart.match(trimmed).hasMatch()) {
            Issue issue;
            issue.severity = IssueSeverity::Warning;
            issue.file = currentSource();
            const QRegularExpressionMatch input = inputLine.match(trimmed);
            if (input.hasMatch())
                issue.line = input.captured(1).toInt();
            issue.message = trimmed;
            issues.append(issue);
            pendingBangIssue = -1;
            pendingWarningIssue = issues.size() - 1;
            const QRegularExpressionMatch package = packageWarning.match(trimmed);
            pendingWarningPackage = package.hasMatch() ? package.captured(1) : QString();
            continue;
        }

        const QRegularExpressionMatch bang = bangError.match(line);
        if (bang.hasMatch()) {
            Issue issue;
            issue.severity = IssueSeverity::Error;
            issue.file = currentSource();
            issue.message = bang.captured(1).trimmed();
            issues.append(issue);
            pendingBangIssue = issues.size() - 1;
            continue;
        }

        if (pendingBangIssue >= 0) {
            const QRegularExpressionMatch context = contextLine.match(line);
            if (context.hasMatch()) {
                // TeX reports the line after "! message". Earlier context is
                // normally "l.N", but input errors can include a caret first.
                issues[pendingBangIssue].line = context.captured(1).toInt();
                pendingBangIssue = -1;
            }
        }
    }

    QVector<Issue> unique;
    QSet<QString> seen;
    unique.reserve(issues.size());
    for (const Issue &issue : issues) {
        const QString key = QString::number(static_cast<int>(issue.severity))
                            + QLatin1Char('|') + issue.file + QLatin1Char('|')
                            + QString::number(issue.line) + QLatin1Char('|')
                            + issue.message;
        if (seen.contains(key))
            continue;
        seen.insert(key);
        unique.append(issue);
    }
    return unique;
}

} // namespace mmstex
