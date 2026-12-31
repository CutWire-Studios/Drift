#pragma once

#include "core/base/Expected.h"
#include "core/edit/TimelineOps.h"
#include "core/edit/commands/ProjectCommands.h"
#include "engine/audio/analysis/RhythmAnalysis.h"
#include "engine/media/thumbnails/FilmstripTileCache.h"
#include "engine/media/waveforms/WaveformBlockCache.h"
#include "app/bin/AssetView.h"
#include "app/editor/EffectCatalogViews.h"
#include "app/editor/EffectViews.h"
#include "app/editor/TimelineViews.h"
#include "app/editor/TextCatalogViews.h"
#include "app/editor/TextStyleViews.h"
#include "app/editor/CatalogViews.h"
#include "app/editor/GraphicClipViews.h"
#include "app/editor/ClipRefView.h"
#include "app/editor/ClipViews.h"
#include "app/editor/MaskView.h"
#include "app/editor/AssetDropViews.h"
#include "app/editor/WaveformChannelPeaks.h"
#include "app/editor/LoudnessOutcome.h"
#include "app/editor/CameraState.h"
#include "app/editor/LightViews.h"
#include "app/bin/AssetView.h"
#include "app/editor/TimelineClipsModel.h"
#include "app/editor/sessions/KeyframePointView.h"
#include "app/qmldata/EasingViews.h"
#include "app/editor/keymap/Keymap.h"
#include "app/surfaces/ControlSurfaceManager.h"
#include "app/mcp/tools/McpMarket.h"
#include "app/editor/GuideViews.h"
#include "app/editor/AudioDeviceGadgets.h"
#include "app/editor/ExportGadgets.h"
#include "core/project/GuideSet.h"
#include "core/project/parts/PartDocument.h"
#include <QAtomicInt>
#include <QColor>
#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QFuture>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QMediaDevices>
#include <QObject>
#include <QPair>
#include <QPolygonF>
#include <QRectF>
#include <QSet>
#include <QStringList>
#include <QTransform>
#include <QUndoStack>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QVector3D>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

struct EffectTemplateEntry;
struct MediaInfo;

class AssetLibrary;
class CloudProviders;
class MediaBinController;
class SourceLabController;
class MediaRepairController;
class InterchangeController;
class PreviewController;
class AssetPreviewController;
class CurveEditorController;
class KeyframeController;
class MaskingController;
class SubtitleController;
class CaptionStyleController;
class TeleprompterController;
class ColorController;
class BlendPreviewController;
class DenoiseController;
class VoiceIsolationController;
class CaptureController;
class AudioAlignController;
class EqualizerController;
class DepthController;
class BakeController;
class FaceTrackingController;
class McpController;
class RestoreController;
class SceneDetectController;
class SegmentationController;
class StabilizeController;
class CommandBarController;
class TrackingController;
class TtsController;
class VoiceLibrary;
class SpeedCurveController;
class PreferencesController;
class StorageController;
class ProjectFileController;
class QTimer;
class AddonManager;
class JobRegistry;

namespace drift::scenegraph {
class SceneGraphService;
}

namespace drift::parts {
struct LoadedParts;
}
namespace drift {
struct MediaEditSpec;
struct EffectStackPreset;
struct TextAnimationPreset;
struct TransformParent;
struct SceneCamera3d;
}

#include "playback/PlaybackEngine.h"
#include "playback/stats/PlaybackDiagnostics.h"
#include "engine/audio/AudioRecorder.h"
#include "ui/manip/DragSession.h"

namespace drift {

// Replies of the history ops. Every reply has ok, and a failed one has error and detail (empty
// when there is none). MCP keeps its JSON shapes in McpDispatcherExtended, which also writes the
// snapshot hash as "short" (not a C++ name).
struct HistorySettings
{
    Q_GADGET
    Q_PROPERTY(QString mode MEMBER mode FINAL)
    Q_PROPERTY(int steps MEMBER steps FINAL)
    Q_PROPERTY(QString source MEMBER source FINAL)
public:
    QString mode;
    int steps = 0;
    QString source;
    bool operator==(const HistorySettings &) const = default;
};

struct HistoryStats
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(int steps MEMBER steps FINAL)
    Q_PROPERTY(int undoable MEMBER undoable FINAL)
    Q_PROPERTY(int redoable MEMBER redoable FINAL)
    Q_PROPERTY(int snapshots MEMBER snapshots FINAL)
    Q_PROPERTY(bool saved_with_project MEMBER savedWithProject FINAL)
    Q_PROPERTY(int history_only_media MEMBER historyOnlyMedia FINAL)
    Q_PROPERTY(QStringList history_only_media_paths MEMBER historyOnlyMediaPaths FINAL)
    Q_PROPERTY(drift::HistorySettings settings MEMBER settings FINAL)
    // Zero unless the caller asked for the size; MCP leaves the key out then.
    Q_PROPERTY(double json_bytes MEMBER jsonBytes FINAL)
public:
    bool ok = false;
    int steps = 0;
    int undoable = 0;
    int redoable = 0;
    int snapshots = 0;
    bool savedWithProject = false;
    int historyOnlyMedia = 0;
    QStringList historyOnlyMediaPaths;
    HistorySettings settings;
    double jsonBytes = 0;
    bool operator==(const HistoryStats &) const = default;
};

struct HistorySnapshot
{
    Q_GADGET
    Q_PROPERTY(QString hash MEMBER hash FINAL)
    Q_PROPERTY(QString shortHash MEMBER shortHash FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(qint64 bytes MEMBER bytes FINAL)
    Q_PROPERTY(QString savedAt MEMBER savedAt FINAL)
public:
    QString hash;
    QString shortHash;
    QString path;
    qint64 bytes = 0;
    QString savedAt;
    bool operator==(const HistorySnapshot &) const = default;
};

struct HistorySnapshotList
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QList<drift::HistorySnapshot> snapshots MEMBER snapshots FINAL)
public:
    bool ok = false;
    QList<HistorySnapshot> snapshots;
    bool operator==(const HistorySnapshotList &) const = default;
};

struct HistoryTake
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString detail MEMBER detail FINAL)
    Q_PROPERTY(QString hash MEMBER hash FINAL)
    Q_PROPERTY(QString shortHash MEMBER shortHash FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(bool existed MEMBER existed FINAL)
    Q_PROPERTY(qint64 bytes MEMBER bytes FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    bool ok = false;
    QString error;
    QString detail;
    QString hash;
    QString shortHash;
    QString path;
    int index = 0;
    bool existed = false;
    qint64 bytes = 0;
    QString label;
    bool operator==(const HistoryTake &) const = default;
};

// A jump to a history version, or a restore of a snapshot (which resets the history to it).
struct HistoryJump
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString detail MEMBER detail FINAL)
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(QString hash MEMBER hash FINAL)
    Q_PROPERTY(QString shortHash MEMBER shortHash FINAL)
    Q_PROPERTY(bool reset MEMBER reset FINAL)
public:
    bool ok = false;
    QString error;
    QString detail;
    int index = 0;
    QString hash;
    QString shortHash;
    bool reset = false;
    bool operator==(const HistoryJump &) const = default;
};

struct HistoryLimitResult
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString detail MEMBER detail FINAL)
    Q_PROPERTY(drift::HistorySettings settings MEMBER settings FINAL)
    Q_PROPERTY(int stepsKept MEMBER stepsKept FINAL)
public:
    bool ok = false;
    QString error;
    QString detail;
    HistorySettings settings;
    int stepsKept = 0;
    bool operator==(const HistoryLimitResult &) const = default;
};

} // namespace drift

// QML-facing controller over the core project model and undo stack.
class AppController : public QObject
{
    // Segmentation completion is normally reached only through a finished worker, which needs a
    // real backend installed. The test drives it directly instead.
    friend class EditorStateTest;
    // Moved out of this class with the preview area; it still reads the timeline and selection.
    friend class PreviewController;
    // Owns the agent server. Still reaches the timeline helpers that have not moved yet.
    friend class McpController;
    friend class ProjectFileController;
    friend class StorageController;
    friend class AssetPreviewController;
    friend class SpeedCurveController;
    friend class CurveEditorController;
    friend class SegmentationController;
    friend class SceneDetectController;
    friend class DepthController;
    friend class BakeController;
    friend class DenoiseController;
    friend class VoiceIsolationController;
    friend class CaptureController;
    friend class AudioAlignController;
    friend class EqualizerController;
    friend class ColorController;
    friend class SceneGraphController;
    friend class SceneTemplateController;
    friend class BlendPreviewController;
    friend class KeyframeController;
    friend class MaskingController;
    friend class MaskEditSession;
    friend class SubtitleController;
    friend class CaptionStyleController;
    friend class TeleprompterController;
    friend class RestoreController;
    friend class FaceTrackingController;
    friend class StabilizeController;
    friend class TrackingController;
    friend class MediaBinController;
    friend class SourceLabController;
    friend class MediaRepairController;
    friend class InterchangeController;
    friend class TtsController;
    friend class VoiceLibrary;
    friend class ProceduralEditorController;

    Q_MOC_INCLUDE("app/bin/AssetLibrary.h")
    Q_MOC_INCLUDE("app/online/CloudProviders.h")
    Q_MOC_INCLUDE("app/bin/MediaBinController.h")
    Q_MOC_INCLUDE("app/bin/SourceLabController.h")
    Q_MOC_INCLUDE("app/bin/MediaRepairController.h")
    Q_MOC_INCLUDE("app/editor/InterchangeController.h")
    Q_MOC_INCLUDE("ui/preview/PreviewController.h")
    Q_MOC_INCLUDE("app/bin/AssetPreviewController.h")
    Q_MOC_INCLUDE("app/editor/sessions/CurveEditorController.h")
    Q_MOC_INCLUDE("app/editor/sessions/KeyframeController.h")
    Q_MOC_INCLUDE("app/editor/sessions/MaskingController.h")
    Q_MOC_INCLUDE("app/editor/sessions/SubtitleController.h")
    Q_MOC_INCLUDE("app/editor/sessions/CaptionStyleController.h")
    Q_MOC_INCLUDE("app/editor/sessions/TeleprompterController.h")
    Q_MOC_INCLUDE("app/color/ColorController.h")
    Q_MOC_INCLUDE("app/editor/BlendPreviewController.h")
    Q_MOC_INCLUDE("app/jobs/audio/DenoiseController.h")
    Q_MOC_INCLUDE("app/jobs/audio/VoiceIsolationController.h")
    Q_MOC_INCLUDE("app/jobs/capture/CaptureController.h")
    Q_MOC_INCLUDE("app/jobs/audio/AudioAlignController.h")
    Q_MOC_INCLUDE("app/jobs/audio/EqualizerController.h")
    Q_MOC_INCLUDE("app/jobs/vision/DepthController.h")
    Q_MOC_INCLUDE("app/jobs/render/BakeController.h")
    Q_MOC_INCLUDE("app/jobs/vision/FaceTrackingController.h")
    Q_MOC_INCLUDE("app/mcp/McpController.h")
    Q_MOC_INCLUDE("app/jobs/vision/RestoreController.h")
    Q_MOC_INCLUDE("app/jobs/vision/SceneDetectController.h")
    Q_MOC_INCLUDE("app/jobs/vision/SegmentationController.h")
    Q_MOC_INCLUDE("app/jobs/vision/StabilizeController.h")
    Q_MOC_INCLUDE("app/commandbar/CommandBarController.h")
    Q_MOC_INCLUDE("app/jobs/vision/TrackingController.h")
    Q_MOC_INCLUDE("app/jobs/audio/TtsController.h")
    Q_MOC_INCLUDE("app/jobs/audio/VoiceLibrary.h")
    Q_MOC_INCLUDE("app/editor/sessions/SpeedCurveController.h")
    Q_MOC_INCLUDE("app/editor/PreferencesController.h")
    Q_MOC_INCLUDE("app/editor/ProjectFileController.h")
    Q_MOC_INCLUDE("app/editor/StorageController.h")

    Q_OBJECT

    Q_PROPERTY(AssetLibrary *assetLibrary READ assetLibrary CONSTANT FINAL)
    Q_PROPERTY(CloudProviders *cloudProviders READ cloudProviders CONSTANT FINAL)
    Q_PROPERTY(MediaBinController *bin READ bin CONSTANT FINAL)
    // Source Lab: ranges, markers, ratings and the transient edit recipe. QML: EditorState.sourceLab.
    Q_PROPERTY(SourceLabController *sourceLab READ sourceLab CONSTANT FINAL)
    // Media Repair: check videos for damage and salvage footage from broken ones.
    // QML: EditorState.mediaRepair.
    Q_PROPERTY(MediaRepairController *mediaRepair READ mediaRepair CONSTANT FINAL)
    // Import/Export window: analyse, import and export interchange formats. QML: EditorState.interchange.
    Q_PROPERTY(InterchangeController *interchange READ interchange CONSTANT FINAL)
    Q_PROPERTY(PlaybackEngine *playback READ playback CONSTANT FINAL)
    // The preview area's editor state, tools and overlay maths.
    Q_PROPERTY(PreviewController *preview READ preview CONSTANT FINAL)
    // The one drag/undo/cancel session for on-canvas manipulators. QML: EditorState.drag.
    Q_PROPERTY(drift::manip::DragSession *drag READ drag CONSTANT FINAL)
    // App-wide preferences and persisted UI layout. QML: EditorState.preferences.
    Q_PROPERTY(PreferencesController *preferences READ preferences CONSTANT FINAL)
    // Project file lifecycle and project setup. QML: EditorState.projectFile.
    Q_PROPERTY(ProjectFileController *projectFile READ projectFile CONSTANT FINAL)
    // What Drift keeps on disk, and clearing it. QML: EditorState.storage.
    Q_PROPERTY(StorageController *storage READ storage CONSTANT FINAL)
    // Media-bin preview session. QML: EditorState.assetPreview.
    Q_PROPERTY(AssetPreviewController *assetPreview READ assetPreview CONSTANT FINAL)
    // Speed-curve editing session. QML: EditorState.speedCurve.
    Q_PROPERTY(SpeedCurveController *speedCurve READ speedCurve CONSTANT FINAL)
    // Fade and transition curve sessions. QML: EditorState.curves.
    Q_PROPERTY(CurveEditorController *curves READ curves CONSTANT FINAL)
    // Cutout pipeline and prompting session. QML: EditorState.segmentation.
    Q_PROPERTY(SegmentationController *segmentation READ segmentation CONSTANT FINAL)
    // Shot detection for a video clip. QML: EditorState.scenes.
    Q_PROPERTY(SceneDetectController *scenes READ scenes CONSTANT FINAL)
    // Depth estimation for a clip. QML: EditorState.depth.
    Q_PROPERTY(DepthController *depth READ depth CONSTANT FINAL)
    // Range bakes: pre-rendered stretches of the timeline. QML: EditorState.bakes.
    Q_PROPERTY(BakeController *bakes READ bakes CONSTANT FINAL)
    // Noise removal for a clip's audio. QML: EditorState.denoise.
    Q_PROPERTY(DenoiseController *denoise READ denoise CONSTANT FINAL)
    // Voice isolation (vocal / instrumental separation). QML: EditorState.voiceIsolation.
    Q_PROPERTY(VoiceIsolationController *voiceIsolation READ voiceIsolation CONSTANT FINAL)
    Q_PROPERTY(CaptureController *capture READ capture CONSTANT FINAL)
    // Silence removal and audio sync. QML: EditorState.audioAlign.
    Q_PROPERTY(AudioAlignController *audioAlign READ audioAlign CONSTANT FINAL)
    Q_PROPERTY(EqualizerController *equalizer READ equalizer CONSTANT FINAL)
    // Colour grade, finishing effects and looks. QML: EditorState.color.
    Q_PROPERTY(ColorController *color READ color CONSTANT FINAL)
    // The selected clip rendered in every blend mode. QML: EditorState.blendPreview.
    Q_PROPERTY(BlendPreviewController *blendPreview READ blendPreview CONSTANT FINAL)
    // Keyframe panel editing and clip property rows. QML: EditorState.keyframes.
    Q_PROPERTY(KeyframeController *keyframes READ keyframes CONSTANT FINAL)
    // "Use as mask" on bin assets and timeline clips. QML: EditorState.masking.
    Q_PROPERTY(MaskingController *masking READ masking CONSTANT FINAL)
    Q_PROPERTY(SubtitleController *subtitles READ subtitles CONSTANT FINAL)
    // The caption style gallery. QML: EditorState.captions.
    Q_PROPERTY(CaptionStyleController *captions READ captions CONSTANT FINAL)
    Q_PROPERTY(TeleprompterController *teleprompter READ teleprompter CONSTANT FINAL)
    // Video restore and enhance (decompression, upscaling). QML: EditorState.restore.
    Q_PROPERTY(RestoreController *restore READ restore CONSTANT FINAL)
    // Face landmark tracking and Face Swap source ingest. QML: EditorState.faces.
    Q_PROPERTY(FaceTrackingController *faces READ faces CONSTANT FINAL)
    // Clip stabilization. QML: EditorState.stabilize.
    Q_PROPERTY(StabilizeController *stabilize READ stabilize CONSTANT FINAL)
    // Natural-language commands from Ctrl+K. QML: EditorState.commandBar.
    Q_PROPERTY(CommandBarController *commandBar READ commandBar CONSTANT FINAL)
    Q_PROPERTY(TrackingController *tracking READ tracking CONSTANT FINAL)
    // Local text-to-speech and the cloned-voice library. QML: EditorState.tts, EditorState.voices.
    Q_PROPERTY(TtsController *tts READ tts CONSTANT FINAL)
    Q_PROPERTY(VoiceLibrary *voices READ voices CONSTANT FINAL)
    // Output devices to choose between, each {id, label}; the first entry has an empty id and
    // means "whatever the system default is at the time", which is also the default choice.
    Q_PROPERTY(QList<drift::AudioOutputDevice> audioOutputDevices READ audioOutputDevices NOTIFY audioOutputDevicesChanged FINAL)
    Q_PROPERTY(QString audioOutputDeviceId READ audioOutputDeviceId WRITE setAudioOutputDeviceId
                   NOTIFY audioOutputDeviceIdChanged FINAL)
    // Audio recording (voiceover via microphone)
    Q_PROPERTY(bool isRecordingAudio READ isRecordingAudio NOTIFY audioRecordingStateChanged FINAL)
    Q_PROPERTY(bool isAudioRecordingPaused READ isAudioRecordingPaused NOTIFY audioRecordingPausedChanged FINAL)
    Q_PROPERTY(int recordingTrackIndex READ recordingTrackIndex NOTIFY audioRecordingStateChanged FINAL)
    Q_PROPERTY(float audioRecordLevel READ audioRecordLevel NOTIFY audioRecordLevelChanged FINAL)
    Q_PROPERTY(float audioRecordGain READ audioRecordGain WRITE setAudioRecordGain NOTIFY audioRecordGainChanged FINAL)
    Q_PROPERTY(double audioRecordSeconds READ audioRecordSeconds NOTIFY audioRecordSecondsChanged FINAL)
    Q_PROPERTY(int audioRecordLivePeakCount READ audioRecordLivePeakCount NOTIFY audioRecordLivePeaksChanged FINAL)
    Q_PROPERTY(QList<drift::MicrophoneDevice> availableMicrophones READ availableMicrophones NOTIFY availableMicrophonesChanged FINAL)
    Q_PROPERTY(QString currentMicrophoneName READ currentMicrophoneName NOTIFY currentMicrophoneChanged FINAL)
    Q_PROPERTY(QList<TrackView> tracks READ tracks NOTIFY tracksChanged FINAL)
    // A change token for the bindings that read `tracks` only to re-evaluate on an edit. Reading
    // the list for that rebuilt every clip in the project into QVariantMaps, once per binding,
    // per emission — with two dozen such bindings across the desktop and touch shells.
    Q_PROPERTY(quint32 tracksRevision READ tracksRevision NOTIFY tracksChanged FINAL)
    // Counts the renderer's news about scene lights and shadows that lightWarnings() reports.
    Q_PROPERTY(quint32 lightWarningsRevision READ lightWarningsRevision NOTIFY lightWarningsChanged FINAL)
    // For the bindings that only ask how many tracks there are, or whether there are any.
    Q_PROPERTY(int trackCount READ trackCount NOTIFY tracksChanged FINAL)
    // "Is the timeline empty?" — asked by the empty-state copy in both shells, which used to
    // answer it by serialising the project and looping over every track.
    Q_PROPERTY(int clipCount READ clipCount NOTIFY tracksChanged FINAL)
    // Whether the touch shell's grow/shrink-all-lanes buttons have anywhere left to go, for their
    // enabled state. Properties rather than invokables so QML gets real bindings: an invokable
    // would have to be given a dependency to re-evaluate on, and the only one available is
    // `tracks`, which rebuilds a QVariantList of every clip in the project each time it is read.
    Q_PROPERTY(bool canGrowTrackHeights READ canGrowTrackHeights NOTIFY tracksChanged FINAL)
    Q_PROPERTY(bool canShrinkTrackHeights READ canShrinkTrackHeights NOTIFY tracksChanged FINAL)
    Q_PROPERTY(double playheadSeconds READ playheadSeconds WRITE setPlayheadSeconds NOTIFY playheadSecondsChanged FINAL)
    // The same playhead, announced at most ~10 times a second while playing and on every change
    // otherwise. Inspectors bind this: a value readout does not need frame rate, and ~45 rows
    // re-evaluating per frame is a large share of the GUI thread during playback.
    Q_PROPERTY(double inspectorPlayheadSeconds READ playheadSeconds NOTIFY inspectorPlayheadChanged FINAL)
    Q_PROPERTY(double durationSeconds READ durationSeconds NOTIFY tracksChanged FINAL)
    Q_PROPERTY(bool playing READ playing WRITE setPlaying NOTIFY playingChanged FINAL)
    // Between beginScrub and endScrub. Preview overlays stand aside the way they do for
    // playback: the playhead moves on every scroll event, and re-resolving their clips each
    // time was most of what a scrub step cost on the GUI thread.
    Q_PROPERTY(bool scrubbing READ scrubbing NOTIFY scrubbingChanged FINAL)
    Q_PROPERTY(bool previewDragActive READ previewDragActive NOTIFY previewDragActiveChanged FINAL)
    Q_PROPERTY(bool snapEnabled READ snapEnabled WRITE setSnapEnabled NOTIFY snapEnabledChanged FINAL)
    Q_PROPERTY(bool rippleEnabled READ rippleEnabled WRITE setRippleEnabled NOTIFY rippleEnabledChanged FINAL)
    Q_PROPERTY(bool allowClipOverlap READ allowClipOverlap WRITE setAllowClipOverlap NOTIFY allowClipOverlapChanged FINAL)
  // Per-project UI prefs (serialized with the .drift file, not global QSettings).
    Q_PROPERTY(bool mediaGridMode READ mediaGridMode WRITE setMediaGridMode NOTIFY mediaGridModeChanged FINAL)
    // "grid" | "list" | "tree". mediaGridMode above is the older two-state view of the same
    // setting, kept because MCP and saved projects already speak it.
    Q_PROPERTY(QString mediaViewMode READ mediaViewMode WRITE setMediaViewMode NOTIFY mediaViewModeChanged FINAL)
    // True when the project canvas is taller than it is wide. The workspace arrangement
    // follows this until the user picks one; that override lives on PreferencesController.
    Q_PROPERTY(bool projectPortrait READ projectPortrait NOTIFY tracksChanged FINAL)
    Q_PROPERTY(bool recordKeyframes READ recordKeyframes WRITE setRecordKeyframes NOTIFY recordKeyframesChanged FINAL)
    Q_PROPERTY(bool positionLinked READ positionLinked WRITE setPositionLinked NOTIFY positionLinkedChanged FINAL)
    // drift::kKeyframeToleranceUs: the playhead is "on a key" within this many seconds of it.
    Q_PROPERTY(double keyframeToleranceSeconds READ keyframeToleranceSeconds CONSTANT FINAL)
    Q_PROPERTY(bool sizeLinked READ sizeLinked WRITE setSizeLinked NOTIFY sizeLinkedChanged FINAL)
    Q_PROPERTY(double masterVolume READ masterVolume
                   WRITE setMasterVolume NOTIFY masterVolumeChanged FINAL)
    Q_PROPERTY(bool masterMuted READ masterMuted
                   WRITE setMasterMuted NOTIFY masterMutedChanged FINAL)
    Q_PROPERTY(bool playbackBenchmarkRunning READ playbackBenchmarkRunning NOTIFY playbackBenchmarkRunningChanged FINAL)
    // Session-only localhost MCP for agents. Off at every launch, unless startOnLaunch
    // opts back in. QML: EditorState.mcp.running, EditorState.mcp.url, and the rest.
    Q_PROPERTY(McpController *mcp READ mcp CONSTANT FINAL)
    // The keyframe strip draws every animated property of the selected clip. This is the subset
    // the user has folded away: a view filter only — hiding a curve never changes what renders.
    Q_PROPERTY(QStringList keyframeGraphHiddenProperties READ keyframeGraphHiddenProperties
                   NOTIFY keyframeGraphVisibilityChanged FINAL)
    // Detected beats / onsets for the keyframe strip. Transient analysis state — never
    // saved with the project, cleared whenever the underlying audio could have moved.
    Q_PROPERTY(BeatAnalysisView beatAnalysis READ beatAnalysis NOTIFY beatAnalysisChanged FINAL)
    Q_PROPERTY(bool beatAnalysisRunning READ beatAnalysisRunning NOTIFY beatAnalysisChanged FINAL)
    Q_PROPERTY(bool beatsAvailable READ beatsAvailable NOTIFY beatAnalysisChanged FINAL)
    // The grid and the transients are independently shown and snapped to. Both come out of
    // one analysis pass — the tempo is derived from the same onset envelope — so these
    // gate display and snapping, not the DSP.
    Q_PROPERTY(bool beatGridVisible READ beatGridVisible WRITE setBeatGridVisible
                   NOTIFY beatAnalysisChanged FINAL)
    Q_PROPERTY(bool onsetsVisible READ onsetsVisible WRITE setOnsetsVisible
                   NOTIFY beatAnalysisChanged FINAL)
    Q_PROPERTY(bool subtitleEditing READ subtitleEditing WRITE setSubtitleEditing NOTIFY subtitleEditingChanged FINAL)
    Q_PROPERTY(int selectedSubtitleCue READ selectedSubtitleCue WRITE setSelectedSubtitleCue
                   NOTIFY selectedSubtitleCueChanged FINAL)
    Q_PROPERTY(bool undoAvailable READ undoAvailable NOTIFY undoStackChanged FINAL)
    Q_PROPERTY(bool redoAvailable READ redoAvailable NOTIFY undoStackChanged FINAL)
    Q_PROPERTY(QStringList undoHistory READ undoHistory NOTIFY undoHistoryChanged FINAL)
    Q_PROPERTY(int undoIndex READ undoIndex NOTIFY undoHistoryChanged FINAL)
    Q_PROPERTY(bool exportInProgress READ exportInProgress NOTIFY exportInProgressChanged FINAL)
    Q_PROPERTY(QUrl lastLocalExport READ lastLocalExport NOTIFY exportInProgressChanged FINAL)
    Q_PROPERTY(bool imageExportInProgress READ imageExportInProgress NOTIFY imageExportInProgressChanged FINAL)
    // True while (and after) an export an MCP agent started, until the next export begins.
    // The progress dialog closes itself when such an export ends: nobody at the desk asked for it.
    Q_PROPERTY(bool exportByAgent READ exportByAgent NOTIFY exportInProgressChanged FINAL)
    // True while (and after) an audio-only export, until the next export begins, so the progress
    // dialog says "audio" rather than "video".
    Q_PROPERTY(bool exportAudioOnly READ exportAudioOnly NOTIFY exportInProgressChanged FINAL)
    Q_PROPERTY(double exportProgress READ exportProgress NOTIFY exportProgressChanged FINAL)
    Q_PROPERTY(bool canShareExport READ canShareExport NOTIFY canShareExportChanged FINAL)
    Q_PROPERTY(QList<drift::ExportHistoryEntry> exportHistory READ exportHistory NOTIFY exportHistoryChanged FINAL)
    Q_PROPERTY(bool subtitleGenerating READ subtitleGenerating NOTIFY subtitleGeneratingChanged FINAL)
    Q_PROPERTY(double subtitleGenProgress READ subtitleGenProgress NOTIFY subtitleGenProgressChanged FINAL)
    Q_PROPERTY(QString subtitleGenStatus READ subtitleGenStatus NOTIFY subtitleGenStatusChanged FINAL)
    Q_PROPERTY(bool reverseRendering READ reverseRendering NOTIFY reverseRenderingChanged FINAL)
    Q_PROPERTY(double reverseRenderProgress READ reverseRenderProgress NOTIFY reverseRenderProgressChanged FINAL)
    Q_PROPERTY(QString reverseRenderStatus READ reverseRenderStatus NOTIFY reverseRenderStatusChanged FINAL)
    Q_PROPERTY(bool loudnessBusy READ loudnessBusy NOTIFY loudnessBusyChanged FINAL)
    Q_PROPERTY(double loudnessProgress READ loudnessProgress NOTIFY loudnessProgressChanged FINAL)
    // Multicam punching session. The live project is not touched until Save; switches rewrite a
    // staged copy that playback is pointed at so the program monitor shows the mix.
    Q_PROPERTY(bool multicamActive READ multicamActive NOTIFY multicamChanged FINAL)
    // One entry per selected camera: {trackIndex, label, clipName, hasClip, active}.
    Q_PROPERTY(QList<MulticamAngleView> multicamAngles READ multicamAngles NOTIFY multicamChanged FINAL)
    // Index into multicamAngles assigned at the playhead; -1 outside the session range.
    Q_PROPERTY(int multicamActiveAngle READ multicamActiveAngle NOTIFY multicamChanged FINAL)
    // Bumped whenever a fresh set of tiles lands; QML appends it as ?rev= to defeat the
    // URL-keyed image cache, the same way the segmentation window does.
    Q_PROPERTY(int multicamRevision READ multicamRevision NOTIFY multicamFramesChanged FINAL)
    // Staged program as a single lane: {start, duration, name, angle}. Empty before a session
    // has cameras.
    Q_PROPERTY(QList<MulticamProgramClip> multicamProgramClips READ multicamProgramClips NOTIFY multicamChanged FINAL)
    // There is enough imported video to build a rig from, and no visual clips that building one
    // would disturb. Drives the window's "set this up for me" offer.
    Q_PROPERTY(bool multicamCanSetUp READ multicamCanSetUp NOTIFY multicamChanged FINAL)
    Q_PROPERTY(int selectedTrack READ selectedTrack NOTIFY selectionChanged FINAL)
    Q_PROPERTY(int selectedClip READ selectedClip NOTIFY selectionChanged FINAL)
    Q_PROPERTY(QList<ClipRefView> selection READ selection NOTIFY selectionChanged FINAL)
    // Change token and size for the selection, so a clip delegate can ask "am I selected?" and
    // "is this a multi-selection?" without the whole selection being rebuilt into QVariantMaps
    // once per delegate — which made a marquee over N clips cost O(N^2) per mouse move.
    Q_PROPERTY(int selectionRevision READ selectionRevision NOTIFY selectionChanged FINAL)
    Q_PROPERTY(int selectionCount READ selectionCount NOTIFY selectionChanged FINAL)
    Q_PROPERTY(ClipView selectedClipData READ selectedClipData NOTIFY selectedClipDataChanged FINAL)
    Q_PROPERTY(double selectedClipRotationAtPlayhead READ selectedClipRotationAtPlayhead NOTIFY selectedClipRotationAtPlayheadChanged FINAL)
    Q_PROPERTY(SpatialClipView selectedClipSpatial READ selectedClipSpatial NOTIFY selectedClipSpatialChanged FINAL)
    Q_PROPERTY(QList<EffectView> selectedClipEffects READ selectedClipEffects NOTIFY selectedClipDataChanged FINAL)
    Q_PROPERTY(QList<EffectView> selectedClipAudioEffects READ selectedClipAudioEffects NOTIFY selectedClipDataChanged FINAL)
    Q_PROPERTY(AudioChainView selectedClipAudioChain READ selectedClipAudioChain NOTIFY selectedClipDataChanged FINAL)
    Q_PROPERTY(TransitionView selectedTransitionData READ selectedTransitionData NOTIFY selectedTransitionDataChanged FINAL)
    Q_PROPERTY(int selectedTransitionTrack READ selectedTransitionTrack NOTIFY selectedTransitionDataChanged FINAL)
    Q_PROPERTY(int selectedTransitionLeftClip READ selectedTransitionLeftClip NOTIFY selectedTransitionDataChanged FINAL)
    // Every set the picker offers: built-ins, the app-wide library, then copies carried by the
    // project for sets this machine's library does not have. Each {id, name, builtIn, active,
    // inLibrary, items}.
    Q_PROPERTY(QList<drift::GuideSetView> guideSets READ guideSets NOTIFY guidesChanged FINAL)
    // The items of every active set, flattened for drawing.
    Q_PROPERTY(QList<drift::GuideItem> guideItems READ guideItems NOTIFY guidesChanged FINAL)
    Q_PROPERTY(bool inlineTextEditing READ inlineTextEditing NOTIFY inlineTextEditingChanged FINAL)
    Q_PROPERTY(QList<drift::KeymapAction> actions READ actions NOTIFY shortcutsChanged FINAL)
    Q_PROPERTY(drift::Keymap *keymap READ keymap CONSTANT FINAL)
    Q_PROPERTY(drift::ControlSurfaceManager *surfaces READ surfaces CONSTANT FINAL)
    Q_PROPERTY(QList<drift::Bookmark> bookmarks READ bookmarks NOTIFY bookmarksChanged FINAL)
    Q_PROPERTY(bool workAreaActive READ workAreaActive NOTIFY workAreaChanged FINAL)
    Q_PROPERTY(double workAreaInSeconds READ workAreaInSeconds NOTIFY workAreaChanged FINAL)
    Q_PROPERTY(double workAreaOutSeconds READ workAreaOutSeconds NOTIFY workAreaChanged FINAL)
    Q_PROPERTY(bool loopWorkAreaEnabled READ loopWorkAreaEnabled WRITE setLoopWorkAreaEnabled
                   NOTIFY loopWorkAreaEnabledChanged FINAL)
    Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY lastMessageChanged FINAL)
    // Severity of lastMessage: "info" | "success" | "warning" | "error". Exists so
    // the QML toast host does not have to guess from the message wording — it used
    // to regex the prose, and none of the real failure strings matched, so a
    // corrupt-project open rendered as a neutral info toast.
    Q_PROPERTY(QString lastMessageSeverity READ lastMessageSeverity NOTIFY lastMessageChanged FINAL)
    // True when lastMessage came from an agent's own call and the agentNotifications preference
    // says not to show it: the text stays readable (MCP replies use it), only the toast is skipped.
    Q_PROPERTY(bool lastMessageQuiet READ lastMessageQuiet NOTIFY lastMessageChanged FINAL)
    Q_PROPERTY(int draggingAssetIndex READ draggingAssetIndex WRITE setDraggingAssetIndex NOTIFY draggingAssetIndexChanged FINAL)
    Q_PROPERTY(bool separateAudioAvailable READ canSeparateAudioSelection NOTIFY editCapabilitiesChanged FINAL)
    Q_PROPERTY(bool makeCompositeAvailable READ canMakeCompositeFromSelection NOTIFY editCapabilitiesChanged FINAL)
    Q_PROPERTY(bool transformTogetherAvailable READ canTransformSelectionTogether NOTIFY editCapabilitiesChanged FINAL)
    // Open composite tabs as [{id, name}], main timeline excluded; "" is the main timeline's id.
    Q_PROPERTY(QList<SequenceRef> sequenceTabs READ sequenceTabs NOTIFY sequenceTabsChanged FINAL)
    Q_PROPERTY(QString activeSequenceId READ activeSequenceId NOTIFY sequenceTabsChanged FINAL)
    Q_PROPERTY(bool unlinkAvailable READ canUnlinkSelection NOTIFY editCapabilitiesChanged FINAL)
    Q_PROPERTY(bool linkAvailable READ canLinkSelection NOTIFY editCapabilitiesChanged FINAL)
    Q_PROPERTY(bool mergeAvailable READ canMergeSelection NOTIFY editCapabilitiesChanged FINAL)
    Q_PROPERTY(bool textToSubtitleAvailable READ canConvertSelectionToSubtitle NOTIFY editCapabilitiesChanged FINAL)
    // False until the user picks a launch layout (or decides later via first-clip setup / load).
    Q_PROPERTY(bool projectLayoutChosen READ projectLayoutChosen NOTIFY projectLayoutChosenChanged FINAL)

