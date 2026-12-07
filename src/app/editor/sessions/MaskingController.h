#pragma once

#include "app/editor/sessions/MaskEditSession.h"
#include "app/editor/sessions/MaskSelection.h"
#include "app/editor/sessions/PathEditSession.h"
#include "core/base/Time.h"

#include <QImage>
#include <QObject>
#include <QPair>
#include <QPointF>
#include <QSet>
#include <QSize>
#include <QString>
#include <QThreadPool>
#include <QVariant>
#include <QList>
#include <QVector>

#include <functional>

class AppController;
class MaskStackModel;

// One Brush menu preset: Hard, Soft or Detail.
struct BrushPresetView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(double size MEMBER size FINAL)
    Q_PROPERTY(double hardness MEMBER hardness FINAL)

public:
    QString id;
    QString name;
    double size = 0;
    double hardness = 0;
    bool operator==(const BrushPresetView &) const = default;
};

// A {track, clip} reference to a clip, as the clip lists of the sequence-mask calls take them.
struct ClipRefView
{
    Q_GADGET
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)

public:
    int track = -1;
    int clip = -1;
    bool operator==(const ClipRefView &) const = default;
};

// What the Masking panel edits: kind "clip" | "adjustment" | "none", with its track, clip and name.
struct MaskTargetView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)

public:
    QString kind;
    int track = -1;
    int clip = -1;
    QString name;
    bool operator==(const MaskTargetView &) const = default;
};

// One mask of the stack under the target, in stack order. The tracker fields come from
// TrackingController::maskTrackInfo, merged in by MaskStackModel.
struct MaskStackRowView
{
    Q_GADGET
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString shape MEMBER shape FINAL)
    Q_PROPERTY(QString op MEMBER op FINAL)
    Q_PROPERTY(bool invert MEMBER invert FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(double feather MEMBER feather FINAL)
    Q_PROPERTY(double roundness MEMBER roundness FINAL)
    Q_PROPERTY(QString mediaChannel MEMBER mediaChannel FINAL)
    Q_PROPERTY(bool isMedia MEMBER isMedia FINAL)
    Q_PROPERTY(QString mediaSource MEMBER mediaSource FINAL)
    Q_PROPERTY(bool pinned MEMBER pinned FINAL)
    Q_PROPERTY(bool pathAnimated MEMBER pathAnimated FINAL)
    Q_PROPERTY(int pathKeyCount MEMBER pathKeyCount FINAL)
    Q_PROPERTY(bool selected MEMBER selected FINAL)
    Q_PROPERTY(QString trackerId MEMBER trackerId FINAL)
    Q_PROPERTY(QString trackState MEMBER trackState FINAL)
    Q_PROPERTY(QString solve MEMBER solve FINAL)
    Q_PROPERTY(int trackerPoints MEMBER trackerPoints FINAL)

public:
    int track = -1;
    int clip = -1;
    QString id;
    QString name;
    QString shape;
    QString op;
    bool invert = false;
    bool enabled = false;
    double feather = 0;
    double roundness = 0;
    QString mediaChannel;
    bool isMedia = false;
    QString mediaSource;
    bool pinned = false;
    bool pathAnimated = false;
    int pathKeyCount = 0;
    bool selected = false;
    QString trackerId;
    QString trackState = QStringLiteral("none");
    QString solve = QStringLiteral("translate");
    int trackerPoints = 0;
    bool operator==(const MaskStackRowView &) const = default;
};

// The Reframe controls: zoom (1 = whole frame) and the content position, 0..1, 0.5 centred.
struct ReframeView
{
    Q_GADGET
    Q_PROPERTY(double zoom MEMBER zoom FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)

public:
    double zoom = 1.0;
    double x = 0.5;
    double y = 0.5;
    bool operator==(const ReframeView &) const = default;
};

// A stroke as the overlay shows it before the matte holds it: points normalized to the clip frame,
// one pressure (0..1) per point.
struct BrushPreviewStroke
{
    quint64 seq = 0;
    QVector<QPointF> points;
    QVector<double> pressures;
    bool erase = false;
    bool pressureSize = false;
    double size = 0.05;
    double hardness = 0.7;
    double opacity = 1.0;
    bool fillLoops = false;
};

// The share of the brush radius a dab keeps at `pressure`.
inline double brushPressureScale(double pressure, bool pressureSize)
{
    return pressureSize ? 0.3 + 0.7 * qBound(0.0, pressure, 1.0) : 1.0;
}

