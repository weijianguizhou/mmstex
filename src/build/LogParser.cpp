#include "build/LogParser.h"

#include <QDir>
#include <QRegularExpression>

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
        QStringLiteral("^(?:LaTeX(?: Font)? Warning:|(?:Package|Class) \\S+ Warning:)"),
        QRegularExpression::CaseInsensitiveOption);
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

    const QStringList lines = log.split(QLatin1Char('\n'));
    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        if (line.isEmpty())
            continue;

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
            issue.file = root;
            const QRegularExpressionMatch input = inputLine.match(trimmed);
            if (input.hasMatch())
                issue.line = input.captured(1).toInt();
            issue.message = trimmed;
            issues.append(issue);
            pendingBangIssue = -1;
            continue;
        }

        const QRegularExpressionMatch bang = bangError.match(line);
        if (bang.hasMatch()) {
            Issue issue;
            issue.severity = IssueSeverity::Error;
            issue.file = root;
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

    return issues;
}

} // namespace mmstex