public:
    explicit AppController(AssetLibrary *assetLibrary, QObject *parent = nullptr);
    ~AppController() override;

    // The first half of applyProjectJson. Touches no controller state, so a load runs it on a
    // worker and hands the result to applyParsedProject on the GUI thread.
    struct ParsedSession {
        bool snapEnabled = true;
        bool rippleEnabled = false;
        bool allowClipOverlap = false;
        std::optional<QString> mediaViewMode;
        std::optional<bool> loopWorkArea;
        bool hasPlayhead = false;
        drift::TimeUs playheadUs = 0;
        bool guidesPresent = false;
        bool guidesEnabled = false;
        QStringList guidesActive;
        QList<drift::GuideSet> guideSets;
        std::optional<int> historySteps;
        std::optional<bool> historyPersist;
    };
    struct ParsedProject {
        drift::Project project;
        std::optional<ParsedSession> session;
        std::optional<drift::StoredHistory> history;
        // A crash-recovery file: its history belongs to the session that crashed, so it is
        // restored in the "session" history mode too.
        bool fromRecovery = false;
        // What a damaged or newer file left out, and what the next save has to write back of it.
        drift::parts::LoadReport report;
        drift::parts::PreservedParts preserved;
    };
    static ParsedProject parsedFrom(drift::parts::LoadedParts loaded);
    [[nodiscard]] static Expected<ParsedProject> parseProjectJson(const QByteArray &data);
    [[nodiscard]] static Expected<ParsedProject> parseProjectJson(const QJsonObject &root);

    AssetLibrary *assetLibrary() const { return m_assetLibrary; }
    CloudProviders *cloudProviders() const { return m_cloud; }
    MediaBinController *bin() const { return m_bin; }
    SourceLabController *sourceLab() const { return m_sourceLab; }
    MediaRepairController *mediaRepair() const { return m_mediaRepair; }
    InterchangeController *interchange() const { return m_interchange; }
    PlaybackEngine *playback() { return &m_playback; }
    PreviewController *preview() const { return m_preview; }
    drift::manip::DragSession *drag() const { return m_drag; }
    PreferencesController *preferences() const { return m_preferences; }
    ProjectFileController *projectFile() const { return m_projectFile; }
    StorageController *storage() const { return m_storage; }
    AssetPreviewController *assetPreview() const { return m_assetPreview; }
    SpeedCurveController *speedCurve() const { return m_speedCurve; }
    CurveEditorController *curves() const { return m_curves; }
    SegmentationController *segmentation() const { return m_segmentation; }
    SceneDetectController *scenes() const { return m_sceneDetect; }
    DepthController *depth() const { return m_depth; }
    BakeController *bakes() const { return m_bakes; }
    DenoiseController *denoise() const { return m_denoise; }
    VoiceIsolationController *voiceIsolation() const { return m_voiceIsolation; }
    CaptureController *capture() const { return m_capture; }
    AudioAlignController *audioAlign() const { return m_audioAlign; }
    EqualizerController *equalizer() const { return m_equalizer; }
    ColorController *color() const { return m_color; }
    BlendPreviewController *blendPreview() const { return m_blendPreview; }
    KeyframeController *keyframes() const { return m_keyframes; }
    MaskingController *masking() const { return m_masking; }
    SubtitleController *subtitles() const { return m_subtitles; }
    CaptionStyleController *captions() const { return m_captions; }
    TeleprompterController *teleprompter() const { return m_teleprompter; }
    RestoreController *restore() const { return m_restore; }
    FaceTrackingController *faces() const { return m_faces; }
    StabilizeController *stabilize() const { return m_stabilize; }
    CommandBarController *commandBar() const { return m_commandBar; }
    // Null only while this object is built and torn down.
    drift::scenegraph::SceneGraphService *sceneGraph() const { return m_sceneGraph; }
    TrackingController *tracking() const { return m_tracking; }
    TtsController *tts() const { return m_tts; }
    VoiceLibrary *voices() const { return m_voices; }
    McpController *mcp() const { return m_mcpController; }
    drift::Keymap *keymap() const { return m_keymap; }
    drift::ControlSurfaceManager *surfaces() const { return m_surfaces; }
    QList<drift::AudioOutputDevice> audioOutputDevices() const;
    QString audioOutputDeviceId() const { return m_audioOutputDeviceId; }
    void setAudioOutputDeviceId(const QString &id);

    bool isRecordingAudio() const;
    bool isAudioRecordingPaused() const;
    int recordingTrackIndex() const;
    float audioRecordLevel() const;
    float audioRecordGain() const;
    Q_INVOKABLE void setAudioRecordGain(float gain);
    double audioRecordSeconds() const;
    int audioRecordLivePeakCount() const;
    Q_INVOKABLE QList<float> audioRecordLivePeakColumns(double first, double count, int columns) const;
    QList<drift::MicrophoneDevice> availableMicrophones() const;
    QString currentMicrophoneName() const;

    Q_INVOKABLE void startAudioRecording(int trackIndex = -1);
    Q_INVOKABLE void pauseAudioRecording();
    Q_INVOKABLE void resumeAudioRecording();
    Q_INVOKABLE void toggleAudioRecordingPause();
    Q_INVOKABLE void stopAudioRecording();
    Q_INVOKABLE void cancelAudioRecording();
    Q_INVOKABLE void selectMicrophone(const QString &id);
    // Act on the focused clip, the same scope as the MCP analyze_loudness / normalize_volume tools.
    Q_INVOKABLE void startFocusedClipLoudness(bool normalize, double targetLufs);
    Q_INVOKABLE void cancelFocusedClipLoudness();
    // Handing out a mutable pointer is the point past which this object can no longer know what
    // happened to the project, so the derived caches are dropped here rather than trusted. Two
    // bool writes, and nothing in src/ takes this overload — it exists for tests and for code
    // that edits the project behind the controller's back, which is exactly the case that would
    // otherwise read a stale tracks() list.
    drift::Project *project()
    {
        m_tracksCacheValid = false;
        m_durationCacheValid = false;
        return &m_project;
    }
    const drift::Project *project() const { return &m_project; }

    QList<TrackView> tracks() const;
    // The clips of one track, as a role model. This is where the timeline delegate's data lives;
    // `tracks` above carries only what the panel's JS helpers need to lay a row out. Index slots
    // are never reused or freed, so a model handed to a Repeater stays valid for the session.
    Q_INVOKABLE TimelineClipsModel *clipsModel(int trackIndex) const;
    quint32 tracksRevision() const { return m_tracksRevision; }
    quint32 lightWarningsRevision() const { return m_lightWarningsRevision; }
    int trackCount() const { return m_project.tracks().size(); }
    int clipCount() const;
    double playheadSeconds() const;
    double durationSeconds() const;
    // The span covering every clip on a video or audio track, for the subtitle lane's voice
    // waveform. In C++ because the QML that needed it was reading the whole `tracks` graph.
    Q_INVOKABLE MediaExtent mediaExtentSeconds() const;
    bool playing() const { return m_playing; }
    bool previewDragActive() const { return m_previewDragActive; }
    bool snapEnabled() const { return m_snapEnabled; }
    bool rippleEnabled() const { return m_rippleEnabled; }
    bool allowClipOverlap() const { return m_allowClipOverlap; }
    bool projectPortrait() const { return m_project.height() > m_project.width(); }
    bool mediaGridMode() const { return m_mediaViewMode == QLatin1String("grid"); }
    QString mediaViewMode() const { return m_mediaViewMode; }
    bool recordKeyframes() const { return m_recordKeyframes; }
    bool positionLinked() const { return m_positionLinked; }
    static double keyframeToleranceSeconds() { return drift::usToSeconds(drift::kKeyframeToleranceUs); }
    void setPositionLinked(bool linked);
    bool sizeLinked() const { return m_sizeLinked; }
    void setSizeLinked(bool linked);
    double masterVolume() const;
    void setMasterVolume(double volume);
    bool masterMuted() const;
    void setMasterMuted(bool muted);
    // Every clip in the project as a flat run of numbers — lane, clip-type code, start seconds,
    // duration seconds — for the overview strip's canvas. Flat because the strip repaints off
    // it: a list of numbers costs a fraction of what converting the clip graph to JS does.
    Q_INVOKABLE QList<double> timelineOverviewBlocks() const;
    // How many bands the strip splits its height into. Adjustment lanes are drawn inside their
    // parent's row on the timeline and get no band of their own here.
    Q_INVOKABLE int timelineOverviewLaneCount() const;
    QStringList keyframeGraphHiddenProperties() const { return m_keyframeGraphHiddenProperties; }
    bool subtitleEditing() const { return m_subtitleEditing; }
    int selectedSubtitleCue() const { return m_selectedSubtitleCue; }
    bool undoAvailable() const { return m_undoStack.canUndo(); }
    bool redoAvailable() const { return m_undoStack.canRedo(); }
    QStringList undoHistory() const;
    int undoIndex() const { return m_undoStack.index(); }
    bool exportInProgress() const { return m_exportInProgress; }
    QUrl lastLocalExport() const;
    bool imageExportInProgress() const { return m_imageExportInProgress; }
    // Which document is open; see m_documentGeneration. MCP replies compare clips only within one.
    quint64 documentGeneration() const { return m_documentGeneration; }
    bool exportByAgent() const { return m_exportByAgent; }
    bool exportAudioOnly() const { return m_exportAudioOnly; }
    // Set by the MCP dispatcher around the call that starts an export, so the start
    // records who asked for it. Not invokable.
    void setExportRequestedByAgent(bool byAgent) { m_exportRequestedByAgent = byAgent; }
    double exportProgress() const;
    bool canShareExport() const;
    QList<drift::ExportHistoryEntry> exportHistory() const;
    bool subtitleGenerating() const { return m_subtitleGenerating; }
    double subtitleGenProgress() const { return m_subtitleGenProgress; }
    QString subtitleGenStatus() const { return m_subtitleGenStatus; }
    bool reverseRendering() const { return m_reverseRendering; }
    double reverseRenderProgress() const { return m_reverseProgress; }
    QString reverseRenderStatus() const { return m_reverseStatus; }
    bool loudnessBusy() const { return m_loudnessBusy; }
    double loudnessProgress() const { return m_loudnessProgress; }
    int selectedTrack() const { return m_selectedTrack; }
    int selectedClip() const { return m_selectedClip; }
    QList<ClipRefView> selection() const;
    int selectionRevision() const { return m_selectionRevision; }
    int selectionCount() const { return m_selection.size(); }

    // For the scene-graph timeline, which draws in C++ and should not go through QVariant.
    // Same values the QML waveform and filmstrip queries return; empty means still decoding.
    QVector<float> waveformDisplayPeaks(const QString &path, double startSeconds, double durSeconds,
                                        int buckets, int audioStreamIndex, int channel = -1) const;
    QStringList waveformChannelNames(const QString &path, int audioStreamIndex) const;
    QString filmstripTilePath(const QString &path, int level, qint64 index,
                              int rotationCorrection) const;
    ClipView selectedClipData() const;
    double selectedClipRotationAtPlayhead() const;
    SpatialClipView selectedClipSpatial() const;
    QList<EffectView> selectedClipEffects() const;
    QList<EffectView> selectedClipAudioEffects() const;
    AudioChainView selectedClipAudioChain() const;
    TransitionView selectedTransitionData() const;
    int selectedTransitionTrack() const { return m_selectedTransitionTrack; }
    int selectedTransitionLeftClip() const { return m_selectedTransitionLeftClip; }
    QList<drift::GuideSetView> guideSets() const;
    QList<drift::GuideItem> guideItems() const;
    Q_INVOKABLE void setGuideSetActive(const QString &id, bool active);
    // Edges of the active guides for a canvas of this size, in px.
    Q_INVOKABLE drift::GuideSnapTargets guideSnapTargets(double width, double height) const;
    // Library editing. Built-in sets and project-only copies are read-only; each returns the new id.
    Q_INVOKABLE QString createGuideSet(const QString &name);
    Q_INVOKABLE QString duplicateGuideSet(const QString &id);
    Q_INVOKABLE void renameGuideSet(const QString &id, const QString &name);
    Q_INVOKABLE void deleteGuideSet(const QString &id);
    // Copies a set the project carries into this machine's library.
    Q_INVOKABLE void saveGuideSetToLibrary(const QString &id);
    Q_INVOKABLE QString addGuideItem(const QString &setId, const QString &kind);
    // key: pos, left, top, right, bottom, aspectW, aspectH, color, opacity or locked.
    Q_INVOKABLE void setGuideItemProperty(const QString &setId, const QString &itemId,
                                          const QString &key, const QVariant &value);
    Q_INVOKABLE void removeGuideItem(const QString &setId, const QString &itemId);
    QList<drift::KeymapAction> actions() const;
    QList<drift::Bookmark> bookmarks() const;
    bool workAreaActive() const { return m_project.hasWorkArea(); }
    double workAreaInSeconds() const;
    double workAreaOutSeconds() const;
    bool loopWorkAreaEnabled() const { return m_loopWorkAreaEnabled; }
    void setLoopWorkAreaEnabled(bool enabled);
    QString lastMessage() const { return m_lastMessage; }
    QString lastMessageSeverity() const { return m_lastMessageSeverity; }
    bool lastMessageQuiet() const { return m_lastMessageQuiet; }
    int draggingAssetIndex() const { return m_draggingAssetIndex; }
    void setDraggingAssetIndex(int index);

    void setPlayheadSeconds(double seconds);
    void setPlaying(bool playing);
    void setSnapEnabled(bool enabled);
    void setRippleEnabled(bool enabled);
    void setAllowClipOverlap(bool enabled);
    void setMediaGridMode(bool enabled);
    void setMediaViewMode(const QString &mode);
    void setRecordKeyframes(bool enabled);
    Q_INVOKABLE drift::DebugInfo debugInfo() const;
    Q_INVOKABLE QString debugInfoText() const;
    Q_INVOKABLE void copyDebugInfo();
    // Plain text to the system clipboard, for QML with no TextEdit to copy from (the toast's
    // Copy button). An empty string leaves the clipboard alone.
    Q_INVOKABLE void copyText(const QString &text) const;

    // Playback diagnostics. The environment and counter half is cheap enough to call whenever
    // the dialog opens; the benchmark decodes for a couple of seconds and so runs off the GUI
    // thread and answers with playbackBenchmarkFinished.
    bool playbackBenchmarkRunning() const { return m_benchmarkRunning.load(); }
    Q_INVOKABLE drift::PlaybackDiagnosticsInfo playbackDiagnostics() const;
    Q_INVOKABLE void startPlaybackBenchmark();
    // One paste for a bug report: host facts and codec support followed by what playback is
    // actually doing. Split across two clipboard copies, reporters send whichever tab they
    // happened to have open, which is rarely the one that explains the problem.
    //
    // `benchmarks` carries only the sweep's own results — the live rows are collected here,
    // beside the host facts. Taking them from the dialog instead meant the two halves of a
    // pasted report described different moments: the rows were captured when the dialog opened
    // and never refreshed, so a report could say NVDEC in one section and Direct3D 11 in the
    // other, for the same machine, in the same paste.
    Q_INVOKABLE void copyDiagnosticsReport(const QList<drift::BenchmarkResult> &benchmarks);


    JobRegistry *jobRegistry() const { return m_jobs; }

    struct GeneratedAudioImport
    {
        bool ok = false;
        QString errorCode; // "not_found" | "import_failed"
        QString error;
        QString assetId;
        double durationSeconds = -1.0; // -1 when the asset has no probed duration yet
        QString clipId;                // set when a clip was placed
    };
    // Imports an audio file the app generated, waits for its probe, records `generator` on the
    // asset and, with `place`, drops a clip at atSeconds. track < 0 picks the first audio lane with
    // room for the whole clip, else a new one. Blocks in a nested event loop: GUI thread only.
    GeneratedAudioImport importGeneratedAudio(const QString &path, const QJsonObject &generator,
                                              bool place, double atSeconds, int track);

    struct GeneratedAudioPlacement
    {
        QString path; // already imported through importGeneratedAudio
        double atSeconds = 0.0;
    };
    // Lays the clips out on new audio tracks as one undo step. A clip that would overlap the
    // previous one on a lane goes on the next lane that is free, adding lanes as needed. Returns
    // how many clips were placed.
    int placeGeneratedAudioOnNewTracks(const QList<GeneratedAudioPlacement> &items,
                                       const QString &undoText);

    void setAddonManager(AddonManager *manager);
    void setMarketplace(const McpMarketContext &context) { m_marketplace = context; }
    const McpMarketContext &marketplace() const { return m_marketplace; }
    AddonManager *addonManager() const { return m_addonManager; }
    // Strip chip click — folds `prop`'s curve away, or brings it back. Purely a view filter: the
    // chip stays put either way, and the animation keeps playing while it is hidden.
    Q_INVOKABLE void toggleKeyframeGraphPropertyVisible(const QString &prop);
    // Editing a property's value/diamond/interpolation un-hides its curve, so the thing just
    // edited is the thing on screen.
    Q_INVOKABLE void showKeyframeGraphProperty(const QString &prop);
    void setSubtitleEditing(bool editing);
    void setSelectedSubtitleCue(int index);
    void setProjectName(const QString &name);

    Q_INVOKABLE void addClipFromAsset(int assetIndex);
    // Multi-select "Add to timeline": each asset lands on its own kind-appropriate default
    // track (creating one if needed, exactly like addClipFromAsset), placed back to back in
    // the given order starting at the playhead — not all stacked on top of each other at the
    // same start time. One undo step for the whole batch.
    Q_INVOKABLE void addClipsFromAssets(const QStringList &assetIds);
    Q_INVOKABLE void addClipFromAssetAt(int assetIndex, int trackIndex, double atSeconds);
    Q_INVOKABLE void addClipFromAssetOnNewTrack(int assetIndex, double atSeconds);
    // Same, but the new track goes at insertIndex rather than always on top, so
    // a timeline drop can create a lane below the tracks as well as above them.
    Q_INVOKABLE void addClipFromAssetOnNewTrackAt(int assetIndex, int insertIndex, double atSeconds);
    Q_INVOKABLE int clipCountForAsset(int assetIndex) const;
    // Clips per asset id over the whole project, composites included, in one pass (the same
    // count clipCountForAsset gives one asset). Assets no clip uses are absent.
    QHash<QString, int> clipCountsByAsset() const;
    // Assets other assets were made from (a stabilized render's original, by its generator's
    // sourceAssetId), with how many each: re-making the render needs the original in the bin,
    // so these are in use even with no clips.
    QHash<QString, int> derivedAssetCounts() const;
    Q_INVOKABLE bool removeAsset(int assetIndex);
    // Multi-select bulk removal, one undo step for the whole batch. Like removeAsset, refuses
    // the whole batch if any id is still referenced by a clip (see clipCountForAsset) — the
    // guard is enforced here, not just by the QML confirmation flow, so a caller that skips
    // that flow can't orphan a timeline clip. Ids that no longer resolve are skipped.
    // Returns how many were actually removed.
    Q_INVOKABLE int removeAssets(const QStringList &assetIds);

    // Explicit destructive variant used only after user confirmation. Removes every
    // timeline clip referencing the selected assets, cleans transitions that reference
    // those clips, then removes the assets from the project. The source files on disk
    // are never touched. The whole operation is recorded as one undo step.
    Q_INVOKABLE int removeAssetsAndClips(const QStringList &assetIds);
    // Bin label only — does not rename the file on disk or rewrite clip names.
    Q_INVOKABLE bool renameAsset(int assetIndex, const QString &name);
    // Bin-preview orientation for a video asset (absolute 0/90/180/270; -1 = the file's own tag),
    // as one undoable edit — AssetLibrary::setAssetRotation on its own leaves no undo entry.
    Q_INVOKABLE bool setAssetRotation(int assetIndex, int degrees);
    // Crop a video/image clip to a normalised source window, as one undoable edit. `angle` is the
    // straighten (Clip::sourceFrameAngle); NaN, the default, keeps the clip's current one.
    Q_INVOKABLE bool setClipSourceFrame(const QString &clipId, double x, double y, double w, double h,
                                        double angle = qQNaN());
    // The crop box (normalised) fitted inside the source turned by `angle` (drift::fitCropInsideRotation),
    // as a rect. srcW/srcH are the displayed source size; the box comes back unchanged
    // when they are unknown (<= 0).
    Q_INVOKABLE QRectF fitSourceFrameToStraighten(double x, double y, double w, double h,
                                                  double angle, int srcW, int srcH) const;
    Q_INVOKABLE bool trackAcceptsAsset(int trackIndex, int assetIndex) const;
    Q_INVOKABLE QString trackTypeForAsset(int assetIndex) const;
    // The same two questions asked of a bare media kind ("video", "audio", "image", ...) rather
    // than of a bin row. A file dragged in from the file manager has no row yet — it is not
    // imported until it is dropped — but its extension already says which track it belongs on,
    // which is all the drag preview needs to promise a landing spot.
    Q_INVOKABLE bool trackAcceptsKind(int trackIndex, const QString &mediaKind) const;
    Q_INVOKABLE QString trackTypeForKind(const QString &mediaKind) const;
    // presetId applies a built-in style pack on create; empty keeps the default text style.
    Q_INVOKABLE void addTextClip(const QString &text, double atSeconds,
                                 const QString &presetId = QString(), int trackIndex = -1);
    Q_INVOKABLE void addSubtitleClip(double atSeconds);
    // Import a SubRip (.srt) file as a new subtitle clip at the playhead (or atSeconds).
    Q_INVOKABLE bool importSubtitleFile(const QUrl &url, double atSeconds = -1.0);
    // Replace cues on an existing subtitle clip from a .srt file.
    Q_INVOKABLE bool importSubtitleFileIntoClip(int trackIndex, int clipIndex, const QUrl &url);
    // Export a subtitle clip's cues to a .srt file. Timestamps are clip-local unless timelineTimes,
    // which offsets them by the clip's start so they line up with the exported video.
    Q_INVOKABLE bool exportSubtitleFile(int trackIndex, int clipIndex, const QUrl &url,
                                        bool timelineTimes = false);
    // maxWordsPerCue caps words per caption; 0 keeps the recommended (character-width) packing.
    Q_INVOKABLE void generateSubtitlesForClip(int trackIndex, int clipIndex,
                                              const QString &language = QString(),
                                              int maxWordsPerCue = 0);
    // Captions every selected video/audio clip into one subtitle clip (falls back to the focused
    // clip). Returns false when the selection cannot be transcribed, e.g. clips overlap in time.
    // emphasis / emoji run the caption auto emphasis over the new cues.
    Q_INVOKABLE bool generateSubtitlesForSelection(const QString &language = QString(),
                                                   int maxWordsPerCue = 0, bool emphasis = false,
                                                   bool emoji = false);
    // Same, for the given (track, clip) pairs instead of the selection.
    bool generateSubtitlesForClips(const QList<QPair<int, int>> &pairs, const QString &language = QString(),
                                   int maxWordsPerCue = 0, bool emphasis = false, bool emoji = false);
    // Captions every video/audio clip on the track within [startSec, endSec) into one subtitle clip.
    bool generateSubtitlesForRange(int trackIndex, double startSec, double endSec,
                                   const QString &language = QString(), int maxWordsPerCue = 0);
    Q_INVOKABLE void cancelSubtitleGeneration();
    Q_INVOKABLE QList<drift::WhisperLanguageView> whisperLanguages();

    // Starts a punching session from the current video selection (two or more clips on
    // distinct tracks). Returns false when there is nothing to punch and no empty-timeline
    // setup to offer; the window should stay closed.
    Q_INVOKABLE bool beginMulticamSession();
    Q_INVOKABLE void endMulticamSession();
    bool multicamActive() const { return m_multicamActive; }
    QList<MulticamAngleView> multicamAngles() const;
    int multicamActiveAngle() const;
    quint64 multicamPlayheadSignature() const;
    int multicamRevision() const { return m_multicamRevision; }
    QList<MulticamProgramClip> multicamProgramClips() const;
    bool multicamCanSetUp() const;
    // One video track per imported camera, stacked from the top, extras muted. One undoable
    // edit; if a session is already open it then snapshots those clips as the cameras.
    Q_INVOKABLE void setUpMulticamFromAssets();
    // Punch `angleIndex` at the playhead on the staged copy. The live project is untouched.
    Q_INVOKABLE void switchMulticamAngle(int angleIndex);
    Q_INVOKABLE void saveMulticamAsSeparateTracks();
    Q_INVOKABLE void saveMulticamCombined();

    Q_INVOKABLE void clearClipSpeedCurve(int trackIndex, int clipIndex);
    void addSpeedPointAtPlayhead();

    Q_INVOKABLE void setTransitionEasing(int trackIndex, const QString &transitionId,
                                         const QString &curve, const QVariantList &handles = {});


    // Whether the optional object-labelling pass can run. False until the object-model
    // addon is installed, which is what the panel's toggle is gated on.
    Q_INVOKABLE bool objectDetectionAvailable() const;
    // shapeKind/shapeId is a catalog id from builtinShapes(), which is not always a ShapeKind name:
    // "circle" and "ellipse" are the same kind with different default aspects.
    Q_INVOKABLE void addShapeClip(const QString &shapeKind, double atSeconds);
    Q_INVOKABLE void addShapeClipAt(const QString &shapeId, int trackIndex, double atSeconds);
    Q_INVOKABLE void addAdjustmentClip(double atSeconds = -1.0, double durationSeconds = -1.0);
    Q_INVOKABLE void addAdjustmentClipAt(int trackIndex, double atSeconds = -1.0, double durationSeconds = -1.0);
    Q_INVOKABLE void addAdjustmentClipWithEffect(const QString &effectId, int trackIndex = -1, double atSeconds = -1.0, double durationSeconds = -1.0);

    // Adjustment tracks and lanes. `kind` is "videoEffects" | "audioEffects" | "mask".
    //
    // A standalone track applies to everything composited below it; a lane is nested in one
    // track and applies only to that track's clips. Which of the two you get is the whole
    // difference between the two placements, so they are separate calls rather than a flag.
    Q_INVOKABLE void addAdjustmentTrack(const QString &kind);
    // False, with the reason, for an effect that reads one clip's face landmarks or depth map
    // aimed at a standalone adjustment layer (trackIndex < 0 means a new one): the canvas it
    // grades has neither, so the effect would silently do nothing.
    [[nodiscard]] Expected<> effectFitsTrack(int trackIndex, const QString &effectId) const;
    // Move an adjustment clip between the two placements. Both unlink it first: a pinned
    // adjustment belongs to its clip's track, so re-scoping it would leave the link meaningless.
    // `atSeconds` < 0 keeps the adjustment where it is on the timeline; a drag passes the
    // position it was released at.
    Q_INVOKABLE void moveAdjustmentToLane(int fromTrack, int fromClip, int parentTrackIndex,
                                          double atSeconds = -1.0);
    Q_INVOKABLE void moveAdjustmentToOwnTrack(int fromTrack, int fromClip,
                                              double atSeconds = -1.0);
    // Release an adjustment from the clip it is pinned to, leaving it where it is. Its edges
    // become draggable and it stops following the clip.
    Q_INVOKABLE void unlinkAdjustment(int trackIndex, int clipIndex);
    Q_INVOKABLE void relinkAdjustment(int trackIndex, int clipIndex, int mediaTrack, int mediaClip);
    Q_INVOKABLE void addStickerClip(const QString &stickerId, double atSeconds,
                                    int trackIndex = -1);
    Q_INVOKABLE QList<drift::StickerView> builtinStickers() const;
    // custom marks categories from packs the user imported.
    Q_INVOKABLE QList<drift::StickerCategoryView> builtinStickerCategories() const;
    // The user's imported packs.
    Q_INVOKABLE QList<drift::StickerPackView> customStickerPacks() const;
    // A .zip or a folder of .png/.webp images, with an optional manifest.json. Reports in the
    // toast; returns the installed pack, or an empty result on failure.
    Q_INVOKABLE drift::StickerPackImportView importStickerPack(const QUrl &url);
    Q_INVOKABLE bool removeStickerPack(const QString &packId);
    // The full emoji set behind the sticker packs; empty until the pack carrying the font is
    // installed.
    Q_INVOKABLE QList<drift::EmojiView> emojiCatalog() const;
    Q_INVOKABLE QStringList emojiGroups() const;
    Q_INVOKABLE QString emojiFontFamily() const;
    Q_INVOKABLE void addEmojiClip(const QString &emoji, const QString &name, double atSeconds,
                                  int trackIndex = -1);
    Q_INVOKABLE QList<drift::ShapeView> builtinShapes() const;
    Q_INVOKABLE QList<drift::ShapeCategoryView> builtinShapeCategories() const;
    // The scene camera as the preview's camera overlay needs it: {active, track, clip} plus the
    // camera values (eye, rotation, point of interest, zoom), all at the playhead. Taken once when a drag starts, so the drag solves from a
    // fixed starting point instead of accumulating its own rounding.
    Q_INVOKABLE CameraState cameraStateAtPlayhead() const;
    // The same at any time. With trackIndex >= 0 it reads that camera clip even when it does not
    // cover `seconds` (its keys clamp to the clip's ends); otherwise the camera covering `seconds`.
    // Adds start/dur (the clip's span, seconds) and eye:[x,y,z], the viewpoint in world px.
    CameraState cameraStateAt(double seconds, int trackIndex = -1, int clipIndex = -1) const;
    Q_INVOKABLE double cameraZoomFromFocalLength(double millimetres) const;
    Q_INVOKABLE double cameraZoomFromFov(double degrees) const;
    Q_INVOKABLE void setCameraAimAtTarget(int trackIndex, int clipIndex, bool enabled);
    // A Camera clip's lens settings (Clip::lens); unset fields stay as they are. The numbers are
    // keyframe tracks, written at `atSeconds` (< 0: the playhead) under the edit rule, or as keys
    // with `keyframe`. Values are clamped to their ranges (core/project/sources/CameraLens.h).
    struct LensPatch
    {
        std::optional<bool> depthOfField = {};
        std::optional<double> focusDistance = {};
        std::optional<double> fStop = {};
        std::optional<bool> fog = {};
        std::optional<QColor> fogColor = {};
        std::optional<double> fogStart = {};
        std::optional<double> fogDensity = {};
    };
    // One undo step. True when it changed something; an error, with nothing written, when the clip is
    // no camera or a key would fall outside the clip.
    [[nodiscard]] Expected<bool> setCameraLens(int trackIndex, int clipIndex, const LensPatch &patch, double atSeconds,
                                               bool keyframe, const QString &undoText);
    Q_INVOKABLE void setCameraDepthOfField(int trackIndex, int clipIndex, bool enabled);
    Q_INVOKABLE void setCameraFog(int trackIndex, int clipIndex, bool enabled);
    Q_INVOKABLE void setCameraFogColor(int trackIndex, int clipIndex, const QString &color);
    Q_INVOKABLE void previewSetCameraFogColor(int trackIndex, int clipIndex, const QString &color);
    // How far a clip's centre is in front of a Camera clip's eye at `seconds`, along the camera's
    // view, in project px, with the transform layers over the clip taken into account. Empty when
    // the centre is not in front of the eye, or either clip is not there.
    std::optional<double> cameraFocusDistanceTo(int cameraTrack, int cameraClip, int targetTrack, int targetClip,
                                                double seconds) const;
    // Focuses the camera on a clip at the playhead (the menu lists lightAimTargets): sets the focus
    // distance to cameraFocusDistanceTo, as a key where it already animates. One undo step. A
    // distance, not a link: a clip that moves needs the focus keyed again. Says why when it cannot.
    Q_INVOKABLE bool focusCameraOn(int trackIndex, int clipIndex, int targetTrack, int targetClip);
    // "Nearest / farthest sharp" at `atSeconds` (< 0: the playhead) for the inspector, in project px;
    // empty with depth of field off.
    Q_INVOKABLE QString cameraSharpRangeText(int trackIndex, int clipIndex, double atSeconds = -1.0) const;
    static QStringList cameraMoveIds();
    // The named moves as {id, label}, in the order the add-camera-move menu lists them.
    Q_INVOKABLE QList<CameraMovePreset> cameraMovePresets() const;
    // Keys the named move on a camera clip over start..end (timeline seconds, inside the clip), as one
    // undo step. amount <= 0 or !hasAmount takes the move's own default; centre (x,y,z) is the orbit
    // pivot, the canvas centre when !hasCentre. Returns {props, from, to}, or {error} when nothing was written.
    QVariantMap applyCameraMove(int trackIndex, int clipIndex, const QString &move, double start, double end,
                                const QString &easing, bool hasAmount, double amount, bool hasCentre,
                                const QVector3D &centre);
    // The menu's entry point: the camera is the selected camera clip, else the one under the playhead;
    // the span is the work area, else the selected clip, else two seconds from the playhead, trimmed
    // to the camera clip. Failures go to the status line.
    Q_INVOKABLE bool addCameraMove(const QString &move);
    // Where a clip's centre sits in the 3D world (canvas px from the top-left, y down, +z away from
    // the viewer) at `seconds`. Ignores any transform-layer parent.
    QVariantList clipWorldCentreAt(int trackIndex, int clipIndex, double seconds) const;

    // Asset drag-and-drop. One resolver for every kind a browser can lift (AssetDrag.qml has
    // the list; media keeps its own asset-index path), shared by the desktop and phone
    // timelines and both previews (the preview's own pair is on PreviewController). plan* only says what a drop would do — the hover outline
    // comes from it — and drop* does exactly that, so the two cannot disagree.
    //
    // A plan is {accepted, mode, track, clip, landingStart, landingDuration, newTrackIndex,
    // message}; mode is "clip" (applied to a clip), "gap" (lands on the track), "newTrack",
    // "junction" (between two clips), or "canvas" (a preview drop). `newTrackIndex` >= 0 asks
    // for a fresh track inserted at that index.
    Q_INVOKABLE bool trackAcceptsDropKind(int trackIndex, const QString &kind) const;
    Q_INVOKABLE bool isPlaceableDropKind(const QString &kind) const;
    Q_INVOKABLE drift::AssetDropPlan planAssetDrop(const QString &kind, const QString &payload, int trackIndex,
                                                   double seconds, int newTrackIndex) const;
    Q_INVOKABLE drift::AssetDropPlan dropAsset(const QString &kind, const QString &payload, const QString &label,
                                               int trackIndex, double seconds, int newTrackIndex);
    // Pixel of an Item.grabToImage result, for the colour eyedropper; transparent when outside.
    Q_INVOKABLE QColor imagePixel(const QImage &image, int x, int y) const;
    // Left clip of the cut a transition dropped at this time would bridge, or -1.
    Q_INVOKABLE int transitionJunctionAt(int trackIndex, double seconds) const;
    Q_INVOKABLE void beginPreviewDrag(const QString &undoText = {});
    Q_INVOKABLE void previewSetClipPosition(int trackIndex, int clipIndex, double xPixels, double yPixels);
    // scaleX/scaleY are factors (1 = the clip's frame size); position is where the anchor lands.
    Q_INVOKABLE void previewSetClipScale(int trackIndex, int clipIndex, double scaleX, double scaleY);
    Q_INVOKABLE void previewSetClipPlacement(int trackIndex, int clipIndex, double posX, double posY,
                                             double scaleX, double scaleY);
    // Text box edits change the wrap frame (frameW/frameH, project px) and the position, never the
    // glyph size.
    Q_INVOKABLE void setTextLayoutMode(int trackIndex, int clipIndex, const QString &mode);
    Q_INVOKABLE double textAutoHeight(int trackIndex, int clipIndex, double widthPixels) const;
    Q_INVOKABLE void previewSetTextRect(int trackIndex, int clipIndex, double posX, double posY,
                                        double frameW, double frameH);
    Q_INVOKABLE void previewSetClipRotation(int trackIndex, int clipIndex, double degrees);
    // Moves the pivot: anchorX/anchorY are frame px from the frame's top-left, and posX/posY the
    // new place of the anchor on the canvas, which the caller solves so the picture stays put.
    Q_INVOKABLE void previewSetClipAnchor(int trackIndex, int clipIndex, double anchorX, double anchorY,
                                          double posX, double posY);
    Q_INVOKABLE void previewSetClipKeyframe(int trackIndex, int clipIndex, const QString &prop,
                                            double atSeconds, double value);
    Q_INVOKABLE void previewSetEffectParam(int trackIndex, int clipIndex, int effectIndex,
                                           const QString &key, double value);
    Q_INVOKABLE void previewSetEffectVec2Param(int trackIndex, int clipIndex, int effectIndex,
                                               const QString &key, double x, double y);
    Q_INVOKABLE void previewSetEffectTextParam(int trackIndex, int clipIndex, int effectIndex,
                                               const QString &key, const QString &value);
    // Needs an explicit beginPreviewDrag; the colour eyedropper bypasses the effect it is picking
    // for (a chroma key would otherwise sample its own keyed-out output) and then cancels.
    Q_INVOKABLE void previewSetEffectEnabled(int trackIndex, int clipIndex, int effectIndex,
                                             bool enabled);
    Q_INVOKABLE void previewSetClipSpeed(int trackIndex, int clipIndex, double speed);
    Q_INVOKABLE void previewSetClipMask(int trackIndex, int clipIndex, const drift::MaskView &mask);
    Q_INVOKABLE void previewSetClipFade(int trackIndex, int clipIndex, double fadeInSeconds, double fadeOutSeconds);
    // Shifts the whole volume curve by `gainDb`, measured against the curve as it was when the drag
    // began, so the clip keeps its shape. Commit with commitPreviewDrag().
    Q_INVOKABLE void previewOffsetClipVolume(int trackIndex, int clipIndex, double gainDb);
    Q_INVOKABLE void commitPreviewDrag();
    Q_INVOKABLE void cancelPreviewDrag();
    // Folds every committed edit between the two calls into one undo step, for controls that
    // write through plain setters (a scrubbed number field). Nothing is pushed if nothing changed.
    Q_INVOKABLE void beginEditGroup();
    Q_INVOKABLE bool endEditGroup(const QString &undoText);
    Q_INVOKABLE void applyCanvasCrop(double x, double y, double width, double height);
    Q_INVOKABLE bool timelineHasVisualClips() const;
    Q_INVOKABLE bool shouldConfigureProjectForAsset(int assetIndex) const;
    Q_INVOKABLE drift::AssetSetupSuggestion suggestedProjectSetupForAsset(int assetIndex) const;
    bool projectLayoutChosen() const { return m_projectLayoutChosen; }
    Q_INVOKABLE void markProjectLayoutChosen();
    Q_INVOKABLE void selectClip(int trackIndex, int clipIndex);
    Q_INVOKABLE void selectClipUnderPlayhead();
    // Where the clip with this id is, or track and clip -1 when it is gone. Indices shift as clips are
    // added and removed; ids do not.
    Q_INVOKABLE ClipRefView locateClip(const QString &clipId) const;
    Q_INVOKABLE void addToSelection(int trackIndex, int clipIndex);
    Q_INVOKABLE void setSelection(const QList<ClipRefView> &pairs);
    Q_INVOKABLE void selectAllClips();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE ClipView clipAt(int trackIndex, int clipIndex) const;
    Q_INVOKABLE ClipView activeVideoClipAtPlayhead() const;
    Q_INVOKABLE ClipView activeAudioClipAtPlayhead() const;
    Q_INVOKABLE double sourceTimeAtPlayhead() const;
    Q_INVOKABLE double sourceTimeForClip(const ClipView &clip) const;
    // Source seconds under the playhead for a placed clip, held at the nearest edge frame when the
    // playhead is outside it. Honours trim, speed, reverse and speed curves.
    Q_INVOKABLE double sourceTimeAtPlayheadForClip(int trackIndex, int clipIndex) const;
    Q_INVOKABLE void deleteSelectedClip();
    // Same, and also removes the adjustments pinned to the deleted clips (their effect stacks and
    // masks) in the same undo step, instead of leaving them unlinked on the timeline.
    Q_INVOKABLE void deleteSelectedClipWithEffects();
    // Whether deleteSelectedClipWithEffects would remove anything beyond plain Delete: an effect
    // stack or mask pinned to a selected clip or one of its linked A/V partners.
    Q_INVOKABLE bool selectionHasPinnedAdjustments() const;
    // Runs a history-limit trim that is still queued, for readers of history indices (MCP
    // list_history, undo_to, inspect) that must not see the stack before and then after it.
    void flushUndoHistoryTrim();
    // Makes the project as it is now the result of the newest applied step, so an edit made
    // without its own undo step is undone together with that step (and redone with it), and
    // drops undone (redo) steps, whose states no longer follow from it. With no applied step the
    // edit becomes part of the starting state.
    void foldEditIntoHistory();
    Q_INVOKABLE void duplicateSelectedClip();
    Q_INVOKABLE void moveClip(int trackIndex, int clipIndex, double newStart);
    Q_INVOKABLE void moveClipToTrack(int trackIndex, int clipIndex, int newTrackIndex, double newStart);
    Q_INVOKABLE void moveClipToNewTrack(int trackIndex, int clipIndex, int insertIndex, double newStart);
    // Other tracks that would take this clip; name is the user's label or empty.
    Q_INVOKABLE QList<TrackChoice> compatibleTracksForClip(int trackIndex, int clipIndex) const;
    // Library assets this clip's media can be swapped for. Empty for anything that is not a plain video, image or audio clip.
    Q_INVOKABLE QList<ReplaceCandidate> replaceCandidatesForClip(int trackIndex, int clipIndex) const;
    Q_INVOKABLE bool replaceClipMedia(int trackIndex, int clipIndex, int assetIndex);
    // Shifts every clip on `trackIndex` starting at/after `gapStartSeconds` left by the
    // width of the gap immediately following that position, closing it. Linked partner
    // clips on other tracks (e.g. a companion audio clip) follow along to stay in sync.
    // At 0 it closes the gap before the first clip, moving the track to the timeline start.
    Q_INVOKABLE void closeGap(int trackIndex, double gapStartSeconds);
    // closeGap on every track that is empty over the gap (drift::closeGapOnEmptyTracks), one undo
    // step. The status line names the tracks that kept their place.
    Q_INVOKABLE void closeGapOnAllTracks(int trackIndex, double gapStartSeconds);
    Q_INVOKABLE void alignSelectedClipLeft();
    Q_INVOKABLE void alignSelectedClipRight();
    // Mirrors drift::Haptics::TrimState (Haptics.h), which has documented since it was written
    // that it mirrors this enum. It does now — before, it mirrored nothing.
    enum TrimOutcome {
        TrimNone = 0,
        TrimMoved = 1,
        TrimSnapped = 2,
        TrimBlocked = 3,
    };
    Q_ENUM(TrimOutcome)

    Q_INVOKABLE void splitSelectedClipLeft();
    Q_INVOKABLE void splitSelectedClipRight();
    Q_INVOKABLE void splitAtPlayhead();
    // Only the selected clips under the playhead (and their linked partners), not every track's.
    Q_INVOKABLE void splitSelectionAtPlayhead();
    // What the Split shortcut runs: the selection when there is one, every track when there is
    // not. Cutting every track while one clip is selected is never what picking that clip meant.
    Q_INVOKABLE void splitAtPlayheadForSelection();
    Q_INVOKABLE void splitClipAt(int trackIndex, int clipIndex, double seconds);
    // Beat times in timeline seconds from the last analysis; unit is "beat", "bar" or "onset".
    QList<double> beatTimes(const QString &unit, double minStrength) const;
    // The three ops below report a failure as {error: code, message}; success carries the
    // result keys (clips/at, moved/skipped). Each is one undo step.
    QVariantMap splitClipOnBeats(int trackIndex, int clipIndex, const QString &unit, double minStrength,
                                 double minGap);
    // Cuts the clip at `times` front to back, re-resolving each piece by UUID after every cut.
    QVariantMap splitClipAtTimes(int trackIndex, int clipIndex, const QList<double> &times, double minGap,
                                 const QString &undoText, const QString &noneInsideMessage);
    QVariantMap snapClipsToBeats(const QStringList &clipIds, std::optional<int> track, const QString &unit,
                                 double minStrength, double maxDistance);
    // Markers at the beat grid (durSeconds <= 0 means to the end). Returns how many were added.
    int bookmarkBeats(double startSeconds, double durSeconds, const QString &unit, double minStrength,
                      const QString &labelPrefix);
    // Markers at `times` that are not already within snap range of one; numbering counts skipped
    // times too. Returns how many were added.
    int addBookmarksAtTimes(const QList<double> &times, double from, double to, bool ranged,
                            const QString &labelPrefix, const QString &undoText);
    // The clip's id, or the ids of the whole selection when the clip is part of a multi-selection.
    QStringList clipIdsForAction(int trackIndex, int clipIndex) const;
    // Timeline-menu actions for the clip (or its multi-selection); results go to the status toast.
    Q_INVOKABLE void splitSelectionOnBeats(int trackIndex, int clipIndex, const QString &unit);
    Q_INVOKABLE void snapSelectionToBeats(int trackIndex, int clipIndex, const QString &unit);
    Q_INVOKABLE void addMarkersAtBeats(const QString &unit);
    // Imports embedded container chapters from a video/audio clip as timeline bookmarks in one undo
    // step. Returns the number of bookmarks added, or 0 on error / when none were added.
    Q_INVOKABLE int importClipChapters(int trackIndex, int clipIndex);
    // The rhythm of one clip's own audio on the timeline (corrections applied, only the part the clip
    // plays), analysing its file first when no current map is stored. A failure comes back as
    // {error, message} in `failure`; the map is empty then. Blocks in a nested event loop.
    drift::RhythmMap analyzeClipBeats(const QString &clipId, QVariantMap *failure);
    // The clip whose file drives the timeline beat grid, or null when the grid falls back to the mix.
    const drift::Clip *beatSourceClip() const;
    // Picks the clip that drives the grid; an empty id goes back to the automatic choice. False and
    // `failure` set for a clip that cannot be one. One undo step.
    bool setBeatSourceClip(const QString &clipId, QVariantMap *failure);
    // Analyses `path` (a media file) unless a current map is stored; `force` redoes it, `dspOnly`
    // leaves the beat and stem models out (see startRhythmAnalysis). Blocks in a nested event loop.
    // Empty on success, else {error, message}. Not an undo step.
    QVariantMap analyzeRhythmSource(const QString &path, bool force, bool dspOnly);
    // Corrects the stored beat grid of a clip's file (clipId, times in timeline seconds), of a file (path,
    // source seconds), or of the beat source when both are empty. The file must have been analysed. One undo step. Returns
    // {path, ignoredAdd, ignoredRemove} or {error, message}.
    QVariantMap correctBeats(const QString &clipId, const QString &path, const drift::RhythmCorrectionEdit &correction);
    // The stored rhythm of `path` with its corrections applied, in source seconds; empty when none.
    drift::RhythmMap sourceRhythm(const QString &path) const;
    // Seconds on the timeline to seconds in the media, through `clip`. Not clamped to the trim.
    static double timelineToSourceSeconds(const drift::Clip &clip, double timelineSeconds);
    // Markers on every `every`-th beat of the clip, counted from its bar lines; every <= 0 is one per
    // bar. Returns {added, beats, bpm, confidence} or {error, message}. One undo step.
    QVariantMap addBeatMarkersForClip(const QString &clipId, int every);
    // Lays the video and image clips of `clipIds` end to end on a new track so each cut lands on a
    // beat of the music clip: every `beatsPerCut` beats, from the music's start or the playhead,
    // optionally only on bar lines. Footage longer than its slot is trimmed; shorter footage leaves a
    // gap. Returns {placed, track, bpm, short, unused} or {error, message}. One undo step.
    QVariantMap autoCutToBeat(const QString &musicClipId, const QStringList &clipIds, int beatsPerCut,
                              bool fromPlayhead, bool syncDownbeats);
    Q_INVOKABLE int beatCutTargetCount(int trackIndex, int clipIndex) const;
    Q_INVOKABLE void addBeatMarkersForSelection(int trackIndex, int clipIndex, int every);
    Q_INVOKABLE void autoCutSelectionToBeat(int trackIndex, int clipIndex, int beatsPerCut, bool fromPlayhead,
                                            bool syncDownbeats);
    bool beatsAvailable() const { return !m_beatMap.beats.isEmpty(); }
    // Keys a crop window of `aspect` (<= 0 means 9:16) onto the clip's subject: mode "face" follows
    // its face track when it has one, "center" holds the middle. Failure is {error, message};
    // success {keys, aspect, mode[, scale, upscaled]}. One undo step.
    QVariantMap autoReframeClip(int trackIndex, int clipIndex, double aspect, const QString &mode);
    Q_INVOKABLE void autoReframe(int trackIndex, int clipIndex, double aspect, const QString &mode);
    Q_INVOKABLE void splitClipLeftAt(int trackIndex, int clipIndex, double seconds);
    Q_INVOKABLE void splitClipRightAt(int trackIndex, int clipIndex, double seconds);
    // What a trim would do, without doing it. The drag previews through these: applying the
    // edit on every pointer sample meant rebuilding the whole timeline model each time, which on
    // a heavy project cost far more than the edit itself. The commit on release runs the very
    // same computation, so the clip lands exactly where the preview showed it.
    //
    // `ok` is false for an out-of-range clip.
    Q_INVOKABLE TrimPreview previewTrimLeft(int trackIndex, int clipIndex, double newStart, bool snap = true) const;
    Q_INVOKABLE TrimPreview previewTrimRight(int trackIndex, int clipIndex, double newEnd, bool snap = true) const;
    // Slip preview for the timeline gesture. sourceDeltaSeconds is source time, + = later in the
    // media (slipClip's meaning). Changes nothing.
    Q_INVOKABLE SlipPreview previewSlipClip(int trackIndex, int clipIndex, double sourceDeltaSeconds) const;
    // The slip tool's drag: dxSeconds is how far the pointer moved along the timeline (+ = right).
    // The media slides with the pointer, as in Premiere and Resolve: dragging right shows earlier
    // media (later for a reversed clip). Rounded to whole project frames of timeline time, then
    // scaled by the clip's source-per-timeline rate (the effective speed for a looped clip,
    // (srcOut-srcIn)/timelineDuration otherwise, so ramps use their average).
    Q_INVOKABLE double slipDeltaForDrag(int trackIndex, int clipIndex, double dxSeconds) const;
    // The release: slipClip, plus a status message when refused or stopped at a media end.
    Q_INVOKABLE SlipOutcome commitSlipClip(int trackIndex, int clipIndex, double sourceDeltaSeconds);

    // Opens and closes a trim drag. Scoping the gesture lets a repeated pointer position be
    // rejected before any work is done, and lets the caller find out whether the edge ever
    // actually moved — a press and release with no movement must not leave an undo step behind.
    Q_INVOKABLE void beginTrimGesture(int trackIndex, int clipIndex, int side);
    Q_INVOKABLE void endTrimGesture();
    // The whole release in one call: the edit, closing the gesture, and the undo commit. Done
    // separately from QML they sent three "the timeline changed" notifications -- one for the
    // edit, one for the undo push, one from finishEdit -- and each rebuilt the entire timeline
    // model. `side` < 0 is the left edge. `seconds` < 0 means the gesture never moved the edge,
    // so there is nothing to commit.
    Q_INVOKABLE void commitTrim(int trackIndex, int clipIndex, int side, double seconds, bool snap = true);
    Q_INVOKABLE bool trimGestureChangedProject() const { return m_trimGestureChanged; }
    // Moves one edge by whole project frames as its own undo step. Unlike a drag it never snaps,
    // which would swallow a one-frame move. Returns the TrimOutcome; TrimBlocked or TrimNone mean
    // nothing changed (the source ran out, or the clip would have no length).
    Q_INVOKABLE int nudgeTrimEdge(int trackIndex, int clipIndex, int side, int frames);

    // One step of a live trim drag, in timeline seconds. Returns a TrimOutcome rather than void:
    // snapping and every limit that can stop this edge live inside these, and the one the user
    // most needs told — the source running out — has no cue on screen at all. Haptics::trimStep
    // has always been handed this return value; until the enum existed it was reading undefined.
    Q_INVOKABLE int trimClipLeft(int trackIndex, int clipIndex, double newStart, bool snap = true);
    Q_INVOKABLE int trimClipRight(int trackIndex, int clipIndex, double newEnd, bool snap = true);
    // With `ripple`, the clip's linked partners take the same trim, and the clips after its old end
    // (on its track and the tracks holding linked partners of those clips) move by the change in
    // length, whatever the project's ripple setting. Returns the ids of the clips that moved.
    Q_INVOKABLE void setClipTrim(int trackIndex, int clipIndex, double inPoint, double outPoint);
    [[nodiscard]] Expected<QStringList> setClipTrimRippled(int trackIndex, int clipIndex, double inPoint, double outPoint);
    // Closes the gaps on `trackIndex` that lie within [fromUs, toUs] (toUs < 0: no end): the one
    // before the first clip and those between clips, latest first, through closeRippleRanges so
    // tracks joined by linked clips close together. A gap a clip on such a track sits in is left
    // open and reported. One undo step. `error` is set (and nothing changes) for a bad track or a
    // locked one in the group.
    struct GapCloseResult
    {
        QList<QPair<drift::TimeUs, drift::TimeUs>> closed; // (start, width) as they were
        // gap (as it was) and the clip in the way, or the clip that cannot move with the rest
        QList<QPair<QPair<drift::TimeUs, drift::TimeUs>, QString>> skipped;
        QStringList moved;
        QString error;
        // closeGapAllTracksAt only: `error` worded for an agent (ids), this one for the status
        // line (track and clip names). Empty when there is no error.
        QString uiError;
        // all-tracks only: the tracks a clip moved on, and the tracks that stayed (with the gap
        // start, as it was, they stayed for).
        QList<int> movedTracks;
        QList<QPair<drift::TimeUs, drift::GapTrackSkip>> skippedTracks;
    };
    // With `allTracks`, each gap closes on every track that is empty over it as well
    // (drift::closeGapOnEmptyTracks).
    GapCloseResult closeGapsRippled(int trackIndex, drift::TimeUs fromUs, drift::TimeUs toUs, bool allTracks = false);
    // closeGapOnAllTracks for one gap whose left edge is `gapStartUs`, as a result (agent op).
    GapCloseResult closeGapAllTracksAt(int trackIndex, drift::TimeUs gapStartUs);
    // closeGapsRippled over the work area, or the whole track when there is none, reporting through
    // the status toast.
    Q_INVOKABLE void closeGapsInWorkArea(int trackIndex);
    // Reordering on one track, one undo step each. moveClipNextTo moves a clip (with everything
    // linked to it) to the start (`after` false) or end of another clip on its track; the clips
    // in between move by its length so the track keeps its spacing. swapClips exchanges two
    // clips' places; the clips between them move by the difference in length. Tracks joined by
    // linked clips move together. Refused (nothing changes) when the clips are on different tracks,
    // a track is locked or an adjustment track, the two are linked to each other or overlap, or a
    // clip would land on another or before 0. Transitions whose clips stop touching are removed.
    struct ReorderResult
    {
        QStringList moved;
        QStringList removedTransitions;
        QString error;
        QString errorCode;
    };
    ReorderResult moveClipNextTo(const QString &clipId, const QString &neighbourId, bool after);
    ReorderResult swapClips(const QString &firstId, const QString &secondId);
    // The clip right before/after this one on its track by timeline start, or empty. Adjustment
    // tracks have none: their clips follow the clips they apply to.
    QString neighbourClipId(int trackIndex, int clipIndex, bool next) const;
    Q_INVOKABLE bool hasClipNeighbour(int trackIndex, int clipIndex, bool next) const;
    Q_INVOKABLE void swapWithNeighbour(int trackIndex, int clipIndex, bool next);
    // setClipTrim's arithmetic on one clip: clamps the range to the source and re-derives the
    // timeline duration from it and the speed.
    void applyClipTrim(drift::Clip &clip, double inPoint, double outPoint) const;
    // Slip: moves the clip's source window by deltaUs (source time, + = later in the media) and keeps
    // its start and length. Strict linked partners slip with it (a loose link keeps its own timing);
    // the delta is clamped so every one of them stays inside its media (limit -1 = stopped at the
    // media's start, +1 = its end). A looped clip shifts its repeat instead, without limit. One undo
    // step "Slip clip", none when nothing moved. Refused (errorCode bad_args) for a clip with no media
    // behind it (titles, shapes, stills, adjustments, ...) or a locked track (the clip's, a partner's,
    // or one holding a caption or pinned effect the slip would change).
    struct SlipResult
    {
        drift::TimeUs appliedUs = 0;
        int limit = 0;                // -1 stopped at the media's start, +1 at its end
        QStringList sourceData;       // source-indexed data the clip carries (face_track, depth, trackers, matte)
        QStringList bakedKeys;        // keys baked from such data (tracker_targets, stabilize)
        QStringList retimedSubtitles; // generated caption clips that changed or were removed
        QString error;
        QString errorCode;
        QString reason;               // "not_found" | "no_media" | "locked" when refused, for UI messages
    };
    SlipResult slipClip(int trackIndex, int clipIndex, drift::TimeUs deltaUs);
    // Puts another library asset under a clip in place, keeping its name (unless it was the old
    // file's), transform, effects and keyframes; linked audio follows when the new file has sound
    // (replaceClipMedia's rules). With a source range [srcInUs, srcOutUs) (either may be negative
    // for the media's start or end) the clip takes that length; otherwise it keeps its length,
    // shorter if the new file runs out. With `ripple` the clips after it (on every track joined to
    // it by linked clips) move by the change in length; without, a longer clip must not land on
    // the next one. One undo step; refused with errorCode not_found/type_mismatch/bad_args.
    struct ReplaceResult
    {
        QStringList moved;
        QStringList removedTransitions;
        QString error;
        QString errorCode;
    };
    ReplaceResult replaceClipRippled(int trackIndex, int clipIndex, int assetIndex, drift::TimeUs srcInUs,
                                     drift::TimeUs srcOutUs, bool ripple);
    bool canReplaceClipMedia(int trackIndex, int clipIndex, int assetIndex) const;
    // insertClipFromAsset's clip, not yet placed: source, layout, the range (a negative end takes
    // the bin trim, else the media's) and a fresh id. False with errorCode/error when the asset or
    // range doesn't fit the track.
    [[nodiscard]] Expected<> buildClipFromAsset(int assetIndex, int trackIndex, drift::TimeUs srcInUs,
                                                drift::TimeUs srcOutUs, drift::Clip *out, QString *errorCode);
    // Makes a track exactly `entries`, end to end from startUs, in one undo step. An entry reuses
    // a clip already on the track (by id, keeping its settings; in/out retrim it) or makes one from
    // an asset. Clips on the track that are not listed are deleted with their linked partners and
    // pinned effects; listed clips' partners move (and retrim) with them. Refused, with nothing
    // changed, for an empty list, a negative start, a locked or adjustment track, a clip from
    // another track or listed twice, a range past the media, two listed clips linked to each
    // other (or an unlisted one linked to a listed one), or a partner that would land on another
    // clip or before 0.
    struct SequenceEntry
    {
        QString clipId;
        int assetIndex = -1;
        drift::TimeUs srcInUs = -1;
        drift::TimeUs srcOutUs = -1;
        std::optional<QString> name;
    };
    struct SequenceResult
    {
        QStringList order; // the track's clips, in sequence
        QStringList created;
        QStringList removed;
        QStringList removedTransitions;
        QString error;
        QString errorCode;
    };
    SequenceResult setTrackSequence(int trackIndex, const QList<SequenceEntry> &entries, drift::TimeUs startUs);
    // replaceClipMedia without the undo step. With renameDefault (the UI), a clip still named
    // after its old file takes the new file's name; the agent op keeps every name.
    bool rebindClipMedia(int trackIndex, int clipIndex, int assetIndex, bool renameDefault = true);
    // After a clip `id` (on trackIndex) changed length from oldEnd: with `ripple`, the clips after
    // it on its ripple group move by the change (its synced partners aside); either way a new
    // overlap refuses. On refusal the project is restored to `before`, `error` names the clip in
    // the way (`verb` is the edit, for the hint) and false is returned.
    [[nodiscard]] Expected<> rippleResizedClip(const drift::Project &before, int trackIndex, const QString &id,
                                               drift::TimeUs oldEnd, bool ripple, const QString &verb);
    static QStringList movedClipIds(const drift::Project &before, const drift::Project &after);
    // Inserts a clip of `assetIndex` on `trackIndex` starting exactly at `atUs`, with source range
    // [srcInUs, srcOutUs), in one undo step. A negative srcInUs/srcOutUs takes the asset's bin
    // trim (else its whole length); an explicit range must lie within the media. With `ripple`,
    // every later clip on the track first moves right by the new clip's length (rippleTracksFrom:
    // their linked partners follow), and `atUs` must be at a clip boundary or in a gap, not inside
    // a clip. Without it the space must already be free. Returns the new clip's id, or empty with
    // `error` and `errorCode` (not_found, type_mismatch, bad_args) set. `moved` receives the ids
    // the ripple moved; `removedTransitions` the ids of transitions dropped because their two
    // clips no longer touch (one at the insertion cut).
    struct InsertResult
    {
        QString id;
        QString error;
        QString errorCode;
        QStringList moved;
        QStringList removedTransitions;
    };
    // Deletes these clips (and their linked A/V partners) in one undo step, closing the space they
    // leave when `ripple`, whatever the project's ripple setting. `withEffects` also removes the
    // adjustments pinned to them. Unknown ids are skipped; returns how many of `ids` were found.
    [[nodiscard]] Expected<int> deleteClipsById(const QStringList &ids, bool withEffects, bool ripple);
    InsertResult insertClipFromAsset(int assetIndex, int trackIndex, drift::TimeUs atUs, drift::TimeUs srcInUs,
                                     drift::TimeUs srcOutUs, bool ripple);
    Q_INVOKABLE void setClipStart(int trackIndex, int clipIndex, double start);
    Q_INVOKABLE void setClipDuration(int trackIndex, int clipIndex, double duration);
    Q_INVOKABLE void setClipTextContent(int trackIndex, int clipIndex, const QString &text);
    Q_INVOKABLE void setClipWordRoles(int trackIndex, int clipIndex, const QList<drift::KeyValueEntry> &roles);
    // Display label on the timeline / inspector. Does not rename the source file.
    Q_INVOKABLE void setClipName(int trackIndex, int clipIndex, const QString &name);
    // A stable tag on the clip (empty clears it); splits and duplicates number their copies.
    Q_INVOKABLE void setClipLabel(int trackIndex, int clipIndex, const QString &label);
    Q_INVOKABLE void commitTextEdit(int trackIndex, int clipIndex, const QString &text);
    bool inlineTextEditing() const { return m_inlineTextEditing; }

    // In-place editing where the compositor's render is the only visible text. A hidden QML
    // TextEdit feeds the keyboard and the input method; every change re-renders the clip live with
    // a caret, a selection and a preedit underline drawn over it. The clip stays visible and rests
    // (no in/out/loop animation). One undo step covers the whole edit.
    //
    // Offsets are UTF-16 into the model text, the editor's own, which never holds the preedit; the
    // preedit is inserted at `cursor` for rendering only.
    Q_INVOKABLE void beginInlineTextEdit(int trackIndex, int clipIndex);
    Q_INVOKABLE void updateInlineTextEdit(int trackIndex, int clipIndex, const QString &text, int cursor,
                                          int selStart, int selEnd, const QString &preeditText);
    // commit: one undo step (no step when nothing changed); otherwise the original text returns.
    Q_INVOKABLE void endInlineTextEdit(bool commit);
    // Geometry in canvas (project pixel) coordinates, rotation included. A quad is four points,
    // top-left, top-right, bottom-right, bottom-left of the clip's unrotated box, then rotated.
    // The caret's quad is the bar as drawn. Empty when no inline edit is active.
    Q_INVOKABLE QList<QPointF> inlineCaretQuad() const;
    Q_INVOKABLE QList<QPolygonF> inlineSelectionQuads() const;
    // Canvas point -> model offset (the nearest caret stop; never inside the preedit).
    Q_INVOKABLE int inlineHitTest(const QPointF &canvasPoint) const;
    // {start, end} around the model offset.
    Q_INVOKABLE drift::InlineWordView inlineWordAt(int pos) const;
    // Up/Down: remembers the column across consecutive moves.
    Q_INVOKABLE int inlineMoveCaretLines(int pos, int deltaLines);
    // Home/End of the line holding pos.
    Q_INVOKABLE int inlineLineEdge(int pos, bool toEnd) const;
    Q_INVOKABLE void setSubtitleCues(int trackIndex, int clipIndex, const QList<drift::SubtitleCueView> &cues);
    Q_INVOKABLE void previewSetSubtitleCues(int trackIndex, int clipIndex, const QList<drift::SubtitleCueView> &cues);
    Q_INVOKABLE double subtitleLocalPlayheadSeconds(int trackIndex, int clipIndex) const;
    Q_INVOKABLE void upsertSubtitleCueAtPlayhead(int trackIndex, int clipIndex, const QString &text,
                                              const QVariantList &words = {});
    Q_INVOKABLE void seekToSubtitleCue(int trackIndex, int clipIndex, int cueIndex);
    // QML passes the whole edited style; only the fields that differ from the clip's are applied,
    // and an unchanged style is no edit. MCP and C++ callers use the patch-map entry points.
    Q_INVOKABLE void setTextStyle(int trackIndex, int clipIndex, const drift::TextStyleView &style);
    Q_INVOKABLE void previewSetTextStyle(int trackIndex, int clipIndex, const drift::TextStyleView &style);
    // `patch` holds only the keys to change (layers, layer, animation, lookId, flat v6 keys, ...).
    void patchTextStyle(int trackIndex, int clipIndex, const QVariantMap &patch);
    void previewPatchTextStyle(int trackIndex, int clipIndex, const QVariantMap &patch);
    // Edits one word role (2-4 = Emphasis 1-3, 1 = Active); `patch` holds only the keys to change,
    // with highlight / underline as nested maps. One undo step; the preview variant has none.
    Q_INVOKABLE void setTextRoleKey(int trackIndex, int clipIndex, int role, const QVariantMap &patch);
    Q_INVOKABLE void previewSetTextRoleKey(int trackIndex, int clipIndex, int role, const QVariantMap &patch);
    Q_INVOKABLE QList<drift::TextRoleStyleView> textRoleStyles(int trackIndex, int clipIndex) const;
    // Why the clip's solid (3D) text is drawn flat at its last rendered frame, or empty when it is
    // solid or not solid text. solid3dFallbackChanged fires when that changes for a clip.
    Q_INVOKABLE QString solid3dFallbackReason(int trackIndex, int clipIndex) const;
    // The shading stack of a text, subtitle or shape clip: layers[0] is drawn first. Each call
    // is one undo step; the preview variants coalesce into one through begin/commitPreviewDrag.
    Q_INVOKABLE QString addStyleLayer(int trackIndex, int clipIndex, const QString &kind, int atIndex = -1);
    Q_INVOKABLE bool removeStyleLayer(int trackIndex, int clipIndex, const QString &layerId);
    Q_INVOKABLE QString duplicateStyleLayer(int trackIndex, int clipIndex, const QString &layerId);
    Q_INVOKABLE bool moveStyleLayer(int trackIndex, int clipIndex, const QString &layerId, int toIndex);
    Q_INVOKABLE void setStyleLayer(int trackIndex, int clipIndex, const QString &layerId,
                                   const drift::ShadingLayerView &layer);
    Q_INVOKABLE void previewSetStyleLayer(int trackIndex, int clipIndex, const QString &layerId,
                                          const drift::ShadingLayerView &layer);
    void patchStyleLayer(int trackIndex, int clipIndex, const QString &layerId, const QVariantMap &patch);
    void previewPatchStyleLayer(int trackIndex, int clipIndex, const QString &layerId, const QVariantMap &patch);
    // The text-only spellings, kept for the MCP tools and scripts that use them.
    Q_INVOKABLE QString addTextLayer(int trackIndex, int clipIndex, const QString &kind, int atIndex = -1);
    Q_INVOKABLE bool removeTextLayer(int trackIndex, int clipIndex, const QString &layerId);
    Q_INVOKABLE QString duplicateTextLayer(int trackIndex, int clipIndex, const QString &layerId);
    Q_INVOKABLE bool moveTextLayer(int trackIndex, int clipIndex, const QString &layerId, int toIndex);
    Q_INVOKABLE void setTextLayer(int trackIndex, int clipIndex, const QString &layerId,
                                  const drift::ShadingLayerView &layer);
    Q_INVOKABLE void previewSetTextLayer(int trackIndex, int clipIndex, const QString &layerId,
                                         const drift::ShadingLayerView &layer);
    // In / Out / Loop animation slots: {preset, params, duration, stagger, unit, order, ease, …}.
    Q_INVOKABLE void setTextAnimationSlot(int trackIndex, int clipIndex, const QString &slot,
                                          const drift::TextAnimationSlotView &view);
    Q_INVOKABLE void previewSetTextAnimationSlot(int trackIndex, int clipIndex, const QString &slot,
                                                 const drift::TextAnimationSlotView &view);
    void patchTextAnimationSlot(int trackIndex, int clipIndex, const QString &slot, const QVariantMap &patch);
    void previewPatchTextAnimationSlot(int trackIndex, int clipIndex, const QString &slot, const QVariantMap &patch);
    Q_INVOKABLE void clearTextAnimationSlot(int trackIndex, int clipIndex, const QString &slot);
    Q_INVOKABLE QList<drift::TextAnimationPresetView> textAnimationPresets(const QString &slot = {}) const;
    Q_INVOKABLE QList<drift::TextAnimationCategoryView> textAnimationCategories(const QString &slot) const;
    // Where to seek to preview the slot: the window start (In), before the exit (Out), the playhead (Loop).
    Q_INVOKABLE double textAnimationSlotStartSeconds(int trackIndex, int clipIndex, const QString &slot) const;
    // Looks: one-click recipes that rewrite the layer stack from a few params.
    Q_INVOKABLE QList<drift::TextLookView> textLooks() const;
    Q_INVOKABLE void applyTextLook(int trackIndex, int clipIndex, const QString &lookId,
                               const QList<drift::KeyValueEntry> &params = {});
    Q_INVOKABLE void setTextLookParam(int trackIndex, int clipIndex, const QString &key, const QVariant &value);
    Q_INVOKABLE void previewSetTextLookParam(int trackIndex, int clipIndex, const QString &key, const QVariant &value);
    Q_INVOKABLE QList<drift::TextEffectView> textPaintEffects() const;
    Q_INVOKABLE QList<drift::TextGradientPresetView> textGradientPresets() const;
    // Copies this caption clip's style (not its keyframes) to every other subtitle clip on the
    // track ("track") or in the project ("project"). Returns how many changed; one undo step.
    Q_INVOKABLE int applyTextStyleToCaptions(int trackIndex, int clipIndex, const QString &scope = QStringLiteral("track"));
    // Animation presets imported from Lottie (After Effects text animators) or exported earlier.
    // The preset lands in the slot's "Imported" category.
    Q_INVOKABLE drift::TextAnimationImportView importTextAnimationPreset(const QUrl &fileUrl, const QString &slot = {});
    Q_INVOKABLE bool renameUserTextAnimationPreset(const QString &presetId, const QString &label);
    Q_INVOKABLE bool deleteUserTextAnimationPreset(const QString &presetId);
    Q_INVOKABLE bool exportUserTextAnimationPreset(const QString &presetId, const QUrl &fileUrl);
    // Human label for a text keyframe property ("Shadow · Blur"); empty for non-text props.
    Q_INVOKABLE QString keyframePropertyLabel(int trackIndex, int clipIndex, const QString &prop) const;
    Q_INVOKABLE void applyTextPreset(int trackIndex, int clipIndex, const QString &presetId);
    Q_INVOKABLE QList<drift::TextPresetView> textPresets() const;
    // Style packs the user saved from the inspector. Kept out of textPresets() so the built-in
    // catalog (and the MCP list it feeds) stays a stable, shippable set.
    Q_INVOKABLE QList<drift::TextPresetView> userTextPresets() const;
    // Multi-element title and lower-third templates (see core/text/TitleTemplate.h): the catalog with
    // each template's fields and element list, for the assets grid and its thumbnails.
    Q_INVOKABLE QList<drift::TitleTemplateView> titleTemplates() const;
    // Places the template's text and shape clips at atSeconds (< 0: the playhead), each on a free
    // track above the video, loosely linked. `texts` maps field keys to replacement text. One undo
    // step. Returns {clips, start, duration, text_clip} or {error, message}.
    QVariantMap insertTitleTemplate(const QString &templateId, double atSeconds, const QVariantMap &texts);
    // GUI: insert at the playhead, select the first text clip and open it for typing.
    Q_INVOKABLE void addTitleTemplate(const QString &templateId);
    // The reverse: the text and shape clips among clipIds (empty: the selection) become a template
    // file in the user folder. Returns {id, label, elements} or {error, message}.
    QVariantMap saveClipsAsTitleTemplate(const QStringList &clipIds, const QString &label, const QString &category);
    Q_INVOKABLE void saveSelectionAsTitleTemplate(const QString &label);
    // Selected text and shape clips, i.e. whether "Save as template" has anything to save.
    Q_INVOKABLE int titleTemplateSelectionCount() const;
    Q_INVOKABLE bool deleteUserTitleTemplate(const QString &templateId);
    Q_INVOKABLE QString saveTextStyleAsPreset(int trackIndex, int clipIndex, const QString &label);
    Q_INVOKABLE QVariantMap textPresetStatus(int trackIndex, int clipIndex) const;
    Q_INVOKABLE QVariantMap textPresetTargets(const QString &id, int trackIndex, int clipIndex) const;
    Q_INVOKABLE QVariantMap applySavedTextPreset(const QString &id, bool skipLocalChanges);
    Q_INVOKABLE bool refreshTextStyle(int trackIndex, int clipIndex, bool resetLocalChanges);
    Q_INVOKABLE QVariantMap updateTextStylePreset(int trackIndex, int clipIndex, const QString &scope);
    Q_INVOKABLE bool renameUserTextPreset(const QString &presetId, const QString &label);
    Q_INVOKABLE bool deleteUserTextPreset(const QString &presetId);
    Q_INVOKABLE bool exportUserTextPreset(const QString &presetId, const QUrl &fileUrl);
    Q_INVOKABLE bool importUserTextPreset(const QUrl &fileUrl);
    Q_INVOKABLE QList<drift::FontFamilyView> fontCatalog() const;
    Q_INVOKABLE QList<drift::FontCategoryView> fontCategories() const;
    // Families of the system fonts not already offered by the font catalog; computed once.
    Q_INVOKABLE QStringList systemFontFamilies() const;
    Q_INVOKABLE QStringList userFonts() const;
    // {min, max, default} of the family's wght axis, or an empty map for a static family.
    Q_INVOKABLE drift::FontVariableWeight fontVariableWeight(const QString &family) const;
    // The families the file provides (empty on failure, with a toast).
    Q_INVOKABLE QStringList importFontFile(const QUrl &fileUrl);
    Q_INVOKABLE bool removeUserFont(const QString &family);
    Q_INVOKABLE void setClipBlendMode(int trackIndex, int clipIndex, const QString &mode);
    // False for a clip without audio to retime (anything but video and audio).
    Q_INVOKABLE bool setClipPreservePitch(int trackIndex, int clipIndex, bool preservePitch);
    // The same shift as previewOffsetClipVolume, as one undo step. False when nothing changed.
    bool offsetClipVolume(int trackIndex, int clipIndex, double gainDb);
    Q_INVOKABLE bool setClipSpeed(int trackIndex, int clipIndex, double speed);
    Q_INVOKABLE void setClipReverse(int trackIndex, int clipIndex, bool reverse);
    // Repeats the clip's In/Out range for as long as the clip runs (video and audio clips, not on a
    // speed ramp). Switching it off cuts the clip back to one pass from its head.
    // False when the clip can't loop (not video/audio, or ramped).
    Q_INVOKABLE bool setClipLoop(int trackIndex, int clipIndex, bool loop);
    // Turns reverse on for a video clip and renders the proxy that makes it play back smoothly.
    // Reverse itself applies immediately; cancelling the render leaves the clip reversed on the
    // slow live-decode path, which is what clipHasReverseProxy reports.
    // Entry point for the Reverse control. Clips a proxy would do nothing for (audio, or one
    // already covered by a render) reverse straight away; anything else emits
    // reverseConfirmRequested so the dialog can ask before starting a render.
    Q_INVOKABLE void requestClipReverse(int trackIndex, int clipIndex);
    Q_INVOKABLE void applyClipReverse(int trackIndex, int clipIndex);
    Q_INVOKABLE void cancelReverseRender();
    Q_INVOKABLE bool clipHasReverseProxy(int trackIndex, int clipIndex) const;
    Q_INVOKABLE void setClipFlip(int trackIndex, int clipIndex, bool flipH, bool flipV);
    // A disabled clip stays on the timeline but plays and exports as if it were not there. Applies
    // to the whole selection when the clip is part of it, otherwise to the clip and its linked
    // partners, as one undo step.
    Q_INVOKABLE void setClipEnabled(int trackIndex, int clipIndex, bool enabled);
    // Disables the selected clips, or enables them all when none of them is enabled.
    Q_INVOKABLE void toggleSelectedClipsEnabled();
    // Per-clip "3D layer" switch: the tilt/depth/perspective values render (and get grips) only
    // while it is on. Off keeps the values.
    Q_INVOKABLE void setClipLayer3d(int trackIndex, int clipIndex, bool enabled);
    // Per-clip opt-in: let depth decide what covers this clip instead of the track order. Needs
    // the 3D switch on and a Normal blend mode; does nothing otherwise.
    Q_INVOKABLE void setClipDepthOcclude(int trackIndex, int clipIndex, bool enabled);
    Q_INVOKABLE void setClipIgnoreCamera(int trackIndex, int clipIndex, bool enabled);
    Q_INVOKABLE void setClipMotionBlur(int trackIndex, int clipIndex, bool enabled, double shutterAngle,
                                       const QString &quality);
    // Stereo balance, -1..+1. previewSet* coalesces a slider drag into one undo entry the way
    // previewSetClipSpeed does; setClipPan is the one-shot for typing or resetting to centre.
    Q_INVOKABLE void previewSetClipPan(int trackIndex, int clipIndex, double pan);
    Q_INVOKABLE void setClipPan(int trackIndex, int clipIndex, double pan);
    // 3D sound of one clip (a clip with audio; while on it replaces the clip's and the track's pan).
    // `key` is "direction", "height", "distance", "width", "roomSend" or "orbitSecondsPerTurn". A
    // position key writes x, y and z together, and keys all three at the playhead when the position is keyframed. previewSet*
    // coalesces a drag into one undo step like previewSetClipPan; setClipSpatialValue is the one-shot.
    Q_INVOKABLE void setClipSpatialEnabled(int trackIndex, int clipIndex, bool enabled);
    Q_INVOKABLE void previewSetClipSpatialValue(int trackIndex, int clipIndex, const QString &key, double value);
    Q_INVOKABLE void setClipSpatialValue(int trackIndex, int clipIndex, const QString &key, double value);
    Q_INVOKABLE void setClipSpatialOrbit(int trackIndex, int clipIndex, bool enabled, double secondsPerTurn,
                                         bool clockwise);
    // Adds a key at the playhead, or removes the one there. `which` is "position" (x, y and z
    // together), "width" or "roomSend".
    Q_INVOKABLE void toggleClipSpatialKey(int trackIndex, int clipIndex, const QString &which);
    // The edit behind all of the above and set_clip_spatial. `atSeconds` writes keys at that time;
    // without it the edit rule applies at the playhead. One undo step; returns an error text, empty
    // when it worked (also when nothing changed).
    QString editClipSpatial(int trackIndex, int clipIndex, const SpatialPatch &patch,
                            std::optional<double> atSeconds = std::nullopt);
    // Whether the clip has audio to place: an audio clip, or a video clip that has not been muted.
    static bool clipCarriesAudio(const drift::Clip &clip);
    Q_INVOKABLE void setClipRotationSnap(int trackIndex, int clipIndex, double degrees);
    // Discrete, lossless orientation fix (absolute 0/90/180/270, as the inspector shows it) —
    // distinct from the free decorative "Angle" above. Re-fits the clip's box for the new
    // orientation and decodes losslessly; see drift::Clip::rotationCorrection.
    Q_INVOKABLE void setClipOrientation(int trackIndex, int clipIndex, int degrees);
    Q_INVOKABLE bool canMergeSelection() const;
    Q_INVOKABLE void mergeSelectedClips();
    // True when the track holds two or more subtitle clips.
    Q_INVOKABLE bool canMergeAllSubtitlesOnTrack(int trackIndex) const;
    // Merge every subtitle clip on the track into one, regardless of the selection.
    Q_INVOKABLE void mergeAllSubtitlesOnTrack(int trackIndex);
    // One text clip per non-empty cue, placed at the cue's time on a text track; the subtitle
    // clip is removed. Each keeps the subtitle's style and layout.
    Q_INVOKABLE void convertSubtitleToTextClips(int trackIndex, int clipIndex);
    // True when the selection is made up only of text clips.
    Q_INVOKABLE bool canConvertSelectionToSubtitle() const;
    // Replaces the selected text clips with one subtitle clip, one cue per text clip. Style,
    // layout and keyframes come from the earliest clip; the rest contribute only text and timing.
    Q_INVOKABLE void convertSelectionToSubtitle();
    Q_INVOKABLE bool canSeparateAudioSelection() const;
    Q_INVOKABLE void separateAudioFromSelection();
    Q_INVOKABLE bool canSeparateAudioClip(int trackIndex, int clipIndex) const;
    Q_INVOKABLE void separateAudioFromClip(int trackIndex, int clipIndex);

    // Composite clips: a nested timeline played as one clip. Making one moves the selection (and
    // its linked partners) into a new sequence and leaves a composite clip in its place.
    Q_INVOKABLE bool canMakeCompositeFromSelection() const;
    // An empty name falls back to nextCompositeName().
    Q_INVOKABLE void makeCompositeFromSelection(const QString &name = {});
    Q_INVOKABLE QString nextCompositeName() const;
    // GUI entry point: asks the UI for a name (compositeNameRequested) instead of creating directly.
    Q_INVOKABLE void requestMakeComposite();
    // Turns a composite back into its own clips at their original times. The composite's effects,
    // transform, fades and keyframes are discarded; ramped, reversed and non-1x composites refuse.
    Q_INVOKABLE bool canDissolveComposite(int trackIndex, int clipIndex) const;
    Q_INVOKABLE void dissolveComposite(int trackIndex, int clipIndex);

    // Transform layers: a Range adjustment track whose Transform clips move, scale, rotate, tilt
    // and fade every visual track from just below it down to its span end, as one.
    //
    // A layer at the top spanning to the lowest visual track, with one identity clip over the
    // whole timeline (at least 5 s).
    Q_INVOKABLE void addTransformTrack();
    // An identity transform clip on the layer at `trackIndex`; `atSeconds` < 0 is the playhead.
    Q_INVOKABLE void addTransformClip(int trackIndex, double atSeconds = -1.0,
                                      double durationSeconds = -1.0);
    // A layer covering just `trackIndex`, with a clip spanning that track's content.
    Q_INVOKABLE void addTransformLayerAbove(int trackIndex);
    // The toolbar/Add entry: "Transform together" with a selection, otherwise a layer at the top
    // covering everything below with a 5 s clip at the playhead.
    Q_INVOKABLE void addTransformLayerForSelection();
    bool canTransformSelectionTogether() const;

    // The scene camera: one viewpoint the whole sequence is seen through (engine/render3d/scene/SceneCamera3d.h).
    // Stored as Camera clips on a Camera adjustment track, so the camera animates on the timeline
    // with the ordinary keyframe machinery and two clips in a row read as a camera cut.
    //
    // Adds the camera track with one clip at rest over the sequence's length, or just the clip
    // when the track is already there. A camera at rest changes nothing on screen, which is what
    // makes this safe to offer from a menu. Selects the new clip.
    Q_INVOKABLE void addCameraTrack();
    // A camera clip on the existing camera track; `atSeconds` < 0 is the playhead. Use this for a
    // camera cut.
    Q_INVOKABLE void addCameraClip(double atSeconds = -1.0, double durationSeconds = -1.0);
    // True once the sequence has a camera track, whether or not any clip is on it.
    Q_INVOKABLE bool hasCameraTrack() const;

    // Scene lights (engine/render3d/scene/SceneLights.h): Light clips, which light the 3D content of
    // the whole sequence. Adds one in its rest pose on a track of its own, over the sequence's length
    // unless a start or a length is given (seconds), selects it and returns its id.
    Q_INVOKABLE QString addLight(double atSeconds = -1.0, double durationSeconds = -1.0);
    // The same for an Environment clip, which lights the 3D content from all around. Of several that
    // are on, the topmost one counts.
    Q_INVOKABLE QString addEnvironment(double atSeconds = -1.0, double durationSeconds = -1.0);
    // `rig` is "even", "studio", "threePoint" or "sunset". The clip lets go of its panorama.
    Q_INVOKABLE bool setEnvironmentRig(int trackIndex, int clipIndex, const QString &rig);
    // Surrounds the scene with a panorama, a Radiance .hdr file. Says why when the file is none.
    Q_INVOKABLE bool setEnvironmentFile(int trackIndex, int clipIndex, const QUrl &url);
    // Whether the panorama is still being read, during which the preview has plain grey light.
    // environmentFilesChanged fires when that ends; lightWarnings then says what is wrong with the file.
    Q_INVOKABLE bool environmentLoading(int trackIndex, int clipIndex) const;
    // Whether the sequence has a track with a picture on it, which is when a light has work to do.
    Q_INVOKABLE bool hasVisualTrack() const;
    // The settings of a light that are not keyframe tracks; unset fields stay as they are.
    struct LightPatch
    {
        std::optional<drift::LightType> type = {};
        std::optional<QColor> color = {};
        std::optional<bool> castsShadow = {};
        std::optional<double> shadowArea = {};
        std::optional<bool> aimAtTarget = {};
    };
    // One undo step. False when the clip is no light or already has these settings.
    bool setLight(int trackIndex, int clipIndex, const LightPatch &patch, const QString &undoText);
    // `type` is "spot", "directional" or "point".
    Q_INVOKABLE void setLightType(int trackIndex, int clipIndex, const QString &type);
    Q_INVOKABLE void setLightColor(int trackIndex, int clipIndex, const QString &color);
    Q_INVOKABLE void previewSetLightColor(int trackIndex, int clipIndex, const QString &color);
    Q_INVOKABLE void setLightAimAtTarget(int trackIndex, int clipIndex, bool enabled);
    // The clips under the playhead a light can be aimed at.
    Q_INVOKABLE QList<LightAimTarget> lightAimTargets() const;
    // Turns the light towards a clip's centre, or the canvas centre with targetTrack -1, and keeps it
    // aimed there. A point light has no direction to turn.
    Q_INVOKABLE bool aimLightAt(int trackIndex, int clipIndex, int targetTrack = -1, int targetClip = -1);
    // Stands the light "front", "left", "right", "top" or "back" of what it aims at, or where the
    // scene camera is ("camera"), facing it.
    Q_INVOKABLE bool placeLight(int trackIndex, int clipIndex, const QString &direction);
    // Why this light or environment does not do at the playhead what its settings say, one sentence each.
    Q_INVOKABLE QStringList lightWarnings(int trackIndex, int clipIndex, double atSeconds = -1.0) const;
    // A note, not a fault, for the inspector of a light with a shadow: empty unless clips that cast
    // are drawn in track order among other lit clips.
    Q_INVOKABLE QString lightShadowHint(int trackIndex, int clipIndex, double atSeconds = -1.0) const;
    // Ids of the 3D clips on screen while this light or environment is on that ignore scene lights, and the one
    // undo step that lights them.
    Q_INVOKABLE QStringList clipsIgnoringLight(int trackIndex, int clipIndex) const;
    Q_INVOKABLE void lightIgnoringClips(int trackIndex, int clipIndex);
    // How a model, a 3D text or a 3D scene takes the scene lights: "off", "add" or "replace".
    Q_INVOKABLE void setClipSceneLighting(int trackIndex, int clipIndex, const QString &mode);
    // Whether a model, 3D text or 3D scene throws shadows from the scene lights. Not on a splat.
    Q_INVOKABLE void setClipCastShadow(int trackIndex, int clipIndex, bool enabled);
    // The tone map ("none", "aces", "agx") and exposure (0 to 8) of a model, 3D text or splat under scene
    // lights. Not on a 3D scene, whose script chooses its own.
    Q_INVOKABLE void setClipSceneToneMap(int trackIndex, int clipIndex, const QString &toneMap);
    Q_INVOKABLE void setClipSceneExposure(int trackIndex, int clipIndex, double exposure);
    Q_INVOKABLE void previewSetClipSceneExposure(int trackIndex, int clipIndex, double exposure);
    Q_INVOKABLE void setLightCastsShadow(int trackIndex, int clipIndex, bool enabled);
    Q_INVOKABLE void setLightShadowArea(int trackIndex, int clipIndex, double area);
    Q_INVOKABLE void previewSetLightShadowArea(int trackIndex, int clipIndex, double area);
    // Where a clip's centre is at `seconds` in the space a light on `lightTrack` is placed in, with
    // the transform layers over both tracks taken into account.
    QVector3D clipCentreForLight(int lightTrack, int targetTrack, int targetClip, double seconds) const;

    Q_INVOKABLE void makeTransformLayerFromSelection();
    // A layer directly above the topmost track holding one of `clipIds`, spanning to the lowest,
    // with one clip over their time range (or [atSeconds, +durationSeconds) when given). One undo
    // step; selects the new clip. Returns {track, clip, id}, empty when no clip is on a visual track.
    QVariantMap makeTransformLayerForClips(const QStringList &clipIds, double atSeconds = -1.0,
                                           double durationSeconds = -1.0);
    // Sets the last track the layer at `trackIndex` covers; `endTrackId` must be one of
    // transformSpanOptions. One undo step. False when refused.
    Q_INVOKABLE bool setTransformSpan(int trackIndex, const QString &endTrackId);
    // The valid span ends for the layer at `trackIndex`, top to bottom. An end never
    // cuts through a nested layer's span or reaches past an enclosing layer's end.
    Q_INVOKABLE QList<TransformSpanOption> transformSpanOptions(int trackIndex) const;
    // The tracks the layer at `trackIndex` covers.
    Q_INVOKABLE TransformLayerCoverage transformLayerCoverage(int trackIndex) const;
    // The clips on covered tracks overlapping clips[clipIndex] of the layer.
    Q_INVOKABLE QList<ClipRefView> transformLayerCoveredClips(int trackIndex, int clipIndex) const;
    // The layers covering `trackIndex`, outermost first.
    Q_INVOKABLE QList<int> transformLayersCovering(int trackIndex) const;
    // Selects the innermost transform clip over the selected clip (Shift+G).
    Q_INVOKABLE void selectTransformParent();
    // Selects the clips the transform clip at (trackIndex, clipIndex) moves.
    Q_INVOKABLE void selectTransformChildren(int trackIndex, int clipIndex);
    QList<SequenceRef> sequenceTabs() const;
    // Every composite in the project as [{id, name}], open or not, for the timeline's switcher.
    Q_INVOKABLE QList<SequenceRef> compositeSequences() const;
    // The export dialog's timeline choices: the main timeline (id "") first, then every composite.
    Q_INVOKABLE QList<SequenceRef> exportTimelineChoices() const;
    QString activeSequenceId() const { return m_project.activeSequenceId(); }
    // Opens (or switches to) a composite's tab. "" switches to the main timeline.
    Q_INVOKABLE void openSequence(const QString &sequenceId);
    Q_INVOKABLE void newTimeline();
    // Creates an empty timeline: a composite with one video track at the project's canvas size and fps, plus its bin item in folderId, as one undo step. An empty name takes the first free "Timeline N". Doesn't open it. Returns the composite asset's id ("" when the edit was refused).
    QString createTimeline(const QString &name, const QString &folderId);
    Q_INVOKABLE void openCompositeClip(int trackIndex, int clipIndex);
    Q_INVOKABLE void openCompositeAsset(const QString &assetId);
    Q_INVOKABLE void closeSequenceTab(const QString &sequenceId);
    // Renders the composite clip's range to a new video file and swaps the clip (and any audio
    // separated from it) over to that file. Runs in the background on the export slot.
    Q_INVOKABLE bool flattenComposite(int trackIndex, int clipIndex);
    Q_INVOKABLE void separateAllAudioTracks(int trackIndex, int clipIndex);
    Q_INVOKABLE void separateAllAudioTracksFromSelection();
    Q_INVOKABLE QList<AudioStreamView> clipAudioStreams(int trackIndex, int clipIndex) const;
    Q_INVOKABLE int clipAudioStreamCount(int trackIndex, int clipIndex) const;
    Q_INVOKABLE void setClipAudioStreamIndex(int trackIndex, int clipIndex, int streamIndex);
    Q_INVOKABLE bool canUnlinkSelection() const;
    Q_INVOKABLE void unlinkSelectedClips();
    Q_INVOKABLE bool canLinkSelection() const;
    Q_INVOKABLE void linkSelectedClips();
    Q_INVOKABLE void setClipMask(int trackIndex, int clipIndex, const drift::MaskView &mask);
    // The mask the clip's mask edits read and write: the one on a mask adjustment, or the one
    // pinned to a media clip. The MCP partial update starts from it.
    drift::MaskView clipMaskView(int trackIndex, int clipIndex) const;

    // The mask shapes the assets panel offers as cards: {id, label} per entry. A "media" mask is
    // not here — it needs a file, so the panel asks for one and calls addMediaMaskToClip.
    Q_INVOKABLE QList<drift::MaskCatalogEntry> maskCatalog() const;
    // The mask as an SVG "d" string on the 0..100 grid MasksTab.qml scales from, for the
    // asset cards. Serialized from the same drift::maskPath the compositor rasterizes.
    Q_INVOKABLE QString maskShapeSvgPath(const QString &shape) const;
    // Pin a new mask to a clip, stacking on any already there rather than replacing them, and
    // select the mask adjustment it created. Ignores clips that cannot carry a mask.
    Q_INVOKABLE void addMaskToClip(int trackIndex, int clipIndex, const QString &shape);
    // A mask clip on one of `trackIndex`'s lanes, pinned to nothing: it masks whatever that track
    // shows over its span. This is what dropping a mask on empty track space means.
    Q_INVOKABLE void addMaskLaneClip(int trackIndex, const QString &shape, double atSeconds = -1.0,
                                     double durationSeconds = -1.0);
    // Pin an image or video as a raster mask, the way a segmentation matte is pinned.
    Q_INVOKABLE void addMediaMaskToClip(int trackIndex, int clipIndex, const QUrl &url);
    // Freeform vertex editing, driven by the preview overlay. `pointIndex` is the insertion slot,
    // so passing the index after an edge's first vertex splits that edge.
    Q_INVOKABLE void insertMaskPoint(int trackIndex, int clipIndex, int pointIndex, double x,
                                     double y);
    Q_INVOKABLE void removeMaskPoint(int trackIndex, int clipIndex, int pointIndex);
    // Partial patch keyed like shapeStyle (layer, layers, contours and path take their map, list
    // and string forms): only the keys present are applied, like setTextStyle.
    Q_INVOKABLE void setShapeStyle(int trackIndex, int clipIndex, const QList<drift::KeyValueEntry> &patch);

    // Custom path editing (ShapeKind::Path). Contours are in the clip's normalized box (0..1;
    // tangents are offsets from the vertex), as in shapeStyle.contours.
    // setShapeContours writes the edit and refits the box so the points stay inside 0..1 without
    // the shape moving on screen, then returns the contours as stored: a drag calls it with
    // commit=false per move (one undo step, opened on the first call) and commit=true on release,
    // and must re-read the clip's frame and adopt the returned contours after every call, because
    // a refit changes both. A path with keys writes the key at the playhead instead of the base.
    Q_INVOKABLE QList<drift::ShapeContourView> setShapeContours(int trackIndex, int clipIndex,
                                                                const QList<drift::ShapeContourView> &contours,
                                                                bool commit);
    // The contours at the playhead (the resolved key interpolation); empty unless a Path clip.
    Q_INVOKABLE QList<drift::ShapeContourView> shapeContoursAt(int trackIndex, int clipIndex) const;
    // Stopwatch: on keys the current path at the playhead, off clears the keys and keeps the path
    // as it stands at the playhead.
    Q_INVOKABLE void setShapePathKeyed(int trackIndex, int clipIndex, bool keyed);
    Q_INVOKABLE void removeShapePathKey(int trackIndex, int clipIndex, double atSeconds);
    // "Make editable": any shape becomes an equivalent Path, keeping layers and transform.
    Q_INVOKABLE void convertShapeToPath(int trackIndex, int clipIndex);
    // A new Path clip from contours drawn on the canvas, in canvas px (tangents in px too). Returns
    // the new, selected clip, track -1 when none was added.
    Q_INVOKABLE ClipRefView addPathShapeClip(const QList<drift::ShapeContourView> &canvasContours, int trackIndex,
                                             double atSeconds);
    // The "My shapes" library (shape ids "user:<stem>"). Paths may be a file path or a file:// URL.
    Q_INVOKABLE QString saveShapeToLibrary(int trackIndex, int clipIndex, const QString &name);
    Q_INVOKABLE bool renameUserShape(const QString &shapeId, const QString &name);
    Q_INVOKABLE bool deleteUserShape(const QString &shapeId);
    // Both report a failure through lastMessage (error) and return an empty id / a track of -1.
    Q_INVOKABLE QString importSvgToLibrary(const QString &path);
    Q_INVOKABLE ClipRefView importSvgAsShapeClip(const QString &path, int trackIndex, double atSeconds);

    // Vector (Lottie / SVG) clips. `source` is the document text itself or a path to a .json/.svg
    // file; opts keys: kind (lottie|svg, else detected), fit, loop, offset (seconds), slots
    // ({id: value}), name, duration (seconds; default = the animation's own length, 5 s for a
    // still). Every reply carries the inspect report of the document; report.ok and report.error
    // say whether the call worked.
    Q_INVOKABLE bool vectorSupportAvailable() const;
    Q_INVOKABLE drift::VectorClipResult addVectorClip(const QString &source, int trackIndex, double atSeconds,
                                                      const QList<drift::KeyValueEntry> &opts = {});
    Q_INVOKABLE drift::VectorClipResult setVectorSource(int trackIndex, int clipIndex, const QString &source,
                                                        const QList<drift::KeyValueEntry> &opts = {});
    Q_INVOKABLE QString setVectorOptions(int trackIndex, int clipIndex, const QList<drift::KeyValueEntry> &opts);
    // Keys: firstPage, lastPage (0 = through the end), layout, gridColumns, gap.
    Q_INVOKABLE QString setPdfOptions(int trackIndex, int clipIndex, const QList<drift::KeyValueEntry> &opts);
    // A null/invalid value removes the override. Returns an error string, empty on success.
    Q_INVOKABLE QString setVectorSlot(int trackIndex, int clipIndex, const QString &name,
                                      const QVariant &value);
    // Declared slots with the clip's current overrides (value unset where there is none).
    Q_INVOKABLE QList<drift::VectorSlotView> vectorSlots(int trackIndex, int clipIndex) const;
    Q_INVOKABLE drift::VectorInspectView inspectVector(const QString &source, const QString &kind = {}) const;
    Q_INVOKABLE drift::VectorInspectView inspectVectorClip(int trackIndex, int clipIndex) const;
    Q_INVOKABLE QString vectorSourceText(int trackIndex, int clipIndex) const;
    // 3D model (.glb) clips. opts keys: animation (index), loop, offset (seconds), name, duration
    // (seconds; default = the first animation's length, 5 s for a static model), the legacy pose
    // keys (scale, depth, rotX, rotY, rotZ), the light switches light<n>_enabled and colours
    // light<n>_color, and the light statics (ambient, light<n>_<x|y|z|intensity|radius|cone|aimX|
    // aimY>) as plain values — keyframe the statics through setClipKeyframe with "model3d.<key>".
    Q_INVOKABLE drift::Model3dClipResult addModel3dClip(const QString &path, int trackIndex, double atSeconds,
                                                        const QList<drift::KeyValueEntry> &opts = {});
    // A Procedural 3D clip from an installed package. Params start at the package's defaults.
    // opts: duration (seconds), seed (int), name.
    Q_INVOKABLE drift::ProceduralClipResult addProceduralClip(const QString &packageId, int trackIndex,
                                                              double atSeconds,
                                                              const drift::ProceduralClipOptions &opts = {});
    // Installed procedural packages, valid ones only.
    Q_INVOKABLE QList<drift::ProceduralPackageView> proceduralPackages() const;
    // Repoints a Procedural clip at another package: params reset to its defaults, keyframes kept
    // only for params the new package also declares. One undo step. keepValues is for a copy of the
    // clip's own package, whose params are the same ones: their values stay. A `name` renames the clip.
    Q_INVOKABLE bool setProceduralPackage(int trackIndex, int clipIndex, const QString &packageId,
                                          bool keepValues = false, const QString &name = {});
    // Static (non-keyframed) writes of a Procedural clip's params; bool and enum params are numbers.
    Q_INVOKABLE bool setProceduralParam(int trackIndex, int clipIndex, const QString &key, double value);
    Q_INVOKABLE bool setProceduralVec2Param(int trackIndex, int clipIndex, const QString &key, double x,
                                            double y);
    Q_INVOKABLE bool setProceduralColorParam(int trackIndex, int clipIndex, const QString &key,
                                             const QString &value);
    Q_INVOKABLE bool setProceduralSeed(int trackIndex, int clipIndex, int seed);
    // Built-in generator clips: solid, gradient, noise, test patterns, countdown, particles. `id` is a
    // kind id ("gen.noise") or a preset id ("particles.confetti"). opts: duration (seconds), seed (int),
    // name, params (map keyed like the clip's "proc.<key>" keyframe properties, e.g. {"emitter.x": 0.3}).
    Q_INVOKABLE drift::GeneratorClipResult addGeneratorClip(const QString &id, int trackIndex, double atSeconds,
                                                            const drift::GeneratorClipOptions &opts = {});
    // The kinds and presets the Generators tab lists.
    Q_INVOKABLE QList<drift::GeneratorView> generatorCatalog() const;
    Q_INVOKABLE QList<drift::GeneratorCategoryView> generatorCategories() const;
    // A Generator clip's text params (the particle sprite's image path or emoji).
    Q_INVOKABLE bool setProceduralTextParam(int trackIndex, int clipIndex, const QString &key, const QString &value);
    // Scripted text: a Lua script on a Text clip that returns the text for every frame. An empty
    // script switches it back to the typed text.
    Q_INVOKABLE bool setTextScript(int trackIndex, int clipIndex, const QString &script);
    // The script and what it says at the playhead (or the clip start when the playhead is
    // elsewhere). `error` is empty when it runs.
    Q_INVOKABLE drift::TextScriptStatusView textScriptStatus(int trackIndex, int clipIndex) const;
    Q_INVOKABLE QList<drift::TextScriptPresetView> textScriptPresets() const;
    // What the last render of the clip reported: {known, packageId, error, errors[], log[], serial}.
    Q_INVOKABLE drift::ProceduralDiagnosticsView proceduralDiagnostics(const QString &clipId) const;
    Q_INVOKABLE drift::Model3dClipResult setModel3dSource(int trackIndex, int clipIndex, const QString &path,
                                                          const QList<drift::KeyValueEntry> &opts = {});
    // Returns an error string, empty on success.
    Q_INVOKABLE QString setModel3dOptions(int trackIndex, int clipIndex, const QList<drift::KeyValueEntry> &opts);
    Q_INVOKABLE drift::Model3dInspectView inspectModel3d(const QString &path) const;
    Q_INVOKABLE drift::Model3dClipResult inspectModel3dClip(int trackIndex, int clipIndex) const;
    Q_INVOKABLE drift::PdfInspectView inspectPdf(const QString &path) const;
    Q_INVOKABLE drift::PdfClipInspectView inspectPdfClip(int trackIndex, int clipIndex) const;
    Q_INVOKABLE void setClipFade(int trackIndex, int clipIndex, double fadeInSeconds, double fadeOutSeconds);
    // edge: "in" | "out" | "both".
    Q_INVOKABLE void setClipFadeCurve(int trackIndex, int clipIndex, const QString &edge,
                                      const QString &curve, const QVariantList &handles = {});
    // which: "animIn" | "animOut". Partial patch: kind (any id, "none" clears) / duration / curve
    // (or legacy ease) / handles ([x1, y1, x2, y2] for the bezier curve). Never touches the fade.
    Q_INVOKABLE void setClipAnimation(int trackIndex, int clipIndex, const QString &which,
                                      const QVariantMap &patch);
    // [{id, label}] for every animation kind the pickers offer, in menu order. "none" is not in it.
    Q_INVOKABLE QList<drift::ClipAnimationKindView> clipAnimationKinds() const;
    // which: "animIn" | "animOut" | "both". kind: "none" (clears animation and fade), "fade"
    // (animation cleared, fade kept or 0.5 s) or an animation id (fade follows it when the edge
    // had none). One undo step.
    Q_INVOKABLE void applyClipAnimationPreset(int trackIndex, int clipIndex, const QString &which,
                                              const QString &kind);
    // linkedAudio: also add the same transition between the two clips' linked audio, when they sit
    // next to each other on one audio track.
    Q_INVOKABLE void addTransition(int trackIndex, int clipIndex, const QString &kind, double durationSeconds,
                                   bool linkedAudio = true);
    Q_INVOKABLE void removeTransition(int trackIndex, const QString &transitionId);
    Q_INVOKABLE void setTransitionDuration(int trackIndex, const QString &transitionId, double durationSeconds);
    Q_INVOKABLE void setTransitionKind(int trackIndex, const QString &transitionId, const QString &kind);
    Q_INVOKABLE bool setTransitionParam(int trackIndex, const QString &transitionId, const QString &key,
                                        double value);
    Q_INVOKABLE void previewSetTransitionParam(int trackIndex, const QString &transitionId,
                                               const QString &key, double value);
    // An empty id when the clip has no transition into its partner.
    Q_INVOKABLE TransitionView transitionBetweenClips(int trackIndex, int clipIndex) const;
    // True when addTransition on this clip would find a right-hand partner to transition into.
    Q_INVOKABLE bool hasTransitionPartner(int trackIndex, int clipIndex) const;
    Q_INVOKABLE QList<TransitionKindView> transitionKinds() const;
    // The kinds that make sense on this track: on an audio track only those with an audible
    // curve (crossfade, dip); everything elsewhere.
    Q_INVOKABLE QList<TransitionKindView> transitionKindsForTrack(int trackIndex) const;
    Q_INVOKABLE QList<CatalogCategory> transitionCategories() const;
    Q_INVOKABLE void selectTransition(int trackIndex, int leftClipIndex);
    // selectionOnly: only cuts between two clips that are both in the multi-selection on this
    // track; otherwise every eligible cut. Existing transitions are re-kinded, empty cuts get one
    // at the preferred duration. One undo step.
    Q_INVOKABLE void applyTransitionToCuts(int trackIndex, const QString &kind, bool selectionOnly);
    Q_INVOKABLE int selectedCutCount(int trackIndex) const;
    // Hover preview: swaps the kind at a cut (or inserts a temporary transition), loops playback
    // around it. Nothing is pushed to the undo stack; endTransitionPreview restores the project and
    // the playhead. Any committed transition edit ends a running preview first.
    Q_INVOKABLE void beginTransitionPreview(int trackIndex, int leftClipIndex, const QString &kind);
    Q_INVOKABLE void endTransitionPreview();
    Q_INVOKABLE void addTransitionAtPlayhead();
    Q_INVOKABLE void clearTransitionSelection();
    // A colour property ("text.color") fans out to its four channel tracks (<prop>.r/g/b/a) as
    // one undo step. Clears every channel when the colour is invalid.
    Q_INVOKABLE void setClipColorKeyframe(int trackIndex, int clipIndex, const QString &prop,
                                          double atSeconds, const QColor &color);
    // An explicit key at `atSeconds` (the diamond, Alt+K, set_keyframe), whether the property is
    // animated or not. False when nothing was written: a bad clip index or a property the clip does
    // not have.
    Q_INVOKABLE bool setClipKeyframe(int trackIndex, int clipIndex, const QString &prop, double atSeconds,
                                     double value);
    // A value edit at `atSeconds` (a typed value, a nudge, a switch) under the edit rule
    // (drift::KeyWrite::Edit), as one undo step. Same return as setClipKeyframe.
    Q_INVOKABLE bool setClipPropertyValue(int trackIndex, int clipIndex, const QString &prop, double atSeconds,
                                          double value);
    // A vec2 effect param ("fx.<i>.<key>") keys its two axis tracks (<prop>.x/.y) as one undo step.
    Q_INVOKABLE void setClipVec2Keyframe(int trackIndex, int clipIndex, const QString &prop,
                                         double atSeconds, double x, double y);
    // Removes the key nearest atSeconds from each <prop><suffix> track as one undo step; for
    // params whose keys live on several channel tracks (colour ".r/.g/.b/.a", vec2 ".x/.y").
    Q_INVOKABLE void removeClipChannelKeyframes(int trackIndex, int clipIndex, const QString &prop,
                                                double atSeconds, const QStringList &suffixes);
    // False when no key sits within kKeyframeToleranceUs of atSeconds, so a caller can say so
    // rather than report a removal that did not happen.
    Q_INVOKABLE bool removeClipKeyframe(int trackIndex, int clipIndex, const QString &prop, double atSeconds);
    Q_INVOKABLE bool previewMoveClipKeyframe(int trackIndex, int clipIndex, const QString &prop,
                                             double fromSeconds, double toSeconds, double value);
    // Shifts every key of each animated prop in `deltas` (prop -> value delta) by that delta. The
    // delta is measured from the keys as they were when the drag began, so repeated calls set the
    // offset rather than stack it. Static props are skipped. Commit with commitPreviewDrag().
    Q_INVOKABLE bool previewOffsetClipKeyframes(int trackIndex, int clipIndex, const QVariantMap &deltas);
    // One-shot form of previewOffsetClipKeyframes, as one undo step.
    Q_INVOKABLE bool offsetClipKeyframes(int trackIndex, int clipIndex, const QVariantMap &deltas);
    Q_INVOKABLE QList<drift::KeyframePointView> clipKeyframes(int trackIndex, int clipIndex, const QString &prop) const;
    // Every property of the clip that carries an animation, in strip order.
    Q_INVOKABLE QStringList clipAnimatedProperties(int trackIndex, int clipIndex) const;
    // Whether a property's keyframes drive it. Switched off, the keys are kept but the property
    // holds its first key's value — the inspector row's label is what toggles this.
    Q_INVOKABLE bool clipPropertyKeyframesEnabled(int trackIndex, int clipIndex,
                                                  const QString &prop) const;
    Q_INVOKABLE void setClipPropertyKeyframesEnabled(int trackIndex, int clipIndex,
                                                     const QString &prop, bool enabled);
    Q_INVOKABLE void toggleClipPropertyKeyframesEnabled(int trackIndex, int clipIndex,
                                                        const QString &prop);
    Q_INVOKABLE double propertyValueAt(int trackIndex, int clipIndex, const QString &prop,
                                       double atSeconds, double fallback) const;
    // What the property evaluates to with no keyframes at all — the same implicit defaults
    // the compositor uses, so an unkeyed curve is drawn where the clip actually sits.
    Q_INVOKABLE double propertyBaseValue(int trackIndex, int clipIndex, const QString &prop,
                                         double fallback = 0.0) const;
    // Tangent handles for the curve editor. dx/dy arrive in seconds / property units, relative
    // to the key. `preview` variants coalesce a drag into one undo entry via begin/commitPreviewDrag.
    Q_INVOKABLE void setKeyframeTangents(int trackIndex, int clipIndex, const QString &prop,
                                         double atSeconds, double inDx, double inDy, double outDx,
                                         double outDy, bool corner);
    Q_INVOKABLE void previewSetKeyframeTangents(int trackIndex, int clipIndex, const QString &prop,
                                                double atSeconds, double inDx, double inDy,
                                                double outDx, double outDy, bool corner);
    Q_INVOKABLE void setKeyframeHold(int trackIndex, int clipIndex, const QString &prop,
                                     double atSeconds, bool hold);
    // Catmull-Rom auto tangents on the key at atSeconds, or on every key when `all`. Never touches
    // the other position axis. Returns false when the property has no such key.
    Q_INVOKABLE bool setKeyframeSmooth(int trackIndex, int clipIndex, const QString &prop, double atSeconds,
                           bool all);
    struct KeyframeBatch
    {
        QString prop;
        QList<QPointF> keys; // x = timeline seconds, y = value
    };
    // Writes many keys in one undo step. `interpolation` (linear, hold, ease, smooth; empty keeps
    // the tangents) is applied to every key of each property afterwards. Returns the first prop
    // the clip does not have, in which case nothing is changed; empty on success.
    QString setClipKeyframes(int trackIndex, int clipIndex, const QList<KeyframeBatch> &batches,
                             bool replace, const QString &interpolation);
    Q_INVOKABLE void setKeyframeInterpolation(int trackIndex, int clipIndex, const QString &prop,
                                              const QString &mode);
    Q_INVOKABLE void setKeyframeEasingAt(int trackIndex, int clipIndex, const QString &prop,
                                         double atSeconds, const QString &mode);
    // Curve-editor easing, addressed by key time. The `preview` variant skips the undo entry; the
    // QML wraps it in begin/commitPreviewDrag.
    Q_INVOKABLE QList<drift::EasingPresetView> easingPresets() const;
    // Named non-bezier curves for a place that picks one: "fade" or "text".
    Q_INVOKABLE QList<drift::CurveStyleView> curveStyles(const QString &domain) const;
    Q_INVOKABLE QList<QPointF> easingSamples(const drift::EasingSpecView &spec, int n) const;
    Q_INVOKABLE drift::KeyframeSegmentEasing keyframeSegmentEasing(int trackIndex, int clipIndex, const QString &prop,
                                                                   double atSeconds) const;
    Q_INVOKABLE void setKeyframeSegmentEasing(int trackIndex, int clipIndex, const QString &prop,
                                              double atSeconds, const drift::EasingSpecView &spec);
    Q_INVOKABLE void previewSetKeyframeSegmentEasing(int trackIndex, int clipIndex,
                                                     const QString &prop, double atSeconds,
                                                     const drift::EasingSpecView &spec);
    Q_INVOKABLE void applyEasingToAllSegments(int trackIndex, int clipIndex, const QString &prop,
                                              const drift::EasingSpecView &spec);
    Q_INVOKABLE QString saveEasingPreset(const QString &label, const drift::EasingSpecView &spec);
    Q_INVOKABLE bool renameEasingPreset(const QString &id, const QString &label);
    Q_INVOKABLE bool deleteEasingPreset(const QString &id);
    Q_INVOKABLE void copyEasingToClipboard(const drift::EasingSpecView &spec) const;
    // An empty `kind` when the clipboard holds no easing.
    Q_INVOKABLE drift::EasingSpecView easingFromClipboard() const;
    Q_INVOKABLE void resetClipTransform(int trackIndex, int clipIndex);
    // Uniform scale so the clip's frame sits inside (fill = covers) the canvas, centred. Rotation,
    // opacity and flips are untouched; animated tracks take a key at the playhead like any edit.
    Q_INVOKABLE bool fitClipToFrame(int trackIndex, int clipIndex, bool fill);
    Q_INVOKABLE void resetClipTransformGroup(int trackIndex, int clipIndex, const QString &group);
    Q_INVOKABLE QList<EffectCatalogItem> effectCatalog() const;
    Q_INVOKABLE QList<CatalogCategory> effectCategories() const;
    Q_INVOKABLE QList<EffectTemplateItem> effectTemplateCatalog() const;
    Q_INVOKABLE QList<CatalogCategory> effectTemplateCategories() const;
    Q_INVOKABLE void addEffect(int trackIndex, int clipIndex, const QString &effectId);
    Q_INVOKABLE void applyEffectTemplate(int trackIndex, int clipIndex, const QString &templateId);
    Q_INVOKABLE void removeEffect(int trackIndex, int clipIndex, int effectIndex);
    // Removes every video and audio effect on the clip (and its masks when `includeMasks`) in one
    // undo step: the adjustments pinned to it go, and a nested lane left empty goes with them. A
    // pinned adjustment stands for its clip. Only this clip's stacks: a linked A/V partner keeps
    // its own. Returns how many adjustment clips were deleted; 0 changes nothing and pushes no undo.
    Q_INVOKABLE int removeAllEffects(int trackIndex, int clipIndex, bool includeMasks = false);
    Q_INVOKABLE void setEffectEnabled(int trackIndex, int clipIndex, int effectIndex, bool enabled);
    // Drops all but the newest `keepLast` applied steps, and every undone (redo) one. Returns
    // how many steps went.
    Q_INVOKABLE int clearUndoHistory(int keepLast);
    // History snapshots on disk, and this project's own history limit (the Settings values apply
    // until it is set).
    Q_INVOKABLE drift::HistoryStats historyStats(bool size = false);
    Q_INVOKABLE drift::HistorySettings historySettings() const;
    Q_INVOKABLE drift::HistoryTake takeSnapshot(const QString &label = {});
    Q_INVOKABLE drift::HistorySnapshotList listSnapshots() const;
    Q_INVOKABLE drift::HistoryJump restoreSnapshot(const QString &hash);
    Q_INVOKABLE drift::HistoryLimitResult setProjectHistorySteps(int steps);
    Q_INVOKABLE drift::HistoryLimitResult setProjectHistoryPersist(bool persist);
    Q_INVOKABLE drift::HistoryLimitResult resetProjectHistory();
    // Unset optionals leave that part of the project's setting as it is.
    drift::HistoryLimitResult setHistoryLimit(bool reset, std::optional<int> steps, std::optional<bool> persist);
    drift::HistoryJump jumpToHistory(int index, const QString &hash);
    Q_INVOKABLE void moveEffect(int trackIndex, int clipIndex, int fromIndex, int toIndex);
    Q_INVOKABLE bool setEffectParam(int trackIndex, int clipIndex, int effectIndex, const QString &key,
                                    double value);
    Q_INVOKABLE bool setEffectVec2Param(int trackIndex, int clipIndex, int effectIndex,
                                        const QString &key, double x, double y);
    Q_INVOKABLE bool setEffectColorParam(int trackIndex, int clipIndex, int effectIndex,
                                         const QString &key, const QString &value);
    // Curve, gradient and look params: the value is a JSON string (curve, gradient) or a look id
    // (lut). Commit-once; previewSetEffectTextParam is the drag stream for curve editors.
    Q_INVOKABLE bool setEffectTextParam(int trackIndex, int clipIndex, int effectIndex,
                                        const QString &key, const QString &value);
    // File-path params (model3d .glb). Same commit-once path as colour — no preview stream.
    // Takes a QUrl like bin().replaceSource / importSubtitleFile so the portal and native
    // dialogs hand us a real local path without QML having to call toLocalFile().
    Q_INVOKABLE bool setEffectStringParam(int trackIndex, int clipIndex, int effectIndex,
                                          const QString &key, const QUrl &url);
    // Clip params ("clip" type, e.g. the clip Behind Subject sits in). Empty clears the choice
    // back to automatic.
    Q_INVOKABLE bool setEffectClipParam(int trackIndex, int clipIndex, int effectIndex,
                                        const QString &key, const QString &clipId);
    // What a clip param can point at: every video or image clip on a visible track beneath the
    // clip that overlaps it in time, nearest track first.
    Q_INVOKABLE QList<EffectClipTarget> effectClipCandidates(int trackIndex, int clipIndex) const;
    // The clip a clip param resolves to right now — the chosen one, or with none chosen the
    // nearest video or image clip beneath at the playhead, which is what the renderer uses.
    // Empty (no id) when there is none.
    Q_INVOKABLE EffectClipTarget effectClipTarget(int trackIndex, int clipIndex, int effectIndex,
                                                  const QString &key) const;
    // The Face Props effect's picker. [{id, name, thumbnailPath, description, license, modelPath,
    // removable}]; removable is true for props the user imported.
    Q_INVOKABLE QList<FacePropItem> facePropLibrary() const;
    // A .zip or a folder holding one or many props (each a folder with a prop.json). Reports in the
    // toast; returns {installed: [ids], errors: [messages]}.
    Q_INVOKABLE FacePropImportReply importFaceProps(const QUrl &url);
    Q_INVOKABLE bool removeFaceProp(const QString &propId);
    // Points a face_props effect at the prop and resets its placement to the prop's fitted values,
    // as one undo step. Lighting and the face index are the user's and stay as they are.
    Q_INVOKABLE bool applyFaceProp(int trackIndex, int clipIndex, int effectIndex,
                                   const QString &propId);
    // Adds a Face Props effect to the clip and applies the prop to it, as one undo step.
    Q_INVOKABLE bool addFaceProp(int trackIndex, int clipIndex, const QString &propId);
    Q_INVOKABLE QList<AudioEffectItem> audioEffectCatalog() const;
    Q_INVOKABLE QList<CatalogCategory> audioEffectCategories() const;
    Q_INVOKABLE void addAudioEffect(int trackIndex, int clipIndex, const QString &effectId);
    Q_INVOKABLE void removeAudioEffect(int trackIndex, int clipIndex, int effectIndex);
    Q_INVOKABLE void setAudioEffectEnabled(int trackIndex, int clipIndex, int effectIndex, bool enabled);
    Q_INVOKABLE void moveAudioEffect(int trackIndex, int clipIndex, int fromIndex, int toIndex);
    Q_INVOKABLE bool setAudioEffectParam(int trackIndex, int clipIndex, int effectIndex,
                                         const QString &key, double value);
    Q_INVOKABLE void previewSetAudioEffectParam(int trackIndex, int clipIndex, int effectIndex,
                                                const QString &key, double value);
    // Sets every value the manifest preset lists as one undo step. A keyframed parameter gets its
    // static value replaced and keeps its keys, so the animation still plays over the new base.
    Q_INVOKABLE bool applyAudioEffectPreset(int trackIndex, int clipIndex, int effectIndex,
                                            const QString &presetId);
    // Sets a "tempoSync" parameter to `division` ("1/4", "1/8", "1/8d" dotted, "1/8t" triplet) of
    // the beat at the project's detected BPM, in ms, halved until it fits the parameter's maximum.
    // False when no beats are detected or the parameter is not a tempo one. See audioTempoSyncMs.
    Q_INVOKABLE bool setAudioEffectTempoSync(int trackIndex, int clipIndex, int effectIndex,
                                             const QString &key, const QString &division);
    // Chain-level switches, kept on the clip hosting the stack. Bypass silences the whole chain
    // without touching the effects; ring lets reverb and echo tails play on past the clip's end.
    Q_INVOKABLE bool setAudioEffectsBypassed(int trackIndex, int clipIndex, bool bypassed);
    Q_INVOKABLE bool setAudioEffectsRing(int trackIndex, int clipIndex, bool ring);
    // A/B compare, session only: swaps the stack with the clip's other slot (a copy of the
    // stack on first use). One undo step; the slots are dropped with the project or the clip.
    Q_INVOKABLE bool swapAudioChainSlot(int trackIndex, int clipIndex);
    // Saves only the audio effects as a "My chains" preset; apply* takes only the audio half of
    // a preset, so a saved video+audio stack can be dropped from the Audio FX browser too.
    Q_INVOKABLE QString saveAudioChainAsPreset(int trackIndex, int clipIndex, const QString &label);
    Q_INVOKABLE bool applyAudioChainPreset(int trackIndex, int clipIndex, const QString &presetId);

    // Effect stacks travel as JSON on the system clipboard, so a copy also crosses to a second
    // running instance. -1 for both indices means the whole clip.
    Q_INVOKABLE void copyEffectToClipboard(int trackIndex, int clipIndex, int effectIndex);
    Q_INVOKABLE void copyAudioEffectToClipboard(int trackIndex, int clipIndex, int effectIndex);
    Q_INVOKABLE void copyClipEffectsToClipboard(int trackIndex, int clipIndex);
    // Reading the clipboard is a synchronous round-trip to whichever process owns the selection,
    // so callers ask this when a menu opens rather than binding it.
    Q_INVOKABLE bool clipboardHasEffects() const;
    Q_INVOKABLE void pasteEffectsFromClipboard(int trackIndex, int clipIndex);

    Q_INVOKABLE bool canPasteAttributes() const;
    Q_INVOKABLE ClipboardAttributes clipboardAttributes() const;
    Q_INVOKABLE void requestPasteAttributes();
    Q_INVOKABLE void pasteAttributes(const PasteAttributeOptions &options);

    Q_INVOKABLE QList<UserEffectPreset> userEffectPresets() const;
    // The saved stacks that hold audio effects: the "My chains" of the Audio FX browser.
    Q_INVOKABLE QList<UserEffectPreset> userAudioChainPresets() const;
    // Maps between a value in [min, max] (min > 0) and a 0..1 slider position on a log scale, for
    // the audio effect parameters declared "scale": "log".
    Q_INVOKABLE double logSliderPosition(double value, double min, double max) const;
    Q_INVOKABLE double logSliderValue(double position, double min, double max) const;
    Q_INVOKABLE QString saveEffectAsPreset(int trackIndex, int clipIndex, int effectIndex,
                                           const QString &label);
    Q_INVOKABLE QString saveAudioEffectAsPreset(int trackIndex, int clipIndex, int effectIndex,
                                                const QString &label);
    Q_INVOKABLE QString saveClipEffectsAsPreset(int trackIndex, int clipIndex,
                                                const QString &label);
    Q_INVOKABLE void applyEffectPreset(int trackIndex, int clipIndex, const QString &presetId);
    Q_INVOKABLE bool renameUserEffectPreset(const QString &presetId, const QString &label);
    Q_INVOKABLE bool deleteUserEffectPreset(const QString &presetId);
    // My Effects: how many effects in the project use the imported package `effectId`, and
    // deleting the package from disk. Packages from Drift itself or an add-on are refused.
    Q_INVOKABLE int userEffectUses(const QString &effectId) const;
    Q_INVOKABLE bool deleteUserEffect(const QString &effectId);
    Q_INVOKABLE bool exportUserEffectPreset(const QString &presetId, const QUrl &fileUrl);
    Q_INVOKABLE bool importUserEffectPreset(const QUrl &fileUrl);
    Q_INVOKABLE void setTrackMuted(int trackIndex, bool muted);
    Q_INVOKABLE void setTrackHidden(int trackIndex, bool hidden);
    Q_INVOKABLE void setTrackSolo(int trackIndex, bool solo);
    Q_INVOKABLE bool trackSolo(int trackIndex) const;
    Q_INVOKABLE void setTrackLocked(int trackIndex, bool locked);
    Q_INVOKABLE bool trackLocked(int trackIndex) const;
    Q_INVOKABLE void setTrackVolume(int trackIndex, double volume);
    Q_INVOKABLE void previewTrackVolume(int trackIndex, double volume);
    Q_INVOKABLE double trackVolume(int trackIndex) const;
    Q_INVOKABLE void setTrackPan(int trackIndex, double pan);
    Q_INVOKABLE void previewTrackPan(int trackIndex, double pan);
    Q_INVOKABLE double trackPan(int trackIndex) const;
    Q_INVOKABLE AudioLevels trackAudioLevels(int trackIndex) const;
    Q_INVOKABLE AudioLevels masterAudioLevels() const;
    // [masterL, masterR, track0L, track0R, ...] in one call, peaks since the previous call.
    // The mixer meters poll this rather than one QVariantMap per strip per tick.
    Q_INVOKABLE QList<float> meterLevels(const QList<int> &trackIndexes) const;
    // Empty name clears the custom label, falling back to the type+position display
    // ("Video 1") again.
    Q_INVOKABLE bool renameTrack(int trackIndex, const QString &name);
    Q_INVOKABLE bool trackMuted(int trackIndex) const;
    Q_INVOKABLE bool trackHidden(int trackIndex) const;
    // A review track: shown and heard while editing, left out of every export.
    Q_INVOKABLE void setTrackExcludedFromExport(int trackIndex, bool excluded);
    Q_INVOKABLE bool trackExcludedFromExport(int trackIndex) const;
    // 0 = filmstrip only, 1 = filmstrip + waveform bar, 2 = waveform only (Track::ClipDisplay).
    Q_INVOKABLE void setTrackClipDisplay(int trackIndex, int mode);
    Q_INVOKABLE int trackClipDisplay(int trackIndex) const;
    Q_INVOKABLE void setTrackShowChannelWaveforms(int trackIndex, bool show);
    Q_INVOKABLE bool trackShowChannelWaveforms(int trackIndex) const;
    // Per-track row height multiplier (DAW-style lane resize). Clamped to
    // trackHeightScaleMin()..trackHeightScaleMax().
    Q_INVOKABLE void setTrackHeightScale(int trackIndex, double scale);
    Q_INVOKABLE double trackHeightScale(int trackIndex) const;
    Q_INVOKABLE void nudgeTrackHeightScale(int trackIndex, int steps);
    // The touch timeline has no per-lane resize handle and no room in the tool strip for a control
    // per lane, so its buttons move the whole stack. One tracksChanged for the sweep rather than
    // one per track — each emission relays the entire track list into QML.
    Q_INVOKABLE void nudgeAllTrackHeightScales(int steps);
    bool canGrowTrackHeights() const;
    bool canShrinkTrackHeights() const;
    // The row height the timeline should give a track, in pixels, including any nested
    // adjustment lanes drawn inside it. A lane returns 0: it has no row of its own, it is drawn
    // as a strip across the top of its parent's.
    //
    // This lives here rather than in QML because the rule stopped being a one-liner and was
    // duplicated verbatim in TimelinePanel, TrackHeaderColumn and AndroidTimeline — three copies
    // that had to agree or the headers would drift out of line with the rows.
    //
    // `metrics` carries Theme's row heights, so the numbers stay defined in one place there.
    // Named fields rather than positional arguments because eight interchangeable doubles are
    // silently mis-orderable.
    Q_INVOKABLE int trackRowHeight(int trackIndex, const TrackRowMetrics &metrics) const;

    // How many nested lanes a track is carrying, so the delegate knows how many strips to draw.
    // The nested lanes that take space.
    QList<int> visibleAdjustmentLanes(int trackIndex) const;
    Q_INVOKABLE int adjustmentLaneCount(int trackIndex) const;
    // Track indices of those lanes, topmost first.
    Q_INVOKABLE QList<int> adjustmentLanes(int trackIndex) const;
    // "videoEffects" | "audioEffects" | "mask", or "" for a lane with no clips.
    Q_INVOKABLE QString adjustmentLaneKind(int laneIndex) const;
    // Per lane under the parent, in order, with its clip spans. Feeds the collapsed coverage
    // ribbons.
    Q_INVOKABLE QList<AdjustmentLaneView> adjustmentLaneSpans(int parentIndex) const;
    // View-only, no undo entry. Collapsed lanes shrink to ribbons in trackRowHeight.
    Q_INVOKABLE void setTrackLanesCollapsed(int trackIndex, bool collapsed);

    Q_INVOKABLE double trackHeightScaleMin() const { return 0.6; }
    Q_INVOKABLE double trackHeightScaleMax() const { return 4.0; }
    Q_INVOKABLE void moveTrack(int fromIndex, int toIndex);
    Q_INVOKABLE void addTrack(const QString &type);
    // Same whitelist as addTrack; `index` is the project track index the new track takes.
    Q_INVOKABLE void insertTrack(const QString &type, int index);
    Q_INVOKABLE void removeTrack(int trackIndex);
    Q_INVOKABLE int removeEmptyTracks();
    Q_INVOKABLE bool hasEmptyTracks() const;
    Q_INVOKABLE void addBookmark(double seconds, const QString &label);
    Q_INVOKABLE void removeBookmark(int index);
    Q_INVOKABLE void updateBookmark(int index, double seconds, const QString &label);
    // Tints one flag. An empty or invalid colour puts it back on the theme's marker colour.
    Q_INVOKABLE void setBookmarkColor(int index, const QString &color);
    Q_INVOKABLE void goToBookmark(int index);
    // Seek to the next/previous bookmark by time (wraps). No-op when empty.
    Q_INVOKABLE void goToNextBookmark();
    Q_INVOKABLE void goToPreviousBookmark();
    // Seek to the next/previous cut point — any clip edge on any track, plus the two ends
    // of the timeline. Unlike the bookmark pair these clamp rather than wrap, so holding the
    // key walks to the first or last cut and stops there.
    Q_INVOKABLE void goToNextEdit();
    Q_INVOKABLE void goToPreviousEdit();
    // Whether a cut point or a bookmark lies between two times (either order), exclusive of the
    // start and inclusive of the end: a scrub that moved from one to the other passed it.
    Q_INVOKABLE bool crossesEditPoint(double fromSeconds, double toSeconds) const;
    // Add at the playhead, or remove the nearest bookmark when one already sits
    // within the snap threshold — same key for mark and unmark.
    Q_INVOKABLE void toggleBookmarkAtPlayhead();
    Q_INVOKABLE void removeBookmarkNearPlayhead();
    Q_INVOKABLE void markWorkAreaIn();
    Q_INVOKABLE void markWorkAreaOut();
    Q_INVOKABLE void goToWorkAreaIn();
    Q_INVOKABLE void goToWorkAreaOut();
    Q_INVOKABLE void clearWorkArea();
    // Ruler/body/handle drags preview locally, then commit both ends together on release so the
    // project receives one coherent undo step rather than two transient half-ranges.
    Q_INVOKABLE void setWorkArea(double inSeconds, double outSeconds);
    Q_INVOKABLE void toggleLoopWorkArea();
    Q_INVOKABLE void freezeFrameAtPlayhead();
    // Keyboard-action helpers; triggerAction is their entry point.
    void markWorkAreaToClip();
    void clearWorkAreaIn();
    void clearWorkAreaOut();
    void clearBookmarks();
    void rippleDeleteSelection();
    void selectAdjacentClip(bool next);
    // The project's own media folder (created if needed): files here are bundled on save.
    static QString projectMediaDir(const QString &projectId);
    Q_INVOKABLE void previewClipRange(int trackIndex, int clipIndex);
    Q_INVOKABLE void clearPreviewRange();
    Q_INVOKABLE ClipTimeRange clipTimelineRange(int track, int clip) const;
    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void cutSelection();
    Q_INVOKABLE void pasteAtPlayhead();
    Q_INVOKABLE bool canPasteClips() const { return !m_clipboard.isEmpty(); }
    Q_INVOKABLE void nudgeSelection(double deltaSeconds);
    Q_INVOKABLE bool selectionContains(int trackIndex, int clipIndex) const;
    Q_INVOKABLE bool selectionContainsTrack(int trackIndex) const;
    Q_INVOKABLE double selectionEarliestStartSeconds() const;
    // Premiere-style trim pointer. side: -1=start, 0=off, 1=end.
    // heightPx scales the cursor to the hovered clip/track height.
    // The timeline pointer is an application-wide override cursor, but many items have an
    // opinion about it. An empty kind clears. `owner` says who is asking: a clear from anyone but the current owner is
    // ignored, so a neighbouring clip's hover ending cannot drop the cursor of the clip actually
    // being trimmed.
    Q_INVOKABLE void setTimelineCursor(const QString &kind, int heightPx = 0, int owner = 0);
    Q_INVOKABLE int acquireTrimCursorToken() { return ++m_trimCursorTokenSeq; }
    Q_INVOKABLE QString shortcutFor(const QString &actionId) const;
    // Returns an empty string on success, or the label of the action already bound to
    // `keys` when the binding is refused. Qt resolves an ambiguous application
    // shortcut by firing *neither* action, so a silent double-binding would break
    // both with no indication anywhere.
    Q_INVOKABLE QString setShortcut(const QString &actionId, const QString &keys);
    // Drops every override and returns to the current preset.
    Q_INVOKABLE void resetShortcuts();
    // Canonical chord string for a key event (Ctrl+Shift+Left, …); see Keymap::chordFromKey.
    Q_INVOKABLE QString shortcutChord(int key, int modifiers) const;
    // The action bound to this arrow-key chord, or an empty string when the key is
    // not an arrow or nothing claims it. ApplicationShortcut matching for Left/Right
    // is unreliable on some Wayland compositors (Hyprland / Omarchy), and would also
    // steal the keys from text fields, so the editor resolves those chords itself
    // after the focused item. Main.qml dispatches the result through the same
    // function the Shortcut items use — a few ids are QML state with no
    // triggerAction branch, and calling triggerAction directly would do nothing.
    Q_INVOKABLE QString actionForArrowChord(int key, int modifiers) const;
    Q_INVOKABLE void triggerAction(const QString &actionId);
    // Per-tab favorites in the assets panel (effects, sounds, shapes, stickers, transitions, templates).
    Q_INVOKABLE bool isAssetFavorite(const QString &tabId, const QString &itemId) const;
    Q_INVOKABLE void toggleAssetFavorite(const QString &tabId, const QString &itemId);
    Q_INVOKABLE void togglePlayback();
    // Bracket a scrub gesture (a dragged playhead, or the phone timeline being scrolled under
    // its fixed playhead). In between, the preview shows approximate frames and inspectors
    // follow the playhead at a reduced rate; the exact frame is drawn at the end.
    Q_INVOKABLE void beginScrub();
    Q_INVOKABLE void endScrub();
    bool scrubbing() const { return m_scrubbing; }
    // Frame-accurate transport. Stepping quantizes to the project's frame grid first: the playhead
    // can sit between frames after a scrub, and adding a frame duration to that would carry the
    // off-grid offset forever.
    Q_INVOKABLE void stepFrames(int frames);
    Q_INVOKABLE void jumpSeconds(double seconds);
    // The transport's jump buttons pick their amount from the modifiers held at click time, and
    // AbstractButton::clicked carries none.
    Q_INVOKABLE int keyboardModifiers() const;
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    // Steps through undo()/redo() so each step does what the toolbar button would.
    Q_INVOKABLE void setUndoIndex(int index);
    // `excludeClipId` keeps a clip from snapping to its own edges while it is being dragged —
    // the model still has it at its old position, so those two targets sit right under the
    // pointer at the start of every move.
    Q_INVOKABLE double snapTime(double seconds, const QString &excludeClipId = {}) const;
    // Scrubbing updates m_playheadUs live, so snapping a playhead must omit that moving value as
    // a target while retaining clip edges, bookmarks, beats, and work-area endpoints.
    Q_INVOKABLE double snapPlayheadTime(double seconds) const;
    // Snapping pulls within a fixed on-screen distance, so the timeline reports its zoom here.
    Q_INVOKABLE void setSnapRadius(double pixels, double pxPerSecond);
    Q_INVOKABLE QList<double> waveformPeaks(const QString &path) const;
    // Whole-file peaks sliced to a source window, for a dialog whose x axis is a clip's trimmed
    // range rather than the whole file. Shares the dense cache and the waveformReady signal with
    // waveformPeaks() — unlike waveformPeaksRange(), which is block-backed for the timeline.
    Q_INVOKABLE QList<double> waveformPeaksForSourceRange(const QString &path, double startSeconds,
                                                          double durSeconds) const;
    // Peaks for just the source window [startSeconds, startSeconds + durSeconds), reduced to
    // `buckets` values, so a clip only ever asks for as many peaks as it has visible pixels.
    Q_INVOKABLE QList<double> waveformPeaksRange(const QString &path, double startSeconds,
                                                 double durSeconds, int buckets,
                                                 int audioStreamIndex = 0) const;
    // Every channel of the stream over the same window, for stacked per-channel lanes.
    // Channel-major and flat — peaks[c * buckets + b] — so one array crosses into QML rather
    // than one per channel, and the paint loop indexes it without unpacking.
    // channels == 0 means nothing has decoded for this stream yet, not mono: until a block
    // lands the caller keeps drawing the merged lane.
    Q_INVOKABLE drift::WaveformChannelPeaks waveformChannelPeaksRange(const QString &path, double startSeconds,
                                                      double durSeconds, int buckets,
                                                      int audioStreamIndex = 0) const;
    // Channels the decoder found for a source, 0 until a block has landed. Answered from the
    // block cache — never probes the file, so it is safe from a binding or a menu.
    Q_INVOKABLE int waveformChannelCount(const QString &path, int audioStreamIndex = 0) const;
    // Widest channel count over a track's clips, for sizing the row when the lanes turn on.
    Q_INVOKABLE int trackMaxChannelCount(int trackIndex) const;
    Q_INVOKABLE QList<double> subtitleWaveformPeaks(double startSeconds, double durSeconds,
                                                    int sampleCount = 240) const;
    // subtitleWaveformPeaks reduced to one max-peak per drawn column, so QML only draws.
    Q_INVOKABLE QList<float> subtitleWaveformColumns(double startSeconds, double durSeconds,
                                                     int sampleCount, int columns) const;
    // Shows the beat grid of the timeline in `beatAnalysis`. The grid comes from the file of the beat
    // source clip (see beatSourceClip), analysed once off the GUI thread and kept in the project;
    // an edit that moves or trims the clips re-maps it without analysing again. With no such clip it
    // falls back to rendering the mix over [startSeconds, +durSeconds), which is not saved.
    // Explicitly triggered from the keyframe strip, never off a mere selection change.
    Q_INVOKABLE void analyzeBeats(double startSeconds, double durSeconds);
    // Stops a running analysis; the job is cancelled and nothing is stored.
    Q_INVOKABLE void cancelBeatAnalysis();
    // Hides the beat grid and layers. The stored rhythm maps and corrections stay in the project.
    Q_INVOKABLE void clearBeatAnalysis();
    BeatAnalysisView beatAnalysis() const { return m_beatAnalysis; }
    bool beatAnalysisRunning() const { return m_beatAnalysisRunning; }
    bool beatGridVisible() const { return m_beatGridVisible; }
    void setBeatGridVisible(bool visible);
    bool onsetsVisible() const { return m_onsetsVisible; }
    void setOnsetsVisible(bool visible);
    // Drops every cache that exists only to make the next composite faster — decoder workers,
    // still images, rasterised text, uploaded textures and the FBO pool. All of it is rebuilt on
    // demand, and a backgrounded app that hangs on to it is the one the OS picks to kill first.
    // Only for the leaving-foreground handler: calling it while active throws away exactly what
    // the current composite is about to reuse.
    Q_INVOKABLE void releaseTransientCaches();
    Q_INVOKABLE QList<drift::ExportPreset> exportPresets() const; // legacy scale ids/labels
    Q_INVOKABLE QList<drift::ExportScaleOption> exportScaleOptions() const;
    // Frame rate choices; the "project" entry is labelled with the current project fps.
    Q_INVOKABLE QList<drift::ExportFrameRateOption> exportFrameRateOptions() const;
    Q_INVOKABLE QList<drift::ExportVideoCodec> exportVideoCodecs() const;
    Q_INVOKABLE QList<drift::ExportAudioCodec> exportAudioCodecs() const;
    Q_INVOKABLE bool exportGifAvailable() const;
    Q_INVOKABLE drift::ExportOptions exportDefaultSettings() const;
    // {bytes, approximate} forecast for the dialog's current settings. bytes is 0 when there is
    // nothing to forecast, e.g. GIF.
    Q_INVOKABLE drift::ExportSizeForecast estimateExportSize(const drift::ExportOptions &settings) const;
    // Last dialog choices (scale + encode). Only meaningful once hasLastExportSettings() is true,
    // i.e. the user has exported once; before that it is the defaults.
    Q_INVOKABLE bool hasLastExportSettings() const;
    Q_INVOKABLE drift::ExportOptions lastExportSettings() const;
    // Directory of the last successful save-picker choice; empty if never set or gone.
    Q_INVOKABLE QString lastExportFolder() const;
    Q_INVOKABLE QString exportPreferredContainer(const QString &videoCodecId,
                                                const QString &audioCodecId) const;
    Q_INVOKABLE QString exportPreferredAudioOnlyContainer(const QString &audioCodecId) const;
    Q_INVOKABLE QStringList exportSaveFilters(const QString &container, bool audioOnly = false) const;
    Q_INVOKABLE QString exportDefaultSuffix(const QString &container, bool audioOnly = false) const;
    Q_INVOKABLE void exportProject(const QUrl &outputUrl);
    Q_INVOKABLE void exportCurrentFrame(const QUrl &outputUrl);
    Q_INVOKABLE void copyCurrentFrame();
    // `bakes`: "" keeps exportWithSettings' default ("all"); else "all" | "fresh" | "none".
    Q_INVOKABLE void exportWithPreset(const QUrl &outputUrl, const QString &presetId, const QString &bakes = QString());
    // Main-timeline spans where a review track (excludeFromExport) shows, directly or inside a
    // composite clip, padded by transitions: an export must not reuse a bake there.
    QList<QPair<drift::TimeUs, drift::TimeUs>> exportReviewSpans() const;
    // `rememberChoice` is what keeps an agent export out of the export dialog's memory: the GUI
    // stores what the user picked, an MCP export keeps its own (see McpController::rememberExportSettings), and
    // neither reaches into the other's.
    Q_INVOKABLE void exportWithSettings(const QUrl &outputUrl, const drift::ExportOptions &settings,
                                        bool rememberChoice = true);
    // The export would miss 3D scenes whose code has not been allowed to run here; it is refused then.
    Q_INVOKABLE bool exportNeedsSceneCode(const drift::ExportOptions &settings) const;
    Q_INVOKABLE void cancelExport();
    // The main timeline as an export renders it (review tracks hidden and muted): what the render
    // queue stores so a job outlives later edits.
    drift::Project exportSnapshot() const;
    // Copies the finished export into the shared media collection and hands it to the system share
    // sheet. Deferred to this point rather than done as part of the export because it is a second
    // full copy of the video, and most exports are never shared. Android only; false/no-op elsewhere.
    Q_INVOKABLE void shareLastExport();
    // Same publish-to-gallery step as shareLastExport, handed to a player instead of a share
    // sheet. Shares the m_sharingExport guard, so the two cannot run the copy twice at once.
    Q_INVOKABLE void playLastExport();
    Q_INVOKABLE void removeExport(const QString &uri);
    // shareLastExport / playLastExport for any export-history entry (uri from exportHistory).
    Q_INVOKABLE void shareFile(const QString &uri);
    Q_INVOKABLE void viewFile(const QString &uri);
    Q_INVOKABLE void revealExport(const QUrl &url);
    // Copies a file into the shared media collection (Movies/Music/Pictures under "Drift") so it
    // outlives the app's own storage. Marketplace downloads land in AppDataLocation, which is gone
    // on uninstall or a "clear data" and invisible to every file manager — for something the user
    // spent quota on, that is a file they can lose without ever having seen it.
    //
    // Asynchronous: this is a second full copy of the media, and doing it inline is an ANR on
    // anything long. Reports through savedToGallery. Android only; a no-op elsewhere, where the
    // download already went somewhere the user picked.
    Q_INVOKABLE void saveToGallery(const QString &filePath, const QString &displayName);
    Q_INVOKABLE QUrl fileUrl(const QString &path) const;
    Q_INVOKABLE QString imageUrl(const QString &path) const;
    // Same as imageUrl but requests a single frame of a filmstrip strip (see DriftImageProvider).
    Q_INVOKABLE QString filmstripFrameUrl(const QString &path, int frame, int count) const;
    // Sharp on-demand frame for one filmstrip tile — see FilmstripTileCache. Empty until the
    // decode lands, at which point filmstripTileReady() fires for that source.
    Q_INVOKABLE QString filmstripTileUrl(const QString &path, int level, double index,
                                         int rotationCorrection = 0) const;

