#include "engine/compositor/layers/TransformLayer.h"

#include "core/project/clip/Clip.h"
#include "core/animation/ClipAnimation.h"
#include "core/project/Project.h"
#include "core/edit/TimelineOps.h"
#include "engine/render3d/scene/ClipTransform3d.h"
#include "engine/render3d/scene/SceneCamera3d.h"

#include <QVector4D>

namespace drift {

namespace {

double valueAt(const KeyframeTrack<double> &track, TimeUs relative, double fallback)
{
    return track.isEmpty() ? fallback : track.evaluateAt(relative);
}

// Column-vector 3x3 (rows of `m`) as a row-vector QTransform.
QTransform fromColumns(const double m[3][3])
{
    return QTransform(m[0][0], m[1][0], m[2][0], m[0][1], m[1][1], m[2][1], m[0][2], m[1][2],
                      m[2][2]);
}

bool fuzzyIdentity(const QTransform &t)
{
    constexpr double eps = 1e-9;
    return qAbs(t.m11() - 1.0) < eps && qAbs(t.m22() - 1.0) < eps && qAbs(t.m33() - 1.0) < eps
           && qAbs(t.m12()) < eps && qAbs(t.m13()) < eps && qAbs(t.m21()) < eps
           && qAbs(t.m23()) < eps && qAbs(t.m31()) < 1e-6 && qAbs(t.m32()) < 1e-6;
}

// A canvas homography acting on a view that keeps depth. Near planes stay where they are (z - w is
// untouched) and along one canvas pixel w' is a fixed multiple of w, so what was nearer stays nearer.
QMatrix4x4 liftOntoView(const QTransform &t)
{
    const float g = float(t.m13()), h = float(t.m23()), i = float(t.m33());
    return QMatrix4x4(float(t.m11()), float(t.m21()), 0.f, float(t.m31()),
                      float(t.m12()), float(t.m22()), 0.f, float(t.m32()),
                      g, h, 1.f, i - 1.f,
                      g, h, 0.f, i);
}

} // namespace

QTransform transformLayerMatrix(const Clip &clip, TimeUs timelineUs, const QSize &projectSize,
                                double renderScale, double *opacity, QMatrix4x4 *world)
{
    const TimeUs relative = timelineUs - clip.timelineStart;
    const double rw = projectSize.width() * renderScale;
    const double rh = projectSize.height() * renderScale;
    const ClipPlacement placement = clipPlacementAt(clip, relative, renderScale, QSizeF(projectSize));
    QRectF box = placement.rect;
    QPointF pivot = placement.pivot;
    double rotation = placement.rotation;
    double alpha = qBound(0.0, valueAt(clip.opacity, relative, 1.0), 1.0)
                   * clip.fadeMultiplier(timelineUs);

    if (!clip.animIn.isNone() || !clip.animOut.isNone()) {
        const ClipAnimSample body =
            evaluateClipAnimation(clip.timelineStart, clip.timelineDuration, clip.animIn,
                                  clip.animOut, timelineUs, box.width(), box.height());
        box.translate(body.dx, body.dy);
        pivot += QPointF(body.dx, body.dy);
        if (!qFuzzyCompare(body.scale, 1.0)) {
            const QPointF centre = box.center();
            box.setSize(box.size() * body.scale);
            box.moveCenter(centre);
        }
        rotation += body.rotationDeg;
    }
    if (opacity)
        *opacity = alpha;
    if (rw <= 0.0 || rh <= 0.0)
        return {};

    const double fx = placement.flipH ? -1.0 : 1.0;
    const double fy = placement.flipV ? -1.0 : 1.0;

    ClipPose3d pose;
    if (clip.layer3d)
        pose = clipPoseAt(clip, relative, renderScale, projectSize.height());
    if (!pose.isActive()) {
        QTransform t;
        t.translate(pivot.x(), pivot.y());
        t.rotate(rotation);
        t.translate(box.center().x() - pivot.x(), box.center().y() - pivot.y());
        t.scale(fx * box.width() / rw, fy * box.height() / rh);
        t.translate(-rw / 2.0, -rh / 2.0);
        if (world)
            *world = worldParentFromAffine(t, QSizeF(rw, rh));
        return t;
    }

    // The card's own local pixels → canvas, reduced to the z = 0 plane it lies in.
    const QMatrix4x4 local = clipLocalToCanvas(box, rotation, pose, QSizeF(rw, rh));
    const int idx[3] = {0, 1, 3};
    double a[3][3];
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c)
            a[r][c] = local(idx[r], idx[c]);
    }
    // Canvas → card-local: flip about the canvas centre, then shrink the canvas onto the box.
    const double sx = box.width() / rw;
    const double sy = box.height() / rh;
    const double toLocal[3][3] = {{fx * sx, 0.0, placement.flipH ? rw * sx : 0.0},
                                  {0.0, fy * sy, placement.flipV ? rh * sy : 0.0},
                                  {0.0, 0.0, 1.0}};
    if (world) {
        const QMatrix4x4 shrink(float(toLocal[0][0]), 0.f, 0.f, float(toLocal[0][2]),
                                0.f, float(toLocal[1][1]), 0.f, float(toLocal[1][2]),
                                0.f, 0.f, 1.f, 0.f,
                                0.f, 0.f, 0.f, 1.f);
        *world = clipLocalToWorld(box, rotation, pose, QSizeF(rw, rh)) * shrink;
    }
    double m[3][3];
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            m[r][c] = 0.0;
            for (int k = 0; k < 3; ++k)
                m[r][c] += a[r][k] * toLocal[k][c];
        }
    }
    return fromColumns(m);
}

