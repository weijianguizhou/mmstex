#pragma once

#include <QPlainTextEdit>

class LineNumberArea;
class TexHighlighter;
class QPaintEvent;
class QResizeEvent;

class TexEditor final : public QPlainTextEdit {
    Q_OBJECT

public:
    explicit TexEditor(QWidget *parent = nullptr);

    QString filePath() const;
    void setFilePath(const QString &path);
    QString untitledName() const;
    void setUntitledName(const QString &name);

    int lineNumberAreaWidth() const;
    void lineNumberAreaPaintEvent(QPaintEvent *event);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void updateLineNumberAreaWidth(int newBlockCount);
    void updateLineNumberArea(const QRect &rect, int dy);
    void highlightCurrentLine();

    LineNumberArea *m_lineNumberArea = nullptr;
    TexHighlighter *m_highlighter = nullptr;
    QString m_filePath;
    QString m_untitledName;
};

