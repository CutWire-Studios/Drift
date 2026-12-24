#pragma once

#include "engine/render3d/editor/EditorOverlay.h"
#include "core/project/clip/Clip.h"
#include "core/effects/Effect.h"
#include "core/effects/Mask.h"
#include "core/text/TextShading.h"
#include "core/base/Time.h"
#include "engine/render3d/scene/ClipTransform3d.h"
#include "engine/render3d/scene/SceneCamera3d.h"
#include "engine/render3d/scene/SceneLights.h"
#include "engine/ml/vision/depth/DepthSidecar.h"
#include "engine/face/tracking/FaceLandmarker.h"
#include "engine/gpu/device/GpuStatus.h"
#include "engine/audio/analysis/AudioFrameAnalysis.h"
#include "engine/decode/readers/PreviewVideoFrame.h"

#include <QColor>
#include <QHash>
#include <QImage>
#include <QList>
#include <QMap>
#include <QRectF>
#include <QSize>
#include <QTransform>
#include <QVariant>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace drift {
struct GpuEffectDefinition;
}
namespace drift::skia {
class VectorPainter;
}
namespace drift::model3d {
struct ModelDrawRequest;
}
namespace drift {
struct ProceduralRequest;
}

// One frame of a media mask's pixels. A video decodes through the preview path like any clip, so
// it uploads as YUV (or imports on the GPU) instead of being converted to RGBA on the CPU first,
// and it shares the reader cache the compositor's warm-up filled. A still stays an image.
//
// A Sequence mask has no file: `nested` is the sequence's scene for this frame, composed on the GPU.
struct MaskMediaFrame
{
    PreviewVideoFrame video;
    QImage image;
    std::shared_ptr<const struct GpuScene> nested;
    QSize nestedSize;

    bool isNull() const { return !video.isValid() && image.isNull() && !nested; }
    QSize size() const
    {
        if (nested)
            return nestedSize;
        return video.isValid() ? QSize(video.displayWidth(), video.displayHeight()) : image.size();
    }
};

// The preview's mask view: Overlay tints what the mask cuts away, Matte shows the folded coverage
// as grayscale. Only the preview sets it; export never does.
enum class MaskViewMode : quint8 { Off, Overlay, Matte };

// A single textured layer: the clip's source pixels plus everything needed to
// place it on the canvas. Prefer `video` when set (hardware frames stay on the
// GPU until the importer); then `vector`, drawn by Skia straight into the layer
// target; otherwise `source` is CPU RGBA (still image, or a QPainter raster of a
// text/shape clip). The GPU does the scaling, rotation, masking and blending.
// A shader-based clip in/out animation to run over the layer's isolated result. `params` already
// holds the fixed and instance values plus u_direction.
struct GpuShaderAnim
{
    QString cacheKey;
    const drift::GpuEffectDefinition *gpu = nullptr;
    QMap<QString, QVariant> params;
    double progress = 0.0;
    drift::TimeUs timeUs = 0;
};

// One video layer of a text clip, bottom first: `matte` is the layer's coverage (white on clear, the
// same size as the layer's `vector`) and the GPU shows `video` through it over everything beneath,
// then draws `above` (the layers up to the next video layer, null for none) over the result.
struct GpuTextFillStep
{
    PreviewVideoFrame video;
    std::shared_ptr<const drift::skia::VectorPainter> matte;
    std::shared_ptr<const drift::skia::VectorPainter> above;
    drift::TextTexture texture;
};

// A text clip whose fill or stroke is a video: `vector` holds the layers beneath the first video
// layer. `box` and `baseSize` are in the raster's pixels at the size the mattes were built.
struct GpuTextFill
{
    QList<GpuTextFillStep> steps;
    QRectF box;
    QSize baseSize;

    bool active() const { return !steps.isEmpty(); }
};