namespace drift {
struct Mask;
struct MediaAsset;
}

// "Use as mask" for the media bin and the timeline, reached from QML as EditorState.masking. A bin
// asset flagged as a matte source becomes a media mask when dropped on a clip or on a track's empty
// space; a timeline picture clip can be converted into a matte for the video track below it. Every
// op is one undo step.
class MaskingController : public QObject
{
    Q_OBJECT

    // Brush settings for the session; not saved with the project.
    // Size is the diameter as a fraction of the frame width.
    Q_PROPERTY(double brushSize READ brushSize WRITE setBrushSize NOTIFY brushSettingsChanged FINAL)
    Q_PROPERTY(double brushHardness READ brushHardness WRITE setBrushHardness NOTIFY brushSettingsChanged FINAL)
    Q_PROPERTY(double brushOpacity READ brushOpacity WRITE setBrushOpacity NOTIFY brushSettingsChanged FINAL)
    Q_PROPERTY(bool brushErase READ brushErase WRITE setBrushErase NOTIFY brushSettingsChanged FINAL)
    // Whether a pen's pressure scales the dab radius (0.3..1 of the brush size).
    // Lazy-string stabiliser strength, 0..1 (0 off); applied by the overlay (StrokeSmoother).
    Q_PROPERTY(double brushSmoothing READ brushSmoothing WRITE setBrushSmoothing NOTIFY brushSettingsChanged FINAL)
    // Id of the preset matching the current size and hardness, empty when they match none.
    Q_PROPERTY(QString brushPreset READ brushPreset NOTIFY brushSettingsChanged FINAL)
    Q_PROPERTY(bool brushPressureSize READ brushPressureSize WRITE setBrushPressureSize NOTIFY brushSettingsChanged FINAL)
    // Whether a stroke that closes on itself also fills what it encloses.
    Q_PROPERTY(bool brushFillLoops READ brushFillLoops WRITE setBrushFillLoops NOTIFY selectionSettingsChanged FINAL)
    // Magic wand: colour tolerance (0..100) and whether only the region connected to the click is taken.
    Q_PROPERTY(double wandTolerance READ wandTolerance WRITE setWandTolerance NOTIFY selectionSettingsChanged FINAL)
    Q_PROPERTY(bool wandContiguous READ wandContiguous WRITE setWandContiguous NOTIFY selectionSettingsChanged FINAL)
    Q_PROPERTY(bool strokeActive READ strokeActive NOTIFY strokePreviewChanged FINAL)
    // Strokes released whose matte has not landed yet; BrushStrokeItem index 0.. draws them.
    Q_PROPERTY(int pendingStrokeCount READ pendingStrokeCount NOTIFY strokePreviewChanged FINAL)
    // True while a stroke's matte is still being written; undo waits for it so the stroke cannot land afterwards.
    Q_PROPERTY(bool brushSaving READ brushSaving NOTIFY brushSavingChanged FINAL)
    // Live state of a handle drag in the mask overlay.
    Q_PROPERTY(MaskEditSession *editSession READ editSession CONSTANT FINAL)
    Q_PROPERTY(PathEditSession *pathEdit READ pathEdit CONSTANT FINAL)
    Q_PROPERTY(MaskStackModel *stackModel READ stackModel CONSTANT FINAL)

public:
    explicit MaskingController(AppController *app, QObject *parent = nullptr);
    ~MaskingController() override;

    double brushSize() const { return m_brushSize; }
    void setBrushSize(double size);
    double brushHardness() const { return m_brushHardness; }
    void setBrushHardness(double hardness);
    double brushOpacity() const { return m_brushOpacity; }
    void setBrushOpacity(double opacity);
    bool brushErase() const { return m_brushErase; }
    void setBrushErase(bool erase);
    double brushSmoothing() const { return m_brushSmoothing; }
    void setBrushSmoothing(double smoothing);
    QString brushPreset() const;
    // {id, name, size, hardness} for Hard, Soft and Detail.
    Q_INVOKABLE QList<BrushPresetView> brushPresets() const;
    Q_INVOKABLE void applyBrushPreset(const QString &id);
    bool brushPressureSize() const { return m_brushPressureSize; }
    void setBrushPressureSize(bool on);
    bool brushFillLoops() const { return m_brushFillLoops; }
    void setBrushFillLoops(bool on);
    double wandTolerance() const { return m_wandTolerance; }
    void setWandTolerance(double tolerance);
    bool wandContiguous() const { return m_wandContiguous; }
    void setWandContiguous(bool on);
    bool strokeActive() const { return m_stroke.active; }
    int pendingStrokeCount() const { return m_pendingStrokes.size(); }
    // The stroke being painted (index -1) or the index-th released one, else null.
    const BrushPreviewStroke *previewStroke(int index) const;
    bool brushSaving() const { return m_brushSavesInFlight > 0; }
    MaskEditSession *editSession() const { return m_editSession; }
    PathEditSession *pathEdit() const { return m_pathEdit; }
    MaskStackModel *stackModel() const { return m_stackModel; }

