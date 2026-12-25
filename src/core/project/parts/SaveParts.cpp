#include "core/project/parts/SaveParts.h"

#include "core/project/folder/ProjectFolder.h"
#include "core/project/parts/PartValues.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

namespace drift::parts {

namespace {

const QString kSteps = QStringLiteral("history/steps.json");

QString objectPath(const QString &hash)
{
    return QStringLiteral("history/objects/%1.json").arg(hash);
}

QString sha256(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

QJsonObject parsed(const QByteArray &bytes)
{
    return QJsonDocument::fromJson(bytes).object();
}

// --- writing ---

// Undo states are nearly equal projects, so what one shares with an earlier one is not split again.
class HistoryWriter
{
public:
    HistoryWriter(PartSet &files, const SplitOptions &options) : m_files(files), m_options(options) {}

    void write(const json::wire::HistoryDoc &history, const PartTable &table)
    {
        QJsonArray states;
        for (const ProjectDoc &state : history.states)
            states.append(stateMap(state));
        QJsonArray steps;
        for (const json::wire::HistoryStep &step : history.steps) {
            steps.append(QJsonObject{{QStringLiteral("before"), step.before},
                                     {QStringLiteral("after"), step.after},
                                     {QStringLiteral("text"), step.text}});
        }
        m_files.insert(kSteps, projdir::canonicalJson(QJsonObject{
                                   {QStringLiteral("$type"), QStringLiteral("history")},
                                   {QStringLiteral("$version"), findPartType(table, QStringLiteral("history"))->version},
                                   {QStringLiteral("index"), history.index},
                                   {QStringLiteral("states"), states},
                                   {QStringLiteral("steps"), steps},
                               }));
    }

private:
    using Hashes = QList<QPair<QString, QString>>; // path or file name -> object hash

    Hashes store(const QMap<QString, QByteArray> &parts)
    {
        Hashes out;
        for (auto it = parts.constBegin(); it != parts.constEnd(); ++it) {
            const QString hash = sha256(*it);
            m_files.insert(objectPath(hash), *it);
            out.append({it.key(), hash});
        }
        return out;
    }

    void addTracks(QJsonObject &state, const QList<Track> &tracks, const QString &parent)
    {
        for (int i = 0; i < tracks.size(); ++i) {
            const Track &track = tracks.at(i);
            const QByteArray bytes = trackBytes(track);
            auto it = m_tracks.constFind(bytes);
            if (it == m_tracks.cend())
                it = m_tracks.insert(bytes, store(splitTrack(parsed(bytes), {}, m_options)));
            const QString dir = parent + QLatin1Char('/')
                + trackDirName(i, int(tracks.size()), trackTypeToString(track.type), track.name) + QLatin1Char('/');
            for (const auto &[name, hash] : *it)
                state.insert(dir + name, hash);
        }
    }

    QJsonObject stateMap(ProjectDoc doc)
    {
        QJsonObject state;
        addTracks(state, doc.tracks, QStringLiteral("timeline/tracks"));
        QStringList ids;
        for (const Sequence &sequence : std::as_const(doc.sequences))
            ids.append(sequence.id);
        const QStringList dirs = sequenceDirs(ids);
        for (int i = 0; i < doc.sequences.size(); ++i)
            addTracks(state, doc.sequences.at(i).tracks, dirs.at(i) + QStringLiteral("/tracks"));

        doc.tracks.clear();
        for (Sequence &sequence : doc.sequences)
            sequence.tracks.clear();
        const QByteArray rest = projectDocBytes(doc);
        auto it = m_rests.constFind(rest);
        if (it == m_rests.cend())
            it = m_rests.insert(rest, store(splitDocument(parsed(rest), m_options)));
        for (const auto &[path, hash] : *it)
            state.insert(path, hash);
        return state;
    }

    PartSet &m_files;
    const SplitOptions &m_options;
    QHash<QByteArray, Hashes> m_tracks;
    QHash<QByteArray, Hashes> m_rests;
};

// --- reading ---

class Reader
{
public:
    explicit Reader(const PartTable *table) : m_table(table) {}

    LoadReport report;
    // Read once per content: a state of the undo history repeats most of the one before.
    QHash<QByteArray, std::optional<Track>> *trackCache = nullptr;

    ProjectDoc project(const JoinedDocument &joined, const QString &name, const QString &id)
    {
        ProjectDoc doc;
        bool lost = !joined.hasProject;
        if (joined.hasProject) {
            if (auto read = readProjectJson(joined.project)) {
                doc = std::move(*read);
            } else {
                lose(QStringLiteral("project.json"), {}, read.error());
                lost = true;
            }
        }
        if (lost) {
            doc.id = id;
            if (!name.isEmpty())
                doc.projectName = name;
        }
        doc.assets.clear();
        doc.tracks.clear();
        doc.sequences.clear();
        if (const auto bin = section(joined.bin, "bin"))
            doc.binFolders = bin->binFolders;
        if (const auto markers = section(joined.markers, "markers"))
            doc.bookmarks = markers->bookmarks;
        if (const auto rhythm = section(joined.rhythm, "rhythm")) {
            doc.rhythm = rhythm->rhythm;
            doc.beatSourceClipId = rhythm->beatSourceClipId;
        }

        QHash<QString, const JoinedPart *> transcripts;
        for (const JoinedPart &part : joined.transcripts)
            transcripts.insert(part.path, &part);
        for (const JoinedPart &part : joined.assets) {
            auto asset = readAssetJson(part.json);
            if (!asset) {
                lose(part.path, {}, asset.error());
                continue;
            }
            const QString path = QStringLiteral("transcripts/%1.json").arg(projdir::safeId(asset->asset.id));
            if (const JoinedPart *transcript = transcripts.value(path)) {
                if (auto read = readTranscriptJson(transcript->json))
                    asset->transcript = std::move(*read);
                else
                    lose(path, {}, read.error());
            }
            doc.assets.append(std::move(*asset));
        }

        doc.tracks = tracks(joined.tracks);
        for (const JoinedSequence &from : joined.sequences) {
            Sequence sequence;
            sequence.id = from.id;
            sequence.tracks = tracks(from.tracks);
            doc.sequences.append(std::move(sequence));
        }
        return doc;
    }

    std::optional<json::wire::SessionDoc> session(const JoinedDocument &joined)
    {
        std::optional<json::wire::SessionDoc> out;
        if (joined.session) {
            if (auto read = readSessionJson(*joined.session))
                out = std::move(*read);
            else
                lose(QStringLiteral("session.json"), {}, read.error());
        }
        if (joined.guides) {
            if (auto read = readGuidesJson(*joined.guides)) {
                if (!out)
                    out.emplace();
                out->guides = std::move(*read);
            } else {
                lose(QStringLiteral("guides.json"), {}, read.error());
            }
        }
        return out;
    }

    void lose(const QString &path, const QString &clipId, const QString &why)
    {
        qWarning().noquote() << "project part" << path << clipId << "is damaged:" << why;
        const QString entry = clipId.isEmpty() ? path : path + QLatin1Char('#') + clipId;
        if (!report.lost.contains(entry))
            report.lost.append(entry);
    }

    void take(const QList<JoinIssue> &issues)
    {
        for (const JoinIssue &issue : issues) {
            if (issue.kind == JoinIssue::Kind::Damaged) {
                lose(issue.path, issue.clipId, issue.message);
            } else if (issue.kind == JoinIssue::Kind::Newer) {
                const QString entry =
                    issue.clipId.isEmpty() ? issue.path : issue.path + QLatin1Char('#') + issue.clipId;
                if (!report.newer.contains(entry))
                    report.newer.append(entry);
            }
        }
    }

    // Nothing in the part is wrong for this build, beyond its JSON being well formed.
    bool isSound(const QString &path, const QByteArray &bytes) const
    {
        Reader probe(m_table);
        PartSet one{{path, bytes}};
        const QString dir = trackDirOf(path);
        const bool feature = !dir.isEmpty() && partTypeForPath(path) != QLatin1String("track");
        if (feature) {
            // Its entries need clips to belong to.
            QJsonArray clips;
            const QJsonObject entries = parsed(bytes).value(QStringLiteral("clips")).toObject();
            for (const QString &id : entries.keys())
                clips.append(QJsonObject{{QStringLiteral("id"), id}});
            one.insert(dir + QStringLiteral("/track.json"),
                       QJsonDocument(QJsonObject{{QStringLiteral("id"), QStringLiteral("t")}, {QStringLiteral("clips"), clips}}).toJson());
        }
        const JoinedDocument joined = joinDocument(one, {.rootDir = {}, .forFolder = false, .table = m_table});
        probe.take(joined.issues);
        (void)probe.project(joined, {}, {});
        (void)probe.session(joined);
        const QString sequence = path.startsWith(QLatin1String("sequences/"))
            ? path.section(QLatin1Char('/'), 0, 1) + QStringLiteral("/sequence.json")
            : QString();
        probe.report.lost.removeIf([&](const QString &lost) { return lost == sequence && path != sequence; });
        return probe.report.lost.isEmpty();
    }

private:
    std::optional<ProjectDoc> section(const QJsonObject &from, const char *type)
    {
        if (from.isEmpty())
            return std::nullopt;
        auto read = readProjectJson(from);
        if (!read) {
            lose(QLatin1String(type) + QStringLiteral(".json"), {}, read.error());
            return std::nullopt;
        }
        return std::move(*read);
    }

    QList<Track> tracks(const QList<JoinedTrack> &from)
    {
        QList<Track> out;
        for (const JoinedTrack &track : from) {
            if (!trackCache) {
                if (auto read = this->track(track))
                    out.append(std::move(*read));
                continue;
            }
            QByteArray key = QJsonDocument(track.settings).toJson(QJsonDocument::Compact);
            for (const QJsonObject &clip : track.clips)
                key += QJsonDocument(clip).toJson(QJsonDocument::Compact);
            key = QCryptographicHash::hash(key, QCryptographicHash::Sha256);
            auto it = trackCache->constFind(key);
            if (it == trackCache->cend())
                it = trackCache->insert(key, this->track(track));
            if (*it)
                out.append(**it);
        }
        return out;
    }

    std::optional<Track> track(const JoinedTrack &from)
    {
        const QString path = from.dir + QStringLiteral("/track.json");
        auto read = readTrackJson(from.settings);
        if (!read) {
            // One bad transition should not take the track with it.
            QJsonObject settings = from.settings;
            QJsonArray good;
            bool dropped = false;
            for (const QJsonValue &transition : settings.take(QStringLiteral("transitions")).toArray()) {
                if (readTrackJson({{QStringLiteral("transitions"), QJsonArray{transition}}}))
                    good.append(transition);
                else
                    dropped = true;
            }
            settings.insert(QStringLiteral("transitions"), good);
            const QString why = read.error();
            read = readTrackJson(settings);
            lose(path, read && dropped ? QStringLiteral("transition") : QString(), why);
            if (!read)
                return std::nullopt;
        }
        QSet<QString> lostClips;
        for (const QJsonObject &json : from.clips) {
            if (auto clip = this->clip(json, from.dir))
                read->clips.append(std::move(*clip));
            else
                lostClips.insert(json.value(QStringLiteral("id")).toString());
        }
        read->transitions.removeIf([&](const Transition &transition) {
            return lostClips.contains(transition.fromClipId) || lostClips.contains(transition.toClipId);
        });
        return std::move(*read);
    }

    std::optional<Clip> clip(const QJsonObject &json, const QString &dir)
    {
        if (auto read = readClipJson(json))
            return std::move(*read);

        // Something in it is bad: read its core, then add the features that read on their own.
        const QString id = json.value(QStringLiteral("id")).toString();
        const QString trackPath = dir + QStringLiteral("/track.json");
        QJsonObject good;
        bool unknownKey = false;
        for (auto it = json.constBegin(); it != json.constEnd(); ++it) {
            if (clipCoreKeys().contains(it.key()) || it.key() == QLatin1String("unsupported"))
                good.insert(it.key(), it.value());
            else
                unknownKey = unknownKey || !featureOfKey(it.key());
        }
        if (const auto core = readClipJson(good); !core) {
            lose(trackPath, id, core.error());
            return std::nullopt;
        }
        if (unknownKey)
            lose(trackPath, id, QStringLiteral("unknown key"));
        for (const ClipFeature &feature : clipFeatures()) {
            QJsonObject entry;
            for (const QString &key : feature.keys) {
                if (json.contains(key))
                    entry.insert(key, json.value(key));
            }
            if (entry.isEmpty())
                continue;
            if (const auto read = readClipJson(entry); !read) {
                lose(dir + QLatin1Char('/') + feature.name + QStringLiteral(".json"), id, read.error());
                continue;
            }
            for (auto it = entry.constBegin(); it != entry.constEnd(); ++it)
                good.insert(it.key(), it.value());
        }
        auto read = readClipJson(good);
        if (!read) {
            lose(trackPath, id, read.error());
            return std::nullopt;
        }
        return std::move(*read);
    }

    const PartTable *m_table;
};

std::optional<StoredHistory> readHistory(const PartSet &parts, const PartTable *table, const QString &rootDir)
{
    const auto steps = parts.constFind(kSteps);
    if (steps == parts.cend())
        return std::nullopt;
    const auto drop = [](const QString &why) {
        qWarning().noquote() << "undo history dropped:" << why;
        return std::nullopt;
    };
    QJsonObject root = parsed(*steps);
    const PartTable &types = table ? *table : partTable();
    const PartHeader header = partHeader(types, kSteps, root);
    if (root.isEmpty() || header.state != PartHeader::State::Sound)
        return drop(QStringLiteral("steps.json cannot be read"));
    migratePart(*findPartType(types, QStringLiteral("history")), header.version, root);

    StoredHistory history;
    QHash<QString, bool> checked;
    QHash<QByteArray, std::optional<Track>> tracks;
    for (const QJsonValue &value : root.value(QStringLiteral("states")).toArray()) {
        PartSet state;
        const QJsonObject map = value.toObject();
        for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
            const QString hash = it->toString();
            const auto object = parts.constFind(objectPath(hash));
            if (object == parts.cend())
                return drop(QStringLiteral("a state is missing"));
            if (!checked.contains(hash) && sha256(*object) != hash)
                return drop(QStringLiteral("a state is damaged"));
            checked.insert(hash, true);
            state.insert(it.key(), *object);
        }
        const JoinedDocument joined = joinDocument(state, {.rootDir = rootDir, .forFolder = false, .table = table});
        Reader reader(table);
        reader.trackCache = &tracks;
        reader.take(joined.issues);
        const ProjectDoc doc = reader.project(joined, {}, {});
        if (joined.refused() || !joined.hasProject || !reader.report.lost.isEmpty())
            return drop(QStringLiteral("a state cannot be read"));
        auto project = Project::fromDoc(doc, Project::kCurrentVersion);
        if (!project)
            return drop(project.error());
        history.states.append(std::move(*project));
    }
    for (const QJsonValue &value : root.value(QStringLiteral("steps")).toArray()) {
        const QJsonObject step = value.toObject();
        const int before = step.value(QStringLiteral("before")).toInt(-1);
        const int after = step.value(QStringLiteral("after")).toInt(-1);
        if (before < 0 || before >= history.states.size() || after < 0 || after >= history.states.size())
            return drop(QStringLiteral("a step names no state"));
        history.steps.append({before, after, step.value(QStringLiteral("text")).toString()});
    }
    if (history.steps.isEmpty())
        return std::nullopt;
    history.index = qBound(0, root.value(QStringLiteral("index")).toInt(), int(history.steps.size()));
    return history;
}

QJsonObject saveDoc(const Project &project, const drift::SaveParts &save, const WriteOptions &options)
{
    QJsonObject doc = projectDocJson(project.toDoc(true));
    if (save.session) {
        QJsonObject session = sessionJson(*save.session);
        if (const QJsonValue guides = session.take(QStringLiteral("guides")); guides.isObject())
            doc.insert(QStringLiteral("guides"), guides);
        if (!options.forFolder)
            doc.insert(QStringLiteral("session"), session);
    }
    if (save.recovery && !options.forFolder)
        doc.insert(QStringLiteral("recovery"), recoveryJson(*save.recovery));
    return doc;
}

} // namespace

PartSet writeParts(const Project &project, const drift::SaveParts &save, const WriteOptions &options)
{
    SplitOptions split;
    split.rootDir = options.rootDir;
    split.forFolder = options.forFolder;
    split.preserved = options.preserved;
    split.table = options.table;
    PartSet files = splitDocument(saveDoc(project, save, options), split);
    if (options.includeHistory && !options.forFolder && save.history && !save.history->steps.empty()) {
        split.preserved = nullptr;
        HistoryWriter(files, split).write(*save.history, options.table ? *options.table : partTable());
    }
    return files;
}

Expected<LoadedParts> readParts(const PartSet &parts, const ReadOptions &options)
{
    Reader reader(options.table);

    // The first sound copy of each part.
    PartSet chosen = parts;
    for (auto it = options.mirror.constBegin(); it != options.mirror.constEnd(); ++it) {
        const auto main = parts.constFind(it.key());
        if (main != parts.cend() && (*main == *it || reader.isSound(it.key(), *main)))
            continue;
        if (reader.isSound(it.key(), *it)) {
            chosen.insert(it.key(), *it);
            reader.report.repaired.append(it.key());
        } else if (main == parts.cend()) {
            chosen.insert(it.key(), *it);
        }
    }
    bool trackMissing = false;
    for (const QString &path : options.damaged) {
        if (chosen.contains(path) || path.startsWith(QLatin1String("history/")))
            continue;
        reader.lose(path, {}, QStringLiteral("not in the file"));
        trackMissing = trackMissing || partTypeForPath(path) == QLatin1String("track");
    }

    const JoinedDocument joined =
        joinDocument(chosen, {.rootDir = options.rootDir, .forFolder = false, .table = options.table});
    if (joined.refused()) {
        return std::unexpected(QCoreApplication::translate(
            "Project", "This project was saved by a newer version of Drift. Update Drift to open it."));
    }
    reader.take(joined.issues);
    if (!joined.hasProject)
        reader.lose(QStringLiteral("project.json"), {}, QStringLiteral("not readable"));
    const ProjectDoc doc = reader.project(joined, options.projectName, options.projectId);
    bool anyTrack = !doc.tracks.isEmpty();
    for (const Sequence &sequence : doc.sequences)
        anyTrack = anyTrack || !sequence.tracks.isEmpty();
    // A sound project without any trace of a track is an empty timeline.
    if (!anyTrack && (joined.sawTrack || trackMissing || !joined.hasProject)) {
        return std::unexpected(QCoreApplication::translate("Project", "None of the tracks in this project file can be read."));
    }

    LoadedParts loaded;
    loaded.session = reader.session(joined);
    if (joined.recovery) {
        if (auto recovery = readRecoveryJson(*joined.recovery))
            loaded.recovery = std::move(*recovery);
        else
            reader.lose(QStringLiteral("recovery.json"), {}, recovery.error());
    }
    auto project = Project::fromDoc(doc, Project::kCurrentVersion);
    if (!project)
        return std::unexpected(project.error());
    loaded.project = std::move(*project);
    loaded.history = readHistory(chosen, options.table, options.rootDir);
    loaded.preserved = joined.preserved;
    if (!loaded.preserved.isEmpty()) {
        drift::SaveParts save;
        save.session = loaded.session;
        save.recovery = loaded.recovery;
        WriteOptions write;
        write.includeHistory = false;
        write.rootDir = options.rootDir;
        write.table = options.table;
        recordBaseline(loaded.preserved, writeParts(loaded.project, save, write));
    }
    loaded.report = reader.report;
    return loaded;
}

} // namespace drift::parts
