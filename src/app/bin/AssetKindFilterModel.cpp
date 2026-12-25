#include "app/bin/AssetKindFilterModel.h"

#include "app/bin/AssetLibrary.h"

AssetKindFilterModel::AssetKindFilterModel(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    setFilterRole(AssetLibrary::KindRole);
}

void AssetKindFilterModel::setKinds(const QStringList &kinds)
{
    if (m_kinds == kinds)
        return;
    beginFilterChange();
    m_kinds = kinds;
    endFilterChange();
    emit kindsChanged();
}

bool AssetKindFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    if (!sourceModel())
        return false;
    const QModelIndex index = sourceModel()->index(sourceRow, 0, sourceParent);
    return m_kinds.contains(sourceModel()->data(index, AssetLibrary::KindRole).toString());
}
