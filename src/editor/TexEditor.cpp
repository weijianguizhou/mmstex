#include "editor/TexEditor.h"

#include "editor/TexHighlighter.h"

#include <QColor>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QPainter>
#include <QPalette>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QTextBlock>
#include <QTextCursor>
#include <QWheelEvent>
#include <QtMath>

namespace {

constexpr int kIndentWidth = 4;
constexpr int kMinPointSize = 6;
constexpr int kMaxPointSize = 48;
constexpr int kTabStopSpaces = 4;

struct LineEdit {
    int blockPosition = 0;
    int removeLength = 0;
};

} // namespace

class LineNumberArea final : public QWidget {
public:
    explicit LineNumberArea(TexEditor *editor)
        : QWidget(editor)
        , m_editor(editor)
    {
    }

    QSize sizeHint() const override
    {
        return QSize(m_editor->lineNumberAreaWidth(), 0);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        m_editor->lineNumberAreaPaintEvent(event);
    }

private:
    TexEditor *m_editor;
};

TexEditor::TexEditor(QWidget *parent)
    : QPlainTextEdit(parent)
{
    QFont editorFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    editorFont.setPointSize(m_pointSize);
    editorFont.setStyleHint(QFont::Monospace);
    setFont(editorFont);

    setFrameShape(QFrame::NoFrame);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setTabStopDistance(QFontMetricsF(editorFont).horizontalAdvance(QLatin1Char(' '))
                       * kTabStopSpaces);

    QPalette editorPalette = palette();
    editorPalette.setColor(QPalette::Base, QColor(QStringLiteral("#fffdf8")));
    editorPalette.setColor(QPalette::Text, QColor(QStringLiteral("#252a31")));
    editorPalette.setColor(QPalette::Highlight, QColor(QStringLiteral("#c7ddf5")));
    editorPalette.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#111827")));
    setPalette(editorPalette);

    m_lineNumberArea = new LineNumberArea(this);
    m_lineNumberArea->setFont(editorFont);
    m_highlighter = new TexHighlighter(document());

    connect(this, &QPlainTextEdit::blockCountChanged,
            this, &TexEditor::updateLineNumberAreaWidth);
    connect(this, &QPlainTextEdit::updateRequest,
            this, &TexEditor::updateLineNumberArea);
    connect(this, &QPlainTextEdit::cursorPositionChanged,
            this, &TexEditor::highlightCurrentLine);
    connect(this, &QPlainTextEdit::blockCountChanged, m_lineNumberArea,
            QOverload<>::of(&QWidget::update));

    updateLineNumberAreaWidth(0);
    highlightCurrentLine();
}

QString TexEditor::filePath() const
{
    return m_filePath;
}

void TexEditor::setFilePath(const QString &path)
{
    m_filePath = path;
}

QString TexEditor::untitledName() const
{
    return m_untitledName;
}

void TexEditor::setUntitledName(const QString &name)
{
    m_untitledName = name;
}

LineEnding TexEditor::lineEnding() const
{
    return m_lineEnding;
}

void TexEditor::setLineEnding(LineEnding lineEnding)
{
    m_lineEnding = lineEnding;
}

bool TexEditor::hasDiskState() const
{
    return m_hasDiskState;
}

QDateTime TexEditor::diskModified() const
{
    return m_diskModified;
}

qint64 TexEditor::diskSize() const
{
    return m_diskSize;
}

void TexEditor::setDiskState(const QDateTime &modified, qint64 size)
{
    m_diskModified = modified;
    m_diskSize = size;
    m_hasDiskState = true;
}

void TexEditor::clearDiskState()
{
    m_diskModified = QDateTime();
    m_diskSize = -1;
    m_hasDiskState = false;
}

int TexEditor::editorPointSize() const
{
    return m_pointSize;
}

