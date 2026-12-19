#include "app/MainWindow.h"

#include "app/Theme.h"
#include "app/SideBar.h"
#include "build/ProjectSupport.h"
#include "build/TexEnvironment.h"
#include "editor/TexEditor.h"
#include "preview/PreviewClient.h"
#include "preview/PreviewPanel.h"
#include "preview/SyncTex.h"

#include <QAbstractButton>
#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

namespace {

constexpr int kRecentFileLimit = 10;
constexpr int kRecentWorkspaceLimit = 8;
constexpr int kWorkspacePathRole = Qt::UserRole;
constexpr int kWorkspaceIsDirRole = Qt::UserRole + 1;
constexpr int kWorkspaceLoadedRole = Qt::UserRole + 2;
constexpr int kDefaultPointSize = 11;
constexpr int kMinPointSize = 6;
constexpr int kMaxPointSize = 48;
constexpr int kLogFlushIntervalMs = 50;
constexpr int kLogFlushThreshold = 64 * 1024;
constexpr int kSideBarDefaultWidth = 280;
constexpr int kSideBarContentMinWidth = 220;

QString normalizedExistingPath(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical);
}

bool pathsEqual(const QString &a, const QString &b)
{
    return QString::compare(QDir::cleanPath(a), QDir::cleanPath(b),
                            Qt::CaseInsensitive)
           == 0;
}

QString workspacePathKey(const QString &path)
{
    return QDir::cleanPath(path).toLower();
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_builder(new mmstex::BuildService(this))
{
    setWindowTitle(QStringLiteral("MMSTex"));
    resize(1180, 780);
    setMinimumSize(760, 480);

    setupUi();
    loadSettings();
    initializeTexEnvironment();

    connect(m_builder, &mmstex::BuildService::outputReady,
            this, &MainWindow::onBuildOutput);
    connect(m_builder, &mmstex::BuildService::finished,
            this, &MainWindow::onBuildFinished);

    updateCurrentDocument();
}

void MainWindow::setupUi()
{
    setupActions();

    m_findBar = new QWidget(this);
    setupFindBar();

    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("editorTabs"));
    m_tabs->setDocumentMode(true);
    m_tabs->setMovable(true);
    m_tabs->setTabsClosable(true);
    m_tabs->setElideMode(Qt::ElideMiddle);
    m_tabs->setIconSize(QSize(18, 18));

    auto *editorPane = new QWidget(this);
    editorPane->setMinimumWidth(280);
    auto *editorLayout = new QVBoxLayout(editorPane);
    editorLayout->setContentsMargins(0, 0, 0, 0);
    editorLayout->setSpacing(0);
    editorLayout->addWidget(m_tabs, 1);
    editorLayout->addWidget(m_findBar);

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(6);
    m_splitter->addWidget(editorPane);
    m_splitter->setStretchFactor(0, 1);
    setCentralWidget(m_splitter);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        checkExternalChangeOnActivation(editorAt(index));
        updateCurrentDocument();
    });
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::closeTab);

    setupBuildDock();
    setupSideBar();
    setupPreviewPanel();
    setupMenus();
    setupToolBar();
    setupStatusBar();
}

void MainWindow::setupActions()
{
    const auto makeAction = [this](const QString &text,
                                   const QKeySequence &shortcut = QKeySequence()) {
        auto *action = new QAction(text, this);
        if (!shortcut.isEmpty())
            action->setShortcut(shortcut);
        return action;
    };

    m_newAction = makeAction(tr("新建"), QKeySequence(QStringLiteral("Ctrl+N")));
    m_openAction = makeAction(tr("打开…"), QKeySequence(QStringLiteral("Ctrl+O")));
    m_saveAction = makeAction(tr("保存"), QKeySequence(QStringLiteral("Ctrl+S")));
    m_saveAsAction = makeAction(tr("另存为…"),
                                QKeySequence(QStringLiteral("Ctrl+Shift+S")));
    m_closeAction = makeAction(tr("关闭标签页"), QKeySequence(QStringLiteral("Ctrl+W")));
    m_exitAction = makeAction(tr("退出"), QKeySequence(QStringLiteral("Ctrl+Q")));

    m_newAction->setIcon(mmstex::theme::icon(QStringLiteral("new-file")));
    m_openAction->setIcon(mmstex::theme::folderIcon());
    m_openAction->setIconText(tr("打开"));
    m_saveAction->setIcon(mmstex::theme::icon(QStringLiteral("save-file")));
    m_closeAction->setIcon(mmstex::theme::icon(QStringLiteral("close")));

    connect(m_newAction, &QAction::triggered, this, &MainWindow::newFile);
    connect(m_openAction, &QAction::triggered, this, &MainWindow::openFilesDialog);
    connect(m_saveAction, &QAction::triggered, this, &MainWindow::saveCurrent);
    connect(m_saveAsAction, &QAction::triggered, this, &MainWindow::saveCurrentAs);
    connect(m_closeAction, &QAction::triggered, this, &MainWindow::closeCurrentTab);
    connect(m_exitAction, &QAction::triggered, this, &QWidget::close);

    m_undoAction = makeAction(tr("撤销"), QKeySequence(QStringLiteral("Ctrl+Z")));
    m_redoAction = makeAction(tr("重做"), QKeySequence(QStringLiteral("Ctrl+Y")));
    m_cutAction = makeAction(tr("剪切"), QKeySequence(QStringLiteral("Ctrl+X")));
    m_copyAction = makeAction(tr("复制"), QKeySequence(QStringLiteral("Ctrl+C")));
    m_pasteAction = makeAction(tr("粘贴"), QKeySequence(QStringLiteral("Ctrl+V")));
    m_selectAllAction = makeAction(tr("全选"), QKeySequence(QStringLiteral("Ctrl+A")));

    connect(m_undoAction, &QAction::triggered, this, [this] {
        if (TexEditor *editor = currentEditor())
            editor->undo();
    });
    connect(m_redoAction, &QAction::triggered, this, [this] {
        if (TexEditor *editor = currentEditor())
            editor->redo();
    });
    connect(m_cutAction, &QAction::triggered, this, [this] {
        if (TexEditor *editor = currentEditor())
            editor->cut();
    });
    connect(m_copyAction, &QAction::triggered, this, [this] {
        if (TexEditor *editor = currentEditor())
            editor->copy();
    });
    connect(m_pasteAction, &QAction::triggered, this, [this] {
        if (TexEditor *editor = currentEditor())
            editor->paste();
    });
    connect(m_selectAllAction, &QAction::triggered, this, [this] {
        if (TexEditor *editor = currentEditor())
            editor->selectAll();
    });

    m_findAction = makeAction(tr("查找…"), QKeySequence(QStringLiteral("Ctrl+F")));
    m_replaceAction = makeAction(tr("替换…"), QKeySequence(QStringLiteral("Ctrl+H")));
    m_findNextAction = makeAction(tr("查找下一个"), QKeySequence(QStringLiteral("F3")));
    m_findPrevAction = makeAction(tr("查找上一个"),
                                  QKeySequence(QStringLiteral("Shift+F3")));
    m_gotoAction = makeAction(tr("跳转到行…"), QKeySequence(QStringLiteral("Ctrl+G")));
    connect(m_findAction, &QAction::triggered, this, [this] { showFindBar(false); });
    connect(m_replaceAction, &QAction::triggered, this, [this] { showFindBar(true); });
    connect(m_findNextAction, &QAction::triggered, this, [this] { findNext(false); });
    connect(m_findPrevAction, &QAction::triggered, this, [this] { findNext(true); });
    connect(m_gotoAction, &QAction::triggered, this, &MainWindow::gotoLine);

    m_wrapAction = makeAction(tr("自动换行"));
    m_wrapAction->setCheckable(true);
    m_wrapAction->setChecked(false);
    m_zoomInAction = makeAction(tr("放大字号"), QKeySequence(QStringLiteral("Ctrl+=")));
    m_zoomOutAction = makeAction(tr("缩小字号"), QKeySequence(QStringLiteral("Ctrl+-")));
    m_resetZoomAction = makeAction(tr("重置字号"), QKeySequence(QStringLiteral("Ctrl+0")));
    connect(m_wrapAction, &QAction::toggled, this, &MainWindow::setWordWrapEnabled);
    connect(m_zoomInAction, &QAction::triggered, this, &MainWindow::zoomIn);
    connect(m_zoomOutAction, &QAction::triggered, this, &MainWindow::zoomOut);
    connect(m_resetZoomAction, &QAction::triggered, this, &MainWindow::resetZoom);

    m_previewToggleAction = makeAction(tr("PDF 预览面板"));
    m_previewToggleAction->setCheckable(true);
    m_previewToggleAction->setChecked(true);

    m_openWorkspaceAction = makeAction(tr("打开工作区…"),
                                       QKeySequence(QStringLiteral("Ctrl+Shift+O")));
    m_openWorkspaceAction->setIcon(mmstex::theme::icon(QStringLiteral("workspace")));
    m_closeWorkspaceAction = makeAction(tr("关闭工作区"));
    m_refreshWorkspaceAction = makeAction(tr("刷新工作区"),
                                          QKeySequence(QStringLiteral("F5")));
    connect(m_openWorkspaceAction, &QAction::triggered,
            this, &MainWindow::openWorkspaceDialog);
    connect(m_closeWorkspaceAction, &QAction::triggered,
            this, &MainWindow::closeWorkspace);
    connect(m_refreshWorkspaceAction, &QAction::triggered,
            this, &MainWindow::refreshWorkspace);

    m_buildAction = makeAction(tr("编译"), QKeySequence(QStringLiteral("Ctrl+B")));
    m_buildAction->setIcon(mmstex::theme::icon(QStringLiteral("build")));
    m_cancelAction = makeAction(tr("停止编译"));
    m_cancelAction->setIcon(mmstex::theme::icon(QStringLiteral("stop")));
    m_cancelAction->setIconText(tr("停止"));
    m_openPdfAction = makeAction(tr("用系统默认查看器打开 PDF"),
                                 QKeySequence(QStringLiteral("Ctrl+Shift+V")));
    m_openPdfAction->setIcon(mmstex::theme::icon(QStringLiteral("open-pdf")));
    m_openPdfAction->setIconText(tr("打开 PDF"));
    m_openPdfAfterBuildAction = makeAction(tr("编译成功后自动用系统查看器打开 PDF"));
    m_openPdfAfterBuildAction->setCheckable(true);
    m_openPdfAfterBuildAction->setChecked(false);
    m_forwardSearchAction = makeAction(tr("SyncTeX 正向搜索"),
                                       QKeySequence(QStringLiteral("Ctrl+Shift+F")));
    m_sumatraForwardAction = makeAction(tr("在 SumatraPDF 中正向搜索"));
    m_configureInverseAction = makeAction(tr("配置 SumatraPDF 反向搜索…"));
    m_chooseTexBinAction = makeAction(tr("选择 TeX bin 目录…"));

    connect(m_buildAction, &QAction::triggered, this, &MainWindow::build);
    connect(m_cancelAction, &QAction::triggered, this, &MainWindow::cancelBuild);
    connect(m_openPdfAction, &QAction::triggered, this, &MainWindow::openLastPdf);
    connect(m_forwardSearchAction, &QAction::triggered, this, &MainWindow::forwardSearch);
    connect(m_sumatraForwardAction, &QAction::triggered,
            this, &MainWindow::sumatraForwardSearch);
    connect(m_configureInverseAction, &QAction::triggered,
            this, &MainWindow::configureSumatraInverseSearch);
    connect(m_chooseTexBinAction, &QAction::triggered,
            this, &MainWindow::chooseTexBinDirectory);
    connect(m_previewToggleAction, &QAction::toggled,
            this, &MainWindow::setPreviewVisible);
}

