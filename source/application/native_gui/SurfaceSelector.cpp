#include "SurfaceSelector.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QHash>
#include <QIcon>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
class SurfaceSelector final : public QDialog {
public:
    SurfaceSelector(QWidget* parent,const QStringList& paths,const QString& current,const QString& title,bool groups):QDialog(parent) {
        setWindowTitle(title); resize(590,510);
        auto* layout=new QVBoxLayout(this);
        tree_=new QTreeWidget(this); tree_->setHeaderLabel("Scene");
        layout->addWidget(tree_);
        QHash<QString,QTreeWidgetItem*> nodes;
        for (const auto& path:paths) {
            const auto parts=path.split('/',Qt::SkipEmptyParts);
            QString key;
            QTreeWidgetItem* parentItem=nullptr;
            for (qsizetype i=0;i<parts.size();++i) {
                key+="/"+parts[i];
                auto* item=nodes.value(key);
                if (!item) {
                    item=parentItem?new QTreeWidgetItem(parentItem):new QTreeWidgetItem(tree_);
                    item->setText(0,parts[i]);
                    item->setIcon(0,QIcon(":/images/scene/nodeGroup.png"));
                    nodes.insert(key,item);
                }
                if (i==parts.size()-1) {
                    if (!groups) item->setIcon(0,QIcon(":/images/scene/nodeShape.png"));
                    item->setData(0,Qt::UserRole,path);
                    item->setToolTip(0,path);
                    if (path==current) {
                        tree_->setCurrentItem(item);
                        for (auto* ancestor=item->parent();ancestor;ancestor=ancestor->parent()) ancestor->setExpanded(true);
                    }
                }
                parentItem=item;
            }
        }
        if (tree_->topLevelItemCount()) tree_->topLevelItem(0)->setExpanded(true);
        buttons_=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,this);
        layout->addWidget(buttons_);
        connect(tree_,&QTreeWidget::currentItemChanged,this,&SurfaceSelector::updateSelection);
        connect(tree_,&QTreeWidget::itemDoubleClicked,this,&SurfaceSelector::accept);
        connect(buttons_,&QDialogButtonBox::accepted,this,&SurfaceSelector::accept);
        connect(buttons_,&QDialogButtonBox::rejected,this,&QDialog::reject);
        updateSelection();
    }
    QString selected() const {
        const auto* item=tree_->currentItem();
        return item?item->data(0,Qt::UserRole).toString():QString{};
    }
    void accept() override { if (!selected().isEmpty()) QDialog::accept(); }
private:
    void updateSelection() { buttons_->button(QDialogButtonBox::Ok)->setEnabled(!selected().isEmpty()); }
    QTreeWidget* tree_=nullptr;
    QDialogButtonBox* buttons_=nullptr;
};
}
QString selectNativeSurface(QWidget* parent,const QStringList& paths,const QString& current,const QString& title,bool selectableGroups)
{
    SurfaceSelector dialog(parent,paths,current,title,selectableGroups);
    return dialog.exec()==QDialog::Accepted?dialog.selected():QString{};
}
