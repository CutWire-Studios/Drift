#pragma once

#include "core/effects/BlendMode.h"
#include "core/animation/ClipAnimation.h"
#include "core/effects/Effect.h"
#include "core/animation/FadeShape.h"
#include "core/animation/Keyframe.h"
#include "core/effects/Mask.h"
#include "core/project/media/MediaAsset.h"
#include "core/shapes/ShapeStyle.h"
#include "core/spatial/ClipSpatial.h"
#include "core/animation/SpeedCurve.h"
#include "core/project/SubtitleCue.h"
#include "core/text/TextStyle.h"
#include "core/base/Time.h"
#include "core/tracking/MotionTracker.h"
#include "core/project/sources/CameraLens.h"
#include "core/project/sources/LightSource.h"
#include "core/project/sources/Model3dSource.h"
#include "core/project/sources/ProceduralSource.h"
#include "core/project/sources/PdfSource.h"
#include "core/project/sources/VectorSource.h"

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QMap>
#include <QString>

namespace drift {

// Vector is a Lottie animation or SVG document, Model3d a glTF binary and Pdf a PDF; like Image and Shape
// they have no media file behind their source range, so they are synthetic and unbounded.
// Composite plays a nested timeline (Project::sequenceTracks(sequenceId)) as its source.
// Generator is a built-in synthetic picture (solid, gradient, noise, test pattern, countdown,
// particles); its kind and parameters live in `procedural` (see GeneratorKinds.h).
enum class ClipType { Video, Audio, Image, Text, Subtitle, Shape, Adjustment, Vector, Model3d, Pdf, Composite, Procedural, Generator };

QString clipTypeToString(ClipType type);
ClipType clipTypeFromString(const QString &type);

// Which of an adjustment clip's payload members is the meaningful one. An adjustment carries
// the same `effects` / `audioEffects` / `mask` members every clip has; the kind says which one
// it is for, and drives the inspector tab and timeline tint. Transform is the odd one out: its
// payload is the clip's own transform, applied as a parent to every track its Range track covers.
// Camera is the other odd one: its payload is the clip's transform read as the sequence's shared
// viewpoint (see engine/render3d/scene/SceneCamera3d.h), so it has no pixels of its own and covers no range —
// one camera serves the whole sequence for as long as the clip lasts.
// Light is a scene light: its payload is `light` plus the clip's own position, target and rotation
// (see engine/render3d/scene/SceneLights.h). It has no pixels either and reaches the whole sequence.
// Environment lives on the same tracks and lights the scene from all around: its payload is the
// intensity, rig and rotation in `light`, and `path` for a panorama file.
enum class AdjustmentKind { VideoEffects, AudioEffects, Mask, Transform, Camera, Light, Environment };

QString adjustmentKindToString(AdjustmentKind kind);
AdjustmentKind adjustmentKindFromString(const QString &kind);

// What the scene's Light clips do to a clip with 3D content of its own (model, splat, 3D scene, 3D
// text). Add: they shine on top of the clip's own lights. Replace: they take the place of its own
// lights for as long as any of them is active. An Environment clip takes the place of the surroundings
// in both, and of the clip's own ambient light in Replace.
enum class SceneLighting { Off, Add, Replace };

QString sceneLightingToString(SceneLighting lighting);
SceneLighting sceneLightingFromString(const QString &lighting);

// The curve a model, 3D text or splat puts its scene-lit light through before the sRGB encode, as
// scene:output's tonemap does for a 3D scene. None leaves the light as it is, so white clips.
enum class SceneToneMap { None, Aces, Agx };

QString sceneToneMapToString(SceneToneMap toneMap);
SceneToneMap sceneToneMapFromString(const QString &toneMap);

// The range of Clip::sceneExposure, the same as scene:output's exposure in the graph's Output node.
inline constexpr double kMaxSceneExposure = 8.0;

enum class StabilizeMode { Bake, Keyframes };

QString stabilizeModeToString(StabilizeMode mode);
StabilizeMode stabilizeModeFromString(const QString &mode);

// Transform motion blur: averages sub-frame samples of the clip's own movement over the shutter.
enum class MotionBlurQuality { Auto, Low, High };

QString motionBlurQualityToString(MotionBlurQuality quality);
MotionBlurQuality motionBlurQualityFromString(const QString &quality);

struct ClipMotionBlur
{
    bool enabled = false;
    double shutterAngle = 180.0; // degrees 0..360, centred on the frame
    MotionBlurQuality quality = MotionBlurQuality::Auto;
    bool operator==(const ClipMotionBlur &) const = default;
};

// AutoHeight wraps at the frame width; AutoSize never wraps, its box hugs the text.
enum class TextLayoutMode { FixedBox, AutoHeight, AutoSize };
QString textLayoutModeToString(TextLayoutMode mode);
TextLayoutMode textLayoutModeFromString(const QString &mode);

struct Clip
{
    QString id;
    QString assetId;
    // Shared by linked video/audio companions; empty when unlinked.
    QString linkId;
    // Source video used only for positioning extracted audio tracks in the timeline.
    // Unlike linkId, it does not bind selection, editing or deletion.
    QString sourceVideoClipId;
    // A loose link (created by Link on unrelated clips) moves, splits, selects and deletes
    // together with its partners, and a trim moves their matching edge by the same amount, but
    // it keeps its own duration, speed and fades.
    bool linkLoose = false;
    ClipType type = ClipType::Video;

