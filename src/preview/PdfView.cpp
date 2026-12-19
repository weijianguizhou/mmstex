#include "preview/PdfView.h"

#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QTimer>
#include <QVariantAnimation>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kMaxRenderDimension = 8064;
constexpr qint64 kMaxRenderPixels = 31LL * 1024 * 1024;

struct LayoutAnchor {
    int page = 0;
    double fraction = 0.0;
};

LayoutAnchor captureAnchor(const QVector<QRectF> &rects, double topY, int fallbackPage)
{
    LayoutAnchor anchor;
    if (rects.isEmpty())
        return anchor;
    int chosen = -1;
    for (int i = 0; i < rects.size(); ++i) {
        const QRectF &rect = rects.at(i);
        if (topY >= rect.top() - mmstex::pdf::kPageGap / 2.0
            && topY <= rect.bottom() + mmstex::pdf::kPageGap / 2.0) {
            chosen = i;
            break;
        }
    }
    if (chosen < 0) {
        double best = 1e300;
        for (int i = 0; i < rects.size(); ++i) {
            const QRectF &rect = rects.at(i);
            const double distance = topY < rect.top() ? rect.top() - topY
                                   : (topY > rect.bottom() ? topY - rect.bottom() : 0.0);
            if (distance < best) {
                best = distance;
                chosen = i;
            }
        }
    }
    if (chosen < 0)
        chosen = qBound(0, fallbackPage, rects.size() - 1);
    anchor.page = chosen;
    const QRectF &rect = rects.at(chosen);
    anchor.fraction = rect.height() > 0.0
                          ? qBound(0.0, (topY - rect.top()) / rect.height(), 1.0)
                          : 0.0;
    return anchor;
}

} // namespace

PdfView::PdfView(QWidget *parent)
    : QAbstractScrollArea(parent)
    , m_placeholder(tr("尚未编译或加载 PDF"))
{
    setObjectName(QStringLiteral("pdfView"));
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(160, 160);

    m_highlightAnimation = new QVariantAnimation(this);
    m_highlightAnimation->setEasingCurve(QEasingCurve::InQuad);
    connect(m_highlightAnimation, &QVariantAnimation::valueChanged,
            this, [this](const QVariant &value) {
                m_highlight.opacity = value.toReal();
                viewport()->update();
            });
    connect(m_highlightAnimation, &QVariantAnimation::finished, this, [this] {
        m_highlight.active = false;
        m_highlight.opacity = 0.0;
        viewport()->update();
    });
}

void PdfView::setRenderCallback(std::function<int(int, double)> callback)
{
    m_renderCallback = std::move(callback);
}

QPointF PdfView::contentOrigin() const
{
    return QPointF(qMax(0.0, (viewport()->width() - m_contentSize.width()) / 2.0),
                   qMax(0.0, (viewport()->height() - m_contentSize.height()) / 2.0));
}

QPointF PdfView::viewOffset() const
{
    const QPointF origin = contentOrigin();
    return QPointF(horizontalScrollBar()->value() - origin.x(),
                   verticalScrollBar()->value() - origin.y());
}

QRectF PdfView::visibleContentRect() const
{
    const QPointF offset = viewOffset();
    return QRectF(offset, QSizeF(viewport()->size()));
}

QRectF PdfView::pageContentRect(int page) const
{
    if (page < 0 || page >= m_pageRects.size())
        return QRectF();
    return m_pageRects.at(page);
}

QSizeF PdfView::pageSizePt(int page) const
{
    if (page < 0 || page >= m_pageSizes.size())
        return QSizeF();
    return m_pageSizes.at(page);
}

QSizeF PdfView::maxPageSizePt() const
{
    double width = 0.0;
    double height = 0.0;
    for (const QSizeF &size : m_pageSizes) {
        width = qMax(width, size.width());
        height = qMax(height, size.height());
    }
    return QSizeF(width, height);
}

