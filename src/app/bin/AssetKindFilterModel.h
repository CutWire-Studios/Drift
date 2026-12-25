#pragma once

#include <QSortFilterProxyModel>
#include <QStringList>

// The bin narrowed to assets of the given kinds ("video", "image", ...), for the pickers that offer
// bin media to a feature. The roles are the bin's own.
class AssetKindFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT

    Q_PROPERTY(QStringList kinds READ kinds WRITE setKinds NOTIFY kindsChanged)

public:
    explicit AssetKindFilterModel(QObject *parent = nullptr);

    QStringList kinds() const { return m_kinds; }
    void setKinds(const QStringList &kinds);

signals:
    void kindsChanged();

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    QStringList m_kinds;
};
