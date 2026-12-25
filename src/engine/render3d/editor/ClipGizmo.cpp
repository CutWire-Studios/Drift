#include "engine/render3d/editor/ClipGizmo.h"

#include "engine/render3d/scene/SceneCamera3d.h"

#include <QLineF>
#include <QVector3D>
#include <QVector4D>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace drift::gizmo {

namespace {

// On-screen sizes, in overlay px at size 1.
constexpr double kArrowLength = 84.0;
constexpr double kRingRadius = 72.0;
constexpr double kHeadLength = 12.0;
constexpr double kHeadHalfWidth = 5.5;
constexpr double kSquareHalf = 5.0;
constexpr double kDollyRadius = 16.0;
// Nearest the eye a point may get, as a fraction of the perspective distance (as the renderer).
constexpr double kNear = 0.02;
constexpr int kRingSegments = 72;

// World space is canvas px from the canvas top-left: y down, z away from the viewer. Without a view
// the eye sits d in front of the canvas centre, at (cw/2, ch/2, -d); with one, the view's matrix
// says where everything lands.
struct Space
{
    double d = 2000.0;
    QSizeF canvas;
    double scale = 1.0;
    QTransform parent;
    bool hasView = false;
    QMatrix4x4 view;
    QVector3D viewEye;
    // An orthographic view has no eye: every ray runs along `orthoForward`.
    bool ortho = false;
    QVector3D orthoForward;
    // The parent's inverse takes world directions into the folded space the gizmo works in; the
    // screen axes (world space) are the View orientation's.
    QMatrix4x4 parentInverse;
    // The parent itself. A parent that stretches or shears changes lengths and angles, so whatever
    // compares those does it on the vectors this maps.
    QMatrix4x4 toWorld;
    bool hasScreen = false;
    QVector3D screen[3];

    double w(const QVector3D &p) const { return 1.0 + double(p.z()) / d; }

    // Overlay px; false at or behind the eye (the clip's, or its parent card's).
    bool project(const QVector3D &p, QPointF *out) const
    {
        if (hasView) {
            const QVector4D h = view.map(QVector4D(p, 1.f));
            // GL's near plane: what the renderer would clip away has no place on screen either.
            if (h.w() <= 1e-6f || h.z() < -h.w())
                return false;
            *out = QPointF(h.x() / h.w(), h.y() / h.w()) * scale;
            return true;
        }
        const double pw = w(p);
        if (pw <= kNear)
            return false;
        const double cx = canvas.width() * 0.5;
        const double cy = canvas.height() * 0.5;
        QPointF onCanvas(cx + (p.x() - cx) / pw, cy + (p.y() - cy) / pw);
        if (!parent.isIdentity()) {
            const double cw = parent.m13() * onCanvas.x() + parent.m23() * onCanvas.y() + parent.m33();
            if (cw <= 1e-6)
                return false;
            onCanvas = parent.map(onCanvas);
        }
        *out = onCanvas * scale;
        return true;
    }

    // An overlay point on the parented canvas back to the clip's own overlay px.
    QPointF unparent(QPointF overlay) const
    {
        if (parent.isIdentity())
            return overlay;
        bool invertible = false;
        const QTransform inverse = parent.inverted(&invertible);
        return invertible ? inverse.map(overlay / scale) * scale : overlay;
    }

    QVector3D eye() const
    {
        return hasView ? viewEye : QVector3D(float(canvas.width() * 0.5), float(canvas.height() * 0.5), float(-d));
    }

    // Where the ray through an overlay point starts: the eye, or for an orthographic view the
    // point on the plane through `near` facing the view.
    QVector3D rayOrigin(QPointF overlay, const QVector3D &near) const
    {
        if (!ortho)
            return eye();
        const double px = overlay.x() / scale;
        const double py = overlay.y() / scale;
        QMatrix4x4 system;
        const QVector4D r0 = view.row(0);
        const QVector4D r1 = view.row(1);
        system.setRow(0, QVector4D(r0.x(), r0.y(), r0.z(), 0.f));
        system.setRow(1, QVector4D(r1.x(), r1.y(), r1.z(), 0.f));
        system.setRow(2, QVector4D(orthoForward, 0.f));
        system.setRow(3, QVector4D(0.f, 0.f, 0.f, 1.f));
        bool invertible = false;
        const QMatrix4x4 inverse = system.inverted(&invertible);
        if (!invertible)
            return near;
        return inverse.map(QVector3D(float(px) - r0.w(), float(py) - r1.w(),
                                     QVector3D::dotProduct(orthoForward, near)));
    }

