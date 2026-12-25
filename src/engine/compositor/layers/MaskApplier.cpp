#include "engine/compositor/layers/MaskApplier.h"

#include "core/shapes/ShapePath.h"

#include <QPainter>
#include <QPainterPath>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <vector>

namespace drift {

QPainterPath maskPath(const Mask &mask, int canvasWidth, int canvasHeight)
{
    const QPointF center(mask.x * canvasWidth, mask.y * canvasHeight);
    const double halfW = qMax(0.0, mask.w * canvasWidth * 0.5);
    const double halfH = qMax(0.0, mask.h * canvasHeight * 0.5);
    // The mask's own rect. Star and heart used to be forced into a square of qMin(halfW, halfH),
    // which quietly threw away whichever of the width and height sliders was larger; both
    // generators handle a non-square box, so both sliders now mean something.
    const QRectF bounds(center.x() - halfW, center.y() - halfH, halfW * 2.0, halfH * 2.0);

    const bool boxed = mask.shape == MaskShape::Rectangle || mask.shape == MaskShape::Ellipse
                       || mask.shape == MaskShape::Star || mask.shape == MaskShape::Heart;
    if (boxed && bounds.isEmpty())
        return {};

    switch (mask.shape) {
    case drift::MaskShape::Rectangle: {
        QPainterPath path;
        const double radius = qBound(0.0, mask.roundness, 1.0) * qMin(halfW, halfH);
        if (radius > 0.0)
            path.addRoundedRect(bounds, radius, radius);
        else
            path.addRect(bounds);
        return path;
    }
    case drift::MaskShape::Ellipse: {
        QPainterPath path;
        path.addEllipse(center, halfW, halfH);
        return path;
    }
    case drift::MaskShape::Star:
        // Rotation is deliberately not passed through: maskAlphaMap rotates every parametric
        // shape about its centre below, and baking it in here as well turned a star twice as far
        // as the slider said.
        return drift::maskStarPath(bounds);
    case drift::MaskShape::Heart:
        return drift::heartPath(bounds);
    case drift::MaskShape::Bars: {
        const double barH = halfH;
        QPainterPath path;
        path.addRect(QRectF(0, 0, canvasWidth, barH));
        path.addRect(QRectF(0, canvasHeight - barH, canvasWidth, barH));
        return path;
    }
    case drift::MaskShape::Split: {
        // The half-plane left of a vertical seam through the centre, reaching far enough that any
        // rotation about the centre still covers the whole canvas. maskAlphaMap turns it.
        const double reach = qHypot(canvasWidth, canvasHeight) * 2.0;
        QPainterPath path;
        path.addRect(QRectF(center.x() - reach, center.y() - reach, reach, reach * 2.0));
        return path;
    }
    case drift::MaskShape::Freeform: {
        QPainterPath path;
        const QVector<drift::ShapeVertex> &v = mask.vertices;
        if (v.isEmpty())
            return path;
        const auto px = [&](const QPointF &n) { return QPointF(n.x() * canvasWidth, n.y() * canvasHeight); };
        path.moveTo(px(v.first().p));
        for (int i = 1; i <= v.size(); ++i) {
            const drift::ShapeVertex &a = v.at(i - 1);
            const drift::ShapeVertex &b = v.at(i % v.size());
            if (a.out.isNull() && b.in.isNull()) {
                // closeSubpath draws the closing edge, which keeps an all-corner path's elements
                // exactly what the polygon renderer produced.
                if (i < v.size())
                    path.lineTo(px(b.p));
            } else
                path.cubicTo(px(a.p + a.out), px(b.p + b.in), px(b.p));
        }
        path.closeSubpath();
        return path;
    }
    case drift::MaskShape::Media:
    case drift::MaskShape::Sequence:
        // Raster, not parametric: the coverage map is decoded per frame in FrameCompositor and
        // rides on GpuLayer::maskMedia. There is no path to rasterize.
        break;
    case drift::MaskShape::None:
        break;
    }
    return {};
}

} // namespace drift

