#pragma once

#include "core/base/Expected.h"
#include "core/project/BinFolder.h"
#include "core/project/media/MediaAsset.h"
#include "core/project/RhythmMap.h"
#include "core/project/Transcript.h"
#include "core/project/Track.h"
#include "core/text/TextShading.h"
#include "core/base/Time.h"

#include <QColor>
#include <QtCore/qobjectdefs.h>
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <initializer_list>
#include <optional>

namespace drift {

// QML and MCP read a bookmark as {seconds, label, color}, with color "" when unset.
struct Bookmark
{
    Q_GADGET
    Q_PROPERTY(double seconds READ seconds FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString color READ colorName FINAL)
public:
    TimeUs timeUs = 0;
    QString label;
    // Empty/invalid means the theme's own marker colour. Set, it tints this one flag, so a
    // timeline can be read in sections at a glance rather than as one undifferentiated row.
    QColor color;

    double seconds() const { return usToSeconds(timeUs); }
    // Empty when unset: the marker falls back to the theme colour rather than carrying a
    // resolved one, so a theme change recolours every uncoloured flag with it.
    QString colorName() const { return color.isValid() ? color.name() : QString(); }
    bool operator==(const Bookmark &) const = default;
};

// How the canvas area behind/around clips is filled.
enum class BackgroundKind { Color, Blur, Transparent };

struct Background
{
    static constexpr int minBlurScalePercent = 100;
    static constexpr int maxBlurScalePercent = 400;

    BackgroundKind kind = BackgroundKind::Color;
    QColor color = Qt::black;    // used when kind == Color
    double blurStrength = 20.0;  // px blur radius; used when kind == Blur
    int blurScalePercent = minBlurScalePercent;
};

inline QString backgroundKindToString(BackgroundKind kind)
{
    switch (kind) {
    case BackgroundKind::Blur:
        return QStringLiteral("blur");
    case BackgroundKind::Transparent:
        return QStringLiteral("transparent");
    case BackgroundKind::Color:
    default:
        return QStringLiteral("color");
    }
}

inline BackgroundKind backgroundKindFromString(const QString &kind)
{
    if (kind == QLatin1String("blur"))
        return BackgroundKind::Blur;
    if (kind == QLatin1String("transparent"))
        return BackgroundKind::Transparent;
    return BackgroundKind::Color;
}

// A track list that never shares its buffer with the list it was copied from.
//
// Project has value semantics on purpose: the undo stack and every edit path snapshot it by
// copy and then keep mutating the original — very often through a `Track &` or `Clip &` that
// was bound *before* the copy was taken. QList is copy-on-write, so a plain memberwise copy
// leaves both lists pointing at one buffer, and a write through such a reference bypasses
// QList's detach and lands in the snapshot as well as in the project. That silently broke undo
// for most clip edits: the "before" state was mutated into the "after" state, so undoing
// restored the value that had just been set.
//
// Detaching here, on the copy, is what fixes it: the copy gets its own buffers and the original
// keeps sole ownership of its, so references into the original stay valid *and* private. Two
// levels are needed and sufficient — the clip buffers are what those stale references point
// into, and everything below a Clip is reached through a detaching accessor at write time.
struct TrackList : QList<Track>
{
    using QList<Track>::QList;

    TrackList() = default;
    TrackList(const TrackList &other) : QList<Track>(other) { deepDetach(); }
    TrackList(const QList<Track> &other) : QList<Track>(other) { deepDetach(); }
    TrackList(TrackList &&) = default;

    TrackList &operator=(const TrackList &other)
    {
        QList<Track>::operator=(other);
        deepDetach();
        return *this;
    }
    TrackList &operator=(const QList<Track> &other)
    {
        QList<Track>::operator=(other);
        deepDetach();
        return *this;
    }
    TrackList &operator=(TrackList &&) = default;
    // Disambiguates `m_tracks = {...}`, which would otherwise match both the TrackList and the
    // QList overloads above. A fresh list shares nothing, so there is nothing to detach.
    TrackList &operator=(std::initializer_list<Track> items)
    {
        QList<Track>::operator=(items);
        return *this;
    }

