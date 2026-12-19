#include "app/Theme.h"

#include <QApplication>
#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QPalette>
#include <QStyle>
#include <QStyleFactory>

namespace mmstex::theme {
namespace {

QIcon loadIcon(const QString &name)
{
    static const int sizes[] = {16, 18, 20, 24, 32, 48, 64};
    QIcon result;
    for (int size : sizes) {
        const QString path = QStringLiteral(":/icons/%1-%2.png").arg(name).arg(size);
        if (QFile::exists(path))
            result.addFile(path, QSize(size, size));
    }
    return result;
}

} // namespace

QString styleSheet()
{
    return QStringLiteral(R"QSS(
QMainWindow {
    background: #f3f5f9;
}

QMainWindow::separator {
    background: #e7ecf3;
    width: 4px;
    height: 4px;
}
QMainWindow::separator:hover {
    background: #c7dbfb;
}

QToolTip {
    background-color: #1f2937;
    color: #ffffff;
    border: 1px solid #334155;
    border-radius: 4px;
    padding: 4px 7px;
}

QMenuBar {
    background: #ffffff;
    color: #334155;
    border-bottom: 1px solid #e2e7ef;
    padding: 3px 6px;
    spacing: 2px;
}
QMenuBar::item {
    background: transparent;
    color: #334155;
    padding: 5px 10px;
    margin: 0 1px;
    border-radius: 5px;
}
QMenuBar::item:selected {
    background: #eaf2ff;
    color: #1d4ed8;
}
QMenuBar::item:pressed {
    background: #dbe9ff;
}

QMenu {
    background: #ffffff;
    color: #334155;
    border: 1px solid #d7dfeb;
    border-radius: 8px;
    padding: 5px;
}
QMenu::item {
    padding: 6px 30px 6px 10px;
    margin: 1px 3px;
    border-radius: 5px;
    background: transparent;
}
QMenu::item:selected {
    background: #eaf2ff;
    color: #1d4ed8;
}
QMenu::item:disabled {
    color: #a0aec0;
}
QMenu::separator {
    height: 1px;
    background: #e8edf4;
    margin: 5px 8px;
}
QMenu::icon {
    padding-left: 8px;
}

QToolBar#mainToolBar {
    background: #ffffff;
    border: none;
    border-bottom: 1px solid #e2e7ef;
    padding: 5px 8px;
    spacing: 3px;
}
QToolBar#mainToolBar::separator {
    width: 1px;
    background: #e3e8f0;
    margin: 6px 7px;
}
QToolBar#mainToolBar QToolButton {
    background: transparent;
    color: #334155;
    border: 1px solid transparent;
    border-radius: 6px;
    padding: 5px 9px;
    margin: 0 1px;
}
QToolBar#mainToolBar QToolButton:hover {
    background: #eef4ff;
    border-color: #d5e4ff;
    color: #1d4ed8;
}
QToolBar#mainToolBar QToolButton:pressed {
    background: #dce9ff;
}
QToolBar#mainToolBar QToolButton:disabled {
    color: #a3b0c2;
}
QToolBar#mainToolBar QToolButton[accent="true"] {
    background: #eaf2ff;
    border-color: #bfd7ff;
    color: #1d4ed8;
    font-weight: 600;
    padding: 5px 12px;
}
QToolBar#mainToolBar QToolButton[accent="true"]:hover {
    background: #dbe9ff;
    border-color: #9ec1fb;
    color: #1e40af;
}
QToolBar#mainToolBar QToolButton[accent="true"]:pressed {
    background: #cfe1ff;
}
QToolBar#mainToolBar QToolButton[accent="true"]:disabled {
    background: #f1f5fb;
    border-color: #dde5f0;
    color: #a3b0c2;
}
QLabel#toolbarLabel {
    color: #64748b;
    padding: 0 2px 0 4px;
}

QStatusBar {
    background: #ffffff;
    color: #64748b;
    border-top: 1px solid #e2e7ef;
}
QStatusBar::item {
    border: none;
}
QStatusBar QLabel {
    color: #64748b;
    padding-right: 10px;
}

QDockWidget::title {
    text-align: left;
    background: #f8fafc;
    color: #475569;
    padding: 7px 10px;
    border: 1px solid #e2e7ef;
    border-bottom: 1px solid #e8edf4;
    border-top-left-radius: 7px;
    border-top-right-radius: 7px;
}

