#include "app/MainWindow.h"

#include "editor/TexEditor.h"

#include <QAbstractButton>
#include <QAction>
#include <QColor>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextCodec>
#include <QTextCursor>
#include <QTextDocument>
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>

namespace {

QString normalizedExistingPath(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical);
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

    connect(m_builder, &mmstex::BuildService::outputReady,
            this, &MainWindow::onBuildOutput);
    connect(m_builder, &mmstex::BuildService::finished,
            this, &MainWindow::onBuildFinished);

    updateCurrentDocument();
}

void MainWindow::setupUi()
{
    setupActions();

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->setMovable(true);
    m_tabs->setTabsClosable(true);
    m_tabs->setElideMode(Qt::ElideMiddle);
    setCentralWidget(m_tabs);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int) {
        updateCurrentDocument();
    });
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::closeTab);

    setupMenus();
    setupToolBar();
    setupStatusBar();
    setupBuildDock();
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

    m_newAction->setIcon(style()->standardIcon(QStyle::SP_FileIcon));
    m_openAction->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
    m_saveAction->setIcon(style()->standardIcon(QStyle::SP_DialogSaveButton));
    m_closeAction->setIcon(style()->standardIcon(QStyle::SP_DialogCloseButton));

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

    m_buildAction = makeAction(tr("编译"), QKeySequence(QStringLiteral("Ctrl+B")));
    m_buildAction->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    m_cancelAction = makeAction(tr("停止编译"));
    m_cancelAction->setIcon(style()->standardIcon(QStyle::SP_MediaStop));
    m_openPdfAction = makeAction(tr("在外部查看器中打开 PDF"),
                                 QKeySequence(QStringLiteral("Ctrl+Shift+V")));
    m_openPdfAction->setIcon(style()->standardIcon(QStyle::SP_FileDialogDetailedView));
    m_openPdfAfterBuildAction = makeAction(tr("编译成功后自动打开 PDF"));
    m_openPdfAfterBuildAction->setCheckable(true);
    m_openPdfAfterBuildAction->setChecked(true);

    connect(m_buildAction, &QAction::triggered, this, &MainWindow::build);
    connect(m_cancelAction, &QAction::triggered, this, &MainWindow::cancelBuild);
    connect(m_openPdfAction, &QAction::triggered, this, &MainWindow::openLastPdf);
}

void MainWindow::setupMenus()
{
    QMenu *fileMenu = menuBar()->addMenu(tr("文件(&F)"));
    fileMenu->addAction(m_newAction);
    fileMenu->addAction(m_openAction);
    fileMenu->addSeparator();
    fileMenu->addAction(m_saveAction);
    fileMenu->addAction(m_saveAsAction);
    fileMenu->addSeparator();
    fileMenu->addAction(m_closeAction);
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

    QMenu *buildMenu = menuBar()->addMenu(tr("构建(&B)"));
    buildMenu->addAction(m_buildAction);
    buildMenu->addAction(m_cancelAction);
    buildMenu->addSeparator();
    buildMenu->addAction(m_openPdfAfterBuildAction);
    buildMenu->addAction(m_openPdfAction);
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

    auto *engineLabel = new QLabel(tr("  引擎"), this);
    toolBar->addWidget(engineLabel);
    m_engineCombo = new QComboBox(this);
    m_engineCombo->addItem(QStringLiteral("XeLaTeX"), QStringLiteral("xelatex"));
    m_engineCombo->addItem(QStringLiteral("LuaLaTeX"), QStringLiteral("lualatex"));
    m_engineCombo->addItem(QStringLiteral("PDFLaTeX"), QStringLiteral("pdflatex"));
    m_engineCombo->setToolTip(tr("编译当前标签页使用的 TeX 引擎"));
    toolBar->addWidget(m_engineCombo);

    toolBar->addSeparator();
    toolBar->addAction(m_openPdfAction);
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
    m_buildTabs->setDocumentMode(true);

    m_problemView = new QTreeWidget(m_buildTabs);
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
    m_logView->setReadOnly(true);
    m_logView->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_logView->setMaximumBlockCount(4000);
    QFont logFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    logFont.setPointSize(10);
    m_logView->setFont(logFont);
    m_logView->setAccessibleName(tr("编译日志"));

    m_buildTabs->addTab(m_problemView, tr("问题"));
    m_buildTabs->addTab(m_logView, tr("编译日志"));
    m_buildDock->setWidget(m_buildTabs);
    addDockWidget(Qt::BottomDockWidgetArea, m_buildDock);
    resizeDocks({m_buildDock}, {210}, Qt::Vertical);
    m_buildDock->hide();
}

