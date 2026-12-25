#pragma once

#include "engine/compositor/GpuCompositor.h"
#include "engine/render3d/scene/EditorView3d.h"
#include "core/project/Project.h"
#include "core/base/Time.h"
#include "engine/render2d/text/TextLayout.h"

#include <QColor>
#include <QHash>
#include <QImage>
#include <QString>
#include <QStringList>
#include <functional>

#include <memory>

namespace drift {
class BakeReaderPool;
}

// What prepare() last asked of each clip's frame history, so past frames are decoded only when the
// GPU ring cannot already hold them. Defined in FrameCompositor.cpp.
struct ExactHistoryTracker;

// Preview canvas as a fraction of project resolution. Below this, text and effect
// radii collapse to subpixels. The compositor only goes past 1.0 when export raises RenderOptions::maxScale.
inline constexpr double kMinPreviewScale = 0.02;
inline constexpr int kMinPreviewScalePercent = 2;

// Composites all visible tracks into a single RGBA frame at timeline time T.
class FrameCompositor
{
public:
    struct RenderOptions
    {
        double previewScale = 1.0;
        // Ceiling for previewScale. Only export raises it, to render above project size.
        double maxScale = 1.0;
        // How far ahead of this frame the decoders keep buffering, in source
        // time. Only realtime playback sets it; a paused preview would just be
        // decoding frames an edit is about to invalidate.
        drift::TimeUs readAheadUs = 0;
        // Read low-res preview proxies where they exist. Only live playback sets it; export and
        // every other caller must see the original pixels.
        bool allowProxies = false;
        // Reuse converted video frames across composites. Only the paused preview sets it: an
        // edit there re-renders the same source frames, where playback never repeats one.
        bool cacheVideoSources = false;
        // Width of the scope readback (GpuFrameTexture::scopeImage); 0 means none is wanted.
        int scopeReadbackWidth = 0;
        // Scrubbing: a video layer may show the nearest frame that is cheap to get (cached, or
        // the keyframe at or before the time) instead of decoding forward to the exact one. The
        // caller asks again without it once the gesture settles.
        bool approximateSeek = false;
        // Audio params: a source whose onsets are not computed yet is analysed in the background
        // and its beat reads 0 until it is. Only the preview sets it; export and every other caller
        // wait, so a frame never depends on how fast the analysis happened to run.
        bool deferAudioAnalysis = false;
        // An Environment clip's panorama that is not read yet is read in the background, and the clip gives
        // plain grey light until it is. Only the preview sets it.
        bool deferEnvironmentMaps = false;
        // Show a baked range's frame instead of compositing it. Range baking turns it off so a
        // bake never reads another.
        bool useBakes = true;
        // The frame is for a file (export, bake): procedural scripts get the longer wall-clock limit.
        bool exporting = false;
        // Draw procedural clips without their motion blur, which evaluates and draws the scene
        // several times over. Only live playback sets it; approximateSeek leaves the blur out too.
        bool skipProceduralBlur = false;
        // How long one output frame lasts, which a clip's motion blur shutter is a fraction of.
        // 0 takes the project's frame rate; export sets its own when it renders at another rate.
        drift::TimeUs frameDurationUs = 0;
        // The preview's 3D mode: the scene seen from the editor's free viewpoint, with the camera
        // and the stage drawn as guides. Only the preview sets it; export never does.
        struct EditorView
        {
            bool active = false;
            drift::EditorView3d view;
            // Bumped by the preview on every view change, so two requests at the same playhead
            // with different views are not taken for the same frame.
            quint64 serial = 0;
            // The selected clip, whose box, and the camera's frame on whose plane, the view draws.
            QString selectedClipId;
            // In that clip's scene, the scene graph nodes whose results get a box of their own, and its
            // colour (invalid = the selection's).
            std::vector<std::string> selectedNodes;
            QColor nodeColor;
            // The view is being dragged: the preview drops its supersampling to keep up.
            bool navigating = false;
            // The floor grid: drawn or not, and its spacing in project px (0 picks one from the canvas).
            bool showGrid = true;
            double gridSize = 0.0;
            // The size of the frame to render, in px: the panel's aspect rather than the
            // project's, supersampled while still. Empty renders the project's frame.
            QSize target;
        };
        EditorView editor;
        // PreviewStream the frame is for; only picks the presentation ring it is drawn into.
        int stream = 0;

        // The text clip being edited in place on the preview. It stays visible, at rest (no
        // in/out/loop animation), with a caret, a selection and a preedit underline drawn over
        // it by a separate layer that the clip's effects do not touch. Offsets are UTF-16 into
        // the text as rendered, preedit included. Only the preview sets it; export never does.
        struct TextEditDecor
        {
            QString clipId;
            int cursor = -1;
            int selStart = -1;
            int selEnd = -1;
            int preeditStart = -1;
            int preeditLength = 0;
            QColor caretColor;     // invalid = white
            QColor selectionColor; // invalid = translucent blue

            bool active() const { return !clipId.isEmpty(); }
            bool operator==(const TextEditDecor &other) const = default;
        };
        TextEditDecor textEdit;

        // The preview's mask view of one clip: its mask drawn as a tinted overlay or as a matte.
        // Honoured by the GPU path only; export and thumbnails never set it.
        struct MaskView
        {
            QString clipId;
            MaskViewMode mode = MaskViewMode::Off;
            bool operator==(const MaskView &other) const = default;
        };
        MaskView maskView;
        // The Overlay view's tint for the part the mask cuts away; its alpha is the strength.
        QColor maskViewTint = QColor(0xFF, 0x30, 0x30, 0x80);
    };

