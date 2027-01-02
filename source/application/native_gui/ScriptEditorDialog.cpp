#include "ScriptEditorDialog.h"
#include "script/CodeEditor.h"
#include "script/SyntaxHighlighter.h"
#include <QAction>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QUrl>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QSplitter>
#include <QStyle>
#include <QTextCursor>
#include <QTextDocument>
#include <QToolBar>
#include <QVBoxLayout>

ScriptEditorDialog::ScriptEditorDialog(QWidget* parent,const QString& cliProgram,CurrentScene current,AcceptScene accept,CanRun canRun)
    : QDialog(parent),cliProgram_(cliProgram),current_(std::move(current)),accept_(std::move(accept)),canRun_(std::move(canRun))
{
    setWindowModality(Qt::NonModal);
    setAcceptDrops(true);
    setAttribute(Qt::WA_DeleteOnClose);
    resize(900,620);
    setWindowIcon(QIcon(":/images/about/Tonatiuh.ico"));
    setWindowFlag(Qt::WindowMinMaxButtonsHint);
    auto* layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(2);
    auto* menuBar=new QMenuBar(this);
    menuBar->setNativeMenuBar(false);
    layout->setMenuBar(menuBar);
    auto* file=menuBar->addMenu("&File");
    newAction_=file->addAction(QIcon(":/images/file/new.png"),"&New",this,&ScriptEditorDialog::newFile);
    newAction_->setShortcuts(QKeySequence::New);
    openAction_=file->addAction(QIcon(":/images/file/fileOpen.png"),"&Open...",this,&ScriptEditorDialog::open);
    openAction_->setShortcuts(QKeySequence::Open);
    reopenAction_=file->addAction(QIcon(":/images/file/fileOpen.png"),"&Reopen",this,&ScriptEditorDialog::reopen);
    reopenAction_->setEnabled(false);
    saveAction_=file->addAction(QIcon(":/images/file/save.png"),"&Save",this,&ScriptEditorDialog::save);
    saveAction_->setShortcuts(QKeySequence::Save);
    saveAsAction_=file->addAction(QIcon(":/images/file/saveas.png"),"Save &As...",this,&ScriptEditorDialog::saveAs);
    saveAsAction_->setShortcut(QKeySequence("Ctrl+Alt+S"));
    file->addSeparator();
    auto* exit=file->addAction(style()->standardIcon(QStyle::SP_DialogCloseButton),"&Close",this,&ScriptEditorDialog::reject);
    exit->setShortcuts(QKeySequence::Close);
    auto* runMenu=menuBar->addMenu("&Run");
    runAction_=runMenu->addAction(QIcon(":/images/run/runRayTracing.png"),"&Run",this,&ScriptEditorDialog::run);
    runAction_->setShortcut(QKeySequence("Ctrl+R"));
    runAction_->setToolTip("Run the current editor contents without saving (Ctrl+R)");
    stopAction_=runMenu->addAction(style()->standardIcon(QStyle::SP_MediaStop),"&Stop",this,&ScriptEditorDialog::stop);
    stopAction_->setEnabled(false);
    for (auto* action:{newAction_,openAction_,saveAction_,saveAsAction_,reopenAction_,exit,runAction_,stopAction_})
        action->setIconVisibleInMenu(true);
    auto* toolbar=new QToolBar(this);
    toolbar->setMovable(false);
    toolbar->setIconSize(QSize(22,22));
    toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolbar->addAction(newAction_);
    toolbar->addAction(openAction_);
    toolbar->addAction(saveAction_);
    toolbar->addSeparator();
    toolbar->addAction(runAction_);
    // Stop only takes up space while a script is actually running.
    toolbar->addAction(stopAction_);
    stopAction_->setVisible(false);
    layout->addWidget(toolbar);
    auto* splitter=new QSplitter(Qt::Vertical,this);
    editor_=new CodeEditor(splitter);
    editor_->setAcceptDrops(false);
    new SyntaxHighlighter(editor_->document());
    log_=new QPlainTextEdit(splitter);
    log_->setAcceptDrops(false);
    log_->setReadOnly(true);
    log_->setFont(editor_->font());
    log_->setMaximumBlockCount(10000);
    splitter->addWidget(editor_);
    splitter->addWidget(log_);
    splitter->setStretchFactor(0,4);
    splitter->setStretchFactor(1,1);
    layout->addWidget(splitter,1);
    connect(editor_->document(),&QTextDocument::modificationChanged,this,&ScriptEditorDialog::updateTitle);
    process_.setProcessChannelMode(QProcess::MergedChannels);
    connect(&process_,&QProcess::started,this,&ScriptEditorDialog::sendSource);
    connect(&process_,&QProcess::readyReadStandardOutput,this,&ScriptEditorDialog::readOutput);
    connect(&process_,&QProcess::finished,this,&ScriptEditorDialog::processFinished);
    connect(&process_,&QProcess::errorOccurred,this,&ScriptEditorDialog::processError);
    connect(&process_,&QProcess::stateChanged,this,&ScriptEditorDialog::processStateChanged);
    updateTitle();
}
ScriptEditorDialog::~ScriptEditorDialog()
{
    // Do not publish a child-process result while the owning window is being destroyed.
    disconnect(&process_,nullptr,this,nullptr);
    if (process_.state()!=QProcess::NotRunning) {
        process_.kill();
        process_.waitForFinished();
    }
}
void ScriptEditorDialog::updateTitle()
{
    reopenAction_->setEnabled(!path_.isEmpty() && !isRunning());
    setWindowTitle(QString("Script editor — %1%2").arg(path_.isEmpty()?QStringLiteral("Untitled"):QFileInfo(path_).fileName(),
        editor_->document()->isModified()?"*":""));
}
bool ScriptEditorDialog::saveTo(const QString& path)
{
    if (path.isEmpty()) return false;
    QSaveFile file(path);
    const auto bytes=editor_->toPlainText().toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit()) {
        QMessageBox::warning(this,"Save script",file.errorString()); return false;
    }
    path_=path; editor_->document()->setModified(false); updateTitle(); return true;
}
bool ScriptEditorDialog::save() { return path_.isEmpty()?saveAs():saveTo(path_); }
bool ScriptEditorDialog::saveAs()
{
    return saveTo(QFileDialog::getSaveFileName(this,"Save script",path_,"Tonatiuh++ scripts (*.tnhpps);;All files (*)"));
}
bool ScriptEditorDialog::canDiscard()
{
    if (!editor_->document()->isModified()) return true;
    const auto choice=QMessageBox::question(this,"Unsaved script","Save script changes?",
        QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel);
    return choice==QMessageBox::Discard || (choice==QMessageBox::Save && save());
}
void ScriptEditorDialog::newFile()
{
    if (!canDiscard()) return;
    path_.clear(); editor_->clear(); editor_->document()->setModified(false); updateTitle();
}
void ScriptEditorDialog::open()
{
    const auto path=QFileDialog::getOpenFileName(this,"Open script",path_,"Tonatiuh++ scripts (*.tnhpps);;All files (*)");
    if (!path.isEmpty()) loadFile(path);
}
void ScriptEditorDialog::reopen()
{
    if (!path_.isEmpty()) loadFile(path_);
}
void ScriptEditorDialog::dragEnterEvent(QDragEnterEvent* event)
{
    const auto urls=event->mimeData()->urls();
    if (!isRunning() && urls.size()==1 && urls.first().isLocalFile() &&
        QFileInfo(urls.first().toLocalFile()).suffix().compare("tnhpps",Qt::CaseInsensitive)==0)
        event->acceptProposedAction();
    else event->ignore();
}
void ScriptEditorDialog::dropEvent(QDropEvent* event)
{
    const auto urls=event->mimeData()->urls();
    if (urls.size()==1 && urls.first().isLocalFile() &&
        QFileInfo(urls.first().toLocalFile()).suffix().compare("tnhpps",Qt::CaseInsensitive)==0 &&
        loadFile(urls.first().toLocalFile())) event->acceptProposedAction();
    else event->ignore();
}
bool ScriptEditorDialog::loadFile(const QString& path)
{
    if (path.isEmpty() || isRunning() || !canDiscard()) return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { QMessageBox::warning(this,"Open script",file.errorString()); return false; }
    const auto bytes=file.readAll();
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text=decoder(bytes);
    if (file.error()!=QFileDevice::NoError || decoder.hasError()) {
        QMessageBox::warning(this,"Open script","The file could not be read as UTF-8."); return false;
    }
    path_=QFileInfo(path).absoluteFilePath(); editor_->setPlainText(text);
    editor_->document()->setModified(false); updateTitle();
    return true;
}
void ScriptEditorDialog::run()
{
    if (isRunning()) return;
    if (!canRun_()) { log_->appendPlainText("Finish the current calculation or script first."); return; }
    if (cliProgram_.isEmpty()) {
        QMessageBox::warning(this,"Run Script","Native CLI executable not found."); return;
    }
    const auto sourceName=path_.isEmpty()?QDir::current().absoluteFilePath("Untitled.tnhpps"):path_;
    source_=editor_->toPlainText().toUtf8();
    decoder_.resetState();
    log_->appendPlainText("Script started: "+sourceName+"\n");
    elapsed_.start();
    process_.setWorkingDirectory(QFileInfo(sourceName).absolutePath());
    QStringList arguments{"run-script",sourceName,"--stdin"};
    QString error;
    const auto [bytes,base]=current_();
    if (!transfer_.prepare(bytes,base,arguments,error)) { log_->appendPlainText(error); return; }
    cancelled_=false;
    process_.start(cliProgram_,arguments);
}
void ScriptEditorDialog::sendSource()
{
    if (process_.write(source_)!=source_.size()) {
        log_->appendPlainText("Could not send the editor contents to the script process.");
        process_.kill();
    }
    source_.clear();
    process_.closeWriteChannel();
}
void ScriptEditorDialog::readOutput()
{
    const QString text=decoder_(process_.readAllStandardOutput());
    auto cursor=log_->textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(text);
    log_->setTextCursor(cursor);
    log_->ensureCursorVisible();
}
void ScriptEditorDialog::processFinished(int code,QProcess::ExitStatus status)
{
    QScopedValueRollback<bool> finishing(finishing_,true);
    readOutput();
    if (cancelled_) {
        log_->appendPlainText("Script stopped; its project revision was not applied."); return;
    }
    if (status==QProcess::NormalExit && code==0) {
        QByteArray bytes; QString base,error;
        if (!transfer_.read(bytes,base,error)) { log_->appendPlainText(error); return; }
        if (transfer_.changed(bytes,base)) {
            if (current_()!=std::make_pair(transfer_.original(),transfer_.originalBase())) {
                log_->appendPlainText("The open project changed while the script ran; its revision was not applied."); return;
            }
            if (!accept_(bytes,base)) {
                log_->appendPlainText("Script finished, but its project revision was not accepted."); return;
            }
        }
        log_->appendPlainText(QString("Script finished in %1 s.").arg(elapsed_.elapsed()/1000.,0,'f',3));
    }
    else if (status==QProcess::NormalExit)
        log_->appendPlainText(QString("Script failed (exit code %1).").arg(code));
    else
        log_->appendPlainText("Script stopped or terminated abnormally.");
}
void ScriptEditorDialog::processError(QProcess::ProcessError error)
{
    if (error!=QProcess::Crashed)
        log_->appendPlainText(process_.errorString());
}
void ScriptEditorDialog::processStateChanged(QProcess::ProcessState state)
{
    const bool running=state!=QProcess::NotRunning;
    for (auto* action:{newAction_,openAction_,saveAction_,saveAsAction_,runAction_}) action->setEnabled(!running);
    reopenAction_->setEnabled(!running && !path_.isEmpty());
    stopAction_->setVisible(running);
    stopAction_->setEnabled(running);
}
void ScriptEditorDialog::stop()
{
    if (process_.state()!=QProcess::NotRunning) {
        cancelled_=true;
        process_.kill();
    }
}
void ScriptEditorDialog::reject()
{
    if (finishing_) return;
    if (process_.state()!=QProcess::NotRunning &&
        QMessageBox::question(this,"Close Script Editor","Stop the running script and close the editor?",
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes) return;
    if (!canDiscard()) return;
    if (process_.state()!=QProcess::NotRunning) {
        stop();
        if (!process_.waitForFinished(3000) && process_.state()!=QProcess::NotRunning) return;
    }
    QDialog::reject();
}
