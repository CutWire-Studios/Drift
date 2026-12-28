#include "core/project/parts/PartDocument.h"

#include "core/project/folder/ProjectFolder.h"
#include "core/project/folder/ProjectSchema.h"
#include "core/project/parts/PartValues.h"

#include <QCryptographicHash>
#include <QDir>
#include <QHash>
#include <QJsonArray>
#include <QSet>

#include <algorithm>

namespace drift::parts {

namespace {

const QString kClips = QStringLiteral("clips");
const QString kMainTracks = QStringLiteral("timeline/tracks");

QString idOf(const QJsonObject &object)
{
    return object.value(QStringLiteral("id")).toString();
}

QString fileNameOf(const QString &path)
{
    return path.section(QLatin1Char('/'), -1);
}

QString stemOf(const QString &path)
{
    return fileNameOf(path).chopped(5);
}

// Absolute media path under the folder -> relative; relative -> absolute. Resource (":/") and URL
// paths are left alone.
void relativize(QJsonObject &object, const QString &root)
{
    const QString value = object.value(QStringLiteral("path")).toString();
    if (value.isEmpty() || root.isEmpty() || QDir::isRelativePath(value))
        return;
    const QString cleanRoot = QDir::cleanPath(root);
    const QString clean = QDir::cleanPath(value);
    if (clean.startsWith(cleanRoot + QLatin1Char('/')))
        object.insert(QStringLiteral("path"), clean.mid(cleanRoot.size() + 1));
}

void absolutize(QJsonObject &object, const QString &root)
{
    const QString value = object.value(QStringLiteral("path")).toString();
    if (value.isEmpty() || root.isEmpty() || !QDir::isRelativePath(value) || value.contains(QLatin1String("://")))
        return;
    object.insert(QStringLiteral("path"), QDir::cleanPath(root + QLatin1Char('/') + value));
}

// "07-video-intro" sorts by 7, then by the rest, so a hand-added "10-..." lands after "9-...".
bool naturalLess(const QString &a, const QString &b)
{
    const auto lead = [](const QString &s) {
        int n = 0;
        while (n < s.size() && s.at(n).isDigit())
            ++n;
        return n ? s.left(n).toLongLong() : -1;
    };
    const qint64 na = lead(a);
    const qint64 nb = lead(b);
    return na != nb ? na < nb : a < b;
}

const PartTable &tableOf(const PartTable *table)
{
    return table ? *table : partTable();
}

QByteArray partBytes(const QString &type, const QString &path, QJsonObject part, const SplitOptions &options)
{
    const PartType &description = *findPartType(tableOf(options.table), type);
    part.insert(QStringLiteral("$type"), type);
    part.insert(QStringLiteral("$version"), description.version);
    if (description.minReader < description.version)
        part.insert(QStringLiteral("$minReader"), description.minReader);
    if (options.forFolder)
        part.insert(QStringLiteral("$schema"), projdir::schemaRefFor(path));
    return projdir::canonicalJson(part);
}

// A placeholder's own JSON, with what the editor can still change taken from the clip.
QJsonObject placeholderSource(const QJsonObject &clip)
{
    QJsonObject source = clip.value(QStringLiteral("unsupported")).toObject();
    const QJsonObject defaults = defaultClipJson(QStringLiteral("video"), QStringLiteral("videoEffects"));
    for (const char *name : {"id", "name", "label", "timelineStartUs", "timelineDurationUs", "srcInUs", "srcOutUs",
                             "assetId", "path", "linkId", "linkedClipId"}) {
        const QString key = QLatin1String(name);
        if (clip.contains(key) && (source.contains(key) || clip.value(key) != defaults.value(key)))
            source.insert(key, clip.value(key));
    }
    return source;
}

// Older Drifts turned an unused fade shape into a straight line on every load. Only a custom curve uses its
// points, so for the others that line is the default and must not make every clip carry a fades entry.
void dropUnusedFadeShapes(QJsonObject &clip)
{
    static const QJsonArray line{QJsonObject{{QStringLiteral("t"), 0}, {QStringLiteral("g"), 0}},
                                 QJsonObject{{QStringLiteral("t"), 1}, {QStringLiteral("g"), 1}}};
    for (const char *edge : {"fadeIn", "fadeOut"}) {
        const QString shape = QLatin1String(edge) + QStringLiteral("Shape");
        if (clip.value(QLatin1String(edge) + QStringLiteral("Curve")) != QLatin1String("custom") && clip.value(shape) == line)
            clip.insert(shape, QJsonArray());
    }
}

// Splits a clip into its core and the entry of each feature that is not at its defaults.
QJsonObject splitClip(const QJsonObject &clip, QMap<QString, QJsonObject> *features)
{
    const bool placeholder = clip.contains(QStringLiteral("unsupported"));
    QJsonObject source = placeholder ? placeholderSource(clip) : clip;
    if (!placeholder)
        dropUnusedFadeShapes(source);
    QJsonObject core;
    QSet<QString> present;
    const QJsonObject defaults = placeholder
        ? QJsonObject()
        : defaultClipJson(clip.value(QStringLiteral("type")).toString(QStringLiteral("video")),
                          clip.value(QStringLiteral("adjustmentKind")).toString(QStringLiteral("videoEffects")));
    for (auto it = source.constBegin(); it != source.constEnd(); ++it) {
        const ClipFeature *feature = featureOfKey(it.key());
        if (!feature) {
            core.insert(it.key(), it.value());
        } else if (placeholder) {
            // Its defaults are unknown, so it keeps exactly the keys it came with.
            (*features)[feature->name].insert(it.key(), it.value());
        } else if (it.value() != defaults.value(it.key())) {
            present.insert(feature->name);
        }
    }
    for (const QString &name : std::as_const(present)) {
        QJsonObject entry;
        for (const QString &key : findClipFeature(name)->keys) {
            const QJsonValue value = source.contains(key) ? source.value(key) : defaults.value(key);
            if (!value.isUndefined())
                entry.insert(key, value);
        }
        features->insert(name, entry);
    }
    return core;
}

// What a set of parts contains, to place preserved parts in it.
struct Layout
{
    struct Part
    {
        QString path;
        QString type;
        QJsonObject json;
    };
    QHash<QString, Part> bySlot;
    QHash<QString, QString> dirByTrack; // sequence id + '/' + track id -> directory
    QHash<QString, QStringList> dirsByClip;
};

QString trackKey(const QString &sequenceId, const QString &trackId)
{
    return sequenceId + QLatin1Char('/') + trackId;
}

QString partSlot(const QString &type, const QString &path, const QJsonObject &part, const QString &trackKey)
{
    if (!trackDirOf(path).isEmpty())
        return QStringLiteral("track/%1/%2").arg(trackKey, type);
    if (type == QLatin1String("asset") || type == QLatin1String("sequence"))
        return type + QLatin1Char('/') + idOf(part);
    if (type == QLatin1String("transcript"))
        return type + QLatin1Char('/') + stemOf(path);
    return type;
}

QString sequenceDirOf(const QString &path)
{
    return path.startsWith(QLatin1String("sequences/")) ? path.section(QLatin1Char('/'), 0, 1) : QString();
}

Layout layoutOf(const PartSet &files)
{
    Layout layout;
    QHash<QString, QJsonObject> parsed;
    QHash<QString, QString> sequenceIds;
    QHash<QString, QString> trackKeys; // directory -> trackKey
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        QJsonValue value;
        projdir::parseJsonFile(it.key(), it.value(), &value, nullptr);
        parsed.insert(it.key(), value.toObject());
        if (partTypeForPath(it.key()) == QLatin1String("sequence"))
            sequenceIds.insert(sequenceDirOf(it.key()), idOf(value.toObject()));
    }
    for (auto it = parsed.constBegin(); it != parsed.constEnd(); ++it) {
        if (partTypeForPath(it.key()) != QLatin1String("track"))
            continue;
        const QString dir = trackDirOf(it.key());
        const QString key = trackKey(sequenceIds.value(sequenceDirOf(dir)), idOf(*it));
        trackKeys.insert(dir, key);
        layout.dirByTrack.insert(key, dir);
        for (const QJsonValue &clip : it->value(kClips).toArray())
            layout.dirsByClip[idOf(clip.toObject())].append(dir);
    }
    for (auto it = parsed.constBegin(); it != parsed.constEnd(); ++it) {
        const QString type = it->value(QStringLiteral("$type")).toString();
        const QString slot = partSlot(type, it.key(), *it, trackKeys.value(trackDirOf(it.key())));
        layout.bySlot.insert(slot, {it.key(), type, *it});
    }
    return layout;
}

// Keys the app changes on its own on every save or open. A preserved part takes ours for these.
QStringList volatileKeys(const QString &type)
{
    if (type == QLatin1String("project"))
        return {QStringLiteral("modifiedAt")};
    if (type == QLatin1String("track"))
        return {QStringLiteral("path")};
    if (type == QLatin1String("asset") || type == QLatin1String("cache"))
        return {QStringLiteral("path"), QStringLiteral("thumbnailPath"), QStringLiteral("filmstripPath")};
    return {};
}

// Calls `fn(id, object)` for the objects of a part that volatile keys are in and stores them back.
template <class Fn>
QJsonObject eachVolatileObject(const QString &type, QJsonObject part, Fn fn)
{
    if (type == QLatin1String("track")) {
        QJsonArray clips = part.value(kClips).toArray();
        for (int i = 0; i < clips.size(); ++i) {
            QJsonObject clip = clips.at(i).toObject();
            fn(idOf(clip), clip);
            clips.replace(i, clip);
        }
        part.insert(kClips, clips);
    } else if (type == QLatin1String("cache")) {
        QJsonObject clips = part.value(kClips).toObject();
        for (const QString &id : clips.keys()) {
            QJsonObject clip = clips.value(id).toObject();
            fn(id, clip);
            clips.insert(id, clip);
        }
        part.insert(kClips, clips);
    } else {
        fn(QString(), part);
    }
    return part;
}

QByteArray digestOf(const QString &type, QJsonObject part)
{
    removeReservedKeys(part);
    const QStringList keys = volatileKeys(type);
    const QJsonObject stable = eachVolatileObject(type, part, [&](const QString &, QJsonObject &object) {
        for (const QString &key : keys)
            object.remove(key);
    });
    return QCryptographicHash::hash(projdir::canonicalJson(stable), QCryptographicHash::Sha256);
}

// The original bytes of an unedited part, with our values for the volatile keys.
QByteArray refreshed(const PreservedPart &part, const QJsonObject &ours)
{
    QJsonValue value;
    projdir::parseJsonFile(part.path, part.bytes, &value, nullptr);
    const QStringList keys = volatileKeys(part.type);
    QHash<QString, QJsonObject> current;
    eachVolatileObject(part.type, ours, [&](const QString &id, QJsonObject &object) { current.insert(id, object); });
    const QJsonObject patched = eachVolatileObject(part.type, value.toObject(), [&](const QString &id, QJsonObject &object) {
        for (const QString &key : keys) {
            const QJsonValue now = current.value(id).value(key);
            if (!now.isUndefined() && now != object.value(key))
                object.insert(key, now);
        }
    });
    return patched == value.toObject() ? part.bytes : projdir::canonicalJson(patched);
}

int versionOf(const QByteArray &bytes)
{
    QJsonValue value;
    projdir::parseJsonFile({}, bytes, &value, nullptr);
    return value.toObject().value(QStringLiteral("$version")).toInt(1);
}

// Two parts want one path. The preserved one keeps it, so its bytes stay where the newer Drift put them;
// the other goes beside it under a name with its version.
void moveAside(PartSet &files, const QString &path)
{
    const QByteArray bytes = files.take(path);
    const QString stem = path.chopped(5);
    QString candidate = stem + QStringLiteral(".v%1.json").arg(versionOf(bytes));
    for (int n = 2; files.contains(candidate); ++n)
        candidate = stem + QStringLiteral("~%1.v%2.json").arg(n).arg(versionOf(bytes));
    files.insert(candidate, bytes);
}

void place(PartSet &files, QSet<QString> &preservedPaths, const QString &path, const QByteArray &bytes)
{
    if (const auto it = files.constFind(path); it != files.cend()) {
        if (preservedPaths.contains(path)) {
            // Entries of two tracks came together in one: one file again when the versions agree.
            QJsonValue a;
            QJsonValue b;
            projdir::parseJsonFile(path, *it, &a, nullptr);
            projdir::parseJsonFile(path, bytes, &b, nullptr);
            QJsonObject merged = a.toObject();
            const QJsonObject other = b.toObject();
            if (merged.value(QStringLiteral("$version")) == other.value(QStringLiteral("$version"))
                && merged.value(QStringLiteral("$type")) == other.value(QStringLiteral("$type"))
                && merged.value(kClips).isObject() && other.value(kClips).isObject()) {
                QJsonObject clips = merged.value(kClips).toObject();
                const QJsonObject more = other.value(kClips).toObject();
                for (auto clip = more.constBegin(); clip != more.constEnd(); ++clip)
                    clips.insert(clip.key(), clip.value());
                merged.insert(kClips, clips);
                files.insert(path, projdir::canonicalJson(merged));
                return;
            }
        }
        moveAside(files, path);
    }
    files.insert(path, bytes);
    preservedPaths.insert(path);
}

void placeWithTrack(PartSet &files, QSet<QString> &preservedPaths, const Layout &layout, const PreservedPart &part)
{
    const QString home = layout.dirByTrack.value(trackKey(part.sequenceId, part.trackId));
    const QString name = QLatin1Char('/') + fileNameOf(part.path);
    QJsonValue value;
    projdir::parseJsonFile(part.path, part.bytes, &value, nullptr);
    const QJsonObject json = value.toObject();
    const QJsonObject clips = json.value(kClips).toObject();
    if (clips.isEmpty()) {
        if (!home.isEmpty())
            place(files, preservedPaths, home + name, part.bytes);
        return;
    }
    QMap<QString, QJsonObject> byDir;
    qsizetype kept = 0;
    for (auto it = clips.constBegin(); it != clips.constEnd(); ++it) {
        const QStringList dirs = layout.dirsByClip.value(it.key());
        if (dirs.isEmpty())
            continue;
        ++kept;
        byDir[dirs.contains(home) ? home : dirs.first()].insert(it.key(), it.value());
    }
    if (byDir.size() == 1 && kept == clips.size()) {
        place(files, preservedPaths, byDir.firstKey() + name, part.bytes);
        return;
    }
    for (auto it = byDir.constBegin(); it != byDir.constEnd(); ++it) {
        QJsonObject subset = json;
        subset.insert(kClips, *it);
        place(files, preservedPaths, it.key() + name, projdir::canonicalJson(subset));
    }
}

void applyPreserved(PartSet &files, const PreservedParts &preserved)
{
    const Layout layout = layoutOf(files);
    QSet<QString> preservedPaths;
    for (const PreservedPart &part : preserved.parts) {
        const auto ours = part.slot.isEmpty() ? layout.bySlot.cend() : layout.bySlot.constFind(part.slot);
        const bool written = ours != layout.bySlot.cend();
        const bool unchanged = written ? digestOf(ours->type, ours->json) == part.baseline : part.baseline.isEmpty();
        if (!part.skipped && !unchanged)
            continue;
        if (written && unchanged) {
            // Ours holds nothing new, so only the original is written.
            files.remove(ours->path);
            if (!part.skipped) {
                place(files, preservedPaths, ours->path, refreshed(part, ours->json));
                continue;
            }
        }
        if (part.trackId.isEmpty())
            place(files, preservedPaths, part.path, part.bytes);
        else
            placeWithTrack(files, preservedPaths, layout, part);
    }
}

} // namespace

