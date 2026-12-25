#include <QtTest>
#include "core/project/parts/SaveParts.h"
#include "TestClipLayout.h"

#include <functional>

#include <QFontDatabase>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QScopeGuard>
#include <QOpenGLExtraFunctions>

#include "core/project/Project.h"
#include "engine/addons/AddonRegistry.h"
#include "engine/compositor/FrameCompositor.h"
#include "engine/gpu/GlRuntime.h"
#include "engine/compositor/GpuCompositor.h"
#include "engine/gpu/effects/GpuEffectExecutor.h"
#include "engine/render3d/splats/GlSplatRenderer.h"
#include "engine/render3d/models/GlModelRenderer.h"
#include "engine/render3d/models/ModelAnimation.h"
#include "engine/render3d/models/ModelClipRenderer.h"
#include "engine/render3d/procedural/GlProceduralTargets.h"
#include "engine/render3d/splats/SplatAsset.h"
#include "engine/packages/assets/EmojiCatalog.h"
#include "engine/packages/assets/FontCatalog.h"
#include "engine/project/ProjectDependencies.h"
#include "engine/render2d/skia/SkiaRuntime.h"
#include "engine/render2d/skia/SkiaShading.h"
#include "engine/render2d/shapes/SkiaShapePainter.h"
#include "engine/render2d/shapes/SvgShapeImport.h"
#include "core/shapes/ShapePath.h"
#include "engine/render2d/text/SkiaTextGeometry.h"
#include "engine/render2d/text/SkiaTextPainter.h"
#include "engine/render2d/text/SkiaTextEffects.h"
#include "engine/render2d/text/TextLayout.h"
#include "engine/render2d/text/TextPieceMatrices.h"
#include "engine/render3d/text/TextMesh.h"
#include "engine/render3d/text/TextSolidDraw.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "engine/render2d/generators/ParticleSim.h"
#include "core/text/TextLook.h"
#include "engine/render2d/skia/VectorPainter.h"

#include "include/core/SkBlurTypes.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkContourMeasure.h"
#include "include/core/SkM44.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkPathEffect.h"
#include "include/core/SkRect.h"
#include "include/core/SkShader.h"
#include "include/core/SkString.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkRuntimeEffect.h"
#include "include/effects/SkShaderMaskFilter.h"
#include "include/effects/SkTrimPathEffect.h"

using namespace drift;

Q_DECLARE_METATYPE(drift::TextStyle)

// fonts/ is addon content (gitignored; tests.yml stages it from Drift-Addons). A packaging
// build such as the Arch PKGBUILD's check() has none, and then "Inter" resolves to whatever Qt
// falls back to — placeholder boxes in a font-less container — which is not what these tests
// measure. Same guard as tst_engine.
#define SKIP_WITHOUT_FONTS()                                                                        \
    do {                                                                                            \
        if (fontCatalog().isEmpty())                                                                \
            QSKIP("font bundle not present — see recipes/fetch-fonts.py in drift-addons");          \
    } while (false)

namespace {

// An opaque red square at (10,10)-(30,30) and a half-transparent red one at (40,10)-(60,30).
// Straight-alpha readback must give (255,0,0,128) for the second, not the premultiplied
// (128,0,0,128) Skia produces.
class TwoSquares : public skia::VectorPainter
{
public:
    explicit TwoSquares(quint64 key = 0) : m_key(key) {}
    QSize size() const override { return QSize(80, 40); }
    quint64 cacheKey() const override { return m_key; }
    void paint(SkCanvas &canvas) const override
    {
        SkPaint opaque;
        opaque.setColor(SK_ColorRED);
        canvas.drawRect(SkRect::MakeXYWH(10, 10, 20, 20), opaque);
        SkPaint half;
        half.setColor(SkColorSetARGB(128, 255, 0, 0));
        canvas.drawRect(SkRect::MakeXYWH(40, 10, 20, 20), half);
    }

private:
    quint64 m_key;
};


// Every Skia primitive the text rework leans on, drawn side by side on one 320x80 canvas so the
// CPU and Ganesh paths can be checked with the same pixel probes:
//   A (10..70)   SkSL runtime shader over a child shader
//   B (90..150)  shader mask filter: a horizontal alpha ramp
//   C (170..230) stroked line trimmed to its first half
//   D (260..300) outer-blur mask filter (hollow inside, halo outside)
//   E (10..70, rows 2..12) OKLab-interpolated gradient
//   F (90..150, rows 62..78) saveLayer whose paint carries a mask filter (probe only)
class PrimitiveProbe : public skia::VectorPainter
{
public:
    QSize size() const override { return QSize(320, 80); }
    quint64 cacheKey() const override { return 0; }
    void paint(SkCanvas &canvas) const override
    {
        static const char kSksl[] =
            "uniform half4 uColor; uniform shader base;"
            "half4 main(float2 p) { return base.eval(p) * uColor; }";
        const SkRuntimeEffect::Result effect = SkRuntimeEffect::MakeForShader(SkString(kSksl));
        if (effect.effect) {
            SkRuntimeEffectBuilder builder(effect.effect);
            builder.uniform("uColor") = SkV4{0.0f, 1.0f, 0.0f, 1.0f};
            builder.child("base") = SkShaders::Color(SK_ColorWHITE);
            SkPaint p;
            p.setShader(builder.makeShader());
            canvas.drawRect(SkRect::MakeXYWH(10, 20, 60, 40), p);
        }

        const SkPoint rampPts[2] = {{90, 0}, {150, 0}};
        const SkColor4f rampColors[2] = {SkColors::kWhite, SkColors::kTransparent};
        const float rampPos[2] = {0.0f, 1.0f};
        const SkGradient::Colors rampStops{SkSpan<const SkColor4f>(rampColors, 2),
                                           SkSpan<const float>(rampPos, 2), SkTileMode::kClamp};
        const SkGradient ramp{rampStops, SkGradient::Interpolation{}};
        {
            SkPaint p;
            p.setColor(SK_ColorRED);
            p.setMaskFilter(SkShaderMaskFilter::Make(SkShaders::LinearGradient(rampPts, ramp)));
            canvas.drawRect(SkRect::MakeXYWH(90, 20, 60, 40), p);
        }
        {
            SkPathBuilder pb;
            pb.moveTo(170, 40);
            pb.lineTo(230, 40);
            SkPaint p;
            p.setColor(SK_ColorBLUE);
            p.setStyle(SkPaint::kStroke_Style);
            p.setStrokeWidth(8);
            p.setPathEffect(SkTrimPathEffect::Make(0.0f, 0.5f));
            canvas.drawPath(pb.detach(), p);
        }
        {
            SkPaint p;
            p.setColor(SK_ColorWHITE);
            p.setMaskFilter(SkMaskFilter::MakeBlur(kOuter_SkBlurStyle, 4.0f));
            canvas.drawRect(SkRect::MakeXYWH(260, 25, 40, 30), p);
        }
        {
            const SkPoint pts[2] = {{10, 0}, {70, 0}};
            const SkColor4f colors[2] = {SkColors::kRed, SkColors::kBlue};
            const SkGradient::Colors stops{SkSpan<const SkColor4f>(colors, 2), SkSpan<const float>(rampPos, 2),
                                           SkTileMode::kClamp};
            SkGradient::Interpolation interp;
            interp.fColorSpace = SkGradient::Interpolation::ColorSpace::kOKLab;
            const SkGradient grad{stops, interp};
            SkPaint p;
            p.setShader(SkShaders::LinearGradient(pts, grad));
            canvas.drawRect(SkRect::MakeXYWH(10, 2, 60, 10), p);
        }
        {
            SkPaint layer;
            layer.setMaskFilter(SkShaderMaskFilter::Make(SkShaders::LinearGradient(rampPts, ramp)));
            const SkRect bounds = SkRect::MakeXYWH(90, 62, 60, 16);
            canvas.saveLayer(&bounds, &layer);
            SkPaint p;
            p.setColor(SK_ColorWHITE);
            canvas.drawRect(bounds, p);
            canvas.restore();
        }
    }
};

GpuScene sceneWith(std::shared_ptr<const skia::VectorPainter> painter)
{
    GpuScene scene;
    scene.canvasSize = QSize(96, 64);
    scene.backgroundColor = Qt::black;
    GpuItem item;
    item.layer.vector = std::move(painter);
    item.layer.rect = QRectF(8, 8, 80, 40);
    item.layer.valid = true;
    scene.items.push_back(item);
    return scene;
}

// Straight glReadPixels (unpremultiplied afterwards when the target holds premultiplied pixels): GlRuntime::readTarget goes through QOpenGLFramebufferObject::toImage,
// which assumes premultiplied pixels and would silently "fix" the alpha under test.
QImage readStraight(QOpenGLExtraFunctions *gl, const gl::GlTarget &target)
{
    QImage out(target.width, target.height, QImage::Format_RGBA8888);
    target.fbo->bind();
    gl->glFinish();
    gl->glReadPixels(0, 0, target.width, target.height, GL_RGBA, GL_UNSIGNED_BYTE, out.bits());
    target.fbo->release();
    if (target.premultiplied) {
        QImage premul(out.bits(), out.width(), out.height(), QImage::Format_RGBA8888_Premultiplied);
        return premul.convertToFormat(QImage::Format_RGBA8888);
    }
    return out;
}

bool near(QRgb a, QRgb b, int tol = 2)
{
    return qAbs(qRed(a) - qRed(b)) <= tol && qAbs(qGreen(a) - qGreen(b)) <= tol
        && qAbs(qBlue(a) - qBlue(b)) <= tol && qAbs(qAlpha(a) - qAlpha(b)) <= tol;
}

// Coverage summary of a straight-alpha image: total alpha mass, where that mass sits and its
// mean colour. Coarse enough to survive two antialiasers (Skia's raster AA quantizes edge
// coverage where QPainter's is exact-area), fine enough to catch a missing stroke, a flipped
// gradient or a dash pattern in the wrong units.
struct Coverage
{
    double mass = 0; // sum of alpha / 255
    QPointF centroid;
    double r = 0, g = 0, b = 0;
};

Coverage coverageOf(const QImage &image)
{
    Coverage c;
    double sx = 0, sy = 0;
    const QImage img = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const double a = qAlpha(row[x]) / 255.0;
            if (a <= 0.0)
                continue;
            c.mass += a;
            sx += x * a;
            sy += y * a;
            c.r += qRed(row[x]) * a;
            c.g += qGreen(row[x]) * a;
            c.b += qBlue(row[x]) * a;
        }
    }
    if (c.mass > 0) {
        c.centroid = QPointF(sx / c.mass, sy / c.mass);
        c.r /= c.mass;
        c.g /= c.mass;
        c.b /= c.mass;
    }
    return c;
}

const QList<ShapeKind> &allShapeKinds()
{
    static const QList<ShapeKind> kinds = {
        ShapeKind::Rectangle,    ShapeKind::RoundedRectangle, ShapeKind::Square,
        ShapeKind::Ellipse,      ShapeKind::Triangle,         ShapeKind::RightTriangle,
        ShapeKind::Diamond,      ShapeKind::Pentagon,         ShapeKind::Hexagon,
        ShapeKind::Octagon,      ShapeKind::Parallelogram,    ShapeKind::Trapezoid,
        ShapeKind::Arrow,        ShapeKind::DoubleArrow,      ShapeKind::BlockArrow,
        ShapeKind::CurvedArrow,  ShapeKind::Chevron,          ShapeKind::SpeechBubble,
        ShapeKind::SpeechBubbleRect, ShapeKind::ThoughtBubble, ShapeKind::Callout,
        ShapeKind::Star,         ShapeKind::LightningBolt,    ShapeKind::Cloud,
        ShapeKind::Heart,        ShapeKind::Cross,            ShapeKind::Burst,
        ShapeKind::Banner,       ShapeKind::Ring,             ShapeKind::Pie,
        ShapeKind::Arc,          ShapeKind::Crescent,         ShapeKind::Pill,
        ShapeKind::Frame,        ShapeKind::Polygon,          ShapeKind::Gear,
        ShapeKind::Seal,         ShapeKind::Shield,           ShapeKind::Teardrop,
        ShapeKind::LocationPin,  ShapeKind::Tag,              ShapeKind::Bookmark,
        ShapeKind::Checkmark,    ShapeKind::XMark,
    };
    return kinds;
}

Project shapeProject(const ShapeStyle &style)
{
    Project project;
    project.setResolution(160, 120);
    project.tracks().clear();
    project.tracks().append(Track{.id = {}, .type = TrackType::Shape, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    Clip clip;
    clip.id = QStringLiteral("shape");
    clip.type = ClipType::Shape;
    clip.timelineStart = 0;
    clip.timelineDuration = secondsToUs(1.0);
    clip.shapeStyle = style;
    setTestRect(clip, 20.0, 10.0, 120.0, 100.0);
    project.tracks()[0].clips.append(clip);
    return project;
}

} // namespace

class SkiaTest : public QObject
{
    Q_OBJECT

private slots:
    void grContextAttaches();
    void paintToTargetRoundTrip();
    void splatClipDrawsAtCentre();
    void restoresGlState();
    void rasterizeMatchesGpu();
    void fragmentWipeMatchesGpu();
    void fragmentWipeCutsStackedExtrude();
    void tightLineHeightKeepsDescenders();
    void spokenWordGrowthReservesGaps();
    void spokenWordGrowthReservesArabicGaps();
    void fragmentWipeCutsEmoji();
    void cacheServesStaticPainters();
    void compositorRendersVectorLayer();
    void sceneUnchangedAfterSkiaUse();
    void svgShapeImportReadsTransformsAndEvenOdd();
    void svgShapeImportKeepsOpenLinesAndSkipsDefs();
    void allShapeKindsRasterize_data();
    void allShapeKindsRasterize();
    void shapePainterCacheKey();
    void shapeStrokeAlignAndBleed();
    void shapeCornerRadiusRoundsAnyKind();
    void shapeTrimAndDashRemoveMass();
    void shapeShadowOffsetsSilhouette();
    void keyframedShapeStrokeGrowsOverTime();
    void openPathStrokesCentredWithCaps();
    void compositorDrawsShapeThroughSkia();
    void textPainterCacheKeys();
    void captionWordClockEffects();
    void neonFlickerIsAnimated();
    void textParticlesHandOffCleanly();
    void textParticleCachesSurviveKeyframedColour();
    void longShadowSweepsAndFades();
    void longShadowHoldsCanvasDirection();
    void glowAnimatorScalesGlowLayers();
    void keyframedTextGrowsOverTime();
    void userFontImportResolvesAndRemoves();
    void systemFontFamiliesAreListed();
    void variableFontWeightAxis();
    void fontsRoundTripThroughABundle();
    void restrictedFontsAreNotEmbedded();
    void missingFontsCoverRolesCuesAndAddons();
    void addonFontFamiliesAreRecordedAndReported();
    void gradientFillSweepsTheBlock();
    void pathBendArchesTheLine();
    void emojiOutlineDrawsARing();
    void systemEmojiFallbackDraws();
    void textPrimitivesRender();
    void fragmentAnimationRendersPerCharacter();
    void bleedIsTimeInvariant();
    void shadingLayersCompositeInOrder();
    void knockoutCutsTextOutOfFramePanel();
    void videoFillPassesSplitTheStack();
    void videoFillHonoursLayerOrder();
    void videoFillSourceTravelsWithTheBundle();
    void videoFillSplitOnlyWhereLayersSitAboveIt();
    void glyphIndexRasterEncodesEachGlyph();
    void gradientOffsetShiftsColour();
    void wipeMaskRevealsBottomUp();
    void caretDrawsAfterLastVisibleFragment();
    void inlineCaretIsMonotonicOnALatinLine();
    void inlineCaretRunsRightToLeftInArabic();
    void inlineCaretNeverStopsInsideASinhalaConjunct();
    void inlineHitTestInvertsCaretRect();
    void inlineCaretOnEmptyAndBlankLines();
    void inlineSelectionSpansWrappedLines();
    void inlineLineAndWordNavigation();
    void inlineDecorRendersAndExportNeverCarriesIt();
    void arabicTextShapesRightToLeft();
    void layoutIsDeterministic();
    void textRangesRoundTripUtf16();
    void complexScriptsShapeWithoutMissingGlyphs();
    void characterPiecesNeverSplitShapingClusters();
    void skslEffectsCompileAndRender();
    void shadingBlendersMatchFormulas_data();
    void shadingBlendersMatchFormulas();
    void textLookRenders();
    void textPacksRender();
    void textPieceMotionMatchesGolden();
    void textMeshCountsAndTopology();
    void textMeshOverlappingGlyphs();
    void textMeshThinBevelStaysValid();
    void textMeshCapAndCache();
    void solidTextRowsMatchPainterMatrices();
    void solidTextReusesMeshAndPose();
    void solidTextStyleHashSeesSolid();
    void solidTextDrawsDepth();
    void solidTextMatchesFlatBounds();
    void solidTextTiltShowsSide();
    void solidTextDepthOccludesAgainstModel();
    void solidTextEmojiFallsBackToFlat();
};

void SkiaTest::grContextAttaches()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GL unavailable");
    bool ok = false;
    gl::runtime().exec([&] { ok = skia::SkiaRuntime::acquire(gl::runtime()) != nullptr; });
    QVERIFY(ok);
    QVERIFY(gl::runtime().skia);
}

void SkiaTest::splatClipDrawsAtCentre()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GL unavailable");
    auto splat = std::make_shared<SplatData>();
    const float pts[][3] = {{0, 0, 0}, {0.3f, 0.1f, 0.2f}, {-0.3f, -0.1f, -0.2f}, {1, 1, 1}, {-1, -1, -1}};
    for (const auto &p : pts) {
        splat->positions.insert(splat->positions.end(), p, p + 3);
        splat->rotations.insert(splat->rotations.end(), {1.f, 0.f, 0.f, 0.f});
        splat->scales.insert(splat->scales.end(), {0.15f, 0.15f, 0.15f});
        splat->colors.insert(splat->colors.end(), {255, 255, 255, 255});
    }
    splat->count = 5;
    splat->fitMin = QVector3D(-1, -1, -1);
    splat->fitMax = QVector3D(1, 1, 1);
    // Fitting the box to a 32 px square leaves the outer two splats' 3-sigma reach short of the corners.
    model3d::ModelDrawRequest request;
    request.splat = splat;
    request.rect = QRectF(16, 16, 32, 32);
    request.canvas = QSizeF(64, 64);

    QImage out;
    gl::runtime().exec([&] {
        gl::GlRuntime &rt = gl::runtime();
        const QMatrix4x4 view = cameraViewProjection(defaultSceneCamera(QSizeF(64, 64)), QSizeF(64, 64));
        gl::GlTarget target = gl::drawSplatClip(rt, rt.functions(), request, QSize(64, 64), view);
        QVERIFY(target.isValid());
        out = readStraight(rt.functions(), target);
        rt.releaseTarget(std::move(target));
    });
    QCOMPARE(out.size(), QSize(64, 64));
    QVERIFY(qAlpha(out.pixel(32, 32)) > 200);
    QCOMPARE(qAlpha(out.pixel(1, 1)), 0);
    QCOMPARE(qAlpha(out.pixel(62, 62)), 0);
}

void SkiaTest::paintToTargetRoundTrip()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GL unavailable");
    QImage out;
    gl::runtime().exec([&] {
        gl::GlRuntime &rt = gl::runtime();
        auto *sk = skia::SkiaRuntime::acquire(rt);
        QVERIFY(sk);
        gl::GlTarget target = sk->paintToTarget(rt, rt.functions(), TwoSquares());
        QVERIFY(target.isValid());
        out = readStraight(rt.functions(), target);
        rt.releaseTarget(std::move(target));
    });
    QCOMPARE(out.size(), QSize(80, 40));
    // Row 0 is the top: the squares sit in rows 10..30, nowhere near the bottom edge.
    QVERIFY2(near(out.pixel(12, 12), qRgba(255, 0, 0, 255)), qPrintable(QString::number(out.pixel(12, 12), 16)));
    QVERIFY2(near(out.pixel(2, 2), qRgba(0, 0, 0, 0)), qPrintable(QString::number(out.pixel(2, 2), 16)));
    QVERIFY2(near(out.pixel(12, 35), qRgba(0, 0, 0, 0)), qPrintable(QString::number(out.pixel(12, 35), 16)));
    QVERIFY2(near(out.pixel(50, 20), qRgba(255, 0, 0, 128), 3), qPrintable(QString::number(out.pixel(50, 20), 16)));
}

void SkiaTest::restoresGlState()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GL unavailable");
    gl::runtime().exec([&] {
        gl::GlRuntime &rt = gl::runtime();
        QOpenGLExtraFunctions *gl = rt.functions();
        auto *sk = skia::SkiaRuntime::acquire(rt);
        QVERIFY(sk);
        // A leftover nearest sampler must not override the compositor's texture filters.
        GLuint sampler = 0;
        gl->glGenSamplers(1, &sampler);
        gl->glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl->glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl->glBindSampler(0, sampler);
        gl->glBindSampler(3, sampler);
        gl::GlTarget target = sk->paintToTarget(rt, gl, TwoSquares());
        // GL_SAMPLER_BINDING is per active texture unit, not an indexed query: Mesa accepts
        // glGetIntegeri_v for it, but macOS raises GL_INVALID_ENUM and leaves the output untouched.
        GLint activeUnit = 0, sampler0 = -1, sampler3 = -1;
        gl->glGetIntegerv(GL_ACTIVE_TEXTURE, &activeUnit);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glGetIntegerv(GL_SAMPLER_BINDING, &sampler0);
        gl->glActiveTexture(GL_TEXTURE3);
        gl->glGetIntegerv(GL_SAMPLER_BINDING, &sampler3);
        gl->glActiveTexture(GLenum(activeUnit));
        gl->glBindSampler(0, 0);
        gl->glBindSampler(3, 0);
        gl->glDeleteSamplers(1, &sampler);
        QCOMPARE(sampler0, 0);
        QCOMPARE(sampler3, 0);
        QVERIFY(target.isValid());
        rt.releaseTarget(std::move(target));

        QCOMPARE(gl->glIsEnabled(GL_SCISSOR_TEST), GLboolean(GL_FALSE));
        QCOMPARE(gl->glIsEnabled(GL_STENCIL_TEST), GLboolean(GL_FALSE));
        QCOMPARE(gl->glIsEnabled(GL_DEPTH_TEST), GLboolean(GL_FALSE));
        QCOMPARE(gl->glIsEnabled(GL_BLEND), GLboolean(GL_FALSE));
        GLboolean mask[4] = {};
        gl->glGetBooleanv(GL_COLOR_WRITEMASK, mask);
        QVERIFY(mask[0] && mask[1] && mask[2] && mask[3]);
        GLint v = -1;
        gl->glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &v);
        QCOMPARE(v, 0);
        gl->glGetIntegerv(GL_ACTIVE_TEXTURE, &v);
        QCOMPARE(v, GLint(GL_TEXTURE0));
        gl->glGetIntegerv(GL_UNPACK_ALIGNMENT, &v);
        QCOMPARE(v, 4);
        gl->glGetIntegerv(GL_UNPACK_ROW_LENGTH, &v);
        QCOMPARE(v, 0);
        gl->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &v);
        QCOMPARE(v, 0);
        gl->glGetIntegerv(GL_CURRENT_PROGRAM, &v);
        QCOMPARE(v, 0);
    });
}

void SkiaTest::rasterizeMatchesGpu()
{
    const QImage cpu = skia::SkiaRuntime::rasterize(TwoSquares()).convertToFormat(QImage::Format_RGBA8888);
    QCOMPARE(cpu.size(), QSize(80, 40));
    QVERIFY(near(cpu.pixel(12, 12), qRgba(255, 0, 0, 255)));
    QVERIFY(near(cpu.pixel(2, 2), qRgba(0, 0, 0, 0)));
    QVERIFY(near(cpu.pixel(50, 20), qRgba(255, 0, 0, 128), 3));

    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GL unavailable");
    QImage gpu;
    gl::runtime().exec([&] {
        gl::GlRuntime &rt = gl::runtime();
        auto *sk = skia::SkiaRuntime::acquire(rt);
        QVERIFY(sk);
        gl::GlTarget target = sk->paintToTarget(rt, rt.functions(), TwoSquares());
        QVERIFY(target.isValid());
        gpu = readStraight(rt.functions(), target);
        rt.releaseTarget(std::move(target));
    });
    for (int y = 0; y < 40; y += 4)
        for (int x = 0; x < 80; x += 4)
            QVERIFY2(near(cpu.pixel(x, y), gpu.pixel(x, y), 3),
                     qPrintable(QStringLiteral("(%1,%2) cpu %3 gpu %4").arg(x).arg(y)
                                    .arg(cpu.pixel(x, y), 8, 16).arg(gpu.pixel(x, y), 8, 16)));
}

void SkiaTest::cacheServesStaticPainters()
{
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GL unavailable");
    gl::runtime().exec([&] {
        gl::GlRuntime &rt = gl::runtime();
        auto *sk = skia::SkiaRuntime::acquire(rt);
        QVERIFY(sk);
        const auto before = sk->stats();

        const TwoSquares cached(0x5ca1ab1e);
        gl::GlTarget a = sk->paintToTarget(rt, rt.functions(), cached);
        gl::GlTarget b = sk->paintToTarget(rt, rt.functions(), cached);
        QVERIFY(a.isValid() && b.isValid());
        // Both are the caller's: distinct targets, identical pixels.
        QVERIFY(a.texture() != b.texture());
        QCOMPARE(readStraight(rt.functions(), a), readStraight(rt.functions(), b));
        rt.releaseTarget(std::move(a));
        rt.releaseTarget(std::move(b));

        auto after = sk->stats();
        QCOMPARE(after.paints - before.paints, quint64(1));
        QCOMPARE(after.cacheMisses - before.cacheMisses, quint64(1));
        QCOMPARE(after.cacheHits - before.cacheHits, quint64(1));

        // Key 0 never touches the cache.
        const TwoSquares live;
        rt.releaseTarget(sk->paintToTarget(rt, rt.functions(), live));
        rt.releaseTarget(sk->paintToTarget(rt, rt.functions(), live));
        const auto end = sk->stats();
        QCOMPARE(end.paints - after.paints, quint64(2));
        QCOMPARE(end.cacheHits, after.cacheHits);
        QCOMPARE(end.cacheMisses, after.cacheMisses);
    });
}

