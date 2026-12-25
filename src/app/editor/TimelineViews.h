#pragma once

#include "app/editor/EffectCatalogViews.h"
#include "app/editor/EffectViews.h"

#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

// The timeline-level views AppController hands QML and MCP: tracks, transitions and the
// transition catalog, nested lanes, row metrics, meter levels, open timelines, multicam and the
// beat analysis. Each mirrors the map its producer used to build; where that map left a key out, the
// MCP serializer next to the producer (transitionViewToVariant) leaves it out too.

// Whether each side of a cut has media past it; without it, that side dips instead of
// crossfading. `known` is false when the two clips overlap or the window could not be placed,
// where the old map was empty: MCP then writes {}.
struct TransitionHandles
{
    Q_GADGET
    Q_PROPERTY(bool known MEMBER known FINAL)
    Q_PROPERTY(bool out MEMBER handleOut FINAL)
    Q_PROPERTY(bool in MEMBER handleIn FINAL)
public:
    bool known = false;
    bool handleOut = false;
    bool handleIn = false;
    bool operator==(const TransitionHandles &) const = default;
};

// One transition of a track, with the window it occupies on the timeline (start/end are 0 when
// the window cannot be placed). An empty id means no transition. `params` are the package's
// parameters with their current values; MCP reports only key, label, min, max, default,
// isBoolean, type and value for each.
struct TransitionView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString fromClipId MEMBER fromClipId FINAL)
    Q_PROPERTY(QString toClipId MEMBER toClipId FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(bool overlapping MEMBER overlapping FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QList<EffectParamRow> params MEMBER params FINAL)
    Q_PROPERTY(QString easingCurve MEMBER easingCurve FINAL)
    Q_PROPERTY(QList<double> easingHandles MEMBER easingHandles FINAL)
    Q_PROPERTY(bool audioOnly MEMBER audioOnly FINAL)
    Q_PROPERTY(QString audioCurve MEMBER audioCurve FINAL)
    Q_PROPERTY(TransitionHandles handles MEMBER handles FINAL)
public:
    QString id;
    QString fromClipId;
    QString toClipId;
    QString kind;
    double duration = 0.0;
    double start = 0.0;
    double end = 0.0;
    bool overlapping = false;
    QString label;
    QList<EffectParamRow> params;
    QString easingCurve;
    QList<double> easingHandles;
    bool audioOnly = false;
    QString audioCurve;
    TransitionHandles handles;
    bool operator==(const TransitionView &) const = default;
};

// A transition package as the pickers list it.
struct TransitionKindView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString audioCurve MEMBER audioCurve FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString previewStripPath MEMBER previewStripPath FINAL)
    Q_PROPERTY(int previewFrames MEMBER previewFrames FINAL)
    Q_PROPERTY(bool user MEMBER user FINAL)
    Q_PROPERTY(QList<EffectCatalogParam> params MEMBER params FINAL)
public:
    QString kind;
    QString label;
    QString audioCurve;
    QString category;
    QString previewStripPath;
    int previewFrames = 0;
    bool user = false;
    QList<EffectCatalogParam> params;
    bool operator==(const TransitionKindView &) const = default;
};

// A clip as the track list carries it: only what the timeline panel's layout helpers need (which
// clip is under an x, where the gaps are). adjustmentKind is empty except on adjustment clips.
struct TrackClipEntry
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(QString adjustmentKind MEMBER adjustmentKind FINAL)
public:
    QString id;
    QString name;
    double start = 0.0;
    double duration = 0.0;
    QString adjustmentKind;
    bool operator==(const TrackClipEntry &) const = default;
};

