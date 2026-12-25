#include "app/editor/appcontroller/AppControllerInternal.h"

#include "engine/compositor/layers/TransformLayer.h"
#include "engine/platform/AndroidUri.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/render3d/scene/ClipTransform3d.h"
#include "engine/render3d/scene/EnvironmentMap.h"
#include "engine/render3d/scene/SceneCamera3d.h"
#include "engine/render3d/scene/SceneLights.h"

using namespace drift::appdetail;
using namespace drift::appcontroller_detail;

namespace {

// Whether the light at (track, clip) shines on something that ignores it.
bool ignoresLight(const drift::Track &track, const drift::Clip &clip, const drift::Clip &light)
{
    return !track.hidden && clip.enabled && drift::takesSceneLights(clip)
           && clip.sceneLighting == drift::SceneLighting::Off && clip.timelineStart < light.timelineEnd()
           && light.timelineStart < clip.timelineEnd();
}

// A model, 3D text or 3D scene that takes scene lights and is on screen at `timeUs`.
bool litAt(const drift::Track &track, const drift::Clip &clip, drift::TimeUs timeUs)
{
    return !track.hidden && clip.enabled && drift::takesSceneLights(clip)
           && clip.sceneLighting != drift::SceneLighting::Off && clip.activeAt(timeUs);
}

// Splats receive shadows but throw none.
bool castsShadowOnOthers(const drift::Clip &clip)
{
    return clip.castShadow && !(clip.type == drift::ClipType::Model3d && isSplatSourcePath(clip.model3d.path));
}

} // namespace

bool AppController::isLightAt(int trackIndex, int clipIndex) const
{
    return isValidClipIndex(trackIndex, clipIndex)
           && drift::isLightClip(m_project.tracks().at(trackIndex).clips.at(clipIndex));
}

bool AppController::hasVisualTrack() const
{
    return std::any_of(m_project.tracks().cbegin(), m_project.tracks().cend(), drift::isTransformableTrack);
}

bool AppController::isEnvironmentAt(int trackIndex, int clipIndex) const
{
    return isValidClipIndex(trackIndex, clipIndex)
           && drift::isEnvironmentClip(m_project.tracks().at(trackIndex).clips.at(clipIndex));
}

QString AppController::placeOnLightTrack(drift::Clip clip, double atSeconds, double durationSeconds,
                                         const QString &undoText, const QString &message)
{
    const drift::Project before = m_project;
    m_project.ensureTrackIds();
    // Without a start the light covers the whole sequence, so it lights every shot. Past the end, or on
    // an empty timeline, it still gets a usable length.
    clip.timelineStart = atSeconds < 0.0 ? 0 : drift::secondsToUs(atSeconds);
    const drift::TimeUs rest = m_project.durationUs() - clip.timelineStart;
    clip.timelineDuration = durationSeconds > 0.0 ? drift::secondsToUs(durationSeconds)
                            : rest > 0            ? rest
                                                  : drift::imageClipDurationUs();
    clip.srcOut = clip.timelineDuration;
    // Lights add up, so each gets a track of its own.
    const int index = drift::insertLightTrack(m_project.tracks());
    if (m_selectedTransitionTrack >= 0)
        ++m_selectedTransitionTrack;
    m_project.tracks()[index].clips.append(clip);
    pushProjectEdit(before, undoText);
    finishEdit(message);
    selectClipById(clip.id);
    return clip.id;
}

QString AppController::addLight(double atSeconds, double durationSeconds)
{
    return placeOnLightTrack(drift::makeLightClip(0, 0), atSeconds, durationSeconds, tr("Add light"), tr("Light added"));
}

QString AppController::addEnvironment(double atSeconds, double durationSeconds)
{
    return placeOnLightTrack(drift::makeEnvironmentClip(0, 0), atSeconds, durationSeconds, tr("Add environment"),
                             tr("Environment added"));
}

bool AppController::setEnvironmentRig(int trackIndex, int clipIndex, const QString &rig)
{
    const std::optional<drift::EnvironmentRig> next = drift::environmentRigFromString(rig);
    if (!next || *next == drift::EnvironmentRig::File || !isEnvironmentAt(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).light.rig == *next)
        return false;
    const drift::Project before = m_project;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    clip.light.rig = *next;
    clip.path.clear(); // or it would travel with the project, and be missed, unused
    pushProjectEdit(before, tr("Environment rig"));
    finishEdit(tr("Environment updated"));
    return true;
}