double PdfView::computeFitScale() const
{
    switch (m_zoomMode) {
    case ZoomMode::FitWidth: {
        const QSizeF maxSize = maxPageSizePt();
        return mmstex::pdf::fitWidthScale(viewport()->width(), maxSize.width());
    }
    case ZoomMode::FitPage: {
        const QSizeF maxSize = maxPageSizePt();
        return mmstex::pdf::fitPageScale(QSizeF(viewport()->size()), maxSize);
    }
    case ZoomMode::Percent:
        return mmstex::pdf::percentScale(m_zoomPercent);
    }
    return 1.0;
}

void PdfView::bumpToken()
{
    ++m_renderToken;
    m_pending.clear();
    m_pendingPages.clear();
    m_failed.clear();
}

void PdfView::updateScrollBars()
{
    const QSize viewportSize = viewport()->size();
    const int rangeX = qMax(0, qCeil(m_contentSize.width()) - viewportSize.width());
    const int rangeY = qMax(0, qCeil(m_contentSize.height()) - viewportSize.height());
    m_updatingScroll = true;
    horizontalScrollBar()->setRange(0, rangeX);
    horizontalScrollBar()->setSingleStep(qMax(20, viewportSize.width() / 10));
    horizontalScrollBar()->setPageStep(qMax(1, viewportSize.width()));
    verticalScrollBar()->setRange(0, rangeY);
    verticalScrollBar()->setSingleStep(qMax(20, viewportSize.height() / 10));
    verticalScrollBar()->setPageStep(qMax(1, viewportSize.height()));
    m_updatingScroll = false;
}

void PdfView::updateLayout(bool keepPosition, int anchorPage, double anchorFrac)
{
    m_inLayout = true;
    m_pageRects = mmstex::pdf::layoutPages(m_pageSizes, m_scale);
    m_contentSize = mmstex::pdf::contentSizeFor(m_pageRects);
    updateScrollBars();

    m_updatingScroll = true;
    if (keepPosition && !m_pageRects.isEmpty()) {
        const int page = qBound(0, anchorPage, m_pageRects.size() - 1);
        const QRectF &rect = m_pageRects.at(page);
        const double targetTop = rect.top() + anchorFrac * rect.height();
        const QPointF origin = contentOrigin();
        const int value = qRound(targetTop + origin.y());
        horizontalScrollBar()->setValue(horizontalScrollBar()->minimum());
        verticalScrollBar()->setValue(qBound(verticalScrollBar()->minimum(), value,
                                             verticalScrollBar()->maximum()));
    } else {
        horizontalScrollBar()->setValue(horizontalScrollBar()->minimum());
        verticalScrollBar()->setValue(verticalScrollBar()->minimum());
    }
    m_updatingScroll = false;
    m_inLayout = false;

    if (m_pageSizes.isEmpty())
        m_currentPage = 0;
    else
        m_currentPage = qBound(0, m_currentPage, m_pageSizes.size() - 1);
    updateCurrentPage();
    updateVisibleRendering();
    viewport()->update();

    if (m_viewportResizePending) {
        m_viewportResizePending = false;
        QTimer::singleShot(0, this, [this] { handleViewportResize(); });
    }
}

void PdfView::applyScale(double newScale, bool keepPosition)
{
    const double clamped = mmstex::pdf::clampScale(newScale);
    LayoutAnchor anchor;
    if (keepPosition && !m_pageRects.isEmpty())
        anchor = captureAnchor(m_pageRects, visibleContentRect().top(), m_currentPage);
    m_scale = clamped;
    bumpToken();
    updateLayout(keepPosition, anchor.page, anchor.fraction);
    emit zoomChanged();
}