// One row of AppController::tracks: the track's flags and layout, its clips and transitions.
// adjustmentKind is "transform", "camera" or "light" for those layers, an adjustment track's first clip's
// kind, else empty. transformCoveredBy lists the transform layers over the track, outermost
// first; spanDepth is its size on a transform layer and 0 elsewhere.
struct TrackView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString adjustmentScope MEMBER adjustmentScope FINAL)
    Q_PROPERTY(QString parentTrackId MEMBER parentTrackId FINAL)
    Q_PROPERTY(bool isAdjustmentLane MEMBER isAdjustmentLane FINAL)
    Q_PROPERTY(QString adjustmentKind MEMBER adjustmentKind FINAL)
    Q_PROPERTY(bool isTransformLayer MEMBER isTransformLayer FINAL)
    Q_PROPERTY(bool isCameraLayer MEMBER isCameraLayer FINAL)
    Q_PROPERTY(bool isLightLayer MEMBER isLightLayer FINAL)
    Q_PROPERTY(QString spanEndTrackId MEMBER spanEndTrackId FINAL)
    Q_PROPERTY(int spanEndIndex MEMBER spanEndIndex FINAL)
    Q_PROPERTY(int spanDepth MEMBER spanDepth FINAL)
    Q_PROPERTY(QList<int> transformCoveredBy MEMBER transformCoveredBy FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(int number MEMBER number FINAL)
    Q_PROPERTY(QList<TrackClipEntry> clips MEMBER clips FINAL)
    Q_PROPERTY(bool hasAudio MEMBER hasAudio FINAL)
    Q_PROPERTY(QList<TransitionView> transitions MEMBER transitions FINAL)
    Q_PROPERTY(bool muted MEMBER muted FINAL)
    Q_PROPERTY(bool hidden MEMBER hidden FINAL)
    Q_PROPERTY(bool excludeFromExport MEMBER excludeFromExport FINAL)
    Q_PROPERTY(bool solo MEMBER solo FINAL)
    Q_PROPERTY(bool locked MEMBER locked FINAL)
    Q_PROPERTY(double volume MEMBER volume FINAL)
    Q_PROPERTY(double pan MEMBER pan FINAL)
    Q_PROPERTY(int clipDisplay MEMBER clipDisplay FINAL)
    Q_PROPERTY(bool showChannelWaveforms MEMBER showChannelWaveforms FINAL)
    Q_PROPERTY(double heightScale MEMBER heightScale FINAL)
    Q_PROPERTY(bool lanesCollapsed MEMBER lanesCollapsed FINAL)
public:
    QString id;
    QString type;
    QString adjustmentScope;
    QString parentTrackId;
    bool isAdjustmentLane = false;
    QString adjustmentKind;
    bool isTransformLayer = false;
    bool isCameraLayer = false;
    bool isLightLayer = false;
    QString spanEndTrackId;
    int spanEndIndex = -1;
    int spanDepth = 0;
    QList<int> transformCoveredBy;
    QString name;
    int number = 0;
    QList<TrackClipEntry> clips;
    bool hasAudio = false;
    QList<TransitionView> transitions;
    bool muted = false;
    bool hidden = false;
    bool excludeFromExport = false;
    bool solo = false;
    bool locked = false;
    double volume = 1.0;
    double pan = 0.0;
    int clipDisplay = 0;
    bool showChannelWaveforms = false;
    double heightScale = 1.0;
    bool lanesCollapsed = false;
    bool operator==(const TrackView &) const = default;
};

// The theme's row heights AppController::trackRowHeight is built from, in px. The defaults are
// what it falls back to for a height the caller leaves out.
struct TrackRowMetrics
{
    Q_GADGET
    Q_PROPERTY(double video MEMBER video FINAL)
    Q_PROPERTY(double audio MEMBER audio FINAL)
    Q_PROPERTY(double text MEMBER text FINAL)
    Q_PROPERTY(double subtitle MEMBER subtitle FINAL)
    Q_PROPERTY(double shape MEMBER shape FINAL)
    Q_PROPERTY(double adjustment MEMBER adjustment FINAL)
    Q_PROPERTY(double lane MEMBER lane FINAL)
    Q_PROPERTY(double ribbon MEMBER ribbon FINAL)
public:
    double video = 65.0;
    double audio = 50.0;
    double text = 25.0;
    double subtitle = 25.0;
    double shape = 50.0;
    double adjustment = 28.0;
    double lane = 20.0;
    double ribbon = 3.0;
    bool operator==(const TrackRowMetrics &) const = default;
};

