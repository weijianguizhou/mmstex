#include "app/MainWindow.h"
#include "app/SideBar.h"
#include "app/Theme.h"
#include "editor/TexEditor.h"
#include "preview/PdfView.h"
#include "preview/PreviewPanel.h"
#include "preview/SyncTex.h"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMouseEvent>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextCodec>
#include <QTextCursor>
#include <QToolButton>
#include <QTreeWidget>
#include <QtTest>

class MainWindowTests final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void initialSplitIsHalfAndPreviewVisible();
    void splitterKeepsPanesSideBySideAtExtremes();
    void leftSideBarHostsWorkspaceTreeAndToggles();
    void workspaceTreeShowsAndOpensFiles();
    void texFilesUseThemeIcons();
    void reverseSearchOpensUnopenedChapter();
};

void MainWindowTests::initTestCase()
{
    QCoreApplication::setOrganizationName(QStringLiteral("MMSTexTests"));
    QCoreApplication::setApplicationName(QStringLiteral("MMSTexTests"));
    QSettings().clear();
    mmstex::theme::apply(*qApp);
}

void MainWindowTests::cleanupTestCase()
{
    QSettings().clear();
}

void MainWindowTests::initialSplitIsHalfAndPreviewVisible()
{
    MainWindow window;
    window.newFile();
    window.resize(1200, 800);
    window.show();
    QTest::qWait(50);

    auto *splitter = window.findChild<QSplitter *>();
    QVERIFY(splitter);
    auto *panel = window.findChild<PreviewPanel *>();
    QVERIFY(panel);
    QVERIFY(panel->isVisible());
    QCOMPARE(splitter->count(), 2);
    QCOMPARE(splitter->widget(1), panel);

    const QList<int> sizes = splitter->sizes();
    QCOMPARE(sizes.size(), 2);
    QVERIFY(sizes.at(0) > 0);
    QVERIFY(sizes.at(1) > 0);
    QVERIFY2(qAbs(sizes.at(0) - sizes.at(1)) <= 2,
             qPrintable(QStringLiteral("editor=%1 preview=%2")
                            .arg(sizes.at(0))
                            .arg(sizes.at(1))));

    QWidget *editorPane = splitter->widget(0);
    QVERIFY(editorPane);
    QVERIFY(editorPane->geometry().right() < panel->geometry().left());
}

void MainWindowTests::splitterKeepsPanesSideBySideAtExtremes()
{
    MainWindow window;
    window.newFile();
    window.resize(1200, 800);
    window.show();
    QTest::qWait(50);

    auto *splitter = window.findChild<QSplitter *>();
    QVERIFY(splitter);
    auto *panel = window.findChild<PreviewPanel *>();
    QVERIFY(panel);
    QWidget *editorPane = splitter->widget(0);
    QVERIFY(editorPane);

    const int total = splitter->width() - splitter->handleWidth();
    splitter->setSizes({0, total});
    QCoreApplication::processEvents();
    QVERIFY(editorPane->width() >= editorPane->minimumWidth());
    QVERIFY(editorPane->geometry().right() < panel->geometry().left());

    splitter->setSizes({total, 0});
    QCoreApplication::processEvents();
    QVERIFY(panel->width() >= panel->minimumWidth());
    QVERIFY(editorPane->geometry().right() < panel->geometry().left());

    QVERIFY(splitter->rect().contains(editorPane->geometry()));
    QVERIFY(splitter->rect().contains(panel->geometry()));
}