void PdfView::setDocument(const QVector<QSizeF> &pageSizesPt, bool keepPosition)
{
    if (pageSizesPt.isEmpty()) {
        clearDocument();
        return;
    }
    if (m_highlightAnimation)
        m_highlightAnimation->stop();
    m_highlight = Highlight();

    LayoutAnchor anchor;
    if (keepPosition && !m_pageRects.isEmpty())
        anchor = captureAnchor(m_pageRects, visibleContentRect().top(), m_currentPage);

    if (!keepPosition) {
        m_cache.clear();
        m_currentPage = 0;
    }
    m_pageSizes = pageSizesPt;
    bumpToken();
    m_scale = computeFitScale();
    updateLayout(keepPosition, anchor.page, anchor.fraction);
    emit zoomChanged();
}

void PdfView::clearDocument(const QString &placeholder)
{
    if (m_highlightAnimation)
        m_highlightAnimation->stop();
    m_highlight = Highlight();
    m_pageSizes.clear();
    m_pageRects.clear();
    m_contentSize = QSizeF(0.0, 0.0);
    m_cache.clear();
    bumpToken();
    m_currentPage = 0;
    m_placeholder = placeholder.isEmpty() ? tr("尚未编译或加载 PDF") : placeholder;
    m_updatingScroll = true;
    horizontalScrollBar()->setRange(0, 0);
    verticalScrollBar()->setRange(0, 0);
    m_updatingScroll = false;
    viewport()->update();
    emit currentPageChanged(0);
}

int PdfView::pageAtContentPoint(const QPointF &contentPoint) const
{
    for (int i = 0; i < m_pageRects.size(); ++i) {
        if (m_pageRects.at(i).contains(contentPoint))
            return i;
    }
    return -1;
}

QPointF PdfView::viewportPointToPdfPoint(const QPointF &viewportPoint, int *page) const
{
    if (page)
        *page = -1;
    if (!(m_scale > 0.0) || m_pageRects.isEmpty())
        return QPointF();
    const QPointF contentPoint = viewportPoint + viewOffset();
    const int index = pageAtContentPoint(contentPoint);
    if (index < 0)
        return QPointF();
    if (page)
        *page = index;
    const QRectF &rect = m_pageRects.at(index);
    return QPointF((contentPoint.x() - rect.left()) / m_scale,
                   (contentPoint.y() - rect.top()) / m_scale);
}

bool PdfView::isValidPdfPoint(const QVector<QSizeF> &pageSizesPt, int page,
                              const QPointF &point)
{
    if (page < 0 || page >= pageSizesPt.size())
        return false;
    const QSizeF size = pageSizesPt.at(page);
    constexpr double epsilon = 0.01;
    return std::isfinite(point.x()) && std::isfinite(point.y())
           && point.x() >= -epsilon && point.y() >= -epsilon
           && point.x() <= size.width() + epsilon
           && point.y() <= size.height() + epsilon;
}

void PdfView::setZoomMode(ZoomMode mode)
{
    if (mode == ZoomMode::Percent)
        return;
    m_zoomMode = mode;
    if (m_pageSizes.isEmpty()) {
        emit zoomChanged();
        return;
    }
    applyScale(computeFitScale(), true);
}

void PdfView::setZoomPercent(int percent)
{
    m_zoomMode = ZoomMode::Percent;
    m_zoomPercent = qBound(5, percent, 1600);
    if (m_pageSizes.isEmpty()) {
        emit zoomChanged();
        return;
    }
    applyScale(mmstex::pdf::percentScale(m_zoomPercent), true);
}

void PdfView::setFitWidth()
{
    setZoomMode(ZoomMode::FitWidth);
}

void PdfView::setFitPage()
{
    setZoomMode(ZoomMode::FitPage);
}

int PdfView::zoomPercent() const
{
    return mmstex::pdf::scaleToPercent(m_scale);
}

void PdfView::goToPage(int page)
{
    if (m_pageSizes.isEmpty() || m_pageRects.isEmpty())
        return;
    const int target = qBound(0, page, m_pageSizes.size() - 1);
    const QRectF &rect = m_pageRects.at(target);
    const QPointF origin = contentOrigin();
    const double desiredTop = qMax(0.0, rect.top() - mmstex::pdf::kMargin);
    const int value = qRound(desiredTop + origin.y());
    verticalScrollBar()->setValue(qBound(verticalScrollBar()->minimum(), value,
                                         verticalScrollBar()->maximum()));
    updateCurrentPage();
    updateVisibleRendering();
    viewport()->update();
    if (m_currentPage != target) {
        m_currentPage = target;
        emit currentPageChanged(target);
    }
}