QString trackDirName(int index, int count, const QString &type, const QString &name)
{
    const int width = qMax(2, int(QString::number(count).size()));
    QString out = QStringLiteral("%1-%2").arg(index + 1, width, 10, QLatin1Char('0'))
                      .arg(projdir::slugify(type.isEmpty() ? QStringLiteral("track") : type));
    const QString slug = projdir::slugify(name);
    if (!slug.isEmpty())
        out += QLatin1Char('-') + slug;
    return out;
}

QStringList sequenceDirs(const QStringList &sequenceIds)
{
    QStringList dirs;
    for (const QString &id : sequenceIds) {
        QString slug = projdir::slugify(id);
        if (slug.isEmpty())
            slug = QStringLiteral("sequence");
        QString dir = QStringLiteral("sequences/") + slug;
        for (int n = 2; dirs.contains(dir); ++n)
            dir = QStringLiteral("sequences/%1-%2").arg(slug).arg(n);
        dirs.append(dir);
    }
    return dirs;
}

QMap<QString, QByteArray> splitTrack(QJsonObject track, const QString &dir, const SplitOptions &options)
{
    QList<QJsonObject> clips;
    for (const QJsonValue &v : track.value(kClips).toArray())
        clips.append(v.toObject());
    if (options.forFolder) {
        std::stable_sort(clips.begin(), clips.end(), [](const QJsonObject &a, const QJsonObject &b) {
            return a.value(QStringLiteral("timelineStartUs")).toDouble()
                < b.value(QStringLiteral("timelineStartUs")).toDouble();
        });
    }

    QJsonArray cores;
    QMap<QString, QJsonObject> features; // feature -> clip id -> entry
    QSet<QString> seen;
    for (const QJsonObject &clip : std::as_const(clips)) {
        QMap<QString, QJsonObject> entries;
        QJsonObject core = splitClip(clip, &entries);
        relativize(core, options.rootDir);
        const QString id = idOf(core);
        // A feature file finds a clip by its id, so without one of its own the clip keeps its keys inline.
        const bool shared = id.isEmpty() || seen.contains(id);
        seen.insert(id);
        for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
            if (!shared) {
                features[it.key()].insert(id, *it);
                continue;
            }
            for (auto key = it->constBegin(); key != it->constEnd(); ++key)
                core.insert(key.key(), key.value());
        }
        cores.append(core);
    }
    track.insert(kClips, cores);

    QMap<QString, QByteArray> files;
    const auto add = [&](const QString &type, const QJsonObject &part) {
        const QString name = type + QStringLiteral(".json");
        files.insert(name, partBytes(type, dir + QLatin1Char('/') + name, part, options));
    };
    add(QStringLiteral("track"), track);
    for (auto it = features.constBegin(); it != features.constEnd(); ++it)
        add(it.key(), {{kClips, *it}});
    return files;
}

