#pragma once

#include <QDialog>
#include <QString>

class CodeEditor;
class QCloseEvent;

// The editor is a file editor, not a second script runtime. Accepted Run
// requests are executed by the existing isolated native CLI process.
class ScriptEditorDialog final : public QDialog
{
public:
    explicit ScriptEditorDialog(QWidget* parent);
    QString runFile() const { return runFile_; }
    void reject() override;
private:
    bool canDiscard();
    bool saveTo(const QString& path);
    bool save();
    bool saveAs();
    void open();
    void newFile();
    void run();
    void updateTitle();
    CodeEditor* editor_=nullptr;
    QString path_,runFile_;
};