    // Unit vector from `at` toward the viewer.
    QVector3D toEye(const QVector3D &at) const
    {
        return ortho ? -orthoForward : (eye() - at).normalized();
    }

    // Direction of the ray from the eye through an overlay point.
    QVector3D ray(QPointF overlay) const
    {
        if (hasView) {
            // The ray is where the planes "x/w = px" and "y/w = py" meet; it points the way w grows.
            const double px = overlay.x() / scale;
            const double py = overlay.y() / scale;
            const QVector4D r3 = view.row(3);
            const QVector4D a = view.row(0) - r3 * float(px);
            const QVector4D b = view.row(1) - r3 * float(py);
            QVector3D dir = QVector3D::crossProduct(a.toVector3D(), b.toVector3D());
            const QVector3D deeper = ortho ? view.row(2).toVector3D() : r3.toVector3D();
            if (QVector3D::dotProduct(deeper, dir) < 0.f)
                dir = -dir;
            return dir;
        }
        const QVector3D onCanvas(float(overlay.x() / scale), float(overlay.y() / scale), 0.f);
        return onCanvas - eye();
    }
};

Space spaceFor(const Pose &pose, double scale, const View &view = {})
{
    Space s;
    s.d = std::max(1.0, pose.pose3d.perspective);
    s.canvas = pose.canvas;
    s.scale = scale;
    if (view.valid) {
        // An affine parent slides, scales and spins the clip within its plane: fold it into the
        // view, so the gizmo works in the clip's own space and the pointer needs no unparenting.
        s.hasView = true;
        s.view = view.worldToCanvas;
        if (!pose.parent.isIdentity())
            s.view = s.view * worldParentFromAffine(pose.parent, pose.canvas);
        s.ortho = s.view.row(3).toVector3D().lengthSquared() < 1e-12f;
        if (s.ortho)
            s.orthoForward = s.ray(QPointF()).normalized();
        else
            s.viewEye = eyeOf(s.view);
        s.toWorld = pose.parent.isIdentity() ? pose.parentWorld : worldParentFromAffine(pose.parent, pose.canvas);
        s.parentInverse = s.toWorld.inverted();
        if (view.hasAxes) {
            s.hasScreen = true;
            s.screen[0] = view.right;
            s.screen[1] = view.down;
            s.screen[2] = view.forward;
        }
        return s;
    }
    s.parent = pose.parent;
    return s;
}

// The anchor: where the rotations turn, and where the handles stand.
QVector3D originOf(const Pose &pose)
{
    return pose.pose3d.pivot(pose.rect);
}

// The same order the renderer applies: X, then Y, then the in-plane spin.
QMatrix4x4 rotationOf(const Pose &pose)
{
    QMatrix4x4 m;
    m.rotate(float(pose.pose3d.rotationX), 1.f, 0.f, 0.f);
    m.rotate(float(pose.pose3d.rotationY), 0.f, 1.f, 0.f);
    m.rotate(float(pose.rotation), 0.f, 0.f, 1.f);
    return m;
}

QVector3D basis(int axis)
{
    return QVector3D(axis == 0 ? 1.f : 0.f, axis == 1 ? 1.f : 0.f, axis == 2 ? 1.f : 0.f);
}

QVector3D axisFor(const Pose &pose, const Space &s, Tool tool, Orientation orientation, int axis)
{
    // Scaling is always along the clip's own edges: a flat clip has nothing to stretch along a
    // world or screen axis without shearing.
    if (orientation == Orientation::Local || tool == Tool::Scale)
        return rotationOf(pose).mapVector(basis(axis)).normalized();
    // The folded parent makes the gizmo's space the clip's own, so a world or screen direction
    // goes back through the parent to point the same way on screen.
    const QVector3D world = orientation == Orientation::View && s.hasScreen ? s.screen[axis] : basis(axis);
    return s.hasView ? s.parentInverse.mapVector(world).normalized() : world;
}

// World px in one px along `dir` (a unit vector) of the folded space.
double stretch(const Space &s, const QVector3D &dir)
{
    return std::max(1e-6, double(s.toWorld.mapVector(dir).length()));
}

// How square to the plane of the unit vectors u and v `dir` is: 1 along its normal, 0 in the plane.
double facingPlane(const Space &s, const QVector3D &u, const QVector3D &v, const QVector3D &dir)
{
    const QVector3D normal = QVector3D::crossProduct(s.toWorld.mapVector(u), s.toWorld.mapVector(v)).normalized();
    return std::abs(QVector3D::dotProduct(s.toWorld.mapVector(dir).normalized(), normal));
}

// Two unit vectors spanning the plane a turn about `axis` runs in.
void ringBasis(const QVector3D &axis, QVector3D *u, QVector3D *v)
{
    *u = QVector3D::crossProduct(axis, std::abs(axis.x()) < 0.9f ? basis(0) : basis(1)).normalized();
    *v = QVector3D::crossProduct(axis, *u);
}

// Overlay px per world px at the origin, so handles keep their on-screen size at any depth and
// under any parent scale.
double magnification(const Space &s, const QVector3D &origin, QPointF screenOrigin, double scale)
{
    double magnify = s.hasView ? 0.0 : scale / s.w(origin);
    if (s.hasView) {
        // The longest of the three axes on screen: whichever way the view looks, at least one of
        // them lies close to the screen plane.
        for (int axis = 0; axis < 3; ++axis) {
            QPointF step;
            if (s.project(origin + basis(axis), &step))
                magnify = std::max(magnify, QLineF(screenOrigin, step).length() / stretch(s, basis(axis)));
        }
        magnify = std::max(1e-6, magnify);
    } else if (!s.parent.isIdentity()) {
        QPointF step;
        if (s.project(origin + QVector3D(1.f, 0.f, 0.f), &step))
            magnify = std::max(1e-6, QLineF(screenOrigin, step).length());
    }
    return magnify;
}

QString idFor(int axis)
{
    return axis == 0 ? QStringLiteral("x") : axis == 1 ? QStringLiteral("y") : QStringLiteral("z");
}

int axisFromId(const QString &id)
{
    return id == QLatin1String("x") ? 0 : id == QLatin1String("y") ? 1 : id == QLatin1String("z") ? 2 : -1;
}

QPointF unit(QPointF v)
{
    const double len = std::hypot(v.x(), v.y());
    return len > 1e-9 ? v / len : QPointF(1, 0);
}

QPolygonF arrowHead(QPointF tip, QPointF dir, double size)
{
    const QPointF perp(-dir.y(), dir.x());
    return QPolygonF({tip + dir * kHeadLength * size, tip + perp * kHeadHalfWidth * size,
                      tip - perp * kHeadHalfWidth * size, tip + dir * kHeadLength * size});
}

QPolygonF square(QPointF centre, QPointF dir, double size)
{
    const QPointF a = dir * kSquareHalf * size;
    const QPointF b = QPointF(-dir.y(), dir.x()) * kSquareHalf * size;
    return QPolygonF({centre + a + b, centre - a + b, centre - a - b, centre + a - b, centre + a + b});
}

QPolygonF circle(QPointF centre, double radius)
{
    QPolygonF out;
    for (int i = 0; i <= 48; ++i) {
        const double t = 2.0 * std::numbers::pi * i / 48;
        out << centre + QPointF(std::cos(t), std::sin(t)) * radius;
    }
    return out;
}

// Closest point on the line origin + t*axis to the eye ray through `overlay`, as t. False when
// the two are nearly parallel, so the drag cannot be read off the line.
bool lineParam(const Space &s, const QVector3D &origin, const QVector3D &axis, QPointF overlay,
               double *t)
{
    // Which point is closest depends on the parent's stretch; where it lies along the axis does not.
    const QVector3D along = s.toWorld.mapVector(axis);
    const QVector3D r = s.toWorld.mapVector(s.ray(overlay));
    const QVector3D w0 = s.toWorld.mapVector(origin - s.rayOrigin(overlay, origin));
    const double a = QVector3D::dotProduct(along, along);
    const double b = QVector3D::dotProduct(along, r);
    const double c = QVector3D::dotProduct(r, r);
    const double dd = QVector3D::dotProduct(along, w0);
    const double e = QVector3D::dotProduct(r, w0);
    const double denom = a * c - b * b;
    if (denom < 1e-4 * a * c)
        return false;
    *t = (b * e - c * dd) / denom;
    return true;
}

double wrapNear(double v, double nearest)
{
    return v + 360.0 * std::round((nearest - v) / 360.0);
}

double segmentDistance(QPointF p, QPointF a, QPointF b)
{
    const QPointF ab = b - a;
    const double len2 = ab.x() * ab.x() + ab.y() * ab.y();
    const double t = len2 > 0 ? std::clamp(QPointF::dotProduct(p - a, ab) / len2, 0.0, 1.0) : 0.0;
    const QPointF q = a + ab * t;
    return std::hypot(p.x() - q.x(), p.y() - q.y());
}

double polylineDistance(QPointF p, const QPolygonF &line)
{
    double best = std::numeric_limits<double>::infinity();
    for (int i = 1; i < line.size(); ++i)
        best = std::min(best, segmentDistance(p, line.at(i - 1), line.at(i)));
    return best;
}

} // namespace

