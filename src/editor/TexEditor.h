#pragma once

#include "editor/TextFile.h"

#include <QDateTime>
#include <QPlainTextEdit>

class LineNumberArea;
class TexHighlighter;
class QKeyEvent;
class QPaintEvent;
class QResizeEvent;
class QWheelEvent;

class TexEditor final : public QPlainTextEdit {
    Q_OBJECT

public:
    explicit TexEditor(QWidget *parent = nullptr);

    QString filePath() const;
    void setFilePath(const QString &path);
    QString untitledName() const;
    void setUntitledName(const QString &name);

    LineEnding lineEnding() const;
    void setLineEnding(LineEnding lineEnding);

    bool hasDiskState() const;
    QDateTime diskModified() const;
    qint64 diskSize() const;
    void setDiskState(const QDateTime &modified, qint64 size);
    void clearDiskState();

    int editorPointSize() const;
    void setEditorPointSize(int pointSize);

    void indentSelection();
    void unindentSelection();

    int lineNumberAreaWidth() const;
    void lineNumberAreaPaintEvent(QPaintEvent *event);

signals:
    void pointSizeChanged(int pointSize);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void updateLineNumberAreaWidth(int newBlockCount);
    void updateLineNumberArea(const QRect &rect, int dy);
    void highlightCurrentLine();

    LineNumberArea *m_lineNumberArea = nullptr;
    TexHighlighter *m_highlighter = nullptr;
    QString m_filePath;
    QString m_untitledName;
    LineEnding m_lineEnding = LineEnding::Lf;
    QDateTime m_diskModified;
    qint64 m_diskSize = -1;
    bool m_hasDiskState = false;
    int m_pointSize = 11;
};