signals:
    void compositeNameRequested();
    void solid3dFallbackChanged(const QString &clipId);
    // A scene-light or shadow warning of the renderer appeared, changed or went (see lightWarnings).
    void lightWarningsChanged();
    void environmentFilesChanged();
    void userTextAnimationPresetsChanged();
    void easingPresetsChanged();

    // A text clip was added with no text; the preview should open its inline
    // editor so the user can type straight onto the canvas.
    void inlineTextEditRequested(int trackIndex, int clipIndex);
    void inlineTextEditingChanged();
    // The inline editor's text was laid out again: caret and selection geometry moved.
    void inlineEditGeometryChanged();
    void externalProjectOpenRequested(const QUrl &url);
    void tracksChanged();
    // A drag wrote these properties in place without announcing tracksChanged; the full refresh
    // follows on commit. Keys are the propertyValueAt names ("x", "fx.2.light1_x"); one ending
    // in ".*" covers every key under that prefix.
    void clipPropertiesPreviewed(int trackIndex, int clipIndex, const QStringList &keys);
    void previewDragActiveChanged();
    void playheadSecondsChanged();
    // Only for explicit jumps (go to start/end): the timeline scrolls to these, but not to every seek.
    void playheadJumped();
    void inspectorPlayheadChanged();
    void playingChanged();
    void scrubbingChanged();
    void audioOutputDevicesChanged();
    void audioOutputDeviceIdChanged();
    void audioRecordingStateChanged();
    void audioRecordingPausedChanged();
    void audioRecordGainChanged();
    void audioRecordLevelChanged();
    void audioRecordSecondsChanged();
    void audioRecordLivePeaksChanged();
    void availableMicrophonesChanged();
    void currentMicrophoneChanged();
    void snapEnabledChanged();
    void rippleEnabledChanged();
    void allowClipOverlapChanged();
    void mediaGridModeChanged();
    void mediaViewModeChanged();
    void recordKeyframesChanged();
    void positionLinkedChanged();
    void sizeLinkedChanged();
    void masterVolumeChanged();
    void masterMutedChanged();
    // Carries the finished sweeps: the reference clip, then the timeline clip if there is one.
    void playbackBenchmarkFinished(const QList<drift::BenchmarkResult> &results);
    void playbackBenchmarkRunningChanged();
    void keyframeGraphVisibilityChanged();
    void subtitleEditingChanged();
    void selectedSubtitleCueChanged();
    void undoStackChanged();
    void undoHistoryChanged();
    void exportInProgressChanged();
    void imageExportInProgressChanged();
    void exportProgressChanged();
    void canShareExportChanged();
    void exportHistoryChanged();
    // `location` is a human-readable folder ("Movies/Drift"), empty when ok is false.
    void savedToGallery(const QString &displayName, bool ok, const QString &location,
                        const QString &error);
    void subtitleGeneratingChanged();
    void subtitleGenProgressChanged();
    void subtitleGenStatusChanged();
    void subtitleGenerationFinished(bool ok, const QString &message);
    void reverseRenderingChanged();
    void reverseRenderProgressChanged();
    void reverseRenderStatusChanged();
    void reverseRenderFinished(bool ok, const QString &message);
    void loudnessBusyChanged();
    void loudnessProgressChanged();
    void loudnessFinished(const drift::LoudnessOutcome &result);
    void reverseConfirmRequested(int trackIndex, int clipIndex, double seconds);
    void multicamChanged();
    void multicamFramesChanged();
    // Raised by the "multicam" shortcut/action. QML owns the window, as with the file actions.
    void openMulticamWindowRequested();
    void selectionChanged();
    void editCapabilitiesChanged();
    void sequenceTabsChanged();
    void selectedClipDataChanged();
    void selectedClipRotationAtPlayheadChanged();
    void selectedClipSpatialChanged();
    void selectedTransitionDataChanged();
    void bookmarksChanged();
    void bookmarkNameEditRequested(int index);
    void workAreaChanged();
    void loopWorkAreaEnabledChanged();
    void lastMessageChanged();
    void draggingAssetIndexChanged();
    void exportFinished(bool success);
    void imageExportFinished(bool success);
    void projectMutated();
    void waveformReady(const QString &path);
    // A block of the timeline waveform landed. Separate from waveformReady so the dialogs,
    // which want the whole file, don't re-fetch (and blank) on every block.
    void waveformRangeReady(const QString &path);
    void filmstripTileReady(const QString &path);
    void subtitleWaveformReady(double startSeconds, double durSeconds, int sampleCount);
    void beatAnalysisChanged();
    void guidesChanged();
    void shortcutsChanged();
    void assetFavoritesChanged();
    void userTextPresetsChanged();
    void titleTemplatesChanged();
    void userFontsChanged();
    void userEffectPresetsChanged();
    void facePropsChanged();
    void stickersChanged();
    void userShapesChanged();
    void projectLayoutChosenChanged();
    // The document has been swapped wholesale (New Project, or opening another one). The
    // auxiliary windows edit one clip each, so they have nothing left to act on and close.
    void projectReset();
    void openPasteAttributesRequested();

