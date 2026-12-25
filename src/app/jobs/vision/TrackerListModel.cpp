#include "app/jobs/vision/TrackerListModel.h"

#include "app/jobs/vision/TrackingController.h"

#include <QSet>

namespace {

enum Role {
    IdRole = Qt::UserRole + 1,
    NameRole,
    KindRole,
    SolveRole,
    MinConfidenceRole,
    PointCountRole,
    ReferenceSecondsRole,
    TargetsRole,
    SampleRangeRole,
};

} // namespace

TrackerListModel::TrackerListModel(TrackingController *owner)
    : QAbstractListModel(owner)
    , m_owner(owner)
{
}

int TrackerListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QHash<int, QByteArray> TrackerListModel::roleNames() const
{
    return {{IdRole, "id"},
            {NameRole, "name"},
            {KindRole, "kind"},
            {SolveRole, "solve"},
            {MinConfidenceRole, "minConfidence"},
            {PointCountRole, "pointCount"},
            {ReferenceSecondsRole, "referenceSeconds"},
            {TargetsRole, "targets"},
            {SampleRangeRole, "sampleRange"}};
}

QVariant TrackerListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const drift::TrackerInfo &row = m_rows.at(index.row());
    switch (role) {
    case IdRole:
        return row.id;
    case NameRole:
        return row.name;
    case KindRole:
        return row.kind;
    case SolveRole:
        return row.solve;
    case MinConfidenceRole:
        return row.minConfidence;
    case PointCountRole:
        return row.pointCount;
    case ReferenceSecondsRole:
        return row.referenceSeconds;
    case TargetsRole:
        return QVariant::fromValue(row.targets);
    case SampleRangeRole:
        return QVariant::fromValue(row.sampleRange);
    default:
        return {};
    }
}

drift::TrackerInfo TrackerListModel::rowAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row) : drift::TrackerInfo{};
}

int TrackerListModel::rowOf(const QString &id) const
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).id == id)
            return i;
    }
    return -1;
}

void TrackerListModel::setSelectedId(const QString &id)
{
    if (id == m_selectedId)
        return;
    m_selectedId = id;
    emit selectedIdChanged();
}

void TrackerListModel::refresh(int trackIndex, int clipIndex)
{
    m_track = trackIndex;
    m_clip = clipIndex;

    const QList<drift::TrackerInfo> next =
        trackIndex >= 0 && clipIndex >= 0 ? m_owner->trackers(trackIndex, clipIndex) : QList<drift::TrackerInfo>{};

    bool sameIds = next.size() == m_rows.size();
    for (int i = 0; sameIds && i < next.size(); ++i)
        sameIds = next.at(i).id == m_rows.at(i).id;

    const int before = int(m_rows.size());
    if (!sameIds) {
        beginResetModel();
        m_rows = next;
        endResetModel();
    } else {
        for (int i = 0; i < next.size(); ++i) {
            if (next.at(i) == m_rows.at(i))
                continue;
            m_rows[i] = next.at(i);
            emit dataChanged(index(i), index(i));
        }
    }
    if (before != m_rows.size())
        emit countChanged();

    if (rowOf(m_selectedId) < 0)
        setSelectedId(m_rows.isEmpty() ? QString() : m_rows.first().id);
}

QList<drift::TrackerCandidate> TrackerListModel::candidates(const QString &trackerId) const
{
    const int row = rowOf(trackerId);
    if (row < 0)
        return {};
    QSet<QString> driven;
    for (const drift::TrackerTargetView &t : m_rows.at(row).targets)
        driven.insert(t.clipId);
    QList<drift::TrackerCandidate> out;
    for (const drift::TrackerCandidate &c : m_owner->targetCandidates(m_track, m_clip)) {
        if (!driven.contains(c.clipId))
            out.append(c);
    }
    return out;
}

double TrackerListModel::patternPercent(const QString &trackerId, double timelineSeconds) const
{
    const int row = rowOf(trackerId);
    if (row < 0 || m_rows.at(row).kind != QLatin1String("point"))
        return 0.0;
    const TrackingController::FrameView frame = m_owner->frameView(m_track, m_clip, trackerId, timelineSeconds);
    return frame.points.isEmpty() ? 0.0 : frame.points.first().patternW * 100.0;
}

#include "moc_TrackerListModel.cpp"
