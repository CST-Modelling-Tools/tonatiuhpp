#include "OccurrenceMapping.h"
#include <QCoreApplication>
#include <QStandardItemModel>
#include <iostream>
using namespace embedded_filament;
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    try {
        QStandardItemModel model;
        auto* root=new QStandardItem("layout"); model.appendRow(root);
        for (int i=0;i<2;++i) {
            auto* shared=new QStandardItem("same-name");
            shared->appendRow(new QStandardItem("shape")); root->appendRow(shared);
        }
        const auto r=model.index(0,0);
        OccurrenceMapping a{{0,0},atRows(model,r,{0,0})}, b{{1,0},atRows(model,r,{1,0})};
        require(a.index!=b.index && a.stillMatches(model,r) && b.stillMatches(model,r),"distinct shared occurrences");
        require(rowsFromRoot(a.index,r)==a.rows && rowsFromRoot(b.index,r)==b.rows,"row path roundtrip");
        require(selectedByAncestor(a.rows,{{0}}) && !selectedByAncestor(b.rows,{{0}}),"parent selection");
        require(selectedByAncestor(a.rows,{{}}) && selectedByAncestor(b.rows,{{}}),"root selection");
        require(selectedByAncestor(a.rows,{{0,0},{1,0}}) && selectedByAncestor(b.rows,{{0,0},{1,0}}),"multiple selections");
        root->insertRow(0,new QStandardItem("inserted"));
        require(a.index.isValid() && b.index.isValid() && !a.stillMatches(model,r) && !b.stillMatches(model,r),"stale mapping rejected after insertion");
        model.clear();
        require(!a.index.isValid() && !b.index.isValid(),"reset invalidates identities");
        std::cout << "PASS: shared occurrence identity, ancestor selection, topology invalidation\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