void PdfView::updateCurrentPage()
{
    if (m_pageSizes.isEmpty() || m_pageRects.isEmpty()) {
        if (m_currentPage != 0) {
            m_currentPage = 0;
            emit currentPageChanged(0);
        }
        return;
    }
    const QRectF visible = visibleContentRect();
    int bestPage = -1;
    double bestArea = -1.0;
    for (int i = 0; i < m_pageRects.size(); ++i) {
        const QRectF intersection = m_pageRects.at(i).intersected(visible);
        const double area = intersection.isEmpty()
                                ? 0.0
                                : intersection.width() * intersection.height();
        if (area > bestArea) {
            bestArea = area;
            bestPage = i;
        }
    }
    if (bestPage < 0 || bestArea <= 0.0) {
        double bestDistance = 1e300;
        const double centerY = visible.center().y();
        for (int i = 0; i < m_pageRects.size(); ++i) {
            const QRectF &rect = m_pageRects.at(i);
            const double distance = centerY < rect.top() ? rect.top() - centerY
                                     : (centerY > rect.bottom() ? centerY - rect.bottom()
                                                                : 0.0);
            if (distance < bestDistance) {
                bestDistance = distance;
                bestPage = i;
            }
        }
    }
    bestPage = qBound(0, bestPage, m_pageRects.size() - 1);
    if (bestPage != m_currentPage) {
        m_currentPage = bestPage;
        emit currentPageChanged(bestPage);
    }
}

QSet<int> PdfView::keepPages() const
{
    QSet<int> keep;
    if (m_pageRects.isEmpty() || m_pageSizes.isEmpty())
        return keep;
    const QRectF visible = visibleContentRect();
    int first = -1;
    int last = -1;
    for (int i = 0; i < m_pageRects.size(); ++i) {
        if (m_pageRects.at(i).intersects(visible)) {
            if (first < 0)
                first = i;
            last = i;
        }
    }
    if (first < 0) {
        int nearest = qBound(0, m_currentPage, m_pageRects.size() - 1);
        double bestDistance = 1e300;
        for (int i = 0; i < m_pageRects.size(); ++i) {
            const double distance = pageDistanceFromViewport(i, visible);
            if (distance < bestDistance) {
                bestDistance = distance;
                nearest = i;
            }
        }
        first = last = nearest;
    }
    const int from = qMax(0, first - 1);
    const int to = qMin(m_pageRects.size() - 1, last + 1);
    for (int i = from; i <= to; ++i)
        keep.insert(i);
    return keep;
}

double PdfView::pageDistanceFromViewport(int page, const QRectF &visible) const
{
    if (page < 0 || page >= m_pageRects.size())
        return 1e300;
    const QRectF &rect = m_pageRects.at(page);
    if (rect.intersects(visible)) {
        const double verticalGap = qMax(0.0, qMax(visible.top() - rect.bottom(),
                                                     rect.top() - visible.bottom()));
        const double horizontalGap = qMax(0.0, qMax(visible.left() - rect.right(),
                                                       rect.left() - visible.right()));
        return verticalGap + horizontalGap;
    }
    const double verticalGap = qMax(0.0, qMax(visible.top() - rect.bottom(),
                                             rect.top() - visible.bottom()));
    const double horizontalGap = qMax(0.0, qMax(visible.left() - rect.right(),
                                               rect.left() - visible.right()));
    return std::hypot(verticalGap, horizontalGap);
}

qint64 PdfView::failedKey(int page, int token) const
{
    return (static_cast<qint64>(token) << 32) | static_cast<quint32>(page);
}

