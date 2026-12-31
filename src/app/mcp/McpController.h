#pragma once

#include "core/project/RhythmMap.h"
#include "core/base/Expected.h"
#include "app/jobs/vision/SceneValues.h"
#include "app/editor/ExportGadgets.h"
#include "app/mcp/AgentImageLog.h"
#include "app/mcp/AudioResultViews.h"
#include "app/mcp/ToolLogEntry.h"
#include "app/mcp/args/ProjectArgs.h"
#include "app/mcp/args/TranscriptArgs.h"
#include "app/mcp/args/VoiceArgs.h"
#include "core/effects/EffectStackStore.h"
#include "core/project/Project.h"
#include "engine/audio/analysis/LoudnessMeter.h"
#include "engine/audio/analysis/AudioDucking.h"
#include "engine/audio/analysis/EqAdvice.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <optional>
#include <QJsonValue>
#include <QList>
#include <QObject>
#include <QPair>
#include <QImage>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>

#include <functional>
#include <memory>

class AppController;
struct AddonPlan;

namespace drift::mcp {
class McpServer;
}

// Session-only localhost MCP for agents. Off at every launch, unless startOnLaunch
// opts back in. Reached from QML as EditorState.mcp.
class McpController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY runningChanged FINAL)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged FINAL)
    Q_PROPERTY(QString url READ url NOTIFY runningChanged FINAL)
    Q_PROPERTY(QString token READ token NOTIFY runningChanged FINAL)
    Q_PROPERTY(int port READ port NOTIFY runningChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(QString cursorSnippet READ cursorSnippet NOTIFY runningChanged FINAL)
    Q_PROPERTY(QString claudeCommand READ claudeCommand NOTIFY runningChanged FINAL)
    Q_PROPERTY(QString stdioSnippet READ stdioSnippet NOTIFY runningChanged FINAL)
    // Persisted opt-in: start the MCP server at launch instead of leaving it off.
    // setEnabled(false) — a manual "turn access off" — clears this, so re-enabling
    // access always starts from an explicit, un-opted-in state rather than quietly
    // carrying an old intent to auto-start past the point the user turned access off.
    Q_PROPERTY(QList<drift::mcp::ToolLogEntry> toolLog READ toolLog NOTIFY toolLogChanged FINAL)
    Q_PROPERTY(AgentImageLog *imageLog READ imageLog CONSTANT FINAL)
    Q_PROPERTY(bool audioSheetBusy READ audioSheetBusy NOTIFY audioSheetChanged FINAL)
    Q_PROPERTY(drift::mcp::AudioSheetView audioSheetResult READ audioSheetResult NOTIFY audioSheetChanged FINAL)
    Q_PROPERTY(bool audioSearchBusy READ audioSearchBusy NOTIFY audioSearchChanged FINAL)
    Q_PROPERTY(drift::mcp::AudioSearchView audioSearchResult READ audioSearchResult NOTIFY audioSearchChanged FINAL)
    Q_PROPERTY(bool assetSoundBusy READ assetSoundBusy NOTIFY assetSoundChanged FINAL)
    Q_PROPERTY(drift::mcp::AssetSoundView assetSoundResult READ assetSoundResult NOTIFY assetSoundChanged FINAL)
    Q_PROPERTY(bool startOnLaunch READ startOnLaunch WRITE setStartOnLaunch NOTIFY startOnLaunchChanged FINAL)

public:
    explicit McpController(AppController *app, QObject *parent = nullptr);
    ~McpController() override;

    Q_INVOKABLE void setEnabled(bool enabled);
    // Headless wires transports onto the server itself, which the on/off switch above
    // does not expose.
#ifndef Q_OS_WASM
    drift::mcp::McpServer *server() const { return m_mcp.get(); }
#endif
    bool enabled() const { return running(); }
    bool running() const;
    QString url() const;
    QString token() const;
    int port() const;
    QString error() const;
    QString cursorSnippet() const;
    QString claudeCommand() const;
    // Background work still running, for wait_idle: {kind: how many} for each kind in `only`
    // (every kind when empty) that is busy; `jobs` is {job kind: how many}. Empty when idle.
    // Filmstrips and waveforms paused by playback can't drain: they go to `suspended` instead.
    QJsonObject backgroundWork(const QStringList &only = {}, QStringList *suspended = nullptr) const;
    static const QStringList &backgroundKinds();
    QString stdioSnippet() const;
    Q_INVOKABLE void copyCursorSnippet();
    Q_INVOKABLE void copyClaudeCommand();
    Q_INVOKABLE void copyStdioSnippet();
    Q_INVOKABLE void copyAgentGuide();
    Q_INVOKABLE void rotateToken();
    bool startOnLaunch() const { return m_mcpStartOnLaunch; }
    Q_INVOKABLE void setStartOnLaunch(bool enabled);
    // Starts the server if startOnLaunch is set. GUI-only — called once from
    // Main.qml's startup sequence; headless mode never calls this, since it configures
    // and starts the server itself from --mcp-port/--mcp-token/--mcp-stdio.
    Q_INVOKABLE void applyStartOnLaunch();
    QString agentGuide() const;
    QList<drift::mcp::ToolLogEntry> toolLog() const { return m_toolLog; }
    Q_INVOKABLE void clearToolLog();
    // A call made from inside the app rather than by an agent (the command bar) goes in the same
    // log, tagged with `source`. Finished already; ids are negative so they never meet a server id.
    void logLocalCall(const QString &source, const QString &tool, const QJsonObject &args, bool ok,
                      const QString &error, qint64 ms);
    AgentImageLog *imageLog() const { return m_imageLog; }

    // Helpers (GUI thread). Used by src/app/mcp, not QML.
    QPair<int, int> locateClip(const QString &id) const;
    QString clipId(int trackIndex, int clipIndex) const;
    // Where the effect stack of the clip with this id lives: a linked adjustment for a media clip,
    // the clip itself for an adjustment. {-1,-1} when it has none.
    QPair<int, int> effectHostOf(const QString &clipId, bool audio) const;
    QVariantMap compactClip(int trackIndex, int clipIndex, bool includeCanvas = true) const;
    // A light clip's settings and pose at a time, with keys and fades, in the light's own space.
    QJsonObject lightState(int trackIndex, int clipIndex, double atSeconds) const;
    // A clip's 3D sound at a timeline time (the playhead when `atSeconds` is empty): the state as
    // set_clip_spatial takes it, in x/y/z and in direction/height/distance. The base position; where
    // an orbit has turned it is `placement`. Empty for a clip that has no audio.
    // The project's 3D sound settings: output, room, the chosen ears, the ears there are, and whether the
    // chosen ones are missing (they sound like the standard ears).
    QJsonObject spatialAudioState() const;
    QJsonObject spatialState(int trackIndex, int clipIndex, std::optional<double> atSeconds = std::nullopt) const;
    // A camera clip's lens at a time, as get_camera_state and the clip replies report it, project px.
    QJsonObject lensState(int trackIndex, int clipIndex, double atSeconds) const;
    QJsonObject environmentState(int trackIndex, int clipIndex, double atSeconds) const;
    // A video/image clip's crop: the normalised source window and its straighten angle, plus the
    // window in source pixels when the asset's size is known. Empty for any other clip.
    QJsonObject clipCrop(int trackIndex, int clipIndex) const;
    struct InspectOptions {
        bool clips = false;
        bool detail = false;
        bool cues = false;
        bool verbose = false;
        int since = -1;
        int track = -1;
        QString clip;
        QList<int> tracks;   // only these tracks (with `track`, its index too)
        QStringList fields;  // clip rows keep only these keys (and id)
        bool dirtyDetail = false;
    };
    QJsonObject inspect(const InspectOptions &options) const;
    QJsonObject inspect(bool includeClips, int sinceRevision = -1, bool detail = false,
                        bool includeCues = false) const
    {
        return inspect(
            InspectOptions{includeClips, detail, includeCues, false, sinceRevision, -1, {}, {}, {}, false});
    }
    int revision() const { return m_editRevision; }
    // AppController bumps this from every edit path, including ones that never touch MCP.
    // Every finished edit (the editor's, an agent's, undo/redo) bumps the revision; with the change
    // feed on, it also logs what changed since the last one.
    enum class ChangeKind { Edit, Undo, Redo };
    void bumpEditRevision(ChangeKind kind = ChangeKind::Edit);
    // Names the next logged change; the label otherwise comes from the undo stack.
    void setPendingChangeLabel(const QString &label) { m_pendingChangeLabel = label; }
    // The next logged change is the agent's even outside its call: an async op it started (a
    // replace_asset probe) lands from a nested event loop, where inAgentCall() is false.
    void markNextChangeByAgent() { m_nextChangeByAgent = true; }
    // The change feed: the edits after revision `since`, oldest first, each with its source ("mcp"
    // or "ui"), kind (edit, undo, redo), label and clip/track/asset diff. The log starts at the
    // first agent call and keeps the newest kChangeLogSize entries; an older `since` reports
    // `truncated`.
    QJsonObject changesSince(int since, int limit);
    // Starts the log (idempotent): the first agent call does, and so does `changes`.
    void startChangeFeed();
    // What differs between two project states: a history hash (list_history), a snapshot hash
    // (take_snapshot) or "head".
    QJsonObject diffStates(const QString &from, const QString &to) const;
    // What the unsaved changes are: `timeline` (clips, tracks, assets or settings differ from the
    // saved project, with that diff) and `other`, the saved state outside the timeline that
    // changed: track view settings, work area, bookmarks, open sequence tabs, project info.
    QJsonObject dirtyDetail() const;
    bool undoSuspended() const { return m_undoSuspended; }
    const drift::Project &batchBefore() const { return m_batchBefore; }
    // A keyed write (the property already animates, or record keyframes is on) lands at `atSeconds` on the
    // timeline, or at the playhead when it is negative. Either has to fall inside the clip, else
    // nothing is written and *error says why: a key at the clip's edge is not what was asked for.
    [[nodiscard]] Expected<> setClipCanvas(int trackIndex, int clipIndex, const QVariantMap &patch,
                                           double atSeconds = -1.0);
    // editor3d: the preview's free 3D viewpoint (or the overview when never placed) instead of the
    // composition.
    // `outPath`, when given, is where the PNG goes (the agent's choice); otherwise full=true
    // writes one to the session's agent-image cache folder.
    // An existing outPath is refused (the file is created exclusively) unless `overwrite`.
    QJsonObject captureFrame(double atSeconds, bool full, bool editor3d = false, const QString &outPath = {},
                             bool overwrite = false);

    // Perception for agents: a labelled contact sheet and a text profile of change over time.
    // Both block on the captureFrame pattern.
    struct FrameSheetRequest {
        double start = -1.0;
        double end = -1.0;
        QList<double> at;
        QString sample = QStringLiteral("changes");
        int n = 12;
        int cols = 0;
        int tileWidth = 0;
        int minChange = 12;
        bool label = true;
        bool toPath = false;
        int track = -1;
        int clip = -1;
    };
    QJsonObject frameSheet(const FrameSheetRequest &request);

    struct ActivityRequest {
        double start = -1.0;
        double end = -1.0;
        int samples = 200;
        int peaks = 8;
        bool audio = true;
        int track = -1;
        int clip = -1;
    };
    QJsonObject activity(const ActivityRequest &request);

    bool setWorkArea(double inSeconds, double outSeconds);
    void rememberExportSettings(const drift::ExportOptions &settings);
    drift::ExportOptions lastExportSettings() const;
    // Marks an agent's tool call in progress (nests). While one runs, the editor's notifications
    // are filtered by the agentNotifications preference: the user didn't trigger them.
    // Only code running directly in the call counts: a nested event loop the call waits in (an
    // import probe, a capture) also delivers the user's own clicks, which are never filtered.
    void beginAgentCall();
    void endAgentCall();
    bool inAgentCall() const;
    // Around a manual event pump (processEvents), which delivers the user's input without raising
    // the loop level: nothing handled inside it counts as the agent's.
    void pauseAgentCalls() { ++m_agentCallsPaused; }
    void resumeAgentCalls() { m_agentCallsPaused = qMax(0, m_agentCallsPaused - 1); }
    // The whole effect stack (video and audio) of a clip, as copy/paste carries it, and appending
    // one to another clip the way paste does (rebuilt from the catalog, keyframes rescaled).
    drift::EffectStackPreset effectStackOf(int trackIndex, int clipIndex) const;
    void appendEffectStack(int trackIndex, int clipIndex, const drift::EffectStackPreset &stack);
    // A warning on the editor's status line, as the app raises its own. Inside a batch it waits for
    // the outermost endBatch: that batch's finishEdit would clear it otherwise.
    void warn(const QString &message);
    void beginBatch();
    void endBatch(const QString &text, bool pushUndo);
    // Whether the open batch has changed the project: an edit went through finishEdit, or the
    // saved content differs from the batch's start. Ops can succeed without either (renaming a
    // clip to its own name), and such a batch should not leave an undo step that undoes nothing.
    // apply({atomic:true}): taken after beginBatch, before the batch's first op. rollbackBatch
    // then puts the project back as beginBatch found it, with the selection, playhead, unsaved
    // flag and beat analysis, and drops the point; endBatch drops it as well.
    void setRollbackPoint();
    void rollbackBatch();
    // An atomic batch can't start while another edit is open: a batch or edit group (rolling back
    // would reach its start), a preview drag (its edit would lose its undo step) or a multicam
    // session (an edit ends it, and its cuts live outside the project).
    bool editOpen() const;
    bool batchChangedProject() const;
    QJsonObject listHistory(int limit = 20) const;
    // jmn8718/Drift#32: where the memory goes, and dropping what can be rebuilt.
    QJsonObject memoryStats() const;
    QJsonObject clearCache();
    // get_performance / set_performance: the Settings › Performance knobs, preview quality and
    // decode mode, with what the automatic frame cache resolves to.
    QJsonObject performance() const;
    QJsonObject setPerformance(const drift::mcp::SetPerformanceArgs &args);
    // Undo history housekeeping (jmn8718/Drift#30).
    QJsonObject clearHistory(int keepLast);

    // MCP helpers (GUI thread). Used by src/app/mcp, not QML.
    // Waveform rendered as an image for agents. Blocks on the captureFrame pattern.
    QJsonObject waveformImage(const QString &mode, int trackIndex, int clipIndex,
                                 const QString &assetId, double startSeconds, double durSeconds,
                                 int width, int height, bool spectrogram,
                                 int summaryBuckets, bool words = true) const;

    // Audio for agents. All of these block: the QML-facing waveform getters return empty on the
    // first call and repaint on a signal, which works for a binding and not at all for a caller
    // that gets one reply. These decode/mix inline instead, on the captureFrame pattern.
    QJsonObject waveformForClip(int trackIndex, int clipIndex, int buckets) const;
    QJsonObject waveformForAsset(const QString &assetId, double startSeconds,
                                    double durSeconds, int buckets) const;
    QJsonObject waveformForTimeline(double startSeconds, double durSeconds, int buckets) const;
    QJsonObject detectBeats(double startSeconds, double durSeconds, bool force, bool includeOnsets, bool dspOnly);
    QJsonObject beatPayload(double startSeconds, double durSeconds, bool includeOnsets) const;
    // The rhythm of a clip's file (timeline seconds), a file (source seconds), or the beat source's
    // whole timeline grid. `parts` picks the arrays; the summary is always there. `dspOnly` as in
    // AppController::analyzeRhythmSource.
    QJsonObject analyzeRhythm(const QString &clipId, const QString &source, const QStringList &parts, bool force,
                              bool dspOnly);
    QJsonObject correctBeats(const QString &clipId, const QString &source,
                             const drift::RhythmCorrectionEdit &correction, bool force);
    QJsonObject setBeatSource(const QString &clipId);
    QJsonObject audioSummary() const;
    // --- scene toolbox ---
    QJsonObject detectScenes(int trackIndex, int clipIndex, double threshold, double minScene,
                                bool withObjects);
    // The live analysis, filtered and shaped for MCP. Times are reported in both source and
    // timeline space so an agent never has to redo the trim/speed/reverse mapping itself.
    QJsonObject listScenes(const QString &label, double minScore, const QString &sort,
                              int limit, int trackIndex = -1, int clipIndex = -1) const;
    // Rows for a clip's scene analysis: the live one when it is the last scanned clip, else the
    // on-disk cache. Empty when it was never scanned.
    QList<drift::SceneRow> sceneRows(int trackIndex, int clipIndex, const drift::Clip **clip) const;
    QJsonObject describeClip(int topCount, int trackIndex = -1, int clipIndex = -1) const;
    QJsonObject findScenes(const QString &label, double minScore, int trackIndex,
                              int limit) const;
    // Which model addons are installed, so an agent can say what to install rather than
    // retrying blindly.
    QJsonObject aiCapabilities() const;
    // Transcript-first editing. Transcripts live on the asset (Project::transcript) in source time.
    QJsonObject transcribe(const QStringList &assetIds, const drift::mcp::TranscribeArgs &args);
    QJsonObject getTranscript(const QString &assetId, int trackIndex, int clipIndex,
                                 double startSeconds, double endSeconds, const drift::mcp::GetTranscriptArgs &args) const;
    QJsonObject diarize(const QString &assetId, const drift::mcp::DiarizeArgs &args);
    QJsonObject keepRanges(int trackIndex, int clipIndex, const QJsonArray &ranges, double padding,
                              double declick, bool ripple);
    QJsonObject assemble(const QJsonArray &edl, int trackIndex, bool atGiven, double atSeconds,
                            double padding, double declick);
    QJsonObject cutWords(int trackIndex, int clipIndex, const drift::mcp::CutWordsArgs &args);
    QJsonObject ttsGenerate(const drift::mcp::TtsGenerateArgs &args);
    QJsonObject sfxGenerate(const drift::mcp::SfxGenerateArgs &args);
    QJsonObject listVoices(const drift::mcp::ListVoicesArgs &args) const;
    QJsonObject localTtsStatus(bool warmUp);
    QJsonObject listLocalVoices() const;
    // track/clip >= 0 takes the sample from that clip's source range; otherwise args.path.
    QJsonObject addVoice(const drift::mcp::AddVoiceArgs &args, int trackIndex, int clipIndex);
    QJsonObject renameVoice(const QString &id, const QString &name);
    QJsonObject removeVoice(const QString &id);
    QJsonObject voiceoverFromSubtitles(int trackIndex, int clipIndex, const drift::mcp::VoiceoverFromSubtitlesArgs &args);
    QJsonObject cloudProviderStatus() const;
    QJsonObject getJob(const QString &id) const;
    QJsonObject cancelJob(const QString &id);

    QJsonObject setBeatLayers(bool grid, bool onsets);
    QJsonObject setClipVolume(int trackIndex, int clipIndex, double value, bool atGiven,
                                 double atSeconds);
    QJsonObject detectSilence(int trackIndex, int clipIndex, double startSeconds,
                                 double durSeconds, double threshold, double minDuration,
                                 double padding, const QString &method = QStringLiteral("energy")) const;
    QJsonObject removeSilence(int trackIndex, int clipIndex, double threshold,
                                 double minDuration, double padding, double declick = 0.03,
                                 const QString &method = QStringLiteral("energy"));
    struct LoudnessJob {
        drift::Project snap;
        double startSeconds = 0.0;
        double durSeconds = 0.0;
    };
    LoudnessJob clipLoudnessJob(int trackIndex, int clipIndex) const;
    // keepGoing receives the fraction done before each block; returning false stops early and the
    // result is then partial, so the caller must discard it.
    static drift::LoudnessResult measureLoudnessJob(const LoudnessJob &job,
                                                    const std::function<bool(double)> &keepGoing = {});
    QJsonObject applyNormalizeGain(int trackIndex, int clipIndex, double lufs, double peakDb,
                                   double targetLufs);
    QJsonObject analyzeLoudness(int trackIndex, int clipIndex, double startSeconds,
                                   double durSeconds) const;
    // Audio analysis for agents (audio_measure / audio_events / audio_sync / audio_sheet, and with the
    // audio.clap / audio.ast addons audio_tag / audio_find / audio_rank / audio_presence). All
    // block. Times are timeline seconds, or source seconds in asset mode.
    struct AudioRequest {
        QString mode = QStringLiteral("timeline"); // timeline, clip or asset
        int track = -1;
        int clip = -1;
        QString assetId;
        double start = 0.0;
        double duration = 0.0;
        bool curve = false;           // measure: include the loudness curves
        int limit = 200;              // events: most prominent kept
        double minProminence = 0.0;   // events: dB over the bed
        QList<double> at;             // sync / sheet: explicit cue times instead of the timeline's cuts
        bool hasAt = false;
        double toleranceMs = 40.0;    // sync
        int width = 2000;             // sheet
        bool frames = true;           // sheet: a frame after each cut
        bool toPath = false;          // sheet
        bool tags = true;             // sheet: sections, sound labels and speech / music, when the addons are there
        QString term;                 // find / rank: a vocabulary term
        QStringList assetIds;         // rank: the assets to rank, or the whole bin
        int top = 5;                  // find / rank: results kept
        int tagLimit = 20;            // tag: events that get a sound tag
        bool sections = true;         // tag
    };
    QJsonObject audioMeasure(const AudioRequest &request) const;
    QJsonObject audioEvents(const AudioRequest &request) const;
    QJsonObject audioSync(const AudioRequest &request) const;
    QJsonObject audioSheet(const AudioRequest &request);
    QJsonObject audioTag(const AudioRequest &request);
    QJsonObject audioFind(const AudioRequest &request);
    QJsonObject audioRank(const AudioRequest &request);
    QJsonObject audioPresence(const AudioRequest &request);
    // The Audio Sheet panel's vocabulary search over the same scopes: options are mode, track,
    // clip, start, duration and term. The result lands in audioSearchResult: ok, term, moments
    // [{start, end, z, verdict}] in the scope's own seconds, or ok:false with error, and closest
    // when the term is not in the vocabulary.
    Q_INVOKABLE void searchAudioSheet(const QVariantMap &options);
    // The media bin's search by sound: ranks the bin's audio and video assets for a vocabulary term as
    // audio_rank does. The result lands in assetSoundResult: ok, term, results [{asset, name, z,
    // verdict, near_silent}] best first, or ok:false with error/detail (and closest for an unknown term).
    Q_INVOKABLE void searchAssetsBySound(const QString &term);
    bool assetSoundBusy() const { return m_assetSoundBusy; }
    drift::mcp::AssetSoundView assetSoundResult() const { return m_assetSoundResult; }
    // The 322 terms audio_find understands; empty until the audio.clap addon is installed.
    Q_INVOKABLE QStringList audioVocabulary() const;
    bool audioSearchBusy() const { return m_audioSearchBusy; }
    drift::mcp::AudioSearchView audioSearchResult() const { return m_audioSearchResult; }
    // The Audio Sheet panel: the same render as audio_sheet, off the GUI thread. options are mode,
    // track, clip, start, duration, width, frames. The result lands in audioSheetResult: the
    // sheet's summary fields plus path, w and h of the full-size PNG, or ok:false and detail.
    Q_INVOKABLE void generateAudioSheet(const QVariantMap &options);
    bool audioSheetBusy() const { return m_audioSheetBusy; }
    drift::mcp::AudioSheetView audioSheetResult() const { return m_audioSheetResult; }
    QJsonObject normalizeVolume(int trackIndex, int clipIndex, double targetLufs);
    QJsonObject duckUnder(int musicTrack, int musicClip, int overTrack,
                             const QStringList &overClips, const drift::DuckSettings &settings,
                             double sensitivity, const QString &method);
    // Waits, with the event loop running, while the clip is measured off the GUI thread.
    QJsonObject assistEqualizer(int trackIndex, int clipIndex, int effectIndex, drift::EqHelp help);
    QJsonObject listFaceTrack(int trackIndex, int clipIndex) const;
    QJsonObject listAddons() const;
    QJsonObject installAddon(const QString &id);
    QJsonObject installAddons(const QStringList &ids);
    static QJsonObject addonPlanReply(const AddonPlan &plan);
    QJsonObject addonDetails(const QString &id);
    QJsonObject cancelAddonInstall(const QString &id);
    QJsonObject setAcceleration(const QString &variant);

signals:
    // Access is being turned off or its token rotated while agent calls are still open. Waits
    // that serve the event loop (wait_idle) end early: the change runs once the calls return.
    void transportStopping();
public:
    // A stop or token rotation waiting for open agent calls to return (see transportStopping).
    bool transportChangePending() const { return m_pendingStop || m_pendingRotate; }
signals:
    void runningChanged();
    void errorChanged();
    void startOnLaunchChanged();
    void toolLogChanged();
    void toolCallStarted(const QString &tool);
    void audioSheetChanged();
    void audioSearchChanged();
    void assetSoundChanged();

private:
    struct ResolvedAudio;
    struct AudioSheetJob;
    struct AudioSearchIndex;
    // Everything audio_sheet needs from the project, snapshotted on the GUI thread.
    QJsonObject prepareAudioSheet(const AudioRequest &request, std::shared_ptr<AudioSheetJob> *out);
    // Pure on the job, so it can run on any thread. The meta has no image fields.
    static QJsonObject renderAudioSheet(const AudioSheetJob &job, QImage *sheet);
    // An error object, or {} with `out` filled.
    QJsonObject resolveAudio(const AudioRequest &request, double maxSeconds, ResolvedAudio *out) const;
    void rebuildClipIndexIfNeeded() const;
    // An error object when `provider` can't be used yet (no key, no consent); empty when it can.
    QJsonObject cloudUnavailable(const QString &provider) const;
    QJsonObject ttsGenerateLocal(const drift::mcp::TtsGenerateArgs &args);
    // An error object when local TTS can't start right now; empty when it can.
    QJsonObject localTtsUnavailable() const;
    // Imports a generated file into the bin, records what made it, optionally places it.
    QJsonObject importGeneratedAudio(const QString &path, const QJsonObject &generator,
                                     const std::optional<drift::mcp::VoicePlace> &place);
    // Lands a finished transcript on its asset, unless the asset is gone or its file changed.
    void storeTranscript(const QString &assetId, std::shared_ptr<drift::Transcript> transcript);

    AppController *m_app = nullptr;
#ifndef Q_OS_WASM
    std::unique_ptr<drift::mcp::McpServer> m_mcp;
#endif
    QList<drift::mcp::ToolLogEntry> m_toolLog;
    int m_localCallSeq = 0;
    AgentImageLog *m_imageLog = nullptr;
    bool m_audioSheetBusy = false;
    drift::mcp::AudioSheetView m_audioSheetResult;
    QString m_audioSheetPath;
    int m_audioSheetSeq = 0;
    bool m_audioSearchBusy = false;
    bool m_assetSoundBusy = false;
    drift::mcp::AssetSoundView m_assetSoundResult;
    drift::mcp::AudioSearchView m_audioSearchResult;
    // The embedded candidate moments of the last searched scope, so a second term costs no model run.
    std::shared_ptr<AudioSearchIndex> m_audioSearchIndex;
    QString m_audioSearchKey;
    bool m_mcpStartOnLaunch = false;
    bool m_undoSuspended = false;
    int m_batchDepth = 0;
    // Each running call's event-loop level and pause count at its start: a second call can arrive
    // while the first waits in a nested loop (one level deeper) or a paused pump.
    struct AgentCallFrame
    {
        int loopLevel = 0;
        int pausedAtStart = 0; // a call that starts inside a paused pump is still the agent's
    };
    // setEnabled(false) / rotateToken during an agent call: done once the last call returns.
    // Stopping the HTTP transport waits for its thread, which waits for the call in progress on
    // this one, so doing it from inside that call (a wait's event loop) would deadlock.
    bool m_pendingStop = false;
    bool m_pendingRotate = false;
    void applyPendingTransportChange();
    QList<AgentCallFrame> m_agentCalls;
    // One finished edit. Its diff is worked out when `changes` reads it, from the project as it was
    // after the previous entry (or the feed's start) to `state`; a snapshot costs a project copy,
    // the diff a serialisation of every clip, so the edit path only pays for the first.
    struct ChangeEntry
    {
        int revision = 0;
        QString source;
        QString kind;
        QString label;
        std::shared_ptr<const drift::Project> state;
        QJsonObject diff;
        bool computed = false;
        bool detailDropped = false; // too many unread snapshots: only the label is left
    };
    static constexpr int kChangeLogSize = 500;
    static constexpr int kChangeSnapshots = 50;
    static constexpr int kChangeSnapshotClips = 20000; // clip copies across unread snapshots
    std::optional<ChangeKind> m_batchKind;
    bool m_changeFeedOn = false;
    bool m_nextChangeByAgent = false;
    int m_changeFeedFloor = 0; // the oldest revision `since` may name and still get every change
    std::shared_ptr<const drift::Project> m_changeBase; // the state before the first entry
    QString m_pendingChangeLabel;
    QList<ChangeEntry> m_changeLog;
    void recordChange(ChangeKind kind);
    void computeChange(int index);
    [[nodiscard]] Expected<drift::Project> projectForState(const QString &state) const;
    int m_agentCallsPaused = 0;
    QString m_pendingWarning;
    drift::Project m_batchBefore;
    struct RollbackPoint;
    std::unique_ptr<RollbackPoint> m_rollback;
    int m_batchRevision = 0;
    int m_editRevision = 0;
    mutable QHash<QString, QPair<int, int>> m_clipIndex;
    mutable int m_clipIndexRevision = -1;
};
