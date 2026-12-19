#include "build/ProjectSupport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

namespace {

bool writeFile(const QString &path, const QByteArray &content)
{
    const QFileInfo info(path);
    QDir().mkpath(info.absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(content) == content.size();
}

QString samePath(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical);
}

} // namespace

class ProjectSupportTests final : public QObject {
    Q_OBJECT

private slots:
    void usesSelfWhenDocumentClassPresent();
    void followsRootDirective();
    void findsUniqueSiblingMainFile();
    void fallsBackToSelfWhenAmbiguous();
    void findsParentMainThroughIncludeChain();
    void prefersParentRootThatIncludesSource();
    void parentIncludeWinsOverUnrelatedSiblingRoot();
    void ambiguousParentRootsFallBackToSelf();
};

void ProjectSupportTests::usesSelfWhenDocumentClassPresent()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString main = directory.filePath(QStringLiteral("main.tex"));
    QVERIFY(writeFile(main, "\\documentclass{article}\n\\begin{document}\nHi\n\\end{document}\n"));
    QCOMPARE(samePath(mmstex::detectProjectRoot(main)), samePath(main));
}

void ProjectSupportTests::followsRootDirective()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString main = directory.filePath(QStringLiteral("main.tex"));
    const QString chapter = directory.filePath(QStringLiteral("chapters/ch1.tex"));
    QVERIFY(writeFile(main, "\\documentclass{article}\n\\begin{document}\n\\include{chapters/ch1}\n\\end{document}\n"));
    QVERIFY(writeFile(chapter, "% !TeX root = ../main.tex\nHello chapter.\n"));

    QCOMPARE(samePath(mmstex::detectProjectRoot(chapter)), samePath(main));

    const QString chapterNoExt = directory.filePath(QStringLiteral("chapters/ch2.tex"));
    QVERIFY(writeFile(chapterNoExt, "% !TEX root = ../main\nHello.\n"));
    QCOMPARE(samePath(mmstex::detectProjectRoot(chapterNoExt)), samePath(main));
}

void ProjectSupportTests::findsUniqueSiblingMainFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString main = directory.filePath(QStringLiteral("main.tex"));
    const QString intro = directory.filePath(QStringLiteral("intro.tex"));
    QVERIFY(writeFile(main, "\\documentclass{article}\n"));
    QVERIFY(writeFile(intro, "Intro text only.\n"));
    QCOMPARE(samePath(mmstex::detectProjectRoot(intro)), samePath(main));
}

void ProjectSupportTests::fallsBackToSelfWhenAmbiguous()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(QStringLiteral("one.tex")), "\\documentclass{article}\n"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("two.tex")), "\\documentclass{book}\n"));
    const QString chapter = directory.filePath(QStringLiteral("chapter.tex"));
    QVERIFY(writeFile(chapter, "Just a chapter.\n"));
    QCOMPARE(samePath(mmstex::detectProjectRoot(chapter)), samePath(chapter));
}

void ProjectSupportTests::findsParentMainThroughIncludeChain()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString main = directory.filePath(QStringLiteral("project/main.tex"));
    const QString ch1 = directory.filePath(QStringLiteral("project/chapters/ch1.tex"));
    const QString part = directory.filePath(QStringLiteral("project/chapters/part.tex"));
    const QString ch2 = directory.filePath(QStringLiteral("project/chapters/ch2.tex"));
    const QString unused = directory.filePath(QStringLiteral("project/chapters/unused.tex"));
    QVERIFY(writeFile(main,
                      "\\documentclass{article}\n"
                      "\\begin{document}\n"
                      "\\include{chapters/ch1}\n"
                      "\\input{chapters/part}\n"
                      "% \\include{chapters/unused}\n"
                      "\\end{document}\n"));
    QVERIFY(writeFile(part, "\\input chapters/ch2\n"));
    QVERIFY(writeFile(ch1, "Chapter one.\n"));
    QVERIFY(writeFile(ch2, "Chapter two.\n"));
    QVERIFY(writeFile(unused, "Unused chapter.\n"));

    QCOMPARE(samePath(mmstex::detectProjectRoot(ch1)), samePath(main));
    QCOMPARE(samePath(mmstex::detectProjectRoot(ch2)), samePath(main));
    QCOMPARE(samePath(mmstex::detectProjectRoot(unused)), samePath(unused));
}

void ProjectSupportTests::parentIncludeWinsOverUnrelatedSiblingRoot()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString main = directory.filePath(QStringLiteral("project/main.tex"));
    const QString ch1 = directory.filePath(QStringLiteral("project/chapters/ch1.tex"));
    const QString standalone =
        directory.filePath(QStringLiteral("project/chapters/standalone.tex"));
    QVERIFY(writeFile(main,
                      "\\documentclass{article}\n\\begin{document}\n"
                      "\\include{chapters/ch1}\n\\end{document}\n"));
    QVERIFY(writeFile(ch1, "Chapter one.\n"));
    QVERIFY(writeFile(standalone,
                      "\\documentclass{article}\n\\begin{document}\nStandalone\n\\end{document}\n"));

    QCOMPARE(samePath(mmstex::detectProjectRoot(ch1)), samePath(main));
    QCOMPARE(samePath(mmstex::detectProjectRoot(standalone)), samePath(standalone));
}

void ProjectSupportTests::prefersParentRootThatIncludesSource()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString unusedRoot = directory.filePath(QStringLiteral("project/other.tex"));
    const QString main = directory.filePath(QStringLiteral("project/main.tex"));
    const QString shared = directory.filePath(QStringLiteral("project/shared/defs.tex"));
    QVERIFY(writeFile(unusedRoot,
                      "\\documentclass{article}\n\\begin{document}\nOther\n\\end{document}\n"));
    QVERIFY(writeFile(main,
                      "\\documentclass{article}\n\\begin{document}\n"
                      "\\input{shared/defs}\n\\end{document}\n"));
    QVERIFY(writeFile(shared, "Shared definitions.\n"));

    QCOMPARE(samePath(mmstex::detectProjectRoot(shared)), samePath(main));
}

void ProjectSupportTests::ambiguousParentRootsFallBackToSelf()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString first = directory.filePath(QStringLiteral("project/first.tex"));
    const QString second = directory.filePath(QStringLiteral("project/second.tex"));
    const QString shared = directory.filePath(QStringLiteral("project/shared/ch.tex"));
    QVERIFY(writeFile(first,
                      "\\documentclass{article}\n\\begin{document}\n"
                      "\\include{shared/ch}\n\\end{document}\n"));
    QVERIFY(writeFile(second,
                      "\\documentclass{book}\n\\begin{document}\n"
                      "\\include{shared/ch}\n\\end{document}\n"));
    QVERIFY(writeFile(shared, "Shared chapter.\n"));

    QCOMPARE(samePath(mmstex::detectProjectRoot(shared)), samePath(shared));
}

QTEST_GUILESS_MAIN(ProjectSupportTests)

#include "ProjectSupportTests.moc"
