#pragma once

#include <QRectF>
#include <QSizeF>
#include <QVector>

namespace mmstex::pdf {

constexpr double kPageGap = 12.0;
constexpr double kMargin = 12.0;
constexpr double kMinScale = 0.05;
constexpr double kMaxScale = 16.0;

double clampScale(double scale);

// Logical pixels per PDF point. Fit functions take the viewport size in
// logical pixels and subtract kMargin on every side.
double fitWidthScale(double viewportWidth, double maxPageWidthPt);
double fitPageScale(const QSizeF &viewportSize, const QSizeF &pageSizePt);

// 100% maps to 96 dpi on a 96 dpi logical display: 1 pt = 96/72 logical px.
double percentScale(int percent);
int scaleToPercent(double scale);

// Page rectangles in content coordinates; content starts at (0, 0), pages are
// separated by kPageGap and inset by kMargin. Rect x/y are in logical px.
QVector<QRectF> layoutPages(const QVector<QSizeF> &pageSizesPt, double scale);
QSizeF contentSizeFor(const QVector<QRectF> &pageRects);

// Maps a click in viewport coordinates to a PDF-point offset from the top-left
// corner of the given page rect, and back for highlight boxes.
QPointF viewportToPdfPoint(const QPointF &viewportPoint, const QPointF &viewOffset,
                           const QRectF &pageRectInContent, double scale);
QRectF pdfRectToViewport(const QRectF &pdfRect, const QPointF &viewOffset,
                         const QRectF &pageRectInContent, double scale);

} // namespace mmstex::pdf