    // The media time a mask reads at (before looping); exposed so tests can pin the time bases.
    static drift::TimeUs maskMediaSourceTimeUs(const drift::Clip &host, const drift::Mask &mask,
                                               drift::TimeUs adjustmentStartUs, drift::TimeUs adjustmentSrcInUs,
                                               drift::TimeUs timelineUs);

    // How a text clip is laid out at `timelineUs`, as the compositor will draw it: the layout rect
    // (the clip's scaled box in canvas px at renderScale, before any rotation about its centre, which
    // is the clip's position unless an anchor is set) and the shaped block for
    // `renderedText`. The inline editor maps its caret and selection geometry through this, so
    // the two cannot disagree.
    struct TextEditGeometry
    {
        std::shared_ptr<const drift::text::FragmentSet> set;
        QRectF boundsRect;
        QRectF layoutRect;
        double rotation = 0.0; // degrees clockwise about layoutRect.center()
        // The render scale the text is painted at: renderScale times the clip's scale.
        double contentScale = 1.0;
    };
    static TextEditGeometry textEditGeometry(const drift::Clip &clip, const QString &renderedText,
                                             drift::TimeUs timelineUs, int projectWidth, int projectHeight,
                                             double renderScale);

    // The cue and the word (as indices into the clip's own cues and their words) under a canvas point
    // (project px) of the caption on screen at timelineUs, or -1/-1.
    struct SubtitleWordHit
    {
        int cue = -1;
        int word = -1;
    };
    static SubtitleWordHit subtitleWordAt(const drift::Clip &clip, drift::TimeUs timelineUs, int projectWidth,
                                          int projectHeight, double renderScale, const QPointF &canvasPoint);

    void setProject(const drift::Project *project) { m_project = project; }
    // Where baked frames come from (see RenderOptions::useBakes). `owner` keeps this compositor's
    // decoders apart from other compositors sharing the pool: the preview and an export run each
    // pass their own.
    void setBakeSource(std::shared_ptr<drift::BakeReaderPool> bakes, int owner = 0)
    {
        m_bakes = std::move(bakes);
        m_bakeOwner = owner;
    }
    // Nested sequence views are built from the project and reused across composites of it. The
    // owner calls this whenever the project behind the pointer changes; comparing pointers here
    // cannot tell, since a new snapshot can land at a freed one's address.
    void clearNestedViewCache() const { m_nestedViews.clear(); }

    // Drop the decoded-still cache (image clips and stickers, scaled to the render canvas). Pure
    // derived pixels — a cleared entry costs one re-read of the file. For the Android
    // application-state handler. Safe from any thread.
    static void clearStillImageCache();

    // The clips the camera moves but its depth of field and fog leave as they are at `timelineUs`: flat clips with
    // depth occlusion on, and the flat clips whose depth map occludes another. Both draw against the
    // canvas's depth test, which the isolated picture the lens works on does not have. Empty while
    // the camera has neither on. Reads the project only, so it is cheap on any thread.
    static QStringList lensSkippedClipIds(const drift::Project &project, drift::TimeUs timelineUs);

    // Why the clip's extruded text is drawn flat at its last built frame (emoji only, over the mesh
    // caps), or empty when it is drawn as a solid or is not solid text. For the inspector to show.
    // Safe from any thread.
    static QString solid3dFallbackReason(const QString &clipId);
    // Called with the clip id, from the render thread, whenever that reason changes. The owner
    // posts it to the GUI thread. Pass an empty function to clear it.
    static void setSolid3dFallbackListener(std::function<void(const QString &clipId)> listener);

    QImage compositeAt(drift::TimeUs timelineUs) const;
    QImage compositeAt(drift::TimeUs timelineUs, const RenderOptions &options) const;

    // Composite and leave the frame on the GPU. Returns an invalid handle when
    // OpenGL is unavailable, in which case callers should use compositeAt.
    GpuFrameTexture compositeToTextureAt(drift::TimeUs timelineUs, const RenderOptions &options) const;

    // Builds the GPU scene for T without composing. Used by the export pipeline
    // so decode/scene-build can overlap the previous frame's GL work.
    bool buildSceneAt(drift::TimeUs timelineUs, const RenderOptions &options, GpuScene *sceneOut) const;

private:
    // Shared by both entry points: resolves the canvas size, warms the decoders
    // and builds the scene. Returns false when there is nothing to render.
    bool prepare(drift::TimeUs timelineUs, const RenderOptions &options, GpuScene *sceneOut, int *widthOut,
                 int *heightOut, double *renderScaleOut) const;


    // Fills `sceneOut` from a bake and returns true when one covers the frame and nothing in
    // `options` needs the live composite.
    bool prepareFromBake(drift::TimeUs timelineUs, const RenderOptions &options, GpuScene *sceneOut,
                         int width, int height, double renderScale) const;

    static quint64 nextHistoryId();
    static std::shared_ptr<ExactHistoryTracker> makeExactHistory();

    const drift::Project *m_project = nullptr;
    // Names this compositor's frame histories apart from every other one's (GpuScene::historyScope).
    quint64 m_historyId = nextHistoryId();
    std::shared_ptr<ExactHistoryTracker> m_exactHistory = makeExactHistory();
    std::shared_ptr<drift::BakeReaderPool> m_bakes;
    int m_bakeOwner = 0;
    mutable QHash<QString, std::shared_ptr<const drift::Project>> m_nestedViews;
};

Q_DECLARE_METATYPE(FrameCompositor::RenderOptions)