PartSet splitDocument(const QJsonObject &doc, const SplitOptions &options)
{
    PartSet files;
    const auto put = [&](const QString &type, const QString &path, const QJsonObject &part) {
        files.insert(path, partBytes(type, path, part, options));
    };
    const auto putTracks = [&](const QJsonArray &tracks, const QString &parent) {
        for (int i = 0; i < tracks.size(); ++i) {
            const QJsonObject track = tracks.at(i).toObject();
            const QString dir = parent + QLatin1Char('/')
                + trackDirName(i, int(tracks.size()), track.value(QStringLiteral("type")).toString(),
                               track.value(QStringLiteral("name")).toString());
            const auto parts = splitTrack(track, dir, options);
            for (auto it = parts.constBegin(); it != parts.constEnd(); ++it)
                files.insert(dir + QLatin1Char('/') + it.key(), it.value());
        }
    };

    QJsonObject project = doc;
    for (const char *key : {"version", "assets", "binFolders", "tracks", "bookmarks", "sequences", "guides", "session",
                            "recovery", "rhythm", "beatSourceClipId"})
        project.remove(QLatin1String(key));
    put(QStringLiteral("project"), QStringLiteral("project.json"), project);

    QJsonArray assetOrder;
    QSet<QString> usedNames;
    for (const QJsonValue &v : doc.value(QStringLiteral("assets")).toArray()) {
        QJsonObject asset = v.toObject();
        const QString id = idOf(asset);
        assetOrder.append(id);
        if (const QJsonValue transcript = asset.take(QStringLiteral("transcript")); transcript.isObject())
            put(QStringLiteral("transcript"), QStringLiteral("transcripts/%1.json").arg(projdir::safeId(id)),
                transcript.toObject());
        relativize(asset, options.rootDir);
        QString name = projdir::safeId(id);
        const QString slug = projdir::slugify(asset.value(QStringLiteral("name")).toString());
        if (!slug.isEmpty())
            name += QLatin1Char('-') + slug;
        QString candidate = name;
        for (int n = 2; usedNames.contains(candidate); ++n)
            candidate = QStringLiteral("%1~%2").arg(name).arg(n);
        usedNames.insert(candidate);
        put(QStringLiteral("asset"), QStringLiteral("assets/%1.json").arg(candidate), asset);
    }
    put(QStringLiteral("bin"), QStringLiteral("bin.json"),
        {{QStringLiteral("assetOrder"), assetOrder},
         {QStringLiteral("folders"), doc.value(QStringLiteral("binFolders")).toArray()}});
    put(QStringLiteral("markers"), QStringLiteral("markers.json"),
        {{QStringLiteral("markers"), doc.value(QStringLiteral("bookmarks")).toArray()}});
    if (doc.contains(QStringLiteral("rhythm")) || doc.contains(QStringLiteral("beatSourceClipId")))
        put(QStringLiteral("rhythm"), QStringLiteral("rhythm.json"),
            {{QStringLiteral("beatSourceClipId"), doc.value(QStringLiteral("beatSourceClipId")).toString()},
             {QStringLiteral("maps"), doc.value(QStringLiteral("rhythm")).toArray()}});
    for (const char *name : {"guides", "session", "recovery"}) {
        const QString type = QLatin1String(name);
        if (doc.contains(type))
            put(type, type + QStringLiteral(".json"), doc.value(type).toObject());
    }

    putTracks(doc.value(QStringLiteral("tracks")).toArray(), kMainTracks);
    QList<QJsonObject> sequences;
    for (const QJsonValue &v : doc.value(QStringLiteral("sequences")).toArray())
        sequences.append(v.toObject());
    std::sort(sequences.begin(), sequences.end(),
              [](const QJsonObject &a, const QJsonObject &b) { return idOf(a) < idOf(b); });
    QStringList ids;
    for (const QJsonObject &sequence : std::as_const(sequences))
        ids.append(idOf(sequence));
    const QStringList dirs = sequenceDirs(ids);
    for (int i = 0; i < sequences.size(); ++i) {
        put(QStringLiteral("sequence"), dirs.at(i) + QStringLiteral("/sequence.json"), {{QStringLiteral("id"), ids.at(i)}});
        putTracks(sequences.at(i).value(QStringLiteral("tracks")).toArray(), dirs.at(i) + QStringLiteral("/tracks"));
    }

    if (options.preserved && !options.preserved->isEmpty())
        applyPreserved(files, *options.preserved);
    return files;
}