void PdfView::evictCache()
{
    if (m_pageRects.isEmpty())
        return;
    const QRectF visible = visibleContentRect();
    const QSet<int> keep = keepPages();
    const auto distance = [&](int page) { return pageDistanceFromViewport(page, visible); };
    m_cache.evictToLimit(keep, distance, m_currentPage);
}

void PdfView::requestPage(int page, const QRectF &visibleRect)
{
    Q_UNUSED(visibleRect);
    if (!m_renderCallback)
        return;
    if (page < 0 || page >= m_pageSizes.size())
        return;
    const QSizeF pagePt = m_pageSizes.at(page);
    if (!(pagePt.width() > 0.0) || !(pagePt.height() > 0.0))
        return;

    const qreal dpr = devicePixelRatioF();
    double physicalScale = m_scale * dpr;
    physicalScale = qMin(physicalScale, double(kMaxRenderDimension) / pagePt.width());
    physicalScale = qMin(physicalScale, double(kMaxRenderDimension) / pagePt.height());
    physicalScale = qMin(physicalScale,
                         std::sqrt(double(kMaxRenderPixels) / (pagePt.width() * pagePt.height())));
    if (!(physicalScale > 0.0) || !std::isfinite(physicalScale))
        return;

    const int requestId = m_renderCallback(page, physicalScale);
    if (requestId < 0)
        return;
    m_pending.insert(requestId, PendingRender{page, m_renderToken});
    m_pendingPages.insert(page);
}

void PdfView::updateVisibleRendering()
{
    if (m_pageSizes.isEmpty() || m_pageRects.size() != m_pageSizes.size())
        return;
    const QRectF visible = visibleContentRect();
    const QSet<int> keep = keepPages();
    const auto distance = [&](int page) { return pageDistanceFromViewport(page, visible); };
    m_cache.evictToLimit(keep, distance, m_currentPage);

    QVector<int> needed;
    for (int page : keep) {
        if (page < 0 || page >= m_pageSizes.size())
            continue;
        const auto *entry = m_cache.find(page);
        if (entry && entry->token == m_renderToken)
            continue;
        if (m_pendingPages.contains(page))
            continue;
        if (m_failed.contains(failedKey(page, m_renderToken)))
            continue;
        needed.append(page);
    }
    std::sort(needed.begin(), needed.end(), [&](int a, int b) {
        const double da = distance(a);
        const double db = distance(b);
        if (da != db)
            return da < db;
        return a < b;
    });
    for (int page : needed)
        requestPage(page, visible);
}

void PdfView::supplyPage(int requestId, const QImage &image)
{
    const auto it = m_pending.find(requestId);
    if (it == m_pending.end())
        return;
    const PendingRender pending = it.value();
    m_pending.erase(it);
    if (pending.token != m_renderToken)
        return;
    m_pendingPages.remove(pending.page);
    if (pending.page < 0 || pending.page >= m_pageSizes.size())
        return;
    if (image.isNull()) {
        m_failed.insert(failedKey(pending.page, pending.token), tr("页面图像为空"));
        viewport()->update();
        return;
    }
    m_cache.insert(pending.page, image, m_scale, devicePixelRatioF(), pending.token);
    evictCache();
    viewport()->update();
    updateVisibleRendering();
}

void PdfView::failPage(int requestId, const QString &error)
{
    const auto it = m_pending.find(requestId);
    if (it == m_pending.end())
        return;
    const PendingRender pending = it.value();
    m_pending.erase(it);
    if (pending.token != m_renderToken)
        return;
    m_pendingPages.remove(pending.page);
    if (pending.page >= 0 && pending.page < m_pageSizes.size()) {
        m_failed.insert(failedKey(pending.page, pending.token),
                        error.isEmpty() ? tr("页面渲染失败") : error);
        viewport()->update();
    }
}