// A text clip's glyph index raster, built only when an effect on the clip asks for it: the same size
// as the layer's `vector`, plus the glyph, word and line counts the codes are normalised by.
struct GpuTextGlyphs
{
    std::shared_ptr<const drift::skia::VectorPainter> painter;
    std::array<float, 3> counts{};
};

// One instant inside a motion-blurred layer's shutter: the GpuLayer fields that place the layer, as
// they stand at that instant. `opacity` is the whole of it, fades and transform-layer parents included.
struct GpuMotionSample
{
    QRectF rect;
    double rotation = 0.0;
    drift::ClipPose3d pose3d;
    QTransform parent;
    bool hasParent = false;
    QMatrix4x4 viewProj;
    bool viewActive = false;
    double opacity = 1.0;
    QRectF maskRect; // as on GpuLayer
    double maskRotation = 0.0;
};

// The poses a motion-blurred layer is drawn at and averaged over. Fixed capacity, so a blurred
// layer costs one allocation per frame however many samples it takes.
struct GpuMotionPath
{
    static constexpr int kMaxSamples = 64;
    std::array<GpuMotionSample, kMaxSamples> samples;
    int count = 0;
};

// One instant inside a motion-blurred procedural clip's shutter: its scene evaluated for that instant,
// and what places it. The same instant's transform layers and camera, which `pose` shares with every
// other layer, are here in full, for a scene with depth of its own.
struct GpuProceduralSample
{
    std::shared_ptr<const drift::ProceduralRequest> request; // null: scaled away to nothing
    GpuMotionSample pose;
    bool parent3d = false; // as on GpuLayer
    QMatrix4x4 parentWorld;
    QMatrix4x4 parentEyeView;
    QMatrix4x4 toLights; // as on GpuLayer; the lights themselves are the frame's for every sample
};

// The scene camera's lens on one layer (engine/compositor/LensPass.h). Inactive unless the camera
// moves this layer and its depth of field or fog is on, and an inactive lens leaves the layer exactly as
// it was drawn before lenses existed. The depth they are measured at comes from the matrices
// the layer is drawn with, at draw time; `depth` only says where to read it.
struct GpuLens
{
    enum class Depth : quint8 {
        Texture,  // the depth the renderer drew (models, 3D text, 3D scenes in the shared world)
        Plane,    // a flat picture: 1/z is affine across it (clips, cards, compositions)
        Constant, // the clip's pivot (splats, which draw no depth)
    };
    bool active = false;
    drift::SceneLens lens; // the frame's, at this render scale
    Depth depth = Depth::Plane;
};