void recordBaseline(PreservedParts &preserved, const PartSet &ours)
{
    const Layout layout = layoutOf(ours);
    for (PreservedPart &part : preserved.parts) {
        part.baseline.clear();
        if (part.besideOurs)
            continue;
        if (const auto it = layout.bySlot.constFind(part.slot); !part.slot.isEmpty() && it != layout.bySlot.cend())
            part.baseline = digestOf(it->type, it->json);
    }
}

namespace {

struct ReadPart
{
    QString path;
    QString type;
    int version = 0;
    QJsonObject json;
};

struct TrackGroup
{
    std::optional<ReadPart> track;
    bool sawTrack = false;
    QList<ReadPart> features;
    QList<PreservedPart> preserved;
};

class Joiner
{
public:
    Joiner(const PartSet &parts, const JoinOptions &options)
        : m_parts(parts), m_options(options), m_table(tableOf(options.table))
    {
    }

    JoinedDocument run()
    {
        QMap<QString, TrackGroup> trackDirs;
        QMap<QString, QList<ReadPart>> singles;
        QList<ReadPart> assets;
        QMap<QString, ReadPart> sequences; // directory -> part
        for (auto it = m_parts.constBegin(); it != m_parts.constEnd(); ++it) {
            const QString &path = it.key();
            if (path.startsWith(QLatin1String("history/")))
                continue;
            const QString dir = trackDirOf(path);
            TrackGroup *group = dir.isEmpty() ? nullptr : &trackDirs[dir];
            if (group && partTypeForPath(path) == QLatin1String("track"))
                group->sawTrack = m_out.sawTrack = true;
            const std::optional<ReadPart> part = read(path, it.value(), group ? &group->preserved : &m_out.preserved.parts);
            if (!part)
                continue;
            if (!group)
                m_readSlots.insert(partSlot(part->type, path, part->json, {}));
            if (group) {
                if (part->type == QLatin1String("track"))
                    group->track = part;
                else
                    group->features.append(*part);
            } else if (part->type == QLatin1String("asset")) {
                assets.append(*part);
            } else if (part->type == QLatin1String("transcript")) {
                m_out.transcripts.append({part->path, part->json});
            } else if (part->type == QLatin1String("sequence")) {
                sequences.insert(sequenceDirOf(path), *part);
            } else {
                singles[part->type].append(*part);
            }
        }

        joinSingles(singles);
        joinAssets(assets, singles);

        QMap<QString, QStringList> dirsBySequence;
        for (auto it = trackDirs.constBegin(); it != trackDirs.constEnd(); ++it)
            dirsBySequence[sequenceDirOf(it.key())].append(it.key());
        for (auto it = sequences.constBegin(); it != sequences.constEnd(); ++it)
            dirsBySequence[it.key()];
        for (auto it = dirsBySequence.begin(); it != dirsBySequence.end(); ++it) {
            std::sort(it->begin(), it->end(), [](const QString &a, const QString &b) {
                return naturalLess(fileNameOf(a), fileNameOf(b));
            });
            QString sequenceId;
            if (!it.key().isEmpty()) {
                if (const auto part = sequences.constFind(it.key()); part != sequences.cend()) {
                    sequenceId = idOf(part->json);
                } else {
                    // The ids Drift makes are their own directory name, so the clips that play it still do.
                    sequenceId = fileNameOf(it.key());
                    const QString path = it.key() + QStringLiteral("/sequence.json");
                    if (!m_parts.contains(path))
                        issue(JoinIssue::Kind::Damaged, path, QStringLiteral("sequence.json is missing"));
                }
            }
            QList<JoinedTrack> tracks;
            for (const QString &dir : std::as_const(*it))
                joinTrack(dir, trackDirs[dir], sequenceId, &tracks);
            if (it.key().isEmpty())
                m_out.tracks = tracks;
            else
                m_out.sequences.append({sequenceId, tracks});
        }
        std::sort(m_out.sequences.begin(), m_out.sequences.end(),
                  [](const JoinedSequence &a, const JoinedSequence &b) { return a.id < b.id; });
        for (PreservedPart &part : m_out.preserved.parts)
            part.besideOurs = part.skipped && m_readSlots.contains(part.slot);
        return m_out;
    }

private:
    void issue(JoinIssue::Kind kind, const QString &path, const QString &message, const QString &clipId = {})
    {
        JoinIssue out;
        out.kind = kind;
        out.path = path;
        out.clipId = clipId;
        out.message = message;
        m_out.issues.append(out);
    }