// Where a nested adjustment lane has clips, in timeline seconds.
struct LaneSpan
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
public:
    double start = 0.0;
    double end = 0.0;
    bool operator==(const LaneSpan &) const = default;
};

// One nested adjustment lane of a parent row; kind is "videoEffects", "audioEffects" or "mask".
struct AdjustmentLaneView
{
    Q_GADGET
    Q_PROPERTY(int laneIndex MEMBER laneIndex FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(bool hidden MEMBER hidden FINAL)
    Q_PROPERTY(QList<LaneSpan> spans MEMBER spans FINAL)
public:
    int laneIndex = -1;
    QString kind;
    bool hidden = false;
    QList<LaneSpan> spans;
    bool operator==(const AdjustmentLaneView &) const = default;
};

// The span of the video and audio media on the timeline, in seconds; both 0 when there is none.
struct MediaExtent
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
public:
    double start = 0.0;
    double duration = 0.0;
    bool operator==(const MediaExtent &) const = default;
};

// A stereo meter reading, 0..1 per side.
struct AudioLevels
{
    Q_GADGET
    Q_PROPERTY(double left MEMBER left FINAL)
    Q_PROPERTY(double right MEMBER right FINAL)
public:
    double left = 0.0;
    double right = 0.0;
    bool operator==(const AudioLevels &) const = default;
};

// A timeline (composite sequence) by id and the name of the bin asset that holds it.
struct SequenceRef
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
public:
    QString id;
    QString name;
    bool operator==(const SequenceRef &) const = default;
};

// One camera angle of a multicam session; hasClip says whether it has picture at the playhead.
struct MulticamAngleView
{
    Q_GADGET
    Q_PROPERTY(int trackIndex MEMBER trackIndex FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString clipName MEMBER clipName FINAL)
    Q_PROPERTY(bool hasClip MEMBER hasClip FINAL)
    Q_PROPERTY(bool active MEMBER active FINAL)
public:
    int trackIndex = -1;
    QString label;
    QString clipName;
    bool hasClip = false;
    bool active = false;
    bool operator==(const MulticamAngleView &) const = default;
};

// One stretch of the multicam program cut, in timeline seconds.
struct MulticamProgramClip
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(int angle MEMBER angle FINAL)
public:
    double start = 0.0;
    double duration = 0.0;
    QString name;
    int angle = -1;
    bool operator==(const MulticamProgramClip &) const = default;
};

// A detected onset, in timeline seconds; nearBeat when it falls within 60 ms of a beat.
struct BeatOnsetView
{
    Q_GADGET
    Q_PROPERTY(double seconds MEMBER seconds FINAL)
    Q_PROPERTY(double strength MEMBER strength FINAL)
    Q_PROPERTY(bool nearBeat MEMBER nearBeat FINAL)
public:
    double seconds = 0.0;
    double strength = 0.0;
    bool nearBeat = false;
    bool operator==(const BeatOnsetView &) const = default;
};

// A stretch of the music that sounds alike, in timeline seconds. kind is intro, verse, chorus,
// break, drop or outro.
struct BeatSectionView
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(double energy MEMBER energy FINAL)
    Q_PROPERTY(int group MEMBER group FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
public:
    double start = 0.0;
    double end = 0.0;
    double energy = 0.0;
    int group = 0;
    QString kind;
    bool operator==(const BeatSectionView &) const = default;
};

// A drum hit, in timeline seconds. band is kick, snare or hat.
struct BeatHitView
{
    Q_GADGET
    Q_PROPERTY(double seconds MEMBER seconds FINAL)
    Q_PROPERTY(double strength MEMBER strength FINAL)
    Q_PROPERTY(QString band MEMBER band FINAL)
public:
    double seconds = 0.0;
    double strength = 0.0;
    QString band;
    bool operator==(const BeatHitView &) const = default;
};

