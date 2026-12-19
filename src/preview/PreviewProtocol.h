#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

namespace mmstex::preview {

// Frame layout on the local socket:
//   [4 bytes BE header length][4 bytes BE payload length][UTF-8 JSON header][payload]
constexpr quint32 kMaxHeaderBytes = 4u * 1024u * 1024u;
constexpr quint32 kMaxPayloadBytes = 256u * 1024u * 1024u;

struct Frame {
    QJsonObject header;
    QByteArray payload;
};

QByteArray encodeFrame(const QJsonObject &header, const QByteArray &payload = {});

class FrameDecoder {
public:
    void append(const QByteArray &bytes);
    // Returns true when a complete frame was extracted. Returns false when more
    // bytes are needed or the stream is invalid; `error` is non-empty only for
    // an invalid stream (the buffered data is dropped in that case).
    bool next(Frame *frame, QString *error = nullptr);
    void reset();
    int bufferedBytes() const;

private:
    QByteArray m_buffer;
    int m_offset = 0;
};

bool decodeFrames(const QByteArray &bytes, QVector<Frame> *frames, QString *error = nullptr);

} // namespace mmstex::preview