    // One part, migrated or reduced to our version and without reserved keys. What is not for us goes to
    // `preserved`.
    std::optional<ReadPart> read(const QString &path, const QByteArray &bytes, QList<PreservedPart> *preserved)
    {
        const bool ownPath = !partTypeForPath(path).isEmpty();
        // Files of the user's own in a project folder stay where they are, unless their directory moves.
        const bool ignorable = m_options.forFolder && !ownPath && trackDirOf(path).isEmpty();
        const auto keep = [&](const QString &type, bool skipped, const QJsonObject &json) {
            PreservedPart part;
            part.path = path;
            part.type = type;
            part.bytes = bytes;
            part.skipped = skipped;
            if (findPartType(m_table, type))
                part.slot = partSlot(type, path, json, {});
            preserved->append(part);
        };

        QJsonValue value;
        projdir::Problem problem;
        const bool parsed = projdir::parseJsonFile(path, bytes, &value, &problem);
        if (!parsed || !value.isObject()) {
            if (!ownPath) {
                if (!ignorable)
                    keep({}, true, {});
                return std::nullopt;
            }
            issue(JoinIssue::Kind::Damaged, path, parsed ? QStringLiteral("Expected a JSON object") : problem.message);
            if (!parsed) {
                m_out.issues.last().line = problem.line;
                m_out.issues.last().column = problem.column;
            }
            return std::nullopt;
        }

        ReadPart part;
        part.path = path;
        part.json = value.toObject();
        const PartHeader header = partHeader(m_table, path, part.json);
        part.type = header.type;
        part.version = header.version;
        switch (header.state) {
        case PartHeader::State::Damaged:
            issue(JoinIssue::Kind::Damaged, path, QStringLiteral("$type or $version is not valid here"));
            return std::nullopt;
        case PartHeader::State::Unknown:
            if (!ignorable) {
                keep({}, true, {});
                issue(m_options.forFolder ? JoinIssue::Kind::Warning : JoinIssue::Kind::Newer, path,
                      QStringLiteral("Not something this version of Drift knows; it is kept as it is"));
            }
            return std::nullopt;
        case PartHeader::State::Newer:
            return newer(part, keep);
        case PartHeader::State::Tolerant: {
            const QJsonObject original = part.json;
            removeReservedKeys(part.json);
            auto known = tolerantPart(part.type, part.json);
            if (!known)
                return newer(part, keep);
            part.json = *known;
            keep(part.type, false, original);
            return part;
        }
        case PartHeader::State::Sound:
            break;
        }
        migratePart(*findPartType(m_table, part.type), part.version, part.json);
        removeReservedKeys(part.json);
        return part;
    }

