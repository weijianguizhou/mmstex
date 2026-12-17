#include "build/LogParser.h"

#include <QDir>
#include <QtTest>

using namespace mmstex;

class LogParserTests final : public QObject {
    Q_OBJECT

private slots:
    void parsesLocatedErrors();
    void resolvesWindowsAbsolutePaths();
    void parsesWarnings();
    void parsesBangErrorsWithLineContext();
    void ignoresBenignLogLines();
};

void LogParserTests::parsesLocatedErrors()
{
    const QString base = QDir::tempPath() + QStringLiteral("/mmstex log base");
    const QString log = QStringLiteral(
        "This is XeTeX, Version 3.141592653\n"
        "./main.tex:12: Undefined control sequence.\n"
        "./chapters/ch1.tex:7: LaTeX Error: File `missing.sty' not found.\n");

    const QVector<Issue> issues = LogParser::parse(log, base, QStringLiteral("main.tex"));
    QCOMPARE(issues.size(), 2);
    QVERIFY(issues.at(0).severity == IssueSeverity::Error);
    QCOMPARE(issues.at(0).file,
             QDir::cleanPath(QDir(base).absoluteFilePath(QStringLiteral("main.tex"))));
    QCOMPARE(issues.at(0).line, 12);
    QCOMPARE(issues.at(0).message, QStringLiteral("Undefined control sequence."));

    QVERIFY(issues.at(1).severity == IssueSeverity::Error);
    QCOMPARE(issues.at(1).file,
             QDir::cleanPath(QDir(base).absoluteFilePath(QStringLiteral("chapters/ch1.tex"))));
    QCOMPARE(issues.at(1).line, 7);
    QVERIFY(issues.at(1).message.startsWith(QStringLiteral("LaTeX Error:")));
}

void LogParserTests::resolvesWindowsAbsolutePaths()
{
    const QString log = QStringLiteral(
        "C:\\work\\paper\\main.tex:7: LaTeX Error: Environment foo undefined.\r\n");
    const QVector<Issue> issues =
        LogParser::parse(log, QStringLiteral("D:\\ignored"), QStringLiteral("D:\\ignored\\main.tex"));
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues.at(0).file, QDir::cleanPath(QStringLiteral("C:/work/paper/main.tex")));
    QCOMPARE(issues.at(0).line, 7);
}

void LogParserTests::parsesWarnings()
{
    const QString base = QDir::tempPath() + QStringLiteral("/mmstex-warning-base");
    const QString root =
        QDir::cleanPath(QDir(base).absoluteFilePath(QStringLiteral("article.tex")));
    const QString log = QStringLiteral(
        "LaTeX Warning: Reference `sec:x' on page 1 undefined on input line 18.\n"
        "Package hyperref Warning: Token not allowed in a PDF string on input line 42.\n"
        "LaTeX Warning: Label(s) may have changed. Rerun to get cross-references right.\n");

    const QVector<Issue> issues = LogParser::parse(log, base, root);
    QCOMPARE(issues.size(), 3);
    for (const Issue &issue : issues) {
        QVERIFY(issue.severity == IssueSeverity::Warning);
        QCOMPARE(issue.file, root);
    }
    QCOMPARE(issues.at(0).line, 18);
    QCOMPARE(issues.at(1).line, 42);
    QCOMPARE(issues.at(2).line, 0);
    QVERIFY(issues.at(1).message.startsWith(QStringLiteral("Package hyperref Warning:")));
}

void LogParserTests::parsesBangErrorsWithLineContext()
{
    const QString base = QDir::tempPath() + QStringLiteral("/mmstex-bang-base");
    const QString root =
        QDir::cleanPath(QDir(base).absoluteFilePath(QStringLiteral("main.tex")));
    const QString log = QStringLiteral(
        "! Undefined control sequence.\n"
        "<argument> \\badmacro\n"
        "l.7 \\badmacro\n");

    const QVector<Issue> issues = LogParser::parse(log, base, root);
    QCOMPARE(issues.size(), 1);
    QVERIFY(issues.at(0).severity == IssueSeverity::Error);
    QCOMPARE(issues.at(0).file, root);
    QCOMPARE(issues.at(0).line, 7);
    QCOMPARE(issues.at(0).message, QStringLiteral("Undefined control sequence."));
}

void LogParserTests::ignoresBenignLogLines()
{
    const QString log = QStringLiteral(
        "This is LuaHBTeX, Version 1.22.0 (TeX Live 2026)\n"
        "Package: geometry 2020/01/02 v5.9\n"
        "LaTeX2e <2025-11-01>\n"
        "(./main.tex\n"
        "Overfull \\hbox (12.0pt too wide) in paragraph at lines 10--12\n"
        "Output written on main.pdf (1 page).\n");
    QVERIFY(LogParser::parse(log, QDir::tempPath(), QStringLiteral("main.tex")).isEmpty());
}

QTEST_GUILESS_MAIN(LogParserTests)

#include "LogParserTests.moc"

