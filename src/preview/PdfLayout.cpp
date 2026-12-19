#include "preview/PdfLayout.h"

#include <QtMath>

#include <algorithm>

namespace mmstex::pdf {

double clampScale(double scale)
{
    if (!(scale > 0.0) || !qIsFinite(scale))
        return 1.0;
    return qBound(kMinScale, scale, kMaxScale);
}

double fitWidthScale(double viewportWidth, double maxPageWidthPt)
{
    if (!(viewportWidth > 0.0) || !(maxPageWidthPt > 0.0))
        return 1.0;
    const double available = qMax(1.0, viewportWidth - 2.0 * kMargin);
    return clampScale(available / maxPageWidthPt);
}

double fitPageScale(const QSizeF &viewportSize, const QSizeF &pageSizePt)
{
    if (!(viewportSize.width() > 0.0) || !(viewportSize.height() > 0.0)
        || !(pageSizePt.width() > 0.0) || !(pageSizePt.height() > 0.0))
        return 1.0;
    const double availableWidth = qMax(1.0, viewportSize.width() - 2.0 * kMargin);
    const double availableHeight = qMax(1.0, viewportSize.height() - 2.0 * kMargin);
    return clampScale(std::min(availableWidth / pageSizePt.width(),
                               availableHeight / pageSizePt.height()));
}

double percentScale(int percent)
{
    const int clamped = qBound(5, percent, 1600);
    return clampScale((clamped / 100.0) * (96.0 / 72.0));
}

int scaleToPercent(double scale)
{
    if (!(scale > 0.0) || !qIsFinite(scale))
        return 100;
    return qRound((scale / (96.0 / 72.0)) * 100.0);
}

QVector<QRectF> layoutPages(const QVector<QSizeF> &pageSizesPt, double scale)
{
    QVector<QRectF> rects;
    rects.reserve(pageSizesPt.size());
    double top = kMargin;
    for (const QSizeF &sizePt : pageSizesPt) {
        const double width = qMax(1.0, sizePt.width() * scale);
        const double height = qMax(1.0, sizePt.height() * scale);
        rects.append(QRectF(kMargin, top, width, height));
        top += height + kPageGap;
    }
    return rects;
}

QSizeF contentSizeFor(const QVector<QRectF> &pageRects)
{
    if (pageRects.isEmpty())
        return QSizeF(0.0, 0.0);
    double right = 0.0;
    double bottom = 0.0;
    for (const QRectF &rect : pageRects) {
        right = qMax(right, rect.right());
        bottom = qMax(bottom, rect.bottom());
    }
    return QSizeF(right + kMargin, bottom + kMargin);
}

QPointF viewportToPdfPoint(const QPointF &viewportPoint, const QPointF &viewOffset,
                           const QRectF &pageRectInContent, double scale)
{
    if (!(scale > 0.0))
        return QPointF();
    const QPointF contentPoint = viewportPoint + viewOffset;
    return (contentPoint - pageRectInContent.topLeft()) / scale;
}

QRectF pdfRectToViewport(const QRectF &pdfRect, const QPointF &viewOffset,
                         const QRectF &pageRectInContent, double scale)
{
    const QPointF topLeft = pageRectInContent.topLeft()
                            + QPointF(pdfRect.x() * scale, pdfRect.y() * scale)
                            - viewOffset;
    return QRectF(topLeft, QSizeF(qMax(0.0, pdfRect.width() * scale),
                                  qMax(0.0, pdfRect.height() * scale)));
}

} // namespace mmstex::pdf
