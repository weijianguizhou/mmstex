#pragma once

#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVector>
#include <QWidget>

class QComboBox;
class QImage;
class QLabel;
class QSpinBox;
class QToolButton;
class PdfView;

namespace mmstex::preview {
class PreviewClient;
}

class PreviewPanel final : public QWidget {
    Q_OBJECT

public:
    explicit PreviewPanel(mmstex::preview::PreviewClient *client,
                          QWidget *parent = nullptr);

    void openPdf(const QString &path);
    void setStaleNotice(bool stale);
    void showForwardHighlight(int pageOneBased, const QRectF &pdfRectPt,
                              int durationMs = 1800);
    void clearDocument(const QString &placeholder = QString());

    bool hasDocument() const;
    int pageCount() const;
    QString currentPdfPath() const { return m_loadedPath; }
    QString requestedPdfPath() const { return m_requestedPath; }
    PdfView *view() const { return m_view; }
    mmstex::preview::PreviewClient *client() const { return m_client; }

signals:
    void documentLoaded(const QString &path);
    void documentLoadFailed(const QString &path, const QString &error);
    void reverseSearchRequested(int pageOneBased, const QPointF &pdfPoint);

private slots:
    void onPdfLoaded(const QString &path, int generation,
                     const QVector<QSizeF> &pageSizes);
    void onPdfLoadFailed(const QString &path, int generation, const QString &error);
    void onPageRendered(int requestId, int page, const QImage &image);
    void onPageRenderFailed(int requestId, int page, const QString &error);
    void onHelperRestarting(const QString &reason);
    void onHelperFailed(const QString &error);
    void onViewCurrentPageChanged(int page);
    void onPageSpinChanged(int value);
    void onZoomComboChanged(int index);
    void onViewZoomChanged();

private:
    void setupUi();
    void updateBanner();
    void updatePageControls();
    void updateZoomTooltip();

    mmstex::preview::PreviewClient *m_client = nullptr;
    PdfView *m_view = nullptr;
    QLabel *m_banner = nullptr;
    QToolButton *m_prevButton = nullptr;
    QToolButton *m_nextButton = nullptr;
    QSpinBox *m_pageSpin = nullptr;
    QLabel *m_pageCountLabel = nullptr;
    QComboBox *m_zoomCombo = nullptr;

    QString m_requestedPath;
    QString m_loadedPath;
    QString m_loadError;
    QString m_restartNotice;
    bool m_staleNotice = false;
};