bool AppController::setEnvironmentFile(int trackIndex, int clipIndex, const QUrl &url)
{
    if (!isEnvironmentAt(trackIndex, clipIndex) || url.isEmpty())
        return false;
    QString path = url.isLocalFile() ? url.toLocalFile() : url.toString(QUrl::PreferLocalFile);
#ifdef Q_OS_ANDROID
    // Gone after the next start, and the reader wants a file.
    if (AndroidUri::isContentUri(url))
        path = materializeContentUrl(url);
#endif
    if (const QString problem = drift::environmentFileProblem(path); !problem.isEmpty()) {
        setLastMessage(problem, QStringLiteral("warning"));
        return false;
    }
    const drift::Project before = m_project;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    clip.light.rig = drift::EnvironmentRig::File;
    clip.path = path;
    pushProjectEdit(before, tr("Environment panorama"));
    finishEdit(tr("Environment updated"));
    return true;
}

bool AppController::environmentLoading(int trackIndex, int clipIndex) const
{
    if (!isEnvironmentAt(trackIndex, clipIndex))
        return false;
    const drift::Clip &clip = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    return clip.light.rig == drift::EnvironmentRig::File && drift::EnvironmentMaps::shared().status(clip.path).loading;
}

bool AppController::setLight(int trackIndex, int clipIndex, const LightPatch &patch, const QString &undoText)
{
    if (!isLightAt(trackIndex, clipIndex))
        return false;
    drift::Clip next = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    if (patch.type)
        next.light.type = *patch.type;
    if (patch.color)
        next.light.color = QColor(patch.color->rgb());
    if (patch.castsShadow)
        next.light.castsShadow = *patch.castsShadow;
    if (patch.shadowArea)
        next.light.shadowArea = qMax(0.0, *patch.shadowArea);
    if (patch.aimAtTarget)
        next.aimAtTarget = *patch.aimAtTarget;
    const drift::Clip &now = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    if (next.light.type == now.light.type && next.light.color == now.light.color
        && next.light.castsShadow == now.light.castsShadow && next.light.shadowArea == now.light.shadowArea
        && next.aimAtTarget == now.aimAtTarget)
        return false;
    const drift::Project before = m_project;
    m_project.tracks()[trackIndex].clips[clipIndex] = next;
    pushProjectEdit(before, undoText);
    finishEdit(tr("Light updated"));
    return true;
}

void AppController::setLightType(int trackIndex, int clipIndex, const QString &type)
{
    setLight(trackIndex, clipIndex, {.type = drift::lightTypeFromString(type)}, tr("Light type"));
}

void AppController::setLightColor(int trackIndex, int clipIndex, const QString &color)
{
    if (const QColor parsed(color); parsed.isValid())
        setLight(trackIndex, clipIndex, {.color = parsed}, tr("Light color"));
}

void AppController::previewSetLightColor(int trackIndex, int clipIndex, const QString &color)
{
    const QColor parsed(color);
    if (!parsed.isValid() || !isLightAt(trackIndex, clipIndex))
        return;
    beginImplicitPreviewDrag(tr("Light color"));
    m_project.tracks()[trackIndex].clips[clipIndex].light.color = QColor(parsed.rgb());
    emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("lightColor")});
}

void AppController::setLightCastsShadow(int trackIndex, int clipIndex, bool enabled)
{
    setLight(trackIndex, clipIndex, {.castsShadow = enabled}, enabled ? tr("Light casts shadow") : tr("Light casts no shadow"));
}

void AppController::setLightShadowArea(int trackIndex, int clipIndex, double area)
{
    setLight(trackIndex, clipIndex, {.shadowArea = area}, tr("Shadow area"));
}

void AppController::previewSetLightShadowArea(int trackIndex, int clipIndex, double area)
{
    if (!isLightAt(trackIndex, clipIndex))
        return;
    beginImplicitPreviewDrag(tr("Shadow area"));
    m_project.tracks()[trackIndex].clips[clipIndex].light.shadowArea = qMax(0.0, area);
    emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("lightShadowArea")});
}

void AppController::setLightAimAtTarget(int trackIndex, int clipIndex, bool enabled)
{
    setLight(trackIndex, clipIndex, {.aimAtTarget = enabled}, enabled ? tr("Aim light at target") : tr("Free light"));
}

QMatrix4x4 AppController::layersOverTrack(int trackIndex, drift::TimeUs timelineUs) const
{
    const QList<drift::TransformParent> parents = drift::transformParentsAt(m_project, timelineUs, 1.0);
    return trackIndex >= 0 && trackIndex < parents.size() ? drift::lightParentWorld(parents.at(trackIndex))
                                                          : QMatrix4x4();
}