void PdfView::highlightPdfRect(int page, const QRectF &rectPt, int durationMs)
{
    if (page < 0 || page >= m_pageSizes.size() || m_pageRects.isEmpty())
        return;
    QRectF rect = rectPt.normalized();
    if (rect.width() <= 0.0 || rect.height() <= 0.0)
        return;
    m_highlight.page = page;
    m_highlight.pdfRect = rect;
    m_highlight.opacity = 1.0;
    m_highlight.active = true;
    scrollHighlightIntoView();
    if (m_highlightAnimation) {
        m_highlightAnimation->stop();
        m_highlightAnimation->setDuration(qMax(100, durationMs));
        m_highlightAnimation->setStartValue(1.0);
        m_highlightAnimation->setEndValue(0.0);
        m_highlightAnimation->start();
    }
    viewport()->update();
}

void PdfView::clearHighlight()
{
    if (m_highlightAnimation)
        m_highlightAnimation->stop();
    m_highlight = Highlight();
    viewport()->update();
}

void PdfView::scrollHighlightIntoView()
{
    if (m_highlight.page < 0 || m_highlight.page >= m_pageRects.size())
        return;
    const QRectF &pageRect = m_pageRects.at(m_highlight.page);
    const QRectF &pdfRect = m_highlight.pdfRect;
    const QRectF highlightContent(
        pageRect.topLeft()
            + QPointF(pdfRect.x() * m_scale, pdfRect.y() * m_scale),
        QSizeF(pdfRect.width() * m_scale, pdfRect.height() * m_scale));
    const QRectF visible = visibleContentRect();
    const QPointF origin = contentOrigin();

    if (m_highlight.page != m_currentPage || !visible.contains(highlightContent)) {
        double targetTop = highlightContent.center().y() - visible.height() / 2.0;
        targetTop = qBound(0.0, targetTop,
                           qMax(0.0, m_contentSize.height() - visible.height()));
        const int verticalValue = qRound(targetTop + origin.y());
        verticalScrollBar()->setValue(qBound(verticalScrollBar()->minimum(), verticalValue,
                                             verticalScrollBar()->maximum()));

        double targetLeft = highlightContent.center().x() - visible.width() / 2.0;
        targetLeft = qBound(0.0, targetLeft,
                            qMax(0.0, m_contentSize.width() - visible.width()));
        const int horizontalValue = qRound(targetLeft + origin.x());
        horizontalScrollBar()->setValue(qBound(horizontalScrollBar()->minimum(),
                                               horizontalValue,
                                               horizontalScrollBar()->maximum()));
        updateCurrentPage();
        updateVisibleRendering();
    }
}