Pose pivotedAt(const Pose &pose, const QVector3D &local)
{
    const QVector3D d = local - pose.pose3d.anchorIn(pose.rect);
    const QVector3D shift = rotationOf(pose).mapVector(d) - d;
    Pose out = pose;
    out.rect.translate(shift.x(), shift.y());
    out.pose3d.positionZ += shift.z();
    out.pose3d.hasAnchorX = out.pose3d.hasAnchorY = true;
    out.pose3d.anchorX = local.x();
    out.pose3d.anchorY = local.y();
    out.pose3d.anchorZ = local.z();
    return out;
}

Pose anchoredLike(const Pose &pivoted, const Pose &original)
{
    const QVector3D d = pivoted.pose3d.anchorIn(pivoted.rect) - original.pose3d.anchorIn(original.rect);
    const QVector3D shift = rotationOf(pivoted).mapVector(d) - d;
    Pose out = pivoted;
    out.rect.translate(-shift.x(), -shift.y());
    out.pose3d.positionZ -= shift.z();
    out.pose3d.hasAnchorX = original.pose3d.hasAnchorX;
    out.pose3d.hasAnchorY = original.pose3d.hasAnchorY;
    out.pose3d.anchorX = original.pose3d.anchorX;
    out.pose3d.anchorY = original.pose3d.anchorY;
    out.pose3d.anchorZ = original.pose3d.anchorZ;
    return out;
}

