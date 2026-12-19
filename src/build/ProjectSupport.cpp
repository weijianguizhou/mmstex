#include "build/ProjectSupport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

namespace mmstex {
namespace {

QString canonicalPath(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical);
}

QString readSourceText(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray bytes = file.readAll();
    if (bytes.contains('\0'))
        return {};
    return QString::fromUtf8(bytes);
}

QString rootDirective(const QString &path)
{
    static const QRegularExpression directive(
        QStringLiteral(R"(^\s*%\s*!TEX\s+root\s*=\s*(.+?)\s*$)"),
        QRegularExpression::CaseInsensitiveOption);
    const QString text = readSourceText(path);
    if (text.isEmpty())
        return {};
    const QStringList lines = text.split(QLatin1Char('\n'));
    const int limit = qMin(lines.size(), 30);
    for (int i = 0; i < limit; ++i) {
        QString line = lines.at(i);
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        const QRegularExpressionMatch match = directive.match(line);
        if (match.hasMatch())
            return match.captured(1).trimmed();
    }
    return {};
}

bool hasDocumentClass(const QString &path)
{
    static const QRegularExpression documentClass(
        QStringLiteral(R"((?:^|\n)[ \t]*\\documentclass\b)"));
    return documentClass.match(readSourceText(path)).hasMatch();
}

QString resolveDirectiveTarget(const QString &sourcePath, const QString &directive)
{
    if (directive.isEmpty())
        return {};
    QString candidate = directive;
    if (QFileInfo(candidate).suffix().isEmpty())
        candidate += QStringLiteral(".tex");
    if (!QDir::isAbsolutePath(candidate)) {
        candidate = QDir(QFileInfo(sourcePath).absolutePath()).filePath(candidate);
    }
    const QFileInfo info(candidate);
    if (!info.exists() || !info.isFile())
        return {};
    return canonicalPath(candidate);
}

QString stripComments(const QString &text)
{
    QString result;
    result.reserve(text.size());
    bool inComment = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (inComment) {
            if (ch == QLatin1Char('\n')) {
                inComment = false;
                result.append(ch);
            }
            continue;
        }
        if (ch == QLatin1Char('%')) {
            int backslashes = 0;
            for (int j = i - 1; j >= 0 && text.at(j) == QLatin1Char('\\'); --j)
                ++backslashes;
            if (backslashes % 2 == 0) {
                inComment = true;
                continue;
            }
        }
        result.append(ch);
    }
    return result;
}

QStringList includeTargets(const QString &text)
{
    const QString clean = stripComments(text);
    static const QRegularExpression braced(
        QStringLiteral(R"(\\(?:include|input|subfile|subfileinclude)\s*\{([^{}]+)\})"));
    static const QRegularExpression imported(
        QStringLiteral(R"(\\import\s*\*?\s*\{([^{}]+)\}\s*\{([^{}]+)\})"));
    static const QRegularExpression bareInput(
        QStringLiteral(R"(\\input\s+([^\s%{}]+))"));

    QStringList targets;
    QRegularExpressionMatchIterator it = braced.globalMatch(clean);
    while (it.hasNext()) {
        const QString target = it.next().captured(1).trimmed();
        if (!target.isEmpty())
            targets.append(target);
    }
    it = imported.globalMatch(clean);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        const QString dir = match.captured(1).trimmed();
        const QString file = match.captured(2).trimmed();
        if (!dir.isEmpty() && !file.isEmpty()) {
            targets.append(dir.endsWith(QLatin1Char('/')) || dir.endsWith(QLatin1Char('\\'))
                               ? dir + file
                               : dir + QLatin1Char('/') + file);
        }
    }
    it = bareInput.globalMatch(clean);
    while (it.hasNext()) {
        const QString target = it.next().captured(1).trimmed();
        if (!target.isEmpty())
            targets.append(target);
    }
    return targets;
}