    void deepDetach()
    {
        detach();
        for (Track &track : *this) {
            track.clips.detach();
            track.transitions.detach();
        }
    }
};

// Mints missing/duplicate track ids and repairs orphaned lanes; see Project::ensureTrackIds.
void ensureTrackIds(QList<Track> &tracks);

// A file or folder name for project `id`, for the per-project paths (bake cache, project media,
// thumbnails). The id comes from the project file, so it is never used as is unless it is a
// canonical UUID (what Drift mints): anything else is "x" + 32 hex digits of its SHA-256, so a
// crafted id can't reach outside the folder. Empty stays empty.
QString projectPathKey(const QString &id);

// The folder name for a bundle's unpacked media: projectPathKey(id), or, when the manifest has no
// id, "b" + 32 hex digits of the SHA-256 of the bundle's absolute path, so bundles without an id
// don't share a folder.
QString bundleMediaKey(const QString &id, const QString &bundlePath);

// A nested timeline played by Composite clips. Canvas size, fps and sample rate are the project's.
struct Sequence
{
    QString id;
    TrackList tracks;
};

struct LegacyCarry;

// One asset in a project document, with its transcript beside it when a save keeps transcripts.
struct SavedAsset
{
    MediaAsset asset;
    TranscriptPtr transcript;
};

// The `project` object of a save file. `version` lives on the save root, not here.
struct ProjectDoc
{
    QList<SavedAsset> assets;
    QString author;
    Background background;
    QList<BinFolder> binFolders;
    QList<Bookmark> bookmarks;
    QString beatSourceClipId;
    QDateTime createdAt;
    QString description;
    int fps = 30;
    int height = 1080;
    QString id;
    QDateTime modifiedAt;
    QStringList openSequenceTabs;
    QString projectName = QStringLiteral("Untitled Project");
    int sampleRate = 48000;
    QList<Sequence> sequences;
    SpatialAudioSettings spatialAudio;
    QString teleprompterScript;
    QList<SourceRhythm> rhythm;
    QList<Track> tracks;
    int width = 1920;
    std::optional<TimeUs> workAreaInUs;
    std::optional<TimeUs> workAreaOutUs;
};

// Root project document: tracks, assets, output settings.
class Project
{
public:
    // Frozen. This is the last version of the single JSON document (older .drift files and project
    // folders); the parts a project is saved in now carry their own versions. To change saved data, bump
    // the part's type in parts/PartTypes.cpp instead (docs/save-format.md).
    static constexpr int kCurrentVersion = 57;

    Project() { resetToDefaultTimeline(); }

    QString name() const { return m_name; }
    void setName(const QString &name) { m_name = name; }

    // Stable across saves; names the extraction directory a packaged project unpacks into, so it
    // must survive a round-trip rather than being reminted per save.
    QString id() const { return m_id; }
    void setId(const QString &id) { m_id = id; }

    QString author() const { return m_author; }
    void setAuthor(const QString &author) { m_author = author; }

    QString description() const { return m_description; }
    void setDescription(const QString &description) { m_description = description; }
    // Not undoable: ProjectSnapshotCommand carries the live script across undo/redo.
    QString teleprompterScript() const { return m_teleprompterScript; }
    void setTeleprompterScript(const QString &script) { m_teleprompterScript = script; }

    QDateTime createdAt() const { return m_createdAt; }
    void setCreatedAt(const QDateTime &createdAt) { m_createdAt = createdAt; }

    QDateTime modifiedAt() const { return m_modifiedAt; }
    void setModifiedAt(const QDateTime &modifiedAt) { m_modifiedAt = modifiedAt; }

    int fps() const { return m_fps; }
    void setFps(int fps) { m_fps = qMax(1, fps); }

    int width() const { return m_width; }
    int height() const { return m_height; }
    int sampleRate() const { return m_sampleRate; }
    void setResolution(int width, int height) { m_width = width; m_height = height; }
    void setSampleRate(int rate) { m_sampleRate = rate; }
    const SpatialAudioSettings &spatialAudio() const { return m_spatialAudio; }
    void setSpatialAudio(const SpatialAudioSettings &settings) { m_spatialAudio = settings; }

    // The tracks of the timeline open for editing: the main timeline, or the composite sequence
    // named by activeSequenceId(). Every edit path works on these, so opening a composite swaps
    // its tracks in here rather than teaching each of them about nesting.
    const QList<Track> &tracks() const { return m_tracks; }
    QList<Track> &tracks() { return m_tracks; }

    // Empty = the main timeline.
    QString activeSequenceId() const { return m_activeSequenceId; }
    // Stores the open tracks back into their slot and loads `id`'s. False for an unknown id.
    bool activateSequence(const QString &id);
    bool hasSequence(const QString &id) const { return id.isEmpty() || m_sequences.contains(id); }
    // Tracks of any timeline, wherever they currently live. Empty id = the main timeline.
    const QList<Track> &sequenceTracks(const QString &id) const;
    const QList<Track> &rootTracks() const { return sequenceTracks({}); }
    TimeUs sequenceDurationUs(const QString &id) const;
    QStringList sequenceIds() const { return m_sequences.keys(); }
    // A copy with `id` active, for rendering that timeline through code that reads tracks().
    Project sequenceView(const QString &id) const;
    // sequenceView for an export: tracks marked excludeFromExport, in every timeline, are hidden
    // and muted, so they draw nothing, play nothing and don't stretch the export range.
    Project exportView(const QString &id) const;
    bool hasExportExcludedTracks() const;
    QString addSequence(TrackList tracks, const QString &preferredId = QString());
    // Must not be the active sequence.
    void removeSequence(const QString &id);

