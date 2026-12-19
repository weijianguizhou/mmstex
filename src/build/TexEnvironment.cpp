#include "build/TexEnvironment.h"

#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>

#ifdef Q_OS_WIN
#include <stdlib.h>
#endif

#include <algorithm>

namespace mmstex::texenv {

namespace {

bool fileExists(const QString &path)
{
    return QFileInfo(path).isFile();
}

bool hasExecutable(const QString &directory, const QString &name)
{
    if (directory.trimmed().isEmpty())
        return false;
    const QDir dir(directory);
    return fileExists(dir.filePath(name)) || fileExists(dir.filePath(name + QStringLiteral(".exe")));
}

QStringList versionedBinDirs(const QString &distributionDir)
{
    QStringList versions = QDir(distributionDir).entryList(
        QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    std::sort(versions.begin(), versions.end(), [](const QString &a, const QString &b) {
        return a > b;
    });
    QStringList result;
    for (const QString &version : versions) {
        const QDir versionDir(QDir(distributionDir).filePath(version));
        result << versionDir.filePath(QStringLiteral("bin/windows"));
        result << versionDir.filePath(QStringLiteral("bin/win32"));
    }
    return result;
}

} // namespace

QStringList supportedEngines()
{
    return {QStringLiteral("xelatex"), QStringLiteral("lualatex"),
            QStringLiteral("pdflatex")};
}

bool directoryHasEngine(const QString &directory)
{
    const QStringList engines = supportedEngines();
    for (const QString &engine : engines) {
        if (hasExecutable(directory, engine))
            return true;
    }
    return false;
}

bool directoryHasSyncTex(const QString &directory)
{
    return hasExecutable(directory, QStringLiteral("synctex"));
}

QString findTexBinDirectory(const QStringList &candidates)
{
    for (const QString &candidate : candidates) {
        if (candidate.trimmed().isEmpty())
            continue;
        const QString clean = QDir::cleanPath(candidate);
        if (directoryHasEngine(clean))
            return clean;
    }
    return {};
}

QStringList autoDetectCandidates()
{
    QStringList candidates;
    const QString envDir = qEnvironmentVariable("MMSTEX_TEX_BIN").trimmed();
    if (!envDir.isEmpty())
        candidates << QDir::cleanPath(envDir);

    const QFileInfoList drives = QDir::drives();
    for (const QFileInfo &drive : drives) {
        const QDir root(drive.absoluteFilePath());
        const QStringList entries = root.entryList(
            QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        for (const QString &entry : entries) {
            const QString lowered = entry.toLower();
            if (lowered != QLatin1String("texlive") && lowered != QLatin1String("latex"))
                continue;
            candidates << versionedBinDirs(root.filePath(entry));
        }
    }

    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (!localAppData.isEmpty()) {
        const QDir base(QDir(localAppData).filePath(QStringLiteral("Programs/MiKTeX/miktex")));
        candidates << base.filePath(QStringLiteral("bin/x64"));
        candidates << base.filePath(QStringLiteral("bin"));
    }

    const QStringList programRoots = {qEnvironmentVariable("ProgramFiles"),
                                      qEnvironmentVariable("ProgramFiles(x86)")};
    for (const QString &programRoot : programRoots) {
        if (programRoot.trimmed().isEmpty())
            continue;
        const QDir root(programRoot);
        candidates << root.filePath(QStringLiteral("MiKTeX/miktex/bin/x64"));
        candidates << root.filePath(QStringLiteral("MiKTeX/miktex/bin"));
        const QStringList entries = root.entryList(
            QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        for (const QString &entry : entries) {
            if (!entry.startsWith(QLatin1String("MiKTeX"), Qt::CaseInsensitive))
                continue;
            const QDir base(root.filePath(entry + QStringLiteral("/miktex")));
            candidates << base.filePath(QStringLiteral("bin/x64"));
            candidates << base.filePath(QStringLiteral("bin"));
        }
    }

    candidates.removeDuplicates();
    return candidates;
}

void prependProcessPath(const QString &directory)
{
    if (directory.trimmed().isEmpty())
        return;
    const QString clean = QDir::toNativeSeparators(QDir::cleanPath(directory));
    const QProcessEnvironment system = QProcessEnvironment::systemEnvironment();
    QString current;
    const QStringList keys = system.keys();
    for (const QString &key : keys) {
        if (key.compare(QLatin1String("PATH"), Qt::CaseInsensitive) == 0) {
            current = system.value(key);
            break;
        }
    }
    const QString updated = current.isEmpty() ? clean : clean + QLatin1Char(';') + current;
#ifdef Q_OS_WIN
    _wputenv_s(L"PATH", reinterpret_cast<const wchar_t *>(updated.utf16()));
#else
    qputenv("PATH", updated.toLocal8Bit());
#endif
}

} // namespace mmstex::texenv
