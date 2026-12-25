#include "engine/render2d/skia/SkiaShading.h"

#include "engine/render2d/skia/SkiaPath.h"
#include "engine/render2d/text/SkiaTextEffects.h"

#include <QtMath>

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "include/core/SkCanvas.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkImageFilter.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkString.h"
#include "include/core/SkShader.h"
#include "include/effects/SkDashPathEffect.h"
#include "include/effects/SkGradient.h"
#include "include/pathops/SkPathOps.h"
#include "include/effects/SkDiscretePathEffect.h"
#include "include/effects/SkImageFilters.h"
#include "include/effects/SkRuntimeEffect.h"
#include "include/effects/SkTrimPathEffect.h"

namespace drift::skia {

namespace {

constexpr const char *kBlenderPreamble = R"(
half lum(half3 c) { return dot(c, half3(0.3, 0.59, 0.11)); }
half sat(half3 c) { return max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b)); }
half3 clipColor(half3 c) {
    half l = lum(c);
    half n = min(c.r, min(c.g, c.b));
    half x = max(c.r, max(c.g, c.b));
    if (n < 0.0) c = l + (c - l) * l / max(l - n, 0.0001);
    if (x > 1.0) c = l + (c - l) * (1.0 - l) / max(x - l, 0.0001);
    return c;
}
half3 setLum(half3 c, half l) { return clipColor(c + (l - lum(c))); }
half3 setSat(half3 c, half s) {
    half mn = min(c.r, min(c.g, c.b));
    half mx = max(c.r, max(c.g, c.b));
    if (mx <= mn) return half3(0.0);
    return (c - mn) * s / (mx - mn);
}
half3 colorBurn(half3 b, half3 s) {
    half3 r = 1.0 - min(half3(1.0), (1.0 - b) / max(s, half3(0.0001)));
    r = mix(r, half3(0.0), step(s, half3(0.0)));
    return mix(r, half3(1.0), step(half3(1.0), b));
}
half3 colorDodge(half3 b, half3 s) {
    half3 r = min(half3(1.0), b / max(1.0 - s, half3(0.0001)));
    r = mix(r, half3(1.0), step(half3(1.0), s));
    return mix(r, half3(0.0), step(b, half3(0.0)));
}
)";

constexpr const char *kBlenderMain = R"(
half4 main(half4 src, half4 dst) {
    half sa = src.a;
    half da = dst.a;
    half3 s = sa > 0.0 ? src.rgb / sa : half3(0.0);
    half3 b = da > 0.0 ? dst.rgb / da : half3(0.0);
    half3 mixed = clamp(blend(b, s), 0.0, 1.0);
    half3 cr = (1.0 - da) * s + da * mixed;
    return half4(sa * cr + da * (1.0 - sa) * b, sa + da * (1.0 - sa));
}
)";

sk_sp<SkBlender> makeBlender(const char *blendBody)
{
    const std::string sksl = std::string(kBlenderPreamble) + "half3 blend(half3 b, half3 s) {\n" + blendBody
                             + "\n}\n" + kBlenderMain;
    auto result = SkRuntimeEffect::MakeForBlender(SkString(sksl));
    if (!result.effect)
        return SkBlender::Mode(SkBlendMode::kSrcOver);
    return result.effect->makeBlender(nullptr);
}

} // namespace