    // Every timeline's tracks — the open one, the main one and each composite's — for passes that
    // must reach clips wherever they live (path remaps, packaging).
    template <typename Fn>
    void forEachTrackList(Fn &&fn)
    {
        fn(static_cast<QList<Track> &>(m_tracks));
        if (!m_activeSequenceId.isEmpty())
            fn(static_cast<QList<Track> &>(m_rootTracks));
        for (auto it = m_sequences.begin(); it != m_sequences.end(); ++it) {
            if (it.key() != m_activeSequenceId)
                fn(static_cast<QList<Track> &>(it->tracks));
        }
    }
    template <typename Fn>
    void forEachTrackList(Fn &&fn) const
    {
        fn(tracks());
        if (!m_activeSequenceId.isEmpty())
            fn(rootTracks());
        for (const QString &id : m_sequences.keys()) {
            if (id != m_activeSequenceId)
                fn(sequenceTracks(id));
        }
    }

    // Composite tabs the user has open, in tab order. Saved with the project.
    const QStringList &openSequenceTabs() const { return m_openSequenceTabs; }
    QStringList &openSequenceTabs() { return m_openSequenceTabs; }

    const QList<QString> &assetOrder() const { return m_assetOrder; }
    QList<QString> &assetOrder() { return m_assetOrder; }
    const QHash<QString, MediaAsset> &assets() const { return m_assetsById; }
    QHash<QString, MediaAsset> &assets() { return m_assetsById; }

    const QList<QString> &binFolderOrder() const { return m_binFolderOrder; }
    QList<QString> &binFolderOrder() { return m_binFolderOrder; }
    const QHash<QString, BinFolder> &binFolders() const { return m_binFoldersById; }
    QHash<QString, BinFolder> &binFolders() { return m_binFoldersById; }

    // Rhythm maps by media file, with the user's corrections. Part of the undoable state: a
    // correction is one undo step. The id of the clip the user picked to drive the beat grid, empty
    // for automatic.
    const QList<SourceRhythm> &rhythm() const { return m_rhythm; }
    QList<SourceRhythm> &rhythm() { return m_rhythm; }
    const SourceRhythm *rhythmForPath(const QString &path) const;
    // For a write: detaches the list first, so an undo snapshot taken before it is left alone.
    SourceRhythm *editableRhythmForPath(const QString &path);
    QString beatSourceClipId() const { return m_beatSourceClipId; }
    void setBeatSourceClipId(const QString &id) { m_beatSourceClipId = id; }

    const QList<Bookmark> &bookmarks() const { return m_bookmarks; }
    QList<Bookmark> &bookmarks() { return m_bookmarks; }

    // Timeline work area (Mark In / Mark Out). Unset markers use -1.
    TimeUs workAreaInUs() const { return m_workAreaInUs; }
    TimeUs workAreaOutUs() const { return m_workAreaOutUs; }
    void setWorkAreaInUs(TimeUs us) { m_workAreaInUs = us; }
    void setWorkAreaOutUs(TimeUs us) { m_workAreaOutUs = us; }
    void clearWorkArea()
    {
        m_workAreaInUs = -1;
        m_workAreaOutUs = -1;
    }
    bool hasWorkArea() const { return m_workAreaInUs >= 0 && m_workAreaOutUs > m_workAreaInUs; }

    const Background &background() const { return m_background; }
    void setBackground(const Background &background)
    {
        m_background = background;
        m_background.blurScalePercent = qBound(Background::minBlurScalePercent, background.blurScalePercent,
                                               Background::maxBlurScalePercent);
    }

    void resetToDefaultTimeline();
    TimeUs durationUs() const;

    // Mints an id for every track that lacks one, and drops a nested adjustment lane's
    // `parentTrackId` when the track it names is gone. Track creation is spread over a dozen
    // call sites (plus tests, which build bare `Track{.type = …}` aggregates), so minting is
    // centralised here rather than duplicated: anything that appends a track can leave the id
    // empty and this makes it valid. Idempotent — existing ids are never rewritten.
    void ensureTrackIds();

    int trackIndexById(const QString &id) const;

