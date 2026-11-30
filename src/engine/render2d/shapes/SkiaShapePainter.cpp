#include "engine/render2d/shapes/SkiaShapePainter.h"

#include "engine/render2d/skia/SkiaPath.h"
#include "engine/render2d/skia/SkiaShading.h"
#include "core/shapes/ShapePath.h"

#include <QtMath>

#include <algorithm>
#include <cmath>

#include "include/core/SkCanvas.h"
#include "include/core/SkClipOp.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkStrokeRec.h"
#include "include/effects/SkCornerPathEffect.h"

namespace drift::skia {

namespace {

// The rect family rounds its own corners in shapePath(); every other kind gets the same radius
// as a corner path effect over its polygon. An ellipse has no corners to round.
bool nativeCornerKind(ShapeKind kind)
{
    switch (kind) {
    case ShapeKind::RoundedRectangle:
    case ShapeKind::SpeechBubbleRect:
    case ShapeKind::Callout:
    case ShapeKind::Ellipse:
        return true;
    default:
        return false;
    }
}

// Inside / Outside clip a doubled stroke to the closed outline, which an open contour does not have,
// so open paths always stroke centred.
bool hasOpenContour(const ShapeStyle &style)
{
    if (style.kind != ShapeKind::Path)
        return false;
    const auto open = [](const QVector<ShapeContour> &contours) {
        return std::any_of(contours.cbegin(), contours.cend(), [](const ShapeContour &c) { return !c.closed; });
    };
    if (open(style.contours))
        return true;
    return std::any_of(style.pathKeys.cbegin(), style.pathKeys.cend(), open);
}

StrokeAlign effectiveAlign(const ShapeStyle &style, const TextShadingLayer &layer)
{
    return hasOpenContour(style) ? StrokeAlign::Center : layer.strokeAlign;
}

// How far a stroke layer reaches outside the outline, as a multiple of its width.
double strokeReachFactor(StrokeAlign align)
{
    switch (align) {
    case StrokeAlign::Center:
        return 0.5;
    case StrokeAlign::Outside:
        return 1.0;
    case StrokeAlign::Inside:
        return 0.0;
    }
    return 0.5;
}

// A miter corner reaches out to the miter limit in half-widths; round and bevel stay within one.
// A square cap's corner sits half a width times sqrt(2) from the endpoint of an open contour.
double strokeReachFactor(const ShapeStyle &style, const TextShadingLayer &layer)
{
    double factor = strokeReachFactor(effectiveAlign(style, layer));
    if (layer.join == StrokeJoin::Miter)
        factor *= layer.miterLimit;
    if (hasOpenContour(style) && layer.cap == StrokeCap::Square)
        factor = qMax(factor, M_SQRT1_2);
    return factor;
}

// The outward stroke a shadow or glow silhouette grows by; `join` takes that stroke's corners.
double widestOutwardStroke(const ShapeStyle &style, StrokeJoin *join = nullptr, double *miter = nullptr)
{
    double widest = 0.0;
    for (const TextShadingLayer &layer : style.layers) {
        if (!layer.enabled || layer.kind != TextLayerKind::Stroke)
            continue;
        const double reach = layer.width * strokeReachFactor(effectiveAlign(style, layer));
        if (reach > widest) {
            widest = reach;
            if (join)
                *join = layer.join;
            if (miter)
                *miter = layer.miterLimit;
        }
    }
    return widest;
}

class ShapePainter final : public VectorPainter
{
public:
    ShapePainter(const ShapeStyle &style, int width, int height, double renderScale, double timeSec,
                 double frameRate, double bleedPx)
        : m_style(style), m_scale(renderScale), m_timeSec(timeSec), m_frameRate(frameRate), m_bleed(bleedPx),
          m_size(qMax(1, qRound(width + bleedPx * 2.0)), qMax(1, qRound(height + bleedPx * 2.0)))
    {
        m_style.keyframes.clear();
        const bool cacheable = !style.isAnimated() && !shapeTimeDrivenPaint(style);
        m_key = cacheable ? (qHashMulti(shapeStyleHash(style), width, height, qRound(renderScale * 1000.0)) | 1) : 0;

        ShapeStyle scaled = m_style;
        scaled.cornerRadius = m_style.cornerRadius * m_scale;
        const SkPath outline = toSkPath(shapePath(scaled, QRectF(0, 0, width, height)));
        if (!nativeCornerKind(scaled.kind) && scaled.cornerRadius > 0.0) {
            SkPathBuilder rounded(outline.getFillType());
            SkStrokeRec rec(SkStrokeRec::kFill_InitStyle);
            if (SkCornerPathEffect::Make(float(scaled.cornerRadius))->filterPath(&rounded, outline, &rec))
                m_path = rounded.detach();
            else
                m_path = outline;
        } else {
            m_path = outline;
        }
        m_box = QRectF(0, 0, width, height);
        m_silhouetteStrokePx = widestOutwardStroke(style, &m_silhouetteJoin, &m_silhouetteMiter) * m_scale * 2.0;
    }