TexEditor *MainWindow::createEditor()
{
    auto *editor = new TexEditor(m_tabs);
    connect(editor->document(), &QTextDocument::modificationChanged,
            this, [this, editor](bool) { updateTabTitle(editor); });
    connect(editor, &QPlainTextEdit::cursorPositionChanged, this, [this, editor] {
        if (editor == currentEditor())
            updateCursorStatus();
    });
    return editor;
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
                            m_pasteAction, m_selectAllAction}) {
        action->setEnabled(hasDocument);
    }
    m_buildAction->setEnabled(hasDocument && !building);
    m_cancelAction->setEnabled(building);
    m_engineCombo->setEnabled(!building);
    m_openPdfAction->setEnabled(!m_lastPdf.isEmpty() && QFileInfo::exists(m_lastPdf));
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

    QTextCodec *utf8 = QTextCodec::codecForName("UTF-8");
    QTextCodec *fallback = utf8 ? utf8 : QTextCodec::codecForLocale();
    QTextCodec *codec = QTextCodec::codecForUtfText(bytes, fallback);
    const QString text = codec->toUnicode(bytes);

    TexEditor *editor = createEditor();
    editor->setFilePath(absolutePath);
    editor->setPlainText(text);
    editor->document()->setModified(false);
    const int index = m_tabs->addTab(editor, QString());
    m_tabs->setCurrentIndex(index);
    updateTabTitle(editor);
    editor->setFocus();
    updateCurrentDocument();
    statusBar()->showMessage(tr("已打开 %1").arg(QDir::toNativeSeparators(absolutePath)),
                             4000);
    return true;
}

void MainWindow::openFilesDialog()
{
    const QStringList paths = QFileDialog::getOpenFileNames(
        this,
        tr("打开 TeX 文件"),
        QString(),
        tr("TeX 文件 (*.tex *.ltx *.sty *.cls *.bib);;所有文件 (*.*)"));
    for (const QString &path : paths)
        openFile(path);
}

bool MainWindow::saveEditor(TexEditor *editor)
{
    if (!editor)
        return false;
    if (editor->filePath().isEmpty())
        return saveEditorAs(editor);

    QSaveFile file(editor->filePath());
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("保存失败"),
                             tr("无法写入文件：\n%1\n\n%2")
                                 .arg(QDir::toNativeSeparators(editor->filePath()),
                                      file.errorString()));
        return false;
    }

    const QByteArray bytes = editor->toPlainText().toUtf8();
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
    if (suggested.isEmpty())
        suggested = QDir::home().filePath(editor->untitledName());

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
    editor->setFilePath(newPath);
    if (!saveEditor(editor)) {
        editor->setFilePath(oldPath);
        updateTabTitle(editor);
        return false;
    }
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

    QMessageBox box(QMessageBox::Warning, tr("MMSTex"),
                    tr("是否保存对“%1”的更改？").arg(editorTitle(editor)),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                    this);
    box.setDefaultButton(QMessageBox::Save);
    box.setEscapeButton(QMessageBox::Cancel);
    if (QAbstractButton *saveButton = box.button(QMessageBox::Save))
        saveButton->setText(tr("保存"));
    if (QAbstractButton *discardButton = box.button(QMessageBox::Discard))
        discardButton->setText(tr("不保存"));
    if (QAbstractButton *cancelButton = box.button(QMessageBox::Cancel))
        cancelButton->setText(tr("取消"));

    const int answer = box.exec();
    if (answer == QMessageBox::Save)
        return saveEditor(editor);
    return answer == QMessageBox::Discard;
}

void MainWindow::closeTab(int index)
{
    TexEditor *editor = editorAt(index);
    if (!editor || !maybeSave(editor))
        return;

    m_tabs->removeTab(index);
    editor->deleteLater();
    if (m_tabs->count() == 0)
        newFile();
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
    event->accept();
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

    const QString engine = m_engineCombo->currentData().toString();
    const QString rootFile = editor->filePath();
    mmstex::BuildRequest request;
    request.rootFile = rootFile;
    request.engine = engine;

    m_logView->clear();
    m_problemView->clear();
    m_lastPdf.clear();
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

void MainWindow::onBuildOutput(const QString &text)
{
    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (normalized.isEmpty())
        return;

    QTextCursor cursor(m_logView->document());
    cursor.movePosition(QTextCursor::End);
    if (m_logNeedsSeparator && !m_logView->document()->isEmpty()) {
        cursor.insertText(QStringLiteral("\n"));
        m_logNeedsSeparator = false;
    }
    cursor.insertText(normalized);
    m_logView->setTextCursor(cursor);
    m_logView->ensureCursorVisible();
}

void MainWindow::onBuildFinished(const mmstex::BuildResult &result)
{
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

    QString summary;
    if (result.canceled) {
        summary = tr("已取消编译（%1 秒）").arg(QString::number(result.elapsedMs / 1000.0, 'f', 1));
    } else if (result.success) {
        m_lastPdf = result.pdfFile;
        summary = tr("编译成功 · %1 秒").arg(QString::number(result.elapsedMs / 1000.0, 'f', 1));
        if (warnings > 0)
            summary += tr(" · %1 个警告").arg(warnings);
    } else {
        summary = tr("编译失败 · %1 个错误 · %2 秒")
                      .arg(errors)
                      .arg(QString::number(result.elapsedMs / 1000.0, 'f', 1));
        if (!result.errorMessage.isEmpty()) {
            if (!m_logView->toPlainText().endsWith(QLatin1Char('\n')))
                m_logView->appendPlainText(QString());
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
        if (m_openPdfAfterBuildAction->isChecked() && !result.pdfFile.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(result.pdfFile));
    } else if (!result.canceled) {
        m_buildDock->show();
        m_buildDock->raise();
        if (!result.issues.isEmpty())
            m_buildTabs->setCurrentWidget(m_problemView);
        else
            m_buildTabs->setCurrentWidget(m_logView);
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
