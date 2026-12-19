#include "preview/PreviewClient.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcessEnvironment>
#include <QTimer>

namespace mmstex::preview {

namespace {

constexpr int kMaxConsecutiveFailures = 3;
constexpr int kRestartDelayMs = 200;
int g_serverCounter = 0;

} // namespace

PreviewClient::PreviewClient(QObject *parent)
    : QObject(parent)
{
    m_restartTimer = new QTimer(this);
    m_restartTimer->setSingleShot(true);
    m_restartTimer->setInterval(kRestartDelayMs);
    connect(m_restartTimer, &QTimer::timeout, this, &PreviewClient::onRestartTimeout);
}

PreviewClient::~PreviewClient()
{
    shutdown();
}

void PreviewClient::setHelperPath(const QString &path)
{
    m_helperPathOverride = QDir::toNativeSeparators(path);
}

QString PreviewClient::helperPath() const
{
    return resolveHelperPath();
}

QString PreviewClient::resolveHelperPath() const
{
    if (!m_helperPathOverride.isEmpty())
        return QDir::cleanPath(m_helperPathOverride);

    const QString fromEnv = qEnvironmentVariable("MMSTEX_PREVIEW_HELPER");
    if (!fromEnv.isEmpty())
        return QDir::cleanPath(fromEnv);

    const QString appDir = QCoreApplication::applicationDirPath();
    const QString staged = QDir(appDir).filePath(QStringLiteral("preview/MMSTexPreview.exe"));
    if (QFileInfo::exists(staged))
        return QDir::cleanPath(staged);
    const QString beside = QDir(appDir).filePath(QStringLiteral("MMSTexPreview.exe"));
    if (QFileInfo::exists(beside))
        return QDir::cleanPath(beside);
    return QDir::cleanPath(staged);
}

bool PreviewClient::ensureServer()
{
    if (m_server && m_server->isListening())
        return true;
    if (!m_server) {
        m_server = new QLocalServer(this);
        m_server->setSocketOptions(QLocalServer::UserAccessOption);
        connect(m_server, &QLocalServer::newConnection,
                this, &PreviewClient::onNewConnection);
    }
    if (m_serverName.isEmpty()) {
        m_serverName = QStringLiteral("mmstex-preview-%1-%2")
                           .arg(QCoreApplication::applicationPid())
                           .arg(++g_serverCounter);
    }
    QLocalServer::removeServer(m_serverName);
    if (!m_server->listen(m_serverName)) {
        const QString error = m_server->errorString();
        m_serverName.clear();
        if (!m_pdfPath.isEmpty()) {
            emit helperFailed(tr("无法启动预览服务：%1").arg(error));
        }
        return false;
    }
    return true;
}

void PreviewClient::startHelper()
{
    if (m_shuttingDown || m_helperAlive)
        return;
    if (!ensureServer())
        return;

    const QString helper = resolveHelperPath();
    if (helper.isEmpty() || !QFileInfo(helper).isFile()) {
        emit helperFailed(tr("找不到预览进程：%1")
                              .arg(QDir::toNativeSeparators(helper)));
        return;
    }

    if (!m_process) {
        m_process = new QProcess(this);
        connect(m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
                this, &PreviewClient::onProcessFinished);
        connect(m_process, &QProcess::errorOccurred,
                this, &PreviewClient::onProcessError);
    }

    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    const QFileInfo helperInfo(helper);
    const QDir helperDir(helperInfo.absolutePath());
    const QString fontsDir = helperDir.filePath(QStringLiteral("etc/fonts"));
    const QString fontsConf = QDir(fontsDir).filePath(QStringLiteral("fonts.conf"));
    if (QFileInfo::exists(fontsConf)) {
        environment.insert(QStringLiteral("FONTCONFIG_PATH"),
                           QDir::toNativeSeparators(fontsDir));
        environment.insert(QStringLiteral("FONTCONFIG_FILE"),
                           QDir::toNativeSeparators(fontsConf));
    }
    m_process->setProcessEnvironment(environment);
    m_process->setWorkingDirectory(helperDir.absolutePath());
    m_process->setProgram(helper);
    m_process->setArguments({QStringLiteral("--connect"), m_serverName});

    m_decoder.reset();
    m_helperAlive = true;
    m_process->start();
}

void PreviewClient::loadPdf(const QString &path)
{
    if (path.isEmpty())
        return;
    const QString cleanPath = QDir::cleanPath(path);
    m_shuttingDown = false;
    m_pdfPath = cleanPath;
    ++m_generation;
    m_failureCount = 0;
    m_documentReady = false;
    m_pageSizes.clear();
    m_outstandingRequests.clear();
    if (m_restartTimer)
        m_restartTimer->stop();

    if (m_helperAlive) {
        if (m_socket && m_socket->state() == QLocalSocket::ConnectedState)
            sendLoadPdf();
        return;
    }
    startHelper();
}

void PreviewClient::sendLoadPdf()
{
    if (!m_socket || m_socket->state() != QLocalSocket::ConnectedState)
        return;
    QJsonObject header;
    header.insert(QStringLiteral("type"), QStringLiteral("loadPdf"));
    header.insert(QStringLiteral("generation"), m_generation);
    header.insert(QStringLiteral("path"), m_pdfPath);
    sendFrame(header);
}

int PreviewClient::requestRender(int page, double scale)
{
    if (!m_helperAlive || !m_documentReady || !m_socket
        || m_socket->state() != QLocalSocket::ConnectedState)
        return -1;
    if (page < 0 || page >= m_pageSizes.size() || !(scale > 0.0) || !qIsFinite(scale))
        return -1;
    const int requestId = ++m_nextRequestId;
    m_outstandingRequests.insert(requestId);
    QJsonObject header;
    header.insert(QStringLiteral("type"), QStringLiteral("renderPage"));
    header.insert(QStringLiteral("requestId"), requestId);
    header.insert(QStringLiteral("page"), page);
    header.insert(QStringLiteral("scale"), scale);
    sendFrame(header);
    return requestId;
}

void PreviewClient::sendFrame(const QJsonObject &header, const QByteArray &payload)
{
    if (!m_socket || m_socket->state() != QLocalSocket::ConnectedState)
        return;
    m_socket->write(encodeFrame(header, payload));
    m_socket->flush();
}

void PreviewClient::onNewConnection()
{
    if (!m_server)
        return;
    while (m_server->hasPendingConnections()) {
        QLocalSocket *socket = m_server->nextPendingConnection();
        if (!socket)
            break;
        if (m_socket) {
            m_socket->disconnect(this);
            m_socket->abort();
            m_socket->deleteLater();
        }
        m_socket = socket;
        m_decoder.reset();
        connect(socket, &QLocalSocket::connected, this, &PreviewClient::onSocketConnected);
        connect(socket, &QLocalSocket::readyRead, this, &PreviewClient::onSocketReadyRead);
        connect(socket, &QLocalSocket::disconnected, this, &PreviewClient::onSocketDisconnected);
        if (socket->state() == QLocalSocket::ConnectedState)
            onSocketConnected();
    }
}

void PreviewClient::onSocketConnected()
{
    auto *socket = qobject_cast<QLocalSocket *>(sender());
    if (socket && socket != m_socket)
        return;
    if (!m_helperAlive)
        return;
    if (!m_pdfPath.isEmpty() && !m_documentReady)
        sendLoadPdf();
}

void PreviewClient::onSocketReadyRead()
{
    auto *socket = qobject_cast<QLocalSocket *>(sender());
    if (!socket || socket != m_socket)
        return;
    m_decoder.append(socket->readAll());
    while (true) {
        Frame frame;
        QString error;
        if (!m_decoder.next(&frame, &error)) {
            if (!error.isEmpty())
                handleHelperLost(tr("预览进程通信数据损坏：%1").arg(error));
            return;
        }
        handleFrame(frame);
        if (!m_socket)
            return;
    }
}

void PreviewClient::onSocketDisconnected()
{
    auto *socket = qobject_cast<QLocalSocket *>(sender());
    if (!socket || socket != m_socket)
        return;
    handleHelperLost(tr("预览进程连接已断开"));
}

void PreviewClient::onProcessFinished(int exitCode, QProcess::ExitStatus status)
{
    auto *process = qobject_cast<QProcess *>(sender());
    if (!process || process != m_process)
        return;
    if (m_shuttingDown || !m_helperAlive)
        return;
    const QString reason = status == QProcess::CrashExit
                               ? tr("预览进程异常终止")
                               : tr("预览进程已退出（代码 %1）").arg(exitCode);
    handleHelperLost(reason);
}

void PreviewClient::onProcessError(QProcess::ProcessError error)
{
    auto *process = qobject_cast<QProcess *>(sender());
    if (!process || process != m_process)
        return;
    if (m_shuttingDown || !m_helperAlive)
        return;
    if (error == QProcess::FailedToStart) {
        handleHelperLost(tr("无法启动预览进程：%1").arg(process->errorString()));
    } else if (error == QProcess::Crashed) {
        handleHelperLost(tr("预览进程崩溃"));
    }
}

void PreviewClient::onRestartTimeout()
{
    if (m_shuttingDown || m_helperAlive || m_pdfPath.isEmpty())
        return;
    startHelper();
}

void PreviewClient::handleHelperLost(const QString &reason)
{
    if (m_shuttingDown || !m_helperAlive)
        return;
    m_helperAlive = false;
    teardownHelper();
    m_documentReady = false;
    m_pageSizes.clear();
    m_outstandingRequests.clear();

    if (m_pdfPath.isEmpty())
        return;
    ++m_failureCount;
    if (m_failureCount >= kMaxConsecutiveFailures) {
        emit helperFailed(tr("%1（已连续失败 %2 次，预览已暂停；重新编译或正向搜索可重试）")
                              .arg(reason)
                              .arg(m_failureCount));
        return;
    }
    emit helperRestarting(reason);
    if (m_restartTimer)
        m_restartTimer->start();
}

void PreviewClient::teardownHelper()
{
    if (m_socket) {
        QLocalSocket *socket = m_socket;
        m_socket = nullptr;
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
    m_decoder.reset();
    if (m_process) {
        QProcess *process = m_process;
        m_process = nullptr;
        process->disconnect(this);
        if (process->state() != QProcess::NotRunning) {
            process->terminate();
            if (!process->waitForFinished(200)) {
                process->kill();
                process->waitForFinished(200);
            }
        }
        process->deleteLater();
    }
    m_helperAlive = false;
}

void PreviewClient::handleFrame(const Frame &frame)
{
    const QString type = frame.header.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("pdfLoaded")) {
        const int generation = frame.header.value(QStringLiteral("generation")).toInt();
        if (generation != m_generation)
            return;
        const QJsonArray pages = frame.header.value(QStringLiteral("pages")).toArray();
        QVector<QSizeF> sizes;
        sizes.reserve(pages.size());
        for (const QJsonValue &value : pages) {
            const QJsonObject page = value.toObject();
            const double width = page.value(QStringLiteral("width")).toDouble();
            const double height = page.value(QStringLiteral("height")).toDouble();
            if (!(width > 0.0) || !(height > 0.0) || !qIsFinite(width) || !qIsFinite(height)) {
                m_documentReady = false;
                emit pdfLoadFailed(m_pdfPath, generation,
                                   tr("PDF 页面尺寸无效"));
                return;
            }
            sizes.append(QSizeF(width, height));
        }
        if (sizes.isEmpty()) {
            m_documentReady = false;
            emit pdfLoadFailed(m_pdfPath, generation, tr("PDF 没有可显示的页面"));
            return;
        }
        m_pageSizes = sizes;
        m_documentReady = true;
        m_failureCount = 0;
        emit pdfLoaded(m_pdfPath, generation, m_pageSizes);
        return;
    }

    if (type == QLatin1String("pdfLoadFailed")) {
        const int generation = frame.header.value(QStringLiteral("generation")).toInt();
        if (generation != m_generation)
            return;
        m_documentReady = false;
        m_pageSizes.clear();
        QString error = frame.header.value(QStringLiteral("error")).toString();
        if (error.isEmpty())
            error = tr("无法加载 PDF");
        emit pdfLoadFailed(m_pdfPath, generation, error);
        return;
    }

    if (type == QLatin1String("renderPageResult")) {
        const int requestId = frame.header.value(QStringLiteral("requestId")).toInt();
        if (!m_outstandingRequests.remove(requestId))
            return;
        const int page = frame.header.value(QStringLiteral("page")).toInt();
        const int width = frame.header.value(QStringLiteral("width")).toInt();
        const int height = frame.header.value(QStringLiteral("height")).toInt();
        const int stride = frame.header.value(QStringLiteral("stride")).toInt();
        const qint64 expected = static_cast<qint64>(stride) * height;
        if (width <= 0 || height <= 0 || stride < width * 4
            || expected <= 0 || frame.payload.size() != expected) {
            emit pageRenderFailed(requestId, page, tr("渲染结果数据无效"));
            return;
        }
        QImage image(reinterpret_cast<const uchar *>(frame.payload.constData()),
                     width, height, stride, QImage::Format_ARGB32);
        if (image.isNull()) {
            emit pageRenderFailed(requestId, page, tr("渲染结果数据无效"));
            return;
        }
        emit pageRendered(requestId, page, image.copy());
        return;
    }

    if (type == QLatin1String("renderPageFailed")) {
        const int requestId = frame.header.value(QStringLiteral("requestId")).toInt();
        if (!m_outstandingRequests.remove(requestId))
            return;
        const int page = frame.header.value(QStringLiteral("page")).toInt();
        QString error = frame.header.value(QStringLiteral("error")).toString();
        if (error.isEmpty())
            error = tr("页面渲染失败");
        emit pageRenderFailed(requestId, page, error);
    }
}

void PreviewClient::shutdown()
{
    if (m_shuttingDown)
        return;
    m_shuttingDown = true;
    if (m_restartTimer)
        m_restartTimer->stop();
    if (m_socket && m_socket->state() == QLocalSocket::ConnectedState) {
        QJsonObject header;
        header.insert(QStringLiteral("type"), QStringLiteral("close"));
        m_socket->write(encodeFrame(header));
        m_socket->flush();
    }
    teardownHelper();
    if (m_server) {
        m_server->close();
    }
    if (!m_serverName.isEmpty()) {
        QLocalServer::removeServer(m_serverName);
        m_serverName.clear();
    }
    m_documentReady = false;
    m_outstandingRequests.clear();
}

} // namespace mmstex::preview
