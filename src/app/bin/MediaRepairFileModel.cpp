#include "app/bin/MediaRepairFileModel.h"

MediaRepairFileModel::MediaRepairFileModel(QObject *parent)
    : QAbstractListModel(parent)
{
    connect(this, &QAbstractItemModel::rowsInserted, this, &MediaRepairFileModel::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &MediaRepairFileModel::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &MediaRepairFileModel::countChanged);
}

int MediaRepairFileModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

int MediaRepairFileModel::frameCount(const drift::repair::FileReport &report)
{
    return report.carved ? int(report.units.size()) : report.videoFrames;
}

QVariant MediaRepairFileModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
        return {};
    const Entry &e = m_entries.at(index.row());
    const drift::repair::FileReport *report = e.report.get();
    switch (role) {
    case FileIdRole:
        return e.id;
    case NameRole:
        return e.name;
    case PathRole:
        return e.path;
    case AssetIdRole:
        return e.assetId;
    case HealthRole:
        if (!e.healthKnown)
            return QString();
        return e.health.state == drift::repair::QuickHealth::State::Ok ? QStringLiteral("ok")
            : e.health.state == drift::repair::QuickHealth::State::Damaged ? QStringLiteral("damaged")
                                                                           : QString();
    case HealthReasonRole:
        return e.health.reason;
    case StateRole:
        return e.state;
    case ProgressRole:
        return e.progress;
    case PhaseRole:
        return e.phase;
    case ErrorRole:
        return e.error;
    case VerdictRole:
        return QString::fromLatin1(drift::repair::verdictName(report ? report->verdict
                                                                     : drift::repair::Verdict::Pending));
    case FrameCountRole:
        return report ? frameCount(*report) : 0;
    case DecodedFramesRole:
        return report ? report->decodedOk : 0;
    case BadFramesRole:
        return report ? report->errors + report->concealed : 0;
    case RecoveredFramesRole:
        return report ? report->carvedComplete + report->carvedPartial : 0;
    case FileSizeRole:
        return report ? double(report->fileSize) : 0.0;
    case ReferencePathRole:
        return e.referencePath;
    case NeedsReferenceRole:
        return report && report->needsReference;
    case CurrentRole:
        return !m_current.isEmpty() && e.id == m_current;
    default:
        return {};
    }
}

QHash<int, QByteArray> MediaRepairFileModel::roleNames() const
{
    return {
        {FileIdRole, "fileId"},
        {NameRole, "name"},
        {PathRole, "path"},
        {AssetIdRole, "assetId"},
        {HealthRole, "health"},
        {HealthReasonRole, "healthReason"},
        {StateRole, "scanState"},
        {ProgressRole, "progress"},
        {PhaseRole, "phase"},
        {ErrorRole, "error"},
        {VerdictRole, "verdict"},
        {FrameCountRole, "frameCount"},
        {DecodedFramesRole, "decodedFrames"},
        {BadFramesRole, "badFrames"},
        {RecoveredFramesRole, "recoveredFrames"},
        {FileSizeRole, "fileSize"},
        {ReferencePathRole, "referencePath"},
        {NeedsReferenceRole, "needsReference"},
        {CurrentRole, "current"},
    };
}

int MediaRepairFileModel::indexOf(const QString &fileId) const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).id == fileId)
            return i;
    }
    return -1;
}

int MediaRepairFileModel::indexOfPath(const QString &path) const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).path == path)
            return i;
    }
    return -1;
}

const MediaRepairFileModel::Entry *MediaRepairFileModel::entry(const QString &fileId) const
{
    const int i = indexOf(fileId);
    return i < 0 ? nullptr : &m_entries.at(i);
}

MediaRepairFileModel::Entry *MediaRepairFileModel::entry(const QString &fileId)
{
    const int i = indexOf(fileId);
    return i < 0 ? nullptr : &m_entries[i];
}

void MediaRepairFileModel::append(const Entry &entry)
{
    const int row = int(m_entries.size());
    beginInsertRows({}, row, row);
    m_entries.append(entry);
    endInsertRows();
}

void MediaRepairFileModel::remove(const QString &fileId)
{
    const int i = indexOf(fileId);
    if (i < 0)
        return;
    beginRemoveRows({}, i, i);
    m_entries.removeAt(i);
    endRemoveRows();
    if (fileId == m_current)
        m_current.clear();
}

void MediaRepairFileModel::touch(const QString &fileId, const QList<int> &roles)
{
    const int i = indexOf(fileId);
    if (i < 0)
        return;
    const QModelIndex at = index(i);
    emit dataChanged(at, at, roles);
}

void MediaRepairFileModel::setCurrent(const QString &fileId)
{
    if (fileId == m_current)
        return;
    const QString previous = std::exchange(m_current, fileId);
    touch(previous, {CurrentRole});
    touch(fileId, {CurrentRole});
}

#include "moc_MediaRepairFileModel.cpp"
