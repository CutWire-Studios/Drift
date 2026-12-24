#include "engine/render3d/scene/SceneLights.h"

#include "core/edit/TimelineOps.h"
#include "core/project/Track.h"
#include "engine/compositor/layers/TransformLayer.h"
#include "engine/render3d/scene/EnvironmentMap.h"
#include "engine/render3d/scene/SceneCamera3d.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace drift {

namespace {

double trackValue(const KeyframeTrack<double> &track, TimeUs relative, double fallback)
{
    return track.isEmpty() ? fallback : track.evaluateAt(relative);
}

float linearFromSrgb(float c)
{
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

// The mean scale of an affine matrix.
float meanScale(const QMatrix4x4 &m)
{
    return float(std::cbrt(std::abs(m.determinant())));
}

// `light` moved by `m`. False when the matrix leaves it no direction.
bool moveLight(SceneLight &light, const QMatrix4x4 &m)
{
    const QVector3D dir = m.mapVector(light.dir);
    const float scale = meanScale(m);
    if (scale < 1e-6f || dir.length() < 1e-6f)
        return false;
    light.pos = m.map(light.pos);
    light.dir = dir.normalized();
    light.range *= scale;
    light.shadowArea *= scale;
    return true;
}

// The rotation in `m`, without its scale. The vertical axis is kept, so a slanted layer tilts the
// surroundings as it tilts an upright object. False when the matrix leaves it no axes.
bool rotationOf(const QMatrix4x4 &m, QMatrix4x4 *rotation)
{
    const QVector3D down = m.mapVector(QVector3D(0.f, 1.f, 0.f)).normalized();
    QVector3D away = m.mapVector(QVector3D(0.f, 0.f, 1.f));
    away = (away - down * QVector3D::dotProduct(away, down)).normalized();
    if (std::abs(m.determinant()) < 1e-12 || down.isNull() || away.isNull())
        return false;
    const QVector3D right = QVector3D::crossProduct(down, away) * (m.determinant() < 0.0 ? -1.f : 1.f);
    *rotation = QMatrix4x4(right.x(), down.x(), away.x(), 0.f, right.y(), down.y(), away.y(), 0.f, right.z(), down.z(),
                           away.z(), 0.f, 0.f, 0.f, 0.f, 1.f);
    return true;
}

double shownOpacity(const Clip &clip, TimeUs timelineUs)
{
    return std::clamp(trackValue(clip.opacity, timelineUs - clip.timelineStart, 1.0), 0.0, 1.0)
           * clip.fadeMultiplier(timelineUs);
}

double shownIntensity(const Clip &clip, TimeUs timelineUs)
{
    return std::clamp(trackValue(clip.light.intensity, timelineUs - clip.timelineStart, kDefaultLightIntensity), 0.0,
                      kMaxLightIntensity)
           * shownOpacity(clip, timelineUs);
}

} // namespace

LightRestPose lightRestPose(const QSizeF &projectSize)
{
    const float w = float(projectSize.width());
    const float h = float(projectSize.height());
    return {{0.25f * w, -0.25f * h, -h}, {0.5f * w, 0.5f * h, 0.f}};
}

QMatrix4x4 lightParentWorld(const TransformParent &parent)
{
    if (parent.in3d)
        return parent.world;
    return parent.hasParent ? worldParentFromAffine(parent.matrix, {}) : QMatrix4x4();
}

bool takesSceneLights(const Clip &clip)
{
    return clip.type == ClipType::Model3d || clip.type == ClipType::Procedural
           || (clip.type == ClipType::Text && clip.textStyle.solid3d.enabled);
}

SceneCamera3d lightPose(const Clip &clip, TimeUs timelineUs, const QSizeF &projectSize)
{
    const TimeUs relative = timelineUs - clip.timelineStart;
    const LightRestPose rest = lightRestPose(projectSize);
    SceneCamera3d pose;
    pose.positionX = trackValue(clip.positionX, relative, rest.position.x());
    pose.positionY = trackValue(clip.positionY, relative, rest.position.y());
    pose.positionZ = trackValue(clip.positionZ, relative, rest.position.z());
    pose.rotationX = trackValue(clip.rotationX, relative, 0.0);
    pose.rotationY = trackValue(clip.rotationY, relative, 0.0);
    pose.rotationZ = trackValue(clip.rotation, relative, 0.0);
    pose.aimAtTarget = clip.aimAtTarget;
    pose.targetX = trackValue(clip.anchorX, relative, rest.target.x());
    pose.targetY = trackValue(clip.anchorY, relative, rest.target.y());
    pose.targetZ = trackValue(clip.anchorZ, relative, rest.target.z());
    return pose;
}

ClipLight lightFromClip(const Clip &clip, TimeUs timelineUs, const QSizeF &projectSize)
{
    const TimeUs relative = timelineUs - clip.timelineStart;
    // The aim is the camera's, so a light and a camera set alike look the same way.
    const SceneCamera3d pose = lightPose(clip, timelineUs, projectSize);

    const LightSource &source = clip.light;
    ClipLight light;
    light.type = source.type;
    light.position = sceneCameraEye(pose);
    light.target = QVector3D(float(pose.targetX), float(pose.targetY), float(pose.targetZ));
    light.direction = sceneCameraRotation(pose).mapVector(QVector3D(0.f, 0.f, 1.f)).normalized();
    light.color = source.color;
    light.intensity = shownIntensity(clip, timelineUs);
    light.range = std::max(0.0, trackValue(source.range, relative, kDefaultLightRange));
    light.cone = std::clamp(trackValue(source.cone, relative, kDefaultLightCone), kMinLightCone, kMaxLightCone);
    light.castsShadow = source.castsShadow && source.type != LightType::Point;
    light.shadowArea = std::max(0.0, source.shadowArea);
    return light;
}

QList<ActiveSceneLight> activeSceneLights(const QList<Track> &tracks, TimeUs timelineUs)
{
    QList<ActiveSceneLight> out;
    int shadows = 0;
    for (int t = 0; t < tracks.size(); ++t) {
        const Track &track = tracks.at(t);
        if (!track.isLightLayer() || track.hidden)
            continue;
        for (int c = 0; c < track.clips.size(); ++c) {
            const Clip &clip = track.clips.at(c);
            if (!isLightClip(clip) || !clip.activeAt(timelineUs))
                continue;
            ActiveSceneLight light;
            light.track = t;
            light.clip = c;
            light.overLimit = out.size() >= kMaxSceneLights;
            if (!light.overLimit && clip.light.castsShadow && clip.light.type != LightType::Point) {
                light.shadowOverLimit = shadows >= kMaxSceneShadows;
                if (!light.shadowOverLimit)
                    light.shadowSlot = shadows++;
            }
            out.append(light);
        }
    }
    return out;
}

ClipEnvironment environmentFromClip(const Clip &clip, TimeUs timelineUs)
{
    return {clip.light.rig, clip.light.rig == EnvironmentRig::File ? clip.path : QString(), shownIntensity(clip, timelineUs),
            trackValue(clip.light.rotation, timelineUs - clip.timelineStart, 0.0)};
}

ActiveEnvironment activeEnvironment(const QList<Track> &tracks, TimeUs timelineUs)
{
    for (int t = 0; t < tracks.size(); ++t) {
        const Track &track = tracks.at(t);
        if (!track.isLightLayer() || track.hidden)
            continue;
        for (int c = 0; c < track.clips.size(); ++c) {
            if (isEnvironmentClip(track.clips.at(c)) && track.clips.at(c).activeAt(timelineUs))
                return {t, c};
        }
    }
    return {};
}

QVector3D SceneEnvironment::average() const
{
    // The rigs of <drift/lighting.glsl> as they light a matte surface, averaged over the ways it can face.
    static constexpr std::array<QVector3D, 4> kRigs{QVector3D(0.15f, 0.15f, 0.15f), QVector3D(0.4253f, 0.4210f, 0.4169f), QVector3D(0.3635f, 0.3590f, 0.3620f), QVector3D(0.4184f, 0.2205f, 0.1474f)};
    if (map)
        return map->diffuse[0] * intensity;
    return kRigs[rig == EnvironmentRig::File ? 0 : size_t(rig)] * intensity;
}

std::shared_ptr<SceneLights> sceneLightsAt(const QList<Track> &tracks, TimeUs timelineUs,
                                           const QSizeF &projectSize, const QList<TransformParent> &parents,
                                           double renderScale)
{
    const QList<ActiveSceneLight> active = activeSceneLights(tracks, timelineUs);
    const ActiveEnvironment surroundings = activeEnvironment(tracks, timelineUs);
    if (active.isEmpty() && surroundings.track < 0)
        return nullptr;

    auto out = std::make_shared<SceneLights>();
    for (const ActiveSceneLight &entry : active) {
        if (entry.overLimit)
            break;
        const ClipLight source = lightFromClip(tracks.at(entry.track).clips.at(entry.clip), timelineUs, projectSize);
        SceneLight light;
        light.type = source.type;
        light.pos = source.position;
        light.dir = source.direction;
        light.range = float(source.range);
        light.shadowArea = float(source.shadowArea);
        light.shadowSlot = entry.shadowSlot;
        // The soft edge of a scene script's spot: the inner fifth of the half angle.
        const double half = source.cone * 0.5 * std::numbers::pi / 180.0;
        light.cosOuter = float(std::cos(half));
        light.cosInner = std::max(float(std::cos(half * 0.8)), light.cosOuter + 1e-4f);

        double intensity = source.intensity;
        if (!parents.isEmpty()) {
            const TransformParent &parent = parents.at(entry.track);
            intensity *= parent.opacity;
            // A layer scaled away to nothing takes its lights along, but they stay on, so the clips
            // they replace the own lights of do not flash at that instant.
            if (!moveLight(light, drawToLights(lightParentWorld(parent), renderScale, true)))
                intensity = 0.0;
        }
        light.color = QVector3D(linearFromSrgb(source.color.redF()), linearFromSrgb(source.color.greenF()),
                                linearFromSrgb(source.color.blueF()))
                      * float(intensity);
        out->lights.append(light);
    }
    if (surroundings.track >= 0) {
        const ClipEnvironment source =
            environmentFromClip(tracks.at(surroundings.track).clips.at(surroundings.clip), timelineUs);
        SceneEnvironment &environment = out->environment;
        environment.active = true;
        environment.rig = source.rig;
        environment.file = source.file;
        double intensity = source.intensity;
        QMatrix4x4 turn;
        if (!parents.isEmpty()) {
            const TransformParent &parent = parents.at(surroundings.track);
            intensity *= parent.opacity;
            if (!rotationOf(drawToLights(lightParentWorld(parent), renderScale, true), &turn))
                intensity = 0.0;
        }
        turn.rotate(float(source.rotation), 0.f, 1.f, 0.f);
        environment.intensity = float(intensity);
        environment.turn = turn.transposed().toGenericMatrix<3, 3>();
    }
    return out;
}

QMatrix4x4 drawToLights(const QMatrix4x4 &parentWorld, double renderScale, bool projectPx)
{
    QMatrix4x4 m;
    m.scale(float(1.0 / renderScale));
    m *= parentWorld;
    if (projectPx)
        m.scale(float(renderScale));
    return m;
}

SceneLightList lightsForDraw(const SceneLights &lights, const QMatrix4x4 &toLights)
{
    bool invertible = false;
    const QMatrix4x4 fromLights = toLights.inverted(&invertible);
    if (!invertible)
        return {};
    SceneLightList out;
    for (SceneLight light : lights.lights) {
        if (moveLight(light, fromLights))
            out.append(light);
    }
    return out;
}

} // namespace drift