void SkiaTest::compositorRendersVectorLayer()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    const QImage out = GpuCompositor::render(sceneWith(std::make_shared<TwoSquares>(0x1))).convertToFormat(QImage::Format_RGB32);
    QCOMPARE(out.size(), QSize(96, 64));
    // Layer placed at (8,8): the opaque square lands at (18..38, 18..38), the half-alpha one at
    // (48..68, 18..38) and composites to half red over black.
    QVERIFY2(near(out.pixel(20, 20) | 0xff000000u, qRgb(255, 0, 0), 3), qPrintable(QString::number(out.pixel(20, 20), 16)));
    QVERIFY2(near(out.pixel(58, 28) | 0xff000000u, qRgb(128, 0, 0), 4), qPrintable(QString::number(out.pixel(58, 28), 16)));
    QVERIFY2(near(out.pixel(4, 4) | 0xff000000u, qRgb(0, 0, 0), 2), qPrintable(QString::number(out.pixel(4, 4), 16)));
    QVERIFY2(near(out.pixel(20, 55) | 0xff000000u, qRgb(0, 0, 0), 2), qPrintable(QString::number(out.pixel(20, 55), 16)));
}

// A plain image scene must render identically before and after Skia has drawn: any GL state
// Skia leaves behind (scissor, stencil, blend, bound VAO) would show up here.
void SkiaTest::sceneUnchangedAfterSkiaUse()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    QImage still(40, 30, QImage::Format_RGBA8888);
    still.fill(qRgba(30, 200, 90, 255));
    for (int y = 10; y < 20; ++y)
        for (int x = 10; x < 30; ++x)
            still.setPixel(x, y, qRgba(255, 255, 0, 128));

    GpuScene scene;
    scene.canvasSize = QSize(64, 48);
    scene.backgroundColor = QColor(10, 20, 30);
    GpuItem item;
    item.layer.source = still;
    item.layer.rect = QRectF(5, 5, 40, 30);
    item.layer.rotation = 15.0;
    item.layer.opacity = 0.8;
    item.layer.valid = true;
    scene.items.push_back(item);

    const QImage before = GpuCompositor::render(scene);
    QVERIFY(!before.isNull());
    QVERIFY(!GpuCompositor::render(sceneWith(std::make_shared<TwoSquares>())).isNull());
    const QImage after = GpuCompositor::render(scene);
    QCOMPARE(after, before);
}

namespace {

// A shape with one fill and one stroke layer, the way the catalog builds them.
ShapeStyle shapeStyleWith(ShapeKind kind, const QColor &fill, double strokeWidth = 5.0,
                          const QColor &stroke = QColor(20, 200, 60))
{
    ShapeStyle style;
    style.kind = kind;
    style.layers = defaultShapeLayers(fill, QColor(40, 40, 220), stroke, strokeWidth);
    return style;
}

QImage rasterShape(const ShapeStyle &style, int w, int h, double scale = 1.0, double timeSec = 0.0)
{
    const skia::ShapePainterResult painted = skia::makeShapePainter(style, w, h, scale, timeSec);
    return skia::SkiaRuntime::rasterize(*painted.painter);
}

// Alpha mass inside / outside a rect of the raster.
double massInside(const QImage &image, const QRect &rect)
{
    double mass = 0;
    const QImage img = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x)
            if (rect.contains(x, y))
                mass += qAlpha(row[x]) / 255.0;
    }
    return mass;
}

} // namespace

// Every ShapeKind × paint variant rasterizes to something: a solid fill, a gradient fill, a
// dashed stroke and a soft shadow all leave ink, and all of it inside the painter's image.
void SkiaTest::svgShapeImportReadsTransformsAndEvenOdd()
{
    // A square with a square hole, moved and doubled by its group, plus a rounded rect and an
    // arc under a rotation; <defs> content must not show up.
    const QByteArray svg =
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 100 100'>"
        "<defs><circle cx='500' cy='500' r='400'/></defs>"
        "<g transform='translate(10 20) scale(2)'>"
        "<path fill-rule='evenodd' d='M0 0 L10 0 L10 10 L0 10 Z M3 3 L7 3 L7 7 L3 7 Z'/>"
        "</g>"
        "</svg>";
    QVector<drift::ShapeContour> contours;
    Qt::FillRule rule = Qt::WindingFill;
    double aspect = 0.0;
    const auto imported = drift::importSvgShapeData(svg, &contours, &rule, &aspect);
    QVERIFY2(imported, qPrintable(imported ? QString() : imported.error()));
    QCOMPARE(rule, Qt::OddEvenFill);
    QCOMPARE(contours.size(), 2);
    QVERIFY(contours.at(0).closed && contours.at(1).closed);
    QVERIFY(qAbs(aspect - 1.0) < 1e-9);
    // Normalized to the union bounds: the outer square spans 0..1, the hole 0.3..0.7.
    QVERIFY((contours.at(0).vertices.at(0).p - QPointF(0, 0)).manhattanLength() < 1e-6);
    QVERIFY((contours.at(0).vertices.at(2).p - QPointF(1, 1)).manhattanLength() < 1e-6);
    QVERIFY((contours.at(1).vertices.at(0).p - QPointF(0.3, 0.3)).manhattanLength() < 1e-6);

    // Rotation about a point, a rounded rect and an elliptical arc (a conic in Skia).
    const QByteArray more =
        "<svg xmlns='http://www.w3.org/2000/svg'>"
        "<rect x='0' y='0' width='40' height='20' rx='5'/>"
        "<path transform='rotate(90 0 0)' d='M0 0 A10 10 0 0 1 20 0'/>"
        "</svg>";
    const auto importedMore = drift::importSvgShapeData(more, &contours, &rule, &aspect);
    QVERIFY2(importedMore, qPrintable(importedMore ? QString() : importedMore.error()));
    QCOMPARE(rule, Qt::WindingFill);
    QCOMPARE(contours.size(), 2);
    QVERIFY(contours.at(0).closed);
    QVERIFY(!contours.at(1).closed);
}

void SkiaTest::svgShapeImportKeepsOpenLinesAndSkipsDefs()
{
    QVector<drift::ShapeContour> contours;
    Qt::FillRule rule = Qt::WindingFill;
    double aspect = 0.0;
    const auto importedLine = drift::importSvgShapeData(
        "<svg xmlns='http://www.w3.org/2000/svg'><line x1='0' y1='5' x2='100' y2='5'/></svg>", &contours, &rule,
        &aspect);
    QVERIFY2(importedLine, qPrintable(importedLine ? QString() : importedLine.error()));
    QCOMPARE(contours.size(), 1);
    QVERIFY(!contours.first().closed);
    QVERIFY(qAbs(contours.first().vertices.first().p.y() - 0.5) < 1e-9);
    QVERIFY(aspect > 10.0);

    QVERIFY(!drift::importSvgShapeData("<html/>", &contours, &rule, &aspect));
    QVERIFY(!drift::importSvgShapeData("<svg xmlns='http://www.w3.org/2000/svg'><defs><path d='M0 0 L1 1'/></defs></svg>",
                                       &contours, &rule, &aspect));

    // The MCP spelling: path data already in the 0..1 box, round-tripped through contoursToSvgPath.
    QVERIFY(drift::contoursFromSvgPath(QStringLiteral("M 0 1 L 0.5 0 L 1 1 Z"), &contours, &rule));
    QCOMPARE(contours.size(), 1);
    QVERIFY(contours.first().closed);
    QCOMPARE(contours.first().vertices.size(), 3);
    QVERIFY(drift::contoursFromSvgPath(drift::contoursToSvgPath(contours), &contours, &rule));
    QCOMPARE(contours.first().vertices.size(), 3);
}

void SkiaTest::allShapeKindsRasterize_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<QString>("variant");
    for (ShapeKind kind : allShapeKinds()) {
        for (const char *variant : {"solid", "gradient", "dash", "shadow"}) {
            const QByteArray name = shapeKindToString(kind).toUtf8() + "/" + variant;
            QTest::newRow(name.constData()) << int(kind) << QString::fromLatin1(variant);
        }
    }
}

void SkiaTest::allShapeKindsRasterize()
{
    QFETCH(int, kind);
    QFETCH(QString, variant);

    ShapeStyle style = shapeStyleWith(ShapeKind(kind), QColor(220, 40, 40));
    style.cornerRadius = 12.0;
    if (variant == QLatin1String("gradient")) {
        style.layers[0].paint.kind = TextPaintKind::Gradient;
        style.layers[0].paint.gradient.angle = 30.0;
        style.layers[1].enabled = false;
    } else if (variant == QLatin1String("dash")) {
        style.layers[0].enabled = false;
        style.layers[1].dash = StrokeDash::Dash;
        style.layers[1].strokeAlign = StrokeAlign::Center;
    } else if (variant == QLatin1String("shadow")) {
        style.layers.prepend(shadowLayer(Qt::black, 6.0, 6.0, 8.0, 0.8));
    }

    const int w = 150;
    const int h = 110;
    const skia::ShapePainterResult painted = skia::makeShapePainter(style, w, h, 0.8);
    QVERIFY(painted.painter);
    QVERIFY(painted.rect.width() > w && painted.rect.height() > h);
    QCOMPARE(painted.painter->size(), painted.rect.size().toSize());
    const QImage image = skia::SkiaRuntime::rasterize(*painted.painter);
    const Coverage c = coverageOf(image);
    QVERIFY2(c.mass > 100, qPrintable(QStringLiteral("mass %1").arg(c.mass)));
    if (variant == QLatin1String("solid"))
        QVERIFY2(c.r > c.g && c.r > c.b, qPrintable(QStringLiteral("rgb %1 %2 %3").arg(c.r).arg(c.g).arg(c.b)));
    if (variant == QLatin1String("gradient")) // red → blue
        QVERIFY2(c.r > c.g && c.b > c.g, qPrintable(QStringLiteral("rgb %1 %2 %3").arg(c.r).arg(c.g).arg(c.b)));
    if (variant == QLatin1String("dash"))
        QVERIFY2(c.g > c.r, qPrintable(QStringLiteral("rgb %1 %2 %3").arg(c.r).arg(c.g).arg(c.b)));
    // Nothing touches the outermost pixel ring: the bleed is wide enough.
    QCOMPARE(massInside(image, QRect(0, 0, image.width(), 1)), 0.0);
    QCOMPARE(massInside(image, QRect(0, image.height() - 1, image.width(), 1)), 0.0);
}

void SkiaTest::shapePainterCacheKey()
{
    ShapeStyle style = shapeStyleWith(ShapeKind::Star, QColor(220, 40, 40));
    const auto a = skia::makeShapePainter(style, 100, 80, 1.0);
    const auto b = skia::makeShapePainter(style, 100, 80, 1.0);
    QVERIFY(a.painter->cacheKey() != 0);
    QCOMPARE(a.painter->cacheKey(), b.painter->cacheKey());
    QCOMPARE(a.rect, b.rect);

    QVERIFY(skia::makeShapePainter(style, 100, 80, 0.5).painter->cacheKey() != a.painter->cacheKey());
    QVERIFY(skia::makeShapePainter(style, 101, 80, 1.0).painter->cacheKey() != a.painter->cacheKey());
    style.points = 7;
    QVERIFY(skia::makeShapePainter(style, 100, 80, 1.0).painter->cacheKey() != a.painter->cacheKey());
    style.layers[0].paint.color = Qt::green;
    const quint64 green = skia::makeShapePainter(style, 100, 80, 1.0).painter->cacheKey();
    style.layers[1].dash = StrokeDash::Dash;
    const quint64 dashed = skia::makeShapePainter(style, 100, 80, 1.0).painter->cacheKey();
    QVERIFY(dashed != green);
    style.cornerRadius = 9.0;
    QVERIFY(skia::makeShapePainter(style, 100, 80, 1.0).painter->cacheKey() != dashed);

    // Anything time-varying redraws every frame instead of filling the GPU cache.
    ShapeStyle moving = style;
    moving.layers[0].paint.kind = TextPaintKind::Gradient;
    moving.layers[0].paint.gradient.offsetSpeed = 0.5;
    QCOMPARE(skia::makeShapePainter(moving, 100, 80, 1.0).painter->cacheKey(), quint64(0));
    ShapeStyle keyed = style;
    keyed.keyframes[QStringLiteral("layer.stroke.width")].setKeyframe(0, 2.0);
    keyed.keyframes[QStringLiteral("layer.stroke.width")].setKeyframe(secondsToUs(1.0), 9.0);
    QCOMPARE(skia::makeShapePainter(keyed, 100, 80, 1.0).painter->cacheKey(), quint64(0));
}

// Inside strokes never leave the layout rect; centred ones straddle it; outside ones sit wholly
// in the bleed ring. The bleed grows with the stroke's reach.
void SkiaTest::shapeStrokeAlignAndBleed()
{
    ShapeStyle style = shapeStyleWith(ShapeKind::Rectangle, QColor(220, 40, 40), 10.0);
    style.layers[0].enabled = false;
    const int w = 100;
    const int h = 80;

    style.layers[1].strokeAlign = StrokeAlign::Inside;
    const double insideBleed = skia::shapeBleedFor(style);
    QVERIFY(insideBleed < 4.0);
    {
        const skia::ShapePainterResult painted = skia::makeShapePainter(style, w, h, 1.0);
        const QImage image = skia::SkiaRuntime::rasterize(*painted.painter);
        const int bleed = qRound(-painted.rect.x());
        const QRect layout(bleed, bleed, w, h);
        const double inside = massInside(image, layout);
        const double total = coverageOf(image).mass;
        QVERIFY2(inside > 1500 && total - inside < 1.0, qPrintable(QStringLiteral("inside %1 total %2").arg(inside).arg(total)));
    }

    style.layers[1].strokeAlign = StrokeAlign::Outside;
    const double outsideBleed = skia::shapeBleedFor(style);
    QVERIFY(outsideBleed >= insideBleed + 10.0);
    {
        const skia::ShapePainterResult painted = skia::makeShapePainter(style, w, h, 1.0);
        const QImage image = skia::SkiaRuntime::rasterize(*painted.painter);
        const int bleed = qRound(-painted.rect.x());
        const QRect layout(bleed, bleed, w, h);
        const double inside = massInside(image, layout);
        const double total = coverageOf(image).mass;
        QVERIFY2(total > 1500 && inside < total * 0.05, qPrintable(QStringLiteral("inside %1 total %2").arg(inside).arg(total)));
    }

    style.layers[1].strokeAlign = StrokeAlign::Center;
    {
        const skia::ShapePainterResult painted = skia::makeShapePainter(style, w, h, 1.0);
        const QImage image = skia::SkiaRuntime::rasterize(*painted.painter);
        const int bleed = qRound(-painted.rect.x());
        const QRect layout(bleed, bleed, w, h);
        const double inside = massInside(image, layout);
        const double total = coverageOf(image).mass;
        QVERIFY2(inside > total * 0.35 && inside < total * 0.65, qPrintable(QStringLiteral("inside %1 total %2").arg(inside).arg(total)));
    }
}

// A triangle with rounded corners loses its three tips: less ink than the sharp one. A star
// rounds its inner corners too (which adds ink back), so there the raster merely has to change.
// An ellipse has no corners and is left alone.
void SkiaTest::shapeCornerRadiusRoundsAnyKind()
{
    ShapeStyle sharp = shapeStyleWith(ShapeKind::Triangle, QColor(220, 40, 40), 0.0);
    ShapeStyle rounded = sharp;
    rounded.cornerRadius = 20.0;
    const double sharpMass = coverageOf(rasterShape(sharp, 160, 160)).mass;
    const double roundedMass = coverageOf(rasterShape(rounded, 160, 160)).mass;
    QVERIFY2(roundedMass < sharpMass * 0.995 && roundedMass > sharpMass * 0.5,
             qPrintable(QStringLiteral("sharp %1 rounded %2").arg(sharpMass).arg(roundedMass)));

    ShapeStyle star = shapeStyleWith(ShapeKind::Star, QColor(220, 40, 40), 0.0);
    ShapeStyle starRounded = star;
    starRounded.cornerRadius = 20.0;
    QVERIFY(rasterShape(starRounded, 160, 160) != rasterShape(star, 160, 160));

    ShapeStyle circle = shapeStyleWith(ShapeKind::Ellipse, QColor(220, 40, 40), 0.0);
    ShapeStyle circleRounded = circle;
    circleRounded.cornerRadius = 20.0;
    QCOMPARE(coverageOf(rasterShape(circleRounded, 160, 160)).mass, coverageOf(rasterShape(circle, 160, 160)).mass);
}

// Trimming a stroke to its first half and dashing it both take ink away from the solid ring.
void SkiaTest::shapeTrimAndDashRemoveMass()
{
    ShapeStyle style = shapeStyleWith(ShapeKind::Ellipse, QColor(220, 40, 40), 6.0);
    style.layers[0].enabled = false;
    style.layers[1].strokeAlign = StrokeAlign::Center;
    const double full = coverageOf(rasterShape(style, 140, 140)).mass;

    ShapeStyle trimmed = style;
    trimmed.layers[1].trimEnd = 0.5;
    const double half = coverageOf(rasterShape(trimmed, 140, 140)).mass;
    QVERIFY2(half > full * 0.4 && half < full * 0.6, qPrintable(QStringLiteral("full %1 half %2").arg(full).arg(half)));

    ShapeStyle dashed = style;
    dashed.layers[1].dash = StrokeDash::Dash;
    const double dashedMass = coverageOf(rasterShape(dashed, 140, 140)).mass;
    // 4-on / 2-off, plus the round caps each dash grows: about five sixths of the ring.
    QVERIFY2(dashedMass > full * 0.5 && dashedMass < full * 0.9,
             qPrintable(QStringLiteral("full %1 dashed %2").arg(full).arg(dashedMass)));

    // Shifting the dash phase moves the runs without changing how much ink there is.
    ShapeStyle shifted = dashed;
    shifted.layers[1].dashOffset = 3.0;
    const QImage a = rasterShape(dashed, 140, 140);
    const QImage b = rasterShape(shifted, 140, 140);
    QVERIFY(a != b);
    QVERIFY(qAbs(coverageOf(b).mass - dashedMass) < dashedMass * 0.1);

    ShapeStyle sketchy = style;
    sketchy.layers[1].sketchLength = 6.0;
    sketchy.layers[1].sketchDeviation = 3.0;
    QVERIFY(rasterShape(sketchy, 140, 140) != rasterShape(style, 140, 140));

    sketchy.layers[1].sketchBoilFrames = 2;
    QCOMPARE(skia::effectiveSketchSeed(sketchy.layers[1], 0.0, 30.0), 0);
    QCOMPARE(skia::effectiveSketchSeed(sketchy.layers[1], 1.0 / 30.0, 30.0), 0);
    QCOMPARE(skia::effectiveSketchSeed(sketchy.layers[1], 2.0 / 30.0, 30.0), 1);
    QCOMPARE(skia::effectiveSketchSeed(sketchy.layers[1], 5.0 / 30.0, 30.0), 2);
    QVERIFY(rasterShape(sketchy, 140, 140, 1.0, 0.0) != rasterShape(sketchy, 140, 140, 1.0, 4.0 / 30.0));
    QCOMPARE(rasterShape(sketchy, 140, 140, 1.0, 0.0), rasterShape(sketchy, 140, 140, 1.0, 1.0 / 30.0));
}

// A shadow layer behind the fill is the fill's silhouette pushed along its offset: the ink's
// centroid moves that way and the image carries black where the fill does not cover it.
void SkiaTest::shapeShadowOffsetsSilhouette()
{
    ShapeStyle plain = shapeStyleWith(ShapeKind::Rectangle, QColor(255, 0, 0), 0.0);
    ShapeStyle shadowed = plain;
    shadowed.layers.prepend(shadowLayer(Qt::black, 14.0, 10.0, 0.0, 1.0));
    const Coverage a = coverageOf(rasterShape(plain, 120, 90));
    const Coverage b = coverageOf(rasterShape(shadowed, 120, 90));
    QVERIFY2(b.mass > a.mass * 1.15, qPrintable(QStringLiteral("plain %1 shadowed %2").arg(a.mass).arg(b.mass)));
    QVERIFY(b.centroid.x() > a.centroid.x() + 2.0);
    QVERIFY(b.centroid.y() > a.centroid.y() + 1.0);
    QVERIFY(b.r < a.r);
}

// A keyframed stroke width resolves per frame through the compositor: the ring is thicker later.
void SkiaTest::openPathStrokesCentredWithCaps()
{
    ShapeStyle style = shapeStyleWith(ShapeKind::Path, QColor(255, 0, 0), 10.0, Qt::green);
    style.layers[0].enabled = false;
    style.layers[1].strokeAlign = StrokeAlign::Inside; // meaningless on an open path
    style.contours = {ShapeContour{{{QPointF(0.2, 0.5), {}, {}, TangentMode::Corner}, {QPointF(0.8, 0.5), {}, {}, TangentMode::Corner}}, false}};

    const int w = 200;
    const int h = 40;
    style.layers[1].cap = StrokeCap::Butt;
    const QImage butt = rasterShape(style, w, h);
    QVERIFY2(coverageOf(butt).mass > 100, "open line must draw");
    QCOMPARE(massInside(butt, QRect(0, 0, butt.width(), 1)), 0.0);
    QCOMPARE(massInside(butt, QRect(0, butt.height() - 1, butt.width(), 1)), 0.0);

    style.layers[1].cap = StrokeCap::Square;
    const double square = coverageOf(rasterShape(style, w, h)).mass;
    QVERIFY2(square > coverageOf(butt).mass + 50.0, "square cap extends past the endpoints");
}

void SkiaTest::keyframedShapeStrokeGrowsOverTime()
{
    ShapeStyle style = shapeStyleWith(ShapeKind::Ellipse, QColor(255, 0, 0), 2.0, Qt::green);
    style.layers[0].enabled = false;
    style.layers[1].strokeAlign = StrokeAlign::Inside;
    style.keyframes[QStringLiteral("layer.stroke.width")].setKeyframe(0, 2.0);
    style.keyframes[QStringLiteral("layer.stroke.width")].setKeyframe(secondsToUs(1.0), 20.0);
    const ShapeStyle early = style.resolvedAt(0);
    const ShapeStyle late = style.resolvedAt(secondsToUs(1.0));
    QCOMPARE(early.layers[1].width, 2.0);
    QCOMPARE(late.layers[1].width, 20.0);
    const double thin = coverageOf(rasterShape(early, 120, 100)).mass;
    const double thick = coverageOf(rasterShape(late, 120, 100)).mass;
    QVERIFY2(thick > thin * 3.0, qPrintable(QStringLiteral("thin %1 thick %2").arg(thin).arg(thick)));

    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    const Project project = shapeProject(style);
    FrameCompositor compositor;
    compositor.setProject(&project);
    auto greenPixels = [](const QImage &img) {
        int n = 0;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x)
                if (qGreen(img.pixel(x, y)) > 150 && qRed(img.pixel(x, y)) < 100)
                    ++n;
        return n;
    };
    const int first = greenPixels(compositor.compositeAt(0));
    const int last = greenPixels(compositor.compositeAt(secondsToUs(1.0) - 1));
    QVERIFY2(first > 50 && last > first * 3, qPrintable(QStringLiteral("first %1 last %2").arg(first).arg(last)));
}

// A static shape paints once and is served from the GPU cache afterwards; the composited fill
// lands inside the clip's layout rect.
void SkiaTest::compositorDrawsShapeThroughSkia()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");

    ShapeStyle style = shapeStyleWith(ShapeKind::Heart, QColor(200, 30, 90), 4.0, Qt::white);
    const Project project = shapeProject(style);
    FrameCompositor compositor;
    compositor.setProject(&project);

    auto paints = [] {
        quint64 n = 0;
        gl::runtime().exec([&] {
            if (auto *sk = skia::SkiaRuntime::acquire(gl::runtime()))
                n = sk->stats().paints;
        });
        return n;
    };

    const quint64 before = paints();
    const QImage frame = compositor.compositeAt(0);
    QCOMPARE(paints(), before + 1);
    // Same painter key: the second frame comes from the GPU cache, not a repaint.
    QVERIFY(!compositor.compositeAt(0).isNull());
    QCOMPARE(paints(), before + 1);

    int inside = 0, outside = 0;
    for (int y = 0; y < frame.height(); ++y) {
        for (int x = 0; x < frame.width(); ++x) {
            if (!near(frame.pixel(x, y) | 0xff000000u, qRgb(200, 30, 90), 12))
                continue;
            if (QRect(20, 10, 120, 100).contains(x, y))
                ++inside;
            else
                ++outside;
        }
    }
    QVERIFY2(inside > 500 && outside == 0, qPrintable(QStringLiteral("inside %1 outside %2").arg(inside).arg(outside)));
}

namespace {

// Lit-pixel bounding box, count and alpha-weighted mean colour of a straight-alpha image.
struct Ink
{
    QRect bbox;
    int count = 0;
    double r = 0, g = 0, b = 0;
};

Ink inkOf(const QImage &image)
{
    Ink ink;
    int minX = image.width(), minY = image.height(), maxX = -1, maxY = -1;
    double mass = 0;
    const QImage img = image.convertToFormat(QImage::Format_RGBA8888);
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const int a = qAlpha(row[x]);
            if (a < 16)
                continue;
            ++ink.count;
            minX = qMin(minX, x);
            minY = qMin(minY, y);
            maxX = qMax(maxX, x);
            maxY = qMax(maxY, y);
            mass += a;
            ink.r += qRed(row[x]) * a;
            ink.g += qGreen(row[x]) * a;
            ink.b += qBlue(row[x]) * a;
        }
    }
    if (ink.count > 0) {
        ink.bbox = QRect(QPoint(minX, minY), QPoint(maxX, maxY));
        ink.r /= mass;
        ink.g /= mass;
        ink.b /= mass;
    }
    return ink;
}

