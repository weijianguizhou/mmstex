#include "preview/PreviewProtocol.h"

#include <QJsonDocument>
#include <QJsonParseError>

namespace mmstex::preview {

namespace {

quint32 readBigEndian32(const char *data)
{
    const auto *bytes = reinterpret_cast<const unsigned char *>(data);
    return (static_cast<quint32>(bytes[0]) << 24)
           | (static_cast<quint32>(bytes[1]) << 16)
           | (static_cast<quint32>(bytes[2]) << 8)
           | static_cast<quint32>(bytes[3]);
}

void appendBigEndian32(QByteArray &output, quint32 value)
{
    output.append(static_cast<char>((value >> 24) & 0xff));
    output.append(static_cast<char>((value >> 16) & 0xff));
    output.append(static_cast<char>((value >> 8) & 0xff));
    output.append(static_cast<char>(value & 0xff));
}

} // namespace

QByteArray encodeFrame(const QJsonObject &header, const QByteArray &payload)
{
    const QByteArray headerBytes = QJsonDocument(header).toJson(QJsonDocument::Compact);
    QByteArray frame;
    frame.reserve(8 + headerBytes.size() + payload.size());
    appendBigEndian32(frame, static_cast<quint32>(headerBytes.size()));
    appendBigEndian32(frame, static_cast<quint32>(payload.size()));
    frame.append(headerBytes);
    frame.append(payload);
    return frame;
}

void FrameDecoder::append(const QByteArray &bytes)
{
    if (bytes.isEmpty())
        return;
    if (m_offset > 0 && m_offset >= m_buffer.size()) {
        m_buffer.clear();
        m_offset = 0;
    } else if (m_offset > 64 * 1024 && m_offset * 2 >= m_buffer.size()) {
        m_buffer.remove(0, m_offset);
        m_offset = 0;
    }
    m_buffer.append(bytes);
}

bool FrameDecoder::next(Frame *frame, QString *error)
{
    if (error)
        error->clear();
    const int available = m_buffer.size() - m_offset;
    if (available < 8)
        return false;

    const char *base = m_buffer.constData() + m_offset;
    const quint32 headerLength = readBigEndian32(base);
    const quint32 payloadLength = readBigEndian32(base + 4);
    if (headerLength == 0 || headerLength > kMaxHeaderBytes
        || payloadLength > kMaxPayloadBytes) {
        if (error)
            *error = QStringLiteral("无效的预览帧头长度");
        reset();
        return false;
    }

    const qint64 total = 8 + static_cast<qint64>(headerLength)
                         + static_cast<qint64>(payloadLength);
    if (available < total)
        return false;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray(base + 8, static_cast<int>(headerLength)), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error)
            *error = QStringLiteral("无效的预览帧 JSON 头");
        reset();
        return false;
    }

    if (frame) {
        frame->header = document.object();
        frame->payload = QByteArray(base + 8 + headerLength, static_cast<int>(payloadLength));
    }
    m_offset += static_cast<int>(total);
    if (m_offset == m_buffer.size()) {
        m_buffer.clear();
        m_offset = 0;
    }
    return true;
}

void FrameDecoder::reset()
{
    m_buffer.clear();
    m_offset = 0;
}

int FrameDecoder::bufferedBytes() const
{
    return m_buffer.size() - m_offset;
}

bool decodeFrames(const QByteArray &bytes, QVector<Frame> *frames, QString *error)
{
    FrameDecoder decoder;
    decoder.append(bytes);
    while (true) {
        Frame frame;
        QString frameError;
        if (!decoder.next(&frame, &frameError)) {
            if (!frameError.isEmpty()) {
                if (error)
                    *error = frameError;
                return false;
            }
            break;
        }
        if (frames)
            frames->append(std::move(frame));
    }
    if (decoder.bufferedBytes() != 0) {
        if (error)
            *error = QStringLiteral("预览帧不完整");
        return false;
    }
    if (error)
        error->clear();
    return true;
}

} // namespace mmstex::preview
