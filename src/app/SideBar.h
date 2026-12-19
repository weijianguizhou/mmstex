#pragma once

#include <QIcon>
#include <QString>
#include <QVector>
#include <QWidget>

class QHBoxLayout;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;

class SideBar final : public QWidget {
    Q_OBJECT

public:
    explicit SideBar(QWidget *parent = nullptr);

    static int railWidth();

    int addPanel(QWidget *page, const QIcon &icon, const QString &title,
                 const QString &toolTip = QString());
    int panelCount() const;
    int currentIndex() const;
    bool isPanelOpen() const;
    QToolButton *buttonAt(int index) const;

public slots:
    void setCurrentIndex(int index);
    void setPanelOpen(bool open);

signals:
    void currentChanged(int index);
    void panelOpenChanged(bool open);

private:
    void handleActivityClicked(int index);
    void updateButtons();

    QStackedWidget *m_stack = nullptr;
    QWidget *m_activityBar = nullptr;
    QVBoxLayout *m_activityLayout = nullptr;
    QVector<QToolButton *> m_buttons;
    int m_currentIndex = -1;
    bool m_panelOpen = true;
};