QString describe(const Ink &a, const Ink &b)
{
    return QStringLiteral("qt n=%1 bbox=%2,%3 %4x%5 rgb=(%6,%7,%8) | skia n=%9 bbox=%10,%11 %12x%13 rgb=(%14,%15,%16)")
        .arg(a.count).arg(a.bbox.x()).arg(a.bbox.y()).arg(a.bbox.width()).arg(a.bbox.height())
        .arg(qRound(a.r)).arg(qRound(a.g)).arg(qRound(a.b))
        .arg(b.count).arg(b.bbox.x()).arg(b.bbox.y()).arg(b.bbox.width()).arg(b.bbox.height())
        .arg(qRound(b.r)).arg(qRound(b.g)).arg(qRound(b.b));
}

// Tolerances are wide enough for two antialiasers and a gaussian standing in for a triple box
// blur, and narrow enough that a missing outline, a shifted block or a wrong colour fails.
bool inkClose(const Ink &a, const Ink &b, QString *why)
{
    *why = describe(a, b);
    if (a.count == 0 || b.count == 0)
        return a.count == b.count;
    const QRect da = a.bbox;
    const QRect db = b.bbox;
    if (qAbs(da.left() - db.left()) > 3 || qAbs(da.top() - db.top()) > 3
        || qAbs(da.right() - db.right()) > 3 || qAbs(da.bottom() - db.bottom()) > 3)
        return false;
    if (qAbs(a.count - b.count) > qMax(40, int(a.count * 0.12)))
        return false;
    return qAbs(a.r - b.r) <= 16 && qAbs(a.g - b.g) <= 16 && qAbs(a.b - b.b) <= 16;
}

Clip textClip(const TextStyle &style, const QString &text)
{
    Clip clip;
    clip.type = ClipType::Text;
    clip.textContent = text;
    clip.textStyle = style;
    return clip;
}

QImage skiaText(const Clip &clip, const QString &text, const QRectF &rect, double scale, int word,
                QRectF *outRect)
{
    const skia::TextPainterResult painted = skia::makeTextPainter(clip, text, rect, scale, word);
    if (outRect)
        *outRect = painted.rect;
    return painted.painter ? skia::SkiaRuntime::rasterize(*painted.painter) : QImage();
}

} // namespace

void SkiaTest::textPainterCacheKeys()
{
    TextStyle style;
    style.pixelSize = 40;
    const Clip clip = textClip(style, QStringLiteral("cache me"));
    const QRectF layout(0, 0, 300, 100);
    const auto a = skia::makeTextPainter(clip, QStringLiteral("cache me"), layout, 1.0);
    const auto b = skia::makeTextPainter(clip, QStringLiteral("cache me"), layout, 1.0);
    QVERIFY(a.painter && b.painter);
    QVERIFY(a.painter->cacheKey() != 0);
    QCOMPARE(a.painter->cacheKey(), b.painter->cacheKey());
    QVERIFY(skia::makeTextPainter(clip, QStringLiteral("cache you"), layout, 1.0).painter->cacheKey() != a.painter->cacheKey());
    QVERIFY(skia::makeTextPainter(clip, QStringLiteral("cache me"), layout, 0.5).painter->cacheKey() != a.painter->cacheKey());
    // Only a style that follows the speech paints differently per spoken word.
    QCOMPARE(skia::makeTextPainter(clip, QStringLiteral("cache me"), layout, 1.0, 0).painter->cacheKey(), a.painter->cacheKey());
    Clip karaoke = clip;
    karaoke.textStyle.accent.rule = WordAccentRule::Karaoke;
    QVERIFY(skia::makeTextPainter(karaoke, QStringLiteral("cache me"), layout, 1.0, 0).painter->cacheKey()
            != skia::makeTextPainter(karaoke, QStringLiteral("cache me"), layout, 1.0, 1).painter->cacheKey());
    Clip other = clip;
    setSolidFill(other.textStyle, Qt::red);
    QVERIFY(skia::makeTextPainter(other, QStringLiteral("cache me"), layout, 1.0).painter->cacheKey() != a.painter->cacheKey());
    // A moving gradient is time-driven: never cached.
    Clip flowing = clip;
    TextShadingLayer *fill = firstTextLayerOfKind(flowing.textStyle.layers, TextLayerKind::Fill, false);
    fill->paint.kind = TextPaintKind::Gradient;
    fill->paint.gradient.offsetSpeed = 0.5;
    QCOMPARE(skia::makeTextPainter(flowing, QStringLiteral("cache me"), layout, 1.0).painter->cacheKey(), quint64(0));
}

// The pill glide, the emoji pop and the sweeping underline run on a word's own clock, and a role's
// emphasis animation plays from the word's start; none of it may leave a settled frame time-dependent.
void SkiaTest::captionWordClockEffects()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();

    TextHighlight pill;
    pill.tweenMs = 200;
    pill.ease.kind = TextEaseKind::Linear;
    QCOMPARE(text::pillTweenProgress(pill, 0), 0.0);
    QVERIFY(qAbs(text::pillTweenProgress(pill, 100'000) - 0.5) < 1e-9);
    QCOMPARE(text::pillTweenProgress(pill, 200'000), 1.0);
    pill.tweenMs = 0;
    QCOMPARE(text::pillTweenProgress(pill, 0), 1.0);
    const QRectF from(0, 0, 100, 40), to(200, 20, 50, 40);
    QCOMPARE(text::lerpPillRect(from, to, 0.0), from);
    QCOMPARE(text::lerpPillRect(from, to, 1.0), to);
    QCOMPARE(text::lerpPillRect(from, to, 0.5), QRectF(100, 10, 75, 40));
    QCOMPARE(text::lerpPillRect(QRectF(), to, 0.5), to);

    QCOMPARE(text::emojiPopScale(-1), 0.0);
    QCOMPARE(text::emojiPopScale(0), 0.0);
    QVERIFY(text::emojiPopScale(100'000) > 0.0);
    QCOMPARE(text::emojiPopScale(text::kEmojiPopUs), 1.0);
    QCOMPARE(text::wordSweepProgress(0, 100, 300), 0.0);
    QCOMPARE(text::wordSweepProgress(200, 100, 300), 0.5);
    QCOMPARE(text::wordSweepProgress(400, 100, 300), 1.0);

    TextStyle style;
    style.pixelSize = 48;
    style.wordWrap = false;
    style.animation = TextAnimationSet{};
    style.accent.rule = WordAccentRule::Karaoke;
    WordRoleStyle active;
    active.emphasisAnimation = QStringLiteral("pop");
    style.roles = {WordRoleStyle{}, active};
    const auto set = text::fragmentsFor(QStringLiteral("one two three"), style, 600, 200, 1.0, text::WordSplit::Whole);
    QVERIFY(set && !set->frags.isEmpty());
    const ResolvedTextAnimation anim = resolveTextAnimation(style.animation);

    textanim::WordTiming timing;
    timing.startUs = {0, 500'000, 1'000'000};
    timing.endUs = {500'000, 1'000'000, 1'500'000};
    const auto frameAt = [&](TimeUs t, int word) {
        const textanim::EvalContext ctx =
            text::evalContextFor(style, QRectF(0, 0, 600, 200), 1.0, 0, 1'500'000, t, word, timing);
        textanim::Bounds envelope;
        return text::evaluateTextFrame(style, anim.set, anim.resolved, *set, ctx, word, &envelope);
    };
    QVERIFY(frameAt(100'000, -1).isStatic);
    // The Active word's emphasis plays from its start, on that word only.
    const textanim::Frame mid = frameAt(600'000, 1);
    QVERIFY(!mid.isStatic);
    for (int i = 0; i < set->frags.size(); ++i) {
        const bool spoken = set->frags.at(i).index == 1;
        QCOMPARE(mid.props.at(i).wordAnchor, spoken);
        if (!spoken)
            QCOMPARE(mid.props.at(i).scaleX, 1.0);
    }
    QVERIFY(!qFuzzyCompare(mid.props.at(1).scaleX, 1.0));
    // Settled, the frame is static again and the raster cacheable.
    QVERIFY(frameAt(900'000, 1).isStatic);
}

// A keyframed pixelSize is baked per frame: the painter stops caching and the rendered block is
// taller later in the clip.
void SkiaTest::keyframedTextGrowsOverTime()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    Clip clip;
    clip.type = ClipType::Text;
    clip.textContent = QStringLiteral("Grow");
    clip.textStyle.pixelSize = 24;
    setSolidFill(clip.textStyle, QColor(255, 0, 0));
    clip.textStyle.keyframes[QStringLiteral("pixelSize")].setKeyframe(0, 24.0);
    clip.textStyle.keyframes[QStringLiteral("pixelSize")].setKeyframe(secondsToUs(2.0), 72.0);
    const QRectF layout(0, 0, 400, 160);

    clip.timelineDuration = secondsToUs(3.0);
    const skia::TextPainterResult a = skia::makeTextPainter(clip, clip.textContent, layout, 1.0, -1, 0);
    const skia::TextPainterResult b = skia::makeTextPainter(clip, clip.textContent, layout, 1.0, -1, secondsToUs(2.0));
    QVERIFY(a.painter && b.painter);
    QCOMPARE(a.painter->cacheKey(), quint64(0));
    QCOMPARE(b.painter->cacheKey(), quint64(0));
    const Ink small = inkOf(skia::SkiaRuntime::rasterize(*a.painter));
    const Ink big = inkOf(skia::SkiaRuntime::rasterize(*b.painter));
    QVERIFY2(big.bbox.height() > small.bbox.height() * 2, qPrintable(describe(small, big)));

    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    Project project;
    project.setResolution(400, 160);
    project.tracks().clear();
    project.tracks().append(Track{.id = {}, .type = TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    clip.id = QStringLiteral("g");
    clip.timelineStart = 0;
    clip.timelineDuration = secondsToUs(3.0);
    setTestRect(clip, 0.0, 0.0, 400.0, 160.0);
    project.tracks()[0].clips.append(clip);
    FrameCompositor compositor;
    compositor.setProject(&project);
    auto redHeight = [](const QImage &img) {
        int minY = img.height(), maxY = -1;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x)
                if (qRed(img.pixel(x, y)) > 150 && qGreen(img.pixel(x, y)) < 100) {
                    minY = qMin(minY, y);
                    maxY = qMax(maxY, y);
                }
        return maxY - minY;
    };
    const int early = redHeight(compositor.compositeAt(0));
    const int late = redHeight(compositor.compositeAt(secondsToUs(2.0)));
    QVERIFY2(early > 5 && late > early * 2, qPrintable(QStringLiteral("early %1 late %2").arg(early).arg(late)));
}

// A top→bottom gradient from red to blue: the upper rows of ink are red, the lower rows blue, and
// the solid-fill raster of the same style stays all red.
void SkiaTest::gradientFillSweepsTheBlock()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 90;
    TextShadingLayer *gradientFill = firstTextLayerOfKind(style.layers, TextLayerKind::Fill, false);
    gradientFill->paint.kind = TextPaintKind::Gradient;
    gradientFill->paint.gradient.stops = {{0.0, QColor(255, 0, 0)}, {1.0, QColor(0, 0, 255)}};
    gradientFill->paint.gradient.angle = 90.0;
    const QString text = QStringLiteral("HIGH");
    const Clip clip = textClip(style, text);
    const QRectF layout(0, 0, 400, 140);
    const QImage image = skiaText(clip, text, layout, 1.0, -1, nullptr).convertToFormat(QImage::Format_RGBA8888);
    QVERIFY(!image.isNull());
    const Ink ink = inkOf(image);
    QVERIFY(ink.count > 500);
    auto meanOf = [&](int y0, int y1) {
        double r = 0, b = 0, n = 0;
        for (int y = y0; y < y1; ++y)
            for (int x = 0; x < image.width(); ++x) {
                const QRgb p = image.pixel(x, y);
                if (qAlpha(p) < 200)
                    continue;
                r += qRed(p);
                b += qBlue(p);
                n += 1;
            }
        return QPointF(n > 0 ? r / n : 0, n > 0 ? b / n : 0);
    };
    const int mid = ink.bbox.center().y();
    const QPointF top = meanOf(ink.bbox.top(), ink.bbox.top() + (mid - ink.bbox.top()) / 2);
    const QPointF bottom = meanOf(mid + (ink.bbox.bottom() - mid) / 2, ink.bbox.bottom() + 1);
    QVERIFY2(top.x() > 150 && top.y() < 110, qPrintable(QStringLiteral("top r=%1 b=%2").arg(top.x()).arg(top.y())));
    QVERIFY2(bottom.y() > 150 && bottom.x() < 110, qPrintable(QStringLiteral("bottom r=%1 b=%2").arg(bottom.x()).arg(bottom.y())));

    // The image size and placement are unchanged by the fill, so the layer still lands where the
    // solid block would.
    Clip solid = clip;
    setSolidFill(solid.textStyle, QColor(255, 0, 0));
    const QImage plain = skiaText(solid, text, layout, 1.0, -1, nullptr);
    QCOMPARE(image.size(), plain.size());
    QString why;
    Ink a = inkOf(plain);
    Ink b = ink;
    a.r = a.g = a.b = b.r = b.g = b.b = 0; // colour deliberately differs
    QVERIFY2(inkClose(a, b, &why), qPrintable(why));
}

// A bent line rises above where the straight one sits, keeps every glyph, and reserves the rise
// in the bleed so nothing is clipped.
void SkiaTest::pathBendArchesTheLine()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 40;
    setSolidFill(style, Qt::white);
    style.wordWrap = false;
    const QString text = QStringLiteral("curve this line");
    const QRectF layout(0, 0, 420, 120);
    const Clip flat = textClip(style, text);
    QRectF flatRect;
    const Ink straight = inkOf(skiaText(flat, text, layout, 1.0, -1, &flatRect));

    Clip bent = flat;
    bent.textStyle.pathBend = 60.0;
    QRectF bentRect;
    const QImage bentImage = skiaText(bent, text, layout, 1.0, -1, &bentRect);
    const Ink arched = inkOf(bentImage);
    QVERIFY(arched.count > straight.count * 0.8);
    // The bleed grew by the rise (|60|/100 × 2 em = 48 px), on every side.
    QVERIFY2(bentRect.top() < flatRect.top() - 40, qPrintable(QStringLiteral("%1 vs %2").arg(bentRect.top()).arg(flatRect.top())));
    // The middle of the line is higher than its ends: sample the ink's top edge per column.
    auto topAt = [&](int x0, int x1) {
        int top = bentImage.height();
        for (int x = x0; x < x1; ++x)
            for (int y = 0; y < bentImage.height(); ++y)
                if (qAlpha(bentImage.pixel(x, y)) > 60) {
                    top = qMin(top, y);
                    break;
                }
        return top;
    };
    const int leftTop = topAt(arched.bbox.left(), arched.bbox.left() + 30);
    const int midTop = topAt(arched.bbox.center().x() - 15, arched.bbox.center().x() + 15);
    const int rightTop = topAt(arched.bbox.right() - 30, arched.bbox.right() + 1);
    QVERIFY2(midTop < leftTop - 15 && midTop < rightTop - 15,
             qPrintable(QStringLiteral("left %1 mid %2 right %3").arg(leftTop).arg(midTop).arg(rightTop)));
    QVERIFY(arched.bbox.top() >= 1 && arched.bbox.bottom() < bentImage.height() - 1);

    // A downward bend mirrors it; a multi-line block ignores the bend.
    bent.textStyle.pathBend = -60.0;
    const Ink dipped = inkOf(skiaText(bent, text, layout, 1.0, -1, nullptr));
    QVERIFY(qAbs(dipped.count - arched.count) < arched.count * 0.15);
    Clip wrapped = bent;
    wrapped.textStyle.wordWrap = true;
    const QString two = QStringLiteral("first line\nsecond line");
    const Ink multi = inkOf(skiaText(wrapped, two, layout, 1.0, -1, nullptr));
    Clip wrappedFlat = wrapped;
    wrappedFlat.textStyle.pathBend = 0.0;
    QRectF r1, r2;
    skiaText(wrapped, two, layout, 1.0, -1, &r1);
    const Ink multiFlat = inkOf(skiaText(wrappedFlat, two, layout, 1.0, -1, &r2));
    QVERIFY(multi.count > 0);
    // Same glyphs at the same relative place (the bleed differs, so compare bbox size).
    QVERIFY(qAbs(multi.bbox.height() - multiFlat.bbox.height()) <= 2);
}

// With the emoji-font addon, an outlined block draws a tinted ring around every colour emoji and
// the shadow pass carries its silhouette.
void SkiaTest::emojiOutlineDrawsARing()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    reloadEmojiCatalog({QString::fromUtf8(DRIFT_TEST_EMOJI_FONT_DIR)});
    if (emojiFontFamily().isEmpty())
        QSKIP("No emoji font available");
    TextStyle style;
    style.pixelSize = 72;
    setSolidFill(style, Qt::white);
    const QString text = QString::fromUtf8("\xF0\x9F\x98\x80");
    const QRectF layout(0, 0, 200, 120);
    const Ink plain = inkOf(skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr));
    QVERIFY(plain.count > 300);

    style.layers = {strokeLayer(6.0, QColor(0, 255, 0)), solidFillLayer(Qt::white)};
    const QImage ringed = skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr).convertToFormat(QImage::Format_RGBA8888);
    const Ink ring = inkOf(ringed);
    QVERIFY2(ring.count > plain.count * 1.25, qPrintable(describe(plain, ring)));
    QVERIFY(ring.bbox.width() >= plain.bbox.width() + 8);
    // Just outside the emoji's own edge the ring is the outline colour.
    int green = 0;
    for (int x = ring.bbox.left(); x < ring.bbox.left() + 4; ++x)
        for (int y = ring.bbox.top(); y <= ring.bbox.bottom(); ++y) {
            const QRgb p = ringed.pixel(x, y);
            if (qAlpha(p) > 100 && qGreen(p) > 180 && qRed(p) < 80)
                ++green;
        }
    QVERIFY2(green > 5, qPrintable(QString::number(green)));

    style.layers = {shadowLayer(QColor(0, 0, 255), 14.0, 0.0, 0.0, 1.0), solidFillLayer(Qt::white)};
    const QImage shadowed = skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr).convertToFormat(QImage::Format_RGBA8888);
    const Ink shade = inkOf(shadowed);
    QVERIFY2(shade.bbox.right() >= plain.bbox.right() + 10, qPrintable(describe(plain, shade)));
    int blue = 0;
    for (int x = shade.bbox.right() - 6; x <= shade.bbox.right(); ++x)
        for (int y = shade.bbox.top(); y <= shade.bbox.bottom(); ++y) {
            const QRgb p = shadowed.pixel(x, y);
            if (qAlpha(p) > 100 && qBlue(p) > 180 && qRed(p) < 80)
                ++blue;
        }
    QVERIFY2(blue > 5, qPrintable(QString::number(blue)));
}

// With no emoji addon the colour glyphs come from the system font through fallback, which is
// what every fresh install sees.
void SkiaTest::systemEmojiFallbackDraws()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    reloadEmojiCatalog({QDir::tempPath() + QStringLiteral("/drift-no-emoji-font")});
    TextStyle style;
    style.pixelSize = 72;
    setSolidFill(style, Qt::white);
    const QString text = QString::fromUtf8("\xF0\x9F\x98\x80");
    const QRectF layout(0, 0, 200, 120);
    const QImage img = skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr)
                           .convertToFormat(QImage::Format_RGBA8888);
    int coloured = 0;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x) {
            const QRgb p = img.pixel(x, y);
            if (qAlpha(p) > 100 && qAbs(qRed(p) - qBlue(p)) > 40)
                ++coloured;
        }
    const text::TextLayoutResult laid =
        text::layoutStyledText(text, style, 1.0, 200.0, 120.0, text::WordSplit::Whole);
    if (text::unresolvedGlyphs(*laid.paragraph) > 0)
        QSKIP("No system emoji font");
    QVERIFY2(coloured > 300, qPrintable(QStringLiteral("%1 coloured px, %2 pieces, colour %3")
                                            .arg(coloured).arg(laid.words.size())
                                            .arg(!laid.words.isEmpty() && laid.words.first().colour)));
}


namespace {

// The probes PrimitiveProbe is checked against, shared by the CPU and GPU paths.
void checkPrimitives(const QImage &img, const char *path)
{
    const auto at = [&](int x, int y) { return img.pixel(x, y); };
    const auto info = [&](int x, int y) {
        return qPrintable(QStringLiteral("%1 (%2,%3) = %4").arg(QLatin1String(path)).arg(x).arg(y)
                              .arg(QString::number(at(x, y), 16)));
    };
    // A: the SkSL shader tinted its white child green.
    QVERIFY2(qGreen(at(40, 40)) > 200 && qRed(at(40, 40)) < 20 && qAlpha(at(40, 40)) > 200, info(40, 40));
    // B: the shader mask ramps alpha from opaque on the left to clear on the right.
    QVERIFY2(qAlpha(at(93, 40)) > 200, info(93, 40));
    QVERIFY2(qAlpha(at(147, 40)) < 70, info(147, 40));
    QVERIFY2(qAlpha(at(93, 40)) > qAlpha(at(120, 40)) && qAlpha(at(120, 40)) > qAlpha(at(147, 40)), info(120, 40));
    // C: the trim kept only the first half of the stroke.
    QVERIFY2(qAlpha(at(180, 40)) > 200 && qBlue(at(180, 40)) > 200, info(180, 40));
    QVERIFY2(qAlpha(at(220, 40)) < 16, info(220, 40));
    // D: an outer blur is hollow inside the rect and glows just outside it.
    QVERIFY2(qAlpha(at(280, 40)) < 16, info(280, 40));
    QVERIFY2(qAlpha(at(257, 40)) > 10, info(257, 40));
    // E: OKLab red→blue passes through a purple, not a dark desaturated grey.
    QVERIFY2(qRed(at(40, 7)) > 60 && qBlue(at(40, 7)) > 60, info(40, 7));
}

} // namespace

void SkiaTest::textPrimitivesRender()
{
    const QImage cpu = skia::SkiaRuntime::rasterize(PrimitiveProbe()).convertToFormat(QImage::Format_RGBA8888);
    QCOMPARE(cpu.size(), QSize(320, 80));
    checkPrimitives(cpu, "cpu");
    // F is a probe, not a contract: Skia documents saveLayer as ignoring the paint's mask filter.
    qInfo("saveLayer mask filter honoured on CPU: %s (alpha right edge %d)",
          qAlpha(cpu.pixel(147, 70)) < 70 ? "yes" : "no", qAlpha(cpu.pixel(147, 70)));

    // Text on a path: the contour measure of an arc places the midpoint at the apex, tangent flat.
    SkPathBuilder pb;
    pb.addArc(SkRect::MakeXYWH(0, 0, 100, 100), 180, 180);
    SkContourMeasureIter iter(pb.detach(), false);
    sk_sp<SkContourMeasure> arc = iter.next();
    QVERIFY(arc);
    SkMatrix m;
    QVERIFY(arc->getMatrix(arc->length() / 2, &m));
    QVERIFY2(qAbs(m.getTranslateX() - 50.0f) < 1.0f && qAbs(m.getTranslateY()) < 1.0f,
             qPrintable(QStringLiteral("%1,%2").arg(m.getTranslateX()).arg(m.getTranslateY())));
    QVERIFY(qAbs(qAbs(m.getScaleX()) - 1.0f) < 0.05f && qAbs(m.getSkewY()) < 0.05f);

    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GL unavailable");
    QImage gpu;
    gl::runtime().exec([&] {
        gl::GlRuntime &rt = gl::runtime();
        auto *sk = skia::SkiaRuntime::acquire(rt);
        QVERIFY(sk);
        gl::GlTarget target = sk->paintToTarget(rt, rt.functions(), PrimitiveProbe());
        QVERIFY(target.isValid());
        gpu = readStraight(rt.functions(), target);
        rt.releaseTarget(std::move(target));
    });
    QCOMPARE(gpu.size(), QSize(320, 80));
    checkPrimitives(gpu, "gpu");
    qInfo("saveLayer mask filter honoured on GPU: %s (alpha right edge %d)",
          qAlpha(gpu.pixel(147, 70)) < 70 ? "yes" : "no", qAlpha(gpu.pixel(147, 70)));
}


namespace {

QImage skiaTextAt(const Clip &clip, const QString &text, const QRectF &rect, double scale, TimeUs clipTimeUs,
                  QRectF *outRect = nullptr, quint64 *key = nullptr)
{
    const skia::TextPainterResult painted = skia::makeTextPainter(clip, text, rect, scale, -1, clipTimeUs);
    if (outRect)
        *outRect = painted.rect;
    if (key)
        *key = painted.painter ? painted.painter->cacheKey() : 0;
    return painted.painter ? skia::SkiaRuntime::rasterize(*painted.painter) : QImage();
}

double centroidY(const QImage &image)
{
    double sum = 0, mass = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const int a = qAlpha(image.pixel(x, y));
            sum += a * y;
            mass += a;
        }
    return mass > 0 ? sum / mass : 0.0;
}

double centroidXOf(const QImage &image, const std::function<bool(QRgb)> &pick)
{
    double sum = 0, n = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (pick(image.pixel(x, y))) {
                sum += x;
                n += 1;
            }
    return n > 0 ? sum / n : -1.0;
}

Clip animatedClip(const TextStyle &style, const QString &text, TimeUs durationUs = secondsToUs(2.0))
{
    Clip clip = textClip(style, text);
    clip.timelineDuration = durationUs;
    return clip;
}

} // namespace

// A staggered character reveal shows more glyphs as time goes on; a word rise starts below its
// resting place and settles.
void SkiaTest::fragmentAnimationRendersPerCharacter()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 48;
    style.animation.in = legacyTextAnimationSlot(QStringLiteral("typewriter"), 0, QStringLiteral("linear"),
                                                 QStringLiteral("character"), 100000, QStringLiteral("forward"));
    const QString text = QStringLiteral("abcdef");
    const QRectF layout(0, 0, 400, 120);
    const Clip clip = animatedClip(style, text);
    const int atStart = inkOf(skiaTextAt(clip, text, layout, 1.0, 0)).count;
    const int atQuarter = inkOf(skiaTextAt(clip, text, layout, 1.0, 250000)).count;
    const int atEnd = inkOf(skiaTextAt(clip, text, layout, 1.0, secondsToUs(1.5))).count;
    QVERIFY2(atStart > 0 && atStart < atQuarter && atQuarter < atEnd,
             qPrintable(QStringLiteral("%1 %2 %3").arg(atStart).arg(atQuarter).arg(atEnd)));

    TextStyle rise = style;
    rise.animation.in = legacyTextAnimationSlot(QStringLiteral("rise"), 400000, QStringLiteral("linear"),
                                                QStringLiteral("word"), 200000, QStringLiteral("forward"));
    const Clip rising = animatedClip(rise, QStringLiteral("one two"));
    const QImage early = skiaTextAt(rising, QStringLiteral("one two"), layout, 1.0, 100000);
    const QImage settled = skiaTextAt(rising, QStringLiteral("one two"), layout, 1.0, secondsToUs(1.5));
    QVERIFY(inkOf(early).count > 0);
    QVERIFY2(centroidY(early) > centroidY(settled) + 5.0,
             qPrintable(QStringLiteral("%1 vs %2").arg(centroidY(early)).arg(centroidY(settled))));
    // Per-fragment motion changes the pixels, not the layer: both frames are the same image size.
    QCOMPARE(early.size(), settled.size());
}

// The painter's image is sized for the whole animation up front, so its rect never moves while
// the animation plays, and the held pose is cached while the moving frames are not.
void SkiaTest::bleedIsTimeInvariant()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 48;
    style.animation.in = legacyTextAnimationSlot(QStringLiteral("rise"), 400000, QStringLiteral("easeOut"),
                                                 QStringLiteral("word"), 100000, QStringLiteral("forward"));
    const QString text = QStringLiteral("hold still");
    const QRectF layout(0, 0, 400, 120);
    const Clip clip = animatedClip(style, text, secondsToUs(3.0));
    QRectF r0, r1, r2;
    quint64 k0 = 0, k1 = 0, k2 = 0;
    const QImage a = skiaTextAt(clip, text, layout, 1.0, 0, &r0, &k0);
    const QImage b = skiaTextAt(clip, text, layout, 1.0, 200000, &r1, &k1);
    const QImage c = skiaTextAt(clip, text, layout, 1.0, secondsToUs(2.0), &r2, &k2);
    QCOMPARE(r0, r1);
    QCOMPARE(r1, r2);
    QCOMPARE(a.size(), c.size());
    QCOMPARE(k0, quint64(0));
    QCOMPARE(k1, quint64(0));
    QVERIFY(k2 != 0);
    // The rise reserved room: the image is taller than the plain block's.
    Clip plain = clip;
    plain.textStyle.animation = TextAnimationSet{};
    QRectF plainRect;
    skiaTextAt(plain, text, layout, 1.0, 0, &plainRect);
    QVERIFY2(r0.height() > plainRect.height() + 10, qPrintable(QStringLiteral("%1 vs %2").arg(r0.height()).arg(plainRect.height())));
}

// An offset shadow layer under a white fill shows its colour on the far edge; a stroke layer
// adds ink around every glyph.
void SkiaTest::shadingLayersCompositeInOrder()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 64;
    const QString text = QStringLiteral("HELLO");
    const QRectF layout(0, 0, 400, 120);
    const Ink plain = inkOf(skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr));
    QVERIFY(plain.count > 500);

    style.layers = {shadowLayer(QColor(0, 0, 255), 14.0, 0.0, 0.0, 1.0), solidFillLayer(Qt::white)};
    const QImage shadowed = skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr).convertToFormat(QImage::Format_RGBA8888);
    const Ink shade = inkOf(shadowed);
    QVERIFY2(shade.bbox.right() >= plain.bbox.right() + 10, qPrintable(describe(plain, shade)));
    int blue = 0;
    for (int x = shade.bbox.right() - 6; x <= shade.bbox.right(); ++x)
        for (int y = shade.bbox.top(); y <= shade.bbox.bottom(); ++y) {
            const QRgb p = shadowed.pixel(x, y);
            if (qAlpha(p) > 100 && qBlue(p) > 180 && qRed(p) < 80)
                ++blue;
        }
    QVERIFY2(blue > 5, qPrintable(QString::number(blue)));

    style.layers = {strokeLayer(6.0, QColor(0, 255, 0)), solidFillLayer(Qt::white)};
    const Ink stroked = inkOf(skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr));
    QVERIFY2(stroked.count > plain.count * 1.2, qPrintable(describe(plain, stroked)));
    QVERIFY(stroked.bbox.width() >= plain.bbox.width() + 8);

    // Layer order matters: the same stroke on top of the fill covers it (green-heavy ink).
    style.layers = {solidFillLayer(Qt::white), strokeLayer(6.0, QColor(0, 255, 0))};
    const Ink over = inkOf(skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr));
    QVERIFY2(over.r < stroked.r - 20 && over.b < stroked.b - 20, qPrintable(describe(stroked, over)));

    // A hollow (knockout) fill leaves only the stroke.
    TextShadingLayer hollow = solidFillLayer(Qt::white);
    hollow.knockout = true;
    style.layers = {strokeLayer(6.0, QColor(0, 255, 0)), hollow};
    const Ink hollowed = inkOf(skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr));
    QVERIFY2(hollowed.count < stroked.count * 0.8 && hollowed.count > 0, qPrintable(describe(stroked, hollowed)));
}