    // Adjustment clips only.
    AdjustmentKind adjustmentKind = AdjustmentKind::VideoEffects;
    // Id of the media clip this adjustment is pinned to; empty when unlinked. While set, the
    // adjustment's timeline extent mirrors that clip's and its edges are not draggable — the
    // mirroring is enforced centrally so every move/trim/split path keeps it true.
    // Directional, unlike `linkId`, which symmetrically pairs A/V companions.
    QString linkedClipId;
    LightSource light; // only meaningful when adjustmentKind is Light or Environment
    CameraLens lens;   // only meaningful when adjustmentKind is Camera
    // Legacy: older builds could tuck a linked effects layer out of its lane. Kept so those
    // projects round-trip; the timeline always draws lanes now.
    bool hiddenInLane = false;

    // When true, AudioMixer skips this video clip's embedded audio (companion audio track plays it).
    bool suppressEmbeddedAudio = false;
    // 0-based index among the audio streams in `path` (for multi-track video/audio files from OBS, etc.)
    int audioStreamIndex = 0;
    // Stereo balance: -1 hard left, 0 centre, +1 hard right. A balance law rather than a
    // constant-power pan — it attenuates one side and is unity at centre, so the default
    // leaves the mix bit-identical to a project that never set it.
    double pan = 0.0;

    TimeUs timelineStart = 0;
    TimeUs timelineDuration = 0;
    TimeUs srcIn = 0;
    TimeUs srcOut = 0;

    QString name;
    // A user/agent tag that survives renames; empty when unset. A split or duplicate numbers the
    // copy: "intro" -> "intro.2" (numberCopiedLabels).
    QString label;
    // The project-folder script (scripts/x.lua) that produced this clip; empty for a clip the user made.
    // A generated clip is locked in the editor and replaced when its script runs again.
    QString generatedBy;
    QString textContent;
    // Text clips: the role (TextStyle::roles) of individual words, keyed by reading-order word index.
    // A word without an entry follows the style's accent rule.
    QMap<int, int> textWordRoles;
    // Text clips: a Lua script that returns the text for each frame. Empty = textContent is shown as is.
    QString textScript;
    TextStyle textStyle; // meaningful when type == Text or Subtitle
    TextLayoutMode textLayoutMode = TextLayoutMode::FixedBox;
    bool textPaddingInsideBounds = false;
    QList<SubtitleCue> subtitleCues; // only meaningful when type == Subtitle
    ShapeStyle shapeStyle; // only meaningful when type == Shape
    VectorSource vector;   // only meaningful when type == Vector
    Model3dSource model3d; // only meaningful when type == Model3d
    PdfSource pdf;         // only meaningful when type == Pdf
    ProceduralSource procedural; // only meaningful when type == Procedural or Generator (packageId is the kind id)
    // Nested timeline this clip plays: set on a Composite clip and on the Audio companion that
    // "Separate audio" splits off it.
    QString sequenceId;

    QRectF sourceFrame{0, 0, 1, 1};
    // Straighten: degrees the source is turned clockwise about its centre before sourceFrame is cut
    // from it (drift::normalizedSourceAngle). The frame stays in the same normalised space, so a
    // turned picture can leave its corners empty; those render transparent.
    double sourceFrameAngle = 0.0;

    QString path;
    QString thumbnailPath;
    QString filmstripPath;

    // Set on image clips added from the emoji picker. `path` points at a rasterised glyph in the
    // app data cache, which another machine will not have — keeping the sequence lets the load
    // re-render it instead of leaving a broken clip.
    QString emoji;