void TexEditor::setEditorPointSize(int pointSize)
{
    const int clamped = qBound(kMinPointSize, pointSize, kMaxPointSize);
    if (clamped == m_pointSize && font().pointSize() == clamped)
        return;
    m_pointSize = clamped;
    QFont editorFont = font();
    editorFont.setPointSize(m_pointSize);
    setFont(editorFont);
    m_lineNumberArea->setFont(editorFont);
    setTabStopDistance(QFontMetricsF(editorFont).horizontalAdvance(QLatin1Char(' '))
                       * kTabStopSpaces);
    updateLineNumberAreaWidth(0);
    m_lineNumberArea->update();
    emit pointSizeChanged(m_pointSize);
}

void TexEditor::indentSelection()
{
    if (isReadOnly())
        return;
    QTextCursor cursor = textCursor();
    QTextDocument *doc = document();

    if (!cursor.hasSelection()) {
        const int column = cursor.positionInBlock();
        const int spaces = kIndentWidth - (column % kIndentWidth);
        cursor.insertText(QString(spaces, QLatin1Char(' ')));
        setTextCursor(cursor);
        return;
    }

    const int selectionStart = cursor.selectionStart();
    const int selectionEnd = cursor.selectionEnd();
    QTextBlock first = doc->findBlock(selectionStart);
    QTextBlock last = doc->findBlock(selectionEnd);
    if (last != first && selectionEnd == last.position())
        last = last.previous();

    const QString indent(kIndentWidth, QLatin1Char(' '));
    int lineCount = 0;
    QTextCursor edit(doc);
    edit.beginEditBlock();
    for (QTextBlock block = first; block.isValid(); block = block.next()) {
        QTextCursor lineCursor(block);
        lineCursor.movePosition(QTextCursor::StartOfBlock);
        lineCursor.insertText(indent);
        ++lineCount;
        if (block == last)
            break;
    }
    edit.endEditBlock();

    const int maxPosition = qMax(0, doc->characterCount() - 1);
    QTextCursor result(doc);
    result.setPosition(qMin(selectionStart + kIndentWidth, maxPosition));
    result.setPosition(qMin(selectionEnd + kIndentWidth * lineCount, maxPosition),
                       QTextCursor::KeepAnchor);
    setTextCursor(result);
}

void TexEditor::unindentSelection()
{
    if (isReadOnly())
        return;
    QTextCursor cursor = textCursor();
    QTextDocument *doc = document();

    const bool hasSelection = cursor.hasSelection();
    const int selectionStart = hasSelection ? cursor.selectionStart() : cursor.position();
    const int selectionEnd = hasSelection ? cursor.selectionEnd() : cursor.position();

    QTextBlock first = doc->findBlock(selectionStart);
    QTextBlock last = doc->findBlock(selectionEnd);
    if (hasSelection && last != first && selectionEnd == last.position())
        last = last.previous();

    QVector<LineEdit> edits;
    for (QTextBlock block = first; block.isValid(); block = block.next()) {
        const QString text = block.text();
        int remove = 0;
        if (text.startsWith(QLatin1Char('\t'))) {
            remove = 1;
        } else {
            while (remove < kIndentWidth && remove < text.size()
                   && text.at(remove) == QLatin1Char(' ')) {
                ++remove;
            }
        }
        if (remove > 0)
            edits.append({block.position(), remove});
        if (block == last)
            break;
    }

    if (edits.isEmpty())
        return;

    const auto removedBefore = [&edits](int position) {
        int removed = 0;
        for (const LineEdit &edit : edits) {
            if (edit.blockPosition + edit.removeLength <= position) {
                removed += edit.removeLength;
            } else if (edit.blockPosition < position) {
                removed += position - edit.blockPosition;
            }
        }
        return removed;
    };

    const int newStart = selectionStart - removedBefore(selectionStart);
    const int newEnd = selectionEnd - removedBefore(selectionEnd);

    QTextCursor edit(doc);
    edit.beginEditBlock();
    for (int i = edits.size() - 1; i >= 0; --i) {
        QTextCursor removeCursor(doc);
        removeCursor.setPosition(edits.at(i).blockPosition);
        removeCursor.setPosition(edits.at(i).blockPosition + edits.at(i).removeLength,
                                 QTextCursor::KeepAnchor);
        removeCursor.removeSelectedText();
    }
    edit.endEditBlock();

    const int maxPosition = qMax(0, doc->characterCount() - 1);
    QTextCursor result(doc);
    result.setPosition(qMin(newStart, maxPosition));
    if (hasSelection)
        result.setPosition(qMin(newEnd, maxPosition), QTextCursor::KeepAnchor);
    setTextCursor(result);
}