protected:
    // Every path that changes the timeline model goes through this instead of a bare
    // `emit tracksChanged()`. The cache has to be dropped *before* the signal goes out: whether
    // a slot connected in the constructor runs ahead of QML's binding re-evaluation is not a
    // guarantee worth depending on, and getting it wrong would serve QML one stale rebuild per
    // emission — intermittent, and indistinguishable from a model bug.
    // The trim math, factored out so the live preview and the commit cannot drift apart: both
    // call this, one discards the result and one writes it back. `clip` is the clip as it would
    // be after the trim; `changed` is false when the edge had nowhere to go.
    struct TrimComputation {
        bool ok = false;
        bool changed = false;
        int outcome = 0;
        drift::Clip clip;
        // With ripple on, everything at or after rippleFrom on the clip's tracks moves by
        // rippleDelta when the trim is applied.
        drift::TimeUs rippleFrom = 0;
        drift::TimeUs rippleDelta = 0;
    };
    // What a slip would do, without doing it. slipClip and previewSlipClip both run it.
    struct SlipComputation
    {
        bool ok = false;
        QString error;     // untranslated, as SlipResult::error (MCP text)
        QString errorCode; // "not_found" | "bad_args"
        QString reason;    // "not_found" | "no_media" | "locked": for UI messages
        drift::TimeUs appliedUs = 0;
        int limit = 0;     // -1 stopped at the media's start, +1 at its end
        drift::Clip clip;  // the clip as it would be after the slip
        QList<drift::ClipRef> partners; // strict media partners that slip with it
        bool partnersFollow = true;     // false when a linked partner stays put (loose or non-media)
    };
    SlipComputation computeSlip(int trackIndex, int clipIndex, drift::TimeUs deltaUs) const;
    TrimComputation computeTrimLeft(int trackIndex, int clipIndex, double newStart, bool snap = true) const;
    TrimComputation computeTrimRight(int trackIndex, int clipIndex, double newEnd, bool snap = true) const;
    int applyTrim(int trackIndex, int clipIndex, const TrimComputation &computed, int side);
    TrimPreview trimPreviewFor(int trackIndex, int clipIndex, const TrimComputation &computed) const;

    void notifyTracksChanged();

    // Refills the per-track clip models from the project. Called by notifyTracksChanged() before
    // the signal goes out, so a binding that wakes on tracksChanged already sees the new rows.
    void syncClipModels();
    TimelineClipsModel::Decorations trackDecorations(const drift::Track &track,
                                                     const QList<int> &laneIndexes) const;
    TimelineClipsModel::Row clipRow(const drift::Clip &clip, const drift::Clip *videoEffectHost,
                                    const drift::Clip *audioEffectHost) const;
    // Holds tracksChanged for the length of an operation that touches the project several times.
    // The caches are still dropped immediately, so anything reading tracks() inside the batch
    // sees fresh data -- only the notification waits, and only one goes out.
    void beginTracksBatch() { ++m_tracksBatchDepth; }
    void endTracksBatch();
    int m_tracksBatchDepth = 0;
    bool m_tracksBatchPending = false;
    // Same rule as notifyTracksChanged(): bump the revision before the signal goes out, so no
    // reader can observe the old value on the new selection.
    void notifySelectionChanged();
    // Stabilization progress/state (stabilizing, stabilizeProgress, stabilizeStatus) changes
    // outside the undo-tracked edit path — see its call sites — so it never reaches
    // notifyTracksChanged(). Use this instead of a bare emit selectedClipDataChanged() wherever
    // that state changes. No-ops unless clipId is the clip currently selected: the signal only
    // describes that one clip, so a background stabilization on some other clip must not
    // re-notify a selection it has nothing to do with.
    void notifyStabilizeStateChanged(const QString &clipId);

    // Records the edit for undo. The timeline and selection refresh is left to finishEdit; an
    // edit that does not call it calls settleUndoRefresh() instead.
    // numberLabels: false for a push that only bundles edits which numbered themselves (a batch).
    void pushProjectEdit(const drift::Project &before, const QString &text, bool numberLabels = true);
    void settleUndoRefresh();

    // Lifts one effect, one audio effect, or the whole stack off a clip. Every copy and
    // save-as-preset entry point funnels through this, so all of them produce one payload shape.
    drift::EffectStackPreset effectStackFor(int trackIndex, int clipIndex, int effectIndex,
                                            int audioEffectIndex) const;
    // Rescales, rebuilds against the catalog, then appends. Shared by paste and preset-apply.
    void applyEffectStack(int trackIndex, int clipIndex, const drift::EffectStackPreset &stack,
                          const QString &undoLabel);
    void copyEffectStack(const drift::EffectStackPreset &stack, const QString &message);
    QString saveEffectStack(const drift::EffectStackPreset &stack, const QString &label);
    static drift::EffectStackPreset effectStackOnClipboard();
    void finishEdit(const QString &message);
    // Keeps the keyframe strip's index-addressed hidden series in sync after an effect is removed.
    void dropKeyframeGraphPropertiesForEffect(int removedIndex, bool audio = false);
    // Drop every hidden-graph entry of a whole stack ("fx.*" and/or "afx.*"), for edits that remove
    // all of a stack's effects at once.
    void dropKeyframeGraphEffectProperties(bool video, bool audio);
    // Same idea after a reorder: fx.N.* indices move with the effect.
    void remapKeyframeGraphPropertiesForEffectMove(int fromIndex, int toIndex, bool audio = false);
    // Publishes a whole-mix beat analysis (no beat source clip) into m_beatAnalysis / m_beatSnapTargets.
    void applyBeatAnalysis(const drift::RhythmMap &analysis, double startSeconds, double durSeconds,
                           const QByteArray &fingerprint);
    // Shows `timeline` (already in timeline seconds) as the beat grid and rebuilds the snap targets.
    void publishBeatView(const drift::RhythmMap &timeline, double rangeStart, double rangeDuration);
    // Re-derives the beat grid from the stored maps after an edit, an undo or a new analysis. A grid
    // that is not showing stays hidden; one whose source is gone is cleared.
    void refreshBeatView(bool show = false);
    // Runs the decode and analysis of `path` as a job; `done` gets {} or {error, message} on the GUI
    // thread. Calls it at once when a current map is already stored. The Beat This! and stem
    // separation addons are used when installed, unless `dspOnly`; a stored Beat This! map is then
    // not current.
    void startRhythmAnalysis(const QString &path, bool force, bool dspOnly,
                             std::function<void(const QVariantMap &)> done);
    // Puts a finished detection into the project, keeping the corrections when the file is the same.
    void storeRhythm(const drift::SourceRhythm &detected);
    // Re-installs the last detection of `path` after an undo took it out of the project.
    bool adoptCachedRhythm(const QString &path);
    // Applies an effect template that was waiting for the beat grid.
    void resumePendingEffectTemplate();
    void loadAssetFavorites();
    void saveAssetFavorites(const QString &tabId);
    void applyEffectTemplateInternal(int trackIndex, int clipIndex, const EffectTemplateEntry &entry,
                                   const QString &mattePath = {},
                                   drift::TimeUs matteSrcOffsetUs = 0);
    bool resolveTemplateApplyTarget(int *trackIndex, int *clipIndex) const;
    bool beatAnalysisReadyForClip(const drift::Clip &clip, const QString &sync) const;
    // Digest of everything the AudioMixer reads; a change means detected beats are stale.
    QByteArray audioLayoutFingerprint() const;
    // Single key lookup for the tangent editors; null when nothing sits at `atSeconds`.
    drift::Keyframe<double> *keyframeAt(int trackIndex, int clipIndex, const QString &prop,
                                        double atSeconds);
    static void applyTangents(drift::Keyframe<double> &key, double inDx, double inDy, double outDx,
                              double outDy, bool corner);
    void syncLinkedTangents(int trackIndex, int clipIndex, const QString &prop, double atSeconds,
                            double inDx, double inDy, double outDx, double outDy, bool corner);
    bool shapeKeyframeSegments(int trackIndex, int clipIndex, const QString &prop, double atSeconds,
                               const drift::EasingSpec &spec, bool allSegments);
    // Recollects m_beatSnapTargets from whichever layers are currently visible.
    void rebuildBeatSnapTargets();
    // Beat onsets plus project bookmarks — anything clips should magnet to when snap is on.
    QList<drift::TimeUs> extraSnapTargets() const;
    // Same list, rebuilt only when the beat grid, bookmarks or the work area move. It has no
    // clip dependency, so an edit to the timeline does not invalidate it.
    const QList<drift::TimeUs> &extraSnapTargetsCached() const;
    void invalidateExtraSnapTargets() { m_extraSnapTargetsValid = false; }
    void updateFrameCacheSuspension();
    // Snaps against the vector pinned for the current trim gesture, falling back to a one-shot
    // build when called outside one.
    drift::TimeUs snapTimeForGesture(drift::TimeUs rawUs) const;
    // Decodes one frame per angle at the playhead and publishes them to MulticamImageStore.
    // Coalesces: a refresh requested while one is in flight is dropped, not queued.
    void refreshMulticamTiles();
    // Drops in-flight tile decodes. The worker captures `this`, so teardown has to wait
    // for it before AppController members disappear.
    void waitForMulticamRefresh();
    // Playhead rounded to the project's frame grid — a switch must land on a frame boundary,
    // the same rule stepFrames() follows.
    drift::TimeUs multicamSwitchTimeUs() const;
    bool startMulticamPunching(const QList<QPair<int, int>> &videoClips);
    void rebuildMulticamStaged();
    void applyMulticamSlicesToProject(drift::Project &project, bool combined);
    struct SubtitleSource
    {
        QString path;
        drift::TimeUs srcIn = 0;
        drift::TimeUs srcOut = 0;
        drift::TimeUs timelineStart = 0;
        drift::TimeUs timelineDuration = 0;
        double speed = 1.0;
        bool reverse = false;
        QString assetId;
    };
    static SubtitleSource subtitleSourceFromClip(const drift::Clip &clip);
    // Captions straight from stored transcripts, when every source has a current one. Empty
    // when any source would need transcribing.
    std::optional<QList<drift::SubtitleCue>> cuesFromStoredTranscripts(const QList<SubtitleSource> &sources,
                                                                       drift::TimeUs rangeStart,
                                                                       int maxWordsPerCue) const;
    void commitSubtitleCues(int trackIndex, int clipIndex, QList<drift::SubtitleCue> cues,
                            const QString &undoText);
    bool generateSubtitlesForSources(QList<SubtitleSource> sources, const QString &language,
                                     int maxWordsPerCue);
    bool m_generateEmphasis = false;
    bool m_generateEmoji = false;
    void finalizeGeneratedSubtitles(drift::TimeUs timelineStart, drift::TimeUs timelineDuration,
                                    const QList<drift::SubtitleCue> &cues);
    // Defaulted severity so the existing call sites, which report ordinary status,
    // stay unchanged; pass "error"/"warning" explicitly where a failure is reported.
    Q_INVOKABLE void setLastMessage(const QString &message,
                                    const QString &severity = QStringLiteral("info"));
    drift::TimeUs playheadUs() const { return m_playheadUs; }
    void setPlayheadUs(drift::TimeUs us);

    // Stickers and emoji are both a PNG dropped on an image track at the playhead.
    void addImageOverlayClip(const QString &path, const QString &name, const QString &emoji,
                             double atSeconds, const QString &undoText,
                             int requestedTrack = -1);

    // The inspector's and the MCP tools' view of a clip: every field, including the sub-maps
    // only an open inspector reads. The timeline strip does NOT come through here — it reads
    // clipRow() through TimelineClipsModel, which is what keeps an edit from rebuilding a
    // textStyle map for every clip in the project.
    //
    // `effectHost` supplies the stack to report for a media clip, whose effects now live on the
    // adjustment linked to it. Passing it in rather than looking it up keeps a whole-project
    // rebuild linear — resolving per clip would make it quadratic.
    // `faceSource` runs the other way: face landmarks are baked onto the media clip, but the
    // effects inspector now only ever sees the adjustment, so a linked adjustment reports the
    // clip it is pinned to. Null means "this clip's own", which is right for a media clip and for
    // an unlinked adjustment (which has no source to scan).
    ClipView clipToView(const drift::Clip &clip, const drift::Clip *videoEffectHost = nullptr,
                        const drift::Clip *audioEffectHost = nullptr,
                        const drift::Clip *maskHost = nullptr,
                        const drift::Clip *faceSource = nullptr) const;

    // The media clip behind (trackIndex, clipIndex): a linked adjustment resolves to the clip it
    // is pinned to, anything else to itself. The per-clip bake jobs — face tracking today — are
    // reached through the adjustment that needs them, so they have to find their way back.
    drift::ClipRef sourceClipRef(int trackIndex, int clipIndex) const;

    // The clip whose `effects` / `audioEffects` list holds the stack for (trackIndex, clipIndex).
    // An adjustment hosts its own; a media clip's lives on the adjustment linked to it in one of
    // its track's lanes. `create` mints that lane and adjustment on demand, which is what lets
    // addEffect() keep taking a plain (trackIndex, clipIndex). Returns {-1,-1} when there is no
    // host and none was created. Creating INSERTS A TRACK, so indices captured earlier go stale.
    drift::ClipRef effectHostRef(int trackIndex, int clipIndex, drift::AdjustmentKind kind,
                                 bool create);
    const drift::Clip *effectHostClip(int trackIndex, int clipIndex,
                                      drift::AdjustmentKind kind) const;
    // Swaps the clip's style-provided video effects for `effects`, leaving the user's own alone.
    // Part of the caller's edit: the caller snapshots before and commits after. Returns the ids
    // that are not installed; those are kept on the stack, like any missing effect.
    QStringList replaceStyleEffects(const QString &clipId, const QList<drift::TextPresetEffect> &effects);
    void warnMissingStyleEffects(QStringList missing);
    drift::ClipRef createLinkedAdjustment(int trackIndex, int clipIndex, drift::AdjustmentKind kind);
    int ensureAdjustmentLaneFor(int parentTrackIndex, drift::AdjustmentKind kind,
                                drift::TimeUs startUs, drift::TimeUs durationUs);

    // Rewrites (trackIndex, clipIndex) to the clip a property's keyframes actually live on:
    // transform props stay put, "fx.<i>.<param>" follows the effects to the linked adjustment.
    // A no-op when there is no such adjustment, so callers fail exactly as they did before.
    void redirectToKeyframeHost(int *trackIndex, int *clipIndex, const QString &prop) const;
    // Adds each delta to the keys of the animated props it names, reading them from `source` (the
    // clip set before the gesture). Returns the props it offset. Each prop is redirected on its own
    // because fx./mask. props can live on a different clip than the rest.
    QStringList offsetClipKeys(drift::Project &project, const drift::Project &source, int trackIndex,
                               int clipIndex, const QVariantMap &deltas);

    // In-place form of effectHostRef for the effect invokables, which all take a plain
    // (trackIndex, clipIndex) from QML and MCP. False when the clip has no stack of that kind
    // and none was created, in which case the caller should do nothing — the same outcome an
    // out-of-range effectIndex has always produced.
    bool redirectToEffectHost(int *trackIndex, int *clipIndex, drift::AdjustmentKind kind,
                              bool create);

    // Mirrors every pinned adjustment's span onto the clip it is linked to, and unlinks the ones
    // whose clip is gone. Runs in finishEdit so moves, trims, splits and deletes all keep links
    // true without every call site having to remember.
    void syncLinkedAdjustments(drift::Project &project) const;
    // The track's name, else its default label ("Video 2") translated, as the timeline shows it.
    QString localizedTrackLabel(const drift::Track &track) const;

    // Write a mask for (trackIndex, clipIndex), whether that names a mask adjustment (the mask is
    // its payload) or a media clip (the mask is pinned to it through a lane). MAY INSERT TRACKS.
    void writeClipMask(int trackIndex, int clipIndex, const drift::Mask &mask);
    // A ready-to-use mask for a maskCatalog() id, Freeform already seeded with the quad its rect
    // implies. An unknown id yields a mask with shape None, which contributes nothing.
    drift::Mask maskFromCatalogId(const QString &shape) const;
    // Select the clip with this id. Pinning a mask inserts a lane and normalization reorders, so
    // an index captured before the edit is stale by the time there is something to select.
    void selectClipById(const QString &clipId);
    // An adjustment clip carrying `effectId` (empty for none), not yet placed on any track.
    drift::Clip buildAdjustmentClip(const QString &effectId, drift::TimeUs start, drift::TimeUs durUs) const;
    // Re-establishes the two structural invariants the adjustment model rests on: no stack sits
    // on a media clip, and every lane is adjacent to and directly above its parent. Both passes
    // can insert or reorder tracks, so the selection is carried across by id. Idempotent and
    // cheap when nothing is out of place, which is why it can run on every edit.

    void normalizeProjectStructure(const drift::Project *before = nullptr);
    // What the transform layers over `trackIndex` do at the playhead; identity when none.
    drift::TransformParent transformParentFor(int trackIndex) const;
    // Keeps open tabs pointing at sequences that exist, and the active one among them.
    void reconcileSequenceTabs();
    // A composite asset's duration follows its sequence's content.
    void syncCompositeAssetDurations();
    // Drops sequences no composite bin item refers to any more, leaving their tab if open.
    void pruneOrphanSequences();
    // Puts the bin rows, tabs and tracks back after pushProjectEdit refused a removal for a lock.
    void resyncAfterLockRefusal(const QString &message);
    QSet<QString> clipIdsWithPartners(const QList<QPair<int, int>> &pairs) const;
    // Returns the new sequence's id.
    QString moveClipsToNewSequence(const QSet<QString> &ids, drift::TimeUs startUs);
    bool compositeAssetPlaceable(const drift::AssetView &asset) const;
    void finishFlatten(const QString &clipId, const QString &sequenceId, const QString &path,
                       const QString &name, drift::TimeUs srcInUs, drift::TimeUs durationUs);

    // Keeps each lane adjacent to and directly above its parent, and demotes lanes whose parent
    // is no longer able to hold them.
    void normalizeAdjustmentLanes(drift::Project &project) const;
    void clampStoredTransitionDurations(drift::Project &project) const;

    // Selection survives a track-list reshuffle by id rather than index arithmetic: a move now
    // drags a track's lanes with it, so the destination index no longer says where things landed.
    QString trackIdAt(int trackIndex) const;
    QList<QPair<QString, int>> captureSelectionByTrackId() const;
    bool applyMoveClipToTrack(const drift::Project &before, int trackIndex, int clipIndex,
                              int newTrackIndex, double newStart);
    void restoreSelectionByTrackId(const QList<QPair<QString, int>> &captured);
    void captureSelectionClipIds();
    void restoreSelectionClipIds();
    int assetIndexForClip(const drift::Clip &clip) const;
    drift::TimeUs clipDurationForAssetIndex(int assetIndex) const;
    // The absolute orientation (0/90/180/270) a video clip's frames come out at: its file's own
    // tag plus its rotationCorrection. setClipOrientationTo stores the correction that lands on
    // `degrees`.
    int clipOrientation(const drift::Clip &clip) const;
    void setClipOrientationTo(drift::Clip &clip, int degrees);
    drift::TimeUs sourceDurationForClip(const drift::Clip &clip) const;
    void startReverseRender(const QString &sourcePath, drift::TimeUs coverInUs,
                            drift::TimeUs coverOutUs);
    // Cached dense peaks for `path`, or nullptr while the off-thread decode is still running
    // (waveformReady is emitted when it lands).
    const MediaWaveform::Dense *densePeaksFor(const QString &path) const;
    // `path` now holds different content than every path-keyed cache remembers: open decoders,
    // waveform peaks, filmstrip tiles and, `beforeReprobe`, the bin thumbnails, preview proxies
    // and parsed vector documents too. Called before the re-probe, so it regenerates from the
    // new file, and again once its result is applied (beforeReprobe false), for a decoder that
    // was mid-read the first time and so could not be released.
    void forgetChangedMediaSource(const QString &path, bool beforeReprobe);
    struct SegmentReplaceResult
    {
        QStringList ids;
        drift::TimeUs deltaUs = 0;
    };
    // Replaces the clip at (trackIndex, clipIndex) and each linked partner with the segments
    // `build` makes from it, keeping ids, links, transitions and pinned effects attached, then
    // ripples every track in the group. No undo step: the caller snapshots and pushes one.
    [[nodiscard]] Expected<> replaceClipGroupWithSegments(
        int trackIndex, int clipIndex, const std::function<QList<drift::Clip>(const drift::Clip &)> &build,
        bool ripple, SegmentReplaceResult *out);
    void trimClipGroupAt(int trackIndex, int clipIndex, drift::TimeUs atUs, bool dropLeft);
    // Null splits every clip under the playhead.
    void splitClipsAtPlayhead(const QSet<QString> *onlyClipIds);
    void autoCrossfadeNewOverlaps(const drift::Project &before);
    // Without `ripple` the project's ripple setting applies, as for the UI's Delete. With it (agent
    // ops), true closes the cleared ranges with closeRippleRanges, linked tracks once, and refuses
    // (restoring the project, returning false with `error`) when a clip blocks a range or a track
    // it would move is locked.
    [[nodiscard]] Expected<> deleteSelection(bool withPinnedAdjustments, std::optional<bool> ripple = std::nullopt);
    void applyRippleShift(drift::Track &track, int fromClipIndex, drift::TimeUs delta);
    void restoreFilmstripsAfterLoad();
    void normalizeSelection();
    bool isValidClipIndex(int trackIndex, int clipIndex) const;
    bool isLightAt(int trackIndex, int clipIndex) const;
    bool isEnvironmentAt(int trackIndex, int clipIndex) const;
    // What addLight and addEnvironment share: `clip` on a new light track. Returns its id.
    QString placeOnLightTrack(drift::Clip clip, double atSeconds, double durationSeconds, const QString &undoText,
                              const QString &message);
    // What the transform layers over a track do to a light on it, in project px.
    QMatrix4x4 layersOverTrack(int trackIndex, drift::TimeUs timelineUs) const;
    // Writes a light's place and aim at the playhead under the edit rule, as one undo step.
    bool writeLightPose(int trackIndex, int clipIndex, const drift::SceneCamera3d &next, const QString &undoText);
    // Indices of the tracks removeEmptyTracks() would delete, ascending.
    QList<int> removableEmptyTrackIndices() const;
    // Adds a video Drift rendered to the bin as one undoable edit; returns its asset id.
    QString addRenderedVideoAsset(const QString &path, const QString &name,
                                  const QString &folderId, const MediaInfo &info,
                                  const QString &undoText);
    // The same without the undo step, for a caller folding it into an edit of its own.
    QString insertRenderedVideoAsset(const QString &path, const QString &name,
                                     const QString &folderId, const MediaInfo &info);
    // Audio counterpart of addRenderedVideoAsset.
    QString addRenderedAudioAsset(const QString &path, const QString &name,
                                  const QString &folderId, const MediaInfo &info,
                                  const QString &undoText);
    QList<int> subtitleMergeIndices(const QList<QPair<int, int>> &pairs) const;
    void mergeSubtitleClipsAt(int trackIndex, QList<int> clipIndices);

    // Drops everything scoped to the outgoing project — clipboard, timeline-keyed caches, the
    // auxiliary-window sessions. Called by both newProject and applyProjectJson, before the
    // document is replaced, so the two paths cannot drift apart again.
    void resetSessionState();
    // Raised each time the open document is replaced by another (a load, crash recovery, a new or
    // closed project), not by Save As, which keeps the document under a new id.
    quint64 m_documentGeneration = 0;
    // After the whole project was swapped for another state of itself (undo, redo, an atomic MCP
    // batch rolled back): resync the bin, folders and Source Lab, restore the selection captured
    // before, and refresh. Marks the project unsaved.
    void syncAfterProjectSwap();
    // The beat analysis an edit drops when it changes the mix (finishEdit), kept so an atomic MCP
    // batch that is rolled back can put it back.
    struct BeatState
    {
        drift::RhythmMap map;
        BeatAnalysisView analysis;
        QList<drift::TimeUs> snapTargets;
        QByteArray fingerprint;
        QByteArray viewKey;
        bool fromMix = false;
        bool gridVisible = false;
        bool onsetsVisible = false;
    };
    BeatState beatState() const;
    void restoreBeatState(const BeatState &state);

    QByteArray serializeProjectJson() const;
    [[nodiscard]] Expected<> applyProjectJson(const QByteArray &data);
    // Second half of applyProjectJson, on the GUI thread; parseProjectJson is the first.
    void applyParsedProject(ParsedProject parsed);
    // Persist the save-picker folder and encode/scale choices for the next Export dialog.
    // Empty `outputPath` updates settings only and leaves lastExportFolder unchanged.
    void rememberExportChoice(const QString &outputPath, const drift::ExportOptions &settings);
    QJsonObject sessionJson() const;
    QString historyHashAt(int stackIndex) const;
    // The project as it was at a history index (0 = Origin), or nullopt past the stack.
    std::optional<drift::Project> historyProjectAt(int stackIndex) const;
    // Every file a project state reachable by undo/redo points at, so cleanup does not take
    // media the history still needs.
    QSet<QString> historyMediaPaths() const;
    // Media that only undo history still points at: what dropping history lets go of.
    QSet<QString> historyOnlyMediaPaths() const;
    // Whether undo history is saved into the project file (the "project" history mode).
    bool persistsUndoHistory() const;
    // Most steps that can be undone: -1 for no limit, 0 when history is off. Undone steps (redo)
    // do not count; the next edit drops them anyway.
    int undoHistoryCap() const;
    // Coalesced: the trim runs once the current edit has finished, never in the middle of one.
    void scheduleUndoHistoryTrim();
    // Drops the oldest applied undo steps past undoHistoryCap() or past the memory the history
    // is allowed to hold; with history off, every step.
    void trimUndoHistory();
    // Most memory the kept snapshots may occupy. A step costs a copy of the whole project on
    // each side, so a step count alone cannot bound it. Lowered by the test, which would
    // otherwise have to allocate the real budget to reach it.
    static qint64 s_undoHistoryBudgetBytes;
    // Keeps steps [first, last) of `capture` with `index` of them applied; the project is untouched.
    void rebuildUndoStack(const drift::HistoryCapture &capture, int first, int last, int index);
    // This project's own history settings, saved with it, each overriding the app's when set.
    // Steps: kProjectHistoryUnset, -1 = no limit, 0 = no history, N = most undoable steps.
    // Persist: -1 unset, 0 = this session only, 1 = saved with the project. Kept apart so turning
    // history off and on again does not lose the persistence choice.
    static constexpr int kProjectHistoryUnset = -2;
    int m_projectHistorySteps = kProjectHistoryUnset;
    int m_projectHistoryPersist = -1;
    bool hasProjectHistorySettings() const
    {
        return m_projectHistorySteps != kProjectHistoryUnset || m_projectHistoryPersist >= 0;
    }
    QString effectiveUndoHistoryMode() const;