// A knockout fill over a full-frame panel leaves the glyphs transparent and the panel opaque.
void SkiaTest::knockoutCutsTextOutOfFramePanel()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 120;
    const QString text = QStringLiteral("HI");
    const QRectF layout(0, 0, 400, 200);
    QRectF plainRect;
    const QImage plain = skiaText(textClip(style, text), text, layout, 1.0, -1, &plainRect).convertToFormat(QImage::Format_RGBA8888);

    style.boxEnabled = true;
    style.boxFrame = true;
    style.boxColor = QColor(255, 0, 0);
    style.boxPadding = 0.0;
    style.layers.first().knockout = true;
    QRectF rect;
    const QImage cut = skiaText(textClip(style, text), text, layout, 1.0, -1, &rect).convertToFormat(QImage::Format_RGBA8888);
    QVERIFY(!cut.isNull());

    const auto cutAt = [&](int layoutX, int layoutY) {
        return cut.pixel(int(layoutX - rect.x()), int(layoutY - rect.y()));
    };
    QVERIFY2(qAlpha(cutAt(3, 3)) > 250 && qRed(cutAt(3, 3)) > 250 && qGreen(cutAt(3, 3)) < 5, "panel corner");
    QVERIFY2(qAlpha(cutAt(396, 196)) > 250, "panel opposite corner");
    int checked = 0;
    for (int y = 0; y < plain.height() && checked < 20; y += 3)
        for (int x = 0; x < plain.width() && checked < 20; x += 3) {
            if (qAlpha(plain.pixel(x, y)) < 250)
                continue;
            const int lx = int(x + plainRect.x()), ly = int(y + plainRect.y());
            QVERIFY2(qAlpha(cutAt(lx, ly)) < 5, qPrintable(QStringLiteral("glyph pixel %1,%2 alpha %3").arg(lx).arg(ly).arg(qAlpha(cutAt(lx, ly)))));
            ++checked;
        }
    QVERIFY(checked > 10);
}

// A video fill splits the stack: the base pass leaves the fill out, the matte pass is the fill's
// coverage in white, and neither depends on the video.
void SkiaTest::videoFillPassesSplitTheStack()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 96;
    TextShadingLayer fill = solidFillLayer(Qt::white);
    fill.paint.kind = TextPaintKind::Texture;
    fill.paint.color = QColor(0, 200, 0);
    fill.paint.texture.source = TextTextureSource::Video;
    fill.paint.texture.path = QStringLiteral("/nonexistent/clip.mp4");
    style.layers = {strokeLayer(6.0, QColor(255, 0, 0)), fill};
    const QString text = QStringLiteral("HELLO");
    const QRectF layout(0, 0, 400, 140);
    const Clip clip = textClip(style, text);

    // Without a decoded frame the fill falls back to its tint.
    const Ink full = inkOf(skiaText(clip, text, layout, 1.0, -1, nullptr));
    QVERIFY2(full.g > 0 && full.count > 500, "tint fallback paints the fill");

    const skia::TextPainterResult base = skia::makeTextPainter(clip, text, layout, 1.0, -1, -1, skia::TextFillPass::SkipVideoFill);
    QVERIFY(base.painter);
    QCOMPARE(base.fillSteps.size(), 1);
    const skia::TextVideoFillStep &step = base.fillSteps.first();
    QCOMPARE(step.layer, 1);
    QVERIFY(step.matte);
    // The video is topmost: no raster is drawn over it.
    QVERIFY(!step.above);
    QVERIFY(!base.fillBox.isEmpty());
    QCOMPARE(step.matte->size(), base.painter->size());
    QVERIFY(base.painter->cacheKey() != 0 && step.matte->cacheKey() != 0);
    QVERIFY(base.painter->cacheKey() != step.matte->cacheKey());

    const QImage baseImage = skia::SkiaRuntime::rasterize(*base.painter).convertToFormat(QImage::Format_RGBA8888);
    const QImage matteImage = skia::SkiaRuntime::rasterize(*step.matte).convertToFormat(QImage::Format_RGBA8888);
    const Ink baseInk = inkOf(baseImage);
    const Ink matteInk = inkOf(matteImage);
    QVERIFY2(baseInk.g < baseInk.r * 0.1 + 1.0, "the base pass holds the stroke only");
    QVERIFY(baseInk.count > 0 && matteInk.count > 0);
    // The matte is the fill alone: white, and smaller than stroke + fill together.
    QVERIFY2(matteInk.r > 200 && matteInk.g > 200 && matteInk.b > 200, qPrintable(describe(full, matteInk)));
    QVERIFY(matteInk.count < full.count);

    // A style without a video layer yields no matte.
    style.layers = {solidFillLayer(Qt::white)};
    QVERIFY(skia::makeTextPainter(textClip(style, text), text, layout, 1.0, -1, -1, skia::TextFillPass::SkipVideoFill).fillSteps.isEmpty());
}

namespace {

TextShadingLayer videoLayer(const QString &id, const QString &asset)
{
    TextShadingLayer layer = solidFillLayer(Qt::white, id);
    layer.paint.kind = TextPaintKind::Texture;
    layer.paint.texture.source = TextTextureSource::Video;
    layer.paint.texture.assetId = asset;
    return layer;
}

PreviewVideoFrame solidVideoFrame(const QColor &color)
{
    AVFrame *frame = av_frame_alloc();
    frame->format = AV_PIX_FMT_RGBA;
    frame->width = 16;
    frame->height = 16;
    av_frame_get_buffer(frame, 32);
    for (int y = 0; y < frame->height; ++y)
        for (int x = 0; x < frame->width; ++x) {
            uint8_t *px = frame->data[0] + y * frame->linesize[0] + x * 4;
            px[0] = uint8_t(color.red());
            px[1] = uint8_t(color.green());
            px[2] = uint8_t(color.blue());
            px[3] = 255;
        }
    return takePreviewFrame(frame, 0);
}

// How many pixels of `image` are (near) each of the pure colours.
int pixelsOfColor(const QImage &image, const QColor &color)
{
    int count = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const QColor c = QColor::fromRgb(image.pixel(x, y));
            count += qAbs(c.red() - color.red()) < 40 && qAbs(c.green() - color.green()) < 40
                     && qAbs(c.blue() - color.blue()) < 40;
        }
    return count;
}

// The text drawn through the compositor with `frames[k]` playing in the k-th video layer (bottom first).
QImage renderVideoFillStack(const QList<TextShadingLayer> &layers, const QList<QColor> &frames, int *steps = nullptr)
{
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.fontWeight = 900;
    style.pixelSize = 120;
    style.layers = layers;
    const QString text = QStringLiteral("HI");
    const QRectF layout(20, 20, 300, 160);
    const skia::TextPainterResult painted = skia::makeTextPainter(textClip(style, text), text, layout, 1.0, -1, -1,
                                                                  skia::TextFillPass::SkipVideoFill);
    if (steps)
        *steps = int(painted.fillSteps.size());
    GpuScene scene;
    scene.canvasSize = QSize(340, 200);
    scene.backgroundColor = Qt::black;
    GpuItem item;
    item.layer.vector = painted.painter;
    item.layer.rect = painted.rect;
    item.layer.valid = true;
    for (int k = 0; k < painted.fillSteps.size(); ++k)
        item.layer.textFill.steps.append({solidVideoFrame(frames.at(k)), painted.fillSteps.at(k).matte,
                                          painted.fillSteps.at(k).above, style.layers.at(painted.fillSteps.at(k).layer).paint.texture});
    item.layer.textFill.box = painted.fillBox;
    item.layer.textFill.baseSize = painted.painter->size();
    scene.items.push_back(item);
    return GpuCompositor::render(scene).convertToFormat(QImage::Format_RGB32);
}

} // namespace

// A video fill draws above the layers listed before it and beneath the ones after it, at the bottom,
// middle or top of the stack, and every video layer of a stack has its own video.
void SkiaTest::videoFillHonoursLayerOrder()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const QColor red(255, 0, 0), green(0, 255, 0), blue(0, 0, 255), yellow(255, 255, 0);
    const TextShadingLayer redFill = solidFillLayer(red, QStringLiteral("red"));
    TextShadingLayer blueStroke = strokeLayer(4.0, blue, QStringLiteral("blue"));
    const TextShadingLayer video = videoLayer(QStringLiteral("video"), QStringLiteral("asset"));

    int steps = 0;
    // Bottom: the opaque fill above hides the video.
    QImage out = renderVideoFillStack({video, redFill}, {green}, &steps);
    QCOMPARE(steps, 1);
    QVERIFY(pixelsOfColor(out, red) > 1500);
    QVERIFY2(pixelsOfColor(out, green) < pixelsOfColor(out, red) / 20, "video beneath an opaque fill stays hidden");

    // Top: the video hides the fill beneath it.
    out = renderVideoFillStack({redFill, video}, {green}, &steps);
    QCOMPARE(steps, 1);
    QVERIFY(pixelsOfColor(out, green) > 1500);
    QVERIFY2(pixelsOfColor(out, red) < pixelsOfColor(out, green) / 20, "video above an opaque fill hides it");

    // Middle: video over the fill, the stroke over the video's edge.
    out = renderVideoFillStack({redFill, video, blueStroke}, {green}, &steps);
    QCOMPARE(steps, 1);
    QVERIFY(pixelsOfColor(out, green) > 1000);
    QVERIFY(pixelsOfColor(out, blue) > 300);
    QVERIFY2(pixelsOfColor(out, red) < pixelsOfColor(out, green) / 20, "the fill beneath the video is covered");

    // Two video layers: the upper one hides the lower one and the fill between them.
    out = renderVideoFillStack({videoLayer(QStringLiteral("a"), QStringLiteral("a")), redFill, videoLayer(QStringLiteral("b"), QStringLiteral("b"))},
                               {green, yellow}, &steps);
    QCOMPARE(steps, 2);
    QVERIFY(pixelsOfColor(out, yellow) > 1500);
    QVERIFY(pixelsOfColor(out, red) < pixelsOfColor(out, yellow) / 20);
    QVERIFY(pixelsOfColor(out, green) < pixelsOfColor(out, yellow) / 20);
}

// A video fill's source is bin media: the bundle carries the asset's file, and a fill that still names
// a path outside the bin carries that file too.
void SkiaTest::videoFillSourceTravelsWithTheBundle()
{
    Project project;
    MediaAsset media;
    media.id = QStringLiteral("loop");
    media.name = QStringLiteral("loop.mp4");
    media.kind = MediaKind::Video;
    media.path = QStringLiteral("/media/bin/loop.mp4");
    project.addAsset(media);

    Clip clip;
    clip.id = QStringLiteral("text");
    clip.type = ClipType::Text;
    TextShadingLayer fromBin = videoLayer(QStringLiteral("bin"), QStringLiteral("loop"));
    TextShadingLayer fromPath = videoLayer(QStringLiteral("path"), QString());
    fromPath.paint.texture.path = QStringLiteral("/media/loose/other.mp4");
    clip.textStyle.layers = {fromBin, fromPath};
    Track track{.id = {}, .type = TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    track.clips.append(clip);
    project.tracks() = {track};

    QStringList paths;
    for (const drift::bundle::MediaEntry &entry : drift::bundle::collectMedia(project, true))
        paths.append(entry.originalPath);
    QVERIFY(paths.contains(QStringLiteral("/media/bin/loop.mp4")));
    QVERIFY(paths.contains(QStringLiteral("/media/loose/other.mp4")));
}

// The split costs nothing when no layer sits above the video, and nothing at all without one.
void SkiaTest::videoFillSplitOnlyWhereLayersSitAboveIt()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 80;
    const QString text = QStringLiteral("HELLO");
    const QRectF layout(0, 0, 400, 140);
    const auto split = [&](const QList<TextShadingLayer> &layers) {
        style.layers = layers;
        return skia::makeTextPainter(textClip(style, text), text, layout, 1.0, -1, -1, skia::TextFillPass::SkipVideoFill);
    };
    const TextShadingLayer fill = solidFillLayer(Qt::red);
    const TextShadingLayer video = videoLayer(QStringLiteral("video"), QStringLiteral("asset"));

    QVERIFY(split({fill}).fillSteps.isEmpty());
    skia::TextPainterResult top = split({fill, video});
    QCOMPARE(top.fillSteps.size(), 1);
    QVERIFY(!top.fillSteps.first().above);

    skia::TextPainterResult bottom = split({video, fill});
    QCOMPARE(bottom.fillSteps.size(), 1);
    QVERIFY(bottom.fillSteps.first().above);

    // A disabled layer above does not count; a second video yields a second step.
    TextShadingLayer off = fill;
    off.enabled = false;
    QVERIFY(!split({video, off}).fillSteps.first().above);
    QCOMPARE(split({video, fill, videoLayer(QStringLiteral("two"), QStringLiteral("other"))}).fillSteps.size(), 2);
}

// The glyph index raster is only built on request, and every glyph gets its own code, words and lines
// theirs: R counts glyphs, G words, B lines.
void SkiaTest::glyphIndexRasterEncodesEachGlyph()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 80;
    style.align = TextAlign::Left;
    const QString text = QStringLiteral("AB C\nDE");
    const QRectF layout(0, 0, 600, 300);
    const Clip clip = textClip(style, text);

    QVERIFY(!skia::makeTextPainter(clip, text, layout, 1.0).glyphIndex);

    const skia::TextPainterResult result = skia::makeTextPainter(clip, text, layout, 1.0, -1, -1, skia::TextFillPass::Full, true);
    QVERIFY(result.painter && result.glyphIndex);
    QCOMPARE(result.glyphIndex->size(), result.painter->size());
    QCOMPARE(result.glyphCounts.glyphs, 5);
    QCOMPARE(result.glyphCounts.words, 3);
    QCOMPARE(result.glyphCounts.lines, 2);
    QVERIFY(result.glyphIndex->cacheKey() != 0 && result.glyphIndex->cacheKey() != result.painter->cacheKey());

    const QImage image = skia::SkiaRuntime::rasterize(*result.glyphIndex).convertToFormat(QImage::Format_RGBA8888);
    QSet<int> glyphCodes, wordCodes, lineCodes;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const QRgb px = image.pixel(x, y);
            if (qAlpha(px) < 255)
                continue;
            glyphCodes.insert(qRed(px));
            wordCodes.insert(qGreen(px));
            lineCodes.insert(qBlue(px));
        }
    QCOMPARE(glyphCodes.size(), 5);
    QCOMPARE(wordCodes.size(), 3);
    QCOMPARE(lineCodes.size(), 2);
    for (int i = 1; i <= 5; ++i)
        QVERIFY2(glyphCodes.contains(qRound(i / 5.0 * 255.0)), qPrintable(QString::number(i)));
}

// A repeating left→right gradient slides with its offset, and maps per word when asked.
void SkiaTest::gradientOffsetShiftsColour()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 72;
    TextShadingLayer *fill = firstTextLayerOfKind(style.layers, TextLayerKind::Fill, false);
    fill->paint.kind = TextPaintKind::Gradient;
    fill->paint.gradient.stops = {{0.0, QColor(255, 0, 0)}, {1.0, QColor(0, 0, 255)}};
    fill->paint.gradient.angle = 0.0;
    fill->paint.gradient.repeat = true;
    const QString text = QStringLiteral("WWWWWWWW");
    const QRectF layout(0, 0, 600, 140);
    const auto redX = [](const QImage &img) {
        return centroidXOf(img, [](QRgb p) { return qAlpha(p) > 200 && qRed(p) > 150 && qBlue(p) < 100; });
    };
    const QImage at0 = skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr).convertToFormat(QImage::Format_RGBA8888);
    fill->paint.gradient.offset = 0.3;
    const QImage at05 = skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr).convertToFormat(QImage::Format_RGBA8888);
    QVERIFY(redX(at0) >= 0 && redX(at05) >= 0);
    QVERIFY2(qAbs(redX(at0) - redX(at05)) > 10.0, qPrintable(QStringLiteral("%1 vs %2").arg(redX(at0)).arg(redX(at05))));

    // The same gradient driven by offsetSpeed moves with time and is never cached.
    fill->paint.gradient.offset = 0.0;
    fill->paint.gradient.offsetSpeed = 0.5;
    const Clip flowing = animatedClip(style, text);
    quint64 key = 1;
    const QImage t0 = skiaTextAt(flowing, text, layout, 1.0, 0, nullptr, &key).convertToFormat(QImage::Format_RGBA8888);
    QCOMPARE(key, quint64(0));
    const QImage t1 = skiaTextAt(flowing, text, layout, 1.0, 600000).convertToFormat(QImage::Format_RGBA8888);
    QVERIFY(qAbs(redX(t0) - redX(t1)) > 10.0);

    // Mapped per word, every word starts red on its left edge.
    fill->paint.gradient.offsetSpeed = 0.0;
    fill->paint.gradient.repeat = false;
    fill->paint.gradient.space = TextGradientSpace::Word;
    const QString words = QStringLiteral("WW WW");
    const QImage perWord = skiaText(textClip(style, words), words, layout, 1.0, -1, nullptr).convertToFormat(QImage::Format_RGBA8888);
    const Ink ink = inkOf(perWord);
    // Two red runs: one at the block's left edge and one past the middle.
    int redLeft = 0, redRight = 0;
    for (int y = ink.bbox.top(); y <= ink.bbox.bottom(); ++y)
        for (int x = ink.bbox.left(); x <= ink.bbox.right(); ++x) {
            const QRgb p = perWord.pixel(x, y);
            if (qAlpha(p) > 200 && qRed(p) > 150 && qBlue(p) < 100)
                (x < ink.bbox.center().x() ? redLeft : redRight)++;
        }
    QVERIFY2(redLeft > 20 && redRight > 20, qPrintable(QStringLiteral("%1 %2").arg(redLeft).arg(redRight)));
}

// An inline wipe animator reveals the block through a soft mask travelling upward.
void SkiaTest::wipeMaskRevealsBottomUp()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 72;
    TextAnimator wipe;
    TextRangeSelector sel;
    sel.driver = TextSelectorDriver::Stagger;
    sel.domain = TextSelectorDomain::All;
    sel.staggerUs = 0;
    sel.durationUs = secondsToUs(1.0);
    sel.ease.kind = TextEaseKind::Linear;
    wipe.selectors = {sel};
    wipe.props.wipe.enabled = true;
    wipe.props.wipe.angleDeg = -90.0;
    wipe.props.wipe.softness = 0.1;
    style.animation.in.animators = {wipe};
    const QString text = QStringLiteral("WIPE");
    const QRectF layout(0, 0, 400, 140);
    const Clip clip = animatedClip(style, text, secondsToUs(3.0));
    const QImage half = skiaTextAt(clip, text, layout, 1.0, secondsToUs(0.5));
    const QImage full = skiaTextAt(clip, text, layout, 1.0, secondsToUs(2.0));
    const Ink h = inkOf(half), f = inkOf(full);
    QVERIFY2(h.count > f.count * 0.2 && h.count < f.count * 0.8, qPrintable(describe(h, f)));
    // Bottom revealed first: the half-revealed ink sits lower than the whole block's.
    QVERIFY2(centroidY(half) > centroidY(full) + 5.0, qPrintable(QStringLiteral("%1 vs %2").arg(centroidY(half)).arg(centroidY(full))));
}

