#pragma once
#include <QStringList>
class QWidget;

// Select an actual traceable occurrence, not a geometry resource.
QString selectNativeSurface(QWidget* parent,const QStringList& paths,const QString& current={},
                            const QString& title="Select surface",bool selectableGroups=false);
