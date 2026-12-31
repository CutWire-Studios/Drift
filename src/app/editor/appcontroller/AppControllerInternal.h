#pragma once

#include "core/base/Expected.h"
#include "app/editor/AppController.h"
#include "app/editor/AppControllerDetail.h"
#include "app/editor/EffectViews.h"
#include "app/editor/TimelineViews.h"
#include "app/bin/AssetLibrary.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/project/sources/GeneratorKinds.h"

#include "app/mcp/McpDetail.h"
#include "app/editor/TextStyleViews.h"

struct StreamInfo;
struct AnimationPresetEntry;
namespace drift {
struct EffectParamSpec;
struct EffectPresetMeta;
}

QString writeTargetPath(const QUrl &url, const QString &suffix);
QString readTargetPath(const QUrl &url);
QString exportTargetProblem(const QUrl &url, const QString &path);
[[nodiscard]] Expected<> commitWriteTarget(const QString &staged, const QUrl &url, const std::function<bool(qint64, qint64)> &progress);
void discardWriteTarget(const QString &staged, const QUrl &url, bool deleteDestination);
QString exportDisplayName(const QUrl &url);

namespace drift::appcontroller_detail {
using namespace drift::appdetail;
using drift::mcpdetail::findClipById;
using drift::mcpdetail::runBeatAnalysis;
} // namespace drift::appcontroller_detail