void MainWindow::setupMenus()
{
    QMenu *fileMenu = menuBar()->addMenu(tr("文件(&F)"));
    fileMenu->addAction(m_newAction);
    fileMenu->addAction(m_openAction);
    fileMenu->addAction(m_openWorkspaceAction);
    m_recentMenu = fileMenu->addMenu(tr("最近打开"));
    updateRecentFilesMenu();
    m_recentWorkspaceMenu = fileMenu->addMenu(tr("最近工作区"));
    updateRecentWorkspaceMenu();
    fileMenu->addSeparator();
    fileMenu->addAction(m_saveAction);
    fileMenu->addAction(m_saveAsAction);
    fileMenu->addSeparator();
    fileMenu->addAction(m_closeAction);
    fileMenu->addAction(m_closeWorkspaceAction);
    fileMenu->addAction(m_refreshWorkspaceAction);
    fileMenu->addSeparator();
    fileMenu->addAction(m_exitAction);

    QMenu *editMenu = menuBar()->addMenu(tr("编辑(&E)"));
    editMenu->addAction(m_undoAction);
    editMenu->addAction(m_redoAction);
    editMenu->addSeparator();
    editMenu->addAction(m_cutAction);
    editMenu->addAction(m_copyAction);
    editMenu->addAction(m_pasteAction);
    editMenu->addSeparator();
    editMenu->addAction(m_selectAllAction);
    editMenu->addSeparator();
    editMenu->addAction(m_findAction);
    editMenu->addAction(m_replaceAction);
    editMenu->addAction(m_findNextAction);
    editMenu->addAction(m_findPrevAction);
    editMenu->addAction(m_gotoAction);

    QMenu *viewMenu = menuBar()->addMenu(tr("视图(&V)"));
    viewMenu->addAction(m_wrapAction);
    viewMenu->addSeparator();
    viewMenu->addAction(m_zoomInAction);
    viewMenu->addAction(m_zoomOutAction);
    viewMenu->addAction(m_resetZoomAction);
    viewMenu->addSeparator();
    if (m_sideBarDock) {
        m_sideBarToggleAction = m_sideBarDock->toggleViewAction();
        m_sideBarToggleAction->setText(tr("左边栏"));
        viewMenu->addAction(m_sideBarToggleAction);
    }
    viewMenu->addAction(m_previewToggleAction);

    QMenu *buildMenu = menuBar()->addMenu(tr("构建(&B)"));
    buildMenu->addAction(m_buildAction);
    buildMenu->addAction(m_cancelAction);
    buildMenu->addSeparator();
    buildMenu->addAction(m_chooseTexBinAction);
    buildMenu->addSeparator();
    buildMenu->addAction(m_openPdfAfterBuildAction);
    buildMenu->addAction(m_openPdfAction);
    buildMenu->addSeparator();
    buildMenu->addAction(m_forwardSearchAction);
    buildMenu->addAction(m_sumatraForwardAction);
    buildMenu->addAction(m_configureInverseAction);
    updateWorkspaceActions();
}

void MainWindow::setupToolBar()
{
    QToolBar *toolBar = addToolBar(tr("主工具栏"));
    toolBar->setObjectName(QStringLiteral("mainToolBar"));
    toolBar->setMovable(false);
    toolBar->setIconSize(QSize(18, 18));
    toolBar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    toolBar->addAction(m_newAction);
    toolBar->addAction(m_openAction);
    toolBar->addAction(m_saveAction);
    toolBar->addSeparator();
    toolBar->addAction(m_buildAction);
    toolBar->addAction(m_cancelAction);
    toolBar->addSeparator();

    auto *engineLabel = new QLabel(tr("引擎"), this);
    engineLabel->setObjectName(QStringLiteral("toolbarLabel"));
    toolBar->addWidget(engineLabel);
    m_engineCombo = new QComboBox(this);
    m_engineCombo->addItem(QStringLiteral("XeLaTeX"), QStringLiteral("xelatex"));
    m_engineCombo->addItem(QStringLiteral("LuaLaTeX"), QStringLiteral("lualatex"));
    m_engineCombo->addItem(QStringLiteral("PDFLaTeX"), QStringLiteral("pdflatex"));
    m_engineCombo->setToolTip(tr("编译项目根文档时使用的 TeX 引擎"));
    m_engineCombo->setMinimumWidth(108);
    toolBar->addWidget(m_engineCombo);

    toolBar->addSeparator();
    toolBar->addAction(m_openPdfAction);

    if (QWidget *buildButton = toolBar->widgetForAction(m_buildAction))
        buildButton->setProperty("accent", true);
}

void MainWindow::setupStatusBar()
{
    statusBar()->showMessage(tr("就绪"));
    m_cursorLabel = new QLabel(this);
    m_cursorLabel->setMinimumWidth(130);
    m_cursorLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    statusBar()->addPermanentWidget(m_cursorLabel);
}

void MainWindow::setupBuildDock()
{
    m_buildDock = new QDockWidget(tr("构建输出"), this);
    m_buildDock->setObjectName(QStringLiteral("buildDock"));
    m_buildDock->setAllowedAreas(Qt::BottomDockWidgetArea);
    m_buildDock->setFeatures(QDockWidget::DockWidgetClosable
                             | QDockWidget::DockWidgetMovable);

    m_buildTabs = new QTabWidget(m_buildDock);
    m_buildTabs->setObjectName(QStringLiteral("buildTabs"));
    m_buildTabs->setDocumentMode(true);

    m_problemView = new QTreeWidget(m_buildTabs);
    m_problemView->setObjectName(QStringLiteral("problemView"));
    m_problemView->setColumnCount(4);
    m_problemView->setHeaderLabels(
        {tr("类型"), tr("行"), tr("文件"), tr("信息")});
    m_problemView->setRootIsDecorated(false);
    m_problemView->setAlternatingRowColors(true);
    m_problemView->setUniformRowHeights(true);
    m_problemView->setAllColumnsShowFocus(true);
    m_problemView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_problemView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_problemView->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_problemView->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_problemView->header()->setSectionResizeMode(2, QHeaderView::Interactive);
    m_problemView->header()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_problemView->setColumnWidth(2, 180);
    m_problemView->setAccessibleName(tr("构建问题列表"));
    connect(m_problemView, &QTreeWidget::itemClicked,
            this, &MainWindow::onIssueActivated);

    m_logView = new QPlainTextEdit(m_buildTabs);
    m_logView->setObjectName(QStringLiteral("logView"));
    m_logView->setReadOnly(true);
    m_logView->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_logView->setMaximumBlockCount(4000);
    QFont logFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    logFont.setPointSize(10);
    m_logView->setFont(logFont);
    m_logView->setAccessibleName(tr("编译日志"));

    m_logFlushTimer = new QTimer(this);
    m_logFlushTimer->setSingleShot(true);
    m_logFlushTimer->setInterval(kLogFlushIntervalMs);
    connect(m_logFlushTimer, &QTimer::timeout, this, &MainWindow::flushLogOutput);

    m_buildTabs->addTab(m_problemView, tr("问题"));
    m_buildTabs->addTab(m_logView, tr("编译日志"));
    m_buildDock->setWidget(m_buildTabs);
    addDockWidget(Qt::BottomDockWidgetArea, m_buildDock);
    resizeDocks({m_buildDock}, {210}, Qt::Vertical);
    m_buildDock->hide();
}

void MainWindow::setupSideBar()
{
    m_sideBarDock = new QDockWidget(this);
    m_sideBarDock->setObjectName(QStringLiteral("leftSideBarDock"));
    m_sideBarDock->setAllowedAreas(Qt::LeftDockWidgetArea);
    m_sideBarDock->setFeatures(QDockWidget::NoDockWidgetFeatures);
    m_sideBarDock->setTitleBarWidget(new QWidget(m_sideBarDock));

    m_sideBar = new SideBar(m_sideBarDock);
    m_sideBar->setObjectName(QStringLiteral("leftSideBar"));

    auto *workspacePage = new QWidget(m_sideBar);
    workspacePage->setObjectName(QStringLiteral("workspacePage"));
    workspacePage->setMinimumWidth(kSideBarContentMinWidth);
    auto *pageLayout = new QVBoxLayout(workspacePage);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    pageLayout->setSpacing(0);

    m_workspaceHeader = new QLabel(tr("工作区"), workspacePage);
    m_workspaceHeader->setObjectName(QStringLiteral("sideBarHeader"));
    m_workspaceHeader->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    pageLayout->addWidget(m_workspaceHeader);

    m_workspaceContent = new QStackedWidget(workspacePage);
    m_workspaceContent->setObjectName(QStringLiteral("workspaceContent"));

    m_workspaceEmptyPage = new QWidget(m_workspaceContent);
    m_workspaceEmptyPage->setObjectName(QStringLiteral("workspaceEmptyPage"));
    auto *emptyLayout = new QVBoxLayout(m_workspaceEmptyPage);
    emptyLayout->setContentsMargins(18, 24, 18, 24);
    emptyLayout->setSpacing(10);
    auto *emptyLabel = new QLabel(tr("尚未打开工作区"), m_workspaceEmptyPage);
    emptyLabel->setObjectName(QStringLiteral("workspaceEmptyLabel"));
    emptyLabel->setAlignment(Qt::AlignCenter);
    emptyLabel->setWordWrap(true);
    auto *openButton = new QPushButton(tr("打开工作区…"), m_workspaceEmptyPage);
    openButton->setObjectName(QStringLiteral("workspaceEmptyOpenButton"));
    openButton->setIcon(mmstex::theme::icon(QStringLiteral("workspace")));
    connect(openButton, &QPushButton::clicked, this, &MainWindow::openWorkspaceDialog);
    emptyLayout->addStretch(1);
    emptyLayout->addWidget(emptyLabel);
    emptyLayout->addWidget(openButton, 0, Qt::AlignHCenter);
    emptyLayout->addStretch(1);

    m_workspaceTree = new QTreeWidget(m_workspaceContent);
    m_workspaceTree->setObjectName(QStringLiteral("workspaceTree"));
    m_workspaceTree->setIconSize(QSize(18, 18));
    m_workspaceTree->setIndentation(16);
    m_workspaceTree->setHeaderHidden(true);
    m_workspaceTree->setUniformRowHeights(true);
    m_workspaceTree->setAnimated(false);
    m_workspaceTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_workspaceTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_workspaceTree->setAccessibleName(tr("工作区文件树"));
    connect(m_workspaceTree, &QTreeWidget::itemExpanded,
            this, &MainWindow::onWorkspaceItemExpanded);
    connect(m_workspaceTree, &QTreeWidget::itemDoubleClicked,
            this, &MainWindow::onWorkspaceItemDoubleClicked);

    m_workspaceContent->addWidget(m_workspaceEmptyPage);
    m_workspaceContent->addWidget(m_workspaceTree);
    m_workspaceContent->setCurrentWidget(m_workspaceEmptyPage);
    pageLayout->addWidget(m_workspaceContent, 1);

    m_workspacePanelIndex = m_sideBar->addPanel(
        workspacePage, mmstex::theme::icon(QStringLiteral("workspace")),
        tr("工作区"), tr("工作区文件树"));
    if (QToolButton *workspaceButton = m_sideBar->buttonAt(m_workspacePanelIndex)) {
        workspaceButton->setObjectName(QStringLiteral("sideBarWorkspaceButton"));
    }

    m_sideBarDock->setWidget(m_sideBar);
    addDockWidget(Qt::LeftDockWidgetArea, m_sideBarDock);
    resizeDocks({m_sideBarDock}, {kSideBarDefaultWidth}, Qt::Horizontal);
    m_sideBarExpandedWidth = kSideBarDefaultWidth;

    connect(m_sideBar, &SideBar::panelOpenChanged, this, [this](bool open) {
        if (!m_sideBarDock)
            return;
        if (!open) {
            const int width = m_sideBarDock->width();
            if (width >= kSideBarContentMinWidth)
                m_sideBarExpandedWidth = width;
        }
        applySideBarWidth();
        QTimer::singleShot(0, this, &MainWindow::applySideBarWidth);
    });
}