struct GpuLayer
{
    QImage source; // null => fully transparent layer (unless video or vector is set)
    PreviewVideoFrame video;
    // The clip's source frame: the normalized part of `video` the layer shows.
    QRectF videoCrop{0, 0, 1, 1};
    // Straighten applied before videoCrop is cut (Clip::sourceFrameAngle), degrees clockwise.
    double videoCropAngle = 0.0;
    // The largest the decoded media is drawn across the clip's scale keys, in canvas pixels. A
    // smaller source is enlarged to it before the effect chain runs. Empty for every other layer.
    QSize effectSize;
    // Skia-drawn content (text, shapes, Lottie). Declared whether or not Skia is compiled in so
    // the struct has one layout; without DRIFT_WITH_SKIA nothing ever sets it. When Skia cannot
    // draw it, `source` is the fallback if the builder filled one.
    std::shared_ptr<const drift::skia::VectorPainter> vector;
    GpuTextFill textFill;
    GpuTextGlyphs glyphs;
    // A glTF model drawn by GlModelRenderer straight into a full-canvas layer target.
    std::shared_ptr<const drift::model3d::ModelDrawRequest> model3d;
    // A Lua-built scene drawn by GlProceduralRenderer into a full-canvas layer target, like a model.
    std::shared_ptr<const drift::ProceduralRequest> procedural;
    // Motion blur of that scene: drawn once per sample and averaged. `procedural` stays the frame's
    // own instant, which the layer's masks, depth and placement come from. Null draws it once.
    std::shared_ptr<const std::vector<GpuProceduralSample>> proceduralMotion;
    // A composite clip's nested timeline, composed into a canvas-sized layer target.
    std::shared_ptr<const struct GpuScene> nested;
    QList<drift::Effect> effects;
    // The clip's shader intro and outro, in that order, active at this frame. Run on the isolated
    // layer, after its transform, effects, masks, opacity and camera.
    QList<GpuShaderAnim> shaderAnims;
    QList<drift::Mask> masks;
    // Index-parallel with `masks`: this frame's decoded coverage map for each Media entry, null
    // for parametric ones. Decoded by FrameCompositor, which is the only place that knows the time.
    QList<MaskMediaFrame> maskMedia;
    // Parallel to maskMedia: a brush fix for this frame (gray = coverage, alpha = painted), else null.
    QList<QImage> maskPatch;
    // Where the masks' frame sits when it is not the layer's own rect: the raster of text and shapes
    // reaches past the clip's frame, and whole-block text motion moves it behind a mask that stays
    // put. A clip drawn in place (model, procedural, extruded text) is a whole canvas, and its masks
    // take the clip's own pose and viewpoint. Null: the masks fill the layer. `maskSize` is the frame's size at rest, in canvas pixels,
    // which the masks are rasterized and feathered at.
    QRectF maskRect;
    double maskRotation = 0.0;
    QSize maskSize;
    // The decontaminated foreground, when a lone media mask carries one. Single rather than
    // index-parallel: it replaces the layer's colour outright, which only makes sense when one
    // media mask owns the coverage — see soleMediaIndex.
    MaskMediaFrame fgr;
    // The pictures and masks this layer's track params read, keyed "<effect index>/<param key>".
    // Built one level deep: an input carries none of its own, so a track cannot chain or cycle.
    QHash<QString, std::shared_ptr<const GpuLayer>> trackInputs;
    // The audio the layer's "audio" params read, keyed like trackInputs. globalAudio is the Timeline
    // mix, set only when an effect on the layer reads u_audioLevel, u_audioBass or u_audioBeat.
    QHash<QString, std::shared_ptr<const AudioFrame>> audioInputs;
    std::shared_ptr<const AudioFrame> globalAudio;
    QRectF rect;             // destination rect on the canvas, in canvas pixels
    // Pixels a "padding" effect added to each side of the layer target (x on the left and right, y on
    // top and bottom); `rect` already includes them. Set on the copy drawn after buildLayerTarget,
    // never by the scene builder.
    QPoint contentPad;
    double rotation = 0.0;   // degrees, clockwise, about the rect centre
    drift::ClipPose3d pose3d; // tilt and depth on top of rect/rotation, in canvas pixels
    bool flipH = false;
    bool flipV = false;
    // Transform layers over this clip's track, in canvas pixels; see drift::transformParentsAt.
    QTransform parent;
    bool hasParent = false;
    // The same for a layer with depth of its own (model3d, procedural), see TransformParent::in3d.
    bool parent3d = false;
    QMatrix4x4 parentWorld;
    QMatrix4x4 parentEyeView;
    // The shared viewpoint at this frame, world -> homogeneous canvas px: the scene camera's
    // (drift::cameraViewProjection), or the preview's free 3D view. Carried per layer rather than
    // read off the scene so modelMatrixFor stays a pure function of the layer, the same way
    // `parent` resolves a scene-level concept down to each layer. `viewActive` is false for any
    // project without a camera clip outside the 3D view, and that is what keeps every frame
    // rendered so far on the untouched per-clip path.
    QMatrix4x4 viewProj;
    bool viewActive = false;
    // The canvas the layer's rect is laid out on, when the frame being rendered is not it (the 3D
    // view renders the panel's frame around the project's): world space is centred on this one.
    QSizeF layoutCanvas;
    // A model lifted out of a composite clip: its world placement inside the nested timeline,
    // carried into the outer world through the composite's pose. Applied after `parent`; the
    // identity for every layer that was not lifted.
    QMatrix4x4 liftWorld;
    // The scene lights that reach this layer (a model, 3D text, splat, or 3D scene without a camera
    // of its own). Null when no light is on or the clip's sceneLighting is Off: the layer is then
    // drawn exactly as it was before scene lights existed. `toLights` maps its v_world into their
    // space (drift::gl::SceneLightInput).
    std::shared_ptr<const drift::SceneLights> sceneLights;
    QMatrix4x4 toLights;
    // The clip's settings, valid on those layers whether or not a light is on: with Add the own
    // lights stay, with Replace they go out while sceneLights is set (own ambient stays).
    drift::SceneLighting sceneLighting = drift::SceneLighting::Off;
    // A model's, 3D text's or splat's Clip::sceneToneMap and sceneExposure, which act only while
    // sceneLights is set.
    drift::SceneToneMap sceneToneMap = drift::SceneToneMap::None;
    float sceneExposure = 1.f;
    bool castsShadow = false;
    // Depth of field and fog. Applied after the layer's effects and its motion blur, before its shader
    // animations: a 3D layer's picture is changed inside buildLayerTarget, a flat one on its
    // isolated canvas-sized render.
    GpuLens lens;
    // Drawn already in place (a model clip renders itself through the viewpoint into a
    // canvas-sized target): the layer covers the canvas and is not placed a second time.
    bool screenSpace = false;
    // Transform motion blur: the layer's target is drawn once per sample, each pose at 1/count of
    // the weight, instead of once at the fields above. Null draws it once, as without blur.
    std::shared_ptr<const GpuMotionPath> motion;
    double opacity = 1.0;
    MaskViewMode maskView = MaskViewMode::Off;
    QColor maskViewTint = QColor(0xFF, 0x30, 0x30, 0x80);
    drift::TimeUs clipTimeUs = 0; // effect time base (relative to clip start)
    int frameRate = 0;            // the project's, for u_frameIndex; 0 reads as 30
    // The clip's frame history (drift::gl::FrameHistory.h): (historyScope, historyKey) names the
    // clip instance across composites, 0 for none. FrameCompositor sets both; the scope is its
    // own, so a preview, an export and a thumbnail never share one.
    quint64 historyScope = 0;
    quint64 historyKey = 0;
    // Past source frames to keep for this clip beyond what its effects ask for. A compositor pass
    // that wants the previous frame (optical-flow motion blur) sets 1 and fetches it with
    // pastSourceFrame(rt, layer.historyScope, layer.historyKey) once buildLayerTarget has run.
    int sourceHistoryFrames = 0;
    // Source frames before the current one, oldest first (the last is one project frame back),
    // decoded for a "historyExact" effect when the history ring could not hold them. Fewer than
    // asked at the start of the clip; empty when the ring already has them.
    std::vector<PreviewVideoFrame> pastVideo;
    // Source frames after the current one, nearest first (the first is one project frame ahead),
    // decoded for a "future" effect. Fewer than asked at the clip's end; empty while scrubbing.
    std::vector<PreviewVideoFrame> futureVideo;
    // For "historyUnits": "source" effects: the media's own frames around the one shown, as decoded
    // (oldest past first, then the future nearest first; `neighbourPast` of the first and
    // `neighbourFuture` of the rest, in playback order). Empty while scrubbing.
    std::vector<PreviewVideoFrame> neighbourVideo;
    int neighbourPast = 0;
    int neighbourFuture = 0;
    // The media's frame rate (0 when unknown), how far between the source frame shown and the next one in
    // playback order this frame falls (0..1), and how many source frames one project frame advances.
    float sourceFps = 0.f;
    float sourcePhase = 0.f;
    float sourceStep = 1.f;
    // This frame's baked face anchors, one per tracked slot, sampled by FrameCompositor. Carried
    // by value: the scene outlives the cache lookup that produced them.
    QList<drift::FaceAnchors> faceSlots;
    // This frame's depth map, when the chain has a "requires": "depth" effect and the clip has
    // been estimated. Shared, not copied: the sidecar's frame cache owns it.
    std::shared_ptr<const drift::DepthFrame> depth;
    // The 3D view only: draw the layer as a relief pushed back by `depth`, by this many quad-local
    // z units (world px) where the depth map is farthest. 0 draws the flat card. See DepthRelief.
    float reliefDepth = 0.f;
    // Depth occlusion ("depth.occlude"). On an occluder, emitDepthCanvas asks the compositor to
    // lay `depth` out on the canvas once the layer is drawn. On an occluded layer, occluderItem
    // is the scene index of that occluder, and wherever it is nearer than occludeDepth this layer
    // gives way.
    // Per-clip opt-in: let depth decide what covers this layer instead of the track order it was
    // emitted in. Set only for a clip whose 3D switch is on and whose blend is Normal; the
    // compositor gives the canvas a depth buffer when any layer in the scene asks for this.
    bool depthOcclude = false;
    bool emitDepthCanvas = false;
    int occluderItem = -1;
    float occludeDepth = 0.f;
    float occludeSoftness = 0.f;
    bool occludeCutout = false;
    bool valid = false;

