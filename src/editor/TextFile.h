#pragma once

#include <QByteArray>
#include <QString>

enum class LineEnding {
    Lf,
    CrLf,
    Cr
};

struct TextFileDecodeResult {
    QString text;
    LineEnding lineEnding = LineEnding::Lf;
    bool hasBom = false;
    // False only when there is no BOM and the bytes are not valid UTF-8.
    bool validUtf8 = true;
};

// Decodes a text file; byte order marks select UTF-8/16/32, otherwise the
// bytes must be valid UTF-8 to keep the default path lossless.
TextFileDecodeResult decodeTextFile(const QByteArray &bytes);
QString decodeBytesWithCodec(const QByteArray &bytes, const char *codecName);
LineEnding detectLineEnding(const QString &text);
QByteArray encodeTextFile(const QString &text, LineEnding lineEnding);
