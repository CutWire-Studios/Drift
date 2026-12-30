#include "app/bin/RelinkMediaModel.h"

#include <QHash>

RelinkMediaModel::RelinkMediaModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int RelinkMediaModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant RelinkMediaModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Row &row = m_rows.at(index.row());
    switch (role) {
    case AssetRole:
        return row.asset;
    case NameRole:
        return row.name;
    case OldPathRole:
        return row.oldPath;
    case ClipsRole:
        return row.clips;
    case NewPathRole:
        return row.newPath;
    case CandidatesRole:
        return row.candidates;
    case ReasonRole:
        return row.reason;
    default:
        return {};
    }
}

QHash<int, QByteArray> RelinkMediaModel::roleNames() const
{
    return {
        {AssetRole, "asset"},
        {NameRole, "name"},
        {OldPathRole, "oldPath"},
        {ClipsRole, "clips"},
        {NewPathRole, "newPath"},
        {CandidatesRole, "candidates"},
        {ReasonRole, "reason"},
    };
}

int RelinkMediaModel::resolvedCount() const
{
    int n = 0;
    for (const Row &row : m_rows) {
        if (!row.newPath.isEmpty())
            ++n;
    }
    return n;
}

void RelinkMediaModel::setRows(QList<Row> rows)
{
    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
    emit countsChanged();
}

void RelinkMediaModel::setRowTarget(const QString &oldPath, const QString &newPath)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].oldPath != oldPath)
            continue;
        if (m_rows[i].newPath == newPath)
            return;
        m_rows[i].newPath = newPath;
        const QModelIndex idx = index(i, 0);
        emit dataChanged(idx, idx, {NewPathRole});
        emit countsChanged();
        return;
    }
}

void RelinkMediaModel::applyReport(const drift::RelinkReport &report)
{
    QHash<QString, QString> relinkedByFrom;
    for (const drift::RelinkPair &pair : report.relinked)
        relinkedByFrom.insert(pair.from, pair.to);

    QHash<QString, const drift::RelinkRow *> missByPath;
    for (const drift::RelinkRow &miss : report.still_missing)
        missByPath.insert(miss.path, &miss);

    bool anyChanged = false;
    for (int i = 0; i < m_rows.size(); ++i) {
        Row &row = m_rows[i];
        if (const auto it = relinkedByFrom.constFind(row.oldPath); it != relinkedByFrom.constEnd()) {
            if (row.newPath != it.value() || !row.candidates.isEmpty() || !row.reason.isEmpty()) {
                row.newPath = it.value();
                row.candidates.clear();
                row.reason.clear();
                const QModelIndex idx = index(i, 0);
                emit dataChanged(idx, idx, {NewPathRole, CandidatesRole, ReasonRole});
                anyChanged = true;
            }
        } else if (const auto mit = missByPath.constFind(row.oldPath); mit != missByPath.constEnd()) {
            const drift::RelinkRow *miss = mit.value();
            if (row.candidates != miss->candidates || row.reason != miss->reason) {
                row.candidates = miss->candidates;
                row.reason = miss->reason;
                const QModelIndex idx = index(i, 0);
                emit dataChanged(idx, idx, {CandidatesRole, ReasonRole});
                anyChanged = true;
            }
        }
    }
    if (anyChanged)
        emit countsChanged();
}

void RelinkMediaModel::applyMapUpdates(const QVariantMap &map)
{
    if (map.isEmpty())
        return;
    bool anyChanged = false;
    for (int i = 0; i < m_rows.size(); ++i) {
        Row &row = m_rows[i];
        const auto it = map.constFind(row.oldPath);
        if (it == map.constEnd())
            continue;
        const QString target = it.value().toString();
        if (target.isEmpty())
            continue;
        if (row.newPath != target || !row.candidates.isEmpty() || !row.reason.isEmpty()) {
            row.newPath = target;
            row.candidates.clear();
            row.reason.clear();
            const QModelIndex idx = index(i, 0);
            emit dataChanged(idx, idx, {NewPathRole, CandidatesRole, ReasonRole});
            anyChanged = true;
        }
    }
    if (anyChanged)
        emit countsChanged();
}

QVariantMap RelinkMediaModel::selectedRemap() const
{
    QVariantMap remap;
    for (const Row &row : m_rows) {
        if (!row.newPath.isEmpty())
            remap.insert(row.oldPath, row.newPath);
    }
    return remap;
}

QString RelinkMediaModel::defaultOldPrefix() const
{
    if (m_rows.isEmpty())
        return {};
    QString norm = m_rows.first().oldPath;
    norm.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const qsizetype slash = norm.lastIndexOf(QLatin1Char('/'));
    return slash >= 0 ? norm.left(slash) : QString{};
}