void MainWindow::applySideBarWidth()
{
    if (!m_sideBar || !m_sideBarDock)
        return;
    const int width = m_sideBar->isPanelOpen()
                          ? qMax(kSideBarContentMinWidth + SideBar::railWidth(),
                                 m_sideBarExpandedWidth)
                          : SideBar::railWidth();
    resizeDocks({m_sideBarDock}, {width}, Qt::Horizontal);
}

void MainWindow::setupPreviewPanel()
{
    m_previewClient = new mmstex::preview::PreviewClient(this);

    m_previewPanel = new PreviewPanel(m_previewClient);
    m_previewPanel->setAccessibleName(tr("PDF 预览面板"));
    m_previewPanel->setMinimumWidth(260);
    m_splitter->addWidget(m_previewPanel);
    m_splitter->setStretchFactor(1, 1);
    m_previewSizes = {1, 1};
    m_splitter->setSizes(m_previewSizes);
    m_previewPanel->show();

    connect(m_previewPanel, &PreviewPanel::documentLoaded,
            this, &MainWindow::onPreviewDocumentLoaded);
    connect(m_previewPanel, &PreviewPanel::documentLoadFailed,
            this, &MainWindow::onPreviewDocumentLoadFailed);
    connect(m_previewPanel, &PreviewPanel::reverseSearchRequested, this,
            [this](int pageOneBased, const QPointF &point) {
                reverseSyncAt(pageOneBased, point.x(), point.y());
            });
}

void MainWindow::setupFindBar()
{
    m_findBar->setObjectName(QStringLiteral("findBar"));
    auto *layout = new QHBoxLayout(m_findBar);
    layout->setContentsMargins(10, 6, 10, 6);
    layout->setSpacing(6);

    m_findEdit = new QLineEdit(m_findBar);
    m_findEdit->setPlaceholderText(tr("查找"));
    m_findEdit->setMinimumWidth(160);
    m_replaceEdit = new QLineEdit(m_findBar);
    m_replaceEdit->setPlaceholderText(tr("替换为"));
    m_replaceEdit->setMinimumWidth(160);
    m_findNextButton = new QPushButton(tr("下一个"), m_findBar);
    m_findPrevButton = new QPushButton(tr("上一个"), m_findBar);
    m_replaceButton = new QPushButton(tr("替换"), m_findBar);
    m_replaceAllButton = new QPushButton(tr("全部替换"), m_findBar);
    m_caseCheck = new QCheckBox(tr("区分大小写"), m_findBar);
    m_closeFindButton = new QPushButton(tr("关闭"), m_findBar);

    layout->addWidget(m_findEdit, 1);
    layout->addWidget(m_replaceEdit, 1);
    layout->addWidget(m_findPrevButton);
    layout->addWidget(m_findNextButton);
    layout->addWidget(m_replaceButton);
    layout->addWidget(m_replaceAllButton);
    layout->addWidget(m_caseCheck);
    layout->addWidget(m_closeFindButton);

    connect(m_findEdit, &QLineEdit::returnPressed, this, [this] { findNext(false); });
    connect(m_replaceEdit, &QLineEdit::returnPressed, this, &MainWindow::replaceCurrent);
    connect(m_findNextButton, &QPushButton::clicked, this, [this] { findNext(false); });
    connect(m_findPrevButton, &QPushButton::clicked, this, [this] { findNext(true); });
    connect(m_replaceButton, &QPushButton::clicked, this, &MainWindow::replaceCurrent);
    connect(m_replaceAllButton, &QPushButton::clicked, this, &MainWindow::replaceAll);
    connect(m_closeFindButton, &QPushButton::clicked, this, [this] {
        m_findBar->hide();
        if (TexEditor *editor = currentEditor())
            editor->setFocus();
    });
    m_findEdit->installEventFilter(this);
    m_replaceEdit->installEventFilter(this);
    m_findBar->hide();
}

void MainWindow::loadSettings()
{
    QSettings settings;
    if (settings.contains(QStringLiteral("window/geometry")))
        restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray());
    const bool hasWindowState = settings.contains(QStringLiteral("window/state"));
    if (hasWindowState)
        restoreState(settings.value(QStringLiteral("window/state")).toByteArray());

    const QString engine = settings.value(QStringLiteral("build/engine"),
                                          QStringLiteral("xelatex")).toString();
    const int engineIndex = m_engineCombo->findData(engine);
    if (engineIndex >= 0)
        m_engineCombo->setCurrentIndex(engineIndex);

    m_openPdfAfterBuildAction->setChecked(
        settings.value(QStringLiteral("preview/openExternalAfterBuild"), false).toBool());
    m_editorPointSize = qBound(kMinPointSize,
                               settings.value(QStringLiteral("editor/fontSize"),
                                              kDefaultPointSize).toInt(),
                               kMaxPointSize);
    m_wrapAction->setChecked(settings.value(QStringLiteral("editor/wordWrap"), false).toBool());
    m_recentFiles = settings.value(QStringLiteral("files/recent")).toStringList();
    updateRecentFilesMenu();
    m_recentWorkspaces =
        settings.value(QStringLiteral("workspace/recent")).toStringList();
    updateRecentWorkspaceMenu();

    const QVariantList savedSizes =
        settings.value(QStringLiteral("preview/splitterSizes")).toList();
    if (savedSizes.size() == 2) {
        QList<int> sizes;
        for (const QVariant &value : savedSizes) {
            bool ok = false;
            const int size = value.toInt(&ok);
            if (!ok || size <= 0)
                break;
            sizes.append(size);
        }
        if (sizes.size() == 2) {
            m_previewSizes = sizes;
            m_hasSavedPreviewSizes = true;
        }
    }
    setPreviewVisible(
        settings.value(QStringLiteral("preview/visible"), true).toBool());
    if (m_sideBar) {
        m_sideBar->setCurrentIndex(m_workspacePanelIndex);
        m_sideBar->setPanelOpen(
            settings.value(QStringLiteral("sidebar/panelOpen"), true).toBool());
    }

    const QString savedWorkspace =
        settings.value(QStringLiteral("workspace/path")).toString();
    if (!savedWorkspace.isEmpty() && QFileInfo(savedWorkspace).isDir()) {
        openWorkspace(savedWorkspace, !hasWindowState);
    } else {
        updateWorkspaceActions();
    }
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    if (m_initialSplitApplied)
        return;
    m_initialSplitApplied = true;
    QTimer::singleShot(0, this, [this] {
        if (!m_previewPanel || m_previewPanel->isHidden())
            return;
        applyPreviewSizes(m_hasSavedPreviewSizes ? m_previewSizes
                                                  : QList<int>{1, 1});
    });
}

void MainWindow::saveSettings()
{
    QSettings settings;
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/state"), saveState());
    QList<int> sizes = m_splitter->sizes();
    if (m_previewPanel && m_previewPanel->isHidden()
        && m_previewSizes.size() == 2) {
        sizes = m_previewSizes;
    }
    QVariantList savedSizes;
    for (int size : sizes)
        savedSizes.append(size);
    settings.setValue(QStringLiteral("preview/splitterSizes"), savedSizes);
    settings.setValue(QStringLiteral("preview/visible"),
                      m_previewToggleAction->isChecked());
    if (m_sideBar)
        settings.setValue(QStringLiteral("sidebar/panelOpen"), m_sideBar->isPanelOpen());
    settings.setValue(QStringLiteral("build/engine"), m_engineCombo->currentData().toString());
    settings.setValue(QStringLiteral("preview/openExternalAfterBuild"),
                      m_openPdfAfterBuildAction->isChecked());
    settings.setValue(QStringLiteral("editor/fontSize"), m_editorPointSize);
    settings.setValue(QStringLiteral("editor/wordWrap"), m_wordWrap);
    settings.setValue(QStringLiteral("files/recent"), m_recentFiles);
    if (!m_workspaceRoot.isEmpty())
        settings.setValue(QStringLiteral("workspace/path"), m_workspaceRoot);
    else
        settings.remove(QStringLiteral("workspace/path"));
    settings.setValue(QStringLiteral("workspace/recent"), m_recentWorkspaces);
}

void MainWindow::initializeTexEnvironment()
{
    const QSettings settings;
    const QString saved = settings.value(QStringLiteral("build/texBinDir")).toString();
    const auto engineOnPath = [] {
        const QStringList engines = mmstex::texenv::supportedEngines();
        for (const QString &engine : engines) {
            if (!QStandardPaths::findExecutable(engine).isEmpty())
                return true;
        }
        return false;
    };

    QStringList candidates;
    if (!saved.isEmpty())
        candidates << saved;
    if (!engineOnPath())
        candidates << mmstex::texenv::autoDetectCandidates();
    const QString resolved = mmstex::texenv::findTexBinDirectory(candidates);
    if (!resolved.isEmpty()) {
        mmstex::texenv::prependProcessPath(resolved);
        m_texBinDir = resolved;
    }

    if (!engineOnPath()) {
        statusBar()->showMessage(
            tr("未检测到 TeX 引擎：请安装 TeX Live 或 MiKTeX，或在「构建」菜单选择 TeX bin 目录"),
            15000);
    } else if (mmstex::synctex::findSyncTexExecutable().isEmpty()) {
        statusBar()->showMessage(
            tr("已检测到 TeX 引擎，但未找到 synctex.exe，双向定位不可用"), 10000);
    }
}