    BlendMode blendMode = BlendMode::Normal;
    bool preservePitch = true;
    double speed = 1.0; // 1.0 = realtime; >1 faster, <1 slower
    // Variable rate across the clip. When set it supersedes `speed` outright rather than
    // multiplying with it, so there is only ever one number describing the rate at a given
    // moment. The source range stays fixed and the timeline duration is what the ramp derives.
    SpeedCurve speedCurve;
    bool reverse = false; // play source range backward; speed still applies as magnitude
    // Repeat srcIn..srcOut for as long as the clip runs, so timelineDuration is free of the source
    // range rather than derived from it. loopOffsetUs is how far into the range (in playback
    // order, source time, [0, range)) the clip's left edge falls; it is what keeps the picture in
    // place when the left edge is dragged or the clip is split. Video and audio clips only, and
    // ignored on a speed ramp (see loops()).
    bool loop = false;
    TimeUs loopOffsetUs = 0;
    // A disabled clip stays on the timeline but is skipped by preview, playback and export, both
    // picture and sound.
    bool enabled = true;
    bool flipH = false;
    bool flipV = false;
    // Meaningful on a Mask-kind adjustment clip and nowhere else — a media clip's masks live on
    // the adjustments pinned to it, which is what makes them timed, stackable and visible on the
    // timeline. Reach them through drift::laneMasksAt / setLinkedMask, never through this.
    Mask mask;

    // Baked face landmarks driving the face warp effects, written once by the detect job and read
    // back per frame at composite time. Like a matte it covers the detected source range, so it is
    // indexed at (sourceUs - faceTrackSrcOffsetUs).
    QString faceTrackPath;
    TimeUs faceTrackSrcOffsetUs = 0;

    // Estimated depth (DepthSidecar) driving the depth effects. Timestamped in source time, so
    // unlike a matte it needs no offset to be looked up; it only has to be dropped whenever the
    // pixels it was estimated from change.
    QString depthPath;
    // Point/planar trackers analysed on this clip's source. Their samples are in source time.
    QList<MotionTracker> motionTrackers;

    // Stabilize settings, and the ones the last run used. Bake mode renders a new
    // "(stabilized)" bin asset and points the clip at it; keyframe mode writes sparse
    // positionX/Y keys instead. `stabilizing` is transient UI state and is not saved.
    //
    // legacyStabilizePath is only ever read: projects from before stabilized videos were bin
    // assets kept a whole-source render here, and StabilizeController::migrateLegacyClips
    // turns it into an asset on load.
    QString legacyStabilizePath;
    bool stabilizing = false;
    StabilizeMode stabilizeMode = StabilizeMode::Bake;
    int stabilizeSmoothing = 15;
    bool stabilizeTripod = false;
    int stabilizeAppliedSmoothing = -1;
    bool stabilizeAppliedTripod = false;
    StabilizeMode stabilizeAppliedMode = StabilizeMode::Bake;
    // Layout snapshot taken before keyframe stabilize, so Update/Remove can
    // rebuild or restore without stacking offsets on an already-shifted pose. X/Y are the
    // position and W/H the scale (not px) at clip start.
    bool stabilizeHasRestPose = false;
    double stabilizeRestX = 0.0;
    double stabilizeRestY = 0.0;
    double stabilizeRestW = 0.0;
    double stabilizeRestH = 0.0;
    double stabilizeRestRot = 0.0;

    // Fades are edge-relative ramps applied multiplicatively on top of opacity
    // (visual clips) or volume (audio). They auto-follow trims and speed changes.
    TimeUs fadeInUs = 0;
    TimeUs fadeOutUs = 0;
    FadeCurve fadeInCurve = FadeCurve::Smooth;
    FadeShape fadeInShape; // read when fadeInCurve is Custom or Bezier
    FadeCurve fadeOutCurve = FadeCurve::Smooth;
    FadeShape fadeOutShape; // read when fadeOutCurve is Custom or Bezier
    // Audio-only edge ramps: the de-click at cut points made by remove_silence, cut_words and
    // keep_ranges. Unlike fadeInUs/fadeOutUs they never touch opacity, so a cut in a talking-head
    // clip doesn't flash the picture.
    TimeUs audioFadeInUs = 0;
    TimeUs audioFadeOutUs = 0;

    // Body intro/outro (whole-clip transform motion). Independent of the fades above.
    ClipAnimation animIn;
    ClipAnimation animOut;