    // Largest useful feather in px for a clip: half its frame's longer side (the canvas for an
    // adjustment, whose mask spans it).
    Q_INVOKABLE double featherLimit(int trackIndex, int clipIndex) const;
    Q_INVOKABLE QString assetMaskRole(int assetIndex) const;
    Q_INVOKABLE void setAssetMaskRole(int assetIndex, const QString &role);

    Q_INVOKABLE void addAssetMaskToClip(int trackIndex, int clipIndex, int assetIndex);
    Q_INVOKABLE void addAssetLaneMask(int trackIndex, int assetIndex, double atSeconds);
    Q_INVOKABLE bool canConvertClipToMask(int trackIndex, int clipIndex) const;
    // Why canConvertClipToMask is false for a video or image clip; empty when it is allowed or the clip is no candidate.
    Q_INVOKABLE QString convertClipToMaskBlocker(int trackIndex, int clipIndex) const;
    Q_INVOKABLE void convertClipToMask(int trackIndex, int clipIndex);

    // "Use as mask": moves the clips (with their linked partners) into a new composite sequence and
    // lays a Mask-kind lane clip over the video track below them that renders that sequence live,
    // alpha by default. `clipRefs` is a list of {track, clip} refs; empty means the current
    // selection. Main timeline only; video, image, text, shape, vector, PDF and composite clips.
    Q_INVOKABLE bool canConvertClipsToSequenceMask(const QList<ClipRefView> &clipRefs = {}) const;
    Q_INVOKABLE bool convertClipsToSequenceMask(const QList<ClipRefView> &clipRefs = {});
    // The sequence a Sequence-shape mask clip plays, else empty. Open it with AppController::openSequence.
    Q_INVOKABLE QString maskSequenceId(int trackIndex, int clipIndex) const;

    // How long a lane matte from this asset lasts: a video's own length, else a still's default.
    drift::TimeUs assetMaskDurationUs(int assetIndex) const;

    // What the Masking panel edits for the current selection:
    // {"kind": "clip"|"adjustment"|"none", "track": int, "clip": int, "name": QString}
    // - selected media (non-adjustment) clip -> kind "clip", itself
    // - selected Mask-kind adjustment on a lane -> kind "clip": if it has linkedClipId, the clip with that id
    //   (search the parent track = adjustmentLaneParentIndex); otherwise the parent track's non-adjustment
    //   clip under the playhead (m_app->m_playheadUs, Clip::containsTime); "none" if there is none
    // - selected adjustment on a standalone adjustment track (Mask or VideoEffects kind) -> kind "adjustment", itself
    // - anything else / no selection -> kind "none"
    Q_INVOKABLE MaskTargetView maskTarget() const;

    // The masks that apply to the target, in stack order. For kind "clip": every Mask-kind adjustment
    // on the clip's track's lanes that is either pinned to it (linkedClipId == clip.id) or unpinned and
    // overlapping the clip's [timelineStart, timelineEnd). For kind "adjustment": the clip itself if its
    // mask.shape != None. Each entry: {track, clip, id, name, shape, op, invert, enabled, feather,
    // mediaChannel, isMedia, pinned, pathAnimated (mask.pathKeys non-empty), pathKeyCount, selected (== current selection)}.
    Q_INVOKABLE QList<MaskStackRowView> maskStack(int trackIndex, int clipIndex) const;

