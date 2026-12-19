#include "preview/PreviewProtocol.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSizeF>
#include <QTimer>
#include <QVector>

#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-global.h>
#include <poppler/cpp/poppler-image.h>
#include <poppler/cpp/poppler-page-renderer.h>
#include <poppler/cpp/poppler-page.h>

#include <memory>
#include <string>
#include <utility>

namespace {

constexpr int kMaxRenderDimension = 8064;
constexpr qint64 kMaxRenderPixels = 31LL * 1024 * 1024;
constexpr qint64 kMaxPdfBytes = 512LL * 1024 * 1024;

QString g_popplerError;

void capturePopplerError(const std::string &message, void *)
{
    const QString text = QString::fromStdString(message).trimmed();
    if (!text.isEmpty()) {
        if (!g_popplerError.isEmpty())
            g_popplerError += QLatin1Char('\n');
        g_popplerError += text;
    }
}

QString takePopplerError(const QString &fallback)
{
    const QString error = g_popplerError.isEmpty() ? fallback : g_popplerError;
    g_popplerError.clear();
    return error;
}

} // namespace

class PreviewHelper final : public QObject {
    Q_OBJECT

public:
    explicit PreviewHelper(QString serverName, QObject *parent = nullptr)
        : QObject(parent)
        , m_serverName(std::move(serverName))
    {
        connect(&m_socket, &QLocalSocket::connected, this, &PreviewHelper::onConnected);
        connect(&m_socket, &QLocalSocket::readyRead, this, &PreviewHelper::onReadyRead);
        connect(&m_socket, &QLocalSocket::disconnected, this, &PreviewHelper::onDisconnected);
        connect(&m_socket, &QLocalSocket::errorOccurred, this, &PreviewHelper::onError);
    }

    void start()
    {
        m_retryTimer.setInterval(100);
        connect(&m_retryTimer, &QTimer::timeout, this, &PreviewHelper::tryConnect);
        tryConnect();
    }

private slots:
    void tryConnect()
    {
        if (m_socket.state() != QLocalSocket::UnconnectedState)
            return;
        m_socket.connectToServer(m_serverName);
        if (m_socket.waitForConnected(150)) {
            m_retryTimer.stop();
            return;
        }
        if (++m_connectAttempts >= 50) {
            m_retryTimer.stop();
            QCoreApplication::exit(3);
            return;
        }
        m_retryTimer.start();
    }

    void onConnected()
    {
        m_retryTimer.stop();
        m_connected = true;
    }

    void onReadyRead()
    {
        m_decoder.append(m_socket.readAll());
        while (true) {
            mmstex::preview::Frame frame;
            QString error;
            if (!m_decoder.next(&frame, &error)) {
                if (!error.isEmpty())
                    QCoreApplication::exit(4);
                return;
            }
            handleFrame(frame);
            if (m_socket.state() != QLocalSocket::ConnectedState)
                return;
        }
    }

    void onDisconnected()
    {
        QCoreApplication::quit();
    }

    void onError(QLocalSocket::LocalSocketError error)
    {
        if (error == QLocalSocket::PeerClosedError || m_connected)
            QCoreApplication::quit();
    }

private:
    void sendFrame(const QJsonObject &header, const QByteArray &payload = {})
    {
        if (m_socket.state() != QLocalSocket::ConnectedState)
            return;
        m_socket.write(mmstex::preview::encodeFrame(header, payload));
        m_socket.flush();
    }