void MainWindow::chooseTexBinDirectory()
{
    const QString start = !m_texBinDir.isEmpty() ? m_texBinDir : QDir::homePath();
    const QString selected = QFileDialog::getExistingDirectory(
        this, tr("选择 TeX bin 目录"), start,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (selected.isEmpty())
        return;
    const QString clean = QDir::cleanPath(selected);
    if (!mmstex::texenv::directoryHasEngine(clean)) {
        QMessageBox::warning(
            this, tr("TeX 目录无效"),
            tr("该目录下未找到 xelatex、lualatex 或 pdflatex。请选择 TeX 发行版的 bin 目录（例如 TeX Live 的 bin/windows）。"));
        return;
    }

    mmstex::texenv::prependProcessPath(clean);
    m_texBinDir = clean;
    QSettings settings;
    settings.setValue(QStringLiteral("build/texBinDir"), clean);

    QString message = tr("已设置 TeX 目录：%1").arg(QDir::toNativeSeparators(clean));
    if (!mmstex::texenv::directoryHasSyncTex(clean)) {
        message += tr("（该目录未找到 synctex.exe，双向定位不可用）");
    }
    statusBar()->showMessage(message, 8000);
}

TexEditor *MainWindow::createEditor()
{
    auto *editor = new TexEditor(m_tabs);
    applyEditorSettings(editor);
    connect(editor->document(), &QTextDocument::modificationChanged,
            this, [this, editor](bool) { updateTabTitle(editor); });
    connect(editor, &QPlainTextEdit::cursorPositionChanged, this, [this, editor] {
        if (editor == currentEditor())
            updateCursorStatus();
    });
    connect(editor, &TexEditor::pointSizeChanged, this, [this](int pointSize) {
        m_editorPointSize = pointSize;
    });
    return editor;
}

void MainWindow::applyEditorSettings(TexEditor *editor)
{
    if (!editor)
        return;
    editor->setEditorPointSize(m_editorPointSize);
    editor->setLineWrapMode(m_wordWrap ? QPlainTextEdit::WidgetWidth
                                       : QPlainTextEdit::NoWrap);
}

TexEditor *MainWindow::currentEditor() const
{
    return qobject_cast<TexEditor *>(m_tabs ? m_tabs->currentWidget() : nullptr);
}

TexEditor *MainWindow::editorAt(int index) const
{
    return qobject_cast<TexEditor *>(m_tabs ? m_tabs->widget(index) : nullptr);
}

int MainWindow::documentCount() const
{
    return m_tabs ? m_tabs->count() : 0;
}

int MainWindow::findEditor(const QString &absolutePath) const
{
    const QString wanted = QDir::cleanPath(absolutePath);
    for (int i = 0; i < m_tabs->count(); ++i) {
        TexEditor *editor = editorAt(i);
        if (!editor || editor->filePath().isEmpty())
            continue;
        if (QString::compare(QDir::cleanPath(editor->filePath()),
                             wanted, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}

QString MainWindow::editorTitle(TexEditor *editor) const
{
    if (!editor)
        return {};
    QString title = editor->filePath().isEmpty()
                        ? editor->untitledName()
                        : QFileInfo(editor->filePath()).fileName();
    if (editor->document()->isModified())
        title += QStringLiteral(" *");
    return title;
}

void MainWindow::updateTabTitle(TexEditor *editor)
{
    const int index = m_tabs->indexOf(editor);
    if (index < 0)
        return;
    const QString title = editorTitle(editor);
    m_tabs->setTabText(index, title);
    m_tabs->setTabIcon(index, mmstex::theme::fileIconForPath(
                                 editor->filePath().isEmpty() ? editor->untitledName()
                                                              : editor->filePath()));
    m_tabs->setTabToolTip(index, editor->filePath().isEmpty()
                                    ? title
                                    : QDir::toNativeSeparators(editor->filePath()));
    if (editor == currentEditor())
        setWindowTitle(QStringLiteral("%1 - MMSTex").arg(title));
}

void MainWindow::updateCurrentDocument()
{
    TexEditor *editor = currentEditor();
    const bool hasDocument = editor != nullptr;
    const bool building = m_builder->isRunning();

    setWindowTitle(hasDocument
                       ? QStringLiteral("%1 - MMSTex").arg(editorTitle(editor))
                       : QStringLiteral("MMSTex"));

    for (QAction *action : {m_saveAction, m_saveAsAction, m_closeAction,
                            m_undoAction, m_redoAction, m_cutAction, m_copyAction,
                            m_pasteAction, m_selectAllAction, m_findAction,
                            m_replaceAction, m_findNextAction, m_findPrevAction,
                            m_gotoAction, m_wrapAction, m_zoomInAction,
                            m_zoomOutAction, m_resetZoomAction}) {
        action->setEnabled(hasDocument);
    }
    m_buildAction->setEnabled(hasDocument && !building);
    m_cancelAction->setEnabled(building);
    m_engineCombo->setEnabled(!building);
    const bool hasPdf = !m_lastPdf.isEmpty() && QFileInfo::exists(m_lastPdf);
    m_openPdfAction->setEnabled(hasPdf);
    m_forwardSearchAction->setEnabled(hasPdf && hasDocument);
    m_sumatraForwardAction->setEnabled(hasPdf);
    updateCursorStatus();
}

void MainWindow::updateCursorStatus()
{
    TexEditor *editor = currentEditor();
    if (!editor) {
        m_cursorLabel->clear();
        return;
    }
    const QTextCursor cursor = editor->textCursor();
    m_cursorLabel->setText(tr("行 %1，列 %2")
                               .arg(cursor.blockNumber() + 1)
                               .arg(cursor.positionInBlock() + 1));
}

void MainWindow::newFile()
{
    ++m_untitledCounter;
    TexEditor *editor = createEditor();
    editor->setUntitledName(tr("未命名-%1.tex").arg(m_untitledCounter));
    const int index = m_tabs->addTab(editor, editor->untitledName());
    m_tabs->setCurrentIndex(index);
    updateTabTitle(editor);
    editor->setFocus();
    updateCurrentDocument();
}

bool MainWindow::readTextFileInteractive(const QString &absolutePath,
                                         QString *text,
                                         LineEnding *lineEnding)
{
    QFile file(absolutePath);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("打开失败"),
                             tr("无法读取文件：\n%1\n\n%2")
                                 .arg(QDir::toNativeSeparators(absolutePath),
                                      file.errorString()));
        return false;
    }
    const QByteArray bytes = file.readAll();
    file.close();
    if (bytes.contains('\0')) {
        QMessageBox::warning(this, tr("打开失败"),
                             tr("这不是 MMSTex 支持的文本文件：\n%1")
                                 .arg(QDir::toNativeSeparators(absolutePath)));
        return false;
    }

    const TextFileDecodeResult decoded = decodeTextFile(bytes);
    QString content = decoded.text;
    LineEnding ending = decoded.lineEnding;
    if (!decoded.validUtf8) {
        QMessageBox box(QMessageBox::Warning, tr("文件编码"),
                        tr("%1 不是有效的 UTF-8 文本。\n"
                           "可以按 GB18030（兼容 GBK/GB2312）解码打开；"
                           "保存时仍统一写为 UTF-8。")
                            .arg(QDir::toNativeSeparators(absolutePath)),
                        QMessageBox::NoButton, this);
        QPushButton *gbButton = box.addButton(tr("按 GB18030 打开"),
                                              QMessageBox::AcceptRole);
        QPushButton *utf8Button = box.addButton(tr("按 UTF-8 打开（可能有乱码）"),
                                                QMessageBox::DestructiveRole);
        box.addButton(tr("取消"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() == gbButton) {
            content = decodeBytesWithCodec(bytes, "GB18030");
            ending = detectLineEnding(content);
        } else if (box.clickedButton() != utf8Button) {
            return false;
        }
    }
    if (text)
        *text = content;
    if (lineEnding)
        *lineEnding = ending;
    return true;
}

bool MainWindow::openFile(const QString &path)
{
    const QFileInfo inputInfo(path);
    if (!inputInfo.exists() || !inputInfo.isFile()) {
        QMessageBox::warning(this, tr("打开失败"),
                             tr("文件不存在或不是普通文件：\n%1")
                                 .arg(QDir::toNativeSeparators(path)));
        return false;
    }

    const QString absolutePath = normalizedExistingPath(path);
    const int existing = findEditor(absolutePath);
    if (existing >= 0) {
        m_tabs->setCurrentIndex(existing);
        if (TexEditor *editor = editorAt(existing))
            editor->setFocus();
        return true;
    }

    QString text;
    LineEnding lineEnding = LineEnding::Lf;
    if (!readTextFileInteractive(absolutePath, &text, &lineEnding))
        return false;

    TexEditor *editor = createEditor();
    editor->setFilePath(absolutePath);
    editor->setLineEnding(lineEnding);
    editor->setPlainText(text);
    editor->document()->setModified(false);
    const QFileInfo info(absolutePath);
    editor->setDiskState(info.lastModified(), info.size());
    const int index = m_tabs->addTab(editor, QString());
    m_tabs->setCurrentIndex(index);
    updateTabTitle(editor);
    editor->setFocus();
    updateCurrentDocument();
    addRecentFile(absolutePath);
    statusBar()->showMessage(tr("已打开 %1").arg(QDir::toNativeSeparators(absolutePath)),
                             4000);
    return true;
}

bool MainWindow::openFileAtLine(const QString &path, int line)
{
    if (!openFile(path))
        return false;
    if (line > 0)
        navigateTo(normalizedExistingPath(path), line);
    return true;
}

void MainWindow::openFilesDialog()
{
    const QStringList paths = QFileDialog::getOpenFileNames(
        this,
        tr("打开 TeX 文件"),
        m_workspaceRoot,
        tr("TeX 文件 (*.tex *.ltx *.sty *.cls *.bib);;所有文件 (*.*)"));
    for (const QString &path : paths)
        openFile(path);
}

void MainWindow::openWorkspaceDialog()
{
    const QString start = m_workspaceRoot.isEmpty() ? QDir::homePath() : m_workspaceRoot;
    const QString selected = QFileDialog::getExistingDirectory(
        this, tr("打开工作区"), start,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (selected.isEmpty())
        return;
    openWorkspace(selected);
}

bool MainWindow::openWorkspace(const QString &path, bool showPanel)
{
    const QFileInfo info(path);
    if (!info.exists() || !info.isDir()) {
        if (showPanel) {
            QMessageBox::warning(this, tr("打开工作区"),
                                 tr("工作区目录不存在：\n%1")
                                     .arg(QDir::toNativeSeparators(path)));
        }
        return false;
    }

    const QString root = normalizedExistingPath(path);
    m_workspaceRoot = root;
    addRecentWorkspace(root);
    rebuildWorkspaceTree();

    if (m_sideBar && m_sideBarDock && showPanel) {
        const bool wasHidden = m_sideBarDock->isHidden();
        m_sideBarDock->show();
        m_sideBarDock->raise();
        if (m_workspacePanelIndex >= 0)
            m_sideBar->setCurrentIndex(m_workspacePanelIndex);
        if (!m_sideBar->isPanelOpen()) {
            m_sideBar->setPanelOpen(true);
        } else if (wasHidden || m_sideBarDock->width() < kSideBarContentMinWidth) {
            resizeDocks({m_sideBarDock},
                        {qMax(kSideBarContentMinWidth + SideBar::railWidth(),
                              m_sideBarExpandedWidth)},
                        Qt::Horizontal);
        }
    }
    updateWorkspaceActions();
    statusBar()->showMessage(
        tr("已打开工作区 %1").arg(QDir::toNativeSeparators(root)), 4000);
    return true;
}

void MainWindow::closeWorkspace()
{
    m_workspaceRoot.clear();
    if (m_workspaceTree)
        m_workspaceTree->clear();
    updateWorkspacePanel();
    QSettings settings;
    settings.remove(QStringLiteral("workspace/path"));
    updateWorkspaceActions();
    statusBar()->showMessage(tr("已关闭工作区"), 3000);
}

void MainWindow::refreshWorkspace()
{
    if (m_workspaceRoot.isEmpty())
        return;
    const QSet<QString> expanded = expandedWorkspacePaths();
    rebuildWorkspaceTree(expanded);
    statusBar()->showMessage(
        tr("已刷新工作区 %1").arg(QDir::toNativeSeparators(m_workspaceRoot)), 3000);
}

void MainWindow::rebuildWorkspaceTree(const QSet<QString> &expandedPaths)
{
    if (!m_workspaceTree)
        return;
    m_workspaceTree->clear();
    if (m_workspaceRoot.isEmpty()) {
        updateWorkspacePanel();
        return;
    }

    const QFileInfo rootInfo(m_workspaceRoot);
    auto *rootItem = new QTreeWidgetItem(m_workspaceTree);
    const QString rootName = rootInfo.fileName();
    rootItem->setText(0, rootName.isEmpty() ? QDir::toNativeSeparators(m_workspaceRoot)
                                            : rootName);
    rootItem->setToolTip(0, QDir::toNativeSeparators(m_workspaceRoot));
    rootItem->setData(0, kWorkspacePathRole, m_workspaceRoot);
    rootItem->setData(0, kWorkspaceIsDirRole, true);
    rootItem->setIcon(0, mmstex::theme::folderIcon());
    populateWorkspaceDirectory(rootItem, m_workspaceRoot, expandedPaths);
    rootItem->setExpanded(true);
    updateWorkspacePanel();
}

void MainWindow::updateWorkspacePanel()
{
    if (!m_workspaceHeader || !m_workspaceContent)
        return;
    if (m_workspaceRoot.isEmpty()) {
        m_workspaceHeader->setText(tr("工作区"));
        m_workspaceHeader->setToolTip(QString());
        if (m_workspaceEmptyPage)
            m_workspaceContent->setCurrentWidget(m_workspaceEmptyPage);
        return;
    }
    const QString name = QFileInfo(m_workspaceRoot).fileName();
    m_workspaceHeader->setText(name.isEmpty() ? tr("工作区")
                                              : tr("工作区 - %1").arg(name));
    m_workspaceHeader->setToolTip(QDir::toNativeSeparators(m_workspaceRoot));
    if (m_workspaceTree)
        m_workspaceContent->setCurrentWidget(m_workspaceTree);
}

void MainWindow::populateWorkspaceDirectory(QTreeWidgetItem *item,
                                            const QString &dirPath,
                                            const QSet<QString> &autoExpand)
{
    if (!item || !m_workspaceTree)
        return;
    item->setData(0, kWorkspaceLoadedRole, true);
    qDeleteAll(item->takeChildren());

    const QFileInfoList entries = QDir(dirPath).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Readable,
        QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &entry : entries) {
        const QString name = entry.fileName();
        if (name.startsWith(QLatin1Char('.')) || entry.isHidden())
            continue;

        const QString entryPath = QDir::cleanPath(entry.absoluteFilePath());
        auto *child = new QTreeWidgetItem(item);
        child->setText(0, name);
        child->setToolTip(0, QDir::toNativeSeparators(entryPath));
        child->setData(0, kWorkspacePathRole, entryPath);
        child->setData(0, kWorkspaceIsDirRole, entry.isDir());
        if (entry.isDir()) {
            child->setIcon(0, mmstex::theme::folderIcon());
            child->setData(0, kWorkspaceLoadedRole, false);
            child->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
            if (autoExpand.contains(workspacePathKey(entryPath))) {
                populateWorkspaceDirectory(child, entryPath, autoExpand);
                if (child->childCount() == 0) {
                    child->setChildIndicatorPolicy(
                        QTreeWidgetItem::DontShowIndicator);
                }
                child->setExpanded(true);
            }
        } else {
            child->setIcon(0, mmstex::theme::fileIconForPath(entryPath));
            child->setData(0, kWorkspaceLoadedRole, true);
        }
    }

    if (item->childCount() == 0
        && item != m_workspaceTree->topLevelItem(0)) {
        item->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicator);
    }
}

void MainWindow::onWorkspaceItemExpanded(QTreeWidgetItem *item)
{
    if (!item || !item->data(0, kWorkspaceIsDirRole).toBool())
        return;
    if (item->data(0, kWorkspaceLoadedRole).toBool())
        return;
    populateWorkspaceDirectory(item, item->data(0, kWorkspacePathRole).toString(),
                               QSet<QString>());
}

void MainWindow::onWorkspaceItemDoubleClicked(QTreeWidgetItem *item, int column)
{
    Q_UNUSED(column);
    if (!item || item->data(0, kWorkspaceIsDirRole).toBool())
        return;
    const QString path = item->data(0, kWorkspacePathRole).toString();
    if (!path.isEmpty())
        openFile(path);
}

QSet<QString> MainWindow::expandedWorkspacePaths() const
{
    QSet<QString> result;
    if (!m_workspaceTree || m_workspaceTree->topLevelItemCount() == 0)
        return result;

    std::function<void(QTreeWidgetItem *)> collect = [&](QTreeWidgetItem *item) {
        if (!item)
            return;
        if (item->data(0, kWorkspaceIsDirRole).toBool() && item->isExpanded()) {
            result.insert(workspacePathKey(
                item->data(0, kWorkspacePathRole).toString()));
        }
        for (int i = 0; i < item->childCount(); ++i)
            collect(item->child(i));
    };
    collect(m_workspaceTree->topLevelItem(0));
    return result;
}

void MainWindow::updateWorkspaceActions()
{
    const bool active = !m_workspaceRoot.isEmpty();
    if (m_closeWorkspaceAction)
        m_closeWorkspaceAction->setEnabled(active);
    if (m_refreshWorkspaceAction)
        m_refreshWorkspaceAction->setEnabled(active);
}

void MainWindow::addRecentWorkspace(const QString &path)
{
    const QString clean = QDir::cleanPath(path);
    for (int i = m_recentWorkspaces.size() - 1; i >= 0; --i) {
        if (pathsEqual(m_recentWorkspaces.at(i), clean))
            m_recentWorkspaces.removeAt(i);
    }
    m_recentWorkspaces.prepend(clean);
    while (m_recentWorkspaces.size() > kRecentWorkspaceLimit)
        m_recentWorkspaces.removeLast();
    updateRecentWorkspaceMenu();
}

void MainWindow::updateRecentWorkspaceMenu()
{
    if (!m_recentWorkspaceMenu)
        return;
    m_recentWorkspaceMenu->clear();
    if (m_recentWorkspaces.isEmpty()) {
        QAction *empty = m_recentWorkspaceMenu->addAction(tr("（无）"));
        empty->setEnabled(false);
        return;
    }
    for (int i = 0; i < m_recentWorkspaces.size(); ++i) {
        const QString path = m_recentWorkspaces.at(i);
        QAction *action = m_recentWorkspaceMenu->addAction(
            QStringLiteral("%1  %2").arg(i + 1).arg(QDir::toNativeSeparators(path)));
        action->setIcon(mmstex::theme::folderIcon());
        action->setToolTip(QDir::toNativeSeparators(path));
        connect(action, &QAction::triggered, this,
                [this, path] { openWorkspace(path); });
    }
    m_recentWorkspaceMenu->addSeparator();
    QAction *clearAction =
        m_recentWorkspaceMenu->addAction(tr("清除最近工作区"));
    connect(clearAction, &QAction::triggered, this, [this] {
        m_recentWorkspaces.clear();
        updateRecentWorkspaceMenu();
    });
}

bool MainWindow::confirmExternalChangeBeforeSave(TexEditor *editor)
{
    if (!editor || editor->filePath().isEmpty() || !editor->hasDiskState())
        return true;
    const QFileInfo info(editor->filePath());
    if (!info.exists())
        return true;
    if (info.lastModified() == editor->diskModified() && info.size() == editor->diskSize())
        return true;

    QMessageBox box(QMessageBox::Warning, tr("文件已在外部修改"),
                    tr("%1 在磁盘上已被其他程序修改。\n"
                       "请选择覆盖磁盘内容，或重新加载磁盘上的版本。")
                        .arg(QDir::toNativeSeparators(editor->filePath())),
                    QMessageBox::NoButton, this);
    QPushButton *overwriteButton = box.addButton(tr("覆盖磁盘文件"), QMessageBox::AcceptRole);
    QPushButton *reloadButton = box.addButton(tr("重新加载"), QMessageBox::DestructiveRole);
    box.addButton(tr("取消"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == reloadButton) {
        reloadEditor(editor);
        return false;
    }
    return box.clickedButton() == overwriteButton;
}

void MainWindow::checkExternalChangeOnActivation(TexEditor *editor)
{
    if (!editor || editor->filePath().isEmpty() || !editor->hasDiskState())
        return;
    const QFileInfo info(editor->filePath());
    if (!info.exists())
        return;
    if (info.lastModified() == editor->diskModified() && info.size() == editor->diskSize())
        return;

    QMessageBox box(QMessageBox::Question, tr("文件已在外部修改"),
                    tr("%1 在磁盘上已被其他程序修改。\n"
                       "重新加载会丢弃编辑器中的未保存更改。")
                        .arg(QDir::toNativeSeparators(editor->filePath())),
                    QMessageBox::NoButton, this);
    QPushButton *reloadButton = box.addButton(tr("重新加载"), QMessageBox::AcceptRole);
    QPushButton *keepButton = box.addButton(tr("保留当前内容"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == reloadButton) {
        reloadEditor(editor);
    } else if (box.clickedButton() == keepButton) {
        editor->setDiskState(info.lastModified(), info.size());
    }
}

bool MainWindow::reloadEditor(TexEditor *editor)
{
    if (!editor || editor->filePath().isEmpty())
        return false;
    QString text;
    LineEnding lineEnding = LineEnding::Lf;
    if (!readTextFileInteractive(editor->filePath(), &text, &lineEnding))
        return false;
    const QTextCursor oldCursor = editor->textCursor();
    const int oldPosition = oldCursor.position();
    editor->setPlainText(text);
    editor->setLineEnding(lineEnding);
    editor->document()->setModified(false);
    const QFileInfo info(editor->filePath());
    editor->setDiskState(info.lastModified(), info.size());
    QTextCursor restored(editor->document());
    restored.setPosition(qBound(0, oldPosition,
                                qMax(0, editor->document()->characterCount() - 1)));
    editor->setTextCursor(restored);
    updateTabTitle(editor);
    updateCurrentDocument();
    statusBar()->showMessage(tr("已重新加载 %1")
                                 .arg(QDir::toNativeSeparators(editor->filePath())),
                             4000);
    return true;
}

bool MainWindow::saveEditor(TexEditor *editor)
{
    if (!editor)
        return false;
    if (editor->filePath().isEmpty())
        return saveEditorAs(editor);
    if (!confirmExternalChangeBeforeSave(editor))
        return false;

    QSaveFile file(editor->filePath());
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("保存失败"),
                             tr("无法写入文件：\n%1\n\n%2")
                                 .arg(QDir::toNativeSeparators(editor->filePath()),
                                      file.errorString()));
        return false;
    }

    const QByteArray bytes = encodeTextFile(editor->toPlainText(), editor->lineEnding());
    if (file.write(bytes) != bytes.size()) {
        const QString error = file.errorString();
        file.cancelWriting();
        QMessageBox::warning(this, tr("保存失败"),
                             tr("写入文件时出错：\n%1\n\n%2")
                                 .arg(QDir::toNativeSeparators(editor->filePath()), error));
        return false;
    }
    if (!file.commit()) {
        QMessageBox::warning(this, tr("保存失败"),
                             tr("无法完成保存：\n%1\n\n%2")
                                 .arg(QDir::toNativeSeparators(editor->filePath()),
                                      file.errorString()));
        return false;
    }

    editor->document()->setModified(false);
    const QFileInfo info(editor->filePath());
    editor->setDiskState(info.lastModified(), info.size());
    updateTabTitle(editor);
    updateCurrentDocument();
    statusBar()->showMessage(tr("已保存 %1")
                                 .arg(QDir::toNativeSeparators(editor->filePath())),
                             4000);
    return true;
}

bool MainWindow::saveEditorAs(TexEditor *editor)
{
    if (!editor)
        return false;

    QString suggested = editor->filePath();
    if (suggested.isEmpty()) {
        suggested = m_workspaceRoot.isEmpty()
                        ? QDir::home().filePath(editor->untitledName())
                        : QDir(m_workspaceRoot).filePath(editor->untitledName());
    }

    QString selected = QFileDialog::getSaveFileName(
        this, tr("另存为"), suggested,
        tr("TeX 文档 (*.tex);;所有文件 (*.*)"));
    if (selected.isEmpty())
        return false;
    if (QFileInfo(selected).suffix().isEmpty())
        selected += QStringLiteral(".tex");

    const QString newPath = QDir::cleanPath(QFileInfo(selected).absoluteFilePath());
    const int otherIndex = findEditor(newPath);
    if (otherIndex >= 0 && editorAt(otherIndex) != editor) {
        QMessageBox::warning(this, tr("另存为"),
                             tr("该文件已在另一个标签页中打开：\n%1")
                                 .arg(QDir::toNativeSeparators(newPath)));
        return false;
    }

    const QString oldPath = editor->filePath();
    const bool hadDiskState = editor->hasDiskState();
    const QDateTime oldModified = editor->diskModified();
    const qint64 oldSize = editor->diskSize();
    editor->setFilePath(newPath);
    editor->clearDiskState();
    if (!saveEditor(editor)) {
        editor->setFilePath(oldPath);
        if (hadDiskState)
            editor->setDiskState(oldModified, oldSize);
        else
            editor->clearDiskState();
        updateTabTitle(editor);
        return false;
    }
    addRecentFile(newPath);
    return true;
}

void MainWindow::saveCurrent()
{
    if (TexEditor *editor = currentEditor())
        saveEditor(editor);
}

void MainWindow::saveCurrentAs()
{
    if (TexEditor *editor = currentEditor())
        saveEditorAs(editor);
}

bool MainWindow::maybeSave(TexEditor *editor)
{
    if (!editor || !editor->document()->isModified())
        return true;

    QMessageBox box(QMessageBox::Question, QStringLiteral("MMSTex"),
                    tr("是否保存对 %1 的更改？").arg(editorTitle(editor)),
                    QMessageBox::NoButton, this);
    QPushButton *saveButton = box.addButton(tr("保存"), QMessageBox::AcceptRole);
    QPushButton *discardButton = box.addButton(tr("不保存"), QMessageBox::DestructiveRole);
    box.addButton(tr("取消"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == saveButton)
        return saveEditor(editor);
    if (box.clickedButton() == discardButton)
        return true;
    return false;
}

void MainWindow::closeTab(int index)
{
    if (index < 0 || index >= m_tabs->count())
        return;
    TexEditor *editor = editorAt(index);
    if (!maybeSave(editor))
        return;

    m_tabs->removeTab(index);
    if (editor)
        editor->deleteLater();

    if (m_tabs->count() == 0) {
        newFile();
        return;
    }
    const int nextIndex = qBound(0, qMin(index, m_tabs->count() - 1), m_tabs->count() - 1);
    m_tabs->setCurrentIndex(nextIndex);
    if (TexEditor *next = currentEditor())
        next->setFocus();
    updateCurrentDocument();
}

void MainWindow::closeCurrentTab()
{
    closeTab(m_tabs->currentIndex());
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (!maybeSave(editorAt(i))) {
            event->ignore();
            return;
        }
    }
    if (m_builder->isRunning())
        m_builder->cancel();
    if (m_previewClient)
        m_previewClient->shutdown();
    saveSettings();
    event->accept();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_findEdit || watched == m_replaceEdit)
        && event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->key() == Qt::Key_Escape) {
            m_findBar->hide();
            if (TexEditor *editor = currentEditor())
                editor->setFocus();
            return true;
        }
        if (watched == m_findEdit
            && (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter)
            && (keyEvent->modifiers() & Qt::ShiftModifier)) {
            findNext(true);
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::addRecentFile(const QString &path)
{
    const QString clean = QDir::cleanPath(path);
    for (int i = m_recentFiles.size() - 1; i >= 0; --i) {
        if (QString::compare(m_recentFiles.at(i), clean, Qt::CaseInsensitive) == 0)
            m_recentFiles.removeAt(i);
    }
    m_recentFiles.prepend(clean);
    while (m_recentFiles.size() > kRecentFileLimit)
        m_recentFiles.removeLast();
    updateRecentFilesMenu();
}

void MainWindow::updateRecentFilesMenu()
{
    if (!m_recentMenu)
        return;
    m_recentMenu->clear();
    if (m_recentFiles.isEmpty()) {
        QAction *empty = m_recentMenu->addAction(tr("（无）"));
        empty->setEnabled(false);
        return;
    }
    for (int i = 0; i < m_recentFiles.size(); ++i) {
        const QString path = m_recentFiles.at(i);
        QAction *action = m_recentMenu->addAction(
            QStringLiteral("%1  %2").arg(i + 1).arg(QDir::toNativeSeparators(path)));
        action->setIcon(mmstex::theme::fileIconForPath(path));
        action->setToolTip(QDir::toNativeSeparators(path));
        connect(action, &QAction::triggered, this, [this, path] { openFile(path); });
    }
    m_recentMenu->addSeparator();
    QAction *clearAction = m_recentMenu->addAction(tr("清除最近记录"));
    connect(clearAction, &QAction::triggered, this, [this] {
        m_recentFiles.clear();
        updateRecentFilesMenu();
    });
}

void MainWindow::showFindBar(bool replaceMode)
{
    if (!currentEditor())
        return;
    const QString selected = currentEditor()->textCursor().selectedText();
    if (!selected.isEmpty() && !selected.contains(QChar::ParagraphSeparator)
        && !selected.contains(QLatin1Char('\n'))) {
        m_findEdit->setText(selected);
    }
    m_replaceEdit->setVisible(replaceMode);
    m_replaceButton->setVisible(replaceMode);
    m_replaceAllButton->setVisible(replaceMode);
    m_findBar->show();
    if (replaceMode) {
        m_replaceEdit->setFocus();
        m_replaceEdit->selectAll();
    } else {
        m_findEdit->setFocus();
        m_findEdit->selectAll();
    }
}

void MainWindow::findNext(bool backward)
{
    TexEditor *editor = currentEditor();
    if (!editor)
        return;
    const QString needle = m_findEdit->text();
    if (needle.isEmpty()) {
        statusBar()->showMessage(tr("请输入要查找的内容。"), 3000);
        if (!m_findBar->isVisible())
            m_findBar->show();
        m_findEdit->setFocus();
        return;
    }
    if (!m_findBar->isVisible())
        m_findBar->show();

    QTextDocument::FindFlags flags;
    if (m_caseCheck->isChecked())
        flags |= QTextDocument::FindCaseSensitively;
    if (backward)
        flags |= QTextDocument::FindBackward;

    const QTextCursor original = editor->textCursor();
    bool wrapped = false;
    bool found = editor->find(needle, flags);
    if (!found) {
        QTextCursor reset = editor->textCursor();
        reset.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
        editor->setTextCursor(reset);
        found = editor->find(needle, flags);
        wrapped = found;
    }
    if (found) {
        statusBar()->showMessage(wrapped
                                     ? tr("已从%1继续查找 \"%2\"")
                                           .arg(backward ? tr("末尾") : tr("开头"), needle)
                                     : tr("找到 \"%1\"").arg(needle),
                                 3000);
    } else {
        editor->setTextCursor(original);
        statusBar()->showMessage(tr("未找到 \"%1\"").arg(needle), 4000);
    }
}

void MainWindow::replaceCurrent()
{
    TexEditor *editor = currentEditor();
    if (!editor)
        return;
    const QString needle = m_findEdit->text();
    if (needle.isEmpty())
        return;
    QTextCursor cursor = editor->textCursor();
    if (cursor.hasSelection()) {
        const QString selected = cursor.selectedText();
        const bool matches = m_caseCheck->isChecked()
                                 ? selected == needle
                                 : selected.compare(needle, Qt::CaseInsensitive) == 0;
        if (matches) {
            cursor.insertText(m_replaceEdit->text());
            editor->setTextCursor(cursor);
        }
    }
    findNext(false);
}

void MainWindow::replaceAll()
{
    TexEditor *editor = currentEditor();
    if (!editor)
        return;
    const QString needle = m_findEdit->text();
    if (needle.isEmpty())
        return;
    QTextDocument::FindFlags flags;
    if (m_caseCheck->isChecked())
        flags |= QTextDocument::FindCaseSensitively;

    QTextDocument *document = editor->document();
    QTextCursor block(document);
    block.beginEditBlock();
    QTextCursor search(document);
    int count = 0;
    for (;;) {
        QTextCursor found = document->find(needle, search, flags);
        if (found.isNull())
            break;
        found.insertText(m_replaceEdit->text());
        search = found;
        ++count;
    }
    block.endEditBlock();
    if (count > 0)
        statusBar()->showMessage(tr("已替换 %1 处").arg(count), 4000);
    else
        statusBar()->showMessage(tr("未找到 \"%1\"").arg(needle), 4000);
}

void MainWindow::gotoLine()
{
    TexEditor *editor = currentEditor();
    if (!editor)
        return;
    QTextDocument *document = editor->document();
    const int currentLine = editor->textCursor().blockNumber() + 1;
    const int maxLine = qMax(1, document->blockCount());
    bool ok = false;
    const int line = QInputDialog::getInt(this, tr("跳转到行"),
                                          tr("行号（1 - %1）：").arg(maxLine),
                                          currentLine, 1, maxLine, 1, &ok);
    if (!ok)
        return;
    const QTextBlock block = document->findBlockByNumber(line - 1);
    if (!block.isValid())
        return;
    editor->setTextCursor(QTextCursor(block));
    editor->centerCursor();
    editor->setFocus();
    statusBar()->showMessage(tr("已跳转到第 %1 行").arg(line), 3000);
}

void MainWindow::setWordWrapEnabled(bool enabled)
{
    m_wordWrap = enabled;
    const QPlainTextEdit::LineWrapMode mode = enabled ? QPlainTextEdit::WidgetWidth
                                                      : QPlainTextEdit::NoWrap;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (TexEditor *editor = editorAt(i))
            editor->setLineWrapMode(mode);
    }
}

void MainWindow::applyZoom(int pointSize)
{
    m_editorPointSize = qBound(kMinPointSize, pointSize, kMaxPointSize);
    if (TexEditor *editor = currentEditor())
        editor->setEditorPointSize(m_editorPointSize);
    statusBar()->showMessage(tr("字号：%1 pt").arg(m_editorPointSize), 2000);
}

void MainWindow::zoomIn()
{
    const int current = currentEditor() ? currentEditor()->editorPointSize() : m_editorPointSize;
    applyZoom(current + 1);
}

void MainWindow::zoomOut()
{
    const int current = currentEditor() ? currentEditor()->editorPointSize() : m_editorPointSize;
    applyZoom(current - 1);
}

void MainWindow::resetZoom()
{
    applyZoom(kDefaultPointSize);
}

void MainWindow::build()
{
    TexEditor *editor = currentEditor();
    if (!editor || m_builder->isRunning())
        return;

    if (editor->filePath().isEmpty() || editor->document()->isModified()) {
        if (!saveEditor(editor))
            return;
    }
    for (int i = 0; i < m_tabs->count(); ++i) {
        TexEditor *other = editorAt(i);
        if (!other || other == editor)
            continue;
        if (!other->filePath().isEmpty() && other->document()->isModified()) {
            if (!saveEditor(other))
                return;
        }
    }

    const QString engine = m_engineCombo->currentData().toString();
    const QString rootFile = mmstex::detectProjectRoot(editor->filePath());
    mmstex::BuildRequest request;
    request.rootFile = rootFile;
    request.engine = engine;

    if (m_logFlushTimer)
        m_logFlushTimer->stop();
    m_pendingLogText.clear();
    m_logView->clear();
    m_problemView->clear();
    m_pendingForwardActive = false;
    m_pendingForwardSource.clear();
    m_pendingForwardLine = 0;
    m_logNeedsSeparator = true;
    m_buildDock->show();
    m_buildDock->raise();
    m_buildTabs->setCurrentWidget(m_logView);
    m_logView->appendPlainText(
        tr("▶ %1  %2").arg(m_engineCombo->currentText(),
                            QDir::toNativeSeparators(rootFile)));

    if (!m_builder->start(request)) {
        const QString error = m_builder->lastError();
        m_logView->appendPlainText(QStringLiteral("\n") + error);
        statusBar()->showMessage(tr("无法开始编译：%1").arg(error), 8000);
        updateCurrentDocument();
        return;
    }

    statusBar()->showMessage(tr("正在编译 %1 …").arg(QFileInfo(rootFile).fileName()));
    updateCurrentDocument();
}

void MainWindow::cancelBuild()
{
    if (!m_builder->isRunning())
        return;
    m_builder->cancel();
    statusBar()->showMessage(tr("正在停止编译…"));
}

void MainWindow::flushLogOutput()
{
    if (m_pendingLogText.isEmpty())
        return;
    QTextCursor cursor(m_logView->document());
    cursor.movePosition(QTextCursor::End);
    if (m_logNeedsSeparator && !m_logView->document()->isEmpty()) {
        cursor.insertText(QStringLiteral("\n"));
        m_logNeedsSeparator = false;
    }
    cursor.insertText(m_pendingLogText);
    m_pendingLogText.clear();
    m_logView->setTextCursor(cursor);
    m_logView->ensureCursorVisible();
}

void MainWindow::openLastPdf()
{
    if (m_lastPdf.isEmpty() || !QFileInfo::exists(m_lastPdf)) {
        QMessageBox::information(this, tr("打开 PDF"),
                                 tr("当前还没有可打开的 PDF，请先成功编译一次。"));
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(m_lastPdf))) {
        QMessageBox::warning(this, tr("打开 PDF"),
                             tr("无法调用系统默认 PDF 查看器：\n%1")
                                 .arg(QDir::toNativeSeparators(m_lastPdf)));
    }
}