    // "Blur this area": gives the pinned (non-cutout) mask adjustment `maskAdjustmentId` a standalone
    // effects layer carrying `effectId` (a catalog id) over its host clip's span, directly above the
    // host's track. The shape moves onto that layer's mask, converted from the host's frame to the
    // canvas (static values, mask keyframes and polygon keys), trackers that drove the pinned mask
    // drive the layer's mask instead (their keys are regenerated), and the pinned adjustment goes.
    // One undo step tr("Blur area"). Returns the new layer's id, or empty (with a message for a
    // cutout) when nothing changed.
    Q_INVOKABLE QString moveMaskToEffectLayer(const QString &maskAdjustmentId, const QString &effectId);

    // Draws a new parametric mask on the target. kind "clip": addLinkedMask, then select the new
    // adjustment (m_app->selectClipById). kind "adjustment": replace its mask via writeClipMask
    // (keep the adjustment selected). shape: "rectangle" | "ellipse". w/h clamped to >= 0.01.
    // One undo step tr("Draw mask").
    Q_INVOKABLE void addShapeMask(int trackIndex, int clipIndex, const QString &shape, double x, double y,
                                  double w, double h);

    // Creates a Freeform mask from >= 3 normalized vertices (drift::MaskVertexView list) on the
    // target, exactly like addShapeMask does for kinds "clip" / "adjustment" (clip: addLinkedMask +
    // select new adjustment; adjustment: assign its mask directly). Undo text tr("Draw polygon mask").
    // `points` are corners ({x, y}) or full vertices, see setMaskPathKey.
    Q_INVOKABLE void addPolygonMask(int trackIndex, int clipIndex, const QList<drift::MaskVertexView> &points);

    // Paints one stroke (normalized {x,y} points in the target clip's frame) into the target's brush
    // matte and saves it. `erase` true removes coverage (right-button strokes pass true regardless of
    // brushErase). Target kind must be "clip" (a media clip); otherwise no-op.
    // If the currently SELECTED clip is a Mask adjustment pinned to this clip whose mask isMedia() and
    // whose mediaPath ends with ".png" and lies inside matteCacheDir(), the stroke paints into that
    // mask (its image is the starting point). Otherwise the first stroke creates a new mask:
    // fullFrameMediaMask(newPath), name tr("Brush"), added with addLinkedMask, and the new
    // adjustment gets selected. Updating an existing brush mask sets its mediaPath to the new file.
    // One undo step per stroke: tr("Brush stroke").
    Q_INVOKABLE void brushStroke(int trackIndex, int clipIndex, const QList<QPointF> &points, bool erase);
    // Live strokes, addressed by the clip's id so a track inserted mid-stroke cannot redirect the paint.
    // x/y are clip-frame pixels and frameW/frameH the frame's size; pressure is 0..1 (1 for a mouse).
    // strokeBegin false when the clip is not a media clip. strokeAdd drops points under 2 px from the last.
    // strokeEnd paints and saves like brushStroke (one undo step) into the clip found by id at that moment;
    // strokeCancel discards. The brush size, hardness and opacity are those at strokeBegin.
    Q_INVOKABLE bool strokeBegin(const QString &clipId, double x, double y, double frameW, double frameH,
                                 bool erase, double pressure = 1.0);
    Q_INVOKABLE void strokeAdd(double x, double y, double pressure = 1.0);
    Q_INVOKABLE void strokeEnd();
    Q_INVOKABLE void strokeCancel();
    // Forgets released strokes still waiting for their matte (the overlay went away).
    Q_INVOKABLE void clearStrokePreview();
    // Id of the clip at (track, clip), empty if out of range.
    Q_INVOKABLE QString clipIdAt(int trackIndex, int clipIndex) const;
    // Whether a brush mask pinned to this clip is the current selection, i.e. what brushStroke would paint into.
    Q_INVOKABLE bool hasSelectedBrushMask(int trackIndex, int clipIndex) const;
    // Fill the selected brush mask entirely (coverage 1) or clear it (0); same target rules. Fill creates
    // the mask if needed; clear does nothing without one. Undo tr("Fill mask") / tr("Clear mask").
    Q_INVOKABLE void brushFill(int trackIndex, int clipIndex, bool clear);
    // Selection tools that write into the same brush matte as the brush (paint or erase, one undo step
    // each, or the cutout fix when the brush targets an AI cutout). Points are normalized to the clip's
    // frame; `clipId` is the target clip.
    // Fills the closed polygon of a freehand lasso.
    Q_INVOKABLE bool lassoFill(const QString &clipId, const QList<QPointF> &points, bool erase);
    // Fills the closed livewire outline of the Intelligent Scissors.
    Q_INVOKABLE bool scissorsFill(const QString &clipId, const QList<QPointF> &points, bool erase);
    // Decodes the clip's frame at the playhead and builds its edge costs (reused until the playhead or
    // clip changes). False when the clip has no decodable picture.
    Q_INVOKABLE bool scissorsPrepare(const QString &clipId);
    // The point of the nearest strong edge around (x, y), normalized.
    Q_INVOKABLE QPointF scissorsSnap(double x, double y) const;
    // The lowest-cost edge-following path between two normalized points, as normalized points.
    Q_INVOKABLE QList<QPointF> scissorsPath(double x0, double y0, double x1, double y1) const;
    Q_INVOKABLE void scissorsReset();
    // Magic wand: selects the colour region around the normalized (x, y) of the frame at the playhead.
    Q_INVOKABLE bool wandSelect(const QString &clipId, double x, double y, bool erase);
    // Test hook: waits until every queued brush save has been applied to the project.
    bool waitForBrushSaves(int timeoutMs = 5000);
    QSet<QString> &sessionBrushMattes() { return m_sessionBrushMattes; }