sk_sp<SkBlender> toSkBlender(BlendMode mode)
{
    switch (mode) {
    case BlendMode::Normal:
        break;
    case BlendMode::Multiply:
        return SkBlender::Mode(SkBlendMode::kMultiply);
    case BlendMode::Screen:
        return SkBlender::Mode(SkBlendMode::kScreen);
    case BlendMode::Overlay:
        return SkBlender::Mode(SkBlendMode::kOverlay);
    case BlendMode::Add:
        return SkBlender::Mode(SkBlendMode::kPlus);
    case BlendMode::Darken:
        return SkBlender::Mode(SkBlendMode::kDarken);
    case BlendMode::Lighten:
        return SkBlender::Mode(SkBlendMode::kLighten);
    case BlendMode::ColorBurn:
        return SkBlender::Mode(SkBlendMode::kColorBurn);
    case BlendMode::ColorDodge:
        return SkBlender::Mode(SkBlendMode::kColorDodge);
    case BlendMode::SoftLight:
        return SkBlender::Mode(SkBlendMode::kSoftLight);
    case BlendMode::HardLight:
        return SkBlender::Mode(SkBlendMode::kHardLight);
    case BlendMode::Difference:
        return SkBlender::Mode(SkBlendMode::kDifference);
    case BlendMode::Exclusion:
        return SkBlender::Mode(SkBlendMode::kExclusion);
    case BlendMode::Hue:
        return SkBlender::Mode(SkBlendMode::kHue);
    case BlendMode::Saturation:
        return SkBlender::Mode(SkBlendMode::kSaturation);
    case BlendMode::Color:
        return SkBlender::Mode(SkBlendMode::kColor);
    case BlendMode::Luminosity:
        return SkBlender::Mode(SkBlendMode::kLuminosity);
    case BlendMode::LinearBurn: {
        static const sk_sp<SkBlender> blender = makeBlender("return b + s - 1.0;");
        return blender;
    }
    case BlendMode::DarkerColor: {
        static const sk_sp<SkBlender> blender = makeBlender("return lum(s) < lum(b) ? s : b;");
        return blender;
    }
    case BlendMode::LighterColor: {
        static const sk_sp<SkBlender> blender = makeBlender("return lum(s) > lum(b) ? s : b;");
        return blender;
    }
    case BlendMode::VividLight: {
        static const sk_sp<SkBlender> blender = makeBlender(
            "return mix(colorDodge(b, 2.0 * (s - 0.5)), colorBurn(b, 2.0 * s), step(s, half3(0.5)));");
        return blender;
    }
    case BlendMode::LinearLight: {
        static const sk_sp<SkBlender> blender = makeBlender("return b + 2.0 * s - 1.0;");
        return blender;
    }
    case BlendMode::PinLight: {
        static const sk_sp<SkBlender> blender = makeBlender(
            "return mix(max(b, 2.0 * s - 1.0), min(b, 2.0 * s), step(s, half3(0.5)));");
        return blender;
    }
    case BlendMode::HardMix: {
        static const sk_sp<SkBlender> blender = makeBlender("return step(half3(1.0), b + s);");
        return blender;
    }
    case BlendMode::Subtract: {
        static const sk_sp<SkBlender> blender = makeBlender("return b - s;");
        return blender;
    }
    case BlendMode::Divide: {
        static const sk_sp<SkBlender> blender = makeBlender(
            "return mix(b / max(s, half3(0.0001)), step(half3(0.0001), b), step(s, half3(0.0)));");
        return blender;
    }
    }
    return SkBlender::Mode(SkBlendMode::kSrcOver);
}

namespace {

QColor withAlpha(const QColor &c, double factor)
{
    QColor out = c;
    out.setAlphaF(static_cast<float>(qBound(0.0, c.alphaF() * factor, 1.0)));
    return out;
}

} // namespace

void applyShadingPaint(SkPaint &paint, const TextPaint &tp, const QRectF &box, double timeSec, double alpha,
                       double progress, double frameRate)
{
    paint.setShader(nullptr);
    paint.setColorFilter(nullptr);
    switch (tp.kind) {
    case TextPaintKind::Solid:
        paint.setColor(toSkColor(withAlpha(tp.color, alpha)));
        break;
    case TextPaintKind::Gradient:
        paint.setColor(SkColorSetARGB(static_cast<unsigned int>(qRound(alpha * 255.0)), 0u, 0u, 0u));
        paint.setShader(gradientShaderFor(tp.gradient, box, timeSec));
        break;
    case TextPaintKind::Texture:
        paint.setColor(SkColorSetARGB(static_cast<unsigned int>(qRound(alpha * 255.0)), 0u, 0u, 0u));
        paint.setShader(textureShaderFor(tp.texture, box));
        if (!paint.getShader())
            paint.setColor(toSkColor(withAlpha(tp.color, alpha)));
        break;
    case TextPaintKind::Effect: {
        paint.setColor(SkColorSetARGB(static_cast<unsigned int>(qRound(alpha * 255.0)), 0u, 0u, 0u));
        sk_sp<SkShader> base = SkShaders::Color(toSkColor(tp.color));
        paint.setShader(effectShaderFor(tp.effect, std::move(base), box, timeSec, progress, frameRate));
        if (!paint.getShader())
            paint.setColor(toSkColor(withAlpha(tp.color, alpha)));
        break;
    }
    }
}

int effectiveSketchSeed(const TextShadingLayer &layer, double timeSec, double frameRate)
{
    if (layer.sketchBoilFrames <= 0)
        return layer.sketchSeed;
    const double fps = frameRate > 0.0 ? frameRate : 30.0;
    const qint64 frame = qint64(std::floor(qMax(0.0, timeSec) * fps + 1e-6));
    return int((layer.sketchSeed + frame / layer.sketchBoilFrames) & 0x7fffffff);
}