    template <class Keep>
    std::nullopt_t newer(const ReadPart &part, const Keep &keep)
    {
        const bool essential = findPartType(m_table, part.type)->essential;
        keep(part.type, true, part.json);
        issue(essential ? JoinIssue::Kind::Refused : JoinIssue::Kind::Newer, part.path,
              QStringLiteral("Saved by a newer version of Drift"));
        return std::nullopt;
    }

    void joinSingles(const QMap<QString, QList<ReadPart>> &singles)
    {
        // Beside a part of a newer Drift there may be an older one ("markers.v1.json").
        const auto newestPart = [&](const char *type) -> std::optional<ReadPart> {
            const QList<ReadPart> found = singles.value(QLatin1String(type));
            if (found.isEmpty())
                return std::nullopt;
            return *std::max_element(found.begin(), found.end(),
                                     [](const ReadPart &a, const ReadPart &b) { return a.version < b.version; });
        };
        const auto newest = [&](const char *type) -> std::optional<QJsonObject> {
            const auto part = newestPart(type);
            return part ? std::optional(part->json) : std::nullopt;
        };
        // These have other key names than the project object, so their keys are checked here and not by its reader.
        const auto checked = [&](const char *type, const QHash<QString, QJsonValue::Type> &keys) -> std::optional<QJsonObject> {
            const auto part = newestPart(type);
            if (!part)
                return std::nullopt;
            for (auto it = part->json.constBegin(); it != part->json.constEnd(); ++it) {
                if (keys.value(it.key(), QJsonValue::Undefined) != it->type()) {
                    issue(JoinIssue::Kind::Damaged, part->path, QStringLiteral("\"%1\" is not valid here").arg(it.key()));
                    return std::nullopt;
                }
            }
            return part->json;
        };
        if (const auto project = newest("project")) {
            m_out.project = *project;
            m_out.hasProject = true;
        }
        if (const auto bin = checked("bin", {{QStringLiteral("assetOrder"), QJsonValue::Array}, {QStringLiteral("folders"), QJsonValue::Array}}))
            m_out.bin.insert(QStringLiteral("binFolders"), bin->value(QStringLiteral("folders")).toArray());
        if (const auto markers = checked("markers", {{QStringLiteral("markers"), QJsonValue::Array}}))
            m_out.markers.insert(QStringLiteral("bookmarks"), markers->value(QStringLiteral("markers")).toArray());
        if (const auto rhythm = checked("rhythm", {{QStringLiteral("beatSourceClipId"), QJsonValue::String}, {QStringLiteral("maps"), QJsonValue::Array}})) {
            const QJsonArray maps = rhythm->value(QStringLiteral("maps")).toArray();
            if (!maps.isEmpty())
                m_out.rhythm.insert(QStringLiteral("rhythm"), maps);
            const QString beat = rhythm->value(QStringLiteral("beatSourceClipId")).toString();
            if (!beat.isEmpty())
                m_out.rhythm.insert(QStringLiteral("beatSourceClipId"), beat);
        }
        m_out.guides = newest("guides");
        m_out.session = newest("session");
        m_out.recovery = newest("recovery");
    }

