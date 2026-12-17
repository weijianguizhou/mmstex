#include "editor/TexEditor.h"

#include "editor/TexHighlighter.h"

#include <QColor>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <QPalette>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QTextBlock>
#include <QtMath>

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
    editorFont.setPointSize(11);
    editorFont.setStyleHint(QFont::Monospace);
    setFont(editorFont);

    setFrameShape(QFrame::NoFrame);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setTabStopDistance(QFontMetricsF(editorFont).horizontalAdvance(QLatin1Char(' ')) * 4.0);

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