// The beat analysis of the timeline: the rhythm of the beat source (or, with no single source, of
// the mix) laid onto the timeline through the clips that play it. Empty (rangeDuration 0) until
// one is available. All times are timeline seconds; `salience` runs parallel to `beats`.
struct BeatAnalysisView
{
    Q_GADGET
    Q_PROPERTY(double rangeStart MEMBER rangeStart FINAL)
    Q_PROPERTY(double rangeDuration MEMBER rangeDuration FINAL)
    Q_PROPERTY(double bpm MEMBER bpm FINAL)
    Q_PROPERTY(double confidence MEMBER confidence FINAL)
    Q_PROPERTY(int beatsPerBar MEMBER beatsPerBar FINAL)
    Q_PROPERTY(int firstDownbeat MEMBER firstDownbeat FINAL)
    Q_PROPERTY(QList<double> beats MEMBER beats FINAL)
    Q_PROPERTY(QList<double> downbeats MEMBER downbeats FINAL)
    Q_PROPERTY(QList<double> salience MEMBER salience FINAL)
    Q_PROPERTY(QList<BeatOnsetView> onsets MEMBER onsets FINAL)
    Q_PROPERTY(QList<BeatHitView> hits MEMBER hits FINAL)
    Q_PROPERTY(QList<BeatSectionView> sections MEMBER sections FINAL)
    Q_PROPERTY(QList<double> drops MEMBER drops FINAL)
public:
    double rangeStart = 0.0;
    double rangeDuration = 0.0;
    double bpm = 0.0;
    double confidence = 0.0;
    int beatsPerBar = 4;
    int firstDownbeat = 0;
    QList<double> beats;
    QList<double> downbeats;
    QList<double> salience;
    QList<BeatOnsetView> onsets;
    QList<BeatHitView> hits;
    QList<BeatSectionView> sections;
    QList<double> drops;
    bool isEmpty() const { return rangeDuration <= 0.0; }
    bool operator==(const BeatAnalysisView &) const = default;
};

// What a slip would do (previewSlipClip). Only `ok` and `reason` are set when the slip is refused.
// Times are seconds; the frame urls are empty for clips without a picture.
struct SlipPreview
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString reason MEMBER reason FINAL)
    Q_PROPERTY(double applied MEMBER applied FINAL)
    Q_PROPERTY(int limit MEMBER limit FINAL)
    Q_PROPERTY(double inPoint MEMBER inPoint FINAL)
    Q_PROPERTY(double outPoint MEMBER outPoint FINAL)
    Q_PROPERTY(double loopOffset MEMBER loopOffset FINAL)
    Q_PROPERTY(bool looped MEMBER looped FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString linkId MEMBER linkId FINAL)
    Q_PROPERTY(bool follow MEMBER follow FINAL)
    Q_PROPERTY(QString firstFrameUrl MEMBER firstFrameUrl FINAL)
    Q_PROPERTY(QString lastFrameUrl MEMBER lastFrameUrl FINAL)
    Q_PROPERTY(double firstFrameSourceSeconds MEMBER firstFrameSourceSeconds FINAL)
    Q_PROPERTY(double lastFrameSourceSeconds MEMBER lastFrameSourceSeconds FINAL)
public:
    bool ok = false;
    QString reason;
    double applied = 0.0;
    int limit = 0;
    double inPoint = 0.0;
    double outPoint = 0.0;
    double loopOffset = 0.0;
    bool looped = false;
    double start = 0.0;
    double duration = 0.0;
    QString id;
    QString linkId;
    bool follow = false;
    QString firstFrameUrl;
    QString lastFrameUrl;
    double firstFrameSourceSeconds = 0.0;
    double lastFrameSourceSeconds = 0.0;
    bool operator==(const SlipPreview &) const = default;
};

// The outcome of a slip (commitSlipClip). `limit` is -1 or 1 when the media's start or end stopped it.
struct SlipOutcome
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString reason MEMBER reason FINAL)
    Q_PROPERTY(double applied MEMBER applied FINAL)
    Q_PROPERTY(int limit MEMBER limit FINAL)
public:
    bool ok = false;
    QString reason;
    double applied = 0.0;
    int limit = 0;
    bool operator==(const SlipOutcome &) const = default;
};
