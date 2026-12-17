#pragma once

#include "build/BuildService.h"

#include <QMainWindow>
#include <QString>

class QAction;
class QComboBox;
class QDockWidget;
class QLabel;
class QPlainTextEdit;
class QTabWidget;
class QTreeWidget;
class QTreeWidgetItem;
class TexEditor;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

    bool openFile(const QString &path);
    void newFile();
    int documentCount() const;

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void setupUi();
    void setupActions();
    void setupMenus();
    void setupToolBar();
    void setupStatusBar();
    void setupBuildDock();

    TexEditor *createEditor();
    TexEditor *currentEditor() const;
    TexEditor *editorAt(int index) const;
    int findEditor(const QString &absolutePath) const;
    QString editorTitle(TexEditor *editor) const;
    void updateTabTitle(TexEditor *editor);
    void updateCurrentDocument();
    void updateCursorStatus();

    void openFilesDialog();
    bool saveEditor(TexEditor *editor);
    bool saveEditorAs(TexEditor *editor);
    bool maybeSave(TexEditor *editor);
    void saveCurrent();
    void saveCurrentAs();
    void closeTab(int index);
    void closeCurrentTab();

    void build();
    void cancelBuild();
    void openLastPdf();
    void onBuildOutput(const QString &text);
    void onBuildFinished(const mmstex::BuildResult &result);
    void onIssueActivated(QTreeWidgetItem *item, int column);
    void navigateTo(const QString &file, int line);

    QTabWidget *m_tabs = nullptr;
    QLabel *m_cursorLabel = nullptr;
    QComboBox *m_engineCombo = nullptr;
    QDockWidget *m_buildDock = nullptr;
    QTabWidget *m_buildTabs = nullptr;
    QTreeWidget *m_problemView = nullptr;
    QPlainTextEdit *m_logView = nullptr;
    mmstex::BuildService *m_builder = nullptr;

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
    QAction *m_buildAction = nullptr;
    QAction *m_cancelAction = nullptr;
    QAction *m_openPdfAction = nullptr;
    QAction *m_openPdfAfterBuildAction = nullptr;

    QString m_lastPdf;
    int m_untitledCounter = 0;
    bool m_logNeedsSeparator = false;
};
