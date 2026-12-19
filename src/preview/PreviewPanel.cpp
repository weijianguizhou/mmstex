#include "preview/PreviewPanel.h"

#include "app/Theme.h"
#include "preview/PdfView.h"
#include "preview/PreviewClient.h"

#include <QComboBox>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

bool samePath(const QString &a, const QString &b)
{
    return QString::compare(QDir::cleanPath(a), QDir::cleanPath(b),
                            Qt::CaseInsensitive)
           == 0;
}

} // namespace

PreviewPanel::PreviewPanel(mmstex::preview::PreviewClient *client, QWidget *parent)
    : QWidget(parent)
    , m_client(client)
{
    setupUi();
    m_view->setRenderCallback([this](int page, double scale) {
        return m_client ? m_client->requestRender(page, scale) : -1;
    });

    if (m_client) {
        connect(m_client, &mmstex::preview::PreviewClient::pdfLoaded,
                this, &PreviewPanel::onPdfLoaded);
        connect(m_client, &mmstex::preview::PreviewClient::pdfLoadFailed,
                this, &PreviewPanel::onPdfLoadFailed);
        connect(m_client, &mmstex::preview::PreviewClient::pageRendered,
                this, &PreviewPanel::onPageRendered);
        connect(m_client, &mmstex::preview::PreviewClient::pageRenderFailed,
                this, &PreviewPanel::onPageRenderFailed);
        connect(m_client, &mmstex::preview::PreviewClient::helperRestarting,
                this, &PreviewPanel::onHelperRestarting);
        connect(m_client, &mmstex::preview::PreviewClient::helperFailed,
                this, &PreviewPanel::onHelperFailed);
    }

    connect(m_view, &PdfView::currentPageChanged,
            this, &PreviewPanel::onViewCurrentPageChanged);
    connect(m_view, &PdfView::zoomChanged,
            this, &PreviewPanel::onViewZoomChanged);
    connect(m_view, &PdfView::pageDoubleClicked, this,
            [this](int page, const QPointF &point) {
                emit reverseSearchRequested(page + 1, point);
            });

    updatePageControls();
    updateBanner();
    updateZoomTooltip();
}

void PreviewPanel::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_banner = new QLabel(this);
    m_banner->setWordWrap(true);
    m_banner->setTextInteractionFlags(Qt::NoTextInteraction);
    m_banner->hide();
    layout->addWidget(m_banner);

    auto *toolbar = new QWidget(this);
    toolbar->setObjectName(QStringLiteral("previewToolbar"));
    auto *toolbarLayout = new QHBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(8, 5, 8, 5);
    toolbarLayout->setSpacing(4);

    m_prevButton = new QToolButton(toolbar);
    m_prevButton->setIcon(mmstex::theme::icon(QStringLiteral("chevron-left")));
    m_prevButton->setIconSize(QSize(18, 18));
    m_prevButton->setToolTip(tr("上一页"));
    m_prevButton->setAutoRaise(true);
    m_prevButton->setAccessibleName(tr("上一页"));

    m_pageSpin = new QSpinBox(toolbar);
    m_pageSpin->setKeyboardTracking(false);
    m_pageSpin->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_pageSpin->setRange(1, 1);
    m_pageSpin->setValue(1);
    m_pageSpin->setFixedWidth(56);
    m_pageSpin->setAccessibleName(tr("页码"));

    m_pageCountLabel = new QLabel(QStringLiteral("/ 0"), toolbar);
    m_pageCountLabel->setMinimumWidth(36);

    m_nextButton = new QToolButton(toolbar);
    m_nextButton->setIcon(mmstex::theme::icon(QStringLiteral("chevron-right")));
    m_nextButton->setIconSize(QSize(18, 18));
    m_nextButton->setToolTip(tr("下一页"));
    m_nextButton->setAutoRaise(true);
    m_nextButton->setAccessibleName(tr("下一页"));

    m_zoomCombo = new QComboBox(toolbar);
    m_zoomCombo->addItem(tr("适合宽度"), QStringLiteral("fitwidth"));
    m_zoomCombo->addItem(tr("适合整页"), QStringLiteral("fitpage"));
    m_zoomCombo->insertSeparator(m_zoomCombo->count());
    for (int percent : {50, 75, 100, 125, 150, 200, 300})
        m_zoomCombo->addItem(QStringLiteral("%1%").arg(percent), percent);
    m_zoomCombo->setCurrentIndex(0);
    m_zoomCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLength);
    m_zoomCombo->setMinimumContentsLength(8);
    m_zoomCombo->setAccessibleName(tr("缩放比例"));

    toolbarLayout->addWidget(m_prevButton);
    toolbarLayout->addWidget(m_pageSpin);
    toolbarLayout->addWidget(m_pageCountLabel);
    toolbarLayout->addWidget(m_nextButton);
    toolbarLayout->addStretch(1);
    toolbarLayout->addWidget(m_zoomCombo);
    layout->addWidget(toolbar);

    m_view = new PdfView(this);
    m_view->setAccessibleName(tr("PDF 预览页面"));
    layout->addWidget(m_view, 1);

    connect(m_prevButton, &QToolButton::clicked, this, [this] {
        if (m_view->hasDocument() && m_view->currentPage() > 0)
            m_view->goToPage(m_view->currentPage() - 1);
    });
    connect(m_nextButton, &QToolButton::clicked, this, [this] {
        if (m_view->hasDocument()
            && m_view->currentPage() + 1 < m_view->pageCount()) {
            m_view->goToPage(m_view->currentPage() + 1);
        }
    });
    connect(m_pageSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &PreviewPanel::onPageSpinChanged);
    connect(m_zoomCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PreviewPanel::onZoomComboChanged);
}

