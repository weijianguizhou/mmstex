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
    QDir().mkpath(QFileInfo(path).absolutePath());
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
    void includeSubdirectoryBuilds();
    void multiPassBuildResolvesReferences();
    void bibliographyBuildWithBibtex();
    void bibliographyBuildWithBiber();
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
    if (QStandardPaths::findExecutable(QStringLiteral("xelatex")).isEmpty())
        QSKIP("xelatex is not available on PATH.");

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
    if (QStandardPaths::findExecutable(QStringLiteral("xelatex")).isEmpty())
        QSKIP("xelatex is not available on PATH.");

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

void BuildServiceTests::includeSubdirectoryBuilds()
{
    if (QStandardPaths::findExecutable(QStringLiteral("xelatex")).isEmpty())
        QSKIP("xelatex is not available on PATH.");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString source = directory.filePath(QStringLiteral("main.tex"));
    const QString chapter = directory.filePath(QStringLiteral("chapters/ch1.tex"));
    QVERIFY(writeUtf8(source,
                      "\\documentclass{article}\n"
                      "\\begin{document}\n"
                      "\\include{chapters/ch1}\n"
                      "\\end{document}\n"));
    QVERIFY(writeUtf8(chapter, "Hello from an included chapter.\n"));

    BuildService service;
    QSignalSpy finished(&service, &BuildService::finished);
    QVERIFY(service.start({source, QStringLiteral("xelatex")}));
    const bool completed = finished.wait(90000);
    if (!completed && service.isRunning()) {
        service.cancel();
        finished.wait(5000);
    }
    QVERIFY2(completed, "xelatex did not finish within 90 seconds.");
    const BuildResult result = qvariant_cast<BuildResult>(finished.takeFirst().at(0));
    QVERIFY2(result.success,
             qPrintable(result.errorMessage + QStringLiteral("\n") + result.log.right(1600)));
    QVERIFY(QFileInfo::exists(result.pdfFile));
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral(
        ".mmstex/build/chapters/ch1.aux"))));
}

void BuildServiceTests::multiPassBuildResolvesReferences()
{
    if (QStandardPaths::findExecutable(QStringLiteral("xelatex")).isEmpty())
        QSKIP("xelatex is not available on PATH.");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString source = directory.filePath(QStringLiteral("multi.tex"));
    QVERIFY(writeUtf8(source,
                      "\\documentclass{article}\n"
                      "\\begin{document}\n"
                      "\\tableofcontents\n"
                      "\\section{Intro}\\label{sec:intro}\n"
                      "See section~\\ref{sec:intro} on page~\\pageref{sec:intro}.\n"
                      "\\end{document}\n"));

    BuildService service;
    QSignalSpy finished(&service, &BuildService::finished);
    QVERIFY(service.start({source, QStringLiteral("xelatex")}));
    const bool completed = finished.wait(90000);
    if (!completed && service.isRunning()) {
        service.cancel();
        finished.wait(5000);
    }
    QVERIFY2(completed, "xelatex did not finish within 90 seconds.");
    const BuildResult result = qvariant_cast<BuildResult>(finished.takeFirst().at(0));
    QVERIFY2(result.success,
             qPrintable(result.errorMessage + QStringLiteral("\n") + result.log.right(2000)));
    QVERIFY2(result.passes >= 2, "Expected at least two passes for references and contents.");
    QVERIFY(result.log.contains(QStringLiteral("第 2 遍编译")));
}

void BuildServiceTests::bibliographyBuildWithBibtex()
{
    if (QStandardPaths::findExecutable(QStringLiteral("xelatex")).isEmpty()
        || QStandardPaths::findExecutable(QStringLiteral("bibtex")).isEmpty()) {
        QSKIP("xelatex or bibtex is not available on PATH.");
    }

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString source = directory.filePath(QStringLiteral("paper.tex"));
    QVERIFY(writeUtf8(source,
                      "\\documentclass{article}\n"
                      "\\begin{document}\n"
                      "Knuth wrote about literate programming~\\cite{knuth1984}.\n"
                      "\\bibliographystyle{plain}\n"
                      "\\bibliography{refs}\n"
                      "\\end{document}\n"));
    QVERIFY(writeUtf8(directory.filePath(QStringLiteral("refs.bib")),
                      "@article{knuth1984,\n"
                      "  author = {Donald E. Knuth},\n"
                      "  title = {Literate Programming},\n"
                      "  journal = {The Computer Journal},\n"
                      "  year = {1984},\n"
                      "  volume = {27},\n"
                      "  number = {2},\n"
                      "  pages = {97--111}\n"
                      "}\n"));

    BuildService service;
    QSignalSpy finished(&service, &BuildService::finished);
    QVERIFY(service.start({source, QStringLiteral("xelatex")}));
    const bool completed = finished.wait(90000);
    if (!completed && service.isRunning()) {
        service.cancel();
        finished.wait(5000);
    }
    QVERIFY2(completed, "xelatex did not finish within 90 seconds.");
    const BuildResult result = qvariant_cast<BuildResult>(finished.takeFirst().at(0));
    QVERIFY2(result.success,
             qPrintable(result.errorMessage + QStringLiteral("\n") + result.log.right(3000)));
    QVERIFY2(result.passes >= 2, "Expected another engine pass after bibtex.");
    QVERIFY(result.log.contains(QStringLiteral("bibtex")));
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral(".mmstex/build/paper.bbl"))));
}

void BuildServiceTests::bibliographyBuildWithBiber()
{
    if (QStandardPaths::findExecutable(QStringLiteral("xelatex")).isEmpty()
        || QStandardPaths::findExecutable(QStringLiteral("biber")).isEmpty()) {
        QSKIP("xelatex or biber is not available on PATH.");
    }

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString source = directory.filePath(QStringLiteral("biblatex-paper.tex"));
    QVERIFY(writeUtf8(source,
                      "\\documentclass{article}\n"
                      "\\usepackage[backend=biber]{biblatex}\n"
                      "\\addbibresource{refs.bib}\n"
                      "\\begin{document}\n"
                      "See Knuth~\\cite{knuth1984}.\n"
                      "\\printbibliography\n"
                      "\\end{document}\n"));
    QVERIFY(writeUtf8(directory.filePath(QStringLiteral("refs.bib")),
                      "@book{knuth1984,\n"
                      "  author = {Donald E. Knuth},\n"
                      "  title = {The TeXbook},\n"
                      "  publisher = {Addison-Wesley},\n"
                      "  year = {1984}\n"
                      "}\n"));

    BuildService service;
    QSignalSpy finished(&service, &BuildService::finished);
    QVERIFY(service.start({source, QStringLiteral("xelatex")}));
    const bool completed = finished.wait(120000);
    if (!completed && service.isRunning()) {
        service.cancel();
        finished.wait(5000);
    }
    QVERIFY2(completed, "xelatex did not finish within 120 seconds.");
    const BuildResult result = qvariant_cast<BuildResult>(finished.takeFirst().at(0));
    QVERIFY2(result.success,
             qPrintable(result.errorMessage + QStringLiteral("\n") + result.log.right(4000)));
    QVERIFY2(result.passes >= 3, "Expected biber plus reruns to resolve citations.");
    QVERIFY(result.log.contains(QStringLiteral("biber")));
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral(".mmstex/build/biblatex-paper.bbl"))));
}

QTEST_GUILESS_MAIN(BuildServiceTests)

#include "BuildServiceTests.moc"