    QSize size() const override { return m_size; }
    quint64 cacheKey() const override { return m_key; }

    void paint(SkCanvas &canvas) const override
    {
        canvas.translate(float(m_bleed), float(m_bleed));
        // A custom path's tight bounds can be flat (a straight line), which a gradient cannot map onto.
        const SkRect bounds = m_path.getBounds();
        const QRectF box = m_style.kind == ShapeKind::Path
                               ? m_box
                               : QRectF(bounds.left(), bounds.top(), bounds.width(), bounds.height());
        for (const TextShadingLayer &layer : m_style.layers) {
            if (!layer.enabled || layer.opacity <= 0.0)
                continue;
            const ShadingLayerGroup group = beginShadingLayer(canvas, layer, m_scale);
            canvas.save();
            canvas.translate(float(layer.offsetX * m_scale), float(layer.offsetY * m_scale));
            drawLayer(canvas, layer, box);
            canvas.restore();
            endShadingLayer(canvas, group);
        }
    }

private:
    void drawLayer(SkCanvas &canvas, const TextShadingLayer &layer, const QRectF &box) const
    {
        SkPaint paint;
        paint.setAntiAlias(true);
        switch (layer.kind) {
        case TextLayerKind::Fill:
            applyShadingPaint(paint, layer.paint, box, m_timeSec, 1.0, -1.0, m_frameRate);
            paint.setPathEffect(fillPathEffectFor(layer, m_scale, m_timeSec, m_frameRate));
            canvas.drawPath(m_path, paint);
            break;
        case TextLayerKind::Stroke: {
            const double width = layer.width * m_scale;
            if (width <= 0.0)
                break;
            applyShadingPaint(paint, layer.paint, box, m_timeSec, 1.0, -1.0, m_frameRate);
            paint.setStyle(SkPaint::kStroke_Style);
            applyStrokeJoin(paint, layer.join, layer.miterLimit);
            applyStrokeCap(paint, layer.cap);
            paint.setPathEffect(strokePathEffectFor(layer, width, m_scale, m_timeSec, m_frameRate));
            const StrokeAlign align = effectiveAlign(m_style, layer);
            if (align == StrokeAlign::Center) {
                paint.setStrokeWidth(float(width));
                canvas.drawPath(m_path, paint);
                break;
            }
            // A centred stroke of twice the width, clipped to one side of the outline, is the
            // half that grows purely outward or purely inward.
            paint.setStrokeWidth(float(width * 2.0));
            canvas.save();
            canvas.clipPath(m_path, align == StrokeAlign::Inside ? SkClipOp::kIntersect : SkClipOp::kDifference,
                            true);
            canvas.drawPath(m_path, paint);
            canvas.restore();
            break;
        }
        case TextLayerKind::Shadow:
        case TextLayerKind::Glow:
            // Silhouettes: the outline grown by the widest outward stroke, in the layer's colour.
            paint.setColor(toSkColor(layer.paint.color));
            canvas.drawPath(m_path, paint);
            if (m_silhouetteStrokePx > 0.0) {
                paint.setStyle(SkPaint::kStroke_Style);
                paint.setStrokeWidth(float(m_silhouetteStrokePx));
                applyStrokeJoin(paint, m_silhouetteJoin, m_silhouetteMiter);
                canvas.drawPath(m_path, paint);
            }
            break;
        case TextLayerKind::Extrude: {
            const int steps = qMax(1, layer.extrudeSteps);
            const double rad = qDegreesToRadians(layer.extrudeAngle);
            const double depth = layer.width * m_scale;
            for (int k = steps; k >= 1; --k) {
                const double f = double(k) / steps;
                paint.setColor(toSkColor(layer.paint.color.darker(100 + int(layer.extrudeDarken * 100.0 * f))));
                canvas.save();
                canvas.translate(float(std::cos(rad) * depth * f), float(std::sin(rad) * depth * f));
                canvas.drawPath(m_path, paint);
                canvas.restore();
            }
            break;
        }
        }
    }