Tool toolFromString(const QString &name)
{
    if (name == QLatin1String("rotate"))
        return Tool::Rotate;
    if (name == QLatin1String("scale"))
        return Tool::Scale;
    return Tool::Move;
}

Orientation orientationFromString(const QString &name)
{
    if (name == QLatin1String("local"))
        return Orientation::Local;
    return name == QLatin1String("view") ? Orientation::View : Orientation::World;
}

Geometry geometry(const Pose &pose, Tool tool, Orientation orientation, double scale, double size,
                  const View &view)
{
    Geometry g;
    if (view.valid && !pose.parent.isAffine())
        return g;
    const Space s = spaceFor(pose, scale, view);
    const QVector3D origin = originOf(pose);
    if (!s.project(origin, &g.origin))
        return g;
    g.valid = true;
    const double magnify = magnification(s, origin, g.origin, scale);

    if (tool == Tool::Rotate) {
        const QVector3D toEye = s.toWorld.mapVector(s.toEye(origin));
        for (int axis = 0; axis < 3; ++axis) {
            const QVector3D a = axisFor(pose, s, tool, orientation, axis);
            QVector3D u;
            QVector3D v;
            ringBasis(a, &u, &v);
            const double radius = kRingRadius * size / (magnify * std::max(stretch(s, u), stretch(s, v)));
            Handle h;
            h.id = idFor(axis);
            h.axis = axis;
            h.kind = HandleKind::Ring;
            QPolygonF run;
            bool runFront = true;
            for (int i = 0; i <= kRingSegments; ++i) {
                const double t = 2.0 * std::numbers::pi * i / kRingSegments;
                const QVector3D offset = (u * float(std::cos(t)) + v * float(std::sin(t))) * float(radius);
                QPointF p;
                const bool visible = s.project(origin + offset, &p);
                const bool front = QVector3D::dotProduct(s.toWorld.mapVector(offset), toEye) >= 0.f;
                if (!visible || (front != runFront && !run.isEmpty())) {
                    if (visible)
                        run << p; // share the joint so the two halves meet
                    if (run.size() > 1)
                        (runFront ? h.front : h.back) << run;
                    run.clear();
                }
                if (visible) {
                    run << p;
                    runFront = front;
                }
            }
            if (run.size() > 1)
                (runFront ? h.front : h.back) << run;
            g.handles << h;
        }
        return g;
    }

    const double length = kArrowLength * size / magnify;
    const int axes = tool == Tool::Scale ? 2 : 3;
    for (int axis = 0; axis < axes; ++axis) {
        const QVector3D a = axisFor(pose, s, tool, orientation, axis);
        Handle h;
        h.id = idFor(axis);
        h.axis = axis;
        QPointF tip;
        const bool visible = s.project(origin + a * float(length / stretch(s, a)), &tip);
        const double screenLength = visible ? QLineF(g.origin, tip).length() : 0.0;
        if (screenLength < kArrowLength * size * 0.3) {
            // Pointing (nearly) at the viewer: nothing to follow on screen.
            if (tool == Tool::Scale)
                continue;
            h.kind = HandleKind::Dolly;
            h.front << circle(g.origin, kDollyRadius * size);
            g.handles << h;
            continue;
        }
        const QPointF dir = unit(tip - g.origin);
        h.alpha = handleAlpha(std::abs(double(QVector3D::dotProduct(
            s.toWorld.mapVector(a).normalized(), s.toWorld.mapVector(s.toEye(origin)).normalized()))));
        h.kind = tool == Tool::Scale ? HandleKind::Scale : HandleKind::Arrow;
        h.front << QPolygonF({g.origin, tip});
        h.head = tool == Tool::Scale ? square(tip, dir, size) : arrowHead(tip, dir, size);
        g.handles << h;
    }

    if (tool == Tool::Scale) {
        const QVector3D diag =
            (axisFor(pose, s, tool, orientation, 0) + axisFor(pose, s, tool, orientation, 1)).normalized();
        QPointF p;
        if (s.project(origin + diag * float(length * 0.55 / stretch(s, diag)), &p)) {
            Handle h;
            h.id = QStringLiteral("xy");
            h.kind = HandleKind::Uniform;
            h.head = square(p, unit(p - g.origin), size * 1.2);
            g.handles << h;
        }
    }
    return g;
}