QVector3D AppController::clipCentreForLight(int lightTrack, int targetTrack, int targetClip, double seconds) const
{
    const QVariantList c = clipWorldCentreAt(targetTrack, targetClip, seconds);
    const drift::TimeUs timeUs = drift::secondsToUs(seconds);
    const QVector3D world = layersOverTrack(targetTrack, timeUs)
                                .map(QVector3D(float(c.value(0).toDouble()), float(c.value(1).toDouble()),
                                               float(c.value(2).toDouble())));
    return layersOverTrack(lightTrack, timeUs).inverted().map(world);
}

bool AppController::writeLightPose(int trackIndex, int clipIndex, const drift::SceneCamera3d &next,
                                   const QString &undoText)
{
    const drift::Project before = m_project;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::TimeUs relative = clipRelativeUs(clip, m_playheadUs);
    bool wrote = clip.aimAtTarget != next.aimAtTarget;
    clip.aimAtTarget = next.aimAtTarget;
    const auto write = [&](drift::KeyframeTrack<double> &track, double value) {
        wrote = writeKeyframeValue(track, relative, value, drift::KeyWrite::Edit, m_recordKeyframes) || wrote;
    };
    write(clip.positionX, next.positionX);
    write(clip.positionY, next.positionY);
    write(clip.positionZ, next.positionZ);
    if (clip.light.type != drift::LightType::Point) {
        if (next.aimAtTarget) {
            write(clip.anchorX, next.targetX);
            write(clip.anchorY, next.targetY);
            write(clip.anchorZ, next.targetZ);
        }
        // With a target this clears the offset from the aim.
        write(clip.rotationX, next.rotationX);
        write(clip.rotationY, next.rotationY);
        write(clip.rotation, next.rotationZ);
    }
    if (!wrote)
        return false;
    pushProjectEdit(before, undoText);
    finishEdit(undoText);
    return true;
}

QList<LightAimTarget> AppController::lightAimTargets() const
{
    QList<LightAimTarget> out;
    const QList<drift::Track> &tracks = m_project.tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        if (tracks.at(t).hidden || !drift::isTransformableTrack(tracks.at(t)))
            continue;
        for (int c = 0; c < tracks.at(t).clips.size(); ++c) {
            const drift::Clip &clip = tracks.at(t).clips.at(c);
            if (clip.activeAt(m_playheadUs))
                out.append({t, c, clip.name.isEmpty() ? tr("Clip") : clip.name});
        }
    }
    return out;
}

bool AppController::aimLightAt(int trackIndex, int clipIndex, int targetTrack, int targetClip)
{
    if (!isLightAt(trackIndex, clipIndex)
        || m_project.tracks().at(trackIndex).clips.at(clipIndex).light.type == drift::LightType::Point)
        return false;
    const QSizeF canvas(m_project.width(), m_project.height());
    QVector3D target = drift::lightRestPose(canvas).target;
    if (isValidClipIndex(targetTrack, targetClip))
        target = clipCentreForLight(trackIndex, targetTrack, targetClip, drift::usToSeconds(m_playheadUs));
    drift::SceneCamera3d pose =
        drift::lightPose(m_project.tracks().at(trackIndex).clips.at(clipIndex), m_playheadUs, canvas);
    pose.aimAtTarget = true;
    return writeLightPose(trackIndex, clipIndex, drift::aimAt(pose, target), tr("Aim light"));
}

bool AppController::placeLight(int trackIndex, int clipIndex, const QString &direction)
{
    if (!isLightAt(trackIndex, clipIndex))
        return false;
    const QSizeF canvas(m_project.width(), m_project.height());
    const drift::SceneCamera3d pose =
        drift::lightPose(m_project.tracks().at(trackIndex).clips.at(clipIndex), m_playheadUs, canvas);
    // Around what the light aims at, so a light on a clip stays on that clip.
    const QVector3D centre = pose.aimAtTarget
                                 ? QVector3D(float(pose.targetX), float(pose.targetY), float(pose.targetZ))
                                 : drift::lightRestPose(canvas).target;
    const float reach = float(qMax(canvas.width(), canvas.height()));
    QVector3D eye;
    // The side lights stand a little in front, or what faces the viewer would get none of their light.
    if (direction == QLatin1String("front")) {
        eye = centre + QVector3D(0.f, 0.f, -reach);
    } else if (direction == QLatin1String("back")) {
        eye = centre + QVector3D(0.f, 0.f, reach);
    } else if (direction == QLatin1String("left")) {
        eye = centre + QVector3D(-reach, 0.f, -reach * 0.5f);
    } else if (direction == QLatin1String("right")) {
        eye = centre + QVector3D(reach, 0.f, -reach * 0.5f);
    } else if (direction == QLatin1String("top")) {
        eye = centre + QVector3D(0.f, -reach, -reach * 0.5f);
    } else if (direction == QLatin1String("camera")) {
        const drift::Clip *camera = drift::cameraClipAt(m_project.tracks(), m_playheadUs);
        eye = layersOverTrack(trackIndex, m_playheadUs)
                  .inverted()
                  .map(drift::sceneCameraEye(camera ? drift::sceneCameraFromClip(*camera, m_playheadUs, 1.0, canvas)
                                                    : drift::defaultSceneCamera(canvas)));
    } else {
        return false;
    }
    return writeLightPose(trackIndex, clipIndex, drift::aimAt(pose, eye, centre), tr("Place light"));
}