namespace {

sk_sp<SkPathEffect> sketchEffect(const TextShadingLayer &layer, double scale, double timeSec, double frameRate)
{
    if (layer.sketchLength <= 0.0 || layer.sketchDeviation <= 0.0)
        return nullptr;
    return SkDiscretePathEffect::Make(float(layer.sketchLength * scale), float(layer.sketchDeviation * scale),
                                      uint32_t(qMax(0, effectiveSketchSeed(layer, timeSec, frameRate))));
}

} // namespace

void applyStrokeJoin(SkPaint &paint, StrokeJoin join, double miterLimit)
{
    switch (join) {
    case StrokeJoin::Miter:
        paint.setStrokeJoin(SkPaint::kMiter_Join);
        paint.setStrokeMiter(float(miterLimit));
        break;
    case StrokeJoin::Round:
        paint.setStrokeJoin(SkPaint::kRound_Join);
        break;
    case StrokeJoin::Bevel:
        paint.setStrokeJoin(SkPaint::kBevel_Join);
        break;
    }
}

void applyStrokeCap(SkPaint &paint, StrokeCap cap)
{
    switch (cap) {
    case StrokeCap::Butt:
        paint.setStrokeCap(SkPaint::kButt_Cap);
        break;
    case StrokeCap::Round:
        paint.setStrokeCap(SkPaint::kRound_Cap);
        break;
    case StrokeCap::Square:
        paint.setStrokeCap(SkPaint::kSquare_Cap);
        break;
    }
}

sk_sp<SkPathEffect> strokePathEffectFor(const TextShadingLayer &layer, double strokeWidthPx, double scale,
                                        double timeSec, double frameRate)
{
    sk_sp<SkPathEffect> effect;
    if (!qFuzzyIsNull(layer.trimStart) || !qFuzzyCompare(layer.trimEnd, 1.0))
        effect = SkTrimPathEffect::Make(float(layer.trimStart), float(layer.trimEnd));
    const QList<double> pattern = strokeDashIntervals(layer.dash);
    if (!pattern.isEmpty() && strokeWidthPx > 0.0) {
        std::vector<SkScalar> intervals;
        intervals.reserve(static_cast<std::size_t>(pattern.size()));
        for (double run : pattern)
            intervals.push_back(float(qMax(0.01, run) * strokeWidthPx));
        sk_sp<SkPathEffect> dash = SkDashPathEffect::Make(SkSpan<const SkScalar>(intervals),
                                                          float(layer.dashOffset * strokeWidthPx));
        effect = effect ? SkPathEffect::MakeCompose(std::move(dash), std::move(effect)) : std::move(dash);
    }
    if (sk_sp<SkPathEffect> sketch = sketchEffect(layer, scale, timeSec, frameRate))
        effect = effect ? SkPathEffect::MakeCompose(std::move(sketch), std::move(effect)) : std::move(sketch);
    return effect;
}

sk_sp<SkPathEffect> fillPathEffectFor(const TextShadingLayer &layer, double scale, double timeSec, double frameRate)
{
    return sketchEffect(layer, scale, timeSec, frameRate);
}

ShadingLayerGroup beginShadingLayer(SkCanvas &canvas, const TextShadingLayer &layer, double scale)
{
    const bool blurred = layer.blur > 0.0 && layer.kind != TextLayerKind::Stroke && layer.kind != TextLayerKind::Extrude;
    const bool needsLayer = blurred || layer.opacity < 1.0 || layer.blend != BlendMode::Normal || layer.spread > 0.0
                            || layer.knockout;
    if (!needsLayer)
        return {};
    SkPaint lp;
    lp.setAlphaf(float(layer.opacity));
    lp.setBlender(layer.knockout ? SkBlender::Mode(SkBlendMode::kDstOut) : toSkBlender(layer.blend));
    sk_sp<SkImageFilter> filter;
    if (layer.spread > 0.0) {
        const float r = float(layer.spread * scale);
        filter = SkImageFilters::Dilate(r, r, nullptr);
    }
    if (blurred) {
        // The legacy raster ran a three-pass box blur of radius round(blur·scale); three boxes of
        // radius r have the variance of a gaussian with sigma = r + 0.5.
        const float sigma = float(qRound(layer.blur * scale)) + 0.5f;
        filter = SkImageFilters::Blur(sigma, sigma, std::move(filter));
    }
    lp.setImageFilter(std::move(filter));
    canvas.saveLayer(nullptr, &lp);
    return {true};
}

void endShadingLayer(SkCanvas &canvas, const ShadingLayerGroup &group)
{
    if (group.pushed)
        canvas.restore();
}

