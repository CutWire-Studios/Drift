#include "engine/render3d/editor/EditorOverlay.h"

#include <QVector4D>

#include <algorithm>
#include <cmath>

namespace drift {

namespace {

const QColor kGrid(255, 255, 255, 18);
const QColor kAxisX(235, 80, 80, 140);
const QColor kAxisY(110, 205, 110, 140);
const QColor kAxisZ(80, 130, 235, 140);
const QColor kStage(255, 255, 255, 115);
const QColor kCamera(225, 225, 225, 220);
const QColor kCameraRays(225, 225, 225, 70);
const QColor kSelected(255, 160, 50, 235);
const QColor kProjection(255, 160, 50, 170);
const QColor kModelBox(80, 160, 255, 200);

void addLine(QList<EditorLine> &out, const QVector3D &a, const QVector3D &b, const QColor &color,
             float width, bool under = false)
{
    out.append(EditorLine{a, b, color, width, under});
}

void addLoop(QList<EditorLine> &out, const QList<QVector3D> &points, const QColor &color, float width)
{
    for (int i = 0; i < points.size(); ++i)
        addLine(out, points.at(i), points.at((i + 1) % points.size()), color, width);
}

void addDashed(QList<EditorLine> &out, const QVector3D &a, const QVector3D &b, const QColor &color,
               float width, float dash)
{
    const float length = (b - a).length();
    if (length <= 0.f || dash <= 0.f)
        return;
    const int pieces = std::clamp(int(length / dash), 1, 64);
    for (int i = 0; i < pieces; i += 2)
        addLine(out, a + (b - a) * (float(i) / float(pieces)), a + (b - a) * (float(i + 1) / float(pieces)), color, width);
}

void addCircle(QList<EditorLine> &out, const QVector3D &centre, const QVector3D &u, const QVector3D &v,
               float radius, const QColor &color, float width, int segments = 32)
{
    for (int i = 0; i < segments; ++i) {
        const double a0 = 2.0 * M_PI * i / segments;
        const double a1 = 2.0 * M_PI * (i + 1) / segments;
        addLine(out, centre + (u * float(std::cos(a0)) + v * float(std::sin(a0))) * radius,
                centre + (u * float(std::cos(a1)) + v * float(std::sin(a1))) * radius, color, width);
    }
}

void addBox(QList<EditorLine> &out, const BoxGuide &box, const QColor &color, float width)
{
    const auto corner = [&](int i) {
        return box.toWorld.map(QVector3D((i & 1) ? box.max.x() : box.min.x(), (i & 2) ? box.max.y() : box.min.y(),
                                         (i & 4) ? box.max.z() : box.min.z()));
    };
    for (int i = 0; i < 8; ++i) {
        for (const int bit : {1, 2, 4}) {
            if (!(i & bit))
                addLine(out, corner(i), corner(i | bit), color, width);
        }
    }
}

// Two unit vectors spanning the plane square to `axis`.
void planeBasis(const QVector3D &axis, QVector3D *u, QVector3D *v)
{
    const QVector3D helper = std::abs(axis.y()) < 0.9f ? QVector3D(0.f, 1.f, 0.f) : QVector3D(1.f, 0.f, 0.f);
    *u = QVector3D::crossProduct(axis, helper).normalized();
    *v = QVector3D::crossProduct(axis, *u).normalized();
}

// A grid step near a tenth of the canvas height, rounded to 1, 2 or 5 times a power of ten.
double gridStep(double height)
{
    const double raw = std::max(1.0, height / 10.0);
    const double base = std::pow(10.0, std::floor(std::log10(raw)));
    for (const double m : {1.0, 2.0, 5.0, 10.0}) {
        if (base * m >= raw)
            return base * m;
    }
    return base * 10.0;
}

} // namespace

QList<EditorLine> buildEditorOverlay(const EditorOverlayInput &input)
{
    QList<EditorLine> out;
    const double w = input.canvas.width();
    const double h = input.canvas.height();
    if (w <= 0.0 || h <= 0.0)
        return out;

    // The floor: the plane level with the canvas's bottom edge, its lines on multiples of the step
    // from the world origin and reaching well past the canvas either way.
    const float floorY = float(h);
    const double step = input.gridSize > 0.0 ? std::max(4.0, input.gridSize) : gridStep(h);
    const int count = int(std::ceil(std::max(w, h) * 2.0 / step));
    const float reach = float(count * step);
    for (int i = -count; input.showGrid && i <= count; ++i) {
        const float at = float(i * step);
        addLine(out, {at, floorY, -reach}, {at, floorY, reach}, kGrid, 1.f, true);
        addLine(out, {-reach, floorY, at}, {reach, floorY, at}, kGrid, 1.f, true);
    }
    // The world axes, through the origin at the canvas's top-left corner.
    addLine(out, {-reach, 0.f, 0.f}, {reach, 0.f, 0.f}, kAxisX, 1.5f, true);
    addLine(out, {0.f, -reach, 0.f}, {0.f, reach, 0.f}, kAxisY, 1.5f, true);
    addLine(out, {0.f, 0.f, -reach}, {0.f, 0.f, reach}, kAxisZ, 1.5f, true);

    // The stage: what an unmoved camera frames, at z = 0.
    const float hw = float(w * 0.5);
    const float hh = float(h * 0.5);
    addLoop(out, {{0.f, 0.f, 0.f}, {float(w), 0.f, 0.f}, {float(w), float(h), 0.f}, {0.f, float(h), 0.f}}, kStage,
            1.5f);

    if (input.cameraActive) {
        const QMatrix4x4 c = sceneCameraWorld(input.camera);
        const float d = float(std::max(1.0, input.camera.zoom));
        const QVector3D eye = sceneCameraEye(input.camera);
        // The frame it sees: its focal plane, which an unmoved camera lays exactly on the stage.
        const QList<QVector3D> focal{c.map({-hw, -hh, d}), c.map({hw, -hh, d}),
                                     c.map({hw, hh, d}), c.map({-hw, hh, d})};
        const QColor body = input.cameraSelected ? kSelected : kCamera;
        for (const QVector3D &corner : focal)
            addLine(out, eye, corner, kCameraRays, 1.f);
        addLoop(out, focal, body, input.cameraSelected ? 2.f : 1.5f);

        // A Blender-style body: a short pyramid from the eye, with a triangle marking its top.
        const float t = 0.15f;
        const float bz = d * t;
        const QList<QVector3D> near{c.map({-hw * t, -hh * t, bz}), c.map({hw * t, -hh * t, bz}),
                                    c.map({hw * t, hh * t, bz}), c.map({-hw * t, hh * t, bz})};
        for (const QVector3D &corner : near)
            addLine(out, eye, corner, body, 2.f);
        addLoop(out, near, body, 2.f);
        addLoop(out,
                {c.map({-hw * t * 0.5f, -hh * t * 1.1f, bz}), c.map({hw * t * 0.5f, -hh * t * 1.1f, bz}),
                 c.map({0.f, -hh * t * 1.6f, bz})},
                body, 2.f);

        // Where the camera's frame lands on the selected clip's plane.
        if (input.hasSelectedQuad) {
            QList<QVector3D> hits;
            for (const QVector3D &corner : focal) {
                QVector3D hit;
                if (!rayHitsQuadPlane(eye, corner, input.selectedQuad, &hit))
                    break;
                hits.append(hit);
            }
            if (hits.size() == 4)
                addLoop(out, hits, kProjection, 1.5f);
        }
    }

    for (const FrustumGuide &f : input.frustums) {
        const QVector3D toTarget = f.target - f.eye;
        const float focus = toTarget.length();
        if (focus < 1e-3f || !(f.fov > 1e-4) || f.fov > 3.1)
            continue;
        const QVector3D forward = toTarget / focus;
        QVector3D right = QVector3D::crossProduct(forward, f.up);
        if (right.lengthSquared() < 1e-12f)
            continue;
        right.normalize();
        const QVector3D up = QVector3D::crossProduct(right, forward);
        // The far plane can sit at 1e5; the frame drawn is the one at the target, capped by it.
        const float farReach = float(std::min(double(focus), f.farPlane));
        const float halfH = farReach * float(std::tan(f.fov * 0.5));
        const float halfW = halfH * float(f.aspect);
        const auto plane = [&](float distance, float scale) {
            const QVector3D c = f.eye + forward * distance;
            const QVector3D r = right * halfW * scale;
            const QVector3D u = up * halfH * scale;
            return QList<QVector3D>{c - r - u, c + r - u, c + r + u, c - r + u};
        };
        const QColor body = f.selected ? kSelected : kCamera;
        const QList<QVector3D> frame = plane(farReach, 1.f);
        for (const QVector3D &corner : frame)
            addLine(out, f.eye, corner, kCameraRays, 1.f);
        addLoop(out, frame, body, f.selected ? 2.f : 1.5f);
        const float t = 0.15f;
        const QList<QVector3D> nearFrame = plane(farReach * t, t);
        for (const QVector3D &corner : nearFrame)
            addLine(out, f.eye, corner, body, 2.f);
        addLoop(out, nearFrame, body, 2.f);
        const QVector3D top = f.eye + forward * farReach * t + up * halfH * t * 1.6f;
        addLoop(out,
                {f.eye + forward * farReach * t + up * halfH * t * 1.1f - right * halfW * t * 0.5f,
                 f.eye + forward * farReach * t + up * halfH * t * 1.1f + right * halfW * t * 0.5f, top},
                body, 2.f);
    }

    if (input.hasSelectedModel)
        addBox(out, {input.selectedModel, input.selectedModelMin, input.selectedModelMax}, kModelBox, 1.5f);
    for (const BoxGuide &box : input.nodeBoxes)
        addBox(out, box, input.nodeColor.isValid() ? input.nodeColor : kSelected, 2.f);
    return out;
}

void addLightGuides(QList<EditorLine> &out, const QList<LightGuide> &lights, const QVector3D &eye,
                    bool selected)
{
    const float width = selected ? 2.f : 1.5f;
    for (const LightGuide &light : lights) {
        QColor color = light.color;
        color.setAlpha(selected ? 235 : 150);
        QColor faint = color;
        faint.setAlpha(selected ? 150 : 90);

        const QVector3D at = light.position;
        // A ring that faces the viewer and keeps about the same size on screen, as Blender's does.
        QVector3D toEye = eye - at;
        const float distance = toEye.length();
        if (distance < 1e-3f)
            continue;
        toEye /= distance;
        QVector3D u;
        QVector3D v;
        planeBasis(toEye, &u, &v);
        const float ring = distance * 0.018f;
        addCircle(out, at, u, v, ring, color, width);
        addCircle(out, at, u, v, ring * 0.3f, color, width, 12);

        if (light.hasDrop) {
            addDashed(out, at, light.drop, faint, 1.f, ring * 0.6f);
            QVector3D bu;
            QVector3D bv;
            planeBasis(light.dropNormal, &bu, &bv);
            addLine(out, light.drop - bu * ring * 0.5f, light.drop + bu * ring * 0.5f, faint, 1.f);
            addLine(out, light.drop - bv * ring * 0.5f, light.drop + bv * ring * 0.5f, faint, 1.f);
        }

        if (!light.spot)
            continue;
        const QVector3D axisVector = light.aim - at;
        const float length = axisVector.length();
        if (length < 1e-3f)
            continue;
        const QVector3D axis = axisVector / length;
        // Past about 75 degrees off the axis the cone's mouth runs off towards the horizon, so the
        // drawing stops widening there.
        const double half = std::min(light.cone * 0.5, 75.0) * M_PI / 180.0;
        const float mouth = length * float(std::tan(half));
        QVector3D cu;
        QVector3D cv;
        planeBasis(axis, &cu, &cv);
        addCircle(out, light.aim, cu, cv, mouth, color, width, 48);
        for (int i = 0; i < 8; ++i) {
            const double a = 2.0 * M_PI * i / 8;
            addLine(out, at, light.aim + (cu * float(std::cos(a)) + cv * float(std::sin(a))) * mouth, faint, 1.f);
        }
        addDashed(out, at, light.aim, color, 1.f, ring * 0.6f);
    }
}

bool clipEditorSegment(const QMatrix4x4 &viewProj, const QVector3D &a, const QVector3D &b,
                       QPointF *pa, QPointF *pb)
{
    QVector4D ha = viewProj.map(QVector4D(a, 1.f));
    QVector4D hb = viewProj.map(QVector4D(b, 1.f));
    // GL's near plane, z >= -w: whatever the renderer would clip, the guides clip too.
    const float da = ha.z() + ha.w();
    const float db = hb.z() + hb.w();
    if (da < 0.f && db < 0.f)
        return false;
    if (da < 0.f)
        ha = ha + (hb - ha) * (da / (da - db));
    else if (db < 0.f)
        hb = hb + (ha - hb) * (db / (db - da));
    if (ha.w() <= 1e-6f || hb.w() <= 1e-6f)
        return false;
    *pa = QPointF(ha.x() / ha.w(), ha.y() / ha.w());
    *pb = QPointF(hb.x() / hb.w(), hb.y() / hb.w());
    return true;
}

bool rayHitsQuadPlane(const QVector3D &eye, const QVector3D &through, const QMatrix4x4 &quad,
                      QVector3D *hit)
{
    const QVector3D origin = quad.map(QVector3D());
    const QVector3D normal = QVector3D::crossProduct(quad.mapVector(QVector3D(1.f, 0.f, 0.f)),
                                                     quad.mapVector(QVector3D(0.f, 1.f, 0.f)));
    const QVector3D dir = through - eye;
    const float denom = QVector3D::dotProduct(normal, dir);
    if (std::abs(denom) < 1e-9f * normal.length() * dir.length())
        return false;
    const float t = QVector3D::dotProduct(normal, origin - eye) / denom;
    if (t <= 0.f)
        return false;
    *hit = eye + dir * t;
    return true;
}

FocusPlaneGuide focusPlaneGuide(const SceneCamera3d &camera, double focusDistance, const QSizeF &canvas)
{
    const QMatrix4x4 c = sceneCameraWorld(camera);
    const float d = float(focusDistance);
    // The frame at the zoom is the canvas; at depth d it is that frame scaled by d / zoom.
    const float k = d / float(std::max(1.0, camera.zoom));
    const float hw = float(canvas.width() * 0.5) * k;
    const float hh = float(canvas.height() * 0.5) * k;
    return {{c.map({-hw, -hh, d}), c.map({hw, -hh, d}), c.map({hw, hh, d}), c.map({-hw, hh, d})},
            c.map({0.f, 0.f, d})};
}

double dragFocusDistance(const SceneCamera3d &camera, double startDistance, const QMatrix4x4 &view,
                         const QPointF &press, const QPointF &now, double minimum)
{
    const QMatrix4x4 c = sceneCameraWorld(camera);
    const QVector4D h = view.map(QVector4D(c.map(QVector3D(0.f, 0.f, float(startDistance))), 1.f));
    if (!(h.w() > 1e-6f))
        return startDistance;
    // Screen px per world px of a step along `v` from the handle (the derivative of x/w, y/w).
    const auto rate = [&](const QVector3D &v) {
        const QVector4D hv = view.map(QVector4D(c.mapVector(v), 0.f));
        const double w2 = double(h.w()) * double(h.w());
        return QPointF((double(hv.x()) * h.w() - double(h.x()) * hv.w()) / w2,
                       (double(hv.y()) * h.w() - double(h.y()) * hv.w()) / w2);
    };
    const QPointF along = rate({0.f, 0.f, 1.f});
    const QPointF right = rate({1.f, 0.f, 0.f});
    const QPointF down = rate({0.f, 1.f, 0.f});
    const double across = std::max(std::hypot(right.x(), right.y()), std::hypot(down.x(), down.y()));
    if (!(across > 0.0))
        return startDistance;
    const double length = std::hypot(along.x(), along.y());
    // Below a thousandth of the rate across, the axis's direction on screen is rounding noise.
    const QPointF direction = length > across * 1e-3 ? along / length : QPointF(0.0, -1.0);
    const double perPx = std::max(length, across * 0.25);
    const QPointF moved = now - press;
    const double next = startDistance + (moved.x() * direction.x() + moved.y() * direction.y()) / perPx;
    return std::max(next, minimum);
}

} // namespace drift