    // Order from bin.json; files it does not list (added by hand) follow in file-name order.
    void joinAssets(QList<ReadPart> assets, const QMap<QString, QList<ReadPart>> &singles)
    {
        std::stable_sort(assets.begin(), assets.end(), [](const ReadPart &a, const ReadPart &b) {
            return naturalLess(fileNameOf(a.path), fileNameOf(b.path));
        });
        QStringList order;
        for (const ReadPart &bin : singles.value(QStringLiteral("bin"))) {
            for (const QJsonValue &id : bin.json.value(QStringLiteral("assetOrder")).toArray())
                order.append(id.toString());
        }
        QHash<QString, JoinedPart> byId;
        for (ReadPart &asset : assets) {
            absolutize(asset.json, m_options.rootDir);
            const QString id = idOf(asset.json);
            byId.insert(id, {asset.path, asset.json});
            order.append(id);
        }
        order.removeDuplicates();
        for (const QString &id : std::as_const(order)) {
            if (const auto it = byId.constFind(id); it != byId.cend())
                m_out.assets.append(*it);
        }
    }

    void joinTrack(const QString &dir, TrackGroup &group, const QString &sequenceId, QList<JoinedTrack> *tracks)
    {
        const QString trackPath = dir + QStringLiteral("/track.json");
        if (!group.track) {
            // Said already when the part is there but cannot be read.
            if (!group.sawTrack && !group.features.isEmpty())
                issue(m_options.forFolder ? JoinIssue::Kind::Warning : JoinIssue::Kind::Damaged, trackPath,
                      QStringLiteral("track.json is missing"));
            return;
        }
        JoinedTrack out;
        out.dir = dir;
        out.settings = group.track->json;
        const QString trackId = idOf(out.settings);
        for (PreservedPart &part : group.preserved) {
            part.sequenceId = sequenceId;
            part.trackId = trackId;
            if (!part.slot.isEmpty())
                part.slot = partSlot(part.type, part.path, {}, trackKey(sequenceId, trackId));
            m_out.preserved.parts.append(part);
        }

        const QJsonArray cores = out.settings.take(kClips).toArray();
        QHash<QString, int> byId; // the first clip with an id; feature entries are for that one
        for (const QJsonValue &core : cores) {
            if (!core.isObject()) {
                issue(JoinIssue::Kind::Damaged, trackPath, QStringLiteral("A clip is not a JSON object"));
                continue;
            }
            const QString id = idOf(core.toObject());
            if (!id.isEmpty() && !byId.contains(id))
                byId.insert(id, int(out.clips.size()));
            out.clips.append(core.toObject());
        }

        const QList<QJsonObject> inlineClips = out.clips;
        std::stable_sort(group.features.begin(), group.features.end(),
                         [](const ReadPart &a, const ReadPart &b) { return a.version < b.version; });
        for (const ReadPart &feature : std::as_const(group.features))
            m_readSlots.insert(partSlot(feature.type, feature.path, {}, trackKey(sequenceId, trackId)));
        for (const ReadPart &feature : std::as_const(group.features))
            joinFeature(feature, byId, inlineClips, &out);

        for (QJsonObject &clip : out.clips) {
            absolutize(clip, m_options.rootDir);
            makePlaceholder(clip, out.settings, trackPath);
        }
        tracks->append(out);
    }

    void joinFeature(const ReadPart &part, const QHash<QString, int> &byId, const QList<QJsonObject> &inlineClips,
                     JoinedTrack *track)
    {
        const QStringList &keys = findClipFeature(part.type)->keys;
        const QJsonValue clips = part.json.value(kClips);
        if (!clips.isObject() || part.json.size() != 1) {
            issue(JoinIssue::Kind::Damaged, part.path, QStringLiteral("Expected only a \"clips\" object"));
            return;
        }
        const QJsonObject entries = clips.toObject();
        for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
            const int index = byId.value(it.key(), -1);
            if (index < 0) {
                issue(JoinIssue::Kind::Warning, part.path, QStringLiteral("No clip on this track has the id \"%1\"").arg(it.key()),
                      it.key());
                continue;
            }
            const QJsonObject entry = it->toObject();
            QString wrong = it->isObject() ? QString() : QStringLiteral("Expected an object for clip \"%1\"").arg(it.key());
            for (auto key = entry.constBegin(); key != entry.constEnd() && wrong.isEmpty(); ++key) {
                if (!keys.contains(key.key()))
                    wrong = QStringLiteral("Unknown key \"%1\" for clip \"%2\"").arg(key.key(), it.key());
                else if (m_options.forFolder && inlineClips.at(index).contains(key.key()))
                    wrong = QStringLiteral("\"%1\" of clip \"%2\" is in track.json too").arg(key.key(), it.key());
            }
            if (!wrong.isEmpty()) {
                issue(JoinIssue::Kind::Damaged, part.path, wrong, it.key());
                continue;
            }
            for (auto key = entry.constBegin(); key != entry.constEnd(); ++key)
                track->clips[index].insert(key.key(), key.value());
        }
    }