    // Layout on the project canvas, in project pixels with the canvas top-left as origin and y down.
    // A clip is a frame (frameW x frameH, its 100% size) placed by its anchor: positionX/Y is where
    // the anchor lands on the canvas and scaleX/Y resizes the frame about it. Empty positionX/Y
    // means the canvas centre and empty scaleX/Y means 1. frameW/frameH of 0 means the canvas size;
    // media gets its fitted size, text and shapes their box, so animating scale never changes the
    // box a text clip wraps in. The unrotated box on the canvas is
    // (frameW * scaleX, frameH * scaleY) with its top-left at position - anchor * scale.
    KeyframeTrack<double> opacity;
    KeyframeTrack<double> positionX;
    KeyframeTrack<double> positionY;
    KeyframeTrack<double> scaleX;
    KeyframeTrack<double> scaleY;
    double frameW = 0.0;
    double frameH = 0.0;
    KeyframeTrack<double> rotation;
    // 3D pose on top of the layout (see engine/render3d/scene/ClipTransform3d.h for the world:
    // After Effects style, origin at the canvas top-left, y down, +z away from the viewer).
    // layer3d is the inspector's "3D layer" switch: on whenever any of the pose tracks has data, and
    // switching it off clears them, so a flat clip never carries a pose. It can also be on with all
    // of them empty. Empty tracks mean 0 for the rotations and depth, and the default for the
    // project height (defaultClipPerspective) for the eye distance. positionZ is the layer's depth,
    // + away from the viewer.
    //
    // The anchor point is the pivot of scale and of every rotation, in 2D and 3D, in frame pixels
    // from the frame's top-left corner (unscaled; anchorZ out of its plane, + away). An empty
    // anchorX/anchorY means that axis sits at the frame centre, so the default pivot follows the
    // frame size; setting a key pins it to a fixed offset from the corner.
    bool layer3d = false;
    KeyframeTrack<double> rotationX;
    KeyframeTrack<double> rotationY;
    KeyframeTrack<double> positionZ;
    KeyframeTrack<double> perspective;
    KeyframeTrack<double> anchorX;
    KeyframeTrack<double> anchorY;
    KeyframeTrack<double> anchorZ;
    // Let depth decide what covers what, for this clip, instead of the track order that normally
    // does. Off by default, and ignored unless layer3d is on: without a 3D pose there is no depth
    // to sort by. Only clips that opt in take part — one at a depth behind an opted-in clip still
    // draws over it if its track is higher, which is what keeps the usual compositing rules
    // intact for everything else on the timeline.
    bool depthOcclude = false;
    // The scene camera does not move this clip, so it stays put as the camera moves. Transform
    // layers still apply. Works on flat clips too, which the camera otherwise shifts and scales.
    bool ignoreCamera = false;
    // Clips with 3D content only. Off here and in the file, so projects from before scene lights
    // look the same; new clips are given their own setting where they are created.
    SceneLighting sceneLighting = SceneLighting::Off;
    // Models, 3D text and splats, and only while scene lights reach them: a 3D scene chooses its own in
    // scene:output. None and 1 here and in the file, so a clip lit before they existed keeps its look;
    // new clips start with Aces where they are created. The exposure multiplies the light, 0 to 8.
    SceneToneMap sceneToneMap = SceneToneMap::None;
    double sceneExposure = 1.0;
    // Whether the clip throws shadows onto other clips lit by the scene's lights.
    bool castShadow = true;
    ClipMotionBlur motionBlur;
    // Camera and Light clips (see engine/render3d/scene/SceneCamera3d.h): the clip turns to face its
    // point of interest, which is stored in anchorX/Y/Z. The rotation tracks then offset that aim.
    bool aimAtTarget = false;
    // Discrete pixel-orientation correction (0/90/180/270), applied losslessly at decode time —
    // distinct from `rotation` above, which is a free decorative spin effect. Relative, not
    // absolute: added on top of whatever display-matrix rotation the file actually being decoded
    // carries. That is what lets one value stay right across every file a clip can read from —
    // the original, a reverse proxy (tag preserved) or a stabilized render (autorotated pixels,
    // tag dropped). 0 = show the file as its own tag says.
    int rotationCorrection = 0;
    KeyframeTrack<double> volume;
    QList<Effect> effects;
    QList<Effect> audioEffects; // libavfilter chains applied to this clip's audio in the mixer
    // Whether reverb and echo tails ring on past the clip's end. Off, they stop dead with it.
    bool audioEffectsRing = true;
    // Plays the clip without its own audioEffects; those of a lane adjustment still apply.
    bool audioEffectsBypassed = false;
    ClipSpatial spatial;
    // A placeholder for a clip of a type (or adjustment kind) this build does not know: the clip's JSON
    // as its file has it, written back on save. `type` is then only one its track accepts; the clip is
    // disabled, and locked through generatedBy. Empty for every other clip.
    QJsonObject unsupported;