QWidget#leftSideBar,
QStackedWidget#sideBarStack,
QWidget#workspacePage,
QWidget#workspaceEmptyPage {
    background: #ffffff;
}
QWidget#sideBarRail {
    background: #f8fafc;
    border-right: 1px solid #e2e7ef;
}
QToolButton[sideBarButton="true"] {
    background: transparent;
    border: 1px solid transparent;
    border-radius: 8px;
    padding: 0;
}
QToolButton[sideBarButton="true"]:hover {
    background: #e8f1ff;
    border-color: #d5e4fb;
}
QToolButton[sideBarButton="true"]:pressed {
    background: #dbe8fb;
}
QToolButton[sideBarButton="true"]:checked {
    background: #e2edff;
    border-color: #bcd4fb;
}
QToolButton[sideBarButton="true"]:focus {
    border-color: #7aa7f7;
}
QLabel#sideBarHeader {
    background: #f8fafc;
    color: #475569;
    padding: 8px 12px;
    border-bottom: 1px solid #e8edf4;
    font-weight: 600;
}
QLabel#workspaceEmptyLabel {
    color: #64748b;
}

QTabWidget {
    background: #f1f4f9;
}
QTabWidget::pane {
    background: #ffffff;
    border: none;
    top: -1px;
}
QTabWidget::tab-bar {
    left: 0px;
}
QTabBar {
    background: #f1f4f9;
}
QTabBar::tab {
    background: transparent;
    color: #64748b;
    border: 1px solid transparent;
    border-bottom: none;
    border-top-left-radius: 7px;
    border-top-right-radius: 7px;
    padding: 7px 12px 6px 12px;
    margin: 4px 2px 0 2px;
    min-width: 68px;
}
QTabBar::tab:hover:!selected {
    background: #e6ecf5;
    color: #334155;
}
QTabBar::tab:selected {
    background: #ffffff;
    color: #1f2937;
    border-color: #dfe5ee;
    font-weight: 600;
}
QTabBar::close-button {
    image: url(:/icons/tab-close-14.png);
    subcontrol-position: right;
    border-radius: 4px;
    margin: 1px 0 1px 4px;
}
QTabBar::close-button:hover {
    image: url(:/icons/tab-close-hover-14.png);
    background: #e2e8f0;
}
QTabBar QToolButton {
    background: #f1f4f9;
    border: none;
    padding: 2px;
}
QTabBar QToolButton:hover {
    background: #dfe7f2;
}

QTabWidget#editorTabs {
    background: #f1f4f9;
}
QTabWidget#editorTabs::pane {
    background: #fffdf8;
    border: none;
}
QTabWidget#editorTabs QTabBar::tab:selected {
    background: #fffdf8;
    color: #1f2937;
    border-color: #dfe5ee;
}

QTabWidget#buildTabs {
    background: #ffffff;
}
QTabWidget#buildTabs::pane {
    background: #ffffff;
    border: none;
}
QTabWidget#buildTabs QTabBar::tab:selected {
    background: #ffffff;
    color: #1f2937;
    border-color: #dfe5ee;
}

QWidget#findBar {
    background: #ffffff;
    border-top: 1px solid #e2e7ef;
    border-bottom: 1px solid #e2e7ef;
}

QSplitter::handle {
    background: #f3f5f9;
}
QSplitter::handle:hover {
    background: #d6e4fb;
}
QSplitter::handle:pressed {
    background: #b9d2fb;
}

QPushButton {
    background: #ffffff;
    color: #334155;
    border: 1px solid #d5ddea;
    border-radius: 6px;
    padding: 5px 12px;
    min-height: 20px;
}
QPushButton:hover {
    background: #f4f8ff;
    border-color: #a9c7fb;
    color: #1d4ed8;
}
QPushButton:pressed {
    background: #e4efff;
    border-color: #8fb5f7;
}
QPushButton:focus {
    border-color: #7aa7f7;
}
QPushButton:disabled {
    background: #f5f7fa;
    border-color: #e5eaf1;
    color: #a3b0c2;
}
QPushButton:default {
    background: #2563eb;
    border-color: #2563eb;
    color: #ffffff;
    font-weight: 600;
}
QPushButton:default:hover {
    background: #1d4ed8;
    border-color: #1d4ed8;
    color: #ffffff;
}
QPushButton:default:pressed {
    background: #1e40af;
    border-color: #1e40af;
}

