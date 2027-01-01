#pragma once
#include <QByteArray>
#include <QStringList>
#include <QStyledItemDelegate>
#include <QIcon>
class QWidget;
class QTreeWidgetItem;

// Separate displayed effective values from authored values. Simply opening
// an editor must not materialize omitted fields in the saved project.
enum NativePropertyRole {
    PropertyFieldPath=Qt::UserRole+10,
    PropertyChoices,
    PropertyRawValue,
    PropertyOwnerPath,
    PropertyPendingValue,
    PropertyTypeChoice
};
class NativePropertyDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter*,const QStyleOptionViewItem&,const QModelIndex&) const override;
    QWidget* createEditor(QWidget*,const QStyleOptionViewItem&,const QModelIndex&) const override;
    void setEditorData(QWidget*,const QModelIndex&) const override;
    void setModelData(QWidget*,QAbstractItemModel*,const QModelIndex&) const override;
private:
    void commitCombo();
};

bool editNativeComponent(QWidget* parent,const QString& title,QByteArray& component,
                         const QStringList& allowedTypes);
QStringList nativeComponentTypes(const QByteArray& part);
void appendNativeComponentProperties(QTreeWidgetItem* parent,const QByteArray& component);
// Apply an individual field, including nested fields, using the same schema
// and parser as the full component form. No authored change on failure.
void setNativeTypeChoice(QTreeWidgetItem* item,const QStringList& choices,const QByteArray& type,const QStringList& path = {});
QByteArray nativeComponentType(const QByteArray& component);
QString nativeComponentLabel(const QByteArray& type);
QIcon nativeComponentIcon(const QByteArray& type);
bool changeNativeProperty(QByteArray& component,const QStringList& fieldPath,
                          const QByteArray& value,QString* error,bool typeChoice=false);