QStringList AppController::lightWarnings(int trackIndex, int clipIndex, double atSeconds) const
{
    QStringList out;
    const drift::TimeUs timeUs = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    // The renderer's own news: written on its thread when a frame is drawn, announced by
    // lightWarningsChanged.
    const drift::ProceduralDiagnostics &diagnostics = drift::ProceduralDiagnostics::shared();
    const auto addShaderWarnings = [&] {
        // The playhead moves the outliner through here every frame: skip the clip scan when no shader failed.
        if (!diagnostics.hasSceneLightsWarning())
            return;
        bool engineShaders = false;
        for (const drift::Track &track : m_project.tracks()) {
            for (const drift::Clip &clip : track.clips) {
                if (!litAt(track, clip, timeUs))
                    continue;
                engineShaders = true;
                if (clip.type != drift::ClipType::Procedural)
                    continue;
                const drift::ProceduralPackage package = proceduralForId(clip.procedural.packageId, m_project.id());
                if (!diagnostics.sceneLightsWarning(package.sourceHash.toStdString()).empty())
                    out << tr("The 3D scene \"%1\" is drawn without scene lights: this device could not compile its "
                              "shader with them.")
                               .arg(clip.name.isEmpty() ? clip.procedural.packageId : clip.name);
            }
        }
        if (engineShaders && !diagnostics.sceneLightsWarning(drift::ProceduralDiagnostics::kEngineShaders).empty())
            out << tr("Some clips under this light are drawn without scene lights: this device could not compile "
                      "their shader with them.");
    };
    for (const drift::ActiveSceneLight &light : drift::activeSceneLights(m_project.tracks(), timeUs)) {
        if (light.track != trackIndex || light.clip != clipIndex)
            continue;
        if (light.overLimit) {
            out << tr("Only the top %1 lights shine at the same time. This one gives no light here.")
                       .arg(drift::kMaxSceneLights);
            break;
        }
        if (light.shadowOverLimit) {
            out << tr("This device draws shadows for the top %1 lights. This one shines without a shadow.")
                       .arg(drift::kMaxSceneShadows);
        } else if (light.shadowSlot >= 0 && !diagnostics.sceneShadowsWarning().empty()) {
            out << tr("This device could not draw the shadows of the scene lights, so this light shines without one.");
        }
        addShaderWarnings();
    }
    if (isEnvironmentAt(trackIndex, clipIndex)) {
        const drift::Track &track = m_project.tracks().at(trackIndex);
        const drift::Clip &clip = track.clips.at(clipIndex);
        if (clip.light.rig == drift::EnvironmentRig::File) {
            const QString problem = drift::EnvironmentMaps::shared().status(clip.path).problem;
            if (!problem.isEmpty())
                out << tr("%1 Plain grey light takes its place.").arg(problem);
        }
        const bool on = !track.hidden && clip.activeAt(timeUs);
        if (on && drift::activeEnvironment(m_project.tracks(), timeUs) != drift::ActiveEnvironment{trackIndex, clipIndex})
            out << tr("Only the topmost environment counts. This one does nothing here.");
        else if (on)
            addShaderWarnings();
    }
    return out;
}

QString AppController::lightShadowHint(int trackIndex, int clipIndex, double atSeconds) const
{
    const drift::TimeUs timeUs = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    for (const drift::ActiveSceneLight &light : drift::activeSceneLights(m_project.tracks(), timeUs)) {
        if (light.track != trackIndex || light.clip != clipIndex)
            continue;
        if (light.shadowSlot < 0)
            return {};
        // A shadow needs something to fall on: it is only in question where lit clips overlap.
        int lit = 0;
        int stackedByTrack = 0;
        for (const drift::Track &track : m_project.tracks()) {
            for (const drift::Clip &clip : track.clips) {
                if (!litAt(track, clip, timeUs))
                    continue;
                ++lit;
                if (castsShadowOnOthers(clip) && clip.layer3d && !clip.depthOcclude)
                    ++stackedByTrack;
            }
        }
        if (lit < 2 || stackedByTrack == 0)
            return {};
        return tr("%n clip(s) that cast a shadow have \"Occlude by depth\" off. They are drawn in track order, so a "
                  "shadow can look wrong where they overlap other clips.",
                  nullptr, stackedByTrack);
    }
    return {};
}

