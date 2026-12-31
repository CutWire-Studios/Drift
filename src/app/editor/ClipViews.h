#pragma once

#include "app/editor/CameraState.h"
#include "app/editor/EffectViews.h"
#include "app/editor/GraphicClipViews.h"
#include "app/editor/LightViews.h"
#include "app/editor/MaskView.h"
#include "app/editor/TextCatalogViews.h"
#include "app/editor/TextStyleViews.h"
#include "app/editor/sessions/CurveEditorController.h"
#include "app/editor/sessions/KeyframePointView.h"
#include "app/qmldata/KeyValueEntry.h"

#include <QList>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QtCore/qobjectdefs.h>

#include <optional>

// The clip as the inspectors and MCP read it (ClipView, from clipAt and selectedClipData), and the
// clip queries AppController answers for QML (and, where noted, MCP and the tests): trim
// previews, transform layer spans, move and replace targets, audio streams and the attributes
// clipboard. Field names and types are the keys and value types of the maps they replace.

// What trimming an edge to the requested time would do, without doing it. Only `ok` is set when
// the trim is refused. `rippleIds` are the clips that would move by `rippleDelta` seconds.
struct TrimPreview
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(bool changed MEMBER changed FINAL)
    Q_PROPERTY(int outcome MEMBER outcome FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(double inPoint MEMBER inPoint FINAL)
    Q_PROPERTY(double outPoint MEMBER outPoint FINAL)
    Q_PROPERTY(QStringList rippleIds MEMBER rippleIds FINAL)
    Q_PROPERTY(double rippleDelta MEMBER rippleDelta FINAL)
public:
    bool ok = false;
    bool changed = false;
    int outcome = 0;
    double start = 0.0;
    double duration = 0.0;
    double inPoint = 0.0;
    double outPoint = 0.0;
    QStringList rippleIds;
    double rippleDelta = 0.0;
    bool operator==(const TrimPreview &) const = default;
};

// A clip's span on the timeline in seconds; both 0 when there is no such clip.
struct ClipTimeRange
{
    Q_GADGET
    Q_PROPERTY(double startSeconds MEMBER startSeconds FINAL)
    Q_PROPERTY(double endSeconds MEMBER endSeconds FINAL)
public:
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    bool operator==(const ClipTimeRange &) const = default;
};

// A track a clip could move to.
struct TrackChoice
{
    Q_GADGET
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
public:
    int index = -1;
    QString name;
    bool operator==(const TrackChoice &) const = default;
};

// A bin asset that can stand in for a clip's media. `duration` is the bin's formatted length.
struct ReplaceCandidate
{
    Q_GADGET
    Q_PROPERTY(int assetIndex MEMBER assetIndex FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString duration MEMBER duration FINAL)
    Q_PROPERTY(QString thumbnail MEMBER thumbnail FINAL)
public:
    int assetIndex = -1;
    QString name;
    QString kind;
    QString duration;
    QString thumbnail;
    bool operator==(const ReplaceCandidate &) const = default;
};

