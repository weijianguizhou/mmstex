#pragma once

#include "preview/PdfLayout.h"
#include "preview/PdfPageCache.h"

#include <QAbstractScrollArea>
#include <QHash>
#include <QSet>
#include <QSizeF>
#include <QString>
#include <QVector>

#include <functional>

class QEvent;
class QImage;
class QMouseEvent;
class QPainter;
class QPaintEvent;
class QResizeEvent;
class QVariantAnimation;

class PdfView final : public QAbstractScrollArea {
    Q_OBJECT

public:
    enum class ZoomMode {
        FitWidth,
        FitPage,
        Percent
    };

    explicit PdfView(QWidget *parent = nullptr);

    void setRenderCallback(std::function<int(int, double)> callback);

    // Pass keepPosition=true to preserve scroll position and reuse cached
    // images as placeholders (zoom, same-file reload). Pass false for a new
    // document to reset to the top and drop cached images.
    void setDocument(const QVector<QSizeF> &pageSizesPt, bool keepPosition = false);
    void clearDocument(const QString &placeholder = QString());
    bool hasDocument() const { return !m_pageSizes.isEmpty(); }
    int pageCount() const { return m_pageSizes.size(); }

    int currentPage() const { return m_currentPage; }
    double logicalScale() const { return m_scale; }
    ZoomMode zoomMode() const { return m_zoomMode; }
    int zoomPercent() const;
    QSizeF pageSizePt(int page) const;

    void setZoomMode(ZoomMode mode);
    void setZoomPercent(int percent);
    void setFitWidth();
    void setFitPage();
    void goToPage(int page);

    void highlightPdfRect(int page, const QRectF &rectPt, int durationMs = 1800);
    void clearHighlight();
    bool hasHighlight() const { return m_highlight.active; }

    QPointF viewOffset() const;
    QRectF pageContentRect(int page) const;
    QPointF viewportPointToPdfPoint(const QPointF &viewportPoint, int *page) const;
    static bool isValidPdfPoint(const QVector<QSizeF> &pageSizesPt, int page,
                                const QPointF &point);

signals:
    void currentPageChanged(int page);
    void zoomChanged();
    void pageDoubleClicked(int page, const QPointF &pdfPoint);

public slots:
    void supplyPage(int requestId, const QImage &image);
    void failPage(int requestId, const QString &error);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    bool viewportEvent(QEvent *event) override;

private:
    struct PendingRender {
        int page = -1;
        int token = -1;
    };
    struct Highlight {
        int page = -1;
        QRectF pdfRect;
        qreal opacity = 0.0;
        bool active = false;
    };

    void handleViewportResize();
    void updateLayout(bool keepPosition, int anchorPage, double anchorFrac);
    void updateScrollBars();
    void applyScale(double newScale, bool keepPosition);
    void bumpToken();
    double computeFitScale() const;
    QSizeF maxPageSizePt() const;
    int pageAtContentPoint(const QPointF &contentPoint) const;
    QRectF visibleContentRect() const;
    QSet<int> keepPages() const;
    double pageDistanceFromViewport(int page, const QRectF &visibleRect) const;
    void updateCurrentPage();
    void updateVisibleRendering();
    void evictCache();
    void requestPage(int page, const QRectF &visibleRect);
    qint64 failedKey(int page, int token) const;
    void drawPage(QPainter &painter, int page, const QRectF &viewRect);
    void drawHighlight(QPainter &painter);
    void scrollHighlightIntoView();
    QPointF contentOrigin() const;

    std::function<int(int, double)> m_renderCallback;
    QVector<QSizeF> m_pageSizes;
    QVector<QRectF> m_pageRects;
    QSizeF m_contentSize;
    QString m_placeholder;
    mmstex::pdf::PageCache m_cache;
    QHash<int, PendingRender> m_pending;
    QSet<int> m_pendingPages;
    QHash<qint64, QString> m_failed;
    int m_renderToken = 0;
    double m_scale = 1.0;
    ZoomMode m_zoomMode = ZoomMode::FitWidth;
    int m_zoomPercent = 100;
    int m_currentPage = 0;
    bool m_updatingScroll = false;
    bool m_inLayout = false;
    bool m_viewportResizePending = false;
    Highlight m_highlight;
    QVariantAnimation *m_highlightAnimation = nullptr;
};
