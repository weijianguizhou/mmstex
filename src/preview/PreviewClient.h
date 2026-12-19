#pragma once

#include "preview/PreviewProtocol.h"

#include <QImage>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QSizeF>
#include <QString>
#include <QVector>

class QJsonObject;
class QLocalServer;
class QLocalSocket;
class QTimer;

namespace mmstex::preview {

class PreviewClient final : public QObject {
    Q_OBJECT

public:
    explicit PreviewClient(QObject *parent = nullptr);
    ~PreviewClient() override;

    void setHelperPath(const QString &path);
    QString helperPath() const;

    QString pdfPath() const { return m_pdfPath; }
    bool isPdfLoaded() const { return m_documentReady; }
    int pageCount() const { return m_pageSizes.size(); }

    void loadPdf(const QString &path);
    int requestRender(int page, double scale);
    void shutdown();

signals:
    void pdfLoaded(const QString &path, int generation, const QVector<QSizeF> &pageSizes);
    void pdfLoadFailed(const QString &path, int generation, const QString &error);
    void pageRendered(int requestId, int page, const QImage &image);
    void pageRenderFailed(int requestId, int page, const QString &error);
    void helperRestarting(const QString &reason);
    void helperFailed(const QString &error);

private slots:
    void onNewConnection();
    void onSocketConnected();
    void onSocketReadyRead();
    void onSocketDisconnected();
    void onProcessFinished(int exitCode, QProcess::ExitStatus status);
    void onProcessError(QProcess::ProcessError error);
    void onRestartTimeout();

private:
    void startHelper();
    bool ensureServer();
    void sendFrame(const QJsonObject &header, const QByteArray &payload = {});
    void sendLoadPdf();
    void handleFrame(const Frame &frame);
    void handleHelperLost(const QString &reason);
    void teardownHelper();
    QString resolveHelperPath() const;

    QLocalServer *m_server = nullptr;
    QString m_serverName;
    QLocalSocket *m_socket = nullptr;
    QProcess *m_process = nullptr;
    QTimer *m_restartTimer = nullptr;
    FrameDecoder m_decoder;

    QString m_helperPathOverride;
    QString m_pdfPath;
    QVector<QSizeF> m_pageSizes;
    QSet<int> m_outstandingRequests;
    int m_generation = 0;
    int m_nextRequestId = 0;
    int m_failureCount = 0;
    bool m_helperAlive = false;
    bool m_documentReady = false;
    bool m_shuttingDown = false;
};

} // namespace mmstex::preview
