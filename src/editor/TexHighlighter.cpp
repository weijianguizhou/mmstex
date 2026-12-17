#include "editor/TexHighlighter.h"

#include <QColor>
#include <QFont>
#include <QRegularExpression>
#include <QStringList>

namespace {

int findUnescapedDollar(const QString &text, int from, bool doubleDollar)
{
    for (int i = from; i < text.size(); ++i) {
        if (text.at(i) == QLatin1Char('\\')) {
            ++i; // Skip the escaped character (including \$ and \\).
            continue;
        }
        if (text.at(i) != QLatin1Char('$'))
            continue;
        if (!doubleDollar)
            return i;
        if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('$'))
            return i;
    }
    return -1;
}

int findControlSymbolClose(const QString &text, int from, QChar symbol)
{
    for (int i = from; i < text.size(); ++i) {
        if (text.at(i) != QLatin1Char('\\'))
            continue;
        if (i + 1 < text.size() && text.at(i + 1) == symbol)
            return i;
        ++i; // Skip the escaped character.
    }
    return -1;
}

} // namespace

TexHighlighter::TexHighlighter(QTextDocument *document)
    : QSyntaxHighlighter(document)
{
    m_commandFormat.setForeground(QColor(QStringLiteral("#0b5ed7")));
    m_commandFormat.setFontWeight(QFont::DemiBold);

    m_commentFormat.setForeground(QColor(QStringLiteral("#6b7280")));
    m_commentFormat.setFontItalic(true);

    m_mathFormat.setForeground(QColor(QStringLiteral("#7e22ce")));
    m_delimiterFormat.setForeground(QColor(QStringLiteral("#b45309")));
    m_delimiterFormat.setFontWeight(QFont::DemiBold);

    m_environmentFormat.setForeground(QColor(QStringLiteral("#0f766e")));
    m_environmentFormat.setFontWeight(QFont::DemiBold);

    m_verbatimFormat.setForeground(QColor(QStringLiteral("#57606a")));
    m_verbatimFormat.setBackground(QColor(QStringLiteral("#f2f0eb")));
}

void TexHighlighter::highlightBlock(const QString &text)
{
    static const QRegularExpression verbatimEnd(
        QStringLiteral(R"(\\end\{(?:verbatim\*?|lstlisting|Verbatim|minted)\})"));
    static const QStringList verbatimEnvironments = {
        QStringLiteral("verbatim"),
        QStringLiteral("verbatim*"),
        QStringLiteral("lstlisting"),
        QStringLiteral("Verbatim"),
        QStringLiteral("minted")
    };

    const int previous = previousBlockState();
    State state = (previous >= Normal && previous <= Verbatim)
                      ? static_cast<State>(previous)
                      : Normal;

    const int length = text.size();
    int i = 0;
    while (i < length) {
        if (state == Verbatim) {
            const QRegularExpressionMatch end = verbatimEnd.match(text, i);
            if (!end.hasMatch()) {
                setFormat(i, length - i, m_verbatimFormat);
                i = length;
                break;
            }
            if (end.capturedStart() > i)
                setFormat(i, end.capturedStart() - i, m_verbatimFormat);
            setFormat(end.capturedStart(), end.capturedLength(), m_commandFormat);
            i = end.capturedEnd();
            state = Normal;
            continue;
        }

        if (state != Normal) {
            int close = -1;
            int closeLength = 1;
            if (state == InlineDollar) {
                close = findUnescapedDollar(text, i, false);
            } else if (state == DisplayDollar) {
                close = findUnescapedDollar(text, i, true);
                closeLength = 2;
            } else if (state == DisplayBracket) {
                close = findControlSymbolClose(text, i, QLatin1Char(']'));
                closeLength = 2;
            } else if (state == InlineParen) {
                close = findControlSymbolClose(text, i, QLatin1Char(')'));
                closeLength = 2;
            }

            if (close < 0) {
                setFormat(i, length - i, m_mathFormat);
                i = length;
                break;
            }
            setFormat(i, close + closeLength - i, m_mathFormat);
            i = close + closeLength;
            state = Normal;
            continue;
        }

        const QChar ch = text.at(i);

        if (ch == QLatin1Char('%')) {
            setFormat(i, length - i, m_commentFormat);
            i = length;
            break;
        }

        if (ch == QLatin1Char('$')) {
            const bool display = (i + 1 < length && text.at(i + 1) == QLatin1Char('$'));
            const int delimiterLength = display ? 2 : 1;
            setFormat(i, delimiterLength, m_mathFormat);
            i += delimiterLength;
            state = display ? DisplayDollar : InlineDollar;
            continue;
        }

        if (ch == QLatin1Char('{') || ch == QLatin1Char('}')) {
            setFormat(i, 1, m_delimiterFormat);
            ++i;
            continue;
        }

        if (ch != QLatin1Char('\\')) {
            ++i;
            continue;
        }

        // A control sequence: either a control word (letters/@) or a single
        // control symbol such as \%, \\, \[ or \(.
        const int commandStart = i;
        ++i;
        if (i < length) {
            if (text.at(i).isLetter() || text.at(i) == QLatin1Char('@')) {
                while (i < length
                       && (text.at(i).isLetter() || text.at(i) == QLatin1Char('@'))) {
                    ++i;
                }
            } else {
                ++i;
            }
        }
        const QString command = text.mid(commandStart, i - commandStart);

        // \verb and \verb* consume their delimiter and literal body.
        if (command == QLatin1String("\\verb")) {
            int cursor = i;
            if (cursor < length && text.at(cursor) == QLatin1Char('*'))
                ++cursor;
            if (cursor < length) {
                const QChar delimiter = text.at(cursor);
                int end = text.indexOf(delimiter, cursor + 1);
                if (end < 0)
                    end = length - 1;
                setFormat(commandStart, end + 1 - commandStart, m_verbatimFormat);
                i = end + 1;
                continue;
            }
        }

        setFormat(commandStart, i - commandStart, m_commandFormat);

        if (command == QLatin1String("\\[")) {
            setFormat(commandStart, i - commandStart, m_mathFormat);
            state = DisplayBracket;
            continue;
        }
        if (command == QLatin1String("\\(")) {
            setFormat(commandStart, i - commandStart, m_mathFormat);
            state = InlineParen;
            continue;
        }

        if (command == QLatin1String("\\begin") && i < length
            && text.at(i) == QLatin1Char('{')) {
            const int closingBrace = text.indexOf(QLatin1Char('}'), i + 1);
            if (closingBrace > i) {
                const QString environment =
                    text.mid(i + 1, closingBrace - i - 1);
                setFormat(i, 1, m_delimiterFormat);
                setFormat(i + 1, environment.size(), m_environmentFormat);
                setFormat(closingBrace, 1, m_delimiterFormat);
                i = closingBrace + 1;
                if (verbatimEnvironments.contains(environment)) {
                    state = Verbatim;
                    continue;
                }
            }
        }
    }

    setCurrentBlockState(static_cast<int>(state));
}