    // Copy that uniquely owns its Qt containers. A plain `Project copy = *this` shares
    // QMap/QList payloads via implicit sharing; mutating either side while another thread
    // reads the other is a use-after-free. Call this before handing a snapshot to a worker.
    Project detachedCopy() const;

    QString addAsset(MediaAsset asset);
    MediaAsset *asset(const QString &id);
    const MediaAsset *asset(const QString &id) const;
    // The file a text video fill plays: its bin asset's, else the texture's own path.
    QString textureSourcePath(const TextTexture &texture) const;
    int assetIndex(const QString &id) const;
    QString assetIdAt(int index) const;

    // Word-level transcripts keyed by asset id. Not undoable: a transcript can cost money to make,
    // so ProjectSnapshotCommand carries the live set across undo/redo, and entries outlive their
    // asset so undoing a removal brings the transcript back with it.
    TranscriptPtr transcript(const QString &assetId) const { return m_transcripts.value(assetId); }
    void setTranscript(const QString &assetId, TranscriptPtr transcript);
    const QHash<QString, TranscriptPtr> &transcripts() const { return m_transcripts; }
    void setTranscripts(const QHash<QString, TranscriptPtr> &transcripts) { m_transcripts = transcripts; }

    QString addBinFolder(BinFolder folder);
    BinFolder *binFolder(const QString &id);
    const BinFolder *binFolder(const QString &id) const;
    int binFolderIndex(const QString &id) const;
    QString binFolderIdAt(int index) const;

    [[nodiscard]] static Expected<Project> fromJson(const QJsonObject &object);
    QJsonObject toJson(bool includeTranscripts = true) const;
    // The project object of a save. Transcripts are left out of undo snapshots and content hashes.
    ProjectDoc toDoc(bool includeTranscripts = true) const;
    // `fromVersion` is the save's version before it was rewritten to the current shape. `carry`
    // holds legacy clip keys that only a struct migration reads.
    [[nodiscard]] static Expected<Project> fromDoc(ProjectDoc doc, int fromVersion, const LegacyCarry *carry = nullptr);
    // Compact JSON of toJson(false); SHA-256 hex of those bytes. Undo history and on-disk
    // history snapshots share this so a file named <hash>.json hashes back to <hash>.
    // Transcripts are left out: they are not undoable state, and hashing hundreds of KB of
    // words on every edit would be wasted work.
    QByteArray toCompactJson() const;
    QString contentHash() const;

    // Roughly what a copy of this project occupies, in bytes, for the undo history's memory
    // budget (AppController::trimUndoHistory). It counts the containers that dominate a
    // snapshot — clips, cues, cue words, keyframes, effect parameters, assets — and absorbs
    // each clip's scalar members into a flat per-clip cost, so a field added later only
    // undercounts slightly. toCompactJson().size() would be exact but costs ~90 ms on a
    // project of 2000 captioned cues, which is the same reason contentHash() is lazy, and a
    // budget only has to tell a megabyte from a gigabyte. Shared transcripts are left out:
    // snapshots point at the same Transcript rather than copying it.
    qint64 estimatedBytes() const;

private:
    QString m_name = QStringLiteral("Untitled Project");
    QString m_id;
    QString m_author;
    QString m_description;
    QString m_teleprompterScript;
    QDateTime m_createdAt;
    QDateTime m_modifiedAt;
    int m_fps = 30;
    int m_width = 1920;
    int m_height = 1080;
    int m_sampleRate = 48000;
    SpatialAudioSettings m_spatialAudio;
    TrackList m_tracks;
    // Main timeline's tracks while a composite is active; stale otherwise (m_tracks holds them).
    TrackList m_rootTracks;
    // A sequence's entry is stale while it is the active one.
    QHash<QString, Sequence> m_sequences;
    QString m_activeSequenceId;
    QStringList m_openSequenceTabs;
    QList<Bookmark> m_bookmarks;
    QList<SourceRhythm> m_rhythm;
    QString m_beatSourceClipId;
    TimeUs m_workAreaInUs = -1;
    TimeUs m_workAreaOutUs = -1;
    Background m_background;
    QList<QString> m_assetOrder;
    QHash<QString, MediaAsset> m_assetsById;
    QList<QString> m_binFolderOrder;
    QHash<QString, BinFolder> m_binFoldersById;
    QHash<QString, TranscriptPtr> m_transcripts;
};

// A clip as the project file stores it (without its id's owner track); for comparing clips.
QJsonObject clipJson(const Clip &clip);
// A media asset as the project file stores it; for comparing assets.
QJsonObject assetJson(const MediaAsset &asset);
QJsonObject transitionJson(const Transition &transition);

} // namespace drift
