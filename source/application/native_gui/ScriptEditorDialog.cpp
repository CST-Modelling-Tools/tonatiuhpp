#include "ScriptEditorDialog.h"
#include "script/CodeEditor.h"
#include "script/SyntaxHighlighter.h"
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QTextDocument>
#include <QVBoxLayout>
#include <QStringConverter>

ScriptEditorDialog::ScriptEditorDialog(QWidget* parent): QDialog(parent)
{
    resize(900,620);
    auto* layout=new QVBoxLayout(this);
    auto* tools=new QHBoxLayout;
    auto* fresh=new QPushButton("New",this);
    auto* openButton=new QPushButton("Open...",this);
    auto* saveButton=new QPushButton("Save",this);
    auto* saveAsButton=new QPushButton("Save As...",this);
    auto* runButton=new QPushButton("Save and run",this);
    auto* closeButton=new QPushButton("Close",this);
    for (auto* button:{fresh,openButton,saveButton,saveAsButton,runButton,closeButton}) tools->addWidget(button);
    tools->addStretch();
    layout->addLayout(tools);
    editor_=new CodeEditor(this);
    new SyntaxHighlighter(editor_->document());
    layout->addWidget(editor_);
    connect(fresh,&QPushButton::clicked,this,&ScriptEditorDialog::newFile);
    connect(openButton,&QPushButton::clicked,this,&ScriptEditorDialog::open);
    connect(saveButton,&QPushButton::clicked,this,&ScriptEditorDialog::save);
    connect(saveAsButton,&QPushButton::clicked,this,&ScriptEditorDialog::saveAs);
    connect(runButton,&QPushButton::clicked,this,&ScriptEditorDialog::run);
    connect(closeButton,&QPushButton::clicked,this,&ScriptEditorDialog::reject);
    connect(editor_->document(),&QTextDocument::modificationChanged,this,&ScriptEditorDialog::updateTitle);
    updateTitle();
}
void ScriptEditorDialog::updateTitle()
{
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
    if (!canDiscard()) return;
    const auto path=QFileDialog::getOpenFileName(this,"Open script",path_,"Tonatiuh++ scripts (*.tnhpps);;All files (*)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { QMessageBox::warning(this,"Open script",file.errorString()); return; }
    const auto bytes=file.readAll();
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text=decoder(bytes);
    if (file.error()!=QFileDevice::NoError || decoder.hasError()) {
        QMessageBox::warning(this,"Open script","The file could not be read as UTF-8."); return;
    }
    path_=path; editor_->setPlainText(text); editor_->document()->setModified(false); updateTitle();
}
void ScriptEditorDialog::run()
{
    if (!save()) return;
    runFile_=path_; accept();
}
void ScriptEditorDialog::reject()
{
    if (canDiscard()) QDialog::reject();
}