namespace drift::appcontroller_detail {

// Bezier handles as [x1, y1, x2, y2]; any other length leaves the shape's handles as they were.
// A Bezier curve always ends up with handles set, so they are written out with the project.
inline drift::FadeShape shapeWithHandles(drift::FadeShape shape, const QVariantList &handles,
                                         bool bezier)
{
    if (handles.size() == 4)
        shape.setHandles(QPointF(handles.at(0).toDouble(), handles.at(1).toDouble()),
                         QPointF(handles.at(2).toDouble(), handles.at(3).toDouble()));
    else if (bezier && !shape.hasHandles())
        shape.setHandles(shape.handle1(), shape.handle2());
    return shape;
}

inline bool sameHandles(const drift::FadeShape &a, const drift::FadeShape &b)
{
    return a.hasHandles() == b.hasHandles() && a.handle1() == b.handle1()
           && a.handle2() == b.handle2();
}

inline QVariantList handlesToVariant(const drift::FadeShape &shape)
{
    return {shape.handle1().x(), shape.handle1().y(), shape.handle2().x(), shape.handle2().y()};
}

inline QList<double> handlesToList(const drift::FadeShape &shape)
{
    return {shape.handle1().x(), shape.handle1().y(), shape.handle2().x(), shape.handle2().y()};
}

// Packages the user brought themselves (an imported .driftfx, or a folder dropped in by hand) live
// under <AppData>/<subdir>; signed addons install to their own roots, and the bundled ones sit
// beside the binary. That location is what the "My effects" chip filters on.
bool isUserPackageDir(const QString &packageDir, const QString &subdir);
// One clip covering the whole of another leaves nothing to cross between them.
bool clipsOverlapCompletely(const drift::Clip &a, const drift::Clip &b);

// Pairs that already overlapped completely in `before` (an older project) are left alone.
bool editCreatesCompleteOverlap(const drift::Project &before, const drift::Project &after);

int findTransitionPartnerIndex(const drift::Track &track, int fromIndex);

bool trackAllowsTransitions(drift::TrackType type);

void syncOverlapTransitionsOnTrack(drift::Track &track);


// A slot value as the plain QML/MCP value: colours as hex, scalars as numbers, vectors as
// [x, y]. The typed {type, value} object form is accepted back too.
QVariant slotValueToVariant(const drift::VectorSlotValue &v);

drift::VectorSlotValue slotValueFromVariant(const QVariant &v, drift::VectorSlotValue::Type hint);

drift::VectorSlotValue::Type slotTypeForSpec(const drift::TextAnimParamSpec &spec);

drift::VectorSlotValue::Type guessSlotType(const QVariant &v);

QList<drift::KeyValueEntry> paramsToEntries(const QMap<QString, drift::VectorSlotValue> &params);

// Entries as the id-keyed map MCP has always written (drift::json::toVariant alone would wrap each value).
QVariantMap entriesToMap(const QList<drift::KeyValueEntry> &entries);

// Typed by the spec when the param is declared, guessed from the value otherwise.
void mergeParamsFromMap(QMap<QString, drift::VectorSlotValue> *params, const QVariantMap &m,
                        const QList<drift::TextAnimParamSpec> &specs);

// The controls a text slot offers for a GLSL animation package: duration (In/Out), period (Loop) and
// ease (In/Out) in front of the package's own parameters; both timing controls when `slot` is empty.
QList<drift::TextAnimParamSpec> shaderAnimationParamSpecs(const AnimationPresetEntry &def, const QString &slot);

QList<drift::TextAnimParamSpec> specsForSlot(const drift::TextAnimationSlot &slot);

extern const char *const kSlotShortcuts[7];

drift::TextAnimationSlotView textAnimationSlotToView(const drift::TextAnimationSlot &slot);

QVariantMap textAnimationSlotViewToVariant(const drift::TextAnimationSlotView &view);

drift::TextAnimationSetView textAnimationSetToView(const drift::TextAnimationSet &set);

QVariantMap textAnimationSetViewToVariant(const drift::TextAnimationSetView &view);

// Partial patch of one slot. Choosing a preset resets its params to the preset's defaults
// (the reveal controls are kept when `keepControls` is set); `animators` makes the slot inline.
void applyTextAnimationSlotPatch(drift::TextAnimationSlot *slot, const QVariantMap &m, bool loop = false);

void applyTextCaretPatch(drift::TextCaret *c, const QVariantMap &m);

void applyTextAnimationSetPatch(drift::TextAnimationSet *set, const QVariantMap &m);

// The legacy animIn/animOut shape: {kind, duration, ease, unit, stagger, order}. Read back from
// the slot for old callers, and accepted as a patch by rebuilding the slot from the kind table.
const QMap<QString, QString> &legacyKindForPreset();

drift::LegacyTextAnimationView legacyTextAnimationToView(const drift::TextAnimationSlot &slot);

drift::ShadingLayerView shadingLayerToView(const drift::TextShadingLayer &layer);

// The layer as MCP and the clip map write it: the view without the keys
// drift::textShadingLayerToJson leaves out for the layer's kind and paint.
QVariantMap shadingLayerViewToVariant(const drift::ShadingLayerView &view);

QJsonObject deepMergeJson(QJsonObject base, const QJsonObject &patch);

void applyTextLayerPatch(drift::TextShadingLayer *layer, const QVariantMap &patch);

// The "layers" (replace the stack) and "layer" (patch one, by id or index) keys a style patch
// may carry. Returns true when either applied.
bool applyLayerStackPatch(QList<drift::TextShadingLayer> &stack, const QVariantMap &m,
                          const drift::TextShadingLayer &fallback);

// Where a new layer of this kind goes: shadows and glows behind, strokes under the fills, fills
// on top — what a user expects to see without reordering.
int naturalLayerIndex(const QList<drift::TextShadingLayer> &layers, drift::TextLayerKind kind);

drift::TextHighlightView textHighlightToView(const drift::TextHighlight &h);
void applyTextHighlightPatch(drift::TextHighlight *highlight, const QVariantMap &m);

drift::WordAccentView wordAccentToView(const drift::WordAccent &a);

// `timelineStart` places the keyframe times on the timeline for the inspector rows and the
// keyframe graph, which read them the same way they read a mask's.
QList<drift::KeyValueEntry> wordRolesToEntries(const QMap<int, int> &roles);
drift::WordRoleView wordRoleToView(const drift::WordRoleStyle &r);
drift::CaptionLayoutView captionLayoutToView(const drift::CaptionLayout &l);
drift::TextSolidView textSolidToView(const drift::TextSolid &s);
drift::TextStyleView textStyleToView(const drift::TextStyle &s, drift::TimeUs timelineStart);

// The style as MCP and the clip map write it: scroll keys only on a scrolling style, keyframes
// only when there are some, layers and slots as their own ...ToVariant write them.
QVariantMap textStyleViewToVariant(const drift::TextStyleView &view);

// The keys of the patch format (what applyTextStylePatch reads) that turn `before` into `after`;
// empty when the views are equal. Nested groups are diffed per key, lists are replaced whole.
QVariantMap textStyleViewPatch(const drift::TextStyleView &before, const drift::TextStyleView &after);
QVariantMap shadingLayerViewPatch(const drift::ShadingLayerView &before, const drift::ShadingLayerView &after);
QVariantMap textAnimationSlotViewPatch(const drift::TextAnimationSlotView &before,
                                       const drift::TextAnimationSlotView &after);

QVariant vectorSlotValueToVariant(const drift::VectorSlotValue &v);

drift::PdfSourceView pdfSourceToView(const drift::PdfSource &s, drift::TimeUs timelineStart);

// A Model3d clip's file is a .glb or a Gaussian splat input, which never ends in .glb; judged by
// name so building a clip's map never opens the file.
bool isSplatSourcePath(const QString &path);

drift::Model3dSourceView model3dSourceToView(const drift::Model3dSource &m, drift::TimeUs timelineStart);

// Before format 13 a model kept its pose on the model ("scale", "depth", "rotX/Y/Z"), and scripts
// written then still address it that way. Each legacy key becomes the transform writes it now
// means, at `relative`; empty for anything else. `projectHeight` turns the old fractions into px.
QList<QPair<QString, double>> legacyModel3dPoseWrites(const drift::Clip &clip, const QString &key,
                                                      double value, drift::TimeUs relative,
                                                      double projectHeight);

bool isLegacyModel3dPoseKey(const QString &key);


drift::Mask maskFromView(const drift::MaskView &v);

TransitionView transitionToView(const drift::Project &project, const drift::Track &track, const drift::Transition &t);
// The MCP form: rows keep only the keys the transition maps had, handles are {} when not known.
QVariant transitionViewToVariant(const TransitionView &view);

bool isSyntheticTimelineClip(drift::ClipType type);

drift::TimeUs syntheticClipMaxDurationUs();

void syncSyntheticSourceRange(drift::Clip &clip);


bool parseIndexedProp(const QString &prop, QLatin1String prefix, int *effectIndex, QString *paramKey);

// Effect parameters are addressed as "fx.<effectIndex>.<paramKey>" so the whole generic keyframe
// API — set / remove / move / interpolation / keyframe-strip selection — reaches them without a
// parallel set of invokables. Indices match the effectIndex the effect invokables already take.
bool parseEffectProp(const QString &prop, int *effectIndex, QString *paramKey);

// Audio effect parameters, the same way: "afx.<audioEffectIndex>.<paramKey>".
bool parseAudioEffectProp(const QString &prop, int *effectIndex, QString *paramKey);

// A mask scalar is addressed as "mask.<key>" — no index, because a Mask adjustment carries
// exactly one mask. The prop resolves against the adjustment clip itself; redirectToKeyframeHost
// is what walks there from the media clip the user actually has selected.
bool parseMaskProp(const QString &prop, QString *key);

// A text style scalar is addressed as "text.<key>" (pixelSize, layer.shadow.blur, color.r, …)
// and lives on the text clip itself, so no host redirect applies. The style resolves the key to
// its canonical spelling (legacy names map onto the layers they became).
bool parseTextProp(const drift::TextStyle &style, const QString &prop, QString *key);

// A shape style scalar is addressed as "shape.<key>" (cornerRadius, layer.stroke.width, …) and
// lives on the shape clip itself.
bool parseShapeProp(const drift::Clip &clip, const QString &prop, QString *key);

// An SVG override scalar is addressed as "vector.<slot>[.r|.g|.b|.a]" ("vector.svg.logo.fill.r",
// "vector.svg.strokeWidth") and lives on the vector clip itself. Only the svg.* keys are
// keyframable: Lottie slots are baked into the parsed animation.
bool parseVectorProp(const drift::Clip &clip, const QString &prop, QString *key);

// A model pose/light scalar is addressed as "model3d.<key>" ("model3d.rotY", "model3d.scale").
bool parseModel3dProp(const drift::Clip &clip, const QString &prop, QString *key);

// A PDF viewport scalar is addressed as "pdf.<key>" ("pdf.scrollY", "pdf.zoom").
bool parsePdfProp(const drift::Clip &clip, const QString &prop, QString *key);

// A procedural param is addressed as "proc.<key>" ("proc.speed"); colour, vec2 and region params
// animate per channel ("proc.tint.r", "proc.origin.x") like an effect's.
bool parseProceduralProp(const drift::Clip &clip, const QString &prop, QString *key);
// The parameter schema behind clip.procedural: the package's for a Procedural clip, the kind's for a Generator.
QList<drift::EffectParamSpec> proceduralSpecsFor(const drift::Clip &clip);

void clearClipPose3d(drift::Clip &clip);
// Extruded text only reads as solid when it is turned a little. When a style has just become solid
// (`wasSolid` was the state before) on a flat clip, makes the clip a 3D layer with a slight tilt, unless
// it already is one. Part of the edit that turned the solid on, never run when a project loads.
void tiltNewSolidText(drift::Clip &clip, bool wasSolid);
// Lets the scene's lights take over from a text's own the moment it turns 3D, through the tone map a new
// model starts with. Every setter that can switch TextStyle::solid3d on calls it, with whether it was on before.
void lightNewSolidText(drift::Clip &clip, bool wasSolid);

drift::KeyframeTrack<double> *transformTrackForProp(drift::Clip &clip, const QString &prop);

// The clip's 3D sound tracks are keyframe properties "spatialX", "spatialY", "spatialZ",
// "spatialWidth" and "spatialRoomSend" (kSpatialParams, key capitalised). Null for any other name.
const drift::SpatialParam *spatialParamForProp(const QString &prop);
QString spatialPropName(const drift::SpatialParam &param);

// createIfMissing must stay false on read paths: an effect param's track is created lazily, and
// QMap::operator[] would otherwise insert an empty one into the project behind a const accessor.
drift::KeyframeTrack<double> *keyframeTrackForProp(drift::Clip &clip, const QString &prop,
                                                   bool createIfMissing);

const drift::KeyframeTrack<double> *keyframeTrackForProp(const drift::Clip &clip, const QString &prop);

bool writeMaskScalar(drift::Mask &mask, const QString &key, double value);

// A param family keeps its tracks in a map and its static value in its own struct: this keys the
// track when the edit rule asks for a key, and leaves the static value to the caller. The track is
// only created when the rule keys it, so a static edit never leaves an empty entry behind.
void keyFamilyTrack(QMap<QString, drift::KeyframeTrack<double>> &tracks, const QString &key,
                    drift::TimeUs relative, double value, drift::KeyWrite mode, bool record);

// Writes `value` for `prop` under the edit rule (drift::KeyWrite), returning false only for a prop
// the clip does not have.
//
// Every param family other than the transforms (effects, masks, text, shapes, vectors, models,
// PDFs, procedurals) has a static home in its own struct. A static param that the rule does not key
// lands there; a keyed one mirrors into it too, so deleting the last key leaves the param where the
// user last put it rather than snapping back to its default.
bool writeClipPropValue(drift::Clip &clip, const QString &prop, drift::TimeUs relative, double value,
                        drift::KeyWrite mode, bool record);

QList<drift::KeyframePointView> keyframeListToPoints(const drift::KeyframeTrack<double> &track, drift::TimeUs timelineStart);

drift::KeyframeTrackView keyframeTrackToView(const drift::KeyframeTrack<double> &track, drift::TimeUs timelineStart);

// A clip's effect stack as EffectView rows (app/editor/EffectViews.h), and their MCP form: the
// serializer output minus the keys a row's type or an effect's kind never carried.
EffectParamRow paramSpecToRow(const drift::EffectParamSpec &paramDef, const QMap<QString, QVariant> &parameters,
                              const QMap<QString, drift::KeyframeTrack<double>> &keyframes,
                              const QString &propPrefix, drift::TimeUs timelineStart);
QVariant effectParamRowToVariant(const EffectParamRow &row);
EffectView effectToView(const drift::Effect &effect, int effectIndex, drift::TimeUs timelineStart);
QVariant effectViewToVariant(const EffectView &view);
EffectView audioEffectToView(const drift::Effect &effect, int effectIndex, drift::TimeUs timelineStart);
QVariant audioEffectViewToVariant(const EffectView &view);

// The clip as MCP's inspect writes it: the serializer output with the nested views in their own
// MCP form, the kind sections (vector, model3d, pdf, procedural, generator) only for that kind,
// textScript only on a text clip that has one, and no caps.
QVariantMap clipViewToVariant(const ClipView &view);
// Catalog rows shared by the effect, audio effect and transition browsers.
QList<EffectCatalogParam> catalogParams(const QList<drift::EffectParamSpec> &specs);
QList<CatalogCategory> categoryList(const QList<QPair<QString, QString>> &categories);


void fitClipLayoutToCanvas(drift::Clip &clip, int mediaW, int mediaH, int canvasW, int canvasH);

// A new model clip's rect is its bounding box's front face, with the largest rest extent half the
// canvas height across, centred. Models are always 3D layers.
void placeModelClipLayout(drift::Clip &clip, int canvasH);

// Fills what the inspector and the overlay need from the .glb (animation list, rest bounds) so
// neither ever parses on the GUI thread; the loader's cache makes this a hit after the first.
// A splat has no animations and is bounded by its robust fit box. The import probe already loaded
// it into the renderer's cache; a path added without importing pays the load here.
void probeModel3dSource(drift::Model3dSource &source);

// Whether `asset` carries a bin-preview trim at all (AssetLibrary::setAssetTrim) — trimOutSeconds
// < 0 alone does not mean "no trim": an in-only trim (start moved, end left alone) stores exactly
// that, so a bare "is there an out point" check drops it. Shared by every place below that needs
// to agree on what a trimmed asset's clip duration actually is.
bool assetHasTrim(const drift::AssetView &asset);

// The clip duration a bin-preview trim actually produces out of `fullDurationUs` — needed both by
// applyAssetLayout (to set srcIn/srcOut) and by placement math (resolveClipStart, the batch
// cursor) *before* the clip exists for applyAssetLayout to derive it the usual way. One function
// so every add-from-asset site agrees with applyAssetLayout on what "the duration" means.
drift::TimeUs trimmedClipDurationUs(const drift::AssetView &asset, drift::TimeUs fullDurationUs);

void applyAssetLayout(drift::Clip &clip, const drift::AssetView &asset, int canvasW, int canvasH);

// shapeAspect is the catalog's default width/height for the shape being added; a square shape must
// get a square box, since every shape now simply fills its layout rect.
void applyDefaultVisualLayout(drift::Clip &clip, int canvasW, int canvasH, double shapeAspect = 1.6);

bool assetHasAudioStreams(const drift::Project &project, AssetLibrary *library, const QString &assetId);

// MediaProbe::audioStreams reopens the container and runs avformat_find_stream_info every call,
// and the callers below include QML bindings that re-evaluate on any timeline change — a clip's
// context menu was re-probing its file just to decide whether to show a menu item.
//
// Keyed on size and mtime as well as path, so a file replaced on disk re-probes rather than
// serving stale streams. Mutexed because the detach helpers run on the GUI thread while the
// asset probes do not, and this is cheap enough that proving which is which is not worth it.
QList<StreamInfo> cachedAudioStreams(const QString &path);

bool clipHasEmbeddedAudio(const drift::Project &project, AssetLibrary *library, const drift::Clip &clip);

drift::Clip makeAudioCompanionFromVideo(const drift::Clip &videoClip, const QString &linkId = {},
                                        int audioStreamIndex = 0, const QString &customName = {});

// Move the audio-effect adjustments pinned to a video clip onto a lane of the audio track that
// has just taken over its audio.
//
// A lane's effects reach the mix through the clips of the track the lane hangs off
// (AudioMixer's laneAudioEffects), and separating audio sets suppressEmbeddedAudio so the mixer
// stops reading that video clip at all. Leaving the adjustments on the video track's lane would
// therefore silently stop them applying: the video clip they modify no longer contributes audio,
// and the freshly created audio track has no lanes of its own.
void migrateAudioEffectsToCompanion(drift::Project &project, const QString &videoClipId,
                                    const QString &audioClipId);

// Relative position of a video track inside the video-track group.
//
// Example:
//
//   project tracks: Video, Video, Video, Audio, Audio
//                   0      1      2
//
// The result is independent of absolute project-track indexes so audio tracks can
// mirror the video hierarchy without interleaving video and audio tracks.
int videoTrackOrdinal(const drift::Project &project, int trackIndex);

// Returns the source video-track ordinal of an extracted audio track, without making
// its clip editing behavior depend on the source. Older linked companions still work.
int ownerVideoOrdinalForAudioTrack(const drift::Project &project, int audioTrackIndex);

// Find where a newly detached audio track belongs.
//
// Rules:
//   1. Video tracks remain together.
//   2. Detached audio tracks remain together below the video group.
//   3. Their relative order mirrors their source video tracks.
//   4. Unrelated audio tracks are kept below the linked companion group.
//   5. Existing companion tracks are shifted down instead of receiving an
//      overlapping clip.
int audioTrackInsertIndexForVideoTrack(const drift::Project &project,
                                       int sourceVideoTrackIndex);

// Split embedded audio onto its own audio track (video keeps picture only).
//
// The audio clip is independently editable and receives a dedicated track
// whose relative position mirrors the source video track.
bool detachEmbeddedAudioFromVideo(drift::Project &project,
                                  AssetLibrary *library,
                                  int videoTrackIndex,
                                  int videoClipIndex);

QList<QPair<int, int>> selectionWithLinkedPartners(const drift::Project &project, int trackIndex, int clipIndex);

// A clip's effect stack does not live on the clip: it lives on an adjustment clip pinned to it by
// linkedClipId, which is a different mechanism from the linkId that pairs audio with video. Split
// handles linkId (splitLinkedPartnerAt above) and used to ignore this one, so the tail of a split
// came back with no grade at all. Clone each pinned adjustment onto the tail and carry its
// parameter curves across; syncLinkedAdjustments re-spans both halves afterwards.
// True when a catalog entry actually declares `key`. Writing a parameter an effect does not have
// used to succeed silently: the value went into the project file, the renderer ignored it, and the
// caller had no way to tell a typo from a working edit.
bool declaresParam(const QList<drift::EffectParamSpec> &parameters, const QString &key);

bool declaresParam(const drift::EffectPresetMeta &meta, const QString &key);

int clipIndexById(const drift::Track &track, const QString &id);

QString newClipId();


// The layered patch, then the flat keys projects before format 8 and older agents still send:
// fill / fillKind / fillSecondary / gradientAngle land on the front-most fill layer, stroke /
// strokeWidth / strokeStyle on the first stroke layer, either created when missing.
void applyShapeStylePatch(drift::ShapeStyle &s, const QVariantMap &m);

// Fits a Path clip's box to the tight bounds of its contours and keys, renormalizing them and moving
// the frame, anchor and position so no point moves on the canvas. `relative` is clip time.
void refitShapeBox(drift::Clip &clip, const QSizeF &canvas, drift::TimeUs relative);

// Contours given as {closed, vertices: [{x, y, inX, inY, outX, outY, smooth, mode?}]} maps, the
// shape set_shape_style's `contours` takes.
QVector<drift::ShapeContour> shapeContoursFromVariant(const QVariantList &list);

// The matte already pinned to a clip, or a default-constructed Mask when it has none. Masks live
// on the adjustments linked to the clip, so this has to go through the project rather than reading
// the clip on its own.
drift::Mask clipMatte(const drift::Project &project, int trackIndex, int clipIndex);

bool clipHasMatte(const drift::Project &project, int trackIndex, int clipIndex);
} // namespace drift::appcontroller_detail