SkPath sweptPath(const SkPath &path, SkVector d)
{
    SkPathBuilder quads(SkPathFillType::kWinding);
    const auto edge = [&](SkPoint a, SkPoint b) {
        const float cross = (b.fX - a.fX) * d.fY - (b.fY - a.fY) * d.fX;
        if (cross == 0.0f)
            return;
        quads.moveTo(a);
        if (cross > 0.0f) {
            quads.lineTo(b);
            quads.lineTo(b + d);
            quads.lineTo(a + d);
        } else {
            quads.lineTo(a + d);
            quads.lineTo(b + d);
            quads.lineTo(b);
        }
        quads.close();
    };
    constexpr int kSegments = 8;
    SkPath::Iter iter(path, true);
    SkPoint pts[4];
    for (SkPath::Verb verb = iter.next(pts); verb != SkPath::kDone_Verb; verb = iter.next(pts)) {
        switch (verb) {
        case SkPath::kLine_Verb:
            edge(pts[0], pts[1]);
            break;
        case SkPath::kQuad_Verb: {
            SkPoint prev = pts[0];
            for (int k = 1; k <= kSegments; ++k) {
                const float t = float(k) / kSegments, u = 1.0f - t;
                const SkPoint p = pts[0] * (u * u) + pts[1] * (2.0f * u * t) + pts[2] * (t * t);
                edge(prev, p);
                prev = p;
            }
            break;
        }
        case SkPath::kConic_Verb: {
            SkPoint quadPts[1 + 2 * 4];
            const int count = SkPath::ConvertConicToQuads(pts[0], pts[1], pts[2], iter.conicWeight(), quadPts, 2);
            for (int q = 0; q < count; ++q) {
                SkPoint prev = quadPts[2 * q];
                for (int k = 1; k <= kSegments / 2; ++k) {
                    const float t = float(k) / (kSegments / 2), u = 1.0f - t;
                    const SkPoint p = quadPts[2 * q] * (u * u) + quadPts[2 * q + 1] * (2.0f * u * t)
                                      + quadPts[2 * q + 2] * (t * t);
                    edge(prev, p);
                    prev = p;
                }
            }
            break;
        }
        case SkPath::kCubic_Verb: {
            SkPoint prev = pts[0];
            for (int k = 1; k <= kSegments; ++k) {
                const float t = float(k) / kSegments, u = 1.0f - t;
                const SkPoint p = pts[0] * (u * u * u) + pts[1] * (3.0f * u * u * t) + pts[2] * (3.0f * u * t * t)
                                  + pts[3] * (t * t * t);
                edge(prev, p);
                prev = p;
            }
            break;
        }
        default:
            break;
        }
    }
    const std::optional<SkPath> merged = Op(path, quads.detach(), kUnion_SkPathOp);
    return merged ? *merged : path;
}

void applyLongShadowPaint(SkPaint &paint, const TextShadingLayer &layer, const SkRect &bounds, SkVector sweep,
                          double alpha)
{
    const float lengthPx = sweep.length();
    SkVector dir = sweep;
    dir.normalize();
    float lo = std::numeric_limits<float>::max(), hi = std::numeric_limits<float>::lowest();
    const SkPoint corners[4] = {{bounds.left(), bounds.top()}, {bounds.right(), bounds.top()},
                                {bounds.left(), bounds.bottom()}, {bounds.right(), bounds.bottom()}};
    for (const SkPoint &c : corners) {
        const float t = c.fX * dir.fX + c.fY * dir.fY;
        lo = std::min(lo, t);
        hi = std::max(hi, t);
    }
    const float start = (lo + hi) * 0.5f;
    const float end = std::max(start + 1.0f, hi + lengthPx);
    const SkPoint pts[2] = {dir * start, dir * end};
    const QColor head = layer.paint.color;
    const QColor tail = layer.extrudeColorEnd.isValid() ? layer.extrudeColorEnd : head;
    const SkColor4f colors[2] = {
        SkColor4f{head.redF(), head.greenF(), head.blueF(), float(head.alphaF() * alpha)},
        SkColor4f{tail.redF(), tail.greenF(), tail.blueF(), float(tail.alphaF() * alpha * (1.0 - layer.extrudeFade))}};
    const float pos[2] = {0.0f, 1.0f};
    const SkGradient::Colors stops{SkSpan<const SkColor4f>(colors, 2), SkSpan<const float>(pos, 2), SkTileMode::kClamp};
    paint.setShader(SkShaders::LinearGradient(pts, SkGradient{stops, SkGradient::Interpolation{}}));
}

} // namespace drift::skia
