#include "SceneTreeView.h"

#include <QApplication>
#include <QDrag>
#include <QLineEdit>
#include <QItemSelectionModel>
#include <QMimeData>
#include <QMouseEvent>

#include <Inventor/nodekits/SoBaseKit.h>

#include "kernel/run/InstanceNode.h"
#include "tree/SceneTreeModel.h"
#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TShapeKit.h"
#include <QHeaderView>


SceneTreeView::SceneTreeView(QWidget* parent):
    QTreeView(parent)
{
//    header()->setFont(font()); // resolves Qt bug

    setEditTriggers(QAbstractItemView::DoubleClicked);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);

    setItemDelegate(new SceneDelegate(this));

//    setAcceptDrops(true);
//    setAnimated(false);
}

void SceneTreeView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        m_startPos = event->pos();
    else if (event->button() == Qt::RightButton) {
        emit showMenu(indexAt(event->pos()));
        event->accept();
        return;
    }

    QTreeView::mousePressEvent(event);
}

void SceneTreeView::mouseMoveEvent(QMouseEvent* event)
{
    if (selectionModel() && selectionModel()->selectedRows(0).size() == 1 &&
        (event->buttons() & Qt::LeftButton)) {
        int distance = (event->pos() - m_startPos).manhattanLength();
        if (distance >= QApplication::startDragDistance())
            startDrag(event);
    }
   // QTreeView::mouseMoveEvent(event);
}

void SceneTreeView::dragEnterEvent(QDragEnterEvent* event)
{
    event->setDropAction(Qt::MoveAction);
    event->accept();
}

void SceneTreeView::dragMoveEvent(QDragMoveEvent* event)
{
    event->setDropAction(Qt::MoveAction);
    event->accept();
}

void SceneTreeView::dropEvent(QDropEvent* event)
{
    if (!selectionModel() || selectionModel()->selectedRows(0).size() != 1 ||
        event->source() != this || !event->mimeData()->hasFormat("text/objectID")) return;
    QModelIndex indexParent = indexAt(event->position().toPoint());
    if (!indexParent.isValid()) return;
    SceneTreeModel* modelScene = (SceneTreeModel*) model();
    SoNode* nodeParent = modelScene->getInstance(indexParent)->getNode();
    if (!nodeParent->getTypeId().isDerivedFrom(TSeparatorKit::getClassTypeId())) return;

    QByteArray data = event->mimeData()->data("text/objectID");
    QDataStream stream(&data, QIODevice::ReadOnly);
    QPoint position;
    stream >> position;
    QModelIndex index = indexAt(position);

    if (!index.isValid() || !selectionModel()->isSelected(index)) return;
    if (index == rootIndex()) return;
    if (index == indexParent) return;
    if (modelScene->parent(index) == indexParent) return;

    QModelIndex ancestor = indexParent;
    while (ancestor.parent().isValid()) {
        if (ancestor.parent() == index) return;
        ancestor = ancestor.parent();
    }

    bool isMove = true;
    if (event->modifiers() == Qt::ControlModifier)
        isMove = false;
    emit dragAndDrop(indexParent, index, isMove);

    event->acceptProposedAction();
    event->accept();
}

void SceneTreeView::closeEditor(QWidget* editor, QAbstractItemDelegate::EndEditHint hint)
{
    if (!editor) return;

    QLineEdit* textEdit = qobject_cast<QLineEdit*>(editor);
    if (textEdit && hint != QAbstractItemDelegate::RevertModelCache &&
        selectionModel() && selectionModel()->selectedRows(0).size() == 1 &&
        selectionModel()->isSelected(currentIndex()))
        emit nodeRenamed(currentIndex(), textEdit->text());
    QTreeView::closeEditor(editor, hint);
}

void SceneTreeView::startDrag(QMouseEvent* /*event*/)
{
    QPoint position = m_startPos;
    QModelIndex index = indexAt(position);
    if (!index.isValid() || !selectionModel() ||
        selectionModel()->selectedRows(0).size() != 1 ||
        !selectionModel()->isSelected(index) || index.parent() == rootIndex()) return;
    
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream << position;
    QMimeData* mimeData = new QMimeData;
    mimeData->setData("text/objectID", data);
      
    QDrag* drag = new QDrag(this);
    drag->setMimeData(mimeData);
    drag->exec(Qt::MoveAction);
}

QSize SceneTreeView::sizeHint() const
{
    QSize size = QTreeView::sizeHint();
    size.setWidth(30*fontMetrics().xHeight());
    return size;
}
