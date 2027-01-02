#pragma once
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QStringList>

// The child process edits a private revision. Only a successful exit can
// provide a replacement; the original GUI project and source stay untouched.
class ScriptSceneTransfer
{
public:
    bool prepare(const QByteArray& bytes,const QString& base,QStringList& arguments,QString& error)
    {
        if (!directory_.isValid()) { error=directory_.errorString(); return false; }
        input_=bytes; base_=base;
        QFile input(directory_.filePath("input.tnhpp"));
        QFile::remove(directory_.filePath("output.tnhpp"));
        QFile::remove(directory_.filePath("output.tnhpp.base"));
        if (!input.open(QIODevice::WriteOnly|QIODevice::Truncate) || input.write(bytes)!=bytes.size() || !input.flush()) {
            error=input.errorString(); return false;
        }
        arguments << "--scene-input" << input.fileName() << "--scene-base"
                  << (base.isEmpty()?QDir::currentPath():base)
                  << "--scene-output" << directory_.filePath("output.tnhpp");
        return true;
    }
    bool read(QByteArray& bytes,QString& base,QString& error) const
    {
        QFile output(directory_.filePath("output.tnhpp"));
        QFile asset(directory_.filePath("output.tnhpp.base"));
        if (!output.open(QIODevice::ReadOnly) || !asset.open(QIODevice::ReadOnly)) {
            error="Script did not return a complete project revision."; return false;
        }
        bytes=output.readAll(); base=QString::fromUtf8(asset.readAll());
        if (output.error()!=QFileDevice::NoError || asset.error()!=QFileDevice::NoError || !QDir::isAbsolutePath(base)) {
            error="Cannot read returned project revision."; return false;
        }
        return true;
    }
    bool changed(const QByteArray& bytes,const QString& base) const {
        return bytes!=input_ || QDir(base)!=QDir(base_.isEmpty()?QDir::currentPath():base_);
    }
    const QByteArray& original() const { return input_; }
    const QString& originalBase() const { return base_; }
private:
    QTemporaryDir directory_;
    QByteArray input_;
    QString base_;
};
