#include "editor/TextFile.h"

#include <QTextCodec>

namespace {

LineEnding lineEndingFromCounts(int crlf, int lf, int cr)
{
    if (crlf > 0 && crlf >= lf)
        return LineEnding::CrLf;
    if (lf > 0)
        return LineEnding::Lf;
    if (cr > 0)
        return LineEnding::Cr;
    return LineEnding::Lf;
}

} // namespace

TextFileDecodeResult decodeTextFile(const QByteArray &bytes)
{
    TextFileDecodeResult result;
    QTextCodec *utf8 = QTextCodec::codecForName("UTF-8");

    QTextCodec *bomCodec = QTextCodec::codecForUtfText(bytes, nullptr);
    if (bomCodec) {
        result.hasBom = true;
        result.validUtf8 = true;
        result.text = bomCodec->toUnicode(bytes);
        if (result.text.startsWith(QChar(0xFEFF)))
            result.text.remove(0, 1);
    } else if (utf8) {
        QTextCodec::ConverterState state;
        result.text = utf8->toUnicode(bytes.constData(), bytes.size(), &state);
        result.validUtf8 = state.invalidChars == 0;
    } else {
        result.text = QString::fromLocal8Bit(bytes);
    }
    result.lineEnding = detectLineEnding(result.text);
    return result;
}

QString decodeBytesWithCodec(const QByteArray &bytes, const char *codecName)
{
    QTextCodec *codec = QTextCodec::codecForName(codecName);
    if (!codec)
        codec = QTextCodec::codecForLocale();
    return codec ? codec->toUnicode(bytes) : QString::fromLocal8Bit(bytes);
}

LineEnding detectLineEnding(const QString &text)
{
    int crlf = 0;
    int lf = 0;
    int cr = 0;
    const int length = text.size();
    for (int i = 0; i < length; ++i) {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('\r')) {
            if (i + 1 < length && text.at(i + 1) == QLatin1Char('\n')) {
                ++crlf;
                ++i;
            } else {
                ++cr;
            }
        } else if (ch == QLatin1Char('\n')) {
            ++lf;
        }
    }
    return lineEndingFromCounts(crlf, lf, cr);
}

QByteArray encodeTextFile(const QString &text, LineEnding lineEnding)
{
    QString output = text;
    if (lineEnding != LineEnding::Lf) {
        const QString replacement = lineEnding == LineEnding::CrLf
                                        ? QStringLiteral("\r\n")
                                        : QStringLiteral("\r");
        output.replace(QLatin1Char('\n'), replacement);
    }
    return output.toUtf8();
}