void MainWindowTests::workspaceTreeShowsAndOpensFiles()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QDir root(temp.path());
    QVERIFY(root.mkpath(QStringLiteral("chapters")));
    QVERIFY(root.mkpath(QStringLiteral(".mmstex/build")));

    const auto writeText = [](const QString &path, const QByteArray &data) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        return file.write(data) == data.size();
    };
    QVERIFY(writeText(root.filePath(QStringLiteral("main.tex")),
                      "\\documentclass{article}\n\\begin{document}\nHi\n"
                      "\\end{document}\n"));
    QVERIFY(writeText(root.filePath(QStringLiteral("chapters/ch1.tex")),
                      "Chapter\n"));
    QVERIFY(writeText(root.filePath(QStringLiteral(".mmstex/build/ignored.txt")),
                      "hidden\n"));

    MainWindow window;
    window.resize(1200, 800);
    window.show();
    QTest::qWait(50);
    QVERIFY(window.openWorkspace(temp.path()));

    auto *dock = window.findChild<QDockWidget *>(QStringLiteral("leftSideBarDock"));
    QVERIFY(dock);
    QVERIFY(dock->isVisible());
    auto *sideBar = window.findChild<SideBar *>(QStringLiteral("leftSideBar"));
    QVERIFY(sideBar);
    QVERIFY(sideBar->isPanelOpen());
    auto *tree = window.findChild<QTreeWidget *>(QStringLiteral("workspaceTree"));
    QVERIFY(tree);
    QVERIFY(tree->isVisible());
    QCOMPARE(tree->topLevelItemCount(), 1);
    QTreeWidgetItem *rootItem = tree->topLevelItem(0);
    QVERIFY(rootItem);
    QVERIFY(rootItem->isExpanded());
    QCOMPARE(rootItem->childCount(), 2);
    QCOMPARE(rootItem->child(0)->text(0), QStringLiteral("chapters"));
    QCOMPARE(rootItem->child(1)->text(0), QStringLiteral("main.tex"));

    QTreeWidgetItem *chapters = rootItem->child(0);
    chapters->setExpanded(true);
    QCoreApplication::processEvents();
    QCOMPARE(chapters->childCount(), 1);
    QCOMPARE(chapters->child(0)->text(0), QStringLiteral("ch1.tex"));

    QTreeWidgetItem *mainItem = rootItem->child(1);
    tree->scrollToItem(mainItem);
    QTest::qWait(20);
    const QRect itemRect = tree->visualItemRect(mainItem);
    QVERIFY(itemRect.isValid());
    const QPoint clickPos = itemRect.center();
    const QPoint globalPos = tree->viewport()->mapToGlobal(clickPos);
    QMouseEvent press(QEvent::MouseButtonPress, clickPos, globalPos, Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, clickPos, globalPos,
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, clickPos, globalPos,
                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(tree->viewport(), &press);
    QCoreApplication::sendEvent(tree->viewport(), &release);
    QCoreApplication::sendEvent(tree->viewport(), &doubleClick);
    QCoreApplication::sendEvent(tree->viewport(), &release);
    QTest::qWait(50);
    QCOMPARE(window.documentCount(), 1);
    QVERIFY(window.windowTitle().contains(QStringLiteral("main.tex")));

    window.close();
    const QString savedWorkspace = QSettings().value(QStringLiteral("workspace/path")).toString();
    QVERIFY2(QString::compare(QDir::cleanPath(savedWorkspace),
                              QDir::cleanPath(QFileInfo(temp.path()).canonicalFilePath()),
                              Qt::CaseInsensitive)
                 == 0,
             qPrintable(savedWorkspace));

    MainWindow restored;
    restored.resize(1200, 800);
    restored.show();
    QTest::qWait(50);
    auto *restoredDock =
        restored.findChild<QDockWidget *>(QStringLiteral("leftSideBarDock"));
    QVERIFY(restoredDock);
    QVERIFY(restoredDock->isVisible());
    auto *restoredSideBar =
        restored.findChild<SideBar *>(QStringLiteral("leftSideBar"));
    QVERIFY(restoredSideBar);
    QVERIFY(restoredSideBar->isPanelOpen());
    auto *restoredTree =
        restored.findChild<QTreeWidget *>(QStringLiteral("workspaceTree"));
    QVERIFY(restoredTree);
    QVERIFY(restoredTree->isVisible());
    QCOMPARE(restoredTree->topLevelItemCount(), 1);
    QVERIFY(restoredTree->topLevelItem(0)->isExpanded());
    restored.close();
}