    TimeUs timelineEnd() const { return timelineStart + timelineDuration; }

    double effectiveSpeed() const { return speed <= 0.0 ? 1.0 : speed; }

    TimeUs sourceSpanUs() const
    {
        return static_cast<TimeUs>(llround(static_cast<double>(timelineDuration) * effectiveSpeed()));
    }

    TimeUs sourceDeltaForTimelineDelta(TimeUs timelineDelta) const
    {
        return static_cast<TimeUs>(llround(static_cast<double>(timelineDelta) * effectiveSpeed()));
    }

    bool hasSpeedCurve() const { return !speedCurve.isEmpty(); }

    bool loops() const
    {
        return loop && (type == ClipType::Video || type == ClipType::Audio) && !hasSpeedCurve() && srcOut > srcIn;
    }

    // Timeline length of one pass through srcIn..srcOut.
    TimeUs loopPeriodUs() const
    {
        return qMax(TimeUs{1}, static_cast<TimeUs>(llround(static_cast<double>(srcOut - srcIn) / effectiveSpeed())));
    }

    // Offset into the range, in playback order, reached `rel` after the left edge. Wraps either way.
    TimeUs loopedSourceOffset(TimeUs rel) const
    {
        const TimeUs range = srcOut - srcIn;
        const TimeUs offset = (loopOffsetUs + sourceDeltaForTimelineDelta(rel)) % range;
        return offset < 0 ? offset + range : offset;
    }

    TimeUs timelineToSourceUs(TimeUs timelineUs) const
    {
        if (loops()) {
            const TimeUs offset = loopedSourceOffset(qBound(TimeUs{0}, timelineUs - timelineStart, timelineDuration));
            return reverse ? srcOut - offset : srcIn + offset;
        }
        const TimeUs rel = qBound(TimeUs{0}, timelineUs - timelineStart, timelineDuration);
        const TimeUs offset =
            hasSpeedCurve() ? speedCurve.sourceOffsetForTimelineOffset(rel, srcOut - srcIn)
                            : sourceDeltaForTimelineDelta(rel);
        if (!reverse)
            return srcIn + offset;

        if (srcOut <= srcIn)
            return srcIn;
        const TimeUs range = srcOut - srcIn;
        return srcOut - qMin(offset, range);
    }

    // Constant-speed mapping that keeps going past either end of the clip, into the media on
    // either side of its trim: where a transition handle reads from. Ramped clips have no handles,
    // so this ignores the curve.
    TimeUs timelineToSourceUsUnclamped(TimeUs timelineUs) const
    {
        if (loops()) {
            const TimeUs offset = loopedSourceOffset(timelineUs - timelineStart);
            return reverse ? srcOut - offset : srcIn + offset;
        }
        const TimeUs rel = timelineUs - timelineStart;
        const TimeUs offset = static_cast<TimeUs>(llround(static_cast<double>(rel) * effectiveSpeed()));
        return reverse ? srcOut - offset : srcIn + offset;
    }

    // Inverse of timelineToSourceUs relative to timelineStart: source time → clip-local time.
    TimeUs sourceUsToClipLocalUs(TimeUs sourceUs) const
    {
        const TimeUs range = srcOut - srcIn;
        if (range <= 0)
            return 0;
        TimeUs offset = reverse ? (srcOut - sourceUs) : (sourceUs - srcIn);
        offset = qBound(TimeUs{0}, offset, range);
        // A looped clip shows each source moment once per pass; this answers with the first.
        if (loops()) {
            offset = (offset - loopOffsetUs) % range;
            if (offset < 0)
                offset += range;
        }
        if (hasSpeedCurve())
            return speedCurve.timelineOffsetForSourceOffset(offset, range);
        return static_cast<TimeUs>(llround(static_cast<double>(offset) / effectiveSpeed()));
    }