// One place a transform layer's span may end: on track `endIndex` (id `endId`), covering `count`
// transformable tracks from `firstIndex`. `kind` is "only", "range" or "all" (down to the lowest
// transformable track).
struct TransformSpanOption
{
    Q_GADGET
    Q_PROPERTY(QString endId MEMBER endId FINAL)
    Q_PROPERTY(int endIndex MEMBER endIndex FINAL)
    Q_PROPERTY(int firstIndex MEMBER firstIndex FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(bool current MEMBER current FINAL)
public:
    QString endId;
    int endIndex = -1;
    int firstIndex = -1;
    int count = 0;
    QString kind;
    bool current = false;
    bool operator==(const TransformSpanOption &) const = default;
};

// The tracks a transform layer covers. `endIndex` is -1 when the track is not a layer; `depth` is
// how many layers enclose this one.
struct TransformLayerCoverage
{
    Q_GADGET
    Q_PROPERTY(int endIndex MEMBER endIndex FINAL)
    Q_PROPERTY(QString endId MEMBER endId FINAL)
    Q_PROPERTY(QList<int> covers MEMBER covers FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
    Q_PROPERTY(int depth MEMBER depth FINAL)
public:
    int endIndex = -1;
    QString endId;
    QList<int> covers;
    int count = 0;
    int depth = 0;
    bool operator==(const TransformLayerCoverage &) const = default;
};

// An audio stream of a clip's file. `index` is its position among the audio streams, which is
// what a clip's audioStreamIndex selects; `streamIndex` is the container's own.
struct AudioStreamView
{
    Q_GADGET
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(int streamIndex MEMBER streamIndex FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString language MEMBER language FINAL)
    Q_PROPERTY(QString codec MEMBER codec FINAL)
    Q_PROPERTY(int channels MEMBER channels FINAL)
    Q_PROPERTY(int sampleRate MEMBER sampleRate FINAL)
public:
    int index = 0;
    int streamIndex = 0;
    QString label;
    QString title;
    QString language;
    QString codec;
    int channels = 0;
    int sampleRate = 0;
    bool operator==(const AudioStreamView &) const = default;
};

// What the clip on the clipboard carries that Paste Attributes could apply, and how many clips it
// would go to. Only `hasClip` (false) is set when the clipboard is empty.
struct ClipboardAttributes
{
    Q_GADGET
    Q_PROPERTY(bool hasClip MEMBER hasClip FINAL)
    Q_PROPERTY(QString clipName MEMBER clipName FINAL)
    Q_PROPERTY(bool isVisual MEMBER isVisual FINAL)
    Q_PROPERTY(bool hasTransform MEMBER hasTransform FINAL)
    Q_PROPERTY(bool isAudioOrVideo MEMBER isAudioOrVideo FINAL)
    Q_PROPERTY(bool hasSpeed MEMBER hasSpeed FINAL)
    Q_PROPERTY(double speed MEMBER speed FINAL)
    Q_PROPERTY(bool hasSpeedCurve MEMBER hasSpeedCurve FINAL)
    Q_PROPERTY(bool reverse MEMBER reverse FINAL)
    Q_PROPERTY(bool hasVolume MEMBER hasVolume FINAL)
    Q_PROPERTY(bool hasSpatial MEMBER hasSpatial FINAL)
    Q_PROPERTY(bool hasEffects MEMBER hasEffects FINAL)
    Q_PROPERTY(int effectCount MEMBER effectCount FINAL)
    Q_PROPERTY(bool hasAudioEffects MEMBER hasAudioEffects FINAL)
    Q_PROPERTY(int audioEffectCount MEMBER audioEffectCount FINAL)
    Q_PROPERTY(bool hasTransitions MEMBER hasTransitions FINAL)
    Q_PROPERTY(int transitionCount MEMBER transitionCount FINAL)
    Q_PROPERTY(int targetClipCount MEMBER targetClipCount FINAL)
public:
    bool hasClip = false;
    QString clipName;
    bool isVisual = false;
    bool hasTransform = false;
    bool isAudioOrVideo = false;
    bool hasSpeed = false;
    double speed = 1.0;
    bool hasSpeedCurve = false;
    bool reverse = false;
    bool hasVolume = false;
    bool hasSpatial = false;
    bool hasEffects = false;
    int effectCount = 0;
    bool hasAudioEffects = false;
    int audioEffectCount = 0;
    bool hasTransitions = false;
    int transitionCount = 0;
    int targetClipCount = 0;
    bool operator==(const ClipboardAttributes &) const = default;
};

// Which attributes Paste Attributes applies. `replaceEffects` replaces the targets' effect stacks
// instead of adding to them.
struct PasteAttributeOptions
{
    Q_GADGET
    Q_PROPERTY(bool transform MEMBER transform FINAL)
    Q_PROPERTY(bool speed MEMBER speed FINAL)
    Q_PROPERTY(bool volume MEMBER volume FINAL)
    Q_PROPERTY(bool spatial MEMBER spatial FINAL)
    Q_PROPERTY(bool effects MEMBER effects FINAL)
    Q_PROPERTY(bool audioEffects MEMBER audioEffects FINAL)
    Q_PROPERTY(bool transitions MEMBER transitions FINAL)
    Q_PROPERTY(bool replaceEffects MEMBER replaceEffects FINAL)
public:
    bool transform = false;
    bool speed = false;
    bool volume = false;
    bool spatial = false;
    bool effects = false;
    bool audioEffects = false;
    bool transitions = false;
    bool replaceEffects = false;
    bool operator==(const PasteAttributeOptions &) const = default;
};

// A clip's in or out animation. `kind` is "none" when there is none; `handles` are the Bezier
// handles [x1, y1, x2, y2] of its curve.
struct ClipAnimView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> parameters MEMBER parameters FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(QString curve MEMBER curve FINAL)
    Q_PROPERTY(QList<double> handles MEMBER handles FINAL)
public:
    QString kind;
    QList<drift::KeyValueEntry> parameters;
    double duration = 0.0;
    QString curve;
    QList<double> handles;
    bool operator==(const ClipAnimView &) const = default;
};

// The clip's transform and volume tracks, keyed by the property names the keyframe calls take
// ("z" is the depth position).
struct ClipKeyframesView
{
    Q_GADGET
    Q_PROPERTY(drift::KeyframeTrackView opacity MEMBER opacity FINAL)
    Q_PROPERTY(drift::KeyframeTrackView positionX MEMBER positionX FINAL)
    Q_PROPERTY(drift::KeyframeTrackView positionY MEMBER positionY FINAL)
    Q_PROPERTY(drift::KeyframeTrackView scaleX MEMBER scaleX FINAL)
    Q_PROPERTY(drift::KeyframeTrackView scaleY MEMBER scaleY FINAL)
    Q_PROPERTY(drift::KeyframeTrackView rotation MEMBER rotation FINAL)
    Q_PROPERTY(drift::KeyframeTrackView rotationX MEMBER rotationX FINAL)
    Q_PROPERTY(drift::KeyframeTrackView rotationY MEMBER rotationY FINAL)
    Q_PROPERTY(drift::KeyframeTrackView z MEMBER z FINAL)
    Q_PROPERTY(drift::KeyframeTrackView perspective MEMBER perspective FINAL)
    Q_PROPERTY(drift::KeyframeTrackView anchorX MEMBER anchorX FINAL)
    Q_PROPERTY(drift::KeyframeTrackView anchorY MEMBER anchorY FINAL)
    Q_PROPERTY(drift::KeyframeTrackView anchorZ MEMBER anchorZ FINAL)
    Q_PROPERTY(drift::KeyframeTrackView volume MEMBER volume FINAL)
public:
    drift::KeyframeTrackView opacity;
    drift::KeyframeTrackView positionX;
    drift::KeyframeTrackView positionY;
    drift::KeyframeTrackView scaleX;
    drift::KeyframeTrackView scaleY;
    drift::KeyframeTrackView rotation;
    drift::KeyframeTrackView rotationX;
    drift::KeyframeTrackView rotationY;
    drift::KeyframeTrackView z;
    drift::KeyframeTrackView perspective;
    drift::KeyframeTrackView anchorX;
    drift::KeyframeTrackView anchorY;
    drift::KeyframeTrackView anchorZ;
    drift::KeyframeTrackView volume;
    bool operator==(const ClipKeyframesView &) const = default;
};

// A procedural clip's package and its parameter rows. `parameters` are the stored static values,
// by key; `packageName` is empty and `packageMissing` set when the package is not installed.
struct ProceduralClipView
{
    Q_GADGET
    Q_PROPERTY(QString packageId MEMBER packageId FINAL)
    Q_PROPERTY(QString packageName MEMBER packageName FINAL)
    Q_PROPERTY(int seed MEMBER seed FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> parameters MEMBER parameters FINAL)
    Q_PROPERTY(QList<EffectParamRow> params MEMBER params FINAL)
    Q_PROPERTY(bool packageMissing MEMBER packageMissing FINAL)
    // The package came with the project and its code waits for permission to run.
    Q_PROPERTY(bool codeWithheld MEMBER codeWithheld FINAL)
public:
    QString packageId;
    QString packageName;
    int seed = 0;
    QList<drift::KeyValueEntry> parameters;
    QList<EffectParamRow> params;
    bool packageMissing = false;
    bool codeWithheld = false;
    bool operator==(const ProceduralClipView &) const = default;
};

// A generator clip's kind and its parameter rows; the names are empty for an unknown kind.
struct GeneratorClipView
{
    Q_GADGET
    Q_PROPERTY(QString kindId MEMBER kindId FINAL)
    Q_PROPERTY(QString kindName MEMBER kindName FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(int seed MEMBER seed FINAL)
    Q_PROPERTY(QList<EffectParamRow> params MEMBER params FINAL)
public:
    QString kindId;
    QString kindName;
    QString description;
    int seed = 0;
    QList<EffectParamRow> params;
    bool operator==(const GeneratorClipView &) const = default;
};

// A transform clip over a clip: on its layer, the one live at the playhead (`atPlayhead`), else
// the first overlapping the clip.
struct TransformParentRef
{
    Q_GADGET
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(bool atPlayhead MEMBER atPlayhead FINAL)
public:
    int track = -1;
    int clip = -1;
    QString name;
    bool atPlayhead = false;
    bool operator==(const TransformParentRef &) const = default;
};

// One clip with everything the inspectors show. An empty `id` means no clip in QML (C++ tests build clips
// without ids and test `kind`). Times are timeline
// seconds except inPoint/outPoint/sourceDuration (source seconds). A media clip reports the
// effects, mask and face/depth state of the adjustments pinned to it. The kind-specific sections
// (vector, model3d, pdf, procedural, generator) and textScript only mean something for that kind
// and keep their defaults otherwise; MCP leaves them out (clipViewToVariant). `caps` (what the
// inspector may offer) is filled for selectedClipData only, `transformParents` (innermost first)
// for clipAt and selectedClipData.
struct ClipView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QRectF sourceFrame MEMBER sourceFrame FINAL)
    Q_PROPERTY(double sourceFrameAngle MEMBER sourceFrameAngle FINAL)
    Q_PROPERTY(int sourceWidth MEMBER sourceWidth FINAL)
    Q_PROPERTY(int sourceHeight MEMBER sourceHeight FINAL)
    Q_PROPERTY(int sourceRotation MEMBER sourceRotation FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString sequenceId MEMBER sequenceId FINAL)
    Q_PROPERTY(QString adjustmentKind MEMBER adjustmentKind FINAL)
    Q_PROPERTY(QString linkedClipId MEMBER linkedClipId FINAL)
    Q_PROPERTY(QString thumbnailPath MEMBER thumbnailPath FINAL)
    Q_PROPERTY(QString filmstripPath MEMBER filmstripPath FINAL)
    Q_PROPERTY(QString textContent MEMBER textContent FINAL)
    Q_PROPERTY(drift::TextStyleView textStyle MEMBER textStyle FINAL)
    Q_PROPERTY(QString textLayoutMode MEMBER textLayoutMode FINAL)
    Q_PROPERTY(bool textPaddingInsideBounds MEMBER textPaddingInsideBounds FINAL)
    Q_PROPERTY(QString solid3dFallback MEMBER solid3dFallback FINAL)
    Q_PROPERTY(QList<drift::SubtitleCueView> subtitleCues MEMBER subtitleCues FINAL)
    Q_PROPERTY(drift::ShapeStyleView shapeStyle MEMBER shapeStyle FINAL)
    Q_PROPERTY(QString blendMode MEMBER blendMode FINAL)
    Q_PROPERTY(double speed MEMBER speed FINAL)
    Q_PROPERTY(bool preservePitch MEMBER preservePitch FINAL)
    Q_PROPERTY(bool hasEmbeddedAudio MEMBER hasEmbeddedAudio FINAL)
    Q_PROPERTY(bool hasSpeedCurve MEMBER hasSpeedCurve FINAL)
    Q_PROPERTY(bool framesCoverProject MEMBER framesCoverProject FINAL)
    Q_PROPERTY(bool reverse MEMBER reverse FINAL)
    Q_PROPERTY(bool loop MEMBER loop FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(bool flipH MEMBER flipH FINAL)
    Q_PROPERTY(bool layer3d MEMBER layer3d FINAL)
    Q_PROPERTY(double frameW MEMBER frameW FINAL)
    Q_PROPERTY(double frameH MEMBER frameH FINAL)
    Q_PROPERTY(bool depthOcclude MEMBER depthOcclude FINAL)
    Q_PROPERTY(bool ignoreCamera MEMBER ignoreCamera FINAL)
    Q_PROPERTY(bool motionBlur MEMBER motionBlur FINAL)
    Q_PROPERTY(double motionBlurShutter MEMBER motionBlurShutter FINAL)
    Q_PROPERTY(QString motionBlurQuality MEMBER motionBlurQuality FINAL)
    Q_PROPERTY(bool aimAtTarget MEMBER aimAtTarget FINAL)
    Q_PROPERTY(QString sceneLighting MEMBER sceneLighting FINAL)
    Q_PROPERTY(bool castShadow MEMBER castShadow FINAL)
    Q_PROPERTY(QString sceneToneMap MEMBER sceneToneMap FINAL)
    Q_PROPERTY(double sceneExposure MEMBER sceneExposure FINAL)
    Q_PROPERTY(ClipLightView light MEMBER light FINAL)
    Q_PROPERTY(ClipEnvironmentView environment MEMBER environment FINAL)
    Q_PROPERTY(ClipLensView lens MEMBER lens FINAL)
    Q_PROPERTY(bool flipV MEMBER flipV FINAL)
    Q_PROPERTY(int rotationCorrection MEMBER rotationCorrection FINAL)
    Q_PROPERTY(int orientation MEMBER orientation FINAL)
    Q_PROPERTY(drift::MaskView mask MEMBER mask FINAL)
    Q_PROPERTY(bool hasFaceTrack MEMBER hasFaceTrack FINAL)
    Q_PROPERTY(bool hasInputLog MEMBER hasInputLog FINAL)
    Q_PROPERTY(bool faceTrackHasContours MEMBER faceTrackHasContours FINAL)
    Q_PROPERTY(bool faceTrackHasMesh MEMBER faceTrackHasMesh FINAL)
    Q_PROPERTY(int faceTrackFaceCount MEMBER faceTrackFaceCount FINAL)
    Q_PROPERTY(bool canFaceTrack MEMBER canFaceTrack FINAL)
    Q_PROPERTY(bool hasDepth MEMBER hasDepth FINAL)
    Q_PROPERTY(QString depthClipId MEMBER depthClipId FINAL)
    Q_PROPERTY(bool canDepth MEMBER canDepth FINAL)
    Q_PROPERTY(bool stabilized MEMBER stabilized FINAL)
    Q_PROPERTY(bool stabilizing MEMBER stabilizing FINAL)
    Q_PROPERTY(QString stabilizeMode MEMBER stabilizeMode FINAL)
    Q_PROPERTY(QString stabilizeAppliedMode MEMBER stabilizeAppliedMode FINAL)
    Q_PROPERTY(int stabilizeSmoothing MEMBER stabilizeSmoothing FINAL)
    Q_PROPERTY(bool stabilizeTripod MEMBER stabilizeTripod FINAL)
    Q_PROPERTY(bool stabilizeStale MEMBER stabilizeStale FINAL)
    Q_PROPERTY(double stabilizeProgress MEMBER stabilizeProgress FINAL)
    Q_PROPERTY(QString stabilizeStatus MEMBER stabilizeStatus FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(double inPoint MEMBER inPoint FINAL)
    Q_PROPERTY(double outPoint MEMBER outPoint FINAL)
    Q_PROPERTY(double sourceDuration MEMBER sourceDuration FINAL)
    Q_PROPERTY(QString assetId MEMBER assetId FINAL)
    Q_PROPERTY(int assetIndex MEMBER assetIndex FINAL)
    Q_PROPERTY(bool linked MEMBER linked FINAL)
    Q_PROPERTY(QString linkId MEMBER linkId FINAL)
    Q_PROPERTY(int audioStreamIndex MEMBER audioStreamIndex FINAL)
    Q_PROPERTY(double pan MEMBER pan FINAL)
    Q_PROPERTY(double volume MEMBER volume FINAL)
    Q_PROPERTY(double fadeIn MEMBER fadeIn FINAL)
    Q_PROPERTY(double fadeOut MEMBER fadeOut FINAL)
    Q_PROPERTY(QString fadeInCurve MEMBER fadeInCurve FINAL)
    Q_PROPERTY(QList<FadeCurvePoint> fadeInShape MEMBER fadeInShape FINAL)
    Q_PROPERTY(QList<double> fadeInHandles MEMBER fadeInHandles FINAL)
    Q_PROPERTY(QString fadeOutCurve MEMBER fadeOutCurve FINAL)
    Q_PROPERTY(QList<FadeCurvePoint> fadeOutShape MEMBER fadeOutShape FINAL)
    Q_PROPERTY(QList<double> fadeOutHandles MEMBER fadeOutHandles FINAL)
    Q_PROPERTY(ClipAnimView animIn MEMBER animIn FINAL)
    Q_PROPERTY(ClipAnimView animOut MEMBER animOut FINAL)
    Q_PROPERTY(QList<EffectView> effects MEMBER effects FINAL)
    Q_PROPERTY(QList<EffectView> audioEffects MEMBER audioEffects FINAL)
    Q_PROPERTY(ClipKeyframesView keyframes MEMBER keyframes FINAL)
    Q_PROPERTY(drift::VectorSourceView vector MEMBER vector FINAL)
    Q_PROPERTY(drift::Model3dSourceView model3d MEMBER model3d FINAL)
    Q_PROPERTY(drift::PdfSourceView pdf MEMBER pdf FINAL)
    Q_PROPERTY(ProceduralClipView procedural MEMBER procedural FINAL)
    Q_PROPERTY(GeneratorClipView generator MEMBER generator FINAL)
    Q_PROPERTY(QString textScript MEMBER textScript FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> textWordRoles MEMBER textWordRoles FINAL)
    Q_PROPERTY(QStringList caps MEMBER caps FINAL)
    Q_PROPERTY(QList<TransformParentRef> transformParents MEMBER transformParents FINAL)
public:
    QString id;
    QString name;
    QString label;
    QString path;
    QRectF sourceFrame;
    double sourceFrameAngle = 0.0;
    int sourceWidth = 0;
    int sourceHeight = 0;
    int sourceRotation = 0;
    QString kind;
    QString sequenceId;
    QString adjustmentKind;
    QString linkedClipId;
    QString thumbnailPath;
    QString filmstripPath;
    QString textContent;
    drift::TextStyleView textStyle;
    QString textLayoutMode;
    bool textPaddingInsideBounds = false;
    QString solid3dFallback;
    QList<drift::SubtitleCueView> subtitleCues;
    drift::ShapeStyleView shapeStyle;
    QString blendMode;
    double speed = 1.0;
    bool preservePitch = false;
    bool hasEmbeddedAudio = false;
    bool hasSpeedCurve = false;
    bool framesCoverProject = false;
    bool reverse = false;
    bool loop = false;
    bool enabled = true;
    bool flipH = false;
    bool layer3d = false;
    double frameW = 0.0;
    double frameH = 0.0;
    bool depthOcclude = false;
    bool ignoreCamera = false;
    bool motionBlur = false;
    double motionBlurShutter = 180.0;
    QString motionBlurQuality = QStringLiteral("auto");
    bool aimAtTarget = false;
    // "off", "add" or "replace" on a clip scene lights can reach, else empty.
    QString sceneLighting;
    bool castShadow = true;
    // "none", "aces" or "agx" on a model, 3D text or splat, else empty: a 3D scene tones its own light.
    QString sceneToneMap;
    double sceneExposure = 1.0;
    ClipLightView light; // a Light clip only
    ClipEnvironmentView environment; // an Environment clip only
    ClipLensView lens;               // a Camera clip only
    bool flipV = false;
    int rotationCorrection = 0;
    int orientation = 0;
    drift::MaskView mask;
    bool hasFaceTrack = false;
    bool hasInputLog = false;
    bool faceTrackHasContours = false;
    bool faceTrackHasMesh = false;
    int faceTrackFaceCount = 0;
    bool canFaceTrack = false;
    bool hasDepth = false;
    QString depthClipId;
    bool canDepth = false;
    bool stabilized = false;
    bool stabilizing = false;
    QString stabilizeMode;
    QString stabilizeAppliedMode;
    int stabilizeSmoothing = 0;
    bool stabilizeTripod = false;
    bool stabilizeStale = false;
    double stabilizeProgress = 0.0;
    QString stabilizeStatus;
    double start = 0.0;
    double duration = 0.0;
    double inPoint = 0.0;
    double outPoint = 0.0;
    double sourceDuration = 0.0;
    QString assetId;
    int assetIndex = -1;
    bool linked = false;
    QString linkId;
    int audioStreamIndex = 0;
    double pan = 0.0;
    double volume = 1.0;
    double fadeIn = 0.0;
    double fadeOut = 0.0;
    QString fadeInCurve;
    QList<FadeCurvePoint> fadeInShape;
    QList<double> fadeInHandles;
    QString fadeOutCurve;
    QList<FadeCurvePoint> fadeOutShape;
    QList<double> fadeOutHandles;
    ClipAnimView animIn;
    ClipAnimView animOut;
    QList<EffectView> effects;
    QList<EffectView> audioEffects;
    ClipKeyframesView keyframes;
    drift::VectorSourceView vector;
    drift::Model3dSourceView model3d;
    drift::PdfSourceView pdf;
    ProceduralClipView procedural;
    GeneratorClipView generator;
    QString textScript;
    // Caption role by word index (as text), only for clips with per-word roles; MCP leaves it out when empty.
    QList<drift::KeyValueEntry> textWordRoles;
    QStringList caps;
    QList<TransformParentRef> transformParents;
    bool operator==(const ClipView &) const = default;
};

// The selected clip's 3D sound at the playhead, in the units the inspector shows: the position as
// direction (degrees, 0 ahead, positive to the right), height (degrees above the ears) and distance
// (metres). The clip stores x/y/z; direction and height keep their last defined value where a
// position leaves them open (on the listener, or straight overhead). `positionKeys` is the clip's
// position keys, shared by the three. `available` is false for a clip that has no audio to place.
struct SpatialClipView
{
    Q_GADGET
    Q_PROPERTY(bool available MEMBER available FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(double direction MEMBER direction FINAL)
    Q_PROPERTY(double height MEMBER height FINAL)
    Q_PROPERTY(double distance MEMBER distance FINAL)
    Q_PROPERTY(double width MEMBER width FINAL)
    Q_PROPERTY(double roomSend MEMBER roomSend FINAL)
    Q_PROPERTY(bool positionKeyed MEMBER positionKeyed FINAL)
    Q_PROPERTY(bool positionKeyHere MEMBER positionKeyHere FINAL)
    Q_PROPERTY(bool widthKeyed MEMBER widthKeyed FINAL)
    Q_PROPERTY(bool widthKeyHere MEMBER widthKeyHere FINAL)
    Q_PROPERTY(bool roomKeyed MEMBER roomKeyed FINAL)
    Q_PROPERTY(bool roomKeyHere MEMBER roomKeyHere FINAL)
    Q_PROPERTY(drift::KeyframeTrackView positionKeys MEMBER positionKeys FINAL)
    Q_PROPERTY(drift::KeyframeTrackView widthKeys MEMBER widthKeys FINAL)
    Q_PROPERTY(drift::KeyframeTrackView roomKeys MEMBER roomKeys FINAL)
    Q_PROPERTY(bool orbit MEMBER orbit FINAL)
    Q_PROPERTY(double orbitSecondsPerTurn MEMBER orbitSecondsPerTurn FINAL)
    Q_PROPERTY(bool orbitClockwise MEMBER orbitClockwise FINAL)
public:
    bool available = false;
    bool enabled = false;
    double direction = 0.0;
    double height = 0.0;
    double distance = 1.0;
    double width = 30.0;
    double roomSend = 1.0;
    bool positionKeyed = false;
    bool positionKeyHere = false;
    bool widthKeyed = false;
    bool widthKeyHere = false;
    bool roomKeyed = false;
    bool roomKeyHere = false;
    drift::KeyframeTrackView positionKeys;
    drift::KeyframeTrackView widthKeys;
    drift::KeyframeTrackView roomKeys;
    bool orbit = false;
    double orbitSecondsPerTurn = 8.0;
    bool orbitClockwise = true;
    bool operator==(const SpatialClipView &) const = default;
};

// What an edit of a clip's 3D sound changes; only the set members are touched. Position is either
// x/y/z in metres or direction/height/distance (degrees, degrees, metres), never both.
struct SpatialPatch
{
    std::optional<bool> enabled;
    std::optional<double> x;
    std::optional<double> y;
    std::optional<double> z;
    std::optional<double> direction;
    std::optional<double> height;
    std::optional<double> distance;
    std::optional<double> width;
    std::optional<double> roomSend;
    std::optional<bool> orbitEnabled;
    std::optional<double> orbitSecondsPerTurn;
    std::optional<bool> orbitClockwise;
    std::optional<double> orbitPhaseDegrees;
};
