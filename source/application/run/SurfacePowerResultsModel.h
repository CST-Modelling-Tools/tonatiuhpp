#pragma once

#include <QAbstractTableModel>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QSortFilterProxyModel>
#include <QStringList>

#include <algorithm>

#include <array>
#include <cstddef>
#include <utility>
#include <vector>

// GUI-only presentation of an already completed scientific result. Nothing
// here retains scene pointers, computes watts, or changes the archived order.
namespace SurfacePowerPresentation
{
inline const QLocale& displayLocale()
{
    // Presentation only; file formats retain their own locale and precision.
    static const QLocale locale(QLocale::English, QLocale::UnitedStates);
    return locale;
}

inline QString displayPower(double watts, int decimals = 2)
{
    const double threshold = decimals == 2 ? 0.01 : 0.0001;
    if (watts > 0.0 && watts < threshold)
        return QString::number(watts, 'e', 2);
    return displayLocale().toString(watts, 'f', decimals);
}

// Escape text cells that contain TSV delimiters so a copied URL remains intact.
inline QString tsvCell(QString value)
{
    if (value.contains('\t') || value.contains('\n') ||
        value.contains('\r') || value.contains('"')) {
        value.replace("\"", "\"\"");
        return QStringLiteral("\"") + value + QStringLiteral("\"");
    }
    return value;
}

// Use the current proxy order and the full-precision text role, not the
// rounded localized display. Copying is independent of the experiment files.
inline QString selectedRowsTsv(const QItemSelectionModel& selection)
{
    const auto* model = selection.model();
    if (!model) return {};
    std::vector<int> rows;
    const auto indexes = selection.selectedRows(0);
    rows.reserve(indexes.size());
    for (const auto& index : indexes)
        rows.push_back(index.row());
    if (rows.empty()) return {};
    std::sort(rows.begin(), rows.end());

    QStringList lines, cells;
    for (int col = 0; col < model->columnCount(); ++col)
        cells.append(tsvCell(model->headerData(col, Qt::Horizontal, Qt::DisplayRole).toString()));
    lines.append(cells.join('\t'));
    for (int row : rows) {
        cells.clear();
        for (int col = 0; col < model->columnCount(); ++col)
            cells.append(tsvCell(model->index(row, col).data(Qt::ToolTipRole).toString()));
        lines.append(cells.join('\t'));
    }
    return lines.join('\n');
}
}

class SurfacePowerResultsModel final : public QAbstractTableModel
{
public:
    enum { SurfaceUrl = 0, Side, Incident, Absorbed, Reflected, Transmitted, ColumnCount };
    enum { SortRole = Qt::UserRole + 1, SearchRole };

    explicit SurfacePowerResultsModel(QObject* parent = nullptr): QAbstractTableModel(parent) {}

    void setResults(const QJsonArray& surfaces)
    {
        std::vector<Row> rows;
        rows.reserve(surfaces.size());
        for (const auto& value : surfaces) {
            const QJsonObject surface = value.toObject();
            rows.push_back(Row{surface.value("surface_url").toString(),
                               surface.value("side").toString(),
                               {surface.value("incident_w").toDouble(),
                                surface.value("absorbed_w").toDouble(),
                                surface.value("reflected_w").toDouble(),
                                surface.value("transmitted_w").toDouble()}});
        }
        beginResetModel();
        m_rows = std::move(rows);
        endResetModel();
    }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    int columnCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : ColumnCount;
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (orientation == Qt::Horizontal && role == Qt::DisplayRole) {
            switch (section) {
            case SurfaceUrl: return tr("Surface URL");
            case Side: return tr("Side");
            case Incident: return tr("Incident (W)");
            case Absorbed: return tr("Absorbed (W)");
            case Reflected: return tr("Reflected (W)");
            case Transmitted: return tr("Transmitted (W)");
            default: return {};
            }
        }
        return QAbstractTableModel::headerData(section, orientation, role);
    }

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= rowCount() ||
            index.column() < 0 || index.column() >= ColumnCount)
            return {};
        const Row& row = m_rows[static_cast<std::size_t>(index.row())];
        const int col = index.column();
        if (role == SearchRole)
            return col == SurfaceUrl ? QVariant(row.url + " " + row.side) : QVariant();
        if (col == SurfaceUrl || col == Side) {
            if (role == Qt::DisplayRole || role == Qt::ToolTipRole || role == SortRole)
                return col == SurfaceUrl ? row.url : row.side;
            return {};
        }
        const double watts = row.watts[static_cast<std::size_t>(col - Incident)];
        switch (role) {
        case Qt::DisplayRole: return SurfacePowerPresentation::displayPower(watts);
        case Qt::ToolTipRole: return QString::number(watts, 'g', 17);
        case SortRole: return watts;
        case Qt::TextAlignmentRole: return int(Qt::AlignRight | Qt::AlignVCenter);
        default: return {};
        }
    }

private:
    struct Row
    {
        QString url;
        QString side;
        std::array<double, 4> watts;
    };
    std::vector<Row> m_rows;
};

// A view-only projection: sorting and literal case-insensitive filtering
// cannot change the model's scientific/source row order.
class SurfacePowerResultsProxy final : public QSortFilterProxyModel
{
public:
    explicit SurfacePowerResultsProxy(QObject* parent = nullptr): QSortFilterProxyModel(parent)
    {
        setSortRole(SurfacePowerResultsModel::SortRole);
        setFilterRole(SurfacePowerResultsModel::SearchRole);
        setFilterKeyColumn(SurfacePowerResultsModel::SurfaceUrl);
        setFilterCaseSensitivity(Qt::CaseInsensitive);
    }
};