QList<TransformParent> transformParentsAt(const Project &project, TimeUs timelineUs,
                                          double renderScale)
{
    const QList<Track> &tracks = project.tracks();
    bool anyLayer = false;
    for (const Track &track : tracks)
        anyLayer = anyLayer || track.isTransformLayer();
    if (!anyLayer)
        return {};

    const QSize projectSize(project.width(), project.height());
    QList<TransformParent> parents(tracks.size());
    QList<bool> touched(tracks.size(), false);
    for (int layer = 0; layer < tracks.size(); ++layer) {
        const Track &track = tracks.at(layer);
        if (!track.isTransformLayer() || track.hidden)
            continue;
        const int end = transformSpanEndIndex(tracks, layer);
        if (end < 0)
            continue;

        // Layers are visited outermost first, so each one applies inside those before it. The clips
        // of one layer compose in list order, so its last clip is the outermost.
        for (qsizetype c = track.clips.size() - 1; c >= 0; --c) {
            const Clip &clip = track.clips.at(c);
            if (clip.adjustmentKind != AdjustmentKind::Transform || !clip.activeAt(timelineUs))
                continue;
            double opacity = 1.0;
            QMatrix4x4 world;
            const QTransform matrix =
                transformLayerMatrix(clip, timelineUs, projectSize, renderScale, &opacity, &world);
            QMatrix4x4 eyeWorld;
            if (clip.layer3d) {
                const ClipPose3d pose =
                    clipPoseAt(clip, timelineUs - clip.timelineStart, renderScale, projectSize.height());
                eyeWorld = clipEyeView(pose.perspective, QSizeF(projectSize) * renderScale) * world;
            }
            for (int i = layer + 1; i < tracks.size(); ++i) {
                if (!transformLayersCovering(tracks, i).contains(layer))
                    continue;
                TransformParent &parent = parents[i];
                if (clip.layer3d)
                    parent.eyeView = liftOntoView(parent.matrix) * eyeWorld;
                else if (parent.in3d)
                    parent.eyeView *= world;
                parent.in3d = parent.in3d || clip.layer3d;
                parent.world *= world;
                parent.matrix = matrix * parent.matrix;
                parent.opacity *= opacity;
                touched[i] = true;
            }
        }
    }
    for (int i = 0; i < parents.size(); ++i)
        parents[i].hasParent = touched.at(i) && !fuzzyIdentity(parents.at(i).matrix);
    return parents;
}

QMatrix4x4 parentedQuadToCanvas(const QTransform &parent, const QMatrix4x4 &quad)
{
    const double a = parent.m11(), b = parent.m21(), c = parent.m31();
    const double d = parent.m12(), e = parent.m22(), f = parent.m32();
    const double g = parent.m13(), h = parent.m23(), i = parent.m33();
    if (parent.isAffine() && qFuzzyCompare(i, 1.0)) {
        const QMatrix4x4 lift(float(a), float(b), 0.f, float(c),
                              float(d), float(e), 0.f, float(f),
                              0.f, 0.f, 1.f, 0.f,
                              0.f, 0.f, 0.f, 1.f);
        return lift * quad;
    }
    // z is rebuilt from the two w's: z = w' - 2n·w + 2n², so GL's -w' <= z <= w' reads as
    // w >= n (the child's own near plane) and w' >= n(w - n) (the card's).
    const double n = kClipNearFraction;
    const QMatrix4x4 lift(float(a), float(b), 0.f, float(c),
                          float(d), float(e), 0.f, float(f),
                          float(g), float(h), 0.f, float(i - 2.0 * n),
                          float(g), float(h), 0.f, float(i));
    QMatrix4x4 out = lift * quad;
    out(2, 3) += float(2.0 * n * n);
    return out;
}

QPolygonF projectedQuad(const QMatrix4x4 &quad)
{
    QPolygonF out;
    for (const QPointF corner : {QPointF(-1, -1), QPointF(1, -1), QPointF(1, 1), QPointF(-1, 1)}) {
        const QVector4D p = quad.map(QVector4D(float(corner.x()), float(corner.y()), 0.f, 1.f));
        if (p.w() <= 1e-6f)
            return {};
        out << QPointF(p.x() / p.w(), p.y() / p.w());
    }
    return out;
}

} // namespace drift