    bool hasPixels() const
    {
        return video.isValid() || vector != nullptr || model3d != nullptr || procedural != nullptr
               || nested != nullptr
               || !source.isNull();
    }
};

// One drawable in the scene: either a plain layer, or a transition that mixes
// two isolated layers through a shader.
struct GpuItem
{
    bool isTransition = false;
    bool isAdjustment = false;
    drift::BlendMode blend = drift::BlendMode::Normal;

    GpuLayer layer; // when !isTransition

    GpuLayer from; // when isTransition
    GpuLayer to;
    QString transitionKey;
    const drift::GpuEffectDefinition *transitionGpu = nullptr;
    QMap<QString, QVariant> transitionParams;
    double progress = 0.0;
    drift::TimeUs transitionTimeUs = 0;
};

// Everything needed to render one composited frame, with no reference to the
// project model. FrameCompositor builds this (pure data, no pixels touched);
// GpuCompositor renders it.
struct GpuScene
{
    QSize canvasSize;
    // Which preview stream's presentation ring a texture render draws into.
    int previewStream = 0;
    QColor backgroundColor = Qt::black;
    bool backgroundBlur = false;
    double blurStrengthPx = 20.0;
    int blurScalePercent = 100;
    QSize blurReferenceSize; // project dimensions for the blur sample spacing
    QRectF blurReferenceRect; // blur sampling bounds in canvas pixels
    // The bottommost video/image item, or -1. The blur samples the canvas as it stands once this item
    // is drawn, so titles, logos and picture-in-picture clips above it stay out of the fill.
    int blurReferenceItem = -1;
    QList<GpuItem> items; // back-to-front
    // Paused preview: keep converted video sources on the GPU between composites.
    bool cacheVideoSources = false;
    // Width of the small readback GpuFrameTexture::scopeImage gets for the scopes; 0 skips it.
    int scopeReadbackWidth = 0;
    // The preview's 3D mode: every layer is placed through `editorViewProj` (world -> homogeneous
    // canvas px), and the scene camera at `editorCamera` is drawn as a guide. Never set on export.
    bool editorView = false;
    QMatrix4x4 editorViewProj;
    // The guides drawn into the 3D view: grid, stage, camera, selection. See EditorOverlay.
    QList<drift::EditorLine> editorLines;
    // The bake this frame was read from, empty when it was composited live.
    QString bakeId;
    // The FrameCompositor (and stream) this scene was built by; GpuLayer::historyScope's owner,
    // and the unit whose unused frame histories are dropped once the scene is composed.
    quint64 historyScope = 0;
};

