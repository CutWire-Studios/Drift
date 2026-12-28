#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include <functional>

// The kinds of file ("parts") a project is saved in, and their versions. See docs/save-format.md.
//
// To change what a part holds: bump its version in partTable(), add the migration step from the version
// before, and add a fixture to tests/data/save-format/.
namespace drift::parts {

// Relative path (forward slashes) -> bytes.
using PartSet = QMap<QString, QByteArray>;

// Rewrites one part's JSON from one version to the next.
using Migration = std::function<void(QJsonObject &part)>;

struct PartType
{
    QString name; // "$type"
    int version = 1;
    // The oldest reader version that still shows something sensible when it skips the keys it does not know.
    int minReader = 1;
    // A project with an unreadable newer part of this type is refused, not opened without it.
    bool essential = false;
    QList<Migration> migrations; // [0] is 1 -> 2
};

using PartTable = QList<PartType>;

const PartTable &partTable();
const PartType *findPartType(const PartTable &table, const QString &name);

// A group of clip keys with a file of its own, <track>/<name>.json.
struct ClipFeature
{
    QString name;
    QStringList keys;
};

const QList<ClipFeature> &clipFeatures();
const ClipFeature *findClipFeature(const QString &name);
// The feature a clip key belongs to; null for core keys and unknown ones.
const ClipFeature *featureOfKey(const QString &key);
// The clip keys that stay in track.json.
const QStringList &clipCoreKeys();
// Feature keys only some clip types write (a light has `light`, a model `model3d`). They are left out for
// the others even when the feature is present.
const QStringList &clipTypeKeys();

// A track directory ("timeline/tracks/01-video") when `path` is a file directly in one, else empty.
QString trackDirOf(const QString &path);
// The part type `path` implies; empty when the path is not one the format uses.
QString partTypeForPath(const QString &path);

// "$type", "$version", "$minReader" and "$schema".
bool isReservedKey(const QString &key);
void removeReservedKeys(QJsonObject &part);

struct PartHeader
{
    enum class State {
        Sound,    // our version, or an older one that can be migrated
        Tolerant, // newer, but readable by us when unknown keys are skipped
        Newer,    // newer and not readable by us
        Unknown,  // a type or path this build does not know
        Damaged,  // the header itself makes no sense, or names another type than the path does
    };
    State state = State::Unknown;
    QString type;
    int version = 0;
};

PartHeader partHeader(const PartTable &table, const QString &path, const QJsonObject &part);

// Runs the type's migrations from the part's version up to the current one.
void migratePart(const PartType &type, int fromVersion, QJsonObject &part);

} // namespace drift::parts