void PdfView::drawPage(QPainter &painter, int page, const QRectF &viewRect)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(15, 23, 42, 16));
    painter.drawRoundedRect(viewRect.translated(0.0, 4.0).adjusted(-1.0, -1.0, 1.0, 2.0),
                            3.0, 3.0);
    painter.setBrush(QColor(15, 23, 42, 26));
    painter.drawRoundedRect(viewRect.translated(0.0, 1.5), 1.5, 1.5);
    painter.restore();

    painter.fillRect(viewRect, Qt::white);

    const mmstex::pdf::PageCacheEntry *entry = m_cache.find(page);
    if (entry && !entry->image.isNull()) {
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(viewRect, entry->image);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    } else {
        const auto failed = m_failed.constFind(failedKey(page, m_renderToken));
        if (failed != m_failed.constEnd()) {
            painter.setPen(QColor(0xb4, 0x23, 0x18));
            painter.drawText(viewRect.adjusted(12.0, 12.0, -12.0, -12.0),
                             Qt::AlignCenter | Qt::TextWordWrap,
                             tr("渲染失败：%1").arg(failed.value()));
        } else {
            painter.setPen(QColor(0x64, 0x74, 0x8b));
            painter.drawText(viewRect, Qt::AlignCenter, tr("正在渲染…"));
        }
    }
    painter.setPen(QPen(QColor(15, 23, 42, 36), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(viewRect);
}

void PdfView::drawHighlight(QPainter &painter)
{
    if (!m_highlight.active || m_highlight.opacity <= 0.0)
        return;
    if (m_highlight.page < 0 || m_highlight.page >= m_pageRects.size())
        return;
    const QRectF &pageRect = m_pageRects.at(m_highlight.page);
    const QPointF offset = viewOffset();
    QRectF viewRect = mmstex::pdf::pdfRectToViewport(m_highlight.pdfRect, offset,
                                                     pageRect, m_scale);
    if (viewRect.width() < 4.0)
        viewRect.adjust(-2.0, 0.0, 2.0, 0.0);
    if (viewRect.height() < 4.0)
        viewRect.adjust(0.0, -2.0, 0.0, 2.0);

    const QRectF pageViewRect = pageRect.translated(-offset);
    painter.save();
    painter.setClipRect(pageViewRect.adjusted(-1.0, -1.0, 1.0, 1.0));
    painter.setRenderHint(QPainter::Antialiasing, true);
    const qreal opacity = qBound(0.0, m_highlight.opacity, 1.0);
    const QColor fill(255, 196, 0, qRound(105 * opacity));
    const QColor border(214, 120, 0, qRound(235 * opacity));
    painter.setPen(QPen(border, 2.0));
    painter.setBrush(fill);
    painter.drawRoundedRect(viewRect, 2.0, 2.0);
    painter.restore();
}

void PdfView::paintEvent(QPaintEvent *event)
{
    QPainter painter(viewport());
    painter.fillRect(event->rect(), QColor(0xe8, 0xec, 0xf3));

    if (m_pageSizes.isEmpty()) {
        painter.setPen(QColor(0x64, 0x74, 0x8b));
        painter.drawText(viewport()->rect().adjusted(24, 24, -24, -24),
                         Qt::AlignCenter | Qt::TextWordWrap, m_placeholder);
        return;
    }

    const QPointF offset = viewOffset();
    const QRectF clip(event->rect());
    for (int i = 0; i < m_pageRects.size(); ++i) {
        const QRectF viewRect = m_pageRects.at(i).translated(-offset);
        if (!viewRect.intersects(clip))
            continue;
        drawPage(painter, i, viewRect);
    }
    drawHighlight(painter);
}

void PdfView::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    handleViewportResize();
}

void PdfView::handleViewportResize()
{
    if (m_inLayout) {
        m_viewportResizePending = true;
        return;
    }
    if (m_pageSizes.isEmpty()) {
        viewport()->update();
        return;
    }
    if (m_zoomMode != ZoomMode::Percent) {
        const double target = computeFitScale();
        if (std::fabs(target - m_scale) > 1e-6) {
            applyScale(target, true);
            return;
        }
    }
    updateScrollBars();
    updateCurrentPage();
    updateVisibleRendering();
    viewport()->update();
}

void PdfView::scrollContentsBy(int dx, int dy)
{
    Q_UNUSED(dx);
    Q_UNUSED(dy);
    if (m_updatingScroll || m_inLayout)
        return;
    updateCurrentPage();
    updateVisibleRendering();
    viewport()->update();
}

void PdfView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || m_pageSizes.isEmpty()) {
        QAbstractScrollArea::mouseDoubleClickEvent(event);
        return;
    }
    int page = -1;
    const QPointF pdfPoint = viewportPointToPdfPoint(QPointF(event->pos()), &page);
    if (page < 0 || !isValidPdfPoint(m_pageSizes, page, pdfPoint)) {
        QAbstractScrollArea::mouseDoubleClickEvent(event);
        return;
    }
    emit pageDoubleClicked(page, pdfPoint);
    event->accept();
}

bool PdfView::viewportEvent(QEvent *event)
{
    const bool result = QAbstractScrollArea::viewportEvent(event);
    if (event->type() == QEvent::Resize)
        handleViewportResize();
    else if (event->type() == QEvent::Show)
        updateVisibleRendering();
    return result;
}