QLineEdit, QSpinBox, QComboBox {
    background: #ffffff;
    color: #1f2937;
    border: 1px solid #d5ddea;
    border-radius: 6px;
    padding: 4px 8px;
    selection-background-color: #c7ddf5;
    selection-color: #1f2937;
}
QLineEdit:hover, QSpinBox:hover, QComboBox:hover {
    border-color: #b3c9ec;
}
QLineEdit:focus, QSpinBox:focus, QComboBox:focus, QComboBox:on {
    border-color: #3b82f6;
}
QLineEdit:disabled, QSpinBox:disabled, QComboBox:disabled {
    background: #f5f7fa;
    border-color: #e5eaf1;
    color: #a3b0c2;
}
QComboBox {
    padding: 4px 26px 4px 9px;
}
QComboBox::drop-down {
    subcontrol-origin: padding;
    subcontrol-position: top right;
    width: 24px;
    border: none;
    background: transparent;
}
QComboBox::down-arrow {
    image: url(:/icons/chevron-down-12.png);
    width: 12px;
    height: 12px;
}
QComboBox QAbstractItemView {
    background: #ffffff;
    color: #334155;
    border: 1px solid #d5ddea;
    border-radius: 6px;
    padding: 4px;
    outline: 0;
    selection-background-color: #eaf2ff;
    selection-color: #1d4ed8;
}
QComboBox QAbstractItemView::item {
    min-height: 26px;
    padding: 3px 8px;
    border-radius: 4px;
}
QSpinBox {
    padding: 4px 20px 4px 7px;
}
QSpinBox::up-button, QSpinBox::down-button {
    subcontrol-origin: border;
    width: 18px;
    background: transparent;
    border: none;
    border-left: 1px solid #e7ecf3;
}
QSpinBox::up-button {
    subcontrol-position: top right;
    border-top-right-radius: 6px;
}
QSpinBox::down-button {
    subcontrol-position: bottom right;
    border-bottom-right-radius: 6px;
}
QSpinBox::up-button:hover, QSpinBox::down-button:hover {
    background: #eef4ff;
}
QSpinBox::up-arrow {
    image: url(:/icons/chevron-up-12.png);
    width: 10px;
    height: 10px;
}
QSpinBox::down-arrow {
    image: url(:/icons/chevron-down-12.png);
    width: 10px;
    height: 10px;
}

QCheckBox {
    color: #475569;
    spacing: 6px;
}

QTreeWidget, QTreeView {
    background: #ffffff;
    color: #334155;
    border: none;
    outline: 0;
    show-decoration-selected: 0;
}
QTreeWidget#workspaceTree {
    border: none;
    padding: 4px 2px;
}
QTreeWidget#workspaceTree::item {
    padding: 4px 6px;
    border-radius: 6px;
}
QTreeWidget#workspaceTree::item:hover {
    background: #f1f6ff;
    color: #1f2937;
}
QTreeWidget#workspaceTree::item:selected {
    background: #e2edff;
    color: #1d4ed8;
}
QTreeWidget#workspaceTree::branch {
    background: transparent;
}

QTreeWidget#problemView {
    background: #ffffff;
    alternate-background-color: #f8fafc;
    border: none;
}
QTreeWidget#problemView::item {
    padding: 3px 4px;
}
QTreeWidget#problemView::item:selected {
    background: #e2edff;
    color: #1d4ed8;
}

QHeaderView::section {
    background: #f8fafc;
    color: #64748b;
    padding: 5px 8px;
    border: none;
    border-right: 1px solid #e8edf4;
    border-bottom: 1px solid #e2e7ef;
    font-weight: 600;
}
QHeaderView::section:last {
    border-right: none;
}

QPlainTextEdit#logView {
    background: #fbfcfe;
    color: #334155;
    border: none;
    selection-background-color: #c7ddf5;
    selection-color: #1f2937;
}

QWidget#previewToolbar {
    background: #f1f4f9;
    border-bottom: 1px solid #dfe5ee;
}
QWidget#previewToolbar QLabel {
    color: #64748b;
}
QWidget#previewToolbar QToolButton {
    background: transparent;
    color: #475569;
    border: 1px solid transparent;
    border-radius: 6px;
    padding: 4px;
    min-width: 24px;
    min-height: 24px;
}
QWidget#previewToolbar QToolButton:hover {
    background: #e4edfb;
    border-color: #d0e0f9;
}
QWidget#previewToolbar QToolButton:pressed {
    background: #d4e3fb;
}
QWidget#previewToolbar QToolButton:disabled {
    color: #a3b0c2;
}