QString MainWindow::findSumatraExecutable() const
{
    QSettings settings;
    const QString configured = settings.value(QStringLiteral("sync/sumatraPath")).toString();
    if (!configured.isEmpty() && QFileInfo::exists(configured))
        return configured;

    const QString onPath = QStandardPaths::findExecutable(QStringLiteral("SumatraPDF"));
    if (!onPath.isEmpty())
        return onPath;

    const QStringList candidates = {
        QDir(qEnvironmentVariable("LOCALAPPDATA")).filePath(QStringLiteral("SumatraPDF/SumatraPDF.exe")),
        QDir(qEnvironmentVariable("ProgramFiles")).filePath(QStringLiteral("SumatraPDF/SumatraPDF.exe")),
        QDir(qEnvironmentVariable("ProgramFiles(x86)")).filePath(QStringLiteral("SumatraPDF/SumatraPDF.exe"))
    };
    for (const QString &candidate : candidates) {
        if (QFileInfo::exists(candidate))
            return candidate;
    }
    return {};
}

QString MainWindow::promptForSumatraExecutable()
{
    QMessageBox box(QMessageBox::Information, tr("SyncTeX"),
                    tr("未找到 SumatraPDF。\n"
                       "SumatraPDF 支持 SyncTeX 正向与反向定位；"
                       "请选择 SumatraPDF.exe 的位置。"),
                    QMessageBox::NoButton, this);
    QPushButton *chooseButton = box.addButton(tr("选择 SumatraPDF…"),
                                              QMessageBox::AcceptRole);
    box.addButton(tr("取消"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() != chooseButton)
        return {};

    const QString path = QFileDialog::getOpenFileName(
        this, tr("选择 SumatraPDF.exe"), QString(),
        tr("可执行文件 (*.exe);;所有文件 (*.*)"));
    if (path.isEmpty())
        return {};
    QSettings settings;
    settings.setValue(QStringLiteral("sync/sumatraPath"), path);
    return path;
}

void MainWindow::sumatraForwardSearch()
{
    if (m_lastPdf.isEmpty() || !QFileInfo::exists(m_lastPdf)) {
        QMessageBox::information(this, tr("SyncTeX"),
                                 tr("当前还没有可定位的 PDF，请先成功编译一次。"));
        return;
    }
    QString sumatra = findSumatraExecutable();
    if (sumatra.isEmpty())
        sumatra = promptForSumatraExecutable();
    if (sumatra.isEmpty())
        return;

    TexEditor *editor = currentEditor();
    QString source = (editor && !editor->filePath().isEmpty()) ? editor->filePath()
                                                               : m_lastRootFile;
    if (source.isEmpty())
        source = m_lastRootFile;
    if (source.isEmpty()) {
        QMessageBox::information(this, tr("SyncTeX"), tr("没有可作为 SyncTeX 源文件的文档。"));
        return;
    }
    const int line = editor ? editor->textCursor().blockNumber() + 1 : 1;
    const QStringList arguments = {
        QStringLiteral("-reuse-instance"),
        QStringLiteral("-forward-search"),
        source,
        QString::number(line),
        m_lastPdf
    };
    if (!QProcess::startDetached(sumatra, arguments)) {
        QMessageBox::warning(this, tr("SyncTeX"),
                             tr("无法启动 SumatraPDF：\n%1")
                                 .arg(QDir::toNativeSeparators(sumatra)));
        return;
    }
    statusBar()->showMessage(tr("已在 SumatraPDF 中定位到第 %1 行").arg(line), 4000);
}

void MainWindow::applyPreviewSizes(const QList<int> &sizes)
{
    if (!m_splitter || !m_previewPanel || sizes.size() != 2
        || sizes.at(0) <= 0 || sizes.at(1) <= 0) {
        return;
    }
    const int available = m_splitter->width() - m_splitter->handleWidth();
    const int minLeft = m_splitter->widget(0)->minimumWidth();
    const int minRight = m_previewPanel->minimumWidth();
    if (available < minLeft + minRight)
        return;
    const int total = sizes.at(0) + sizes.at(1);
    const int desired = qRound(double(available) * sizes.at(0) / total);
    const int left = qBound(minLeft, desired, available - minRight);
    m_splitter->setSizes({left, available - left});
    m_previewSizes = m_splitter->sizes();
}

void MainWindow::setPreviewVisible(bool visible)
{
    if (!m_previewPanel || !m_splitter)
        return;
    if (m_previewToggleAction
        && m_previewToggleAction->isChecked() != visible) {
        const QSignalBlocker blocker(m_previewToggleAction);
        m_previewToggleAction->setChecked(visible);
    }
    const bool currentlyVisible = !m_previewPanel->isHidden();
    if (visible == currentlyVisible)
        return;
    if (visible) {
        m_previewPanel->show();
        applyPreviewSizes(m_previewSizes);
    } else {
        const QList<int> sizes = m_splitter->sizes();
        if (m_splitter->isVisible() && sizes.size() == 2
            && sizes.at(0) > 0 && sizes.at(1) > 0) {
            m_previewSizes = sizes;
        }
        m_previewPanel->hide();
    }
}

void MainWindow::showPreviewPanel()
{
    setPreviewVisible(true);
}

void MainWindow::forwardSearch()
{
    TexEditor *editor = currentEditor();
    if (!editor || editor->filePath().isEmpty() || m_lastPdf.isEmpty()
        || m_lastRootFile.isEmpty() || !QFileInfo::exists(m_lastPdf)) {
        statusBar()->showMessage(tr("当前文件不属于上次构建项目，请先编译"), 7000);
        return;
    }
    const QString source = QDir::cleanPath(editor->filePath());
    const QString rootFile = mmstex::detectProjectRoot(source);
    if (!pathsEqual(rootFile, m_lastRootFile)) {
        statusBar()->showMessage(tr("当前文件不属于上次构建项目，请先编译"), 7000);
        return;
    }
    const int line = editor->textCursor().blockNumber() + 1;
    m_pendingForwardActive = false;
    m_pendingForwardSource.clear();
    m_pendingForwardLine = 0;
    showPreviewPanel();

    if (m_previewPanel) {
        const bool alreadyShown = m_previewPanel->hasDocument()
            && pathsEqual(m_previewPanel->currentPdfPath(), m_lastPdf);
        if (!alreadyShown) {
            m_pendingForwardSource = source;
            m_pendingForwardLine = line;
            m_pendingForwardActive = true;
            m_previewPanel->openPdf(m_lastPdf);
            return;
        }
    }
    performForwardSync(source, line);
}

void MainWindow::performForwardSync(const QString &sourceFile, int line)
{
    if (m_lastPdf.isEmpty() || m_lastRootFile.isEmpty()
        || !QFileInfo::exists(m_lastPdf)) {
        statusBar()->showMessage(tr("当前还没有可定位的 PDF，请先成功编译一次。"), 6000);
        return;
    }
    if (sourceFile.isEmpty() || line <= 0 || !QFileInfo::exists(sourceFile)) {
        statusBar()->showMessage(tr("当前文件不属于上次构建项目，请先编译"), 7000);
        return;
    }
    const QString rootFile = mmstex::detectProjectRoot(sourceFile);
    if (!pathsEqual(rootFile, m_lastRootFile)) {
        statusBar()->showMessage(tr("当前文件不属于上次构建项目，请先编译"), 7000);
        return;
    }

    mmstex::synctex::ForwardRequest request;
    request.baseDir = QFileInfo(m_lastRootFile).absolutePath();
    request.pdfFile = m_lastPdf;
    request.sourceFile = sourceFile;
    request.line = line;
    const mmstex::synctex::ForwardOutcome outcome =
        mmstex::synctex::forwardSearch(request);
    if (!outcome.valid) {
        statusBar()->showMessage(
            outcome.error.isEmpty() ? tr("该位置没有对应的 PDF 内容") : outcome.error,
            7000);
        return;
    }
    if (m_previewPanel) {
        const mmstex::synctex::ViewBox &box = outcome.hit;
        m_previewPanel->showForwardHighlight(
            box.page, QRectF(box.h, box.v, box.width, box.height));
    }
    if (outcome.queriedLine != line) {
        statusBar()->showMessage(
            tr("第 %1 行没有对应的 PDF 内容，已定位到第 %2 行")
                .arg(line)
                .arg(outcome.queriedLine),
            5000);
    } else {
        statusBar()->showMessage(tr("已定位到 PDF 第 %1 页").arg(outcome.hit.page), 4000);
    }
}

void MainWindow::reverseSyncAt(int pageOneBased, double pdfX, double pdfY)
{
    if (m_lastPdf.isEmpty() || m_lastRootFile.isEmpty()
        || !QFileInfo::exists(m_lastPdf)) {
        statusBar()->showMessage(tr("当前还没有可反向定位的 PDF，请先成功编译一次。"), 6000);
        return;
    }
    QString error;
    const mmstex::synctex::EditResult edit = mmstex::synctex::reverseSearch(
        QString(), QFileInfo(m_lastRootFile).absolutePath(), m_lastPdf,
        pageOneBased, pdfX, pdfY, &error);
    if (!edit.valid) {
        statusBar()->showMessage(
            error.isEmpty() ? tr("该位置没有对应的源文件内容") : error, 7000);
        return;
    }
    if (!QFileInfo::exists(edit.input)) {
        statusBar()->showMessage(
            tr("找不到源文件：%1").arg(QDir::toNativeSeparators(edit.input)), 7000);
        return;
    }
    navigateTo(edit.input, edit.line);
}

void MainWindow::onPreviewDocumentLoaded(const QString &path)
{
    if (!m_pendingForwardActive)
        return;
    if (m_lastPdf.isEmpty() || !pathsEqual(path, m_lastPdf))
        return;
    const QString source = m_pendingForwardSource;
    const int line = m_pendingForwardLine;
    m_pendingForwardActive = false;
    m_pendingForwardSource.clear();
    m_pendingForwardLine = 0;
    performForwardSync(source, line);
}

void MainWindow::onPreviewDocumentLoadFailed(const QString &path, const QString &error)
{
    if (m_pendingForwardActive && !m_lastPdf.isEmpty() && pathsEqual(path, m_lastPdf)) {
        m_pendingForwardActive = false;
        m_pendingForwardSource.clear();
        m_pendingForwardLine = 0;
    }
    statusBar()->showMessage(tr("PDF 加载失败：%1").arg(error), 8000);
}

void MainWindow::configureSumatraInverseSearch()
{
    QString sumatra = findSumatraExecutable();
    if (sumatra.isEmpty())
        sumatra = promptForSumatraExecutable();
    if (sumatra.isEmpty())
        return;

    const QString editorExecutable =
        QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const QString command = QStringLiteral("\"%1\" \"%f\" %l").arg(editorExecutable);
    QStringList arguments = {QStringLiteral("-inverse-search"), command};
    if (!m_lastPdf.isEmpty() && QFileInfo::exists(m_lastPdf))
        arguments << m_lastPdf;

    if (!QProcess::startDetached(sumatra, arguments)) {
        QMessageBox::warning(this, tr("SyncTeX"),
                             tr("无法启动 SumatraPDF：\n%1")
                                 .arg(QDir::toNativeSeparators(sumatra)));
        return;
    }
    statusBar()->showMessage(
        tr("已向 SumatraPDF 写入反向搜索命令（%1）").arg(editorExecutable), 8000);
}

void MainWindow::onBuildOutput(const QString &text)
{
    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (normalized.isEmpty())
        return;

    m_pendingLogText += normalized;
    if (m_pendingLogText.size() >= kLogFlushThreshold) {
        if (m_logFlushTimer)
            m_logFlushTimer->stop();
        flushLogOutput();
    } else if (m_logFlushTimer && !m_logFlushTimer->isActive()) {
        m_logFlushTimer->start();
    }
}

void MainWindow::onBuildFinished(const mmstex::BuildResult &result)
{
    if (m_logFlushTimer)
        m_logFlushTimer->stop();
    flushLogOutput();

    m_problemView->clear();
    int errors = 0;
    int warnings = 0;

    for (const mmstex::Issue &issue : result.issues) {
        const bool isError = issue.severity == mmstex::IssueSeverity::Error;
        if (isError)
            ++errors;
        else
            ++warnings;

        auto *item = new QTreeWidgetItem(m_problemView);
        item->setText(0, isError ? tr("错误") : tr("警告"));
        item->setForeground(0, isError ? QColor(QStringLiteral("#b42318"))
                                       : QColor(QStringLiteral("#a15c07")));
        item->setText(1, issue.line > 0 ? QString::number(issue.line) : QStringLiteral("—"));
        item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        item->setText(2, issue.file.isEmpty() ? QStringLiteral("—")
                                               : QFileInfo(issue.file).fileName());
        item->setToolTip(2, QDir::toNativeSeparators(issue.file));
        item->setText(3, issue.message);
        item->setToolTip(3, issue.message);
        item->setData(0, Qt::UserRole, issue.file);
        item->setData(0, Qt::UserRole + 1, issue.line);
    }

    const QString seconds = QString::number(result.elapsedMs / 1000.0, 'f', 1);
    QString summary;
    if (result.canceled) {
        summary = tr("已取消编译（%1 秒）").arg(seconds);
    } else if (result.success) {
        m_lastPdf = result.pdfFile;
        m_lastRootFile = result.rootFile;
        summary = result.passes > 1
                      ? tr("编译成功 · %1 遍 · %2 秒").arg(result.passes).arg(seconds)
                      : tr("编译成功 · %1 秒").arg(seconds);
        if (warnings > 0)
            summary += tr(" · %1 个警告").arg(warnings);
    } else {
        summary = tr("编译失败 · %1 个错误 · %2 秒").arg(errors).arg(seconds);
        if (!result.errorMessage.isEmpty()) {
            if (!m_logView->document()->isEmpty()
                && !m_logView->toPlainText().endsWith(QLatin1Char('\n'))) {
                m_logView->appendPlainText(QString());
            }
            m_logView->appendPlainText(result.errorMessage);
        }
    }
    statusBar()->showMessage(summary, 12000);
    updateCurrentDocument();

    if (result.success) {
        if (warnings > 0)
            m_buildTabs->setCurrentWidget(m_problemView);
        else
            m_buildTabs->setCurrentWidget(m_logView);
        if (m_previewPanel && !result.pdfFile.isEmpty()) {
            m_previewPanel->setStaleNotice(false);
            showPreviewPanel();
            TexEditor *editor = currentEditor();
            if (editor && !editor->filePath().isEmpty()) {
                m_pendingForwardSource = editor->filePath();
                m_pendingForwardLine = editor->textCursor().blockNumber() + 1;
                m_pendingForwardActive = true;
            } else {
                m_pendingForwardSource.clear();
                m_pendingForwardLine = 0;
                m_pendingForwardActive = false;
            }
            m_previewPanel->openPdf(result.pdfFile);
        }
        if (m_openPdfAfterBuildAction->isChecked() && !result.pdfFile.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(result.pdfFile));
    } else if (!result.canceled) {
        m_buildDock->show();
        m_buildDock->raise();
        if (!result.issues.isEmpty())
            m_buildTabs->setCurrentWidget(m_problemView);
        else
            m_buildTabs->setCurrentWidget(m_logView);
        if (m_previewPanel && !m_lastPdf.isEmpty() && QFileInfo::exists(m_lastPdf)) {
            m_previewPanel->setStaleNotice(true);
            const bool showingLast = m_previewPanel->hasDocument()
                && pathsEqual(m_previewPanel->currentPdfPath(), m_lastPdf);
            if (!showingLast)
                m_previewPanel->openPdf(m_lastPdf);
        }
    }
}

void MainWindow::onIssueActivated(QTreeWidgetItem *item, int /*column*/)
{
    if (!item)
        return;
    const QString file = item->data(0, Qt::UserRole).toString();
    const int line = item->data(0, Qt::UserRole + 1).toInt();
    if (file.isEmpty() || line <= 0) {
        statusBar()->showMessage(tr("这条诊断没有对应的源文件行号。"), 4000);
        return;
    }
    navigateTo(file, line);
}

void MainWindow::navigateTo(const QString &file, int line)
{
    if (!QFileInfo::exists(file)) {
        statusBar()->showMessage(tr("找不到出错位置对应的文件：%1")
                                     .arg(QDir::toNativeSeparators(file)),
                                 7000);
        return;
    }
    if (!openFile(file))
        return;
    TexEditor *editor = currentEditor();
    if (!editor)
        return;
    const int blockNumber =
        qBound(0, line - 1, qMax(0, editor->document()->blockCount() - 1));
    const QTextBlock block = editor->document()->findBlockByNumber(blockNumber);
    if (!block.isValid())
        return;
    editor->setTextCursor(QTextCursor(block));
    editor->centerCursor();
    editor->setFocus();
    statusBar()->showMessage(tr("已跳转到第 %1 行").arg(blockNumber + 1), 3000);
}