double handleAlpha(double facing)
{
    return std::clamp((kFadeEnd - facing) / (kFadeEnd - kFadeStart), 0.0, 1.0);
}

double snapToStep(double value, double step)
{
    return step > 0.0 ? std::round(value / step) * step : value;
}

QList<LockGuide> lockGuides(const Pose &pose, Tool tool, Orientation orientation, double scale,
                         int lockAxis, bool lockPlane, const View &view)
{
    QList<LockGuide> out;
    if (lockAxis < 0 || lockAxis > 2 || (view.valid && !pose.parent.isAffine()))
        return out;
    const Space s = spaceFor(pose, scale, view);
    const QVector3D origin = originOf(pose);
    QPointF screenOrigin;
    if (!s.project(origin, &screenOrigin))
        return out;
    const double length = kArrowLength / magnification(s, origin, screenOrigin, scale);
    for (int axis = 0; axis < 3; ++axis) {
        if (lockPlane ? axis == lockAxis : axis != lockAxis)
            continue;
        const QVector3D a = axisFor(pose, s, tool, orientation, axis);
        QPointF tip;
        if (s.project(origin + a * float(length / stretch(s, a)), &tip)
            && QLineF(screenOrigin, tip).length() > 1.0)
            out.append({axis, QLineF(screenOrigin, tip)});
    }
    return out;
}