void MainWindowTests::leftSideBarHostsWorkspaceTreeAndToggles()
{
    QSettings().clear();
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString workspaceName = QStringLiteral("right side bar workspace");
    const QString ws = QDir(temp.path()).filePath(workspaceName);
    QDir root(ws);
    QVERIFY(root.mkpath(QStringLiteral("chapters")));
    {
        QFile mainFile(root.filePath(QStringLiteral("main.tex")));
        QVERIFY(mainFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        mainFile.write("\\documentclass{article}\n");
    }
    {
        QFile chapterFile(root.filePath(QStringLiteral("chapters/ch1.tex")));
        QVERIFY(chapterFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        chapterFile.write("Chapter\n");
    }

    MainWindow window;
    window.newFile();
    window.resize(1200, 800);
    window.show();
    QTest::qWait(50);

    auto *dock = window.findChild<QDockWidget *>(QStringLiteral("leftSideBarDock"));
    QVERIFY(dock);
    auto *sideBar = window.findChild<SideBar *>(QStringLiteral("leftSideBar"));
    QVERIFY(sideBar);
    auto *tree = window.findChild<QTreeWidget *>(QStringLiteral("workspaceTree"));
    QVERIFY(tree);
    auto *button =
        window.findChild<QToolButton *>(QStringLiteral("sideBarWorkspaceButton"));
    QVERIFY(button);
    auto *emptyPage =
        window.findChild<QWidget *>(QStringLiteral("workspaceEmptyPage"));
    QVERIFY(emptyPage);
    auto *header = window.findChild<QLabel *>(QStringLiteral("sideBarHeader"));
    QVERIFY(header);
    auto *stack = window.findChild<QStackedWidget *>(QStringLiteral("sideBarStack"));
    QVERIFY(stack);
    auto *panel = window.findChild<PreviewPanel *>();
    QVERIFY(panel);

    QVERIFY(dock->isVisible());
    QVERIFY(sideBar->isVisible());
    QVERIFY(dock->geometry().right() <= window.centralWidget()->geometry().left());
    QVERIFY(dock->mapTo(&window, QPoint(dock->width() - 1, 0)).x()
            <= panel->mapTo(&window, QPoint(0, 0)).x());
    QVERIFY(button->mapTo(sideBar, QPoint(0, 0)).x()
            < stack->mapTo(sideBar, QPoint(0, 0)).x());
    QVERIFY(button->isCheckable());
    QVERIFY(button->isChecked());
    QVERIFY(sideBar->isPanelOpen());
    QVERIFY(emptyPage->isVisible());
    QVERIFY(!tree->isVisible());
    QCOMPARE(header->text(), QStringLiteral("工作区"));
    QVERIFY(sideBar->buttonAt(0) == button);

    const int centralExpandedWidth = window.centralWidget()->width();
    QTest::mouseClick(button, Qt::LeftButton);
    QTest::qWait(50);
    QVERIFY(!sideBar->isPanelOpen());
    QVERIFY(!button->isChecked());
    QVERIFY(stack->isHidden());
    QVERIFY(!emptyPage->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(dock->width() <= SideBar::railWidth() + 4, 1000);
    QTRY_VERIFY_WITH_TIMEOUT(window.centralWidget()->width() > centralExpandedWidth, 1000);

    const int centralCollapsedWidth = window.centralWidget()->width();
    QVERIFY(window.openWorkspace(ws));
    QTest::qWait(50);
    QVERIFY(sideBar->isPanelOpen());
    QVERIFY(button->isChecked());
    QVERIFY(tree->isVisible());
    QVERIFY(!emptyPage->isVisible());
    QVERIFY(header->text().contains(workspaceName));
    QCOMPARE(tree->topLevelItemCount(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(
        dock->width() >= SideBar::railWidth() + 220 - 4, 1000);
    QTRY_VERIFY_WITH_TIMEOUT(
        window.centralWidget()->width() < centralCollapsedWidth, 1000);
    const int expandedWidth = dock->width();

    QTest::mouseClick(button, Qt::LeftButton);
    QTest::qWait(50);
    QVERIFY(!sideBar->isPanelOpen());
    QVERIFY(!button->isChecked());
    QVERIFY(!tree->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(dock->width() <= SideBar::railWidth() + 4, 1000);

    QTest::mouseClick(button, Qt::LeftButton);
    QTest::qWait(50);
    QVERIFY(sideBar->isPanelOpen());
    QVERIFY(button->isChecked());
    QVERIFY(tree->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(dock->width() >= expandedWidth - 8, 1000);

    QAction *sideBarAction = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("左边栏")) {
            sideBarAction = action;
            break;
        }
    }
    QVERIFY(sideBarAction);
    QVERIFY(sideBarAction->isCheckable());
    QVERIFY(sideBarAction->isChecked());
    sideBarAction->trigger();
    QTest::qWait(50);
    QVERIFY(!dock->isVisible());
    QVERIFY(!sideBarAction->isChecked());
    sideBarAction->trigger();
    QTest::qWait(50);
    QVERIFY(dock->isVisible());
    QVERIFY(sideBarAction->isChecked());
    QVERIFY(tree->isVisible());

    QTest::mouseClick(button, Qt::LeftButton);
    QTest::qWait(50);
    QVERIFY(!sideBar->isPanelOpen());
    window.close();

    MainWindow restored;
    restored.resize(1200, 800);
    restored.show();
    QTest::qWait(50);
    auto *restoredDock =
        restored.findChild<QDockWidget *>(QStringLiteral("leftSideBarDock"));
    QVERIFY(restoredDock);
    QVERIFY(restoredDock->isVisible());
    auto *restoredSideBar =
        restored.findChild<SideBar *>(QStringLiteral("leftSideBar"));
    QVERIFY(restoredSideBar);
    QVERIFY(!restoredSideBar->isPanelOpen());
    auto *restoredTree =
        restored.findChild<QTreeWidget *>(QStringLiteral("workspaceTree"));
    QVERIFY(restoredTree);
    QVERIFY(!restoredTree->isVisible());
    QCOMPARE(restoredTree->topLevelItemCount(), 1);
    auto *restoredButton = restored.findChild<QToolButton *>(
        QStringLiteral("sideBarWorkspaceButton"));
    QVERIFY(restoredButton);
    QVERIFY(!restoredButton->isChecked());
    QTRY_VERIFY_WITH_TIMEOUT(restoredDock->width() <= SideBar::railWidth() + 4, 1000);
    QTest::mouseClick(restoredButton, Qt::LeftButton);
    QTest::qWait(50);
    QVERIFY(restoredSideBar->isPanelOpen());
    QVERIFY(restoredButton->isChecked());
    QVERIFY(restoredTree->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(
        restoredDock->width() >= SideBar::railWidth() + 220 - 4, 1000);
    restored.close();
    QSettings().clear();
}

void MainWindowTests::texFilesUseThemeIcons()
{
    const QIcon texIcon = mmstex::theme::texFileIcon();
    const QIcon genericIcon = mmstex::theme::genericFileIcon();
    QVERIFY(!texIcon.isNull());
    QVERIFY(!genericIcon.isNull());
    QVERIFY(texIcon.cacheKey() != genericIcon.cacheKey());
    QCOMPARE(mmstex::theme::fileIconForPath(QStringLiteral("paper.tex")).cacheKey(),
             texIcon.cacheKey());
    QCOMPARE(mmstex::theme::fileIconForPath(QStringLiteral("book.ltx")).cacheKey(),
             texIcon.cacheKey());
    QCOMPARE(mmstex::theme::fileIconForPath(QStringLiteral("pkg.sty")).cacheKey(),
             texIcon.cacheKey());
    QCOMPARE(mmstex::theme::fileIconForPath(QStringLiteral("notes.txt")).cacheKey(),
             genericIcon.cacheKey());

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto writeText = [](const QString &path, const QByteArray &data) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        return file.write(data) == data.size();
    };
    const QString texPath = QDir(temp.path()).filePath(QStringLiteral("article.tex"));
    QVERIFY(writeText(texPath, "\\documentclass{article}\n"));
    QVERIFY(writeText(QDir(temp.path()).filePath(QStringLiteral("notes.txt")),
                      "plain notes\n"));

    MainWindow window;
    window.resize(1200, 800);
    window.show();
    QTest::qWait(50);
    QVERIFY(window.openWorkspace(temp.path()));

    auto *tree = window.findChild<QTreeWidget *>(QStringLiteral("workspaceTree"));
    QVERIFY(tree);
    QTreeWidgetItem *rootItem = tree->topLevelItem(0);
    QVERIFY(rootItem);
    QCOMPARE(rootItem->icon(0).cacheKey(), mmstex::theme::folderIcon().cacheKey());
    QCOMPARE(rootItem->childCount(), 2);
    QCOMPARE(rootItem->child(0)->icon(0).cacheKey(), texIcon.cacheKey());
    QCOMPARE(rootItem->child(1)->icon(0).cacheKey(), genericIcon.cacheKey());

    QVERIFY(window.openFile(texPath));
    auto *tabs = window.findChild<QTabWidget *>(QStringLiteral("editorTabs"));
    QVERIFY(tabs);
    QCOMPARE(tabs->count(), 1);
    QCOMPARE(tabs->tabIcon(0).cacheKey(), texIcon.cacheKey());

    window.newFile();
    QCOMPARE(tabs->count(), 2);
    QCOMPARE(tabs->tabIcon(1).cacheKey(), texIcon.cacheKey());
    window.close();
}

void MainWindowTests::reverseSearchOpensUnopenedChapter()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QString workspaceName = QStringLiteral("反向 测试工作区");
    QTextCodec *localeCodec = QTextCodec::codecForLocale();
    if (!localeCodec || !localeCodec->canEncode(workspaceName))
        workspaceName = QStringLiteral("reverse search workspace");
    const QString ws = QDir(temp.path()).filePath(workspaceName);
    QDir root(ws);
    QVERIFY(root.mkpath(QStringLiteral("chapters")));

    const auto writeText = [](const QString &path, const QByteArray &data) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        return file.write(data) == data.size();
    };
    const QString mainPath = root.filePath(QStringLiteral("main.tex"));
    const QString chapterPath = root.filePath(QStringLiteral("chapters/ch1.tex"));
    QVERIFY(writeText(mainPath, QByteArrayLiteral(
        "\\documentclass{article}\n"
        "\\begin{document}\n"
        "Main first line.\n"
        "\\include{chapters/ch1}\n"
        "\\end{document}\n")));
    QVERIFY(writeText(chapterPath, QByteArrayLiteral(
        "Chapter one first line.\n"
        "\n"
        "Chapter one unique text.\n")));

    QSettings().clear();
    MainWindow window;
    window.resize(1200, 800);
    window.show();
    QTest::qWait(50);
    window.openWorkspace(ws);
    QVERIFY(window.openFile(mainPath));
    QTest::qWait(50);

    const QString helperOverride = qEnvironmentVariable("MMSTEX_PREVIEW_HELPER");
    const QString helperDefault = QDir(QCoreApplication::applicationDirPath())
                                      .filePath(QStringLiteral("preview/MMSTexPreview.exe"));
    const bool hasHelper = (!helperOverride.isEmpty() && QFileInfo::exists(helperOverride))
                           || QFileInfo::exists(helperDefault);
    if (QStandardPaths::findExecutable(QStringLiteral("xelatex")).isEmpty()
        || mmstex::synctex::findSyncTexExecutable().isEmpty() || !hasHelper) {
        QSKIP("缺少 xelatex、synctex.exe 或已暂存的预览 helper，跳过 PDF 反向跳转测试");
    }

    QAction *buildAction = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("编译")) {
            buildAction = action;
            break;
        }
    }
    QVERIFY(buildAction);
    buildAction->trigger();

    auto *panel = window.findChild<PreviewPanel *>();
    QVERIFY(panel);
    QTRY_VERIFY_WITH_TIMEOUT(panel->hasDocument()
                                 || window.statusBar()->currentMessage().contains(
                                     QStringLiteral("编译失败")),
                             120000);
    QVERIFY2(!window.statusBar()->currentMessage().contains(QStringLiteral("编译失败")),
             qPrintable(window.statusBar()->currentMessage()));
    QTRY_VERIFY_WITH_TIMEOUT(panel->hasDocument(), 15000);
    QCOMPARE(window.documentCount(), 1);

    const QString pdfPath = root.filePath(QStringLiteral(".mmstex/build/main.pdf"));
    QVERIFY(QFileInfo::exists(pdfPath));
    mmstex::synctex::ForwardRequest request;
    request.baseDir = ws;
    request.pdfFile = pdfPath;
    request.sourceFile = chapterPath;
    request.line = 3;
    const mmstex::synctex::ForwardOutcome forward =
        mmstex::synctex::forwardSearch(request);
    QVERIFY2(forward.valid, qPrintable(forward.error));
    QVERIFY(forward.hit.page >= 1);

    PdfView *view = panel->view();
    QVERIFY(view);
    const int pageIndex = forward.hit.page - 1;
    view->goToPage(pageIndex);
    QTest::qWait(100);
    const QRectF pageRect = view->pageContentRect(pageIndex);
    const double scale = view->logicalScale();
    QVERIFY(pageRect.isValid());
    QVERIFY(scale > 0.0);
    const QPointF offset = view->viewOffset();
    const QPointF pdfPoint(forward.hit.x + forward.hit.width / 2.0,
                           forward.hit.y + forward.hit.height / 2.0);
    const QPointF viewportPoint(pageRect.left() + pdfPoint.x() * scale - offset.x(),
                                pageRect.top() + pdfPoint.y() * scale - offset.y());
    QVERIFY(view->viewport()->rect().contains(viewportPoint.toPoint()));
    int mappedPage = -1;
    view->viewportPointToPdfPoint(viewportPoint, &mappedPage);
    QCOMPARE(mappedPage, pageIndex);

    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, viewportPoint,
                            view->viewport()->mapToGlobal(viewportPoint.toPoint()),
                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(view->viewport(), &doubleClick);

    QTRY_COMPARE_WITH_TIMEOUT(window.documentCount(), 2, 5000);
    auto *tabs = window.findChild<QTabWidget *>(QStringLiteral("editorTabs"));
    QVERIFY(tabs);
    QCOMPARE(tabs->count(), 2);
    auto *current = qobject_cast<TexEditor *>(tabs->currentWidget());
    QVERIFY(current);
    const QString expectedPath =
        QDir::cleanPath(QFileInfo(chapterPath).canonicalFilePath());
    QVERIFY2(QString::compare(QDir::cleanPath(current->filePath()), expectedPath,
                              Qt::CaseInsensitive)
                 == 0,
             qPrintable(current->filePath()));
    QCOMPARE(current->textCursor().blockNumber() + 1, 3);
    QTRY_VERIFY_WITH_TIMEOUT(window.statusBar()->currentMessage().contains(
                                 QStringLiteral("已跳转到第 3 行")),
                             2000);
    window.close();
}

QTEST_MAIN(MainWindowTests)

#include "MainWindowTests.moc"