// Word and line wipes, on the GPU too and at a size whose glyphs take Ganesh's other path renderers.
void SkiaTest::fragmentWipeMatchesGpu()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    if (!GpuEffectExecutor::instance().isAvailable())
        QSKIP("GL unavailable");
    for (const double size : {40.0, 100.0, 180.0}) {
        TextStyle style;
        style.fontFamily = QStringLiteral("Inter");
        style.pixelSize = size;
        style.wordWrap = false;
        TextAnimator wipe;
        TextRangeSelector sel;
        sel.driver = TextSelectorDriver::Stagger;
        sel.domain = TextSelectorDomain::Words;
        sel.staggerUs = 0;
        sel.durationUs = secondsToUs(1.0);
        sel.ease.kind = TextEaseKind::Linear;
        wipe.selectors = {sel};
        wipe.props.wipe.enabled = true;
        wipe.props.wipe.angleDeg = 0.0;
        style.animation.in.animators = {wipe};
        const QString text = QStringLiteral("Wipe go");
        const auto painted = skia::makeTextPainter(animatedClip(style, text, secondsToUs(3.0)), text,
                                                   QRectF(0, 0, size * 5.0, size * 1.6), 1.0, -1, secondsToUs(0.4));
        QVERIFY(painted.painter);
        const auto mass = [](const QImage &image) {
            double sum = 0.0;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    sum += qAlpha(image.pixel(x, y)) / 255.0;
            return sum;
        };
        const double cpu = mass(skia::SkiaRuntime::rasterize(*painted.painter));
        QImage gpuImage;
        gl::runtime().exec([&] {
            gl::GlRuntime &rt = gl::runtime();
            auto *sk = skia::SkiaRuntime::acquire(rt);
            QVERIFY(sk);
            gl::GlTarget target = sk->paintToTarget(rt, rt.functions(), *painted.painter);
            QVERIFY(target.isValid());
            gpuImage = readStraight(rt.functions(), target);
            rt.releaseTarget(std::move(target));
        });
        const double gpu = mass(gpuImage);
        QVERIFY2(cpu > 50.0 && qAbs(gpu - cpu) < cpu * 0.03,
                 qPrintable(QStringLiteral("%1 px: cpu %2 gpu %3").arg(size).arg(cpu).arg(gpu)));
    }
}

// The stepped extrusion is wiped with its word, not shown whole from the first frame.
void SkiaTest::fragmentWipeCutsStackedExtrude()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 80;
    TextShadingLayer extrude;
    extrude.kind = TextLayerKind::Extrude;
    extrude.width = 14.0;
    extrude.extrudeSteps = 12;
    extrude.extrudeAngle = 45.0;
    extrude.paint.color = Qt::red;
    style.layers.prepend(extrude);
    TextAnimator wipe;
    TextRangeSelector sel;
    sel.driver = TextSelectorDriver::Stagger;
    sel.domain = TextSelectorDomain::Words;
    sel.staggerUs = 0;
    sel.durationUs = secondsToUs(1.0);
    sel.ease.kind = TextEaseKind::Linear;
    wipe.selectors = {sel};
    wipe.props.wipe.enabled = true;
    wipe.props.wipe.angleDeg = 0.0;
    style.animation.in.animators = {wipe};
    const QString text = QStringLiteral("HHHH");
    const Clip clip = animatedClip(style, text, secondsToUs(3.0));
    const QRectF layout(0, 0, 500, 140);
    const int full = inkOf(skiaTextAt(clip, text, layout, 1.0, secondsToUs(2.0))).count;
    const int half = inkOf(skiaTextAt(clip, text, layout, 1.0, secondsToUs(0.5))).count;
    QVERIFY(full > 1000);
    QCOMPARE(inkOf(skiaTextAt(clip, text, layout, 1.0, 0)).count, 0);
    QVERIFY2(half > full / 5 && half < full * 4 / 5, qPrintable(QStringLiteral("%1 of %2").arg(half).arg(full)));
}

void SkiaTest::tightLineHeightKeepsDescenders()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const auto inkHeight = [](double lineHeight) {
        TextStyle style;
        style.fontFamily = QStringLiteral("Inter");
        style.pixelSize = 80;
        style.lineHeight = lineHeight;
        const QString text = QStringLiteral("gypq");
        const double height = text::naturalTextSize(text, style, 400.0).height();
        return inkOf(skiaText(textClip(style, text), text, QRectF(0, 0, 400, height), 1.0, -1, nullptr)).bbox.height();
    };
    const int loose = inkHeight(1.2);
    QVERIFY(loose > 40);
    QVERIFY2(qAbs(inkHeight(0.6) - loose) <= 1, qPrintable(QStringLiteral("%1 vs %2").arg(inkHeight(0.6)).arg(loose)));
}

// The spoken word is enlarged over the layout, so the layout leaves the room it grows into.
// Right to left and cursive: the gap after a word is on its left, and the letters stay joined.
void SkiaTest::spokenWordGrowthReservesArabicGaps()
{
    TextStyle style;
    style.fontFamily = QStringLiteral("Noto Sans Arabic");
    style.pixelSize = 60;
    style.wordWrap = false;
    style.accent.rule = WordAccentRule::Karaoke;
    const QString text = QString::fromUtf8("\u0645\u0631\u062d\u0628\u0627 \u0628\u0643\u0645 \u062c\u0645\u064a\u0639\u0627");
    const auto layoutOf = [&](const TextStyle &s) {
        return text::layoutStyledText(text, s, 1.0, 900.0, 100.0, text::WordSplit::Whole);
    };
    const text::TextLayoutResult first = layoutOf(style);
    if (text::unresolvedGlyphs(*first.paragraph) > 0)
        QSKIP("No Arabic font");
    const QList<text::StyledWord> plain = first.words;
    QCOMPARE(plain.size(), 3);
    style.accent.sizeScale = 1.4;
    const QList<text::StyledWord> roomy = layoutOf(style).words;
    QCOMPARE(roomy.size(), 3);
    for (int i = 0; i + 1 < roomy.size(); ++i) {
        const QRectF a = roomy.at(i).cellRect, b = roomy.at(i + 1).cellRect;
        QVERIFY(qAbs(a.width() - plain.at(i).cellRect.width()) < 1.0);
        const double space = plain.at(i).cellRect.left() - plain.at(i + 1).cellRect.right();
        const double left = a.left() - b.right() - qMax(a.width(), b.width()) * 0.2;
        QVERIFY2(left > space * 0.45, qPrintable(QStringLiteral("gap %1: %2 of %3").arg(i).arg(left).arg(space)));
    }
}

void SkiaTest::fragmentWipeCutsEmoji()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const QString text = QString::fromUtf8("\xF0\x9F\x98\x80");
    const QRectF layout(0, 0, 200, 120);
    TextStyle base;
    base.fontFamily = QStringLiteral("Inter");
    base.pixelSize = 72;
    if (text::unresolvedGlyphs(*text::layoutStyledText(text, base, 1.0, 200.0, 120.0, text::WordSplit::Whole).paragraph) > 0)
        QSKIP("No colour emoji font");
    const auto mass = [](const QImage &image) {
        double sum = 0.0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                sum += qAlpha(image.pixel(x, y)) / 255.0;
        return sum;
    };
    for (const TextSelectorDomain domain : {TextSelectorDomain::Words, TextSelectorDomain::Lines}) {
        for (const bool outlined : {false, true}) {
            TextStyle style = base;
            if (outlined)
                style.layers = {strokeLayer(6.0, QColor(0, 255, 0)), solidFillLayer(Qt::white)};
            TextAnimator wipe;
            TextRangeSelector sel;
            sel.driver = TextSelectorDriver::Stagger;
            sel.domain = domain;
            sel.staggerUs = 0;
            sel.durationUs = secondsToUs(1.0);
            sel.ease.kind = TextEaseKind::Linear;
            wipe.selectors = {sel};
            wipe.props.wipe.enabled = true;
            wipe.props.wipe.angleDeg = 0.0;
            style.animation.in.animators = {wipe};
            const Clip clip = animatedClip(style, text, secondsToUs(3.0));
            const double full = mass(skiaTextAt(clip, text, layout, 1.0, secondsToUs(2.0)));
            const double half = mass(skiaTextAt(clip, text, layout, 1.0, secondsToUs(0.5)));
            QVERIFY(full > 1000.0);
            QVERIFY(mass(skiaTextAt(clip, text, layout, 1.0, 0)) < full * 0.01);
            QVERIFY2(half > full * 0.3 && half < full * 0.7, qPrintable(QStringLiteral("%1 of %2").arg(half).arg(full)));
            if (!GpuEffectExecutor::instance().isAvailable())
                continue;
            const auto painted = skia::makeTextPainter(clip, text, layout, 1.0, -1, secondsToUs(0.5));
            QVERIFY(painted.painter);
            QImage gpuImage;
            gl::runtime().exec([&] {
                gl::GlRuntime &rt = gl::runtime();
                auto *sk = skia::SkiaRuntime::acquire(rt);
                QVERIFY(sk);
                gl::GlTarget target = sk->paintToTarget(rt, rt.functions(), *painted.painter);
                QVERIFY(target.isValid());
                gpuImage = readStraight(rt.functions(), target);
                rt.releaseTarget(std::move(target));
            });
            QVERIFY2(qAbs(mass(gpuImage) - half) < half * 0.05,
                     qPrintable(QStringLiteral("cpu %1 gpu %2").arg(half).arg(mass(gpuImage))));
        }
    }
}

void SkiaTest::spokenWordGrowthReservesGaps()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 60;
    style.wordWrap = false;
    style.accent.rule = WordAccentRule::Karaoke;
    const QString text = QStringLiteral("Sing along with me");
    const auto wordsOf = [&](const TextStyle &s) {
        return text::layoutStyledText(text, s, 1.0, 900.0, 100.0, text::WordSplit::Whole).words;
    };
    const QList<text::StyledWord> plain = wordsOf(style);
    QCOMPARE(plain.size(), 4);
    style.accent.sizeScale = 1.2;
    QCOMPARE(text::spokenWordGrowth(style), 1.2);
    const QList<text::StyledWord> roomy = wordsOf(style);
    QCOMPARE(roomy.size(), 4);
    for (int i = 0; i + 1 < roomy.size(); ++i) {
        const QRectF a = roomy.at(i).cellRect, b = roomy.at(i + 1).cellRect;
        QVERIFY(qAbs(a.width() - plain.at(i).cellRect.width()) < 1.0);
        const double space = plain.at(i + 1).cellRect.left() - plain.at(i).cellRect.right();
        const double left = b.left() - a.right() - qMax(a.width(), b.width()) * 0.1;
        QVERIFY2(left > space * 0.45, qPrintable(QStringLiteral("gap %1: %2 of %3").arg(i).arg(left).arg(space)));
    }
}

// The typewriter caret appears after the last typed character and blinks.
void SkiaTest::arabicTextShapesRightToLeft()
{
    const QStringList families = QFontDatabase::families(QFontDatabase::Arabic);
    if (families.isEmpty())
        QSKIP("no Arabic font installed");
    const QString verse = QString::fromUtf8("بِسْمِ اللَّهِ الرَّحْمَنِ الرَّحِيمِ");
    const double width = 900.0;

    // Every installed Arabic face: ligatures and mark clusters differ from font to font.
    for (const QString &family : families) {
        for (const bool wrap : {false, true}) {
            TextStyle style;
            style.fontFamily = family;
            style.pixelSize = 40;
            style.wordWrap = wrap;
            const QList<text::StyledWord> words =
                text::layoutStyledText(verse, style, 1.0, width, 200.0, text::WordSplit::Whole).words;
            QCOMPARE(words.size(), 4);
            for (int i = 0; i < words.size(); ++i) {
                const text::StyledWord &w = words.at(i);
                // Every word lands inside the box and paints over its own cell, not a neighbour's.
                QVERIFY2(w.inkRect.left() > -10.0 && w.inkRect.right() < width + 10.0,
                         qPrintable(QStringLiteral("word %1 ink %2..%3").arg(i).arg(w.inkRect.left()).arg(w.inkRect.right())));
                QVERIFY(w.cellRect.contains(QPointF(w.inkRect.center().x(), w.cellRect.center().y())));
                // Reading order runs right to left.
                if (i > 0)
                    QVERIFY(w.cellRect.right() <= words.at(i - 1).cellRect.left() + 0.5);
            }

            // Pieces cut per character keep the joined forms the whole line was shaped with.
            const QList<text::StyledWord> chars =
                text::layoutStyledText(verse, style, 1.0, width, 200.0, text::WordSplit::Characters).words;
            QVERIFY(chars.size() > words.size());
            const auto drawnElements = [](const text::StyledWord &w) {
                int n = 0;
                for (const SkPathVerb verb : w.geometry->path.verbs())
                    n += verb != SkPathVerb::kMove;
                return n;
            };
            int wholeElements = 0;
            QRectF wholeInk;
            for (const text::StyledWord &w : words) {
                wholeElements += drawnElements(w);
                wholeInk = wholeInk.united(w.inkRect);
            }
            int charElements = 0;
            QRectF charInk;
            for (const text::StyledWord &w : chars) {
                charElements += drawnElements(w);
                charInk = charInk.united(w.inkRect);
            }
            QVERIFY2(charElements == wholeElements,
                     qPrintable(QStringLiteral("%1: %2 vs %3").arg(family).arg(charElements).arg(wholeElements)));
            QVERIFY(std::abs(charInk.left() - wholeInk.left()) < 0.5 && std::abs(charInk.right() - wholeInk.right()) < 0.5);
        }
    }
}

namespace {

const QStringList &complexScriptSamples()
{
    // Sinhala: a ZWJ conjunct (shri), yansaya, a pre-base vowel (kombuva, stored after the
    // consonant and drawn before it) and a two-part vowel; Devanagari: a conjunct plus a pre-base
    // vowel sign.
    static const QStringList samples = {
        QString::fromUtf8("ශ්‍රී"),
        QString::fromUtf8("ක්‍ය"),
        QString::fromUtf8("කෙ"),
        QString::fromUtf8("කො"),
        QString::fromUtf8("क्षि"),
    };
    return samples;
}

TextStyle layoutTestStyle()
{
    TextStyle style;
    style.pixelSize = 48;
    style.wordWrap = false;
    return style;
}

TextStyle slabStyle(const QString &family)
{
    TextStyle style = layoutTestStyle();
    style.fontFamily = family;
    return style;
}

bool hasScriptFont(QFontDatabase::WritingSystem system)
{
    return !QFontDatabase::families(system).isEmpty();
}

} // namespace

// The same request lays out to the same pieces, byte for byte.
void SkiaTest::layoutIsDeterministic()
{
    const QString text = QString::fromUtf8("Hello \U0001F600 مرحبا é ශ්‍රී\nsecond line");
    TextStyle style = layoutTestStyle();
    style.wordWrap = true;
    style.accent.rule = WordAccentRule::EveryOther;
    style.accent.sizeScale = 1.4;
    for (const text::WordSplit split : {text::WordSplit::Whole, text::WordSplit::Characters}) {
        const text::TextLayoutResult a = text::layoutStyledText(text, style, 1.0, 300.0, 200.0, split);
        const text::TextLayoutResult b = text::layoutStyledText(text, style, 1.0, 300.0, 200.0, split);
        QVERIFY(!a.words.isEmpty());
        QCOMPARE(a.words.size(), b.words.size());
        for (int i = 0; i < a.words.size(); ++i) {
            const text::StyledWord &x = a.words.at(i);
            const text::StyledWord &y = b.words.at(i);
            QCOMPARE(x.inkRect, y.inkRect);
            QCOMPARE(x.cellRect, y.cellRect);
            QCOMPARE(x.baselineY, y.baselineY);
            QCOMPARE(x.textStart, y.textStart);
            QCOMPARE(x.textLength, y.textLength);
            QCOMPARE(x.line, y.line);
            QCOMPARE(x.index, y.index);
            QCOMPARE(x.colour, y.colour);
            QCOMPARE(x.geometry->path.countVerbs(), y.geometry->path.countVerbs());
            QCOMPARE(x.geometry->path.getBounds(), y.geometry->path.getBounds());
        }
        QCOMPARE(a.paragraph->caretStops, b.paragraph->caretStops);
        QCOMPARE(a.paragraph->lineBaseline, b.paragraph->lineBaseline);
    }
}

// textStart/textLength address the source QString in UTF-16 units, whatever Skia counts in
// internally: surrogate pairs, combining marks, ZWJ sequences and Arabic must all land on the
// characters they were cut from.
void SkiaTest::textRangesRoundTripUtf16()
{
    const QString text = QString::fromUtf8("a\U0001F600b مرحبا éx ශ්‍රී \U0001F1F1\U0001F1F0 c");
    const TextStyle style = layoutTestStyle();
    for (const text::WordSplit split : {text::WordSplit::Whole, text::WordSplit::Characters}) {
        const text::TextLayoutResult laid = text::layoutStyledText(text, style, 1.0, 2000.0, 200.0, split);
        QVERIFY(!laid.words.isEmpty());
        const QList<int> &stops = laid.paragraph->caretStops;
        QVERIFY(stops.contains(0) && stops.contains(text.size()));
        QList<bool> covered(text.size(), false);
        for (const text::StyledWord &w : laid.words) {
            QVERIFY(w.textStart >= 0 && w.textLength > 0 && w.textStart + w.textLength <= text.size());
            QVERIFY2(!text.mid(w.textStart, w.textLength).trimmed().isEmpty(), "piece covers only spaces");
            // Pieces start and end at valid caret stops, so none cuts a surrogate pair, a mark or a conjunct.
            QVERIFY2(stops.contains(w.textStart), qPrintable(QString::number(w.textStart)));
            QVERIFY2(stops.contains(w.textStart + w.textLength), qPrintable(QString::number(w.textStart + w.textLength)));
            for (int p = w.textStart; p < w.textStart + w.textLength; ++p) {
                QVERIFY2(!covered.at(p), "pieces overlap");
                covered[p] = true;
            }
        }
        if (split == text::WordSplit::Whole) {
            for (int p = 0; p < text.size(); ++p)
                QVERIFY2(covered.at(p) || text.at(p).isSpace(), qPrintable(QStringLiteral("char %1 not covered").arg(p)));
        }
    }
}

// Sinhala and Devanagari go through the font collection's fallback and the shaper without a
// missing-glyph box.
void SkiaTest::complexScriptsShapeWithoutMissingGlyphs()
{
    if (!hasScriptFont(QFontDatabase::Sinhala) || !hasScriptFont(QFontDatabase::Devanagari))
        QSKIP("no Sinhala/Devanagari font installed");
    for (const QString &sample : complexScriptSamples()) {
        const text::TextLayoutResult laid =
            text::layoutStyledText(sample, layoutTestStyle(), 1.0, 600.0, 120.0, text::WordSplit::Whole);
        QVERIFY2(!laid.words.isEmpty(), qPrintable(sample));
        QCOMPARE(text::unresolvedGlyphs(*laid.paragraph), 0);
        qInfo("Sinhala/Devanagari sample %s shaped with: %s", qPrintable(sample),
              qPrintable(text::firstFontFamily(*laid.paragraph)));
        QVERIFY(!laid.words.first().inkRect.isEmpty());
    }
}

// An imported font file is matched by family until it is removed again.
void SkiaTest::userFontImportResolvesAndRemoves()
{
    const QString source = QString::fromUtf8(DRIFT_TEST_FONTS_DIR) + QStringLiteral("/anton/Anton-400.ttf");
    if (!QFile::exists(source))
        QSKIP("font bundle not present — see recipes/fetch-fonts.py in drift-addons");

    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir emptyRoot;
    QVERIFY(emptyRoot.isValid());
    reloadFontCatalog({emptyRoot.path()});
    reloadUserFonts();
    for (const QString &family : userFontFamilies())
        removeUserFont(family);

    QTemporaryDir staging;
    QVERIFY(staging.isValid());
    const QString copy = staging.filePath(QStringLiteral("picked.ttf"));
    QVERIFY(QFile::copy(source, copy));

    TextStyle style = layoutTestStyle();
    style.fontFamily = QStringLiteral("Anton");
    auto resolved = [&] {
        const text::TextLayoutResult laid =
            text::layoutStyledText(QStringLiteral("Hello"), style, 1.0, 600.0, 120.0, text::WordSplit::Whole);
        return laid.paragraph ? text::firstFontFamily(*laid.paragraph) : QString();
    };
    if (resolved() == QLatin1String("Anton"))
        QSKIP("Anton is installed system-wide");

    const auto imported = importUserFontFile(copy);
    QVERIFY2(imported.has_value(), qPrintable(imported ? QString() : imported.error()));
    const QStringList families = *imported;
    QVERIFY(!families.isEmpty());
    QVERIFY(families.contains(QStringLiteral("Anton")));
    QVERIFY(userFontFamilies().contains(QStringLiteral("Anton")));
    QCOMPARE(resolved(), QStringLiteral("Anton"));

    QVERIFY(removeUserFont(QStringLiteral("Anton")));
    QVERIFY(!userFontFamilies().contains(QStringLiteral("Anton")));
    text::clearLayoutCache();
    QVERIFY(resolved() != QLatin1String("Anton"));

    const QString notAFont = staging.filePath(QStringLiteral("bad.ttf"));
    QFile bad(notAFont);
    QVERIFY(bad.open(QIODevice::WriteOnly));
    bad.write("not a font");
    bad.close();
    const auto rejected = importUserFontFile(notAFont);
    QVERIFY(!rejected);
    QVERIFY(!rejected.error().isEmpty());
    QVERIFY(userFontFamilies().isEmpty());
    QStandardPaths::setTestModeEnabled(false);
}

void SkiaTest::variableFontWeightAxis()
{
    const QString source = QString::fromUtf8(DRIFT_TEST_DATA_DIR) + QStringLiteral("/fonts/RobotoSlab-VariableFont_wght.ttf");
    QVERIFY(QFile::exists(source));

    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir emptyRoot;
    QVERIFY(emptyRoot.isValid());
    reloadFontCatalog({emptyRoot.path()});
    reloadUserFonts();
    for (const QString &family : userFontFamilies())
        removeUserFont(family);

    QTemporaryDir staging;
    QVERIFY(staging.isValid());
    const QString copy = staging.filePath(QStringLiteral("slab.ttf"));
    QVERIFY(QFile::copy(source, copy));
    const auto imported = importUserFontFile(copy);
    QVERIFY2(imported.has_value(), qPrintable(imported ? QString() : imported.error()));
    const QStringList families = *imported;
    QVERIFY(!families.isEmpty());
    const QString family = families.first();

    const FontWeightRange range = fontWeightRange(family);
    QVERIFY(range.variable);
    QCOMPARE(range.min, 100);
    QCOMPARE(range.max, 900);
    QCOMPARE(range.def, 400);
    QVERIFY(!fontWeightRange(QStringLiteral("No Such Family 12345")).variable);

    TextStyle style = slabStyle(family);
    style.fontWeight = 150;
    const ResolvedFont light = resolveFont(style);
    style.fontWeight = 850;
    const ResolvedFont heavy = resolveFont(style);
    QVERIFY(light.family != heavy.family);
    QCOMPARE(light.weight, 150);
    QCOMPARE(heavy.weight, 850);
    style.fontWeight = 850;
    QCOMPARE(resolveFont(style).family, heavy.family);
    style.fontWeight = 5000;
    QCOMPARE(resolveFont(style).weight, 900);
    style.fontWeight = 1;
    QCOMPARE(resolveFont(style).weight, 100);

    const auto width = [&](int weight) {
        text::clearLayoutCache();
        TextStyle s = slabStyle(family);
        s.fontWeight = weight;
        const text::TextLayoutResult laid =
            text::layoutStyledText(QStringLiteral("Hamburgefonstiv"), s, 1.0, 2000.0, 120.0, text::WordSplit::Whole);
        return laid.words.isEmpty() ? 0.0 : laid.words.first().cellRect.width();
    };
    const double thin = width(100);
    const double regular = width(400);
    const double black = width(900);
    QVERIFY(thin > 0.0);
    QVERIFY(thin < regular);
    QVERIFY(regular < black);
    QCOMPARE(width(950), black);
    QVERIFY(width(401) > regular);

    text::clearLayoutCache();
    TextStyle s = slabStyle(family);
    s.fontWeight = 700;
    const text::TextLayoutResult laid =
        text::layoutStyledText(QStringLiteral("Hello"), s, 1.0, 2000.0, 120.0, text::WordSplit::Whole);
    QVERIFY(laid.paragraph);
    QCOMPARE(text::firstFontFamily(*laid.paragraph), family);

    QVERIFY(removeUserFont(family));
    QVERIFY(!fontWeightRange(family).variable);
    QStandardPaths::setTestModeEnabled(false);
}