QStringList AppController::clipsIgnoringLight(int trackIndex, int clipIndex) const
{
    QStringList out;
    if (!isLightAt(trackIndex, clipIndex) && !isEnvironmentAt(trackIndex, clipIndex))
        return out;
    const drift::Clip &light = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    for (const drift::Track &track : m_project.tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (ignoresLight(track, clip, light))
                out << clip.id;
        }
    }
    return out;
}

void AppController::lightIgnoringClips(int trackIndex, int clipIndex)
{
    if (!isLightAt(trackIndex, clipIndex) && !isEnvironmentAt(trackIndex, clipIndex))
        return;
    const drift::Project before = m_project;
    const drift::Clip light = m_project.tracks().at(trackIndex).clips.at(clipIndex);
    int lit = 0;
    int locked = 0;
    for (drift::Track &track : m_project.tracks()) {
        for (drift::Clip &clip : track.clips) {
            if (!ignoresLight(track, clip, light))
                continue;
            if (track.locked) {
                ++locked;
                continue;
            }
            // What a new clip of the kind starts with.
            clip.sceneLighting = clip.type == drift::ClipType::Procedural ? drift::SceneLighting::Add
                                                                          : drift::SceneLighting::Replace;
            ++lit;
        }
    }
    if (lit == 0) {
        if (locked > 0)
            setLastMessage(tr("The clips that ignore lights are on locked tracks"), QStringLiteral("warning"));
        return;
    }
    pushProjectEdit(before, tr("Light clips"));
    finishEdit(tr("%n clip(s) now take the scene lights", nullptr, lit));
}

void AppController::setClipSceneLighting(int trackIndex, int clipIndex, const QString &mode)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::SceneLighting next = drift::sceneLightingFromString(mode);
    if (!drift::takesSceneLights(clip) || clip.sceneLighting == next)
        return;
    const drift::Project before = m_project;
    clip.sceneLighting = next;
    pushProjectEdit(before, tr("Scene lights"));
    finishEdit(next == drift::SceneLighting::Off ? tr("Clip ignores the scene lights")
                                                 : tr("Clip takes the scene lights"));
}

void AppController::setClipSceneToneMap(int trackIndex, int clipIndex, const QString &toneMap)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    const drift::SceneToneMap next = drift::sceneToneMapFromString(toneMap);
    if (!drift::takesSceneToneMap(clip) || clip.sceneToneMap == next)
        return;
    const drift::Project before = m_project;
    clip.sceneToneMap = next;
    pushProjectEdit(before, tr("Tone map"));
    finishEdit(tr("Tone map changed"));
}

void AppController::setClipSceneExposure(int trackIndex, int clipIndex, double exposure)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    const double next = qBound(0.0, exposure, drift::kMaxSceneExposure);
    if (!drift::takesSceneToneMap(clip) || clip.sceneExposure == next)
        return;
    const drift::Project before = m_project;
    clip.sceneExposure = next;
    pushProjectEdit(before, tr("Exposure"));
    finishEdit(tr("Exposure changed"));
}

void AppController::previewSetClipSceneExposure(int trackIndex, int clipIndex, double exposure)
{
    if (!isValidClipIndex(trackIndex, clipIndex)
        || !drift::takesSceneToneMap(m_project.tracks().at(trackIndex).clips.at(clipIndex)))
        return;
    beginImplicitPreviewDrag(tr("Exposure"));
    m_project.tracks()[trackIndex].clips[clipIndex].sceneExposure = qBound(0.0, exposure, drift::kMaxSceneExposure);
    emitPreviewEdit(trackIndex, clipIndex, {QStringLiteral("sceneExposure")});
}

void AppController::setClipCastShadow(int trackIndex, int clipIndex, bool enabled)
{
    if (!isValidClipIndex(trackIndex, clipIndex))
        return;
    drift::Clip &clip = m_project.tracks()[trackIndex].clips[clipIndex];
    if (!drift::takesSceneLights(clip) || (clip.type == drift::ClipType::Model3d && isSplatSourcePath(clip.model3d.path))
        || clip.castShadow == enabled)
        return;
    const drift::Project before = m_project;
    clip.castShadow = enabled;
    pushProjectEdit(before, tr("Casts shadow"));
    finishEdit(enabled ? tr("Clip casts a shadow") : tr("Clip casts no shadow"));
}
