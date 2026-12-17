#include "build/BuildService.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace mmstex;

namespace {

bool writeUtf8(const QString &path, const QByteArray &content)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(content) == content.size();
}

} // namespace

class BuildServiceTests final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void successfulBuildProducesPdf_data();
    void successfulBuildProducesPdf();
    void failingBuildReportsSourceLine();
    void cancelStopsBuild();
};

void BuildServiceTests::initTestCase()
{
    qRegisterMetaType<mmstex::BuildResult>("mmstex::BuildResult");
}

void BuildServiceTests::successfulBuildProducesPdf_data()
{
    QTest::addColumn<QString>("engine");
    QTest::newRow("xelatex") << QStringLiteral("xelatex");
    QTest::newRow("lualatex") << QStringLiteral("lualatex");
    QTest::newRow("pdflatex") << QStringLiteral("pdflatex");
}

void BuildServiceTests::successfulBuildProducesPdf()
{
    QFETCH(QString, engine);
    if (QStandardPaths::findExecutable(engine).isEmpty())
        QSKIP("TeX engine is not available on PATH.");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString source = directory.filePath(QStringLiteral("smoke.tex"));
    QVERIFY(writeUtf8(source,
                      "\\documentclass{article}\n"
                      "\\begin{document}\n"
                      "Hello from MMSTex.\n"
                      "\\end{document}\n"));

    BuildService service;
    QSignalSpy finished(&service, &BuildService::finished);
    QVERIFY(service.start({source, engine}));
    const bool completed = finished.wait(90000);
    if (!completed && service.isRunning()) {
        service.cancel();
        finished.wait(5000);
    }
    QVERIFY2(completed, qPrintable(engine + QStringLiteral(" did not finish within 90 seconds.")));
    QCOMPARE(finished.count(), 1);

    const BuildResult result = qvariant_cast<BuildResult>(finished.takeFirst().at(0));
    QVERIFY2(result.success,
             qPrintable(result.errorMessage + QStringLiteral("\n") + result.log.right(1600)));
    QVERIFY(!result.canceled);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(QFileInfo::exists(result.pdfFile));
    QCOMPARE(QFileInfo(result.pdfFile).fileName(), QStringLiteral("smoke.pdf"));
    for (const Issue &issue : result.issues)
        QVERIFY(issue.severity != IssueSeverity::Error);
}

void BuildServiceTests::failingBuildReportsSourceLine()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString source = directory.filePath(QStringLiteral("broken.tex"));
    QVERIFY(writeUtf8(source,
                      "\\documentclass{article}\n"
                      "\\begin{document}\n"
                      "\\definitelyNotACommand\n"
                      "\\end{document}\n"));

    BuildService service;
    QSignalSpy finished(&service, &BuildService::finished);
    QVERIFY(service.start({source, QStringLiteral("xelatex")}));
    QVERIFY(finished.wait(60000));
    QCOMPARE(finished.count(), 1);

    const BuildResult result = qvariant_cast<BuildResult>(finished.takeFirst().at(0));
    QVERIFY(!result.success);
    QVERIFY(!result.canceled);
    QVERIFY(result.exitCode != 0);
    QVERIFY(!result.errorMessage.isEmpty());

    bool foundLocatedError = false;
    for (const Issue &issue : result.issues) {
        if (issue.severity == IssueSeverity::Error && issue.line == 3
            && QFileInfo(issue.file).canonicalFilePath()
                   == QFileInfo(source).canonicalFilePath()) {
            foundLocatedError = true;
        }
    }
    QVERIFY2(foundLocatedError,
             qPrintable(QStringLiteral("No error at broken.tex:3.\n") + result.log.right(2000)));
}

void BuildServiceTests::cancelStopsBuild()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString source = directory.filePath(QStringLiteral("slow.tex"));
    QVERIFY(writeUtf8(source,
                      "\\documentclass{article}\n"
                      "\\begin{document}\n"
                      "\\newcount\\mmstexspin\n"
                      "\\mmstexspin=0\n"
                      "\\loop\\ifnum\\mmstexspin<200000000\n"
                      "  \\advance\\mmstexspin by 1\n"
                      "\\repeat\n"
                      "\\end{document}\n"));

    BuildService service;
    QSignalSpy finished(&service, &BuildService::finished);
    QVERIFY(service.start({source, QStringLiteral("xelatex")}));
    QTimer::singleShot(250, &service, &BuildService::cancel);

    const bool completed = finished.wait(20000);
    if (!completed && service.isRunning()) {
        service.cancel();
        finished.wait(5000);
    }
    QVERIFY2(completed, "Cancelled engine did not exit within 20 seconds.");
    const BuildResult result = qvariant_cast<BuildResult>(finished.takeFirst().at(0));
    QVERIFY(result.canceled);
    QVERIFY(!result.success);
    QVERIFY(!service.isRunning());
}

QTEST_GUILESS_MAIN(BuildServiceTests)

#include "BuildServiceTests.moc"