namespace {

QString isolatedUserFont(const QString &sourcePath, QTemporaryDir &staging, const QString &name, QString *family)
{
    QStandardPaths::setTestModeEnabled(true);
    reloadFontCatalog({staging.filePath(QStringLiteral("empty"))});
    reloadUserFonts();
    for (const QString &existing : userFontFamilies())
        removeUserFont(existing);
    const QString copy = staging.filePath(name);
    if (!QFile::copy(sourcePath, copy))
        return {};
    const auto imported = importUserFontFile(copy);
    if (!imported || imported->isEmpty())
        return {};
    *family = imported->first();
    return copy;
}

Project textProject(const QString &family, int weight)
{
    Project project;
    project.tracks().clear();
    project.tracks().append(Track{.id = {}, .type = TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    Clip clip;
    clip.id = QStringLiteral("title");
    clip.name = QStringLiteral("Title");
    clip.type = ClipType::Text;
    clip.timelineDuration = secondsToUs(1.0);
    clip.textStyle.fontFamily = family;
    clip.textStyle.fontWeight = weight;
    project.tracks()[0].clips.append(clip);
    return project;
}

} // namespace

void SkiaTest::fontsRoundTripThroughABundle()
{
    const QString source = QString::fromUtf8(DRIFT_TEST_DATA_DIR) + QStringLiteral("/fonts/RobotoSlab-VariableFont_wght.ttf");
    QTemporaryDir staging;
    QVERIFY(staging.isValid());
    QString family;
    QVERIFY(!isolatedUserFont(source, staging, QStringLiteral("slab.ttf"), &family).isEmpty());

    Project project = textProject(family, 650);
    Clip heavy = project.tracks()[0].clips.first();
    heavy.id = QStringLiteral("heavy");
    heavy.name = QStringLiteral("Heavy");
    heavy.textStyle.fontWeight = 900;
    project.tracks()[0].clips.append(heavy);

    QStringList skipped;
    const QList<drift::bundle::MediaEntry> fonts = drift::bundle::collectFonts(project, &skipped);
    QVERIFY(skipped.isEmpty());
    QCOMPARE(fonts.size(), 2);
    QCOMPARE(fonts.first().family, family);
    QCOMPARE(fonts.first().fontSource, QStringLiteral("user"));
    QCOMPARE(fonts.first().data, fonts.last().data);

    drift::bundle::WriteRequest request;
    request.parts = drift::parts::writeParts(project, {});
    request.media = fonts;
    const QString bundlePath = staging.filePath(QStringLiteral("fonts.drift"));
    const auto written = drift::bundle::write(bundlePath, request, {});
    QVERIFY2(written.has_value(), qPrintable(written ? QString() : written.error()));

    const auto info = drift::bundle::readManifest(bundlePath);
    QVERIFY2(info.has_value(), qPrintable(info ? QString() : info.error()));
    QCOMPARE(info->media.size(), 2);
    QCOMPARE(info->media.first().role, drift::bundle::MediaRole::Font);
    QCOMPARE(info->media.first().family, family);
    QCOMPARE(info->media.first().weight, 650);
    QVERIFY(info->media.first().fileName.startsWith(QStringLiteral("fonts/")));
    QVERIFY(info->media.first().fileName.endsWith(QStringLiteral(".ttf")));
    QCOMPARE(info->media.first().fileName, info->media.last().fileName); // one variable file

    const QString extractDir = staging.filePath(QStringLiteral("out"));
    QHash<QString, QString> remap;
    const auto extracted = drift::bundle::extract(bundlePath, extractDir, {}, &remap);
    QVERIFY2(extracted.has_value(), qPrintable(extracted ? QString() : extracted.error()));
    QVERIFY(remap.isEmpty());
    QVERIFY(QFileInfo(extractDir + QLatin1Char('/') + info->media.first().fileName).isFile());

    // Identical face already here: nothing to import.
    QVERIFY(drift::bundle::importBundledFonts(info->media, extractDir).isEmpty());

    QVERIFY(removeUserFont(family));
    QCOMPARE(fontOrigin(family), FontOrigin::Missing);
    QCOMPARE(drift::bundle::collectMissingFonts(project).size(), 1);

    const QStringList imported = drift::bundle::importBundledFonts(info->media, extractDir);
    QCOMPARE(imported, QStringList{family});
    QCOMPARE(fontOrigin(family), FontOrigin::User);
    QVERIFY(drift::bundle::collectMissingFonts(project).isEmpty());
    QVERIFY(fontWeightRange(family).variable);

    text::clearLayoutCache();
    const text::TextLayoutResult laid = text::layoutStyledText(
        QStringLiteral("Hello"), project.tracks()[0].clips.first().textStyle, 1.0, 2000.0, 120.0, text::WordSplit::Whole);
    QVERIFY(laid.paragraph);
    QCOMPARE(text::firstFontFamily(*laid.paragraph), family);

    removeUserFont(family);
    QStandardPaths::setTestModeEnabled(false);
}

void SkiaTest::restrictedFontsAreNotEmbedded()
{
    QFile source(QString::fromUtf8(DRIFT_TEST_DATA_DIR) + QStringLiteral("/fonts/RobotoSlab-VariableFont_wght.ttf"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    QByteArray bytes = source.readAll();

    const auto u16 = [&](int at) { return (quint8(bytes[at]) << 8) | quint8(bytes[at + 1]); };
    const auto u32 = [&](int at) { return (quint32(u16(at)) << 16) | quint32(u16(at + 2)); };
    int fsTypeAt = -1;
    for (int i = 0, n = u16(4); i < n; ++i) {
        const int record = 12 + i * 16;
        if (bytes.mid(record, 4) == "OS/2")
            fsTypeAt = int(u32(record + 8)) + 8;
    }
    QVERIFY(fsTypeAt > 0);
    bytes[fsTypeAt] = 0;
    bytes[fsTypeAt + 1] = 0x02;

    QTemporaryDir staging;
    QVERIFY(staging.isValid());
    const QString patched = staging.filePath(QStringLiteral("restricted-source.ttf"));
    QFile out(patched);
    QVERIFY(out.open(QIODevice::WriteOnly));
    out.write(bytes);
    out.close();

    QString family;
    QVERIFY(!isolatedUserFont(patched, staging, QStringLiteral("restricted.ttf"), &family).isEmpty());

    QStringList skipped;
    const QList<drift::bundle::MediaEntry> fonts =
        drift::bundle::collectFonts(textProject(family, 400), &skipped);
    QVERIFY(fonts.isEmpty());
    QCOMPARE(skipped, QStringList{family});

    removeUserFont(family);
    QStandardPaths::setTestModeEnabled(false);
}

void SkiaTest::missingFontsCoverRolesCuesAndAddons()
{
    const QString source = QString::fromUtf8(DRIFT_TEST_DATA_DIR) + QStringLiteral("/fonts/RobotoSlab-VariableFont_wght.ttf");
    QTemporaryDir staging;
    QVERIFY(staging.isValid());
    QString family;
    QVERIFY(!isolatedUserFont(source, staging, QStringLiteral("slab.ttf"), &family).isEmpty());

    Project project = textProject(QStringLiteral("Missing Block Font"), 400);
    Clip &title = project.tracks()[0].clips.first();
    title.textStyle.roles.resize(kWordRoleCount);
    title.textStyle.roles[kRoleActive].fontFamily = QStringLiteral("Missing Role Font");
    title.textStyle.roles[kRoleEmphasis1].fontFamily = family;

    Clip captions;
    captions.id = QStringLiteral("captions");
    captions.type = ClipType::Subtitle;
    captions.textStyle.fontFamily = family;
    SubtitleCue cue;
    cue.endUs = secondsToUs(1.0);
    cue.text = QStringLiteral("hi");
    cue.styleOverride = QJsonObject{{QStringLiteral("fontFamily"), QStringLiteral("Missing Cue Font")}};
    captions.subtitleCues = {cue};
    project.tracks().append(Track{.id = {}, .type = TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks()[1].clips.append(captions);

    const QList<drift::bundle::MissingFont> missing = drift::bundle::collectMissingFonts(project);
    QStringList names;
    for (const drift::bundle::MissingFont &font : missing)
        names.append(font.family);
    names.sort();
    QCOMPARE(names, (QStringList{QStringLiteral("Missing Block Font"), QStringLiteral("Missing Cue Font"),
                                 QStringLiteral("Missing Role Font")}));
    for (const drift::bundle::MissingFont &font : missing) {
        if (font.family == QLatin1String("Missing Cue Font"))
            QCOMPARE(font.clips, QStringList{QStringLiteral("Captions")});
    }

    drift::bundle::AddonRef addon;
    addon.id = QStringLiteral("not-installed-fonts");
    addon.name = QStringLiteral("Not Installed Fonts");
    addon.kinds = {QStringLiteral("fonts")};
    addon.fontFamilies = {QStringLiteral("missing cue font")};
    for (const drift::bundle::MissingFont &font : drift::bundle::collectMissingFonts(project, {addon}))
        QCOMPARE(font.addonId, font.family == QLatin1String("Missing Cue Font") ? addon.id : QString());
    QCOMPARE(drift::bundle::collectMissingFonts(project, {addon}).size(), 3);

    removeUserFont(family);
    QStandardPaths::setTestModeEnabled(false);
}

void SkiaTest::addonFontFamiliesAreRecordedAndReported()
{
    QStandardPaths::setTestModeEnabled(true);
    const QString addonId = QStringLiteral("test.fontaddon");
    const QString installDir = drift::addon::addonInstallDir(addonId);
    QDir(installDir).removeRecursively();
    auto cleanup = qScopeGuard([&] {
        (void)drift::addon::forgetInstalledAddon(addonId);
        QDir(installDir).removeRecursively();
        drift::addon::reloadAddonRegistry();
        QStandardPaths::setTestModeEnabled(false);
    });

    const QString packageDir = installDir + QStringLiteral("/fonts/slab");
    QVERIFY(QDir().mkpath(packageDir));
    QVERIFY(QFile::copy(QString::fromUtf8(DRIFT_TEST_DATA_DIR) + QStringLiteral("/fonts/RobotoSlab-VariableFont_wght.ttf"),
                        packageDir + QStringLiteral("/slab.ttf")));
    QFile manifest(packageDir + QStringLiteral("/family.json"));
    QVERIFY(manifest.open(QIODevice::WriteOnly));
    manifest.write(R"({"id":"slab","family":"Test Addon Slab","category":"clean","faces":[
        {"weight":400,"italic":false,"styleName":"Regular","file":"slab.ttf"}]})");
    manifest.close();

    drift::addon::PackageInfo info;
    info.id = addonId;
    info.version = QStringLiteral("1.0.0");
    info.name = QStringLiteral("Test Fonts");
    info.provides = {{QStringLiteral("fonts"), QStringLiteral("fonts"), 1}};
    const auto install = [&] {
        const auto recorded = drift::addon::recordInstalledAddon(info);
        QVERIFY2(recorded.has_value(), qPrintable(recorded ? QString() : recorded.error()));
        drift::addon::reloadAddonRegistry();
        reloadFontCatalog({installDir + QStringLiteral("/fonts")});
    };
    const auto uninstall = [&] {
        const auto forgotten = drift::addon::forgetInstalledAddon(addonId);
        QVERIFY2(forgotten.has_value(), qPrintable(forgotten ? QString() : forgotten.error()));
        drift::addon::reloadAddonRegistry();
        reloadFontCatalog({installDir + QStringLiteral("/none")});
    };

    install();
    Project project = textProject(QStringLiteral("Test Addon Slab"), 400);
    Clip other = project.tracks()[0].clips.first();
    other.id = QStringLiteral("other");
    other.name = QStringLiteral("Other");
    other.textStyle.fontFamily = QStringLiteral("Unknown Family");
    project.tracks()[0].clips.append(other);

    const QList<drift::bundle::AddonRef> addons = drift::bundle::collectAddons(project);
    QCOMPARE(addons.size(), 1);
    QCOMPARE(addons.first().id, addonId);
    QCOMPARE(addons.first().fontFamilies, QStringList{QStringLiteral("Test Addon Slab")});
    QVERIFY(drift::bundle::collectMissingFonts(project, addons).size() == 1);

    QTemporaryDir staging;
    QVERIFY(staging.isValid());
    drift::bundle::WriteRequest request;
    request.parts = drift::parts::writeParts(project, {});
    request.addons = addons;
    const QString bundlePath = staging.filePath(QStringLiteral("addons.drift"));
    const auto written = drift::bundle::write(bundlePath, request, {});
    QVERIFY2(written.has_value(), qPrintable(written ? QString() : written.error()));
    const auto read = drift::bundle::readManifest(bundlePath);
    QVERIFY2(read.has_value(), qPrintable(read ? QString() : read.error()));
    QCOMPARE(read->addons.size(), 1);
    QCOMPARE(read->addons.first().fontFamilies, addons.first().fontFamilies);

    uninstall();
    QCOMPARE(fontOrigin(QStringLiteral("Test Addon Slab")), FontOrigin::Missing);
    const QList<drift::bundle::MissingFont> missing = drift::bundle::collectMissingFonts(project, read->addons);
    QCOMPARE(missing.size(), 2);
    for (const drift::bundle::MissingFont &font : missing) {
        if (font.family == QLatin1String("Test Addon Slab")) {
            QCOMPARE(font.addonId, addonId);
            QCOMPARE(font.addonName, QStringLiteral("Test Fonts"));
        } else {
            QCOMPARE(font.family, QStringLiteral("Unknown Family"));
            QVERIFY(font.addonId.isEmpty());
        }
    }

    // A bundle written before the families were recorded cannot say what the addon supplies.
    QList<drift::bundle::AddonRef> legacy = read->addons;
    legacy.first().fontFamilies.clear();
    const QList<drift::bundle::MissingFont> legacyMissing = drift::bundle::collectMissingFonts(project, legacy);
    QCOMPARE(legacyMissing.size(), 2);
    for (const drift::bundle::MissingFont &font : legacyMissing)
        QVERIFY(font.addonId.isEmpty());

    install();
    const QList<drift::bundle::MissingFont> installed = drift::bundle::collectMissingFonts(project, read->addons);
    QCOMPARE(installed.size(), 1);
    QCOMPARE(installed.first().family, QStringLiteral("Unknown Family"));
}

void SkiaTest::systemFontFamiliesAreListed()
{
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
    QVERIFY(!systemFontFamilies().isEmpty());
#else
    QSKIP("system font list is only asserted on desktop");
#endif
}

// A character split may not cut a shaping cluster, even where UAX #29 has a boundary.
void SkiaTest::characterPiecesNeverSplitShapingClusters()
{
    if (!hasScriptFont(QFontDatabase::Sinhala) || !hasScriptFont(QFontDatabase::Devanagari))
        QSKIP("no Sinhala/Devanagari font installed");
    for (const QString &sample : complexScriptSamples()) {
        const text::TextLayoutResult laid =
            text::layoutStyledText(sample, layoutTestStyle(), 1.0, 600.0, 120.0, text::WordSplit::Characters);
        QCOMPARE(laid.words.size(), 1);
        QCOMPARE(laid.words.first().textStart, 0);
        QCOMPARE(laid.words.first().textLength, int(sample.size()));
        QCOMPARE(laid.paragraph->caretStops, (QList<int>{0, int(sample.size())}));
    }
    // Separate words stay separate pieces.
    const QString two = complexScriptSamples().at(0) + QLatin1Char(' ') + complexScriptSamples().at(2);
    const text::TextLayoutResult laid =
        text::layoutStyledText(two, layoutTestStyle(), 1.0, 600.0, 120.0, text::WordSplit::Characters);
    QCOMPARE(laid.words.size(), 2);
}

void SkiaTest::caretDrawsAfterLastVisibleFragment()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 48;
    style.animation.in = legacyTextAnimationSlot(QStringLiteral("typewriter"), 0, QStringLiteral("linear"),
                                                 QStringLiteral("character"), 100000, QStringLiteral("forward"));
    style.animation.in.params.insert(QStringLiteral("caret"), VectorSlotValue::fromScalar(1.0));
    style.animation.in.params.insert(QStringLiteral("lead"), VectorSlotValue::fromScalar(0.0));
    const QString text = QStringLiteral("type");
    const QRectF layout(0, 0, 400, 120);
    const Clip clip = animatedClip(style, text, secondsToUs(3.0));
    TextStyle bare = style;
    bare.animation.in.params.insert(QStringLiteral("caret"), VectorSlotValue::fromScalar(0.0));
    const Clip noCaret = animatedClip(bare, text, secondsToUs(3.0));
    // Blink phase 0 → on: the caret adds ink to the right of the first glyph.
    const Ink withCaret = inkOf(skiaTextAt(clip, text, layout, 1.0, 0));
    const Ink without = inkOf(skiaTextAt(noCaret, text, layout, 1.0, 0));
    QVERIFY2(withCaret.count > without.count + 20, qPrintable(describe(without, withCaret)));
    QVERIFY(withCaret.bbox.right() > without.bbox.right() + 2);
    // 250 ms in the caret is off (200 on / 300 off).
    const Ink off = inkOf(skiaTextAt(clip, text, layout, 1.0, 250000));
    const Ink offBare = inkOf(skiaTextAt(noCaret, text, layout, 1.0, 250000));
    QVERIFY2(qAbs(off.count - offBare.count) < 10, qPrintable(describe(offBare, off)));
}

namespace {

std::shared_ptr<const text::FragmentSet> editSet(const QString &string, bool wrap, double width = 600.0,
                                                 double height = 300.0, const QString &family = QString())
{
    TextStyle style = layoutTestStyle();
    style.wordWrap = wrap;
    style.align = TextAlign::Left;
    style.valign = TextVAlign::Top;
    if (!family.isEmpty())
        style.fontFamily = family;
    return text::fragmentsFor(string, style, width, height, 1.0, text::WordSplit::Whole);
}

} // namespace

void SkiaTest::inlineCaretIsMonotonicOnALatinLine()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const auto set = editSet(QStringLiteral("Hello world"), false);
    QVERIFY(set && set->paragraph);
    const QList<int> &stops = text::caretStops(*set);
    QCOMPARE(stops.size(), 12);
    double previous = -1.0;
    for (const int stop : stops) {
        const QRectF caret = text::caretRect(*set, stop);
        QVERIFY2(caret.height() > 20.0, qPrintable(QString::number(stop)));
        QVERIFY2(caret.x() > previous, qPrintable(QStringLiteral("stop %1 x %2 after %3").arg(stop).arg(caret.x()).arg(previous)));
        previous = caret.x();
    }
    QVERIFY(qAbs(text::caretRect(*set, 0).x()) < 1.0);
}

void SkiaTest::inlineCaretRunsRightToLeftInArabic()
{
    const QStringList families = QFontDatabase::families(QFontDatabase::Arabic);
    if (families.isEmpty())
        QSKIP("no Arabic font installed");
    const auto set = editSet(QString::fromUtf8("مرحبا بكم"), false, 900.0, 200.0, families.first());
    QVERIFY(set && set->paragraph);
    const QList<int> &stops = text::caretStops(*set);
    QVERIFY(stops.size() > 3);
    for (int i = 1; i < stops.size(); ++i) {
        QVERIFY2(text::caretRect(*set, stops.at(i)).x() < text::caretRect(*set, stops.at(i - 1)).x() + 0.01,
                 qPrintable(QStringLiteral("stop %1").arg(stops.at(i))));
    }
    QVERIFY(text::caretRect(*set, 0).x() > text::caretRect(*set, stops.last()).x() + 20.0);
}

void SkiaTest::inlineCaretNeverStopsInsideASinhalaConjunct()
{
    if (!hasScriptFont(QFontDatabase::Sinhala))
        QSKIP("no Sinhala font installed");
    const QString conjunct = QString::fromUtf8("ශ්‍රී");
    const auto set = editSet(conjunct, false, 600.0, 200.0, QFontDatabase::families(QFontDatabase::Sinhala).first());
    QVERIFY(set && set->paragraph);
    QCOMPARE(text::caretStops(*set), (QList<int>{0, int(conjunct.size())}));
    // Clicking anywhere across it lands on one end or the other.
    const QRectF end = text::caretRect(*set, int(conjunct.size()));
    for (double x = 0.0; x <= end.x(); x += end.x() / 8.0) {
        const int pos = text::hitTest(*set, QPointF(x, end.center().y()));
        QVERIFY2(pos == 0 || pos == conjunct.size(), qPrintable(QString::number(pos)));
    }
}

void SkiaTest::inlineHitTestInvertsCaretRect()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const auto set = editSet(QStringLiteral("alpha beta gamma delta epsilon zeta"), true, 330.0, 300.0);
    QVERIFY(set && set->paragraph);
    QVERIFY(set->paragraph->lineStart.size() >= 2);
    for (const int stop : text::caretStops(*set)) {
        const QRectF caret = text::caretRect(*set, stop);
        const QPointF centre(caret.x(), caret.center().y());
        QCOMPARE(text::hitTest(*set, centre), stop);
    }
    // The start of a wrapped line is drawn on that line, not at the end of the one above.
    const int wrapped = set->paragraph->lineStart.at(1);
    QVERIFY(text::caretRect(*set, wrapped).y() > text::caretRect(*set, wrapped - 1).y() + 10.0);
    // The end of the text belongs to the last line.
    const int size = int(set->paragraph->text.size());
    QCOMPARE(text::caretRect(*set, size).y(), set->paragraph->lineBaseline.last() - set->paragraph->lineAscent.last());
    // Clicks above and below the block pick the first and the last line.
    QCOMPARE(text::hitTest(*set, QPointF(0, -500)), 0);
    QVERIFY(text::hitTest(*set, QPointF(5000, 5000)) >= wrapped);
}

void SkiaTest::inlineCaretOnEmptyAndBlankLines()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const auto empty = editSet(QString(), true);
    QVERIFY(empty && empty->paragraph);
    QVERIFY(empty->frags.isEmpty());
    const QRectF emptyCaret = text::caretRect(*empty, 0);
    QVERIFY(emptyCaret.height() > 20.0);
    QVERIFY(qIsFinite(emptyCaret.x()) && qIsFinite(emptyCaret.y()));
    QCOMPARE(text::hitTest(*empty, QPointF(10, 10)), 0);

    const auto blank = editSet(QStringLiteral("  "), true);
    QVERIFY(blank && blank->paragraph);
    QVERIFY(blank->frags.isEmpty());
    QVERIFY(text::caretRect(*blank, 1).x() > text::caretRect(*blank, 0).x());

    // After a trailing newline, and between two newlines, the caret sits on a line of its own.
    const auto trailing = editSet(QStringLiteral("ab\n"), true);
    QCOMPARE(trailing->paragraph->lineStart.size(), 2);
    QVERIFY(text::caretRect(*trailing, 3).y() > text::caretRect(*trailing, 0).y() + 10.0);
    QVERIFY(qAbs(text::caretRect(*trailing, 3).x()) < 1.0);
    const auto between = editSet(QStringLiteral("a\n\nb"), true);
    QCOMPARE(between->paragraph->lineStart.size(), 3);
    const double y0 = text::caretRect(*between, 0).y();
    const double y1 = text::caretRect(*between, 2).y();
    const double y2 = text::caretRect(*between, 3).y();
    QVERIFY(y1 > y0 + 10.0 && y2 > y1 + 10.0);
}

void SkiaTest::inlineSelectionSpansWrappedLines()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const auto set = editSet(QStringLiteral("alpha beta gamma delta epsilon zeta"), true, 330.0, 300.0);
    QVERIFY(set && set->paragraph && set->paragraph->lineStart.size() >= 2);
    const int wrapped = set->paragraph->lineStart.at(1);
    const QList<QRectF> across = text::selectionRects(*set, wrapped - 3, wrapped + 3);
    QCOMPARE(across.size(), 2);
    QVERIFY(across.at(1).y() > across.at(0).y() + 10.0);
    QVERIFY(across.at(0).width() > 1.0 && across.at(1).width() > 1.0);
    QCOMPARE(text::selectionRects(*set, 2, 5).size(), 1);
    QVERIFY(text::selectionRects(*set, 4, 4).isEmpty());
    // Reversed ends select the same span.
    QCOMPARE(text::selectionRects(*set, wrapped + 3, wrapped - 3), across);
}

void SkiaTest::inlineLineAndWordNavigation()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const QString string = QString::fromUtf8("alpha \U0001F600 beta gamma delta epsilon zeta");
    const auto set = editSet(string, true, 330.0, 300.0);
    QVERIFY(set && set->paragraph && set->paragraph->lineStart.size() >= 2);
    const text::ParagraphLayout &layout = *set->paragraph;

    const std::pair<int, int> word = text::wordAt(*set, string.indexOf(QStringLiteral("beta")) + 1);
    QCOMPARE(string.mid(word.first, word.second - word.first), QStringLiteral("beta"));
    // Past the emoji (a surrogate pair) the offsets are still UTF-16.
    const std::pair<int, int> gamma = text::wordAt(*set, string.indexOf(QStringLiteral("gamma")));
    QCOMPARE(string.mid(gamma.first, gamma.second - gamma.first), QStringLiteral("gamma"));

    QCOMPARE(text::lineEdge(*set, 2, false), 0);
    const int lineEnd = text::lineEdge(*set, 2, true);
    QCOMPARE(lineEnd, layout.lineVisibleEnd.at(0));
    // End of a wrapped line stays on it.
    QCOMPARE(text::caretRect(*set, lineEnd).y(), text::caretRect(*set, 0).y());
    QCOMPARE(text::lineEdge(*set, int(string.size()), true), int(string.size()));
    QCOMPARE(text::lineEdge(*set, layout.lineStart.at(1) + 1, false), layout.lineStart.at(1));

    const int down = text::lineMoveCaret(*set, 3, 1);
    QVERIFY(down >= layout.lineStart.at(1));
    QVERIFY(qAbs(text::caretRect(*set, down).x() - text::caretRect(*set, 3).x()) < 40.0);
    const int back = text::lineMoveCaret(*set, down, -1, text::caretRect(*set, 3).x());
    QCOMPARE(back, 3);
    QCOMPARE(text::lineMoveCaret(*set, 3, -1), 0);
    QCOMPARE(text::lineMoveCaret(*set, 3, 99), int(string.size()));
}

