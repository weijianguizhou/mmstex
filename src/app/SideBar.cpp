#include "app/SideBar.h"

#include <QHBoxLayout>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>

namespace {
constexpr int kRailWidth = 48;
constexpr int kButtonSize = 36;
}

SideBar::SideBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("leftSideBar"));

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_activityBar = new QWidget(this);
    m_activityBar->setObjectName(QStringLiteral("sideBarRail"));
    m_activityBar->setFixedWidth(kRailWidth);
    m_activityLayout = new QVBoxLayout(m_activityBar);
    m_activityLayout->setContentsMargins(6, 8, 6, 8);
    m_activityLayout->setSpacing(6);
    m_activityLayout->addStretch(1);
    layout->addWidget(m_activityBar);

    m_stack = new QStackedWidget(this);
    m_stack->setObjectName(QStringLiteral("sideBarStack"));
    layout->addWidget(m_stack, 1);
}

int SideBar::railWidth()
{
    return kRailWidth;
}

int SideBar::addPanel(QWidget *page, const QIcon &icon, const QString &title,
                      const QString &toolTip)
{
    if (!page)
        return -1;

    const int index = m_buttons.size();
    m_stack->addWidget(page);

    auto *button = new QToolButton(m_activityBar);
    button->setObjectName(QStringLiteral("sideBarButton%1").arg(index));
    button->setProperty("sideBarButton", true);
    button->setCheckable(true);
    button->setAutoRaise(true);
    button->setCursor(Qt::PointingHandCursor);
    button->setIcon(icon);
    button->setIconSize(QSize(20, 20));
    button->setFixedSize(kButtonSize, kButtonSize);
    button->setToolTip(toolTip.isEmpty() ? title : toolTip);
    button->setAccessibleName(title);
    button->setAccessibleDescription(toolTip);
    m_activityLayout->insertWidget(m_activityLayout->count() - 1, button);
    m_buttons.append(button);

    connect(button, &QToolButton::clicked, this, [this, index] {
        handleActivityClicked(index);
    });

    if (m_currentIndex < 0)
        setCurrentIndex(index);
    updateButtons();
    return index;
}

int SideBar::panelCount() const
{
    return m_buttons.size();
}

int SideBar::currentIndex() const
{
    return m_currentIndex;
}

bool SideBar::isPanelOpen() const
{
    return m_panelOpen;
}

QToolButton *SideBar::buttonAt(int index) const
{
    if (index < 0 || index >= m_buttons.size())
        return nullptr;
    return m_buttons.at(index);
}

void SideBar::setCurrentIndex(int index)
{
    if (index < 0 || index >= m_buttons.size() || index == m_currentIndex)
        return;
    m_currentIndex = index;
    m_stack->setCurrentIndex(index);
    updateButtons();
    emit currentChanged(index);
}

void SideBar::setPanelOpen(bool open)
{
    if (open == m_panelOpen)
        return;
    m_panelOpen = open;
    m_stack->setVisible(open);
    updateButtons();
    emit panelOpenChanged(open);
}

void SideBar::handleActivityClicked(int index)
{
    if (index < 0 || index >= m_buttons.size())
        return;
    if (m_panelOpen && m_currentIndex == index) {
        setPanelOpen(false);
        return;
    }
    if (m_currentIndex != index)
        setCurrentIndex(index);
    if (!m_panelOpen)
        setPanelOpen(true);
    updateButtons();
}

void SideBar::updateButtons()
{
    for (int i = 0; i < m_buttons.size(); ++i)
        m_buttons.at(i)->setChecked(i == m_currentIndex && m_panelOpen);
}
