#include "app/editor/sessions/MaskStackModel.h"

#include <QMetaProperty>

#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/sessions/MaskingController.h"
#include "app/jobs/vision/TrackingController.h"

#include <QMetaProperty>

#include <cmath>

namespace {

constexpr double kKeyEpsilon = 0.001;

constexpr int FirstRole = Qt::UserRole + 1;
constexpr int KeyTimesRole = Qt::UserRole + 100;

const QList<QByteArray> kKeys = {"track",     "clip",     "id",           "name",         "shape",
                                 "op",        "invert",   "enabled",      "feather",      "roundness", "mediaChannel",
                                 "isMedia",   "mediaSource", "pinned",    "pathAnimated", "pathKeyCount",
                                 "selected",  "trackerId", "trackState", "solve", "trackerPoints"};

} // namespace

MaskStackModel::MaskStackModel(AppController *app, MaskingController *owner)
    : QAbstractListModel(owner)
    , m_app(app)
    , m_owner(owner)
{
    connect(m_app, &AppController::playheadSecondsChanged, this, &MaskStackModel::updateShapeKeyState);
}

int MaskStackModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QHash<int, QByteArray> MaskStackModel::roleNames() const
{
    QHash<int, QByteArray> names;
    for (int i = 0; i < kKeys.size(); ++i)
        names.insert(FirstRole + i, kKeys.at(i));
    names.insert(KeyTimesRole, "shapeKeyTimes");
    return names;
}

QVariant MaskStackModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Entry &entry = m_rows.at(index.row());
    if (role == KeyTimesRole)
        return QVariant::fromValue(entry.keyTimes);
    const int k = role - FirstRole;
    if (k < 0 || k >= kKeys.size())
        return {};
    // The roles are the MaskStackRowView properties, declared in kKeys order.
    return MaskStackRowView::staticMetaObject.property(k).readOnGadget(&entry.row);
}

MaskStackRowView MaskStackModel::rowAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row).row : MaskStackRowView{};
}

void MaskStackModel::refresh()
{
    const MaskTargetView target = m_owner->maskTarget();
    QList<MaskStackRowView> stack;
    if (target.kind != QLatin1String("none"))
        stack = m_owner->maskStack(target.track, target.clip);

    QList<Entry> next;
    bool hasEnabled = false;
    QString refineId;
    QString fixId;
    QString fixName;
    QList<double> keyTimes;
    for (MaskStackRowView row : std::as_const(stack)) {
        Entry entry;
        const QVariantMap tracked = m_app->tracking()->maskTrackInfo(row.id);
        row.trackerId = tracked.value(QStringLiteral("trackerId")).toString();
        row.trackState = tracked.value(QStringLiteral("trackState")).toString();
        row.solve = tracked.value(QStringLiteral("solve")).toString();
        row.trackerPoints = tracked.value(QStringLiteral("trackerPoints")).toInt();
        if (row.selected && row.shape == QLatin1String("freeform"))
            entry.keyTimes = m_owner->maskPathKeyTimes(row.track, row.clip);
        if (row.selected && refineId.isEmpty() && row.mediaSource == QLatin1String("object"))
            refineId = row.id;
        const QString &source = row.mediaSource;
        if (row.selected && fixId.isEmpty() && (source == QLatin1String("object") || source == QLatin1String("people"))) {
            fixId = row.id;
            fixName = row.name;
        }
        if (row.selected && keyTimes.isEmpty())
            keyTimes = entry.keyTimes;
        hasEnabled = hasEnabled || row.enabled;
        entry.row = row;
        next.append(entry);
    }

    bool sameIds = next.size() == m_rows.size();
    for (int i = 0; sameIds && i < next.size(); ++i)
        sameIds = next.at(i).row.id == m_rows.at(i).row.id;

    if (!sameIds) {
        beginResetModel();
        m_rows = next;
        endResetModel();
    } else {
        for (int i = 0; i < next.size(); ++i) {
            if (next.at(i).row == m_rows.at(i).row && next.at(i).keyTimes == m_rows.at(i).keyTimes)
                continue;
            m_rows[i] = next.at(i);
            emit dataChanged(index(i), index(i));
        }
    }

    m_hasEnabled = hasEnabled;
    m_refineMaskId = refineId;
    m_cutoutFixId = fixId;
    m_cutoutFixName = fixName;
    m_shapeKeyTimes = keyTimes;
    ++m_revision;
    emit summaryChanged();
    updateShapeKeyState();
}

void MaskStackModel::updateShapeKeyState()
{
    const double t = m_app->playheadSeconds();
    const double half = 0.5 / std::max(1, int(m_app->projectFile()->projectFps()));
    bool earlier = false;
    bool later = false;
    bool on = false;
    for (const double k : std::as_const(m_shapeKeyTimes)) {
        earlier = earlier || k < t - kKeyEpsilon;
        later = later || k > t + kKeyEpsilon;
        on = on || std::abs(k - t) <= half;
    }
    if (earlier == m_earlier && later == m_later && on == m_onKey)
        return;
    m_earlier = earlier;
    m_later = later;
    m_onKey = on;
    emit shapeKeyStateChanged();
}

void MaskStackModel::stepShapeKey(bool previous)
{
    const double t = m_app->playheadSeconds();
    double best = 0.0;
    bool found = false;
    for (const double k : std::as_const(m_shapeKeyTimes)) {
        if (previous && k < t - kKeyEpsilon && (!found || k > best)) {
            best = k;
            found = true;
        } else if (!previous && k > t + kKeyEpsilon && (!found || k < best)) {
            best = k;
            found = true;
        }
    }
    if (found)
        m_app->setPlayheadSeconds(best);
}

void MaskStackModel::toggleShapeKey(const QString &maskId)
{
    m_owner->toggleMaskPathKeyAtPlayhead(maskId);
}

#include "moc_MaskStackModel.cpp"