QString resolveIncludePath(const QString &raw, const QString &projectDir,
                           const QString &sourceDir)
{
    QString path = QDir::fromNativeSeparators(raw.trimmed());
    if (path.isEmpty() || path.startsWith(QLatin1Char('\\'))
        || path.contains(QLatin1Char('#'))) {
        return {};
    }
    const auto resolveFrom = [&](const QString &baseDir) -> QString {
        QString candidate = QDir::isAbsolutePath(path)
                                ? QDir::cleanPath(path)
                                : QDir::cleanPath(QDir(baseDir).filePath(path));
        if (QFileInfo(candidate).suffix().isEmpty())
            candidate += QStringLiteral(".tex");
        const QFileInfo info(candidate);
        if (!info.exists() || !info.isFile())
            return {};
        return canonicalPath(candidate);
    };
    QString resolved = resolveFrom(projectDir);
    if (resolved.isEmpty() && !sourceDir.isEmpty() && sourceDir != projectDir)
        resolved = resolveFrom(sourceDir);
    return resolved;
}

bool includesTransitively(const QString &rootFile, const QString &target,
                          const QString &projectDir, int depth, QSet<QString> *visited)
{
    if (depth > 8)
        return false;
    const QString key = rootFile.toLower();
    if (visited->contains(key))
        return false;
    visited->insert(key);

    const QStringList targets = includeTargets(readSourceText(rootFile));
    if (targets.isEmpty())
        return false;
    const QString sourceDir = QFileInfo(rootFile).absolutePath();
    for (const QString &raw : targets) {
        const QString included = resolveIncludePath(raw, projectDir, sourceDir);
        if (included.isEmpty())
            continue;
        if (included.compare(target, Qt::CaseInsensitive) == 0)
            return true;
        if (includesTransitively(included, target, projectDir, depth + 1, visited))
            return true;
    }
    return false;
}

QStringList findIncludingAncestorRoots(const QString &sourceFile, const QString &target)
{
    QDir directory = QFileInfo(sourceFile).absoluteDir();
    for (int level = 0; level < 5; ++level) {
        if (!directory.cdUp())
            break;
        const QStringList entries = directory.entryList(
            {QStringLiteral("*.tex"), QStringLiteral("*.ltx")},
            QDir::Files | QDir::Readable, QDir::Name);
        QStringList matching;
        for (const QString &entry : entries) {
            const QString candidate = canonicalPath(directory.filePath(entry));
            if (candidate.compare(target, Qt::CaseInsensitive) == 0
                || !hasDocumentClass(candidate)) {
                continue;
            }
            QSet<QString> visited;
            if (includesTransitively(candidate, target, directory.absolutePath(), 0,
                                     &visited)) {
                matching.append(candidate);
            }
        }
        if (!matching.isEmpty())
            return matching;
    }
    return {};
}

} // namespace

QString detectProjectRoot(const QString &filePath)
{
    if (filePath.trimmed().isEmpty())
        return {};
    QString current = canonicalPath(filePath);
    if (!QFileInfo::exists(current))
        return {};

    QSet<QString> visited;
    for (int depth = 0; depth < 5; ++depth) {
        const QString visitedKey = current.toLower();
        if (visited.contains(visitedKey))
            break;
        visited.insert(visitedKey);

        const QString target = resolveDirectiveTarget(current, rootDirective(current));
        if (!target.isEmpty()) {
            current = target;
            continue;
        }

        if (hasDocumentClass(current))
            return current;

        const QDir directory = QFileInfo(current).absoluteDir();
        const QStringList entries = directory.entryList(
            {QStringLiteral("*.tex"), QStringLiteral("*.ltx")},
            QDir::Files | QDir::Readable, QDir::Name);
        QStringList candidates;
        for (const QString &entry : entries) {
            const QString absolute = canonicalPath(directory.filePath(entry));
            if (absolute.compare(current, Qt::CaseInsensitive) == 0)
                continue;
            if (hasDocumentClass(absolute))
                candidates.append(absolute);
        }
        if (!candidates.isEmpty()) {
            QStringList matching;
            for (const QString &candidate : candidates) {
                QSet<QString> visited;
                if (includesTransitively(candidate, current, directory.absolutePath(),
                                         0, &visited)) {
                    matching.append(candidate);
                }
            }
            if (matching.size() == 1)
                return matching.first();
            if (matching.size() > 1)
                return current;
        }

        const QStringList ancestorRoots = findIncludingAncestorRoots(current, current);
        if (ancestorRoots.size() == 1)
            return ancestorRoots.first();
        if (ancestorRoots.size() > 1)
            return current;
        if (candidates.size() == 1)
            return candidates.first();
        return current;
    }
    return current;
}

} // namespace mmstex