    // Whether the selected mask pinned to this clip is an AI cutout (object or people), which brush
    // strokes then fix one frame at a time instead of painting a new matte.
    Q_INVOKABLE bool hasSelectedCutoutMask(int trackIndex, int clipIndex) const;
    // Whether the cutout mask adjustment `maskClipId` carries a fix for the frame at the playhead.
    Q_INVOKABLE bool hasCutoutPatchAtPlayhead(const QString &maskClipId) const;
    // Drops that fix. One undo step tr("Clear cutout fix").
    Q_INVOKABLE void clearCutoutPatch(const QString &maskClipId);
    // The media time (the key into Mask::mediaPatches) the compositor reads a cutout's matte at for
    // the playhead.
    drift::TimeUs cutoutMediaUs(const QString &maskClipId) const;

    // Path keys of the mask on adjustment clip (track, clip), as seconds on the TIMELINE
    // (adjustment.timelineStart + key time), ascending.
    Q_INVOKABLE QList<double> maskPathKeyTimes(int trackIndex, int clipIndex) const;

    // Turns shape animation on: adds the first key at the playhead holding the mask's current
    // points (resolved at the playhead). Off: clears pathKeys and keeps the points resolved at the
    // playhead as the static shape. One undo step each (tr("Animate mask shape") / tr("Stop animating mask shape")).
    Q_INVOKABLE void setMaskPathAnimated(int trackIndex, int clipIndex, bool animated);

    // Writes the vertex list as a key at timeline time `atSeconds` (converted to mask time =
    // secondsToUs(atSeconds) - adjustment.timelineStart). If an existing key lies within half a frame,
    // that key is replaced instead of adding a new one. Also sets mask.vertices to the same list when the
    // mask has only that one key (so the static shape and the single key agree). `points` are
    // vertices; handles and mode are optional, so {x, y} alone is a corner.
    Q_INVOKABLE void setMaskPathKey(int trackIndex, int clipIndex, double atSeconds,
                                    const QList<drift::MaskVertexView> &points);
    // Same, as a live drag: preview edit pattern, committed by EditorState.commitPreviewDrag().
    Q_INVOKABLE void previewSetMaskPathKey(int trackIndex, int clipIndex, double atSeconds,
                                           const QList<drift::MaskVertexView> &points);
    // Removes the key within half a frame of atSeconds.
    Q_INVOKABLE void removeMaskPathKey(int trackIndex, int clipIndex, double atSeconds);
    // Removes the shape key at the playhead of the freeform mask adjustment `clipId`, or adds one holding
    // the shape resolved there.
    Q_INVOKABLE void toggleMaskPathKeyAtPlayhead(const QString &clipId);

    // Edits one property of the mask on adjustment clip (track, clip). key is one of {"name","op","invert",
    // "enabled","feather","mediaChannel"}; anything else is ignored. One undo step tr("Edit mask").
    Q_INVOKABLE void setMaskProperty(int trackIndex, int clipIndex, const QString &key, const QVariant &value);
    // Same, as a live drag (feather slider): begins a preview drag if none is active, writes, emits a
    // preview frame. QML calls EditorState.commitPreviewDrag() on release.
    Q_INVOKABLE void previewSetMaskProperty(int trackIndex, int clipIndex, const QString &key, const QVariant &value);