// The decorations are a layer of their own over a clip that rests while it is edited; export
// builds its options from scratch and so never carries them.
void SkiaTest::inlineDecorRendersAndExportNeverCarriesIt()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    QVERIFY(!FrameCompositor::RenderOptions{}.textEdit.active());
    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");

    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 60;
    style.align = TextAlign::Left;
    style.animation.in = legacyTextAnimationSlot(QStringLiteral("typewriter"), 0, QStringLiteral("linear"),
                                                 QStringLiteral("character"), 1000000, QStringLiteral("forward"));
    Project project;
    project.setResolution(400, 160);
    project.tracks().clear();
    project.tracks().append(Track{.id = {}, .type = TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    Clip clip;
    clip.id = QStringLiteral("edited");
    clip.type = ClipType::Text;
    clip.textContent = QStringLiteral("Hello");
    clip.textStyle = style;
    clip.timelineStart = 0;
    clip.timelineDuration = secondsToUs(3.0);
    setTestRect(clip, 0.0, 0.0, 400.0, 160.0);
    project.tracks()[0].clips.append(clip);
    FrameCompositor compositor;
    compositor.setProject(&project);

    const auto bright = [](const QImage &image) {
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                count += qRed(image.pixel(x, y)) > 150 ? 1 : 0;
        return count;
    };
    // Mid-typewriter nothing has been typed yet; the edited clip rests, so the text is whole.
    const QImage plain = compositor.compositeAt(0);
    FrameCompositor::RenderOptions options;
    options.textEdit.clipId = clip.id;
    options.textEdit.cursor = 5;
    const QImage resting = compositor.compositeAt(0, options);
    QVERIFY(bright(resting) > bright(plain) + 200);

    // A selection tints behind the word; the picture changes with the selection alone.
    options.textEdit.selStart = 1;
    options.textEdit.selEnd = 4;
    options.textEdit.selectionColor = QColor(0, 0, 255, 160);
    const QImage selected = compositor.compositeAt(0, options);
    QVERIFY(selected != resting);

    // The caret on empty text still draws.
    project.tracks()[0].clips[0].textContent.clear();
    project.tracks()[0].clips[0].name.clear();
    compositor.clearNestedViewCache();
    options.textEdit.selStart = options.textEdit.selEnd = -1;
    options.textEdit.cursor = 0;
    const QImage emptyPlain = compositor.compositeAt(0);
    const QImage emptyCaret = compositor.compositeAt(0, options);
    QVERIFY(emptyCaret != emptyPlain);
    QVERIFY(bright(emptyCaret) > 10);
}

// Neon flicker is time-driven even at speed 0, so it must count as animated.
// A disintegrate leaves no text behind once every grain has left, and a dust-in shows the plain text
// once every grain has landed. Grains are made too small to draw so only the text's own pixels count.
void SkiaTest::textParticlesHandOffCleanly()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const QString text = QStringLiteral("HELLO");
    const QRectF layout(0, 0, 400, 120);
    const auto styleWith = [](TextParticleMode mode) {
        TextStyle style;
        style.fontFamily = QStringLiteral("Inter");
        style.pixelSize = 64;
        TextAnimator a;
        a.props.particles.enabled = true;
        a.props.particles.mode = mode;
        a.props.particles.size = 0.1;
        TextAnimationSlot &slot = mode == TextParticleMode::Dust ? style.animation.in : style.animation.out;
        slot.animators = {a};
        slot.durationUs = 1000000;
        return style;
    };
    const Clip plainClip = animatedClip(TextStyle{}, text, secondsToUs(3.0));
    Clip plain = plainClip;
    plain.textStyle = styleWith(TextParticleMode::Disintegrate);
    plain.textStyle.animation = TextAnimationSet{};
    const Ink whole = inkOf(skiaTextAt(plain, text, layout, 1.0, secondsToUs(1.0)));
    QVERIFY(whole.count > 500);

    const Clip out = animatedClip(styleWith(TextParticleMode::Disintegrate), text, secondsToUs(3.0));
    QCOMPARE(inkOf(skiaTextAt(out, text, layout, 1.0, secondsToUs(1.0))).count, whole.count);
    const int half = inkOf(skiaTextAt(out, text, layout, 1.0, secondsToUs(2.5))).count;
    QVERIFY2(half > 0 && half < whole.count, qPrintable(QString::number(half)));
    QCOMPARE(inkOf(skiaTextAt(out, text, layout, 1.0, secondsToUs(3.0))).count, 0);
    QCOMPARE(inkOf(skiaTextAt(out, text, layout, 1.0, secondsToUs(2.5))).count, half);

    const Clip in = animatedClip(styleWith(TextParticleMode::Dust), text, secondsToUs(3.0));
    QCOMPARE(inkOf(skiaTextAt(in, text, layout, 1.0, 0)).count, 0);
    const int landing = inkOf(skiaTextAt(in, text, layout, 1.0, secondsToUs(0.5))).count;
    QVERIFY2(landing > 0 && landing < whole.count, qPrintable(QString::number(landing)));
    QCOMPARE(inkOf(skiaTextAt(in, text, layout, 1.0, secondsToUs(1.0))).count, whole.count);
}

// Keyframed colours change the style every frame; the grains' samples and sim are keyed on the style at
// a fixed moment of the slot, so playback keeps hitting the same cache entries.
void SkiaTest::textParticleCachesSurviveKeyframedColour()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 64;
    style.layers = {solidFillLayer(Qt::white)};
    style.keyframes[QStringLiteral("layer.fill.color.g")].setKeyframe(0, 0.0);
    style.keyframes[QStringLiteral("layer.fill.color.g")].setKeyframe(secondsToUs(3.0), 1.0);
    QVERIFY(style.isAnimated());
    TextAnimator a;
    a.props.particles.enabled = true;
    a.props.particles.size = 0.1;
    style.animation.out.animators = {a};
    style.animation.out.durationUs = 1000000;
    const QString text = QStringLiteral("HELLO");
    const QRectF layout(0, 0, 400, 120);
    const Clip clip = animatedClip(style, text, secondsToUs(3.0));

    skia::clearTextGeometryCache();
    particles::clearCache();
    skiaTextAt(clip, text, layout, 1.0, secondsToUs(2.2));
    QCOMPARE(skia::textGrainsCacheCount(), 1);
    QCOMPARE(particles::textCacheEntryCount(), 1);
    skiaTextAt(clip, text, layout, 1.0, secondsToUs(2.6));
    skiaTextAt(clip, text, layout, 1.0, secondsToUs(2.3));
    QCOMPARE(skia::textGrainsCacheCount(), 1);
    QCOMPARE(particles::textCacheEntryCount(), 1);
}

void SkiaTest::neonFlickerIsAnimated()
{
    TextShaderEffect neon;
    neon.id = QStringLiteral("neon-pulse");
    neon.params.insert(QStringLiteral("speed"), VectorSlotValue::fromScalar(0.0));
    neon.params.insert(QStringLiteral("flicker"), VectorSlotValue::fromScalar(0.3));
    QVERIFY(skia::textEffectIsAnimated(neon));
    neon.params.insert(QStringLiteral("flicker"), VectorSlotValue::fromScalar(0.0));
    QVERIFY(!skia::textEffectIsAnimated(neon));
}

// A long shadow reaches `length` px along its angle, nothing appears on the other side, and the fade
// leaves the tail more transparent than the root.
void SkiaTest::longShadowSweepsAndFades()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const auto render = [](double length, double fade) {
        TextStyle style;
        style.fontFamily = QStringLiteral("Inter");
        style.fontWeight = 800;
        style.pixelSize = 100;
        TextShadingLayer shadow = solidFillLayer(QColor(255, 0, 0), QStringLiteral("long"));
        shadow.kind = TextLayerKind::Extrude;
        shadow.extrudeLong = true;
        shadow.extrudeAngle = 0.0;
        shadow.width = length;
        shadow.extrudeFade = fade;
        style.layers = {shadow};
        QRectF rect;
        const QImage image = skiaTextAt(textClip(style, QStringLiteral("I")), QStringLiteral("I"), QRectF(0, 0, 600, 200),
                                        1.0, 0, &rect);
        return std::pair(image, rect.topLeft());
    };
    const auto [shortShadow, shortOrigin] = render(10.0, 0.0);
    const auto [longShadow, longOrigin] = render(120.0, 0.0);
    const Ink s = inkOf(shortShadow);
    const Ink l = inkOf(longShadow);
    QVERIFY(s.count > 0);
    const double shortRight = s.bbox.right() + shortOrigin.x(), longRight = l.bbox.right() + longOrigin.x();
    QVERIFY2(longRight >= shortRight + 100, qPrintable(QStringLiteral("%1 vs %2").arg(longRight).arg(shortRight)));
    QVERIFY(qAbs(l.bbox.left() + longOrigin.x() - (s.bbox.left() + shortOrigin.x())) <= 1.5);
    const QColor tailColor = longShadow.pixelColor(l.bbox.right() - 6, l.bbox.center().y());
    QVERIFY(tailColor.red() > 200 && tailColor.green() < 20 && tailColor.blue() < 20);

    const QImage faded = render(120.0, 1.0).first;
    const int y = l.bbox.center().y();
    const int tailX = l.bbox.right() - 6;
    QVERIFY(qAlpha(longShadow.pixel(tailX, y)) > 200);
    QVERIFY(qAlpha(faded.pixel(tailX, y)) < 80);
    QVERIFY(qAlpha(faded.pixel(l.bbox.left() + 5, y)) > 120);
}

// A long shadow is a fixed light: rotating or scaling the glyph, the block or the clip leaves its
// canvas direction and length alone.
void SkiaTest::longShadowHoldsCanvasDirection()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    constexpr double kLength = 60.0;
    const QString text = QStringLiteral("I");
    const QRectF layout(0, 0, 600, 300);
    const auto styleWith = [&](const std::function<void(TextAnimatorProps &)> &props, bool perChar) {
        TextStyle style;
        style.fontFamily = QStringLiteral("Inter");
        style.fontWeight = 800;
        style.pixelSize = 100;
        TextShadingLayer shadow = solidFillLayer(QColor(255, 0, 0), QStringLiteral("long"));
        shadow.kind = TextLayerKind::Extrude;
        shadow.extrudeLong = true;
        shadow.extrudeAngle = 0.0;
        shadow.width = kLength;
        style.layers = {shadow};
        if (props) {
            TextAnimator animator;
            if (perChar) {
                TextRangeSelector sel;
                sel.driver = TextSelectorDriver::Stagger;
                sel.domain = TextSelectorDomain::Chars;
                sel.staggerUs = 0;
                sel.durationUs = secondsToUs(2.0);
                sel.ease.kind = TextEaseKind::Linear;
                animator.selectors = {sel};
            }
            props(animator.props);
            style.animation.in.animators = {animator};
            style.animation.in.durationUs = secondsToUs(2.0);
        }
        return style;
    };
    const auto boxOf = [&](const TextStyle &style) {
        const Ink ink = inkOf(skiaTextAt(animatedClip(style, text), text, layout, 1.0, 0));
        return ink.bbox;
    };
    const QRect rest = boxOf(styleWith({}, false));
    QVERIFY(rest.width() > kLength && rest.height() > 50);

    const QRect turned = boxOf(styleWith([](TextAnimatorProps &p) { p.rotation = 90.0; }, true));
    QVERIFY2(turned.width() > rest.height() + kLength - 8 && turned.height() < rest.height() * 0.5,
             qPrintable(QStringLiteral("%1x%2").arg(turned.width()).arg(turned.height())));

    const QRect doubled = boxOf(styleWith([](TextAnimatorProps &p) { p.scaleX = 200.0; p.scaleY = 200.0; }, true));
    QVERIFY2(doubled.width() < rest.width() + kLength * 0.5 && doubled.width() > rest.width(),
             qPrintable(QStringLiteral("%1 vs %2").arg(doubled.width()).arg(rest.width())));

    const QRect blockTurned = boxOf(styleWith([](TextAnimatorProps &p) { p.rotation = 90.0; }, false));
    QVERIFY2(blockTurned.height() > rest.height() + kLength - 8 && blockTurned.width() < rest.width() * 1.5,
             qPrintable(QStringLiteral("%1x%2").arg(blockTurned.width()).arg(blockTurned.height())));

    const QRect blockHalved = boxOf(styleWith([](TextAnimatorProps &p) { p.scaleX = 50.0; p.scaleY = 50.0; }, false));
    QVERIFY2(blockHalved.width() > rest.width() + kLength * 0.9,
             qPrintable(QStringLiteral("%1 vs %2").arg(blockHalved.width()).arg(rest.width())));

    const TextStyle plain = styleWith({}, false);
    skia::TextPaintRequest request;
    request.style = plain;
    request.set = text::fragmentsFor(text, plain, layout.width(), layout.height(), 1.0, text::WordSplit::Characters);
    QVERIFY(request.set);
    const ResolvedTextAnimation anim = resolveTextAnimation(plain.animation);
    const textanim::EvalContext ctx = text::evalContextFor(plain, layout, 1.0, 0, secondsToUs(2.0), 0, -1, {});
    request.frame = text::evaluateTextFrame(plain, anim.set, anim.resolved, *request.set, ctx, -1, &request.envelope);
    request.layoutRect = layout;
    request.clipRotationDeg = 90.0;
    const skia::TextPainterResult clipTurned = skia::makeTextPainter(request);
    QVERIFY(clipTurned.painter);
    const QRect turnedByClip = inkOf(skia::SkiaRuntime::rasterize(*clipTurned.painter)).bbox;
    QVERIFY2(turnedByClip.height() > rest.height() + kLength - 8 && turnedByClip.width() < rest.width() * 1.5,
             qPrintable(QStringLiteral("%1x%2").arg(turnedByClip.width()).arg(turnedByClip.height())));
}

// The glow animator prop scales Glow layers.
void SkiaTest::glowAnimatorScalesGlowLayers()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 80;
    style.layers = {glowLayer(QColor(0, 200, 255), 20.0, 1.0), solidFillLayer(Qt::white)};
    TextAnimator off;
    off.props.glow = 0.0;
    off.props.hasGlow = true;
    TextStyle dimmed = style;
    dimmed.animation.in.animators = {off};
    dimmed.animation.in.durationUs = 1000000;

    const QRectF layout(0, 0, 600, 200);
    const QString text = QStringLiteral("GLOW");
    const Ink lit = inkOf(skiaTextAt(animatedClip(style, text), text, layout, 1.0, 500000));
    const Ink out = inkOf(skiaTextAt(animatedClip(dimmed, text), text, layout, 1.0, 500000));
    QVERIFY2(lit.count > out.count + 500, qPrintable(QStringLiteral("%1 vs %2").arg(lit.count).arg(out.count)));

}

// Every SkSL effect compiles, and a shine layer renders as ink over its base.
void SkiaTest::skslEffectsCompileAndRender()
{
    for (const TextEffectSpec &spec : textShaderEffectSpecs())
        QVERIFY2(skia::textEffectCompileError(spec.id).isEmpty(),
                 qPrintable(spec.id + QLatin1String(": ") + skia::textEffectCompileError(spec.id)));
    QVERIFY(!skia::textEffectCompileError(QStringLiteral("nope")).isEmpty());

    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 72;
    const QString text = QStringLiteral("SHINE");
    const QRectF layout(0, 0, 400, 140);
    const Ink plain = inkOf(skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr));
    for (const TextEffectSpec &spec : textShaderEffectSpecs()) {
        TextStyle fx = style;
        TextShadingLayer *fill = firstTextLayerOfKind(fx.layers, TextLayerKind::Fill, false);
        fill->paint.kind = TextPaintKind::Effect;
        fill->paint.effect.id = spec.id;
        const Ink ink = inkOf(skiaText(textClip(fx, text), text, layout, 1.0, -1, nullptr));
        QVERIFY2(ink.count > plain.count * 0.5, qPrintable(spec.id + QLatin1String(": ") + describe(plain, ink)));
    }
    // An animated effect is time-driven, so the painter opts out of the cache.
    TextStyle animated = style;
    TextShadingLayer *fill = firstTextLayerOfKind(animated.layers, TextLayerKind::Fill, false);
    fill->paint.kind = TextPaintKind::Effect;
    fill->paint.effect.id = QStringLiteral("shine");
    QCOMPARE(skia::makeTextPainter(textClip(animated, text), text, layout, 1.0).painter->cacheKey(), quint64(0));
}

void SkiaTest::shadingBlendersMatchFormulas_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<QColor>("expected");
    QTest::newRow("difference") << int(BlendMode::Difference) << QColor(100, 50, 170);
    QTest::newRow("linearBurn") << int(BlendMode::LinearBurn) << QColor(45, 0, 15);
    QTest::newRow("hardMix") << int(BlendMode::HardMix) << QColor(255, 0, 255);
    QTest::newRow("subtract") << int(BlendMode::Subtract) << QColor(0, 50, 170);
    QTest::newRow("divide") << int(BlendMode::Divide) << QColor(128, 255, 255);
}

// The modes Skia has no SkBlendMode for are SkSL blenders, which fall back to source-over if they
// fail to compile; a source-over result would read as the top colour here.
void SkiaTest::shadingBlendersMatchFormulas()
{
    QFETCH(int, mode);
    QFETCH(QColor, expected);
    SkBitmap bitmap;
    bitmap.allocPixels(SkImageInfo::Make(4, 4, kRGBA_8888_SkColorType, kPremul_SkAlphaType));
    SkCanvas canvas(bitmap);
    canvas.clear(SkColorSetRGB(100, 150, 220));
    SkPaint paint;
    paint.setColor(SkColorSetRGB(200, 100, 50));
    paint.setBlender(skia::toSkBlender(BlendMode(mode)));
    canvas.drawPaint(paint);
    const SkColor got = bitmap.getColor(1, 1);
    QVERIFY2(qAbs(int(SkColorGetR(got)) - expected.red()) <= 2 && qAbs(int(SkColorGetG(got)) - expected.green()) <= 2
                 && qAbs(int(SkColorGetB(got)) - expected.blue()) <= 2,
             qPrintable(QStringLiteral("got %1,%2,%3").arg(SkColorGetR(got)).arg(SkColorGetG(got)).arg(SkColorGetB(got))));
}

// Every look renders something, and Neon glows outside the glyphs.
void SkiaTest::textLookRenders()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.pixelSize = 64;
    const QString text = QStringLiteral("Look");
    const QRectF layout(0, 0, 400, 140);
    const Ink plain = inkOf(skiaText(textClip(style, text), text, layout, 1.0, -1, nullptr));
    for (const TextLook &look : textLooks()) {
        TextStyle styled = style;
        QVERIFY(applyTextLook(styled, look.id, {}));
        const Ink ink = inkOf(skiaText(textClip(styled, text), text, layout, 1.0, -1, nullptr));
        QVERIFY2(ink.count > 100, qPrintable(look.id));
        if (look.id == QLatin1String("neon"))
            QVERIFY2(ink.bbox.width() > plain.bbox.width() + 20, qPrintable(describe(plain, ink)));
    }
}

// Every built-in style pack rasterises its sample text once the In animation has settled: the
// gradient, effect, extrude and arc layers all produce ink through the shared painter.
void SkiaTest::textPacksRender()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const QRectF layout(0, 0, 900, 300);
    for (const TextPreset &preset : textPresets()) {
        TextStyle style = preset.style;
        style.pixelSize = 48;
        const Clip clip = animatedClip(style, preset.sampleText, secondsToUs(4.0));
        const Ink ink = inkOf(skiaTextAt(clip, preset.sampleText, layout, 1.0, secondsToUs(2.0)));
        QVERIFY2(ink.count > 100, qPrintable(preset.id + QStringLiteral(": %1").arg(ink.count)));
    }
}

// The per-piece motion (bend, anchor, rotate, skew, scale, karaoke active scale) against frames
// rendered before the matrix maths moved into TextPieceMatrices.h. DRIFT_UPDATE_GOLDEN=1 rewrites them.
void SkiaTest::textPieceMotionMatchesGolden()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    struct Scenario
    {
        const char *name;
        TextAnchorGrouping grouping;
        QPointF alignment;
        double bend;
        bool karaoke;
    };
    const Scenario scenarios[] = {
        {"character", TextAnchorGrouping::Character, QPointF(0, 0), 0.0, false},
        {"word", TextAnchorGrouping::Word, QPointF(-1, 1), 0.0, false},
        {"line", TextAnchorGrouping::Line, QPointF(0.5, -0.5), 0.0, false},
        {"all", TextAnchorGrouping::All, QPointF(0, 0), 0.0, false},
        {"bend", TextAnchorGrouping::Character, QPointF(0, 0), 55.0, false},
        {"karaoke", TextAnchorGrouping::Word, QPointF(0, 0), -40.0, true},
    };
    const QRectF layout(0, 0, 520, 150);
    const QString text = QStringLiteral("Drift moves text");
    for (const Scenario &sc : scenarios) {
        TextStyle style;
        style.fontFamily = QStringLiteral("Inter");
        style.fontWeight = 700;
        style.pixelSize = 56;
        style.wordWrap = false;
        style.pathBend = sc.bend;
        setSolidFill(style, QColor(240, 180, 40));
        if (sc.karaoke) {
            style.accent.rule = WordAccentRule::Karaoke;
            WordRoleStyle active;
            active.scale = 1.3;
            style.roles = {WordRoleStyle{}, active};
        }
        skia::TextPaintRequest request;
        request.style = style;
        request.set = text::fragmentsFor(text, style, layout.width(), layout.height(), 1.0, text::WordSplit::Characters);
        QVERIFY(request.set);
        for (int i = 0; i < request.set->frags.size(); ++i) {
            textanim::FragmentProps p;
            p.rotation = 12.0 * ((i % 5) - 2);
            p.scaleX = 0.8 + 0.07 * (i % 4);
            p.scaleY = 1.2 - 0.05 * (i % 3);
            p.skew = 9.0 * ((i % 3) - 1);
            p.dx = 3.0 * (i % 4);
            p.dy = -2.0 * (i % 3);
            p.wordAnchor = (i % 7) == 3;
            request.frame.props.append(p);
        }
        request.frame.isStatic = false;
        request.layoutRect = layout;
        request.anchorGrouping = sc.grouping;
        request.anchorAlignment = sc.alignment;
        request.activeWordIndex = sc.karaoke ? 1 : -1;
        const skia::TextPainterResult painted = skia::makeTextPainter(request);
        QVERIFY2(painted.painter, sc.name);
        const QImage image = skia::SkiaRuntime::rasterize(*painted.painter).convertToFormat(QImage::Format_RGBA8888);
        const QString path = QStringLiteral(DRIFT_TEST_DATA_DIR "/golden/text_motion_%1.png").arg(QLatin1String(sc.name));
        if (qEnvironmentVariableIsSet("DRIFT_UPDATE_GOLDEN")) {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QVERIFY(image.save(path));
            continue;
        }
        const QImage golden = QImage(path).convertToFormat(QImage::Format_RGBA8888);
        QVERIFY2(!golden.isNull(), qPrintable(path));
        QCOMPARE(image.size(), golden.size());
        int off = 0;
        for (int y = 0; y < image.height(); ++y) {
            const uchar *a = image.constScanLine(y);
            const uchar *b = golden.constScanLine(y);
            for (int x = 0; x < image.width() * 4; ++x)
                off += qAbs(int(a[x]) - int(b[x])) > 3;
        }
        // Glyph anti-aliasing differs by font scaler and CPU (CoreText/NEON vs FreeType/x86), so
        // allow 1% of bytes; a wrong piece matrix moves whole glyphs and blows far past that.
        const int budget = image.width() * image.height() * 4 / 100;
        QVERIFY2(off <= budget, qPrintable(QStringLiteral("%1: %2 differing bytes (budget %3)")
                                               .arg(QLatin1String(sc.name)).arg(off).arg(budget)));
    }
}

namespace {

std::shared_ptr<const text::FragmentSet> meshSet(const QString &str, int weight, double px)
{
    TextStyle style;
    style.fontFamily = QStringLiteral("Inter");
    style.fontWeight = weight;
    style.pixelSize = px;
    style.wordWrap = false;
    return text::fragmentsFor(str, style, 4000, 1000, 1.0, text::WordSplit::Characters);
}

struct MeshTri
{
    std::array<QVector3D, 3> p;
    std::array<QVector3D, 3> n;
};

QList<MeshTri> meshTriangles(const text::TextMeshResult &mesh, int piece, int material = -1)
{
    QList<MeshTri> out;
    const ModelRig &rig = *mesh.asset->rig;
    for (const ModelPrimitive &prim : rig.primitives) {
        if (material >= 0 && prim.material != material)
            continue;
        for (int i = 0; i < prim.indexCount; i += 3) {
            // The primitives hold every piece; a vertex names its own in joints[0].
            if (int(rig.vertices[rig.indices[prim.firstIndex + i] * kRigVertStride + 8]) != piece)
                continue;
            MeshTri t;
            for (int k = 0; k < 3; ++k) {
                const float *v = rig.vertices.constData() + rig.indices[prim.firstIndex + i + k] * kRigVertStride;
                t.p[k] = QVector3D(v[0], v[1], v[2]);
                t.n[k] = QVector3D(v[3], v[4], v[5]);
            }
            out.append(t);
        }
    }
    return out;
}

// Closed: every undirected edge belongs to two triangles, vertices compared by position because a
// crease splits one into several. Outward: a triangle's winding agrees with its vertex normals.
QString meshProblems(const text::TextMeshResult &mesh, int piece)
{
    QHash<QByteArray, int> edges;
    const auto key = [](const QVector3D &a) {
        return QByteArray::number(qRound64(a.x() * 1000.0)) + ',' + QByteArray::number(qRound64(a.y() * 1000.0)) + ','
               + QByteArray::number(qRound64(a.z() * 1000.0));
    };
    int flipped = 0;
    for (const MeshTri &t : meshTriangles(mesh, piece)) {
        for (int k = 0; k < 3; ++k) {
            QByteArray a = key(t.p[k]), b = key(t.p[(k + 1) % 3]);
            if (a == b)
                continue;
            if (a > b)
                std::swap(a, b);
            ++edges[a + '|' + b];
        }
        const QVector3D geo = QVector3D::crossProduct(t.p[1] - t.p[0], t.p[2] - t.p[0]);
        if (geo.length() > 1e-2f && QVector3D::dotProduct(geo.normalized(), t.n[0] + t.n[1] + t.n[2]) <= 0.f)
            ++flipped;
    }
    int open = 0;
    for (auto it = edges.cbegin(); it != edges.cend(); ++it)
        open += it.value() != 2;
    return open || flipped ? QStringLiteral("piece %1: %2 of %3 edges not shared twice, %4 triangles face inward")
                                 .arg(piece).arg(open).arg(edges.size()).arg(flipped)
                           : QString();
}

int frontComponents(const text::TextMeshResult &mesh, int piece, const QPointF &probe, bool *probeCovered)
{
    QList<int> parent;
    QHash<QPair<qint64, qint64>, int> at;
    const auto find = [&](int i) {
        while (parent[i] != i)
            i = parent[i] = parent[parent[i]];
        return i;
    };
    *probeCovered = false;
    for (const MeshTri &t : meshTriangles(mesh, piece, text::kTextMeshFront)) {
        if (t.p[0].z() != 0.f || t.p[1].z() != 0.f || t.p[2].z() != 0.f)
            continue;
        int first = -1;
        for (const QVector3D &p : t.p) {
            const QPair<qint64, qint64> k(qRound64(p.x() * 100.0), qRound64(p.y() * 100.0));
            if (!at.contains(k)) {
                at.insert(k, int(parent.size()));
                parent.append(int(parent.size()));
            }
            const int id = at.value(k);
            if (first < 0)
                first = id;
            else
                parent[find(id)] = find(first);
        }
        const auto side = [&](int a, int b) {
            return (t.p[b].x() - t.p[a].x()) * (probe.y() - t.p[a].y()) - (t.p[b].y() - t.p[a].y()) * (probe.x() - t.p[a].x());
        };
        const float s0 = side(0, 1), s1 = side(1, 2), s2 = side(2, 0);
        *probeCovered = *probeCovered || (s0 >= 0 && s1 >= 0 && s2 >= 0) || (s0 <= 0 && s1 <= 0 && s2 <= 0);
    }
    QSet<int> roots;
    for (int i = 0; i < parent.size(); ++i)
        roots.insert(find(i));
    return int(roots.size());
}

text::TextSolidParams meshParams(double depth, double bevel, int segments = 1,
                                 text::BevelProfile profile = text::BevelProfile::Chamfer)
{
    text::TextSolidParams p;
    p.depth = depth;
    p.bevelSize = bevel;
    p.bevelSegments = segments;
    p.bevelProfile = profile;
    p.front = Qt::white;
    p.side = Qt::gray;
    p.bevel = Qt::lightGray;
    return p;
}

} // namespace