    // A clip type or adjustment kind of a newer Drift: a disabled clip of a type the track takes, locked the
    // way a script's clip is, that keeps the JSON it came from.
    void makePlaceholder(QJsonObject &clip, const QJsonObject &track, const QString &trackPath)
    {
        const QJsonValue type = clip.value(QStringLiteral("type"));
        const QJsonValue kind = clip.value(QStringLiteral("adjustmentKind"));
        const bool unknownType = type.isString() && !isKnownClipType(type.toString());
        const bool unknownKind = kind.isString() && !isKnownAdjustmentKind(kind.toString());
        if (!unknownType && !unknownKind)
            return;
        QJsonObject placeholder;
        for (const char *name : {"id", "name", "label", "timelineStartUs", "timelineDurationUs", "srcInUs", "srcOutUs",
                                 "assetId", "path", "linkId", "linkedClipId"}) {
            const QString key = QLatin1String(name);
            if (clip.contains(key))
                placeholder.insert(key, clip.value(key));
        }
        const QString trackType = track.value(QStringLiteral("type")).toString();
        placeholder.insert(QStringLiteral("type"), isKnownClipType(trackType) ? trackType : QStringLiteral("video"));
        const QString scope = track.value(QStringLiteral("adjustmentScope")).toString();
        if (scope == QLatin1String("range"))
            placeholder.insert(QStringLiteral("adjustmentKind"), QStringLiteral("transform"));
        else if (scope == QLatin1String("camera") || scope == QLatin1String("light"))
            placeholder.insert(QStringLiteral("adjustmentKind"), scope);
        placeholder.insert(QStringLiteral("enabled"), false);
        placeholder.insert(QStringLiteral("generatedBy"),
                           QStringLiteral("unsupported:") + (unknownType ? type : kind).toString());
        placeholder.insert(QStringLiteral("unsupported"), clip);
        clip = placeholder;
        issue(m_options.forFolder ? JoinIssue::Kind::Warning : JoinIssue::Kind::Newer, trackPath,
              QStringLiteral("Clip \"%1\" is of a type this version of Drift does not know").arg(idOf(clip)), idOf(clip));
    }

    const PartSet &m_parts;
    const JoinOptions &m_options;
    const PartTable &m_table;
    QSet<QString> m_readSlots;
    JoinedDocument m_out;
};

} // namespace

bool JoinedDocument::refused() const
{
    return std::any_of(issues.begin(), issues.end(),
                       [](const JoinIssue &issue) { return issue.kind == JoinIssue::Kind::Refused; });
}

QJsonObject JoinedDocument::toDoc() const
{
    QJsonObject doc = project;
    for (const QJsonObject *more : {&bin, &markers, &rhythm}) {
        for (auto it = more->constBegin(); it != more->constEnd(); ++it)
            doc.insert(it.key(), it.value());
    }
    for (const char *key : {"binFolders", "bookmarks"}) {
        if (!doc.contains(QLatin1String(key)))
            doc.insert(QLatin1String(key), QJsonArray());
    }
    if (guides)
        doc.insert(QStringLiteral("guides"), *guides);

    QHash<QString, QJsonObject> transcriptByStem;
    for (const JoinedPart &transcript : transcripts)
        transcriptByStem.insert(stemOf(transcript.path), transcript.json);
    QJsonArray assetArray;
    for (const JoinedPart &part : assets) {
        QJsonObject asset = part.json;
        if (const auto it = transcriptByStem.constFind(projdir::safeId(idOf(asset))); it != transcriptByStem.cend())
            asset.insert(QStringLiteral("transcript"), *it);
        assetArray.append(asset);
    }
    doc.insert(QStringLiteral("assets"), assetArray);

    const auto trackArray = [](const QList<JoinedTrack> &list) {
        QJsonArray out;
        for (const JoinedTrack &track : list) {
            QJsonObject object = track.settings;
            QJsonArray clips;
            for (const QJsonObject &clip : track.clips)
                clips.append(clip);
            object.insert(kClips, clips);
            out.append(object);
        }
        return out;
    };
    doc.insert(QStringLiteral("tracks"), trackArray(tracks));
    if (!sequences.isEmpty()) {
        QJsonArray out;
        for (const JoinedSequence &sequence : sequences)
            out.append(QJsonObject{{QStringLiteral("id"), sequence.id}, {QStringLiteral("tracks"), trackArray(sequence.tracks)}});
        doc.insert(QStringLiteral("sequences"), out);
    }
    return doc;
}

JoinedDocument joinDocument(const PartSet &parts, const JoinOptions &options)
{
    return Joiner(parts, options).run();
}

} // namespace drift::parts