void PreviewPanel::openPdf(const QString &path)
{
    if (path.isEmpty() || !m_client)
        return;
    const QString cleanPath = QDir::cleanPath(path);
    const bool switchingDocument = !m_requestedPath.isEmpty()
                                   && !samePath(m_requestedPath, cleanPath);
    m_requestedPath = cleanPath;
    m_loadError.clear();
    if (switchingDocument) {
        m_loadedPath.clear();
        m_view->clearDocument(tr("正在加载 PDF…"));
        updatePageControls();
    }
    updateBanner();
    m_client->loadPdf(cleanPath);
}

void PreviewPanel::setStaleNotice(bool stale)
{
    if (m_staleNotice == stale)
        return;
    m_staleNotice = stale;
    updateBanner();
}

void PreviewPanel::showForwardHighlight(int pageOneBased, const QRectF &pdfRectPt,
                                        int durationMs)
{
    if (pageOneBased < 1)
        return;
    m_view->highlightPdfRect(pageOneBased - 1, pdfRectPt, durationMs);
}

void PreviewPanel::clearDocument(const QString &placeholder)
{
    m_loadedPath.clear();
    m_view->clearDocument(placeholder);
    updatePageControls();
}

bool PreviewPanel::hasDocument() const
{
    return m_view->hasDocument();
}

int PreviewPanel::pageCount() const
{
    return m_view->pageCount();
}

void PreviewPanel::onPdfLoaded(const QString &path, int generation,
                               const QVector<QSizeF> &pageSizes)
{
    Q_UNUSED(generation);
    const QString cleanPath = QDir::cleanPath(path);
    if (!m_requestedPath.isEmpty() && !samePath(cleanPath, m_requestedPath))
        return;
    const bool keepPosition = !m_loadedPath.isEmpty() && samePath(m_loadedPath, cleanPath)
                              && m_view->hasDocument();
    m_loadedPath = cleanPath;
    if (m_requestedPath.isEmpty())
        m_requestedPath = cleanPath;
    m_loadError.clear();
    m_restartNotice.clear();
    m_view->setDocument(pageSizes, keepPosition);
    updatePageControls();
    updateBanner();
    updateZoomTooltip();
    emit documentLoaded(m_loadedPath);
}

void PreviewPanel::onPdfLoadFailed(const QString &path, int generation,
                                   const QString &error)
{
    Q_UNUSED(generation);
    const QString cleanPath = QDir::cleanPath(path);
    if (!m_requestedPath.isEmpty() && !samePath(cleanPath, m_requestedPath))
        return;
    m_loadError = error.isEmpty() ? tr("无法加载 PDF") : error;
    m_restartNotice.clear();
    if (m_loadedPath.isEmpty() || !samePath(m_loadedPath, m_requestedPath)) {
        m_view->clearDocument(tr("无法加载 PDF"));
        updatePageControls();
    }
    updateBanner();
    emit documentLoadFailed(cleanPath, m_loadError);
}