QAbstractScrollArea#pdfView {
    background: #e8ecf3;
    border: none;
}

QScrollBar:vertical {
    background: transparent;
    width: 12px;
    margin: 2px 2px 2px 0;
}
QScrollBar::handle:vertical {
    background: #c3cddb;
    min-height: 28px;
    border-radius: 4px;
    margin: 0 2px;
}
QScrollBar::handle:vertical:hover {
    background: #9eacc0;
}
QScrollBar::handle:vertical:pressed {
    background: #8496af;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
    background: transparent;
}
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: transparent;
}
QScrollBar:horizontal {
    background: transparent;
    height: 12px;
    margin: 0 2px 2px 2px;
}
QScrollBar::handle:horizontal {
    background: #c3cddb;
    min-width: 28px;
    border-radius: 4px;
    margin: 2px 0;
}
QScrollBar::handle:horizontal:hover {
    background: #9eacc0;
}
QScrollBar::handle:horizontal:pressed {
    background: #8496af;
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
    width: 0px;
    background: transparent;
}
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
    background: transparent;
}
)QSS");
}

void apply(QApplication &application)
{
    if (QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion")))
        application.setStyle(fusion);

    QPalette palette = application.palette();
    palette.setColor(QPalette::Window, QColor(QStringLiteral("#f3f5f9")));
    palette.setColor(QPalette::WindowText, QColor(QStringLiteral("#1f2937")));
    palette.setColor(QPalette::Base, QColor(QStringLiteral("#ffffff")));
    palette.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#f8fafc")));
    palette.setColor(QPalette::Text, QColor(QStringLiteral("#1f2937")));
    palette.setColor(QPalette::Button, QColor(QStringLiteral("#ffffff")));
    palette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#1f2937")));
    palette.setColor(QPalette::BrightText, QColor(QStringLiteral("#ffffff")));
    palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#2563eb")));
    palette.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#ffffff")));
    palette.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#1f2937")));
    palette.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#ffffff")));
    palette.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#94a3b8")));
    palette.setColor(QPalette::Light, QColor(QStringLiteral("#ffffff")));
    palette.setColor(QPalette::Midlight, QColor(QStringLiteral("#e8edf4")));
    palette.setColor(QPalette::Mid, QColor(QStringLiteral("#cfd8e5")));
    palette.setColor(QPalette::Dark, QColor(QStringLiteral("#94a3b8")));
    palette.setColor(QPalette::Shadow, QColor(QStringLiteral("#64748b")));
    palette.setColor(QPalette::Link, QColor(QStringLiteral("#2563eb")));
    palette.setColor(QPalette::LinkVisited, QColor(QStringLiteral("#7c3aed")));
    palette.setColor(QPalette::Disabled, QPalette::WindowText,
                     QColor(QStringLiteral("#94a3b8")));
    palette.setColor(QPalette::Disabled, QPalette::Text,
                     QColor(QStringLiteral("#94a3b8")));
    palette.setColor(QPalette::Disabled, QPalette::ButtonText,
                     QColor(QStringLiteral("#94a3b8")));
    palette.setColor(QPalette::Disabled, QPalette::Highlight,
                     QColor(QStringLiteral("#cbd5e1")));
    palette.setColor(QPalette::Disabled, QPalette::HighlightedText,
                     QColor(QStringLiteral("#f8fafc")));
    application.setPalette(palette);
    application.setStyleSheet(styleSheet());
}

QIcon icon(const QString &name)
{
    return loadIcon(name);
}

QIcon texFileIcon()
{
    static const QIcon cached = loadIcon(QStringLiteral("tex-file"));
    return cached;
}

QIcon folderIcon()
{
    static const QIcon cached = loadIcon(QStringLiteral("folder"));
    return cached;
}

QIcon genericFileIcon()
{
    static const QIcon cached = loadIcon(QStringLiteral("file"));
    return cached;
}

QIcon fileIconForPath(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("tex") || suffix == QLatin1String("ltx")
        || suffix == QLatin1String("sty") || suffix == QLatin1String("cls")) {
        return texFileIcon();
    }
    return genericFileIcon();
}

} // namespace mmstex::theme