    // Mask-kind adjustment: removes the clip (one undo step tr("Delete mask")). VideoEffects
    // adjustment: sets its mask shape to None via writeClipMask.
    Q_INVOKABLE void removeMask(int trackIndex, int clipIndex);

    // Puts the mask's editable values back to their defaults without deleting the adjustment, so
    // its shape, name, media source and frame fixes survive. Clears animation too. One undo step
    // tr("Reset mask"); the selection is left alone. No-op when there is no mask on the clip.
    Q_INVOKABLE void resetMask(int trackIndex, int clipIndex);

    // The transform inspector's Shape picker. clipShape is one of drift::clipShapeIds() ("original" when
    // the clip has no shape mask). setClipShape replaces the clip's shape mask (one per clip) and
    // keeps its framing; "original" removes only that mask. Undo text tr("Set clip shape").
    Q_INVOKABLE QString clipShape(int trackIndex, int clipIndex) const;
    Q_INVOKABLE void setClipShape(int trackIndex, int clipIndex, const QString &shape);

    // "Content inside shape": the source window moves while the clip's on-screen box and the shape stay
    // put. {zoom (1 = whole frame, up to 8), x, y (content position, 0..1, 0.5 centred)}.
    Q_INVOKABLE ReframeView reframe(int trackIndex, int clipIndex) const;
    // Live drag: begins a preview drag if none is active; QML calls EditorState.commitPreviewDrag() on
    // release. NaN x/y keeps the window centre (zoom changes).
    Q_INVOKABLE void previewReframe(int trackIndex, int clipIndex, double zoom, double x, double y);
    // One undo step tr("Reframe clip"): the same, for buttons and typed values.
    Q_INVOKABLE void setReframe(int trackIndex, int clipIndex, double zoom, double x, double y);
    // Moves the content by dx/dy of the window size (positive = right/down).
    Q_INVOKABLE void nudgeReframe(int trackIndex, int clipIndex, double dx, double dy);
    // Centres the content keeping the zoom.
    Q_INVOKABLE void centerReframe(int trackIndex, int clipIndex);
    // Clears the source crop but keeps the shape (re-fitted to the restored frame).
    Q_INVOKABLE void showWholeVideo(int trackIndex, int clipIndex);

signals:
    void brushSettingsChanged();
    void brushSavingChanged();
    void selectionSettingsChanged();
    void strokePreviewChanged();
    // One per brush save, in stroke order, whether it succeeded or not.
    void brushApplied(const QString &clipId);

private:
    QList<QPair<int, int>> sequenceMaskSources(const QList<ClipRefView> &clipRefs) const;
    bool isFramedClip(int trackIndex, int clipIndex) const;
    // Writes the reframed source window onto the clip in place; false when nothing changed.
    bool writeReframe(int trackIndex, int clipIndex, double zoom, double x, double y);
    const drift::MediaAsset *assetAt(int assetIndex) const;
    // The brush matte's pixel size for a clip: its asset's size (else the canvas), longest side <= 2048.
    QSize brushMatteSize(int trackIndex, int clipIndex) const;
    // The (track, clip) of the selected brush mask pinned to the target, or {-1, -1}.
    QPair<int, int> selectedBrushMask(int trackIndex, int clipIndex) const;
    // The matte to paint on: the selected brush mask's image, else a black one of the matte's size.
    QImage brushImage(int trackIndex, int clipIndex) const;
    // Saves `image` as a new matte file on m_brushPool and then points the selected brush mask at it, or
    // creates the mask (finishBrushSave).
    void commitBrushMatte(int trackIndex, int clipIndex, const QImage &image, const QString &undoText,
                          quint64 strokeSeq = 0);
    void finishBrushSave(bool ok, const QString &path, const QString &clipId, const QString &undoText,
                         quint64 strokeSeq);
    void paintStroke(int trackIndex, int clipIndex, const BrushPreviewStroke &stroke, quint64 strokeSeq);
    bool isBrushTarget(int trackIndex, int clipIndex) const;
    // The (track, clip) of the selected AI cutout mask pinned to the target, or {-1, -1}.
    QPair<int, int> selectedCutoutMask(int trackIndex, int clipIndex) const;
    // Paints `stroke` into the cutout's fix for the playhead frame and saves it as a new PNG.
    void paintCutoutPatch(const QString &maskClipId, const BrushPreviewStroke &stroke, quint64 strokeSeq);
    // Same for any coverage: `makeCover` returns a Grayscale8 image of the given size.
    void paintCutoutCover(const QString &maskClipId, const std::function<QImage(const QSize &)> &makeCover,
                          bool erase, quint64 strokeSeq);
    // Applies a coverage to the brush matte (or the cutout fix) as one undo step.
    void applyCover(int trackIndex, int clipIndex, const std::function<QImage(const QSize &)> &makeCover, bool erase,
                    const QString &undoText);
    bool findBrushTarget(const QString &clipId, int *trackIndex, int *clipIndex) const;
    bool fillOutline(const QString &clipId, const QList<QPointF> &points, bool erase, const QString &undoText);
    // The clip's frame at the playhead, cropped to its source window, at most 1024 px on a side.
    QImage clipFrameAtPlayhead(int trackIndex, int clipIndex, drift::TimeUs *sourceUs = nullptr) const;
    void finishPatchSave(bool ok, const QString &path, const QString &maskClipId, drift::TimeUs mediaUs,
                         quint64 strokeSeq);
    void setBrushSavesInFlight(int count);
    // The mask label: its own name, else a human label for its shape.
    QString maskLabel(const drift::Mask &mask) const;
    bool canEditMask(int trackIndex, int clipIndex, const QString &key) const;
    void applyMaskProperty(int trackIndex, int clipIndex, const QString &key, const QVariant &value);
    // An adjustment whose mask is a Freeform: the only thing the polygon operations act on.
    bool isPolygonAdjustment(int trackIndex, int clipIndex) const;
    // Half a frame at the project rate: the tolerance for "the same key".
    drift::TimeUs halfFrameUs() const;