    ShapeStyle m_style;
    double m_scale;
    double m_timeSec;
    double m_frameRate;
    double m_bleed;
    QSize m_size;
    quint64 m_key = 0;
    SkPath m_path;
    QRectF m_box;
    double m_silhouetteStrokePx = 0.0;
    StrokeJoin m_silhouetteJoin = StrokeJoin::Round;
    double m_silhouetteMiter = 4.0;
};

} // namespace

double shapeBleedFor(const ShapeStyle &style)
{
    StrokeJoin silhouetteJoin = StrokeJoin::Round;
    double silhouetteMiter = 4.0;
    double silhouette = widestOutwardStroke(style, &silhouetteJoin, &silhouetteMiter);
    if (silhouetteJoin == StrokeJoin::Miter)
        silhouette *= silhouetteMiter;
    double widest = 0.0;
    for (const TextShadingLayer &layer : style.layers) {
        if (!layer.enabled)
            continue;
        // A blur's kernel runs to three sigma (sigma ≈ blur·scale), so that is the margin it needs.
        double reach = qMax(std::abs(layer.offsetX), std::abs(layer.offsetY)) + layer.blur * 3.0 + qMax(0.0, layer.spread)
                       + layer.sketchDeviation;
        switch (layer.kind) {
        case TextLayerKind::Stroke:
            reach += layer.width * strokeReachFactor(style, layer);
            break;
        case TextLayerKind::Extrude:
            reach += layer.width;
            break;
        case TextLayerKind::Shadow:
        case TextLayerKind::Glow:
            reach += silhouette;
            break;
        case TextLayerKind::Fill:
            break;
        }
        widest = qMax(widest, reach);
    }
    return widest + 2.0;
}

ShapePainterResult makeShapePainter(const ShapePaintRequest &request)
{
    ShapePainterResult result;
    const double bleed = std::ceil(shapeBleedFor(request.style) * request.renderScale);
    const int w = qMax(1, qRound(request.layoutRect.width()));
    const int h = qMax(1, qRound(request.layoutRect.height()));
    auto painter = std::make_shared<ShapePainter>(request.style, w, h, request.renderScale, request.timeSec,
                                                                 request.frameRate, bleed);
    result.rect = QRectF(request.layoutRect.x() - bleed, request.layoutRect.y() - bleed, painter->size().width(),
                         painter->size().height());
    result.painter = std::move(painter);
    return result;
}

ShapePainterResult makeShapePainter(const ShapeStyle &style, int width, int height, double renderScale, double timeSec)
{
    ShapePaintRequest request;
    request.style = style;
    request.layoutRect = QRectF(0, 0, width, height);
    request.renderScale = renderScale;
    request.timeSec = timeSec;
    return makeShapePainter(request);
}

} // namespace drift::skia