    void syncSrcOutFromSpeed(TimeUs maxSourceUs)
    {
        srcOut = qMin(srcOut, maxSourceUs);
        // The length of a looped clip is the user's, not the range's: a new speed only changes
        // how many passes fit in it.
        if (loops()) {
            loopOffsetUs %= srcOut - srcIn;
            return;
        }
        if (effectiveSpeed() > 0.0) {
            const TimeUs actualSpan = srcOut - srcIn;
            timelineDuration = static_cast<TimeUs>(llround(static_cast<double>(actualSpan) / effectiveSpeed()));
            timelineDuration = qMax(timelineDuration, TimeUs{1});
        }
    }

    // Curved clips invert the scalar relationship: the source range is what the user framed
    // and the ramp decides how long it takes to play.
    void syncDurationFromSpeedCurve()
    {
        if (!hasSpeedCurve())
            return;
        timelineDuration = qMax(speedCurve.retimedDurationUs(srcOut - srcIn), TimeUs{1});
    }

    bool containsTime(TimeUs time) const
    {
        return time >= timelineStart && time < timelineEnd();
    }

    // Whether preview, playback and export draw or play the clip at `time`.
    bool activeAt(TimeUs time) const { return enabled && containsTime(time); }

    // Fade gain in [0,1] at a timeline time, from fadeInUs/fadeOutUs and their per-edge curves.
    // skipIn/skipOut drop that edge's ramp, for an edge an audio transition already shapes.
    double fadeMultiplier(TimeUs timelineUs, bool skipIn = false, bool skipOut = false) const
    {
        const bool useIn = !skipIn && fadeInUs > 0;
        const bool useOut = !skipOut && fadeOutUs > 0;
        if (!useIn && !useOut)
            return 1.0;

        const TimeUs rel = qBound(TimeUs{0}, timelineUs - timelineStart, timelineDuration);
        const TimeUs fromEnd = timelineDuration - rel;

        double in = 1.0;
        if (useIn && rel < fadeInUs)
            in = shapedProgress(static_cast<double>(rel) / static_cast<double>(fadeInUs),
                                fadeInCurve, fadeInShape);

        double out = 1.0;
        if (useOut && fromEnd < fadeOutUs)
            out = shapedProgress(static_cast<double>(fromEnd) / static_cast<double>(fadeOutUs),
                                 fadeOutCurve, fadeOutShape);

        return in * out;
    }

    // Gain from audioFadeInUs/audioFadeOutUs. Clamped at the edges like fadeMultiplier: the mixer
    // times samples by truncated µs, so the first sample of a clip can read as a hair before it.
    double audioEdgeMultiplier(TimeUs timelineUs, bool skipIn = false, bool skipOut = false) const
    {
        if ((audioFadeInUs <= 0 || skipIn) && (audioFadeOutUs <= 0 || skipOut))
            return 1.0;
        const TimeUs rel = qBound(TimeUs{0}, timelineUs - timelineStart, timelineDuration);
        const TimeUs half = qMax<TimeUs>(1, timelineDuration / 2);
        const TimeUs inLen = qMin(audioFadeInUs, half);
        const TimeUs outLen = qMin(audioFadeOutUs, half);
        const TimeUs fromEnd = timelineDuration - rel;
        double gain = 1.0;
        if (!skipIn && inLen > 0 && rel < inLen)
            gain *= shapedProgress(static_cast<double>(rel) / static_cast<double>(inLen), FadeCurve::Smooth, {});
        if (!skipOut && outLen > 0 && fromEnd < outLen)
            gain *= shapedProgress(static_cast<double>(fromEnd) / static_cast<double>(outLen), FadeCurve::Smooth, {});
        return gain;
    }
};

// A clip's 2D layout at one instant (see the layout comment in Clip). Anchor is in frame pixels;
// box() is the unrotated rect on the canvas and pivot() the point rotation and scale turn about.
struct ClipLayout
{
    double frameW = 0.0;
    double frameH = 0.0;
    double posX = 0.0;
    double posY = 0.0;
    double scaleX = 1.0;
    double scaleY = 1.0;
    double anchorX = 0.0;
    double anchorY = 0.0;
    double rotation = 0.0;

    QRectF box() const
    {
        return QRectF(posX - anchorX * scaleX, posY - anchorY * scaleY, frameW * scaleX, frameH * scaleY);
    }
    QPointF pivot() const { return QPointF(posX, posY); }
};

// Resolves the empty-track defaults: position = canvas centre, scale = 1, frame = canvas, anchor =
// frame centre. `relative` is clip-relative time, as for the tracks themselves.
ClipLayout clipLayoutAt(const Clip &clip, TimeUs relative, QSizeF canvas);

} // namespace drift
