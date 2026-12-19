#pragma once

#include "build/BuildService.h"
#include "editor/TextFile.h"

#include <QList>
#include <QMainWindow>
#include <QSet>
#include <QString>
#include <QStringList>

class QAction;
class QCheckBox;
class QCloseEvent;
class QComboBox;
class QDockWidget;
class QEvent;
class QLabel;
class QLineEdit;
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QShowEvent;
class QSplitter;
class QStackedWidget;
class QTabWidget;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;
class SideBar;
class TexEditor;
class PreviewPanel;

namespace mmstex::preview {
class PreviewClient;
}

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

    bool openFile(const QString &path);
    bool openFileAtLine(const QString &path, int line);
    bool openWorkspace(const QString &path, bool showPanel = true);
    void newFile();
    int documentCount() const;

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setupUi();
    void setupActions();
    void setupMenus();
    void setupToolBar();
    void setupStatusBar();
    void setupBuildDock();
    void setupSideBar();
    void setupPreviewPanel();
    void setupFindBar();
    void loadSettings();
    void saveSettings();
    void initializeTexEnvironment();
    void chooseTexBinDirectory();

    TexEditor *createEditor();
    TexEditor *currentEditor() const;
    TexEditor *editorAt(int index) const;
    int findEditor(const QString &absolutePath) const;
    QString editorTitle(TexEditor *editor) const;
    void updateTabTitle(TexEditor *editor);
    void updateCurrentDocument();
    void updateCursorStatus();
    void applyEditorSettings(TexEditor *editor);

    void openFilesDialog();
    bool readTextFileInteractive(const QString &absolutePath,
                                 QString *text,
                                 LineEnding *lineEnding);
    bool saveEditor(TexEditor *editor);
    bool saveEditorAs(TexEditor *editor);
    bool maybeSave(TexEditor *editor);
    void saveCurrent();
    void saveCurrentAs();
    void closeTab(int index);
    void closeCurrentTab();
    bool confirmExternalChangeBeforeSave(TexEditor *editor);
    void checkExternalChangeOnActivation(TexEditor *editor);
    bool reloadEditor(TexEditor *editor);

    void addRecentFile(const QString &path);
    void updateRecentFilesMenu();

    void openWorkspaceDialog();
    void closeWorkspace();
    void refreshWorkspace();
    void rebuildWorkspaceTree(const QSet<QString> &expandedPaths = QSet<QString>());
    void populateWorkspaceDirectory(QTreeWidgetItem *item,
                                    const QString &dirPath,
                                    const QSet<QString> &autoExpand);
    void updateWorkspacePanel();
    void applySideBarWidth();
    void onWorkspaceItemExpanded(QTreeWidgetItem *item);
    void onWorkspaceItemDoubleClicked(QTreeWidgetItem *item, int column);
    QSet<QString> expandedWorkspacePaths() const;
    void updateWorkspaceActions();
    void addRecentWorkspace(const QString &path);
    void updateRecentWorkspaceMenu();

    void showFindBar(bool replaceMode);
    void findNext(bool backward);
    void replaceCurrent();
    void replaceAll();
    void gotoLine();

    void setWordWrapEnabled(bool enabled);
    void applyZoom(int pointSize);
    void zoomIn();
    void zoomOut();
    void resetZoom();

    void build();
    void cancelBuild();
    void flushLogOutput();
    void openLastPdf();
    void forwardSearch();
    void sumatraForwardSearch();
    void configureSumatraInverseSearch();
    QString findSumatraExecutable() const;
    QString promptForSumatraExecutable();
    void onBuildOutput(const QString &text);
    void onBuildFinished(const mmstex::BuildResult &result);
    void onIssueActivated(QTreeWidgetItem *item, int column);
    void navigateTo(const QString &file, int line);

    void setPreviewVisible(bool visible);
    void applyPreviewSizes(const QList<int> &sizes);
    void showPreviewPanel();
    void performForwardSync(const QString &sourceFile, int line);
    void reverseSyncAt(int pageOneBased, double pdfX, double pdfY);
    void onPreviewDocumentLoaded(const QString &path);
    void onPreviewDocumentLoadFailed(const QString &path, const QString &error);

    QTabWidget *m_tabs = nullptr;
    QSplitter *m_splitter = nullptr;
    QLabel *m_cursorLabel = nullptr;
    QComboBox *m_engineCombo = nullptr;
    QDockWidget *m_buildDock = nullptr;
    QTabWidget *m_buildTabs = nullptr;
    QTreeWidget *m_problemView = nullptr;
    QPlainTextEdit *m_logView = nullptr;
    mmstex::BuildService *m_builder = nullptr;
    QDockWidget *m_sideBarDock = nullptr;
    SideBar *m_sideBar = nullptr;
    QLabel *m_workspaceHeader = nullptr;
    QStackedWidget *m_workspaceContent = nullptr;
    QWidget *m_workspaceEmptyPage = nullptr;
    QTreeWidget *m_workspaceTree = nullptr;
    int m_workspacePanelIndex = -1;
    int m_sideBarExpandedWidth = 280;
    QMenu *m_recentWorkspaceMenu = nullptr;
    QString m_workspaceRoot;
    QStringList m_recentWorkspaces;
    PreviewPanel *m_previewPanel = nullptr;
    mmstex::preview::PreviewClient *m_previewClient = nullptr;
    QList<int> m_previewSizes;
    bool m_hasSavedPreviewSizes = false;
    bool m_initialSplitApplied = false;

    QWidget *m_findBar = nullptr;
    QLineEdit *m_findEdit = nullptr;
    QLineEdit *m_replaceEdit = nullptr;
    QCheckBox *m_caseCheck = nullptr;
    QPushButton *m_findPrevButton = nullptr;
    QPushButton *m_findNextButton = nullptr;
    QPushButton *m_replaceButton = nullptr;
    QPushButton *m_replaceAllButton = nullptr;
    QPushButton *m_closeFindButton = nullptr;

    QMenu *m_recentMenu = nullptr;
    QTimer *m_logFlushTimer = nullptr;
    QString m_pendingLogText;

    QAction *m_newAction = nullptr;
    QAction *m_openAction = nullptr;
    QAction *m_saveAction = nullptr;
    QAction *m_saveAsAction = nullptr;
    QAction *m_closeAction = nullptr;
    QAction *m_exitAction = nullptr;
    QAction *m_undoAction = nullptr;
    QAction *m_redoAction = nullptr;
    QAction *m_cutAction = nullptr;
    QAction *m_copyAction = nullptr;
    QAction *m_pasteAction = nullptr;
    QAction *m_selectAllAction = nullptr;
    QAction *m_findAction = nullptr;
    QAction *m_replaceAction = nullptr;
    QAction *m_findNextAction = nullptr;
    QAction *m_findPrevAction = nullptr;
    QAction *m_gotoAction = nullptr;
    QAction *m_wrapAction = nullptr;
    QAction *m_zoomInAction = nullptr;
    QAction *m_zoomOutAction = nullptr;
    QAction *m_resetZoomAction = nullptr;
    QAction *m_openWorkspaceAction = nullptr;
    QAction *m_closeWorkspaceAction = nullptr;
    QAction *m_refreshWorkspaceAction = nullptr;
    QAction *m_sideBarToggleAction = nullptr;
    QAction *m_previewToggleAction = nullptr;
    QAction *m_buildAction = nullptr;
    QAction *m_cancelAction = nullptr;
    QAction *m_openPdfAction = nullptr;
    QAction *m_openPdfAfterBuildAction = nullptr;
    QAction *m_forwardSearchAction = nullptr;
    QAction *m_sumatraForwardAction = nullptr;
    QAction *m_configureInverseAction = nullptr;
    QAction *m_chooseTexBinAction = nullptr;

    QString m_lastPdf;
    QString m_lastRootFile;
    QString m_texBinDir;
    QString m_pendingForwardSource;
    int m_pendingForwardLine = 0;
    bool m_pendingForwardActive = false;
    QStringList m_recentFiles;
    int m_untitledCounter = 0;
    bool m_logNeedsSeparator = false;
    int m_editorPointSize = 11;
    bool m_wordWrap = false;
};
