#pragma once
#include <QByteArray>
#include <QStringList>
class QWidget;
class QTreeWidgetItem;

// Modal editor for supported authored components. Blank, unmodified fields
// retain interpreter defaults; edits use the existing transactional parser.
bool editNativeComponent(QWidget* parent,const QString& title,QByteArray& component,
                         const QStringList& allowedTypes);
QStringList nativeComponentTypes(const QByteArray& part);
// Append read-only parameter/value rows for the current component. Editing
// is routed back to the same validated component dialog.
void appendNativeComponentProperties(QTreeWidgetItem* parent,const QByteArray& component);