// "O" is one outline with a hole, "i" two outlines; each is a closed, outward-facing solid.
void SkiaTest::textMeshCountsAndTopology()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    text::clearTextMeshCache();
    for (const text::BevelProfile profile : {text::BevelProfile::Chamfer, text::BevelProfile::Round}) {
        for (const double bevel : {0.0, 4.0}) {
            const auto set = meshSet(QStringLiteral("Oi"), 600, 120.0);
            QVERIFY(set && set->frags.size() == 2);
            QString reason;
            const auto mesh = text::buildTextMesh(*set, meshParams(30.0, bevel, 4, profile), &reason);
            QVERIFY2(mesh, qPrintable(reason));
            QCOMPARE(mesh->pieceCount, 2);
            QCOMPARE(mesh->bevelFallbacks, 0);
            QCOMPARE(int(mesh->asset->rig->nodes.size()), 2);
            QCOMPARE(mesh->asset->vertexCount(), mesh->asset->rig->vertexCount());
            QCOMPARE(mesh->asset->materials.size(), 3);
            QVERIFY(mesh->triangleCount > 100);
            for (int piece = 0; piece < 2; ++piece)
                QVERIFY2(meshProblems(*mesh, piece).isEmpty(), qPrintable(meshProblems(*mesh, piece)));

            // One primitive per material, each rig vertex weighted wholly onto its piece's palette row.
            const ModelRig &rig = *mesh->asset->rig;
            QCOMPARE(int(rig.primitives.size()), bevel > 0.0 ? 3 : 2);
            QCOMPARE(mesh->asset->primitives.size(), rig.primitives.size());
            for (int v = 0; v < rig.vertexCount(); ++v) {
                const float *vert = rig.vertices.constData() + v * kRigVertStride;
                QVERIFY(int(vert[8]) == 0 || int(vert[8]) == 1);
                QCOMPARE(vert[12], 1.f);
            }

            // The front face is at z = 0, facing +z; the back is at -depth, facing away.
            for (const MeshTri &t : meshTriangles(*mesh, 0, text::kTextMeshFront)) {
                const bool front = t.p[0].z() == 0.f;
                QVERIFY(front || qFuzzyCompare(t.p[0].z(), -30.f));
                QCOMPARE(t.n[0].z(), front ? 1.f : -1.f);
            }

            bool covered = false;
            const QRectF ink = set->frags.at(0).inkRect;
            QCOMPARE(frontComponents(*mesh, 0, QPointF(ink.center().x(), -ink.center().y()), &covered), 1);
            QVERIFY2(!covered, "the counter of O is filled");
            QCOMPARE(frontComponents(*mesh, 1, QPointF(), &covered), 2);
        }
    }
}

// Glyphs whose source contours overlap are unioned first, so the solid is still closed.
void SkiaTest::textMeshOverlappingGlyphs()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const auto set = meshSet(QStringLiteral("\u00c4\u00d6k&@%gQ"), 800, 100.0);
    QVERIFY(set && set->frags.size() == 8);
    QString reason;
    const auto mesh = text::buildTextMesh(*set, meshParams(25.0, 5.0, 3, text::BevelProfile::Round), &reason);
    QVERIFY2(mesh, qPrintable(reason));
    for (int piece = 0; piece < set->frags.size(); ++piece)
        QVERIFY2(meshProblems(*mesh, piece).isEmpty(), qPrintable(meshProblems(*mesh, piece)));
}

// A bevel wider than the stroke is clamped to what fits instead of folding over itself.
void SkiaTest::textMeshThinBevelStaysValid()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    const auto set = meshSet(QStringLiteral("lIio"), 100, 240.0);
    QVERIFY(set && set->frags.size() == 4);
    for (const text::BevelProfile profile : {text::BevelProfile::Chamfer, text::BevelProfile::Round}) {
        QString reason;
        const auto mesh = text::buildTextMesh(*set, meshParams(80.0, 60.0, 4, profile), &reason);
        QVERIFY2(mesh, qPrintable(reason));
        for (int piece = 0; piece < 4; ++piece) {
            QVERIFY2(meshProblems(*mesh, piece).isEmpty(), qPrintable(meshProblems(*mesh, piece)));
            for (const MeshTri &t : meshTriangles(*mesh, piece, text::kTextMeshFront)) {
                if (t.p[0].z() != 0.f)
                    continue;
                const float area = QVector3D::crossProduct(t.p[1] - t.p[0], t.p[2] - t.p[0]).z();
                QVERIFY2(area >= 0.f, "an inverted cap triangle");
            }
        }
    }
}

void SkiaTest::textMeshCapAndCache()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    text::clearTextMeshCache();
    text::FragmentSet tooMany;
    tooMany.key = 77;
    for (int i = 0; i <= kMaxModelPaletteRows; ++i)
        tooMany.frags.append(text::StyledWord());
    QString reason;
    QVERIFY(!text::buildTextMesh(tooMany, meshParams(10.0, 1.0), &reason));
    QVERIFY(!reason.isEmpty());
    reason.clear();
    QVERIFY(!text::buildTextMesh(tooMany, meshParams(10.0, 1.0), &reason));
    QVERIFY2(!reason.isEmpty(), "a cached refusal keeps its reason");

    const auto set = meshSet(QStringLiteral("Drift"), 600, 80.0);
    QVERIFY(set);
    const auto a = text::buildTextMesh(*set, meshParams(10.0, 1.0));
    QVERIFY(a);
    QCOMPARE(text::buildTextMesh(*set, meshParams(10.0, 1.0)).get(), a.get());
    QVERIFY(text::buildTextMesh(*set, meshParams(12.0, 1.0)).get() != a.get());
    QVERIFY(text::buildTextMesh(*set, meshParams(10.0, 2.0)).get() != a.get());
    const auto other = meshSet(QStringLiteral("Drifts"), 600, 80.0);
    QVERIFY(text::buildTextMesh(*other, meshParams(10.0, 1.0)).get() != a.get());
}

namespace {

QRect colourBounds(const QImage &img, const std::function<bool(QRgb)> &match, int *count = nullptr)
{
    int minX = img.width(), minY = img.height(), maxX = -1, maxY = -1, n = 0;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x) {
            if (!match(img.pixel(x, y)))
                continue;
            minX = qMin(minX, x);
            maxX = qMax(maxX, x);
            minY = qMin(minY, y);
            maxY = qMax(maxY, y);
            ++n;
        }
    if (count)
        *count = n;
    return maxX < 0 ? QRect() : QRect(QPoint(minX, minY), QPoint(maxX, maxY));
}

bool isRed(QRgb p) { return qRed(p) > 40 && qGreen(p) < 40 && qBlue(p) < 40; }
bool isGreen(QRgb p) { return qGreen(p) > 60 && qRed(p) < 40 && qBlue(p) < 40; }

// A red text clip over the whole canvas; `solid` extrudes it with a green side.
Clip solidTextClip(const QString &id, const QString &text, int pixelSize, bool solid, const QRectF &rect)
{
    Clip clip;
    clip.id = id;
    clip.type = ClipType::Text;
    clip.textContent = text;
    clip.textStyle.pixelSize = pixelSize;
    clip.textStyle.fontFamily = QStringLiteral("Inter");
    clip.textStyle.fontWeight = 900;
    clip.textStyle.wordWrap = false;
    setSolidFill(clip.textStyle, QColor(255, 0, 0));
    clip.textStyle.solid3d.enabled = solid;
    clip.textStyle.solid3d.sideColor = QColor(0, 255, 0);
    clip.timelineStart = 0;
    clip.timelineDuration = secondsToUs(2.0);
    setTestRect(clip, rect.x(), rect.y(), rect.width(), rect.height());
    return clip;
}

Project projectWith(int w, int h, const QList<Clip> &clipsTopFirst)
{
    Project project;
    project.setResolution(w, h);
    project.tracks().clear();
    for (const Clip &clip : clipsTopFirst) {
        Track track{.id = {}, .type = clip.type == ClipType::Model3d ? TrackType::Shape : TrackType::Text, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
        track.clips.append(clip);
        project.tracks().append(track);
    }
    return project;
}

} // namespace

// The extruded text moves each piece with the painter's own matrices: a point of piece i, taken
// through the palette row, lands where the 2D matrix puts it (y flipped for the model's axes).
void SkiaTest::solidTextRowsMatchPainterMatrices()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    TextStyle style;
    style.pixelSize = 60;
    style.wordWrap = false;
    style.solid3d.enabled = true;
    skia::TextPaintRequest request;
    request.style = style;
    request.set = text::fragmentsFor(QStringLiteral("Drift"), style, 600, 200, 1.0, text::WordSplit::Characters);
    QVERIFY(request.set && request.set->frags.size() == 5);
    for (int i = 0; i < request.set->frags.size(); ++i) {
        textanim::FragmentProps p;
        p.rotation = 12.0 * (i - 2);
        p.scaleX = 0.8 + 0.1 * i;
        p.scaleY = 1.2 - 0.05 * i;
        p.skew = 7.0 * (i - 1);
        p.dx = 3.0 * i;
        p.dy = -2.0 * i;
        p.hidden = i == 3;
        request.frame.props.append(p);
    }
    request.layoutRect = QRectF(0, 0, 600, 200);
    request.renderScale = 1.0;

    skia::PieceMotion motion;
    motion.props = &request.frame.props;
    motion.ink = request.set->ink;
    const auto &frags = request.set->frags;
    std::vector<SkMatrix> expected(size_t(frags.size()));
    skia::computePieceMatrices(
        int(frags.size()),
        [&](int i) {
            const text::StyledWord &w = frags.at(i);
            return skia::PieceBox{w.cellRect, w.baselineY, w.line, w.index, w.role, w.colour};
        },
        motion, expected.data());

    std::vector<QMatrix4x4> rows(size_t(frags.size()));
    skia::textPieceRows(request, rows.data());
    for (int i = 0; i < frags.size(); ++i) {
        const QVector3D probe(37.f, -11.f, 5.f); // block (37, 11), 5 toward the viewer
        const QVector3D got = rows[size_t(i)].map(probe);
        if (i == 3) {
            QCOMPARE(got, QVector3D());
            continue;
        }
        const SkPoint at = expected[size_t(i)].mapPoint(SkPoint::Make(37.f, 11.f));
        QVERIFY2(qAbs(got.x() - at.x()) < 1e-3f && qAbs(got.y() + at.y()) < 1e-3f, qPrintable(QString::number(i)));
        QCOMPARE(got.z(), 5.f);
    }
}

// Only motion changes between frames: the mesh and its GPU name stay, and the pose's storage is
// reused once the GPU thread has let go of it.
void SkiaTest::solidTextReusesMeshAndPose()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    text::clearTextMeshCache();
    TextStyle style;
    style.pixelSize = 60;
    style.wordWrap = false;
    style.solid3d.enabled = true;
    skia::TextPaintRequest request;
    request.style = style;
    request.set = text::fragmentsFor(QStringLiteral("Drift"), style, 600, 200, 1.0, text::WordSplit::Characters);
    QVERIFY(request.set);
    request.layoutRect = QRectF(0, 0, 600, 200);
    QString reason;
    const ClipPose3d pose;
    auto first = text::makeSolidTextRequest(request, request.layoutRect, 0.0, 1.0, pose, QSizeF(600, 200), &reason);
    QVERIFY2(first, qPrintable(reason));
    QCOMPARE(first->placement, model3d::ModelPlacement::TextBlock);
    QVERIFY(!first->assetKey.isEmpty());
    QCOMPARE(int(first->pose->palette.size()), int(first->asset->rig->paletteSize));

    for (int i = 0; i < request.set->frags.size(); ++i) {
        textanim::FragmentProps p;
        p.dy = -4.0 * i;
        p.rotation = 5.0 * i;
        request.frame.props.append(p);
    }
    const void *firstPose = first->pose.get();
    auto held = first;
    auto moved = text::makeSolidTextRequest(request, request.layoutRect, 0.0, 1.0, pose, QSizeF(600, 200), &reason);
    QVERIFY(moved);
    QCOMPARE(moved->asset.get(), first->asset.get());
    QCOMPARE(moved->assetKey, first->assetKey);
    QVERIFY2(moved->pose.get() != firstPose, "a pose still held by the GPU thread was overwritten");
    QVERIFY(moved->pose->palette.at(2) != first->pose->palette.at(2));

    first.reset();
    moved.reset();
    held.reset();
    const void *oldest = nullptr;
    {
        auto a = text::makeSolidTextRequest(request, request.layoutRect, 0.0, 1.0, pose, QSizeF(600, 200), &reason);
        oldest = a->pose.get();
    }
    auto b = text::makeSolidTextRequest(request, request.layoutRect, 0.0, 1.0, pose, QSizeF(600, 200), &reason);
    QCOMPARE(b->pose.get(), oldest);

    // A different solid is a different mesh.
    request.style.solid3d.depth = 0.5;
    auto deeper = text::makeSolidTextRequest(request, request.layoutRect, 0.0, 1.0, pose, QSizeF(600, 200), &reason);
    QVERIFY(deeper && deeper->asset.get() != b->asset.get() && deeper->assetKey != b->assetKey);
}

void SkiaTest::solidTextStyleHashSeesSolid()
{
    TextStyle a;
    TextStyle b = a;
    QCOMPARE(text::styleHash(a), text::styleHash(b));
    b.solid3d.enabled = true;
    QVERIFY(text::styleHash(a) != text::styleHash(b));
    a = b;
    b.solid3d.bevelColor = Qt::black;
    QVERIFY(text::styleHash(a) != text::styleHash(b));
    a = b;
    b.solid3d.lightYaw += 1.0;
    QVERIFY(text::styleHash(a) != text::styleHash(b));
}

// The depth a light sees of extruded text: the ring of an O and not its hole, and no hidden piece.
void SkiaTest::solidTextDrawsDepth()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    TextStyle style;
    style.pixelSize = 120;
    style.wordWrap = false;
    style.solid3d.enabled = true;
    skia::TextPaintRequest paint;
    paint.style = style;
    paint.set = text::fragmentsFor(QStringLiteral("OO"), style, 300, 200, 1.0, text::WordSplit::Characters);
    QVERIFY(paint.set && paint.set->frags.size() == 2);
    paint.layoutRect = QRectF(0, 0, 300, 200);

    const QSize size(300, 200);
    QMatrix4x4 light; // along +z, one world px to a texel
    light.translate(-1.f, -1.f);
    light.scale(2.f / 300.f, 2.f / 200.f, 1.f / 500.f);
    const QRectF second = paint.set->frags.at(1).cellRect;
    for (const bool hidden : {false, true}) {
        paint.frame.props = {textanim::FragmentProps{}, textanim::FragmentProps{}};
        paint.frame.props[1].hidden = hidden;
        QString reason;
        const auto request =
            text::makeSolidTextRequest(paint, paint.layoutRect, 0.0, 1.0, ClipPose3d{}, QSizeF(size), &reason);
        QVERIFY2(request, qPrintable(reason));
        std::vector<float> depth(size_t(size.width() * size.height()), 1.f);
        gl::GlRuntime &rt = gl::runtime();
        rt.exec([&] {
            QOpenGLExtraFunctions *f = rt.functions();
            gl::ProceduralTargetSpec spec;
            spec.width = size.width();
            spec.height = size.height();
            spec.color = false;
            spec.depthCompare = true;
            gl::ProceduralTargetGpu *map = gl::acquireProceduralTarget(rt, f, spec);
            QVERIFY(map);
            f->glBindFramebuffer(GL_FRAMEBUFFER, map->fbo);
            f->glDepthMask(GL_TRUE);
            f->glClear(GL_DEPTH_BUFFER_BIT);
            QVERIFY(gl::drawModelDepth(rt, f, *request, size, QMatrix4x4(), map->fbo,
                                       std::array{gl::ShadowTile{.view = {.view = light, .proj = {}, .eye = {}}, .rect = QRect(QPoint(), size)}}));
            f->glBindFramebuffer(GL_FRAMEBUFFER, map->fbo);
            f->glReadPixels(0, 0, size.width(), size.height(), GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
            QOpenGLFramebufferObject::bindDefault();
            gl::releaseProceduralTarget(map);
        });
        QRect hits;
        QRect hitsInSecond;
        for (int y = 0; y < size.height(); ++y) {
            for (int x = 0; x < size.width(); ++x) {
                if (depth[size_t(y * size.width() + x)] >= 1.f)
                    continue;
                hits |= QRect(x, y, 1, 1);
                if (x > second.left() + 1)
                    hitsInSecond |= QRect(x, y, 1, 1);
            }
        }
        QCOMPARE(hitsInSecond.isEmpty(), hidden);
        const auto isHit = [&](const QPoint &p) { return depth[size_t(p.y() * size.width() + p.x())] < 1.f; };
        QRect first; // the O that is always there
        for (int y = 0; y < size.height(); ++y)
            for (int x = 0; x <= int(second.left()); ++x)
                if (isHit({x, y}))
                    first |= QRect(x, y, 1, 1);
        QVERIFY(first.width() > 40 && first.height() > 40);
        QVERIFY(!isHit(first.center()));
        QVERIFY(isHit({first.left() + 4, first.center().y()}) && isHit({first.right() - 4, first.center().y()}));

        // What a map is fitted to holds everything drawn.
        std::array<float, 6> bounds;
        QVERIFY(model3d::modelDrawBounds(*request, &bounds));
        const QMatrix4x4 world = model3d::modelDrawWorld(*request, QSizeF(size));
        const QRectF box = QRectF(world.map(QVector3D(bounds[0], bounds[1], bounds[2])).toPointF(),
                                  world.map(QVector3D(bounds[3], bounds[4], bounds[5])).toPointF())
                               .normalized();
        QVERIFY(box.adjusted(-1, -1, 1, 1).contains(QRectF(hits)));
    }
}

// Untilted, extruded text covers the pixels the flat painter does.
void SkiaTest::solidTextMatchesFlatBounds()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    const QRectF rect(0, 20, 400, 120);
    QRect bounds[2];
    int counts[2] = {};
    for (const bool solid : {false, true}) {
        Project project = projectWith(400, 160, {solidTextClip(QStringLiteral("t"), QStringLiteral("HIM"), 90, solid, rect)});
        FrameCompositor compositor;
        compositor.setProject(&project);
        const QImage frame = compositor.compositeAt(0).convertToFormat(QImage::Format_RGBA8888);
        bounds[solid] = colourBounds(frame, isRed, &counts[solid]);
        QVERIFY2(counts[solid] > 500, qPrintable(QStringLiteral("solid %1: %2 red px").arg(solid).arg(counts[solid])));
    }
    QVERIFY2(qAbs(bounds[0].left() - bounds[1].left()) <= 4 && qAbs(bounds[0].right() - bounds[1].right()) <= 4
                 && qAbs(bounds[0].top() - bounds[1].top()) <= 4 && qAbs(bounds[0].bottom() - bounds[1].bottom()) <= 4,
             qPrintable(QStringLiteral("flat %1,%2 %3x%4 solid %5,%6 %7x%8")
                            .arg(bounds[0].x()).arg(bounds[0].y()).arg(bounds[0].width()).arg(bounds[0].height())
                            .arg(bounds[1].x()).arg(bounds[1].y()).arg(bounds[1].width()).arg(bounds[1].height())));
    QVERIFY(FrameCompositor::solid3dFallbackReason(QStringLiteral("t")).isEmpty());
}

// Turned, the extrusion's walls show in their own colour.
void SkiaTest::solidTextTiltShowsSide()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    const QRectF rect(0, 20, 400, 120);
    int sideCounts[2] = {};
    for (const bool tilted : {false, true}) {
        Clip clip = solidTextClip(QStringLiteral("t"), QStringLiteral("HIM"), 90, true, rect);
        clip.textStyle.solid3d.depth = 0.6;
        if (tilted) {
            clip.layer3d = true;
            clip.rotationY.setKeyframe(0, -40.0);
        }
        Project project = projectWith(400, 160, {clip});
        FrameCompositor compositor;
        compositor.setProject(&project);
        const QImage frame = compositor.compositeAt(0).convertToFormat(QImage::Format_RGBA8888);
        colourBounds(frame, isGreen, &sideCounts[tilted]);
    }
    // Off the eye's axis, perspective shows some wall even face-on; turning the text shows far more.
    QVERIFY2(sideCounts[1] > 300 && sideCounts[1] > 2 * sideCounts[0],
             qPrintable(QStringLiteral("side px: flat %1, tilted %2").arg(sideCounts[0]).arg(sideCounts[1])));
}

// The text takes part in the depth test like a model clip: behind a cube it is hidden by it, in
// front of it it covers it, whatever order the layers are drawn in.
void SkiaTest::solidTextDepthOccludesAgainstModel()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    if (!GpuCompositor::isAvailable())
        QSKIP("GL unavailable");
    Clip cube;
    cube.id = QStringLiteral("cube");
    cube.type = ClipType::Model3d;
    cube.path = QStringLiteral(DRIFT_TEST_DATA_DIR "/cube.glb");
    cube.model3d.path = cube.path;
    cube.layer3d = true;
    cube.depthOcclude = true;
    cube.timelineDuration = secondsToUs(2.0);
    cube.srcOut = cube.timelineDuration;
    setTestRect(cube, 110.0, 40.0, 60.0, 60.0);

    int redInside[2] = {};
    int index = 0;
    for (const double z : {-60.0, 150.0}) {
        Clip text = solidTextClip(QStringLiteral("t"), QStringLiteral("WWW"), 120, true, QRectF(0, 20, 280, 100));
        text.layer3d = true;
        text.depthOcclude = true;
        text.positionZ.setKeyframe(0, z);
        // The text is the top track, drawn after the cube whichever side of it it is on.
        Project project = projectWith(280, 140, {text, cube});
        FrameCompositor compositor;
        compositor.setProject(&project);
        const QImage frame = compositor.compositeAt(0).convertToFormat(QImage::Format_RGBA8888);
        const QImage inside = frame.copy(QRect(125, 55, 30, 30));
        colourBounds(inside, isRed, &redInside[index++]);
    }
    QVERIFY2(redInside[0] > 200 && redInside[1] < redInside[0] / 8,
             qPrintable(QStringLiteral("red over the cube: in front %1, behind %2").arg(redInside[0]).arg(redInside[1])));
}

// Colour glyphs have no outline to extrude, so a block of nothing else is painted flat, and says why.
void SkiaTest::solidTextEmojiFallsBackToFlat()
{
    reloadFontCatalog({QString::fromUtf8(DRIFT_TEST_FONTS_DIR)});
    SKIP_WITHOUT_FONTS();
    reloadEmojiCatalog({QString::fromUtf8(DRIFT_TEST_EMOJI_FONT_DIR)});
    const QString emoji = QString::fromUtf8("\xF0\x9F\x98\x80");
    Clip clip = solidTextClip(QStringLiteral("e"), emoji, 90, true, QRectF(0, 0, 200, 120));
    const text::TextLayoutResult laid =
        text::layoutStyledText(emoji, clip.textStyle, 1.0, 200.0, 120.0, text::WordSplit::Whole);
    if (laid.words.isEmpty() || !laid.words.first().colour)
        QSKIP("No colour emoji font");

    Project project = projectWith(200, 120, {clip});
    FrameCompositor compositor;
    compositor.setProject(&project);
    GpuScene scene;
    QVERIFY(compositor.buildSceneAt(0, FrameCompositor::RenderOptions{}, &scene));
    QCOMPARE(scene.items.size(), 1);
    QVERIFY(!scene.items.first().layer.model3d);
    QVERIFY(scene.items.first().layer.vector);
    QVERIFY(!FrameCompositor::solid3dFallbackReason(QStringLiteral("e")).isEmpty());

    // The same clip with words in it is solid again, and the reason is gone.
    project.tracks()[0].clips[0].textContent = QStringLiteral("Hi");
    QVERIFY(compositor.buildSceneAt(0, FrameCompositor::RenderOptions{}, &scene));
    QVERIFY(scene.items.first().layer.model3d);
    QVERIFY(FrameCompositor::solid3dFallbackReason(QStringLiteral("e")).isEmpty());
}

QTEST_MAIN(SkiaTest)
#include "tst_skia.moc"