namespace {

// Three separable running-sum box passes approximate a gaussian of sigma = feather / 2, so the
// cost is independent of the radius. Edges replicate, matching the GPU feather's clamped taps.
QImage blurAlpha(const QImage &alpha, double feather)
{
    if (feather <= 0.0 || alpha.isNull())
        return alpha;

    const double sigma = qMax(0.5, feather * 0.5);
    const int r = qMax(1, qRound((std::sqrt(4.0 * sigma * sigma + 1.0) - 1.0) / 2.0));
    const int w = alpha.width();
    const int h = alpha.height();
    const int span = 2 * r + 1;

    QImage a = alpha;
    QImage b(w, h, QImage::Format_Grayscale8);
    std::vector<int> colSums(static_cast<size_t>(w));

    for (int pass = 0; pass < 3; ++pass) {
        for (int y = 0; y < h; ++y) {
            const uchar *src = a.constScanLine(y);
            uchar *dst = b.scanLine(y);
            int sum = 0;
            for (int k = -r; k <= r; ++k)
                sum += src[qBound(0, k, w - 1)];
            for (int x = 0; x < w; ++x) {
                dst[x] = static_cast<uchar>((sum + span / 2) / span);
                sum += src[qMin(x + r + 1, w - 1)] - src[qMax(x - r, 0)];
            }
        }

        std::fill(colSums.begin(), colSums.end(), 0);
        for (int k = -r; k <= r; ++k) {
            const uchar *row = b.constScanLine(qBound(0, k, h - 1));
            for (int x = 0; x < w; ++x)
                colSums[size_t(x)] += row[x];
        }
        for (int y = 0; y < h; ++y) {
            uchar *dst = a.scanLine(y);
            const uchar *add = b.constScanLine(qMin(y + r + 1, h - 1));
            const uchar *sub = b.constScanLine(qMax(y - r, 0));
            for (int x = 0; x < w; ++x) {
                int &s = colSums[size_t(x)];
                dst[x] = static_cast<uchar>((s + span / 2) / span);
                s += add[x] - sub[x];
            }
        }
    }
    return a;
}

// Multiply the frame's alpha by a coverage map. Shared by both applyMask overloads, which differ
// only in how they arrive at the map.
QImage applyAlphaMap(const QImage &frame, const QImage &alpha, int canvasWidth, int canvasHeight)
{
    QImage rgba = frame.convertToFormat(QImage::Format_RGBA8888);
    if (rgba.size() != alpha.size())
        rgba = rgba.scaled(canvasWidth, canvasHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    QImage out(rgba.size(), QImage::Format_RGBA8888);
    for (int y = 0; y < rgba.height(); ++y) {
        const QRgb *src = reinterpret_cast<const QRgb *>(rgba.constScanLine(y));
        QRgb *dst = reinterpret_cast<QRgb *>(out.scanLine(y));
        const uchar *alphaLine = alpha.constScanLine(y);
        for (int x = 0; x < rgba.width(); ++x) {
            const int a = qAlpha(src[x]) * alphaLine[x] / 255;
            dst[x] = qRgba(qRed(src[x]), qGreen(src[x]), qBlue(src[x]), a);
        }
    }
    return out;
}

} // namespace

namespace drift {

QImage maskAlphaMap(const Mask &mask, int canvasWidth, int canvasHeight)
{
    if (!mask.contributes() || mask.isRaster() || canvasWidth <= 0
        || canvasHeight <= 0)
        return {};

    QImage alpha(canvasWidth, canvasHeight, QImage::Format_Grayscale8);
    alpha.fill(mask.invert ? 255 : 0);

    QPainter mp(&alpha);
    mp.setRenderHint(QPainter::Antialiasing);
    mp.setBrush(mask.invert ? Qt::black : Qt::white);
    mp.setPen(Qt::NoPen);

    QPainterPath path = maskPath(mask, canvasWidth, canvasHeight);
    if (!path.isEmpty()) {
        const QPointF center(mask.x * canvasWidth, mask.y * canvasHeight);
        if (!qFuzzyIsNull(mask.rotation) && mask.shape != MaskShape::Bars && mask.shape != MaskShape::Freeform) {
            QTransform transform;
            transform.translate(center.x(), center.y());
            transform.rotate(mask.rotation);
            transform.translate(-center.x(), -center.y());
            path = transform.map(path);
        }
        mp.drawPath(path);
    }
    mp.end();

    if (mask.feather > 0.0)
        alpha = blurAlpha(alpha, mask.feather);

    return alpha;
}

QImage maskAlphaMap(const QList<Mask> &masks, int canvasWidth, int canvasHeight)
{
    if (canvasWidth <= 0 || canvasHeight <= 0)
        return {};

    QImage accum;
    for (const Mask &mask : masks) {
        // Media coverage is decoded per frame by the compositor, which is the only place that
        // knows the frame time; there is nothing to rasterize here.
        if (!mask.contributes() || mask.isRaster())
            continue;

        const QImage coverage = maskAlphaMap(mask, canvasWidth, canvasHeight);
        if (coverage.isNull())
            continue;

        // The first contributing entry seeds the accumulator whatever its op says — starting
        // from black would let a lone Subtract or Intersect blank the clip.
        if (accum.isNull()) {
            accum = coverage;
            continue;
        }

        for (int y = 0; y < accum.height(); ++y) {
            uchar *dst = accum.scanLine(y);
            const uchar *src = coverage.constScanLine(y);
            for (int x = 0; x < accum.width(); ++x) {
                switch (mask.op) {
                case MaskOp::Subtract:
                    dst[x] = static_cast<uchar>(dst[x] * (255 - src[x]) / 255);
                    break;
                case MaskOp::Intersect:
                    dst[x] = static_cast<uchar>(dst[x] * src[x] / 255);
                    break;
                case MaskOp::Add:
                    dst[x] = qMax(dst[x], src[x]);
                    break;
                }
            }
        }
    }
    return accum;
}

QImage applyMask(const QImage &frame, const Mask &mask, int canvasWidth, int canvasHeight)
{
    if (!mask.contributes() || mask.isRaster() || frame.isNull())
        return frame;

    const QImage alpha = maskAlphaMap(mask, canvasWidth, canvasHeight);
    if (alpha.isNull())
        return frame;

    return applyAlphaMap(frame, alpha, canvasWidth, canvasHeight);
}

QImage applyMask(const QImage &frame, const QList<Mask> &masks, int canvasWidth, int canvasHeight)
{
    if (frame.isNull() || masksAreInert(masks))
        return frame;

    const QImage alpha = maskAlphaMap(masks, canvasWidth, canvasHeight);
    if (alpha.isNull())
        return frame;

    return applyAlphaMap(frame, alpha, canvasWidth, canvasHeight);
}

} // namespace drift