void PreviewPanel::onPageRendered(int requestId, int page, const QImage &image)
{
    Q_UNUSED(page);
    m_view->supplyPage(requestId, image);
}

void PreviewPanel::onPageRenderFailed(int requestId, int page, const QString &error)
{
    Q_UNUSED(page);
    m_view->failPage(requestId, error);
}

void PreviewPanel::onHelperRestarting(const QString &reason)
{
    m_loadError.clear();
    m_restartNotice = tr("预览进程异常（%1），正在重启…").arg(reason);
    updateBanner();
}

void PreviewPanel::onHelperFailed(const QString &error)
{
    m_restartNotice.clear();
    m_loadError = error.isEmpty() ? tr("预览进程不可用") : error;
    if (m_loadedPath.isEmpty()) {
        m_view->clearDocument(tr("预览进程不可用"));
        updatePageControls();
    }
    updateBanner();
}

void PreviewPanel::onViewCurrentPageChanged(int page)
{
    if (m_view->hasDocument()) {
        const QSignalBlocker blocker(m_pageSpin);
        m_pageSpin->setValue(page + 1);
    }
    updatePageControls();
}

void PreviewPanel::onPageSpinChanged(int value)
{
    if (!m_view->hasDocument())
        return;
    const int target = qBound(1, value, qMax(1, m_view->pageCount())) - 1;
    if (target != m_view->currentPage())
        m_view->goToPage(target);
}

void PreviewPanel::onZoomComboChanged(int index)
{
    const QVariant data = m_zoomCombo->itemData(index);
    if (!data.isValid() || !m_view)
        return;
    const QString preset = data.toString();
    if (preset == QLatin1String("fitwidth"))
        m_view->setFitWidth();
    else if (preset == QLatin1String("fitpage"))
        m_view->setFitPage();
    else
        m_view->setZoomPercent(data.toInt());
    updateZoomTooltip();
}

void PreviewPanel::onViewZoomChanged()
{
    updateZoomTooltip();
}

void PreviewPanel::updateBanner()
{
    QString text;
    QString background;
    QString foreground;
    QString border;
    if (!m_loadError.isEmpty()) {
        text = m_loadError;
        background = QStringLiteral("#fef2f2");
        foreground = QStringLiteral("#b91c1c");
        border = QStringLiteral("#fecaca");
    } else if (!m_restartNotice.isEmpty()) {
        text = m_restartNotice;
        background = QStringLiteral("#eff6ff");
        foreground = QStringLiteral("#1d4ed8");
        border = QStringLiteral("#bfdbfe");
    } else if (m_staleNotice) {
        text = tr("显示的是上次成功结果");
        background = QStringLiteral("#fffbeb");
        foreground = QStringLiteral("#92400e");
        border = QStringLiteral("#fde68a");
    }
    if (text.isEmpty()) {
        m_banner->hide();
        return;
    }
    m_banner->setText(text);
    m_banner->setStyleSheet(
        QStringLiteral("QLabel { background: %1; color: %2; border-bottom: 1px solid %3; "
                       "padding: 6px 12px; }")
            .arg(background, foreground, border));
    m_banner->show();
}

void PreviewPanel::updatePageControls()
{
    const bool has = m_view->hasDocument();
    const int count = m_view->pageCount();
    const int current = m_view->currentPage();
    m_pageSpin->setEnabled(has);
    m_prevButton->setEnabled(has && current > 0);
    m_nextButton->setEnabled(has && current + 1 < count);
    m_pageCountLabel->setText(QStringLiteral("/ %1").arg(count));
    const QSignalBlocker blocker(m_pageSpin);
    if (has) {
        m_pageSpin->setRange(1, count);
        m_pageSpin->setValue(qBound(1, current + 1, count));
    } else {
        m_pageSpin->setRange(1, 1);
        m_pageSpin->setValue(1);
    }
}

void PreviewPanel::updateZoomTooltip()
{
    if (m_view) {
        m_zoomCombo->setToolTip(
            tr("当前显示比例约 %1%").arg(m_view->zoomPercent()));
    }
}
