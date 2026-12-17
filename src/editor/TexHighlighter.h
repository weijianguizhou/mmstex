#pragma once

#include <QSyntaxHighlighter>
#include <QTextCharFormat>

class QTextDocument;

// A lightweight, incremental lexical highlighter for TeX source. It deliberately
// does not expand macros or build a semantic AST. QSyntaxHighlighter feeds only
// changed blocks, and multi-line math/verbatim state is carried between blocks.
class TexHighlighter final : public QSyntaxHighlighter {
public:
    explicit TexHighlighter(QTextDocument *document = nullptr);

protected:
    void highlightBlock(const QString &text) override;

private:
    enum State {
        Normal = 0,
        InlineDollar,
        DisplayDollar,
        DisplayBracket,
        InlineParen,
        Verbatim
    };

    QTextCharFormat m_commandFormat;
    QTextCharFormat m_commentFormat;
    QTextCharFormat m_mathFormat;
    QTextCharFormat m_delimiterFormat;
    QTextCharFormat m_environmentFormat;
    QTextCharFormat m_verbatimFormat;
};

