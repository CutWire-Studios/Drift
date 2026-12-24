#pragma once

#include "core/project/Project.h"
#include "core/base/Time.h"

#include <QSet>

#include <optional>
#include <vector>

namespace drift {

// Length given to a still image, or any clip without a usable source length. Set from
// PreferencesController (timeline/stillDurationSeconds); 5 s until then.
TimeUs imageClipDurationUs();
void setImageClipDurationUs(TimeUs duration);

constexpr TimeUs kTextClipDurationUs = 5 * kUsPerSecond;
constexpr TimeUs kSubtitleClipDurationUs = 30 * kUsPerSecond;
constexpr TimeUs kSnapThresholdUs = 150'000;

// One project frame: the shortest clip, split half or trim a user can make. fps <= 0 falls back to 120.
TimeUs minClipDurationUs(double fps);

// Every time an edge can snap to, sorted and deduplicated. Built once and reused: snapTime()
// below collects the same set from scratch on every call, which is two entries per clip in the
// project, allocated and linearly scanned for each step of a drag.
struct SnapTargets {
    std::vector<TimeUs> sorted;

    // `excludeClipId`, when set, leaves that clip's own two edges out. A clip being dragged is
    // still sitting at its old position in the model, so without this a short drag snaps
    // straight back to where it started.
    void build(const Project &project, TimeUs playheadUs, const QList<TimeUs> &extraTargets,
               const QString &excludeClipId = {}, bool includePlayhead = true);
    bool isEmpty() const { return sorted.empty(); }
};

// Nearest target within thresholdUs, else `time` unchanged. O(log n).
TimeUs snapTimeTo(const SnapTargets &targets, TimeUs time, bool snapEnabled,
                  TimeUs thresholdUs = kSnapThresholdUs);

// `extraTargets` are additional snap positions supplied by the caller — currently the
// detected beat grid, which is analysis state rather than something the project stores.
// Core never learns what a beat is; it just snaps to whatever times it is handed.
//
// Convenience form for the callers that snap exactly once; a drag should build a SnapTargets
// up front and call snapTimeTo() instead.
TimeUs snapTime(const Project &project, TimeUs time, bool snapEnabled, TimeUs playheadUs,
                const QList<TimeUs> &extraTargets = {}, const QString &excludeClipId = {},
                TimeUs thresholdUs = kSnapThresholdUs);

TimeUs resolveClipStart(const Project &project, const Track &track, int excludeClipIndex,
                        TimeUs desiredStart, TimeUs duration, bool snapEnabled, TimeUs playheadUs,
                        const QList<TimeUs> &extraTargets = {});

// Push `desiredStart` forward until [start, start+duration) does not intersect any clip on
// `track` whose id is not in `excludeIds`. Abutting (end == next start) is allowed.
TimeUs clampClipStartNoOverlap(const Track &track, const QSet<QString> &excludeIds,
                               TimeUs desiredStart, TimeUs duration);

// Where a moved clip lands when overlap is off. A clip that starts inside another is pushed past
// it; one that runs into a clip from the left is placed against that clip's left edge instead.
// Returns -1 when that left-hand slot has no room.
TimeUs placeClipStartNoOverlap(const Track &track, const QSet<QString> &excludeIds,
                               TimeUs desiredStart, TimeUs duration);

struct PlacedSpan
{
    const Track *track = nullptr;
    TimeUs start = 0;
    TimeUs duration = 0;
};

// One shift that applies placeClipStartNoOverlap to a group moving together, or nullopt when
// there is no room for the whole group.
std::optional<TimeUs> groupShiftNoOverlap(const QList<PlacedSpan> &spans,
                                          const QSet<QString> &excludeIds);

// Cap a left-edge extend so it cannot cross into clips that currently end at/before
// `currentStart`. Already-overlapping clips are ignored (toggle must not un-overlap).
TimeUs clampClipStartAgainstLeftNeighbors(const Track &track, const QSet<QString> &excludeIds,
                                          TimeUs currentStart, TimeUs desiredStart);

// Cap a right-edge extend so it cannot cross into clips that currently start at/after
// `currentEnd`. Already-overlapping clips are ignored.
TimeUs clampClipEndNoOverlap(const Track &track, const QSet<QString> &excludeIds, TimeUs currentEnd,
                             TimeUs desiredEnd);

struct ClipRef
{
    int trackIndex = -1;
    int clipIndex = -1;
};

TrackType trackTypeForClipType(ClipType type);

int defaultTrackForClipType(const Project &project, ClipType type);

// Indices of the nested adjustment lanes attached to `parentIndex`, in track order (topmost
// first, which is also the order their effects apply in). Lanes are kept immediately above their
// parent, but `parentTrackId` is what actually binds them, so this scans by id rather than
// trusting the layout to be intact.
QList<int> adjustmentLaneIndexes(const Project &project, int parentIndex);

// Inverse: the track a lane is nested in, or -1 if `laneIndex` is not a lane.
int adjustmentLaneParentIndex(const Project &project, int laneIndex);

// Index of a nested lane on `parentIndex` that holds `kind` and has no clip overlapping
// [startUs, startUs + durationUs), minting one when every existing lane is occupied over that
// span. -1 when `parentIndex` is out of range or is itself an adjustment track (nesting a lane
// inside a lane would give it two scopes at once).
//
// A lane holds one kind: a row mixing video and audio adjustments would have no unambiguous
// colour or inspector. An empty lane takes anything. INSERTS TRACKS.
//
// `visibleOnly` skips hidden lanes, so the returned one is never a lane the user has hidden.
int ensureAdjustmentLane(Project &project, int parentIndex, AdjustmentKind kind, TimeUs startUs,
                         TimeUs durationUs, bool visibleOnly = false);

// A mask paired with the id of the adjustment clip carrying it. The compositor needs the id: the
// reader pool keys its cursor by stream id, so a mask's media must not decode under the host
// clip's id or the two fight over one cursor.
struct LaneMask
{
    Mask mask;
    QString adjustmentId;
    // Where the carrying adjustment starts, for a media mask on MaskMediaTimeBase::Adjustment.
    TimeUs adjustmentStartUs = 0;
    // The adjustment's srcIn: how far into its span a split or head-trim has moved it.
    TimeUs adjustmentSrcInUs = 0;
};

// The time that decides which lane adjustments apply to `hostClipId`: `timelineUs`, held inside
// the clip's own span during a transition, which draws the clip past its edges. Keyframes still run on the real time.
TimeUs laneTimeForHost(const Project &project, int trackIndex, TimeUs timelineUs, const QString &hostClipId);

// Every Mask-kind lane adjustment on `trackIndex` covering `timelineUs`, in stack order — lane
// order first (lanes are listed parent-first, which is the order they were created in), then clip
// order within a lane. One pinned to a clip (linkedClipId) masks only `hostClipId`; an unpinned
// one masks whatever the track shows at that time.
QList<LaneMask> laneMasksAt(const Project &project, int trackIndex, TimeUs timelineUs,
                            const QString &hostClipId);

// The Mask-kind adjustments pinned to clips[clipIndex], as (trackIndex, clipIndex) pairs.
QList<ClipRef> linkedMaskAdjustments(const Project &project, int trackIndex, int clipIndex);

// Pin `mask` to clips[clipIndex] as a Mask-kind adjustment on one of `trackIndex`'s lanes,
// replacing whatever mask was pinned there. A mask with shape None removes the pin instead.
//
// This is the only way a mask reaches a media clip: Clip::mask is meaningful on adjustment clips
// alone. INSERTS TRACKS, so any index held across the call goes stale.
void setLinkedMask(Project &project, int trackIndex, int clipIndex, const Mask &mask);

// Pin `mask` as an *additional* Mask-kind adjustment on clips[clipIndex], stacking on whatever is
// already pinned there instead of replacing it — which is what dropping a second mask onto a clip
// means. Returns the new adjustment's position, or a null ClipRef when the mask would not
// contribute. INSERTS TRACKS.
ClipRef addLinkedMask(Project &project, int trackIndex, int clipIndex, const Mask &mask);

// The Shape picker's choices, "original" first. Ids are what Mask::cropShape stores.
QStringList clipShapeIds();

// The mask for picker shape `id` on a host whose frame is hostW x hostH px: circle, square and
// the regular polygons are centred and sized from the shorter side, ellipse fills the frame.
// Intersect, so it cuts whatever the other masks left. Shape None for "original" or an unknown id.
Mask clipShapeMask(const QString &id, double hostW, double hostH);

// The picker shape pinned to clips[clipIndex] ("original" when none). Reads Mask::cropShape.
QString linkedClipShape(const Project &project, int trackIndex, int clipIndex);

// Replaces the clip's picker mask with shape `id` (one per clip), sized from its frame at the
// clip's start; "original" removes only that mask. The new mask spans the whole clip on a visible
// mask lane. INSERTS TRACKS.
void setLinkedClipShape(Project &project, int trackIndex, int clipIndex, const QString &id);

// Re-home every lane adjustment (mask or effect) pinned to `hostClipId` onto the lanes of the track
// the host clip now sits on, dropping lanes it empties. A host moved to another track leaves its
// pinned adjustments scoped to the old one, where they no longer apply to it. INSERTS TRACKS.
void moveLinkedAdjustmentsToHostTrack(Project &project, const QString &hostClipId);

// An unlinked Mask adjustment on one of `trackIndex`'s lanes, spanning [startUs, +durationUs).
// Pinned to nothing, so its edges stay draggable and it masks whatever the track shows over that
// span rather than one clip. `trackIndex` must be a track that can carry lanes. INSERTS TRACKS.
ClipRef addLaneMask(Project &project, int trackIndex, const Mask &mask, TimeUs startUs,
                    TimeUs durationUs);

// Drop the mask adjustments pinned to clips[clipIndex]. `mediaOnly` keeps parametric masks, which
// is what a multicam switch wants: a matte describes the camera it was traced from, but a
// geometric mask is treatment like the transform.
void clearLinkedMasks(Project &project, int trackIndex, int clipIndex, bool mediaOnly = false);

// Moves a mask still sitting directly on a media clip onto an adjustment linked to it. The v4->v5
// counterpart of hoistClipEffectsToAdjustmentLanes, and load-only: unlike effects, nothing writes
// Clip::mask on a media clip any more. INSERTS TRACKS.
void migrateClipMasksToAdjustmentLanes(Project &project);

// Moves any effect stack still sitting directly on a media clip onto an adjustment linked to it,
// in one of its track's nested lanes, minting lanes as needed.
//
// This is the single invariant the whole adjustment model rests on: a stack lives on an
// adjustment, never on a clip, so there are never two places holding one that can disagree about
// what the clip has. Running it centrally is what lets effect templates, the Premiere importer
// and project load all keep writing clip.effects the straightforward way.
//
// Idempotent, and a no-op once no clip holds a stack. INSERTS TRACKS, so any index held across
// the call goes stale — callers address tracks by id around it.
void hoistClipEffectsToAdjustmentLanes(Project &project);

// Moves any ClipType::Adjustment clip still sitting on a video track onto a standalone
// adjustment track at the same depth, which is the z-position it already had — so this is
// visually lossless.
//
// Shared by v3 project load and the Premiere importer, which both produce the older shape where
// an adjustment was just a clip squatting on a video track. INSERTS TRACKS.
void liftAdjustmentClipsToOwnTracks(Project &project);

// Transform layers. A Range track at index T covers the non-lane tracks with index in (T, E],
// where E is its spanEndTrackId (a lane named as the end resolves to its parent). Lanes ride with
// their parent. Audio tracks and standalone effect adjustments inside the range are not moved;
// Range tracks inside it nest, their own parent composing outer × inner.

// E, or -1 when the layer covers nothing (no end, a missing end, or an end at or above it).
int transformSpanEndIndex(const QList<Track> &tracks, int layerIndex);

// True for the tracks a transform layer moves: video, text, subtitle and graphic tracks.
bool isTransformableTrack(const Track &track);

// The transformable tracks the layer at `layerIndex` covers, top to bottom.
QList<int> transformSpanTrackIndexes(const QList<Track> &tracks, int layerIndex);

// The Range tracks covering `trackIndex` (a lane counts as its parent), outermost first.
QList<int> transformLayersCovering(const QList<Track> &tracks, int trackIndex);

// Inserts an empty Range track at `index` spanning to `spanEndTrackId`; returns `index`.
int insertTransformTrack(QList<Track> &tracks, int index, const QString &spanEndTrackId);

// An identity transform clip over [startUs, startUs + durationUs).
Clip makeTransformClip(TimeUs startUs, TimeUs durationUs);

// Keeps transform layers well formed after any edit. Range tracks hold only Transform clips and
// Transform clips live only on Range tracks (strays are lifted onto a track of their own, never
// dropped); Transform clips are never pinned; a lane named as a span end resolves to its parent.
// A span end that no longer exists moves up to the nearest track that `before` shows inside the
// span and still exists, or is cleared when there is none or no `before` to ask. Ids must exist.
void normalizeTransformLayers(QList<Track> &tracks, const QList<Track> *before = nullptr);

// The scene camera. A Camera track holds Camera clips, and those clips drive the one viewpoint the
// whole sequence is seen through (engine/render3d/scene/SceneCamera3d.h) — it covers no span and flattens nothing,
// so unlike a transform layer its position among the tracks does not matter.

// Index of the sequence's camera track, or -1. normalizeCameraLayers keeps there being at most one.
int cameraTrackIndex(const QList<Track> &tracks);

// True for a Camera adjustment clip.
bool isCameraClip(const Clip &clip);

// Inserts an empty Camera track at the top and returns its index. Top because the camera belongs to
// the scene rather than to the tracks around it, so the usual "what is above me" reading does not
// apply, and the top is where it stays out of the way of the stack it is filming.
int insertCameraTrack(QList<Track> &tracks);

// A camera clip at rest — the default viewpoint — over [startUs, startUs + durationUs).
Clip makeCameraClip(TimeUs startUs, TimeUs durationUs);

// The camera at `timelineUs`, or nothing when no enabled camera clip covers it. Several clips on the track
// cannot overlap, so the first match wins; this is what gives camera cuts.
const Clip *cameraClipAt(const QList<Track> &tracks, TimeUs timelineUs);

// Keeps the camera track well formed after any edit: at most one per sequence (the clips of any
// extras move onto the first, and the emptied tracks go), only Camera clips on it (strays are
// lifted onto a track of their own, never dropped), no Camera clip anywhere else (strays move onto
// the camera track, creating it when the sequence has none), and no span or parent on the track.
void normalizeCameraLayers(QList<Track> &tracks);

// Scene lights. A Light track holds Light and Environment clips, which light the 3D content of the whole sequence
// (engine/render3d/scene/SceneLights.h). It covers no span and flattens nothing, and lights add up,
// so there may be several tracks and overlapping clips on different ones. The topmost lights are
// the ones kept when more are active than the renderer takes.

// True for a Light adjustment clip.
bool isLightClip(const Clip &clip);
// True for an Environment adjustment clip.
bool isEnvironmentClip(const Clip &clip);

// Inserts an empty Light track at the top and returns its index.
int insertLightTrack(QList<Track> &tracks);

// A light in its rest pose over [startUs, startUs + durationUs): beside, above and in front of the
// canvas, aimed at its centre.
Clip makeLightClip(TimeUs startUs, TimeUs durationUs);
// The studio rig over [startUs, startUs + durationUs).
Clip makeEnvironmentClip(TimeUs startUs, TimeUs durationUs);

// Keeps light tracks well formed after any edit: only Light and Environment clips on them (strays are
// lifted onto a track of their own, never dropped), none of those anywhere else (strays get a light track, or
// their own track becomes one when it holds nothing else), no pins, and no span or parent.
void normalizeLightLayers(QList<Track> &tracks);

int ensureTrackForClipType(Project &project, ClipType type, bool insertAtTop = false);

// Picks a track of the right type whose span at [startUs, startUs+durationUs) is free, creating one
// when every candidate is busy. Use this for clips that share a track type with other kinds —
// graphics all land on the shape lane — so a second one at the same time stacks instead of being
// pushed down the timeline.
int ensureFreeTrackForClipType(Project &project, ClipType type, TimeUs startUs, TimeUs durationUs,
                               bool insertAtTop = false);

// Always prepends a fresh track (multiple tracks of the same type are allowed).
int insertTrackAtTopForClipType(Project &project, ClipType type);

// Inserts a fresh track directly above `trackIndex` (index 0 is the topmost track), pushing that
// track and everything below it down one. Returns the new track's index.
int insertTrackAboveForClipType(Project &project, int trackIndex, ClipType type);

TimeUs clipDurationForAsset(const MediaAsset *asset);

TimeUs sourceDurationForClip(const Project &project, const Clip &clip);

// Split `head` at `offset` from its timeline start into head + tail (same reverse/speed).
// Caller assigns `tail.id`. Returns false if the offset is too close to either end. The cut
// edges get no fade or animation; the outer ones are kept, clamped to each half.
bool splitClipAtOffset(Clip &head, Clip &tail, TimeUs offset, double fps = 0);
// Same, with the minimum half length the caller chooses (splitClipAtOffset uses
// one frame). Word-level cutting needs pieces shorter than an interactive split allows.
bool splitClipAtOffsetMin(Clip &head, Clip &tail, TimeUs offset, TimeUs minEdgeUs);

// The name for the new piece of an interactive split of a clip named `name` on `track`: the
// base name (without a trailing " (N)") plus the next free " (N)" on that track, starting at 2,
// so the two halves can be told apart. A trailing number of 1000 or more is part of the name
// ("Trip (2018)"), not a piece number. An empty name stays empty. Not for subtitle clips: the
// split itself names each half from its cues.
QString nextSplitPieceName(const Track &track, const QString &name);

// Ripple edits (agent ops). Tracks joined, directly or through other tracks, by a linked pair of
// clips (tight or loose) ripple together as one group, so linked audio never drifts from its
// video and nothing a ripple moves lands on a clip that stayed. Adjustment tracks are never in a
// group: pinned adjustments follow their clip in the edit's normalisation.
QSet<int> rippleTrackGroup(const Project &project, int trackIndex);

// Moves every clip on `tracks` that starts at or after `fromUs` (and is not in `exclude`) by
// `deltaUs`, once, together with any clip on those tracks linked to a moved one that starts
// earlier (a J-cut, or a loose partner). A clip moved left stops at 0; `clamped` is then set,
// since it no longer keeps its offset, and `clampedId` names the first such clip. Returns the
// moved ids. Callers check the result with
// rippleCollision.
QStringList rippleTracks(Project &project, const QSet<int> &tracks, TimeUs fromUs, TimeUs deltaUs,
                         const QSet<QString> &exclude = {}, bool *clamped = nullptr, QString *clampedId = nullptr);

// Moves the clips on `tracks` that start within [fromUs, toUs) (and are not in `exclude`) by
// `deltaUs`, once, together with any clip on those tracks linked to a moved one (outside the
// window or not, unless excluded). For reordering: the clips between a clip's old and new place
// make room or close up. `clamped` and `clampedId` as for rippleTracks. Returns the moved ids.
QStringList shiftWindow(Project &project, const QSet<int> &tracks, TimeUs fromUs, TimeUs toUs, TimeUs deltaUs,
                        const QSet<QString> &exclude = {}, bool *clamped = nullptr, QString *clampedId = nullptr);

// Moves a clip and everything linked to it (on any track; adjustment tracks aside) by `deltaUs`.
// Returns the moved ids.
QStringList shiftClipWithLinks(Project &project, const QString &clipId, TimeUs deltaUs, bool *clamped = nullptr,
                               QString *clampedId = nullptr);

// The id of a clip on `tracks` that overlaps another one in `after` though the two did not
// overlap in `before` (a ripple pushed one onto the other), or empty. Adjustment tracks are
// skipped; tracks are matched by index, so the edit must not have added or removed any.
QString rippleCollision(const Project &before, const Project &after, const QSet<int> &tracks);

// A time range that was cleared on one track, to be closed by closeRippleRanges.
struct RippleRange
{
    int track = -1;
    TimeUs start = 0;
    TimeUs end = 0;
};

// Closes cleared ranges: the ranges on the tracks of each group are merged, and each merged range
// closes once for the whole group, latest first. Groups come from `groupSource` when given (the
// project before the clips were removed, so a link held only by a removed clip still joins its
// tracks). Refuses, changing nothing and setting `blocker` to the clip in the way, when a clip on
// a group track overlaps a range to close, when closing would push a clip onto another, or when a
// clip would have to move before 0.
bool closeRippleRanges(Project &project, const QList<RippleRange> &ranges, QString *blocker = nullptr,
                       QStringList *moved = nullptr, const Project *groupSource = nullptr);

// Why a track did not close an all-tracks gap.
struct GapTrackSkip
{
    int track = -1;
    QString reason;  // "clip_in_gap", "locked", "linked"
    QString blocker; // the clip in the way (empty for "locked")
};

struct EmptyTracksGapClose
{
    QList<int> movedTracks;      // tracks on which a clip moved
    QList<GapTrackSkip> skipped; // tracks with something after the gap that stayed
    QStringList moved;           // clip ids
};

// Closes [startUs, endUs) by its full width on every track that is empty over it. Tracks joined by
// linked clips (rippleTrackGroup) close together or not at all. A group with a locked track, or a
// clip in the range on any of its tracks, stays. So does a group whose close would push a linked
// clip onto another or before 0 ("linked"). A free-standing adjustment track (a transform or
// camera layer, an all-below adjustment track) is a group of its own. Only its unpinned clips
// count and move; pinned adjustments follow their clip when the edit is normalised. Nested effect
// lanes belong to no group: a pinned lane clip follows its parent clip, and a free (unpinned)
// lane clip stays where it is, as in closeGap and the ripple ops. Returns false, and changes nothing, when originTrack's group
// cannot close; `originSkip` then says why.
bool closeGapOnEmptyTracks(Project &project, int originTrack, TimeUs startUs, TimeUs endUs,
                           EmptyTracksGapClose *result, GapTrackSkip *originSkip = nullptr);


// Repoint `dst` at the media `src` carries while keeping dst's timeline placement. The source
// time is read from `src` at dst's timeline start, so the two stay in timeline sync — which is
// what makes a multicam switch land on the frame the angle was showing at that moment.
//
// dst's transform, effects, fades and opacity are deliberately left alone: switching camera
// changes which pixels arrive, not the treatment applied to them. `srcMediaDurationUs` bounds
// the new source range; dst's timeline duration shrinks if the media runs out before its slot
// does.
void retargetClipToSource(Clip &dst, const Clip &src, TimeUs srcMediaDurationUs);

// Slip: shows another stretch of the source in the same slot. The clip's start, length, speed,
// ramp, fades and keyframes stay; only the source range [srcIn, srcOut] moves.
// slipLimits gives the source-time deltas the range can take inside [0, mediaDurationUs]
// (min <= 0 <= max). A looped clip has no limit: its range stays and slipping shifts where the
// repeat starts (loopOffsetUs), so the picture moves the same way.
struct SlipLimits
{
    TimeUs minUs = 0;
    TimeUs maxUs = 0;
};
SlipLimits slipLimits(const Clip &clip, TimeUs mediaDurationUs);
// Applies an in-range delta (callers clamp with slipLimits). Positive = later in the media,
// whatever the clip's direction.
void slipClipSource(Clip &clip, TimeUs sourceDeltaUs);

// True when `left` ends where `right` begins, shares media + reverse/speed, and source ranges abut.
bool clipsCanMerge(const Clip &left, const Clip &right);

// Merge abutting clips. Keeps left transforms/effects; takes right's fade-out.
Clip mergeClips(const Clip &left, const Clip &right);

// True for two or more clips that are all Subtitle clips. Gaps and overlaps are allowed.
bool subtitleClipsCanMerge(const QList<Clip> &clips);

// Merge subtitle clips into one spanning the earliest start to the latest end. Keeps the earliest
// clip's id, style, transform and effects; every cue is rebased onto the merged clip's start.
Clip mergeSubtitleClips(QList<Clip> clips);

// Media identity a generated subtitle cue is tied to (SubtitleCue::source): the asset id, or the
// path for a clip without one. Keyed by media rather than clip id so the link survives splits and
// covers both halves of a linked A/V pair.
QString subtitleSourceKey(const Clip &clip);

// Keeps generated captions on their words after media clips were retimed (speed, speed curve,
// reverse). For every video/audio clip whose timing differs between `before` and `project`, cues
// tied to its media that sat inside its old span are mapped old timeline -> source -> new
// timeline, and a subtitle clip edge inside that span moves with it. `replaced` maps the id of a
// clip that was swapped out to the id of the clip that took its place. A subtitle clip whose edges
// would collapse onto each other is left alone, unless `dropCollapsed` (slip: all its words left the
// window): then its cues are rebased on its old span, the ones that slipped out are dropped, and a
// clip left with no cues is removed.
void retimeLinkedSubtitles(const Project &before, Project &project,
                           const QHash<QString, QString> &replaced = {}, bool dropCollapsed = false);

// Silences every clip in `snap` except `clipId`, so mixing it yields only that clip's sound,
// whatever the tracks' solo state.
void muteAllButClip(Project &snap, const QString &clipId);

// All clips sharing `clip.linkId` (excluding `clip` itself).
QList<ClipRef> linkedPartners(const Project &project, const Clip &clip);

// Mirror timeline/source timing from a linked source clip.
void syncLinkedTiming(Clip &dst, const Clip &src);

// Copy link fields when splitting a linked clip so both halves stay paired.
// Returns the link id assigned to `tail` (empty when `head` was not linked).
QString assignSplitLinkIds(Clip &head, Clip &tail);

// The 100% size of a clip's frame (what scale 1 means), in project px. Media is its own shape fitted
// inside the canvas (rotation and source crop applied), a model its default face size, text,
// subtitles and shapes the box already stored in frameW/frameH, and everything else the canvas.
QSizeF clipFitFrameSize(const Project &project, const Clip &clip);

// Prepares every clip for a canvas resize from `oldWidth`x`oldHeight`.
//
// Clips with no frameW/frameH fall back to the project size at composite time, and an empty
// position means the canvas centre, so they would silently move and rescale themselves to the
// new canvas. This freezes that implicit size and position into explicit values first, then
// shifts stored positions by (-originX, -originY) so the region the user framed stays put.
// Clips are left visually stationary; whatever falls outside the new canvas is
// simply clipped away by the compositor. Every timeline is rebased, and boxes that show a whole
// canvas (clipBoxIsCanvasReferenced) scale with it instead, so nested content holds still too.
void rebaseClipLayout(Project &project, int oldWidth, int oldHeight, int newWidth, int newHeight,
                      double originX, double originY);

// True for boxes whose natural size is the canvas itself: composites and transform layers.
bool clipBoxIsCanvasReferenced(const Clip &clip);

// Multiplies every key's value and tangent height; an empty track stays empty.
void scaleTrackValues(KeyframeTrack<double> &track, double factor);

// A punch on a staged multicam assignment: from `timeUs` until the next cut (or the
// session end), this camera is the one that stays. `cuts` is empty while the session is
// still unedited — every camera stacked, `initialAngle` showing as program.
struct MulticamCut
{
    TimeUs timeUs = 0;
    int angle = 0;
};

struct MulticamInterval
{
    TimeUs startUs = 0;
    TimeUs endUs = 0;
    int angle = 0;
};

enum class MulticamSwitchResult { Applied, NoOp, OutOfRange, TooCloseToEdge };

// Punch `angle` at `atUs` inside `[rangeStart, rangeEnd)`. Empty `cuts` is the unedited
// stack; `initialAngle` is the topmost camera, which is program until the first punch.
MulticamSwitchResult applyMulticamSwitch(QList<MulticamCut> &cuts, TimeUs rangeStart, TimeUs rangeEnd,
                                         int angle, TimeUs atUs, int initialAngle, double fps = 0);

int multicamAngleAt(const QList<MulticamCut> &cuts, TimeUs rangeStart, TimeUs rangeEnd, TimeUs timeUs,
                    int uneditedAngle);

QList<MulticamInterval> multicamIntervals(const QList<MulticamCut> &cuts, TimeUs rangeStart,
                                          TimeUs rangeEnd, int uneditedAngle);

// Intersection of `src` with `[start, end)`. False when that span is empty or shorter than
// one frame. `out` keeps `src`'s id; the caller mints a new one if it needs one.
// Move every clip-relative keyframe on a clip by `delta`. Key times are relative to the clip's
// own start, so a clip that keeps its material but starts somewhere else has to carry its curves
// with it. Keys pushed before the start are dropped.
void shiftClipKeyframes(Clip &clip, TimeUs delta);

// Carry a split tail's curves back onto its own start, keeping the value they held at the cut so
// the animation continues rather than restarting.
void rebaseKeyframesForSplitTail(Clip &tail, TimeUs offset);

// Every distinct time a clip carries a key at, on any of its own curves, sorted and clip-relative.
// The union across properties, so one entry is "there is a keyframe here" — which is what the
// timeline draws a marker for. Covers the same curves shiftClipKeyframes moves, so a key the
// engine would carry with the clip is a key the timeline shows.
QList<TimeUs> clipKeyTimes(const Clip &clip);

bool sliceClipToTimelineRange(const Clip &src, TimeUs start, TimeUs end, Clip &out, double fps = 0);

// A label's base and number: "intro" is ("intro", 1), "intro.3" is ("intro", 3).
QPair<QString, int> splitLabel(const QString &label);
// Whether `label` is `query` or, for an unnumbered query, one of its numbered copies ("query.N").
bool labelMatches(const QString &label, const QString &query);
// Clips new in `after` (ids `before` lacks) whose label a clip that was already there still holds
// take the next free number of that label, so a split or duplicate leaves the original's label
// alone: "intro" -> "intro.2", then "intro.3". A new clip whose label nobody else holds any more
// (a clip replaced by a new one) keeps it. New clips linked to each other (a split A/V pair)
// share one outcome. Returns how many labels changed.
int numberCopiedLabels(const Project &before, Project &after);

} // namespace drift
