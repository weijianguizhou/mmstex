#include "build/TexEnvironment.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

namespace {

bool touchFile(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write("probe") > 0;
}

} // namespace

class TexEnvironmentTests final : public QObject {
    Q_OBJECT

private slots:
    void supportedEnginesList();
    void directoryDetection();
    void findTexBinDirectoryPicksFirstUsable();
    void autoDetectHonorsEnvironmentOverride();
    void prependProcessPathMakesExecutableDiscoverable();
};

void TexEnvironmentTests::supportedEnginesList()
{
    const QStringList engines = mmstex::texenv::supportedEngines();
    QCOMPARE(engines.size(), 3);
    QVERIFY(engines.contains(QStringLiteral("xelatex")));
    QVERIFY(engines.contains(QStringLiteral("lualatex")));
    QVERIFY(engines.contains(QStringLiteral("pdflatex")));
}

void TexEnvironmentTests::directoryDetection()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString empty = temp.filePath(QStringLiteral("empty"));
    const QString engineOnly = temp.filePath(QStringLiteral("engine"));
    const QString syncOnly = temp.filePath(QStringLiteral("sync"));
    QVERIFY(QDir().mkpath(empty));
    QVERIFY(QDir().mkpath(engineOnly));
    QVERIFY(QDir().mkpath(syncOnly));
    QVERIFY(touchFile(QDir(engineOnly).filePath(QStringLiteral("xelatex.exe"))));
    QVERIFY(touchFile(QDir(syncOnly).filePath(QStringLiteral("synctex.exe"))));

    QVERIFY(!mmstex::texenv::directoryHasEngine(empty));
    QVERIFY(!mmstex::texenv::directoryHasEngine(syncOnly));
    QVERIFY(!mmstex::texenv::directoryHasSyncTex(engineOnly));
    QVERIFY(mmstex::texenv::directoryHasEngine(engineOnly));
    QVERIFY(mmstex::texenv::directoryHasSyncTex(syncOnly));
}

void TexEnvironmentTests::findTexBinDirectoryPicksFirstUsable()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString empty = temp.filePath(QStringLiteral("empty"));
    const QString engine = temp.filePath(QStringLiteral("engine"));
    const QString second = temp.filePath(QStringLiteral("second"));
    const QString missing = temp.filePath(QStringLiteral("missing"));
    QVERIFY(QDir().mkpath(empty));
    QVERIFY(QDir().mkpath(engine));
    QVERIFY(QDir().mkpath(second));
    QVERIFY(touchFile(QDir(engine).filePath(QStringLiteral("xelatex.exe"))));
    QVERIFY(touchFile(QDir(second).filePath(QStringLiteral("lualatex.exe"))));

    QCOMPARE(mmstex::texenv::findTexBinDirectory(
                 {missing, empty, engine, second}),
             QDir::cleanPath(engine));
    QVERIFY(mmstex::texenv::findTexBinDirectory({missing, empty}).isEmpty());
}

void TexEnvironmentTests::autoDetectHonorsEnvironmentOverride()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QByteArray previous = qgetenv("MMSTEX_TEX_BIN");
    qputenv("MMSTEX_TEX_BIN", temp.path().toLocal8Bit());
    const QStringList candidates = mmstex::texenv::autoDetectCandidates();
    if (previous.isEmpty())
        qunsetenv("MMSTEX_TEX_BIN");
    else
        qputenv("MMSTEX_TEX_BIN", previous);
    QVERIFY(!candidates.isEmpty());
    QCOMPARE(candidates.first(), QDir::cleanPath(temp.path()));
}

void TexEnvironmentTests::prependProcessPathMakesExecutableDiscoverable()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString name = QStringLiteral("mmstex-texenv-probe");
    QVERIFY(touchFile(QDir(temp.path()).filePath(name + QStringLiteral(".exe"))));

    mmstex::texenv::prependProcessPath(temp.path());
    const QString found = QStandardPaths::findExecutable(name);
    QVERIFY2(!found.isEmpty(), "prependProcessPath did not update the process search path");
    QCOMPARE(QFileInfo(found).canonicalFilePath(),
             QFileInfo(QDir(temp.path()).filePath(name + QStringLiteral(".exe")))
                 .canonicalFilePath());
}

QTEST_GUILESS_MAIN(TexEnvironmentTests)

#include "TexEnvironmentTests.moc"
