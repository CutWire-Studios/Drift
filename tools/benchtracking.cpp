// Motion tracking timing: pyramid build, point step and planar step.
//
//   benchtracking
#include "engine/tracking/MotionTracking.h"

#include <QDebug>
#include <QElapsedTimer>

#include <algorithm>
#include <random>

using namespace drift::tracking;

namespace {

constexpr int kW = 640;
constexpr int kH = 360;

GrayImage blur(const GrayImage &src, int passes)
{
    GrayImage a = src, b = src;
    for (int p = 0; p < passes; ++p) {
        for (int y = 0; y < a.height; ++y)
            for (int x = 0; x < a.width; ++x)
                b.data[size_t(y) * a.width + x] =
                    (a.at(x - 1, y) + 2 * a.at(x, y) + a.at(x + 1, y)) * 0.25f;
        for (int y = 0; y < a.height; ++y)
            for (int x = 0; x < a.width; ++x)
                a.data[size_t(y) * a.width + x] =
                    (b.at(x, y - 1) + 2 * b.at(x, y) + b.at(x, y + 1)) * 0.25f;
    }
    return a;
}

// Contrast is restored after blurring so the texture keeps a usable gradient.
GrayImage makeTexture(unsigned seed)
{
    GrayImage img;
    img.width = kW;
    img.height = kH;
    img.data.resize(size_t(kW) * kH);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(0.0f, 255.0f);
    for (float &v : img.data)
        v = dist(rng);
    img = blur(img, 2);
    float lo = 1e9f, hi = -1e9f;
    for (float v : img.data) {
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    for (float &v : img.data)
        v = (v - lo) / (hi - lo) * 255.0f;
    return img;
}

// out(x, y) = src(map(x, y)) with bilinear sampling
template<typename F>
GrayImage warp(const GrayImage &src, F map)
{
    GrayImage out = src;
    for (int y = 0; y < src.height; ++y) {
        for (int x = 0; x < src.width; ++x) {
            const QPointF p = map(QPointF(x, y));
            out.data[size_t(y) * src.width + x] = src.sample(float(p.x()), float(p.y()));
        }
    }
    return out;
}

} // namespace

int main()
{
    const GrayImage a = makeTexture(5);
    const GrayImage b = warp(a, [](QPointF p) { return QPointF(p.x() - 2.0, p.y() - 1.0); });
    QElapsedTimer t;
    t.start();
    Pyramid pa;
    for (int i = 0; i < 10; ++i)
        pa = buildPyramid(a);
    qInfo() << "pyramid build ms:" << t.nsecsElapsed() / 1e7;
    const Pyramid pb = buildPyramid(b);
    t.restart();
    for (int i = 0; i < 100; ++i)
        trackPointStep(pa, pb, QPointF(300, 180), a, QPointF(298, 179), 8);
    qInfo() << "point step ms:" << t.nsecsElapsed() / 1e8;
    const QVector<QPointF> feats = goodFeatures(pa, QPolygonF(), 200);
    t.restart();
    for (int i = 0; i < 5; ++i)
        trackPlanarStep(pa, pb, feats, identityHomography());
    qInfo() << "planar step (" << feats.size() << "features) ms:" << t.nsecsElapsed() / 5e6;
    return 0;
}
