#pragma once
#include <QByteArray>
#include <memory>
#include <QString>

class QWidget;
class NativeProjectEditor;
struct cSunCoordinates;

bool calculateNativeSun(QWidget* parent,double latitude,double longitude,cSunCoordinates* result);
std::unique_ptr<NativeProjectEditor> editNativeWorldModel(QWidget* parent,const NativeProjectEditor& editor,
    const QByteArray& part,QString* error);