public:
    // The "undoHistory" member of a saved document: states as plain JSON, deduplicated, plus the
    // media they reference. Reads only the capture, so a worker can run it. `states` receives one
    // entry per distinct state.
    static QJsonObject historyJson(const drift::HistoryCapture &capture,
                                   QList<drift::HistoryStatePtr> *states = nullptr);
protected:
    int historyIndexForHash(const QString &prefix) const;
    // Files of take_snapshot: a .drift without media named by the history hash of its project. One from
    // before the save format had parts is `<hash>.json`, the project object those bytes hash to.
    static QFileInfoList historySnapshots(QDir::SortFlags sort);
    [[nodiscard]] static Expected<drift::parts::LoadedParts> readHistorySnapshot(const QFileInfo &info);
    static void pruneHistorySnapshots();

    AssetLibrary *m_assetLibrary = nullptr;
    AddonManager *m_addonManager = nullptr;
    McpMarketContext m_marketplace;
    JobRegistry *m_jobs = nullptr;
    CloudProviders *m_cloud = nullptr;
    // These trees must outlive m_playback: the compositor thread holds a bare
    // pointer into whichever one is live and may still be mid-composite at
    // teardown. During a multicam session that is m_multicamStaged, otherwise
    // m_project. Members are destroyed in reverse declaration order.
    drift::Project m_project;
    drift::Project m_multicamBase;
    drift::Project m_multicamStaged;
    PlaybackEngine m_playback;
    // Only for its audioOutputsChanged signal — the sinks resolve devices themselves.
    QMediaDevices m_mediaDevices;
    QString m_audioOutputDeviceId;
    drift::AudioRecorder m_audioRecorder;
    drift::TimeUs m_recordingStartPlayheadUs = 0;
    int m_voiceoverCounter = 0;
    // The audio error already on screen, so a device that fails repeatedly toasts once.
    QString m_lastAudioError;
    QUndoStack m_undoStack;
    bool m_undoTrimQueued = false;
    // tracks() serialises every clip in the project into nested QVariantMaps, and used to do it
    // once per binding that read it. Cached between edits; notifyTracksChanged() drops it.
    mutable QList<TrackView> m_tracksCache;
    mutable bool m_tracksCacheValid = false;
    // durationUs() is an uncached full scan behind the durationSeconds property, which notifies
    // on the same signal and is read just as widely (the overview strip sizes itself from it).
    mutable double m_durationSecondsCache = 0.0;
    mutable bool m_durationCacheValid = false;
    quint32 m_tracksRevision = 0;
    quint32 m_lightWarningsRevision = 0;
    int m_sceneWarningsListener = 0;
    std::atomic<bool> m_lightWarningsQueued = false;
    // One model per track index, parented to this. Grown on demand and never shrunk: a Repeater
    // holds the pointer it was handed, and deleting the model out from under it on a track
    // removal would leave it dangling. An unused slot just holds no rows.
    QList<TimelineClipsModel *> m_clipModels;
    // Live trim drag scope. The memo rejects a repeated pointer position before snapTime() and
    // the sync passes run; m_trimGestureChanged is what tells the caller whether the gesture
    // earned an undo step.
    mutable QList<drift::TimeUs> m_extraSnapTargetsCache;
    mutable bool m_extraSnapTargetsValid = false;
    // Pinned for the duration of a trim drag. Nothing can add or remove a clip mid-gesture, and
    // the only targets that do move are the dragged clip's own edges.
    drift::SnapTargets m_gestureSnapTargets;
    bool m_trimGestureActive = false;
    bool m_trimGestureChanged = false;
    drift::TimeUs m_trimGestureLastInputUs = -1;
    int m_trimGestureLastOutcome = 0;
    drift::TimeUs m_playheadUs = 0;
    bool m_playing = false;
    bool m_scrubbing = false;
    bool m_snapEnabled = true;
    bool m_rippleEnabled = false;
    drift::TimeUs m_snapThresholdUs = drift::kSnapThresholdUs;
    bool m_allowClipOverlap = false;
    bool m_loopWorkAreaEnabled = false;
    QString m_mediaViewMode = QStringLiteral("grid");
    bool m_recordKeyframes = false;
    bool m_positionLinked = true;
    bool m_sizeLinked = true;
    // One benchmark at a time: it drives the shared decoders and the GL thread, and two
    // sweeps interleaved would measure each other rather than the pipeline.
    std::atomic<bool> m_benchmarkRunning{false};
    QStringList m_keyframeGraphHiddenProperties;
    bool m_subtitleEditing = false;
    int m_selectedSubtitleCue = -1;
    bool m_exportInProgress = false;
    bool m_imageExportInProgress = false;
    bool m_exportByAgent = false;
    bool m_exportAudioOnly = false;
    bool m_exportRequestedByAgent = false;
    double m_exportProgress = 0.0;
    QAtomicInt m_exportCancel = 0;
    QFuture<void> m_exportFuture;

    void captureCurrentFrame(const QUrl &outputUrl, bool copyToClipboard);
    QUrl m_lastExportUrl;
    QString m_lastExportName;
    void recordExport(const QUrl &url, double durationSeconds, qint64 sizeBytes, const QString &thumbnail);
    void openExportedFile(const QString &uri, bool share);
    // Android: the publish-to-gallery copy behind Share is on a worker, so canShareExport reports
    // false while it runs — that both hides the button (the dialog binds its visibility to it) and
    // stops a second tap from starting the copy again. Unused on desktop.
    bool m_sharingExport = false;
    bool m_subtitleGenerating = false;
    double m_subtitleGenProgress = 0.0;
    QString m_subtitleGenStatus;
    QAtomicInt m_subtitleGenCancel = 0;

    struct MulticamAngleSnap {
        int trackIndex = -1;
        QString clipId;
        drift::Clip original;
        int audioTrackIndex = -1;
        QString audioClipId;
        drift::Clip originalAudio;
        bool hasAudio = false;
    };

    // Multicam punching session. `m_project` stays the stacked originals until Save.
    bool m_multicamActive = false;
    QList<MulticamAngleSnap> m_multicamSnaps;
    drift::TimeUs m_multicamRangeStart = 0;
    drift::TimeUs m_multicamRangeEnd = 0;
    QList<drift::MulticamCut> m_multicamCuts;
    int m_multicamRevision = 0;
    quint64 m_multicamPlayheadSignature = 0;
    QElapsedTimer m_inspectorPlayheadClock;
    // A refresh already running. Tiles are dropped rather than queued while it is set, so a
    // machine that cannot keep up falls behind in frame rate instead of in wall-clock time.
    bool m_multicamRefreshing = false;
    int m_multicamGeneration = 0; // bumped per refresh; stale decodes are dropped
    QFuture<void> m_multicamRefreshFuture;
    // Drives tile refreshes during playback only; scrubbing and paused edits refresh directly
    // off the signal that caused them.
    QTimer *m_multicamTimer = nullptr;

    bool m_reverseRendering = false;
    double m_reverseProgress = 0.0;
    QString m_reverseStatus;
    QAtomicInt m_reverseCancel = 0;

    bool m_loudnessBusy = false;
    double m_loudnessProgress = 0.0;
    std::shared_ptr<std::atomic<bool>> m_loudnessCancel;

    // Playhead per timeline, so switching tabs returns to where each was left. "" = main.
    QHash<QString, drift::TimeUs> m_sequencePlayheads;
    int m_selectedTrack = -1;
    int m_selectedClip = -1;
    int m_selectedTransitionTrack = -1;
    int m_selectedTransitionLeftClip = -1;
    QList<QPair<int, int>> m_selection;
    // Lookup mirror of m_selection. It holds a shared copy of the list it was built from, so a
    // pointer match proves m_selection is untouched and any assignment or in-place edit (which
    // detaches) is noticed without every writer having to maintain the set.
    mutable QList<QPair<int, int>> m_selectionMirrorSource;
    mutable QSet<QPair<int, int>> m_selectionSet;
    mutable QSet<int> m_selectionTracks;
    void syncSelectionMirror() const;
    ClipView computeSelectedClipData() const;
    struct SelectedClipDataCache {
        bool valid = false;
        quint32 tracksRevision = 0;
        int selectionRevision = 0;
        int track = -1;
        int clip = -1;
        drift::TimeUs playheadUs = 0;
        ClipView data;
    };
    mutable SelectedClipDataCache m_selectedClipDataCache;
    // Direction and height of the clip being edited as last defined. A position on the listener or
    // straight overhead leaves them open, and the sliders must not jump to 0 there.
    struct SpatialAim {
        QString clipId;
        double azimuth = 0.0;
        double elevation = 0.0;
    };
    mutable SpatialAim m_spatialAim;
    drift::SphericalPosition spatialAimAt(const drift::Clip &clip, drift::TimeUs relativeUs) const;
    QString applySpatialPatch(drift::Clip &clip, const SpatialPatch &patch, drift::TimeUs relativeUs,
                              drift::KeyWrite mode);
    // The selected clip's effect stacks. Kept apart from the clip data because nothing in them
    // depends on the playhead, so playback does not rebuild them every frame.
    struct SelectedClipEffectsCache {
        bool valid = false;
        quint32 tracksRevision = 0;
        int selectionRevision = 0;
        int track = -1;
        int clip = -1;
        QList<EffectView> effects;
        QList<EffectView> audioEffects;
        AudioChainView audioChain;
    };
    mutable SelectedClipEffectsCache m_selectedClipEffectsCache;
    // A/B slots by host clip id. `stacks[active]` was the project's stack when it was last swapped
    // in. Undo and redo restore the project but not this, so audioChainSlot re-derives `active`
    // by comparing the project's stack with both slots.
    struct AudioChainSlots {
        QList<drift::Effect> stacks[2];
        int active = 0;
    };
    mutable QHash<QString, AudioChainSlots> m_audioChainSlots;
    QString audioChainSlot(const drift::Clip &host) const;
    void pruneAudioChainSlots();
    const SelectedClipEffectsCache &selectedClipEffectsCache() const;
    mutable QString m_capturedPrimaryClipId;
    QStringList m_undoSelectionIds;
    QString m_undoPrimaryId;
    // The selected transition, by its left clip's id (a transition lives on its left clip's
    // track): undo/redo can insert or remove tracks and clips ahead of it, so indices don't survive.
    QString m_undoTransitionLeftClipId;
    bool m_undoSelectionCaptured = false;
    int m_selectionRevision = 0;
    bool m_timelineCursorActive = false;
    QString m_timelineCursorKind;
    int m_timelineCursorHeight = 0;
    int m_timelineCursorOwner = 0;
    int m_trimCursorTokenSeq = 0;
    PreviewController *m_preview = nullptr;
    drift::manip::DragSession *m_drag = nullptr;
    PreferencesController *m_preferences = nullptr;
    ProjectFileController *m_projectFile = nullptr;
    StorageController *m_storage = nullptr;
    AssetPreviewController *m_assetPreview = nullptr;
    SpeedCurveController *m_speedCurve = nullptr;
    CurveEditorController *m_curves = nullptr;
    SegmentationController *m_segmentation = nullptr;
    SceneDetectController *m_sceneDetect = nullptr;
    DepthController *m_depth = nullptr;
    BakeController *m_bakes = nullptr;
    DenoiseController *m_denoise = nullptr;
    VoiceIsolationController *m_voiceIsolation = nullptr;
    CaptureController *m_capture = nullptr;
    AudioAlignController *m_audioAlign = nullptr;
    EqualizerController *m_equalizer = nullptr;
    ColorController *m_color = nullptr;
    BlendPreviewController *m_blendPreview = nullptr;
    KeyframeController *m_keyframes = nullptr;
    MaskingController *m_masking = nullptr;
    SubtitleController *m_subtitles = nullptr;
    CaptionStyleController *m_captions = nullptr;
    TeleprompterController *m_teleprompter = nullptr;
    RestoreController *m_restore = nullptr;
    FaceTrackingController *m_faces = nullptr;
    StabilizeController *m_stabilize = nullptr;
    CommandBarController *m_commandBar = nullptr;
    drift::scenegraph::SceneGraphService *m_sceneGraph = nullptr;
    TrackingController *m_tracking = nullptr;
    MediaBinController *m_bin = nullptr;
    SourceLabController *m_sourceLab = nullptr;
    MediaRepairController *m_mediaRepair = nullptr;
    InterchangeController *m_interchange = nullptr;
    TtsController *m_tts = nullptr;
    VoiceLibrary *m_voices = nullptr;
    QStringList m_activeGuideSets{QStringLiteral("thirds")};
    // App-wide custom sets.
    QList<drift::GuideSet> m_guideLibrary;
    // Copies of custom sets the open project uses, so its guides draw on a machine without them.
    QList<drift::GuideSet> m_projectGuideSets;
    const drift::GuideSet *findGuideSet(const QString &id) const;
    drift::GuideSet *libraryGuideSet(const QString &id);
    // Persists the library; an edit to an active set also changes what the project saves.
    void guideLibraryEdited(const QString &id);
    drift::Keymap *m_keymap = nullptr;
    drift::ControlSurfaceManager *m_surfaces = nullptr;
    QHash<QString, QSet<QString>> m_assetFavorites;
    int m_draggingAssetIndex = -1;
    QString m_lastMessage;
    QString m_lastMessageSeverity = QStringLiteral("info");
    bool m_lastMessageQuiet = false;
    bool m_inlineTextEditing = false;
    struct InlineTextEdit
    {
        bool active = false;
        int track = -1;
        int clip = -1;
        QString clipId;
        QString original;
        QString text;   // model text, no preedit
        int cursor = 0;
        int selStart = -1;
        int selEnd = -1;
        QString preedit;
        double preferredX = 0.0;
        int preferredFor = -1;
    };
    InlineTextEdit m_inlineEdit;
    drift::Clip *inlineEditClip();
    const drift::Clip *inlineEditClip() const;
    FrameCompositor::TextEditGeometry textGeometryAtPlayhead(const drift::Clip &clip) const;
    void settleAutoSizedText(drift::Clip &clip);
    // The clip's laid-out block, and block-local render px -> canvas project px.
    bool inlineEditLayout(FrameCompositor::TextEditGeometry *geometry, QTransform *toCanvas, double *scale) const;
    int inlineRenderedPos(int modelPos) const;
    int inlineModelPos(int renderedPos) const;
    bool m_previewDragActive = false;
    QList<int> eligibleCutLefts(int trackIndex, bool selectionOnly) const;
    void refreshAfterTransitionPreview();
    struct TransitionPreviewState
    {
        bool active = false;
        int track = -1;
        QString fromClipId;
        QString toClipId;
        QString transitionId;
        bool existed = false;
        QString originalKind;
        QMap<QString, QVariant> originalParameters;
        drift::TimeUs playheadUs = 0;
    } m_transitionPreview;
    drift::Clip *textClipAt(int trackIndex, int clipIndex);
    const drift::Clip *textClipAt(int trackIndex, int clipIndex) const;
    // A text, subtitle or shape clip: anything that carries a shading stack.
    drift::Clip *styledClipAt(int trackIndex, int clipIndex, bool textOnly = false);
    static void applyTextStylePatch(drift::TextStyle &style, const QVariantMap &patch);
    static drift::TextAnimationPresetView textAnimationPresetToView(const drift::TextAnimationPreset &preset);
    drift::Project m_previewDragBefore;
    QString m_previewDragText;
    // Something was written since beginPreviewDrag; a press with no movement commits nothing.
    bool m_previewDragDirty = false;
    // Begun by a setter rather than a press (keyboard nudges); commits once the nudges stop.
    bool m_previewDragAuto = false;
    QTimer *m_previewAutoCommit = nullptr;
    int m_editGroupRevision = -1;
    // Set while an edit pushes its own undo step: the undo stack's handler then leaves the
    // timeline and selection refresh owed (m_undoRefreshOwed) for finishEdit to send, instead of
    // sending it twice.
    bool m_quietUndoPush = false;
    bool m_undoRefreshOwed = false;
    bool m_editRefusedByLock = false;
    // Set while commitPreviewDrag finishes a drag that left the selection on the same clip:
    // finishEdit then skips selectionChanged.
    bool m_quietSelection = false;
    void writeClipSourceFrame(int t, int c, const QRectF &frame, double turn);
    void emitPreviewFrame();
    void emitPreviewEdit(int trackIndex, int clipIndex, const QStringList &keys);
    // Adds a shape clip on a track that takes it and selects it. `canvasBox` (canvas px) is its
    // frame when valid, else the default box for `aspect`. {-1, -1} when no track could be made.
    drift::ClipRef placeShapeClip(const drift::ShapeStyle &style, const QString &name, double aspect,
                                  const QRectF &canvasBox, int trackIndex, double atSeconds, const QString &undoText);
    void beginImplicitPreviewDrag(const QString &undoText);
    struct ClipboardItem
    {
        drift::Clip clip;
        drift::TrackType trackType = drift::TrackType::Video;
        QList<drift::Transition> transitions;
        // Carried separately because a mask lives on the adjustments pinned to the clip, not on
        // the clip: copying the Clip alone would silently drop it.
        QList<drift::Mask> masks;
    };
    QList<ClipboardItem> m_clipboard;

    // Whole-file peaks, for the dialogs that show a complete clip at once (Denoise, Speed
    // Curve). The timeline uses m_waveformBlocks instead — see waveformPeaksRange.
    mutable QHash<QString, MediaWaveform::Dense> m_waveformCache;
    mutable QSet<QString> m_waveformPending;
    // Pending decodes whose file changed since they started; their result is dropped on landing.
    QSet<QString> m_waveformDiscard;

    mutable WaveformBlockCache m_waveformBlocks;

    mutable FilmstripTileCache m_filmstripTiles;

    // Subtitle-lane voice waveform: the mixed audio underneath a subtitle clip's
    // span, voice band-passed. Keyed by "<startUs>:<durUs>"; invalidated on edits.
    mutable QHash<QString, QList<double>> m_subtitleWaveformCache;
    mutable QSet<QString> m_subtitleWaveformPending;

    // The beat grid shown on the timeline. m_beatMap is the effective rhythm of the beat source laid onto
    // the timeline (or, with no source clip, a mix analysis of one range: m_beatFromMix); m_beatAnalysis is
    // the same, shaped for QML. A generation counter drops a job's view update once the user has cleared it.
    drift::RhythmMap m_beatMap;
    BeatAnalysisView m_beatAnalysis;
    bool m_beatAnalysisRunning = false;
    quint64 m_beatAnalysisGeneration = 0;
    QString m_beatJobId;
    bool m_beatFromMix = false;
    // Mix mode only: the audio the grid describes. Source mode needs no fingerprint, it re-maps.
    QByteArray m_beatAudioFingerprint;
    // What the source-mode view was built from; an edit that leaves it unchanged leaves the view alone.
    QByteArray m_beatViewKey;
    // The last detection of each file, so undoing past the analysis does not decode the file again.
    QHash<QString, drift::SourceRhythm> m_rhythmCache;
    bool m_beatGridVisible = false;
    bool m_onsetsVisible = false;
    struct PendingEffectTemplate
    {
        int trackIndex = -1;
        int clipIndex = -1;
        QString templateId;
        bool valid() const { return trackIndex >= 0 && clipIndex >= 0 && !templateId.isEmpty(); }
    };
    std::optional<PendingEffectTemplate> m_pendingEffectTemplate;
    // Beats and onsets as snap targets, thinned so a dense onset list cannot make every
    // position on the timeline snap to something. Only the visible layers contribute.
    QList<drift::TimeUs> m_beatSnapTargets;

    // Launch layout picker / first-clip setup completed for this empty project.
    bool m_projectLayoutChosen = false;

    McpController *m_mcpController = nullptr;
    // Protected wrappers for this TU's file-local clip writers. McpController and KeyframeController call them.
    bool writeClipValueAt(int trackIndex, int clipIndex, const QString &prop, double atSeconds, double value,
                          drift::KeyWrite mode);
    // Under the edit rule (drift::KeyWrite).
    bool writeClipProp(drift::Clip &clip, const QString &prop, drift::TimeUs relative, double value,
                       drift::KeyWrite mode, bool record);
    drift::KeyframeTrack<double> *transformTrack(drift::Clip &clip, const QString &prop);
    drift::KeyframeTrack<double> *propKeyframeTrack(drift::Clip &clip, const QString &prop,
                                                    bool create);
    const drift::KeyframeTrack<double> *propKeyframeTrack(const drift::Clip &clip,
                                                          const QString &prop) const;
    void clearPose3d(drift::Clip &clip);
    static QString newFreezeFramePath(const QString &projectId);

    void setProjectLayoutChosen(bool chosen);
};