// A composited frame still living in GPU memory. The texture belongs to the GL
// runtime's presentation ring — the receiver must not delete it, and must stop
// using it once a few more frames have been composited.
struct GpuFrameTexture
{
    unsigned int textureId = 0;
    QSize size;
    // Readback fallback, filled only when the compositor's context is not in the scene
    // graph's share group: Qt Quick runs on a non-OpenGL API, or an Android driver refused
    // sharing. textureId is unusable there. Premultiplied ARGB32, ready to upload.
    QImage image;
    // Small upright copy of the canvas for the scopes, only when GpuScene asked for one.
    QImage scopeImage;
    // The bake the frame came from, empty when composited live.
    QString bakeId;

    bool isValid() const { return !size.isEmpty() && (textureId != 0 || !image.isNull()); }
};

// Composites a GpuScene entirely on the GPU. Returns a null image if OpenGL is
// unavailable, which lets FrameCompositor fall back to its CPU path.
namespace GpuCompositor {

// Composite and read back to a QImage. Used by export, thumbnails and tools.
QImage render(const GpuScene &scene);

// Composite and leave the result on the GPU. Used by the preview, which hands
// the texture straight to the scene graph — no readback, no re-upload.
GpuFrameTexture renderToTexture(const GpuScene &scene);

// Export path: compose, convert to BT.709 limited NV12, pack into an async
// PBO. `slot` is 0 .. kExportNv12Slots-1. finishExportNv12 waits and copies.
inline constexpr int kExportNv12Slots = 3;
// `forCuda` leaves the planes in GL textures for finishExportNv12ToCuda instead of packing
// them for readback; the two finishers are not interchangeable for a given slot.
bool beginExportNv12(const GpuScene &scene, int outW, int outH, int slot, bool forCuda = false);
bool finishExportNv12(int slot, uint8_t *y, int yStride, uint8_t *uv, int uvStride, int width,
                      int height);
// NVENC's frame filled device-side from the slot's planes: no readback, no re-upload. `dst`
// is an AV_PIX_FMT_CUDA/NV12 frame from the encoder's frames context.
bool finishExportNv12ToCuda(int slot, AVFrame *dst);

// Where the layer's quad lands on the canvas, in canvas pixels, as the draw will place it.
QSizeF drawnSize(const GpuLayer &layer, const QSize &canvas);

bool isAvailable();

// Largest canvas edge the GL driver accepts; 0 when OpenGL is unavailable.
int maxCanvasDimension();

// Why the compositor is unusable, for the preview's error state and the debug
// report. A snapshot: unlike isAvailable() it never forces a bring-up attempt,
// so call that first when you want one made.
drift::gl::GlStatusInfo status();

// How the last preview video frame reached the GPU: "cuda-interop", "vaapi-dmabuf",
// "d3d11-interop", "mediacodec-image", "cpu-roundtrip", or "none". A stable untranslated id, like drift::gl::statusId() — each
// presentation site maps it to its own catalogue. Exposed here rather than from GlRuntime so
// the playback layer can read it without pulling in the engine-private runtime header.
QString previewUploadPathId();

// Why a zero-copy importer turned the last preview frame down, in the importer's own words, or
// empty when none was asked. Paired with previewUploadPathId(): "cpu-roundtrip" with a reason
// is an importer declining, without one it is simply a frame no importer was offered. Exposed
// here for the same reason as the id above.
QString zeroCopyDeclineReason();

// How many preview composites may be in flight at once. The presentation ring holds one
// target per in-flight frame plus the one the scene graph is still sampling, so this is the
// ring depth less one — going past it would have a worker draw into the target on screen.
// GpuCompositor.cpp static_asserts the ring against this so the two cannot drift apart.
inline constexpr int kMaxPreviewComposites = 2;

// True when the render GPU is a Sandy/Ivy Intel iGPU: Auto decode stays on
// software and the compositor runs one frame at a time. PCI of the sole adapter
// answers before GL is up; the renderer string answers after.
bool previewGpuIsLimited();

} // namespace GpuCompositor
