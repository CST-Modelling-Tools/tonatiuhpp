#pragma once
#include <QAbstractItemModel>
#include <QPersistentModelIndex>
#include <algorithm>
#include <optional>
#include <set>
#include <vector>

namespace embedded_filament {
using Rows=std::vector<int>;
inline QModelIndex atRows(const QAbstractItemModel& model,QModelIndex root,const Rows& rows)
{
    if (!root.isValid() || root.model()!=&model) return {};
    for (int row:rows) {
        root=model.index(row,0,root);
        if (!root.isValid()) return {};
    }
    return root;
}
inline std::optional<Rows> rowsFromRoot(QModelIndex index,const QModelIndex& root)
{
    if (!root.isValid() || !index.isValid() || index.model()!=root.model()) return std::nullopt;
    Rows rows;
    while (index.isValid() && index!=root) {
        rows.push_back(index.row());
        index=index.parent();
    }
    if (index!=root) return std::nullopt;
    std::reverse(rows.begin(),rows.end());
    return rows;
}
inline bool selectedByAncestor(const Rows& leaf,const std::set<Rows>& selected)
{
    // Test only ancestor prefixes, avoiding O(selected * surfaces) scans.
    Rows prefix;
    if (selected.contains(prefix)) return true;
    for (int row:leaf) {
        prefix.push_back(row);
        if (selected.contains(prefix)) return true;
    }
    return false;
}
struct OccurrenceMapping {
    Rows rows;
    QPersistentModelIndex index;
    // A row path is scoped to one accepted presentation revision. A
    // persistent Qt index validates the same occurrence even for shared kits.
    bool stillMatches(const QAbstractItemModel& model,const QModelIndex& root) const {
        return index.isValid() && atRows(model,root,rows)==QModelIndex(index);
    }
};
}