QString pick(const Geometry &geometry, QPointF point, double tolerance)
{
    QString best;
    double bestDistance = tolerance;
    for (const Handle &h : geometry.handles) {
        if (h.alpha < kPickableAlpha)
            continue;
        double distance = std::numeric_limits<double>::infinity();
        for (const QPolygonF &line : h.front)
            distance = std::min(distance, polylineDistance(point, line));
        for (const QPolygonF &line : h.back)
            distance = std::min(distance, polylineDistance(point, line));
        if (!h.head.isEmpty()) {
            distance = h.head.containsPoint(point, Qt::OddEvenFill)
                           ? 0.0
                           : std::min(distance, polylineDistance(point, h.head));
        }
        if (h.kind == HandleKind::Dolly && !h.front.isEmpty()
            && h.front.first().containsPoint(point, Qt::OddEvenFill)) {
            distance = 0.0;
        }
        if (distance <= bestDistance) {
            bestDistance = distance;
            best = h.id;
        }
    }
    return best;
}

void eulerFromMatrix(const QMatrix4x4 &r, double nearest[3], double out[3])
{
    constexpr double toDeg = 180.0 / std::numbers::pi;
    const double sb = std::clamp(double(r(0, 2)), -1.0, 1.0);
    double cand[2][3];
    if (std::abs(sb) > 0.99999) {
        // Gimbal lock: X and the spin turn about the same axis. Keep X, fold the rest into the spin.
        const double a = nearest[0];
        const double b = sb > 0 ? 90.0 : -90.0;
        const double sum = std::atan2(double(r(1, 0)), double(r(1, 1))) * toDeg;
        const double c = sb > 0 ? sum - a : sum + a;
        cand[0][0] = cand[1][0] = a;
        cand[0][1] = cand[1][1] = b;
        cand[0][2] = cand[1][2] = c;
    } else {
        const double a = std::atan2(-double(r(1, 2)), double(r(2, 2))) * toDeg;
        const double b = std::asin(sb) * toDeg;
        const double c = std::atan2(-double(r(0, 1)), double(r(0, 0))) * toDeg;
        cand[0][0] = a;
        cand[0][1] = b;
        cand[0][2] = c;
        // The same rotation reached the other way round.
        cand[1][0] = a + 180.0;
        cand[1][1] = 180.0 - b;
        cand[1][2] = c + 180.0;
    }
    double bestCost = std::numeric_limits<double>::infinity();
    for (auto &c : cand) {
        double cost = 0.0;
        for (int i = 0; i < 3; ++i) {
            c[i] = wrapNear(c[i], nearest[i]);
            cost += std::abs(c[i] - nearest[i]);
        }
        if (cost < bestCost) {
            bestCost = cost;
            std::copy(c, c + 3, out);
        }
    }
}

