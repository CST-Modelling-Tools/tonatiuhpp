#pragma once

#include <QDialog>
#include <functional>
#include <utility>
#include "ScriptSceneTransfer.h"
#include <QElapsedTimer>
#include <QProcess>
#include <QString>
#include <QStringConverter>

class QAction;
class QDragEnterEvent;
class QDropEvent;
class CodeEditor;
class QPlainTextEdit;

// Runs the editor's current text using the same isolated native CLI as
// file-based scripts. The source path is used for relative assets and errors.
class ScriptEditorDialog final : public QDialog
{
public:
    using CurrentScene = std::function<std::pair<QByteArray,QString>()>;
    using AcceptScene = std::function<bool(const QByteArray&,const QString&)>;
    using CanRun = std::function<bool()>;
    explicit ScriptEditorDialog(QWidget* parent,const QString& cliProgram,
                                CurrentScene current,AcceptScene accept,CanRun canRun);
    ~ScriptEditorDialog() override;
    bool loadFile(const QString& path);
    bool isRunning() const { return process_.state()!=QProcess::NotRunning || finishing_; }
    void stop();
    void reject() override;
protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
private:
    bool canDiscard();
    bool saveTo(const QString& path);
    bool save();
    bool saveAs();
    void open();
    void reopen();
    void newFile();
    void run();
    void sendSource();
    void readOutput();
    void processFinished(int code,QProcess::ExitStatus status);
    void processError(QProcess::ProcessError error);
    void processStateChanged(QProcess::ProcessState state);
    void updateTitle();
    CodeEditor* editor_=nullptr;
    QPlainTextEdit* log_=nullptr;
    QAction *newAction_=nullptr,*openAction_=nullptr,*saveAction_=nullptr,*saveAsAction_=nullptr,*reopenAction_=nullptr;
    QAction *runAction_=nullptr,*stopAction_=nullptr;
    QString path_,cliProgram_;
    QByteArray source_;
    CurrentScene current_;
    AcceptScene accept_;
    CanRun canRun_;
    bool finishing_=false, cancelled_=false;
    ScriptSceneTransfer transfer_;
    QProcess process_;
    QElapsedTimer elapsed_;
    QStringDecoder decoder_{QStringDecoder::Utf8};
};