    void handleFrame(const mmstex::preview::Frame &frame)
    {
        const QString type = frame.header.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("loadPdf")) {
            handleLoadPdf(frame.header);
        } else if (type == QLatin1String("renderPage")) {
            handleRenderPage(frame.header);
        } else if (type == QLatin1String("close")) {
            QCoreApplication::quit();
        }
    }

    void handleLoadPdf(const QJsonObject &header)
    {
        const int generation = header.value(QStringLiteral("generation")).toInt();
        const QString path = header.value(QStringLiteral("path")).toString();
        m_document.reset();
        m_pdfBytes.clear();
        m_pageSizes.clear();
        g_popplerError.clear();

        auto fail = [this, generation](const QString &message) {
            QJsonObject response;
            response.insert(QStringLiteral("type"), QStringLiteral("pdfLoadFailed"));
            response.insert(QStringLiteral("generation"), generation);
            response.insert(QStringLiteral("error"), message);
            sendFrame(response);
        };

        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            fail(QStringLiteral("无法读取 PDF 文件：%1").arg(file.errorString()));
            return;
        }
        if (file.size() <= 0) {
            fail(QStringLiteral("PDF 文件为空"));
            return;
        }
        if (file.size() > kMaxPdfBytes) {
            fail(QStringLiteral("PDF 文件过大，无法预览"));
            return;
        }
        m_pdfBytes = file.readAll();
        const int expectedSize = static_cast<int>(file.size());
        file.close();
        if (m_pdfBytes.size() != expectedSize) {
            fail(QStringLiteral("读取 PDF 文件不完整"));
            return;
        }

        std::unique_ptr<poppler::document> document(poppler::document::load_from_raw_data(
            m_pdfBytes.constData(), m_pdfBytes.size()));
        if (!document) {
            fail(takePopplerError(QStringLiteral("PDF 解析失败")));
            return;
        }
        if (document->is_locked()) {
            document->unlock(std::string(), std::string());
        }
        if (document->is_locked()) {
            fail(QStringLiteral("PDF 已加密，无法预览"));
            return;
        }
        const int pageCount = document->pages();
        if (pageCount <= 0) {
            fail(QStringLiteral("PDF 没有可显示的页面"));
            return;
        }

        QJsonArray pages;
        QVector<QSizeF> sizes;
        sizes.reserve(pageCount);
        for (int i = 0; i < pageCount; ++i) {
            std::unique_ptr<poppler::page> page(document->create_page(i));
            if (!page) {
                fail(QStringLiteral("无法读取第 %1 页").arg(i + 1));
                return;
            }
            const poppler::rectf rect = page->page_rect(poppler::crop_box);
            double width = rect.width();
            double height = rect.height();
            if (!(width > 0.0) || !(height > 0.0)) {
                fail(QStringLiteral("第 %1 页尺寸无效").arg(i + 1));
                return;
            }
            const poppler::page::orientation_enum orientation = page->orientation();
            if ((orientation == poppler::page::landscape
                 || orientation == poppler::page::seascape)
                && height > width) {
                std::swap(width, height);
            } else if ((orientation == poppler::page::portrait
                        || orientation == poppler::page::upside_down)
                       && width > height) {
                std::swap(width, height);
            }
            sizes.append(QSizeF(width, height));
            QJsonObject entry;
            entry.insert(QStringLiteral("width"), width);
            entry.insert(QStringLiteral("height"), height);
            pages.append(entry);
        }

        m_document = std::move(document);
        m_pageSizes = sizes;
        QJsonObject response;
        response.insert(QStringLiteral("type"), QStringLiteral("pdfLoaded"));
        response.insert(QStringLiteral("generation"), generation);
        response.insert(QStringLiteral("pageCount"), pageCount);
        response.insert(QStringLiteral("pages"), pages);
        sendFrame(response);
    }

    void handleRenderPage(const QJsonObject &header)
    {
        const int requestId = header.value(QStringLiteral("requestId")).toInt();
        const int pageIndex = header.value(QStringLiteral("page")).toInt();
        const double scale = header.value(QStringLiteral("scale")).toDouble();

        auto fail = [this, requestId, pageIndex](const QString &message) {
            QJsonObject response;
            response.insert(QStringLiteral("type"), QStringLiteral("renderPageFailed"));
            response.insert(QStringLiteral("requestId"), requestId);
            response.insert(QStringLiteral("page"), pageIndex);
            response.insert(QStringLiteral("error"), message);
            sendFrame(response);
        };

        if (!m_document) {
            fail(QStringLiteral("尚未加载 PDF"));
            return;
        }
        if (pageIndex < 0 || pageIndex >= m_pageSizes.size()) {
            fail(QStringLiteral("页码超出范围"));
            return;
        }
        if (!(scale > 0.0) || !qIsFinite(scale) || scale > 64.0) {
            fail(QStringLiteral("无效的渲染缩放"));
            return;
        }

        const QSizeF pagePt = m_pageSizes.at(pageIndex);
        const double pixelWidth = pagePt.width() * scale;
        const double pixelHeight = pagePt.height() * scale;
        if (pixelWidth > kMaxRenderDimension || pixelHeight > kMaxRenderDimension
            || pixelWidth * pixelHeight > static_cast<double>(kMaxRenderPixels)) {
            fail(QStringLiteral("页面渲染尺寸过大，请降低缩放比例"));
            return;
        }

        std::unique_ptr<poppler::page> page(m_document->create_page(pageIndex));
        if (!page) {
            fail(QStringLiteral("无法读取页面"));
            return;
        }

        g_popplerError.clear();
        poppler::page_renderer renderer;
        renderer.set_render_hint(poppler::page_renderer::antialiasing, true);
        renderer.set_render_hint(poppler::page_renderer::text_antialiasing, true);
        renderer.set_render_hint(poppler::page_renderer::text_hinting, true);
        renderer.set_image_format(poppler::image::format_argb32);
        const double dpi = 72.0 * scale;
        const poppler::image image = renderer.render_page(page.get(), dpi, dpi);
        if (!image.is_valid() || image.format() != poppler::image::format_argb32
            || image.width() <= 0 || image.height() <= 0) {
            fail(takePopplerError(QStringLiteral("页面渲染失败")));
            return;
        }

        const int stride = image.bytes_per_row();
        const qint64 payloadSize = static_cast<qint64>(stride) * image.height();
        if (stride < image.width() * 4 || payloadSize <= 0
            || payloadSize > mmstex::preview::kMaxPayloadBytes) {
            fail(QStringLiteral("渲染结果尺寸无效"));
            return;
        }

        QJsonObject response;
        response.insert(QStringLiteral("type"), QStringLiteral("renderPageResult"));
        response.insert(QStringLiteral("requestId"), requestId);
        response.insert(QStringLiteral("page"), pageIndex);
        response.insert(QStringLiteral("width"), image.width());
        response.insert(QStringLiteral("height"), image.height());
        response.insert(QStringLiteral("stride"), stride);
        sendFrame(response,
                  QByteArray(image.const_data(), static_cast<int>(payloadSize)));
    }

    QString m_serverName;
    QLocalSocket m_socket;
    mmstex::preview::FrameDecoder m_decoder;
    QTimer m_retryTimer;
    int m_connectAttempts = 0;
    bool m_connected = false;

    QByteArray m_pdfBytes;
    std::unique_ptr<poppler::document> m_document;
    QVector<QSizeF> m_pageSizes;
};

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("MMSTexPreview"));

    QString serverName;
    const QStringList arguments = QCoreApplication::arguments();
    for (int i = 1; i < arguments.size(); ++i) {
        if (arguments.at(i) == QLatin1String("--connect") && i + 1 < arguments.size())
            serverName = arguments.at(++i);
    }
    if (serverName.isEmpty())
        return 2;

    const QString appDir = QCoreApplication::applicationDirPath();
    const QString fontsDir = QDir(appDir).filePath(QStringLiteral("etc/fonts"));
    if (QFileInfo::exists(QDir(fontsDir).filePath(QStringLiteral("fonts.conf")))) {
        qputenv("FONTCONFIG_PATH", QDir::toNativeSeparators(fontsDir).toLocal8Bit());
        qputenv("FONTCONFIG_FILE",
                QDir::toNativeSeparators(QDir(fontsDir).filePath(
                                             QStringLiteral("fonts.conf")))
                    .toLocal8Bit());
    }
    const QString popplerDataDir = QDir(appDir).filePath(QStringLiteral("share/poppler"));
    if (QFileInfo::exists(popplerDataDir))
        poppler::set_data_dir(QDir::toNativeSeparators(popplerDataDir).toStdString());
    poppler::set_debug_error_function(&capturePopplerError, nullptr);

    PreviewHelper helper(serverName);
    helper.start();
    return application.exec();
}

#include "PreviewHelperMain.moc"