    AppController *m_app = nullptr;
    MaskEditSession *m_editSession = nullptr;
    PathEditSession *m_pathEdit = nullptr;
    MaskStackModel *m_stackModel = nullptr;

    double m_brushSize = 0.05;
    double m_brushHardness = 0.7;
    double m_brushOpacity = 1.0;
    bool m_brushErase = false;
    double m_brushSmoothing = 0.0;
    bool m_brushPressureSize = true;
    bool m_brushFillLoops = true;
    double m_wandTolerance = 25.0;
    bool m_wandContiguous = true;
    drift::masking::EdgeMap m_edgeMap;
    QString m_edgeClipId;
    drift::TimeUs m_edgeSourceUs = -1;
    struct LiveStroke
    {
        bool active = false;
        QString clipId;
        double frameW = 1;
        double frameH = 1;
        BrushPreviewStroke preview;
    };
    LiveStroke m_stroke;
    QList<BrushPreviewStroke> m_pendingStrokes;
    quint64 m_nextStrokeSeq = 1;
    // The matte last painted or loaded, and the file it was (or is being) saved to. Mattes are never
    // rewritten in place, so a path match means the image is still current. While saves are in flight
    // the project lags m_brushImage, so brushImage() trusts m_brushImage for m_brushClipId instead.
    QImage m_brushImage;
    QString m_brushPendingPath;
    QSet<QString> m_sessionBrushMattes;
    QString m_brushClipId;
    int m_brushSavesInFlight = 0;
    // The frame fix last painted, like m_brushImage: while its saves are in flight the project still
    // names the older file, so the next stroke on the same frame starts from this copy.
    QImage m_patchImage;
    QString m_patchPendingPath;
    QString m_patchMaskId;
    drift::TimeUs m_patchMediaUs = -1;
    bool m_patchSaveFailed = false;
    // The newest save failed: m_brushImage holds strokes no file has, and the next stroke's save retries them.
    bool m_brushSaveFailed = false;
    // Single thread: saves finish in stroke order, so the first commit creates the mask and later ones update it.
    QThreadPool m_brushPool;
};

namespace drift::masking {

// Stamps a stroke of round dabs onto `image`: white paints, black erases. `hardness` is the fraction
// of the radius that stays fully opaque.
void paintBrushStroke(QImage &image, const QVector<QPointF> &pixelPoints, double radiusPx, double hardness,
                      double opacity, bool erase);

// Same with a radius per point; dabs between two points take the radius interpolated along the segment.
void paintBrushStroke(QImage &image, const QVector<QPointF> &pixelPoints, const QVector<double> &radiiPx,
                      double hardness, double opacity, bool erase);

} // namespace drift::masking