DragResult drag(const Pose &start, Tool tool, Orientation orientation, const QString &handle,
                QPointF press, QPointF now, bool snap, double scale, const View &view, double moveStep, double rotateStep,
                const DragExtras &extras)
{
    DragResult result;
    result.pose = start;
    if (view.valid && !start.parent.isAffine())
        return result;
    if (!view.valid && !start.parent.isIdentity()) {
        // Solve in the clip's own space: pointer back through the parent, gizmo without it.
        const Space parented = spaceFor(start, scale);
        Pose own = start;
        own.parent = QTransform();
        result = drag(own, tool, orientation, handle, parented.unparent(press),
                      parented.unparent(now), snap, scale, {}, moveStep, rotateStep, extras);
        result.pose.parent = start.parent;
        return result;
    }
    const bool locked = extras.lockAxis >= 0 && extras.lockAxis <= 2;
    if (locked && extras.orientation)
        orientation = *extras.orientation;
    const Space s = spaceFor(start, scale, view);
    const QVector3D origin = originOf(start);
    const double d = s.d;

    if (tool == Tool::Scale) {
        bool uniform = handle == QLatin1String("xy");
        int axis = axisFromId(handle);
        if (locked) {
            if (extras.lockPlane) {
                uniform = extras.lockAxis == 2;
                axis = uniform ? -1 : (extras.lockAxis == 0 ? 1 : 0);
            } else if (extras.lockAxis < 2) {
                uniform = false;
                axis = extras.lockAxis;
            } else {
                return result;
            }
        }
        if (!uniform && axis < 0)
            return result;
        double factor = 1.0;
        if (extras.typed) {
            factor = *extras.typed;
        } else {
            const QVector3D a = uniform ? (axisFor(start, s, tool, orientation, 0)
                                           + axisFor(start, s, tool, orientation, 1)).normalized()
                                        : axisFor(start, s, tool, orientation, axis);
            double t0 = 0.0;
            double t1 = 0.0;
            if (lineParam(s, origin, a, press, &t0) && lineParam(s, origin, a, now, &t1)
                && std::abs(t0) > 1e-3) {
                factor = t1 / t0;
            } else {
                factor = 1.0 - (now.y() - press.y()) / 100.0;
            }
            if (snap)
                factor = snapToStep(factor, extras.scaleStep);
        }
        factor = std::max(0.01, factor);
        result.amount = factor;
        QSizeF size = start.rect.size();
        if (uniform || axis == 0)
            size.setWidth(std::max(1.0, size.width() * factor));
        if (uniform || axis == 1)
            size.setHeight(std::max(1.0, size.height() * factor));
        const QPointF c = start.rect.center();
        result.pose.rect = QRectF(c.x() - size.width() * 0.5, c.y() - size.height() * 0.5,
                                  size.width(), size.height());
        result.uniformFactor = uniform ? factor : 1.0;
        return result;
    }

    const int axis = locked ? extras.lockAxis : axisFromId(handle);
    if (axis < 0)
        return result;
    const QVector3D a = axisFor(start, s, tool, orientation, axis);

    if (tool == Tool::Move) {
        QVector3D moved = origin;
        if (locked && extras.lockPlane) {
            // Both in-plane axes move freely: the pointer's travel on the plane through the origin.
            const int u = axis == 0 ? 1 : 0;
            const int v = axis == 2 ? 1 : 2;
            const QVector3D au = axisFor(start, s, tool, orientation, u);
            const QVector3D av = axisFor(start, s, tool, orientation, v);
            const QVector3D normal = QVector3D::crossProduct(au, av);
            const auto hit = [&](QPointF at) {
                const QVector3D r = s.ray(at);
                const QVector3D from = s.rayOrigin(at, origin);
                return from + r * (QVector3D::dotProduct(origin - from, normal) / QVector3D::dotProduct(r, normal));
            };
            if (facingPlane(s, au, av, s.ray(press)) < kPlaneEdgeOn || facingPlane(s, au, av, s.ray(now)) < kPlaneEdgeOn)
                return result;
            const QVector3D travel = hit(now) - hit(press);
            // World axes seen through a parent that stretches are not square to each other.
            const double skew = QVector3D::dotProduct(au, av);
            const double alongU = QVector3D::dotProduct(travel, au);
            const double alongV = QVector3D::dotProduct(travel, av);
            double du = (alongU - skew * alongV) / (1.0 - skew * skew);
            double dv = (alongV - skew * alongU) / (1.0 - skew * skew);
            if (extras.typed) {
                du = *extras.typed;
                dv = 0.0;
            } else if (snap) {
                du = snapToStep(du, moveStep);
                dv = snapToStep(dv, moveStep);
            }
            moved = origin + au * float(du) + av * float(dv);
            result.amount = du;
            result.amount2 = dv;
        } else {
            double delta = 0.0;
            double t0 = 0.0;
            double t1 = 0.0;
            const Geometry g = geometry(start, tool, orientation, scale, 1.0, view);
            const QString id = idFor(axis);
            const bool dolly = std::any_of(g.handles.cbegin(), g.handles.cend(), [&](const Handle &h) {
                return h.id == id && h.kind == HandleKind::Dolly;
            });
            if (extras.typed) {
                delta = *extras.typed;
            } else {
                if (!dolly && lineParam(s, origin, a, press, &t0) && lineParam(s, origin, a, now, &t1)) {
                    delta = t1 - t0;
                } else {
                    // 300 px of vertical drag moves one perspective distance; down comes toward the viewer.
                    const QVector3D away = s.toWorld.mapVector(a);
                    const double distance = s.ortho ? 1000.0
                                            : s.hasView ? double(s.toWorld.mapVector(s.eye() - origin).length()) : d;
                    const double reach = std::max(1.0, distance / stretch(s, a));
                    delta = (now.y() - press.y()) * reach / 300.0 * (away.z() >= 0.f ? -1.0 : 1.0);
                }
                if (snap)
                    delta = snapToStep(delta, moveStep);
            }
            moved = origin + a * float(delta);
            result.amount = delta;
        }
        // Stop short of the eye, where the clip would vanish. A view's eye can be anywhere, and the
        // clip is free to pass it.
        const double maxZ = d * 0.8;
        if (!s.hasView && moved.z() < -maxZ && std::abs(a.z()) > 1e-6f) {
            const double back = (moved.z() + maxZ) / a.z();
            moved -= a * float(back);
        }
        result.pose.rect = start.rect.translated(double(moved.x() - origin.x()), double(moved.y() - origin.y()));
        result.pose.pose3d.positionZ = start.pose3d.positionZ + double(moved.z() - origin.z());
        return result;
    }

    // Rotate about `a` through the anchor, by the angle the pointer sweeps on the ring's
    // plane. World, view and local all come to Rot(a)·R0: a local axis is R0 applied to a basis axis.
    double degrees = 0.0;
    if (extras.typed) {
        degrees = *extras.typed;
    } else {
        const QVector3D r0 = s.ray(press);
        const QVector3D r1 = s.ray(now);
        QVector3D u;
        QVector3D v;
        ringBasis(a, &u, &v);
        const double facing = facingPlane(s, u, v, r0);
        if (facing < 0.08) {
            // The ring is edge-on: its plane gives no angle, so read it off the drag along the line
            // it projects to. A +turn carries the ring's nearest point along a × toEye.
            const QVector3D along = QVector3D::crossProduct(a, s.toEye(origin));
            QPointF p0;
            QPointF p1;
            QPointF dir(1, 0);
            if (s.project(origin, &p0) && s.project(origin + along * 10.f, &p1))
                dir = unit(p1 - p0);
            degrees = QPointF::dotProduct(now - press, dir) * 0.5;
        } else {
            const auto hit = [&](const QVector3D &r, QPointF at) {
                const QVector3D from = s.rayOrigin(at, origin);
                const double t = QVector3D::dotProduct(origin - from, a) / QVector3D::dotProduct(r, a);
                return from + r * float(t) - origin;
            };
            const QVector3D v0 = hit(r0, press);
            const QVector3D v1 = hit(r1, now);
            degrees = std::atan2(double(QVector3D::dotProduct(a, QVector3D::crossProduct(v0, v1))),
                                 double(QVector3D::dotProduct(v0, v1)))
                      * 180.0 / std::numbers::pi;
        }
        if (snap)
            degrees = snapToStep(degrees, rotateStep);
    }
    result.amount = degrees;
    QMatrix4x4 turn;
    turn.rotate(float(degrees), a);
    const QMatrix4x4 rotated = turn * rotationOf(start);
    double nearest[3] = {start.pose3d.rotationX, start.pose3d.rotationY, start.rotation};
    double angles[3];
    eulerFromMatrix(rotated, nearest, angles);
    result.pose.pose3d.rotationX = angles[0];
    result.pose.pose3d.rotationY = angles[1];
    result.pose.rotation = angles[2];
    return result;
}

QVector3D eyeOf(const QMatrix4x4 &m)
{
    // Solve rows 0, 1 and 3 of m·(p, 1) = 0 for p.
    QMatrix4x4 system;
    for (const int i : {0, 1}) {
        const QVector4D r = m.row(i);
        system.setRow(i, QVector4D(r.x(), r.y(), r.z(), 0.f));
    }
    const QVector4D r3 = m.row(3);
    system.setRow(2, QVector4D(r3.x(), r3.y(), r3.z(), 0.f));
    system.setRow(3, QVector4D(0.f, 0.f, 0.f, 1.f));
    bool invertible = false;
    const QMatrix4x4 inverse = system.inverted(&invertible);
    if (!invertible)
        return {};
    return inverse.mapVector(QVector3D(-m(0, 3), -m(1, 3), -m(3, 3)));
}

} // namespace drift::gizmo
