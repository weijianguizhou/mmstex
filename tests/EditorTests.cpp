#include "editor/TexEditor.h"
#include "editor/TexHighlighter.h"
#include "editor/TextFile.h"

#include <QColor>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QtTest>

namespace {

QColor formatColorAt(const QTextDocument &document, int blockNumber, int column)
{
    const QTextBlock block = document.findBlockByNumber(blockNumber);
    if (!block.isValid())
        return {};
    const QVector<QTextLayout::FormatRange> formats = block.layout()->formats();
    for (const QTextLayout::FormatRange &range : formats) {
        if (column >= range.start && column < range.start + range.length)
            return range.format.foreground().color();
    }
    return {};
}

} // namespace

class EditorTests final : public QObject {
    Q_OBJECT

private slots:
    void decodesUtf8BomAndRejectsInvalidBytes();
    void encodesLineEndings();
    void highlightsMathCommentsAndVerbatim();
    void indentsAndUnindentsSelection();
    void zoomClampsPointSize();
};

void EditorTests::decodesUtf8BomAndRejectsInvalidBytes()
{
    const TextFileDecodeResult plain = decodeTextFile(QByteArray("a\r\nb\r\n"));
    QVERIFY(plain.validUtf8);
    QVERIFY(!plain.hasBom);
    QCOMPARE(plain.text, QStringLiteral("a\r\nb\r\n"));
    QVERIFY(plain.lineEnding == LineEnding::CrLf);

    const QByteArray withBom("\xEF\xBB\xBFhello\n", 9);
    const TextFileDecodeResult bom = decodeTextFile(withBom);
    QVERIFY(bom.validUtf8);
    QVERIFY(bom.hasBom);
    QCOMPARE(bom.text, QStringLiteral("hello\n"));
    QVERIFY(bom.lineEnding == LineEnding::Lf);

    const QByteArray gbk("\xD6\xD0\xCE\xC4", 4);
    const TextFileDecodeResult invalid = decodeTextFile(gbk);
    QVERIFY(!invalid.validUtf8);
    QCOMPARE(decodeBytesWithCodec(gbk, "GB18030"), QString::fromUtf8("中文"));
}

void EditorTests::encodesLineEndings()
{
    QCOMPARE(encodeTextFile(QStringLiteral("a\nb\n"), LineEnding::Lf), QByteArray("a\nb\n"));
    QCOMPARE(encodeTextFile(QStringLiteral("a\nb\n"), LineEnding::CrLf),
             QByteArray("a\r\nb\r\n"));
    QCOMPARE(encodeTextFile(QStringLiteral("a\nb"), LineEnding::Cr), QByteArray("a\rb"));
    QVERIFY(detectLineEnding(QStringLiteral("a\r\nb\n")) == LineEnding::CrLf);
    QVERIFY(detectLineEnding(QStringLiteral("a\nb")) == LineEnding::Lf);
}

void EditorTests::highlightsMathCommentsAndVerbatim()
{
    QTextDocument document;
    TexHighlighter highlighter(&document);
    document.setPlainText(QStringLiteral(
        "$a % note\n"
        "b$ x % tail\n"
        "\\begin{verbatim}\n"
        "\\foo $x$\n"
        "\\end{verbatim}\n"));
    highlighter.rehighlight();

    const QColor math(QStringLiteral("#7e22ce"));
    const QColor comment(QStringLiteral("#6b7280"));
    const QColor command(QStringLiteral("#0b5ed7"));
    const QColor verbatim(QStringLiteral("#57606a"));

    QCOMPARE(formatColorAt(document, 0, 1), math);
    QCOMPARE(formatColorAt(document, 0, 3), comment);
    QCOMPARE(formatColorAt(document, 0, 5), comment);
    QCOMPARE(formatColorAt(document, 1, 0), math);
    QCOMPARE(formatColorAt(document, 1, 1), math);
    QVERIFY(!formatColorAt(document, 1, 3).isValid());
    QCOMPARE(formatColorAt(document, 1, 5), comment);
    QCOMPARE(formatColorAt(document, 2, 0), command);
    QCOMPARE(formatColorAt(document, 3, 0), verbatim);
    QCOMPARE(formatColorAt(document, 3, 1), verbatim);
    QCOMPARE(formatColorAt(document, 4, 0), command);
}

void EditorTests::indentsAndUnindentsSelection()
{
    TexEditor editor;
    editor.setPlainText(QStringLiteral("alpha\nbeta\ngamma"));
    QTextCursor cursor = editor.textCursor();
    cursor.select(QTextCursor::Document);
    editor.setTextCursor(cursor);

    editor.indentSelection();
    QCOMPARE(editor.toPlainText(), QStringLiteral("    alpha\n    beta\n    gamma"));
    editor.unindentSelection();
    QCOMPARE(editor.toPlainText(), QStringLiteral("alpha\nbeta\ngamma"));

    editor.setPlainText(QStringLiteral("a"));
    QTextCursor end = editor.textCursor();
    end.movePosition(QTextCursor::End);
    editor.setTextCursor(end);
    editor.indentSelection();
    QCOMPARE(editor.toPlainText(), QStringLiteral("a   "));
}

void EditorTests::zoomClampsPointSize()
{
    TexEditor editor;
    QCOMPARE(editor.editorPointSize(), 11);
    editor.setEditorPointSize(20);
    QCOMPARE(editor.editorPointSize(), 20);
    QCOMPARE(editor.font().pointSize(), 20);
    editor.setEditorPointSize(100);
    QCOMPARE(editor.editorPointSize(), 48);
    editor.setEditorPointSize(1);
    QCOMPARE(editor.editorPointSize(), 6);
}

QTEST_MAIN(EditorTests)

#include "EditorTests.moc"