int TexEditor::lineNumberAreaWidth() const
{
    int digits = 1;
    int maximum = qMax(1, blockCount());
    while (maximum >= 10) {
        maximum /= 10;
        ++digits;
    }
    const qreal digitWidth = fontMetrics().horizontalAdvance(QLatin1Char('9'));
    return 18 + qCeil(digitWidth * digits);
}

void TexEditor::updateLineNumberAreaWidth(int /*newBlockCount*/)
{
    setViewportMargins(lineNumberAreaWidth(), 0, 0, 0);
}

void TexEditor::updateLineNumberArea(const QRect &rect, int dy)
{
    if (dy != 0)
        m_lineNumberArea->scroll(0, dy);
    else
        m_lineNumberArea->update(0, rect.y(), m_lineNumberArea->width(), rect.height());

    if (rect.contains(viewport()->rect()))
        updateLineNumberAreaWidth(0);
}

void TexEditor::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    const QRect contents = contentsRect();
    m_lineNumberArea->setGeometry(
        QRect(contents.left(), contents.top(), lineNumberAreaWidth(), contents.height()));
}

void TexEditor::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const int delta = event->angleDelta().y();
        if (delta > 0)
            setEditorPointSize(m_pointSize + 1);
        else if (delta < 0)
            setEditorPointSize(m_pointSize - 1);
        event->accept();
        return;
    }
    QPlainTextEdit::wheelEvent(event);
}

void TexEditor::keyPressEvent(QKeyEvent *event)
{
    const bool hasCommandModifier =
        (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) != 0;
    if (!hasCommandModifier && event->key() == Qt::Key_Tab) {
        indentSelection();
        event->accept();
        return;
    }
    if (!hasCommandModifier && event->key() == Qt::Key_Backtab) {
        unindentSelection();
        event->accept();
        return;
    }
    QPlainTextEdit::keyPressEvent(event);
}

void TexEditor::lineNumberAreaPaintEvent(QPaintEvent *event)
{
    QPainter painter(m_lineNumberArea);
    painter.fillRect(event->rect(), QColor(QStringLiteral("#f5f2eb")));
    painter.setPen(QColor(QStringLiteral("#e4ded1")));
    const int rightEdge = m_lineNumberArea->width() - 1;
    painter.drawLine(rightEdge, event->rect().top(), rightEdge, event->rect().bottom());

    QTextBlock block = firstVisibleBlock();
    int blockNumber = block.blockNumber();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + qRound(blockBoundingRect(block).height());
    const int currentLine = textCursor().blockNumber();

    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            const bool current = blockNumber == currentLine;
            painter.setPen(current ? QColor(QStringLiteral("#0b5ed7"))
                                   : QColor(QStringLiteral("#9a9387")));
            painter.drawText(0,
                             top,
                             m_lineNumberArea->width() - 8,
                             fontMetrics().height(),
                             Qt::AlignRight | Qt::AlignVCenter,
                             QString::number(blockNumber + 1));
        }
        block = block.next();
        top = bottom;
        bottom = top + qRound(blockBoundingRect(block).height());
        ++blockNumber;
    }
}

void TexEditor::highlightCurrentLine()
{
    QList<QTextEdit::ExtraSelection> selections;
    if (!isReadOnly()) {
        QTextEdit::ExtraSelection selection;
        selection.format.setBackground(QColor(QStringLiteral("#f5f0e4")));
        selection.format.setProperty(QTextFormat::FullWidthSelection, true);
        selection.cursor = textCursor();
        selection.cursor.clearSelection();
        selections.append(selection);
    }
    setExtraSelections(selections);
}
