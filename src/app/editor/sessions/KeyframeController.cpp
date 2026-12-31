#include "app/editor/sessions/KeyframeController.h"

#include "app/editor/AppController.h"
#include "app/editor/sessions/KeyframeCurves.h"
#include "app/editor/sessions/KeyframeRows.h"
#include "core/effects/Mask.h"
#include "core/project/sources/Model3dSource.h"
#include "core/project/sources/PdfSource.h"
#include "core/shapes/ShapeStyle.h"
#include "core/text/TextStyle.h"
#include "engine/packages/audio/AudioEffectCatalog.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "core/project/sources/GeneratorKinds.h"

#include <QOpenGLContext>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

// One row of the property tree. `tracks` are the channel-level keys a row reads and writes;
// tracks[0] is the key the row's value and enabled flag are read through.
struct PropRow
{
    QString prop;
    QString label;
    QString group;
    QString groupLabel;
    QString kind;
    QStringList tracks;
    double min = 0.0;
    double max = 0.0;
    int decimals = 2;
    double step = 0.0;
};

PropRow scalarRow(const QString &prop, const QString &label, const QString &group,
                  const QString &groupLabel, double min, double max, int decimals)
{
    PropRow row;
    row.prop = prop;
    row.label = label;
    row.group = group;
    row.groupLabel = groupLabel;
    row.kind = QStringLiteral("scalar");
    row.tracks = {prop};
    row.min = min;
    row.max = max;
    row.decimals = decimals;
    return row;
}

// Channel rules mirror paramSpecToRow: a colour keys .r/.g/.b/.a, a vec2 .x/.y and a region .x/.y/.w/.h.
PropRow specRow(const QString &prop, const drift::EffectParamSpec &spec, const QString &group,
                const QString &groupLabel)
{
    PropRow row = scalarRow(prop, spec.label, group, groupLabel, spec.min, spec.max, 2);
    row.step = spec.step;
    if (spec.isColor()) {
        row.kind = QStringLiteral("color");
        row.tracks = {prop + QLatin1String(".r"), prop + QLatin1String(".g"),
                      prop + QLatin1String(".b"), prop + QLatin1String(".a")};
        row.min = row.max = 0.0;
    } else if (spec.isVec2()) {
        row.kind = QStringLiteral("vec2");
        row.tracks = {prop + QLatin1String(".x"), prop + QLatin1String(".y")};
    } else if (spec.isRegion()) {
        row.kind = QStringLiteral("region");
        row.tracks = {prop + QLatin1String(".x"), prop + QLatin1String(".y"),
                      prop + QLatin1String(".w"), prop + QLatin1String(".h")};
    } else if (spec.isBoolean()) {
        row.kind = QStringLiteral("bool");
        row.min = row.max = 0.0;
        row.decimals = 0;
    } else if (spec.isEnum()) {
        row.kind = QStringLiteral("enum");
        row.min = row.max = 0.0;
        row.decimals = 0;
    } else if (spec.isInt()) {
        row.kind = QStringLiteral("int");
        row.decimals = 0;
    }
    return row;
}

} // namespace

KeyframeController::KeyframeController(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
{
}

QList<drift::KeyframePropEntry> KeyframeController::animatableProperties(int track, int clip) const
{
    const drift::Project &project = m_app->m_project;
    if (track < 0 || track >= project.tracks().size())
        return {};
    const drift::Track &owner = project.tracks().at(track);
    if (clip < 0 || clip >= owner.clips.size())
        return {};
    const drift::Clip &target = owner.clips.at(clip);

    const bool audio = target.type == drift::ClipType::Audio;
    const bool hasVolume = audio || target.type == drift::ClipType::Video;
    const bool textual = target.type == drift::ClipType::Text || target.type == drift::ClipType::Subtitle;

    QList<PropRow> rows;
    if (drift::isCameraClip(target)) {
        const QString group = QStringLiteral("camera");
        const QString groupLabel = tr("Camera");
        const double w = project.width();
        const double h = project.height();
        const double reach = std::max(w, h) * 4;
        rows << scalarRow(QStringLiteral("positionX"), tr("Position X"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("positionY"), tr("Position Y"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("z"), tr("Position Z"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("rotationX"), tr("Rotation X"), group, groupLabel, -180, 180, 1)
             << scalarRow(QStringLiteral("rotationY"), tr("Rotation Y"), group, groupLabel, -180, 180, 1)
             << scalarRow(QStringLiteral("rotation"), tr("Rotation Z"), group, groupLabel, -180, 180, 1)
             << scalarRow(QStringLiteral("anchorX"), tr("Point of Interest X"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("anchorY"), tr("Point of Interest Y"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("anchorZ"), tr("Point of Interest Z"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("perspective"), tr("Zoom"), group, groupLabel, 200, 8000, 0)
             << scalarRow(QStringLiteral("focusDistance"), tr("Focus Distance"), group, groupLabel,
                          drift::kMinLensFocusDistance, reach, 0)
             << scalarRow(QStringLiteral("fStop"), tr("F-Stop"), group, groupLabel, drift::kMinLensFStop,
                          drift::kMaxLensFStop, 1)
             << scalarRow(QStringLiteral("fogStart"), tr("Fog Start"), group, groupLabel, 0, reach, 0)
             << scalarRow(QStringLiteral("fogDensity"), tr("Fog Density"), group, groupLabel, 0,
                          drift::kMaxFogDensity, 2);
    } else if (drift::isLightClip(target)) {
        const QString group = QStringLiteral("light");
        const QString groupLabel = tr("Light");
        const double reach = std::max(project.width(), project.height()) * 4;
        rows << scalarRow(QStringLiteral("positionX"), tr("Position X"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("positionY"), tr("Position Y"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("z"), tr("Position Z"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("rotationX"), tr("Rotation X"), group, groupLabel, -180, 180, 1)
             << scalarRow(QStringLiteral("rotationY"), tr("Rotation Y"), group, groupLabel, -180, 180, 1)
             << scalarRow(QStringLiteral("rotation"), tr("Rotation Z"), group, groupLabel, -180, 180, 1)
             << scalarRow(QStringLiteral("anchorX"), tr("Target X"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("anchorY"), tr("Target Y"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("anchorZ"), tr("Target Z"), group, groupLabel, -reach, reach, 0)
             << scalarRow(QStringLiteral("lightIntensity"), tr("Intensity"), group, groupLabel, 0,
                          drift::kMaxLightIntensity, 2)
             << scalarRow(QStringLiteral("lightRange"), tr("Range"), group, groupLabel, 0, reach, 0)
             << scalarRow(QStringLiteral("lightCone"), tr("Cone"), group, groupLabel, drift::kMinLightCone,
                          drift::kMaxLightCone, 1)
             << scalarRow(QStringLiteral("opacity"), tr("Opacity"), group, groupLabel, 0, 1, 2);
    } else if (drift::isEnvironmentClip(target)) {
        const QString group = QStringLiteral("environment");
        const QString groupLabel = tr("Environment");
        rows << scalarRow(QStringLiteral("lightIntensity"), tr("Intensity"), group, groupLabel, 0,
                          drift::kMaxLightIntensity, 2)
             << scalarRow(QStringLiteral("environmentRotation"), tr("Rotation"), group, groupLabel, 0, 0, 1)
             << scalarRow(QStringLiteral("opacity"), tr("Opacity"), group, groupLabel, 0, 1, 2);
    } else     if (!audio) {
        const QString group = QStringLiteral("transform");
        const QString groupLabel = tr("Transform");
        const double w = project.width();
        const double h = project.height();
        rows << scalarRow(QStringLiteral("positionX"), tr("Position X"), group, groupLabel, -w, 2 * w, 0)
             << scalarRow(QStringLiteral("positionY"), tr("Position Y"), group, groupLabel, -h, 2 * h, 0)
             << scalarRow(QStringLiteral("scaleX"), tr("Scale X"), group, groupLabel, -10, 10, 3)
             << scalarRow(QStringLiteral("scaleY"), tr("Scale Y"), group, groupLabel, -10, 10, 3)
             // Unbounded: a spin keys whole turns (0 to 1080 is three).
             << scalarRow(QStringLiteral("rotation"), target.layer3d ? tr("Rotation Z") : tr("Rotation"), group,
                          groupLabel, 0, 0, 1)
             << scalarRow(QStringLiteral("rotationX"), tr("Rotation X"), group, groupLabel, 0, 0, 1)
             << scalarRow(QStringLiteral("rotationY"), tr("Rotation Y"), group, groupLabel, 0, 0, 1)
             << scalarRow(QStringLiteral("z"), tr("Position Z"), group, groupLabel, -1500, 4000, 0)
             << scalarRow(QStringLiteral("anchorX"), tr("Anchor X"), group, groupLabel, -w, 2 * w, 0)
             << scalarRow(QStringLiteral("anchorY"), tr("Anchor Y"), group, groupLabel, -h, 2 * h, 0)
             << scalarRow(QStringLiteral("anchorZ"), tr("Anchor Z"), group, groupLabel, -4000, 4000, 0)
             << scalarRow(QStringLiteral("perspective"), tr("Perspective"), group, groupLabel, 200, 8000, 0)
             << scalarRow(QStringLiteral("opacity"), tr("Opacity"), group, groupLabel, 0, 1, 2);
    }
    if (hasVolume)
        rows << scalarRow(QStringLiteral("volume"), tr("Volume"), QStringLiteral("audio"), tr("Audio"), 0, 2, 2);
    if (hasVolume && target.spatial.enabled) {
        const QString group = QStringLiteral("spatial");
        const QString groupLabel = tr("3D Sound");
        rows << scalarRow(QStringLiteral("spatialX"), tr("Sound left/right"), group, groupLabel, -100, 100, 2)
             << scalarRow(QStringLiteral("spatialY"), tr("Sound up/down"), group, groupLabel, -100, 100, 2)
             << scalarRow(QStringLiteral("spatialZ"), tr("Sound front/back"), group, groupLabel, -100, 100, 2)
             << scalarRow(QStringLiteral("spatialWidth"), tr("Sound width"), group, groupLabel, 0, 180, 1)
             << scalarRow(QStringLiteral("spatialRoomSend"), tr("Room amount"), group, groupLabel, 0, 2, 2);
    }

    // Effects and masks live on the adjustment linked to the clip. Video effects and masks
    // are not offered on audio clips, matching KeyframeGraph.supportsProperty.
    if (!audio) {
        if (const drift::Clip *host = m_app->effectHostClip(track, clip, drift::AdjustmentKind::VideoEffects)) {
            for (int i = 0; i < host->effects.size(); ++i) {
                const drift::Effect &effect = host->effects.at(i);
                const EffectPresetEntry *def = effectDefForId(effect.catalogId);
                if (!def)
                    continue;
                const QString group = QStringLiteral("fx.%1").arg(i);
                for (const drift::EffectParamSpec &spec : def->meta.parameters) {
                    if (spec.desktopGlOnly && QOpenGLContext::openGLModuleType() == QOpenGLContext::LibGLES)
                        continue;
                    if (spec.isFilePath() || spec.isClip() || spec.isSampler())
                        continue;
                    rows << specRow(QStringLiteral("fx.%1.%2").arg(i).arg(spec.key), spec, group,
                                    def->meta.displayName);
                }
            }
        }
        if (m_app->effectHostClip(track, clip, drift::AdjustmentKind::Mask)) {
            const QStringList labels = {tr("Center X"), tr("Center Y"), tr("Width"),
                                        tr("Height"), tr("Rotation"), tr("Feather"), tr("Roundness")};
            const QStringList &keys = drift::maskKeyframeProperties();
            for (int k = 0; k < keys.size(); ++k) {
                const QString &key = keys.at(k);
                const QString prop = QStringLiteral("mask.%1").arg(key);
                if (key == QLatin1String("x") || key == QLatin1String("y"))
                    rows << scalarRow(prop, labels.at(k), QStringLiteral("mask"), tr("Mask"), 0, 1, 3);
                else if (key == QLatin1String("w") || key == QLatin1String("h"))
                    rows << scalarRow(prop, labels.at(k), QStringLiteral("mask"), tr("Mask"), 0.05, 1, 3);
                else if (key == QLatin1String("rotation"))
                    rows << scalarRow(prop, labels.at(k), QStringLiteral("mask"), tr("Mask"), -180, 180, 1);
                else
                    rows << scalarRow(prop, labels.at(k), QStringLiteral("mask"), tr("Mask"), 0, 64, 0);
            }
        }
    }
    if (const drift::Clip *host = m_app->effectHostClip(track, clip, drift::AdjustmentKind::AudioEffects)) {
        for (int i = 0; i < host->audioEffects.size(); ++i) {
            const drift::Effect &effect = host->audioEffects.at(i);
            const AudioEffectEntry *def = audioEffectDefForId(effect.catalogId);
            if (!def)
                continue;
            const QString group = QStringLiteral("afx.%1").arg(i);
            for (const drift::EffectParamSpec &spec : def->parameters)
                rows << specRow(QStringLiteral("afx.%1.%2").arg(i).arg(spec.key), spec, group, def->displayName);
        }
    }

    if (textual) {
        for (const QString &key : drift::textKeyframeProperties(target.textStyle)) {
            const QString prop = QStringLiteral("text.%1").arg(key);
            rows << scalarRow(prop, m_app->keyframePropertyLabel(track, clip, prop), QStringLiteral("text"),
                              tr("Text"), 0, 0, 2);
        }
    }
    if (target.type == drift::ClipType::Shape) {
        for (const QString &key : drift::shapeKeyframeProperties(target.shapeStyle)) {
            const QString prop = QStringLiteral("shape.%1").arg(key);
            rows << scalarRow(prop, m_app->keyframePropertyLabel(track, clip, prop), QStringLiteral("shape"),
                              tr("Shape"), 0, 0, 2);
        }
    }
    if (target.type == drift::ClipType::Model3d) {
        for (const QString &key : drift::model3dKeyframeProperties()) {
            const QString prop = QStringLiteral("model3d.%1").arg(key);
            rows << scalarRow(prop, m_app->keyframePropertyLabel(track, clip, prop), QStringLiteral("model3d"),
                              tr("3D model"), 0, 0, 2);
        }
    }
    if (target.type == drift::ClipType::Procedural) {
        const drift::ProceduralPackage package = proceduralForId(target.procedural.packageId);
        for (const drift::EffectParamSpec &spec : package.parameters) {
            if (spec.isFilePath() || spec.isClip() || spec.isSampler())
                continue;
            rows << specRow(QStringLiteral("proc.%1").arg(spec.key), spec, QStringLiteral("proc"),
                            package.displayName);
        }
    }
    if (target.type == drift::ClipType::Generator) {
        if (const drift::GeneratorKind *kind = drift::generatorKind(target.procedural.packageId)) {
            for (const drift::EffectParamSpec &spec : kind->parameters) {
                if (spec.isFilePath() || spec.isClip() || spec.isSampler())
                    continue;
                rows << specRow(QStringLiteral("proc.%1").arg(spec.key), spec, QStringLiteral("proc"), kind->label);
            }
        }
    }
    if (target.type == drift::ClipType::Pdf) {
        for (const QString &key : drift::pdfKeyframeProperties()) {
            const QString prop = QStringLiteral("pdf.%1").arg(key);
            rows << scalarRow(prop, m_app->keyframePropertyLabel(track, clip, prop), QStringLiteral("pdf"),
                              tr("PDF"), 0, 0, 2);
        }
    }
    // Vector channels only appear once animated: a vector has no fixed key set to offer.
    if (target.type == drift::ClipType::Vector) {
        for (auto it = target.vector.keyframes.constBegin(); it != target.vector.keyframes.constEnd(); ++it) {
            if (it->isEmpty())
                continue;
            const QString prop = QStringLiteral("vector.%1").arg(it.key());
            rows << scalarRow(prop, m_app->keyframePropertyLabel(track, clip, prop), QStringLiteral("vector"),
                              tr("Vector"), 0, 0, 2);
        }
    }

    const QStringList animatedNow = m_app->clipAnimatedProperties(track, clip);
    QList<drift::KeyframePropEntry> out;
    out.reserve(rows.size());
    for (const PropRow &row : rows) {
        const QString &keyProp = row.tracks.first();
        const bool animated = std::any_of(row.tracks.cbegin(), row.tracks.cend(),
                                          [&animatedNow](const QString &t) { return animatedNow.contains(t); });
        out.append(drift::KeyframePropEntry{
            .prop = row.prop,
            .label = row.label,
            .group = row.group,
            .groupLabel = row.groupLabel,
            .kind = row.kind,
            .tracks = row.tracks,
            .keyProp = keyProp,
            .min = row.min,
            .max = row.max,
            .hasRange = row.max > row.min,
            .decimals = row.decimals,
            .step = row.step,
            .base = m_app->propertyBaseValue(track, clip, keyProp, 0.0),
            .animated = animated,
            .enabled = m_app->clipPropertyKeyframesEnabled(track, clip, keyProp),
        });
    }
    return out;
}

QList<drift::KeyframePointView> KeyframeController::keysFor(int track, int clip, const QString &prop) const
{
    return m_app->clipKeyframes(track, clip, prop);
}

QList<drift::KeyframeRef> KeyframeController::keysAt(int track, int clip, double seconds) const
{
    QList<drift::KeyframeRef> out;
    for (const QString &prop : m_app->clipAnimatedProperties(track, clip)) {
        KeyTarget target;
        if (!resolveKey(track, clip, prop, seconds, &target))
            continue;
        // The caller's own time, not the key's: every op here re-resolves it to the nearest key
        // within tolerance, and keeping one time for the whole group is what makes a group of
        // keys that are a frame apart move and shape together.
        out.append(KeyframeRows::makeRef(prop, seconds));
    }
    return out;
}

QList<double> KeyframeController::keyTimes(int track, int clip, const QStringList &props) const
{
    QList<double> times;
    for (const QString &prop : props) {
        for (const drift::KeyframePointView &k : keysFor(track, clip, prop))
            times.append(k.seconds);
    }
    return times;
}

double KeyframeController::prevKeyTime(int track, int clip, const QStringList &props, double seconds) const
{
    return KeyframeRows::prevKeyTime(keyTimes(track, clip, props), seconds);
}

double KeyframeController::nextKeyTime(int track, int clip, const QStringList &props, double seconds) const
{
    return KeyframeRows::nextKeyTime(keyTimes(track, clip, props), seconds);
}

QList<QPair<int, int>> KeyframeController::selectedClips() const
{
    QList<QPair<int, int>> clips = m_app->m_selection;
    if (clips.isEmpty())
        clips.append(qMakePair(m_app->m_selectedTrack, m_app->m_selectedClip));
    clips.erase(std::remove_if(clips.begin(), clips.end(),
                               [this](const QPair<int, int> &c) { return !m_app->isValidClipIndex(c.first, c.second); }),
                clips.end());
    return clips;
}

double KeyframeController::adjacentKeyTime(int track, int clip, bool forward) const
{
    if (!m_app->isValidClipIndex(track, clip))
        return -1;
    const QList<double> times = keyTimes(track, clip, m_app->clipAnimatedProperties(track, clip));
    const double playhead = m_app->playheadSeconds();
    return forward ? KeyframeRows::nextKeyTime(times, playhead) : KeyframeRows::prevKeyTime(times, playhead);
}

bool KeyframeController::goToAdjacentKey(bool forward)
{
    double best = -1;
    for (const QPair<int, int> &c : selectedClips()) {
        const double t = adjacentKeyTime(c.first, c.second, forward);
        if (t < 0)
            continue;
        if (best < 0 || (forward ? t < best : t > best))
            best = t;
    }
    if (best < 0)
        return false;
    m_app->setPlayheadSeconds(best);
    emit m_app->playheadJumped();
    return true;
}

void KeyframeController::setPropertyHover(bool hovered, int track, int clip, const QStringList &props)
{
    if (hovered) {
        m_hoverTrack = track;
        m_hoverClip = clip;
        m_hoverProps = props;
    } else if (m_hoverTrack == track && m_hoverClip == clip && m_hoverProps == props) {
        // Only the row that set the hover may clear it: when the pointer crosses from one row to
        // the next, the new row's enter can arrive before the old row's leave.
        m_hoverTrack = m_hoverClip = -1;
        m_hoverProps.clear();
    }
}

QList<KeyframeController::KeyTargetSet> KeyframeController::hotkeyTargets() const
{
    if (m_hoverTrack == m_app->m_selectedTrack && m_hoverClip == m_app->m_selectedClip
        && !m_hoverProps.isEmpty() && m_app->isValidClipIndex(m_hoverTrack, m_hoverClip))
        return {{m_hoverTrack, m_hoverClip, m_hoverProps}};

    QList<KeyTargetSet> out;
    for (const QPair<int, int> &c : selectedClips()) {
        const QStringList props = transformKeyProps(c.first, c.second);
        if (!props.isEmpty())
            out.append({c.first, c.second, props});
    }
    return out;
}

bool KeyframeController::insertKeysAtPlayhead()
{
    const double seconds = m_app->playheadSeconds();
    const drift::Project before = m_app->m_project;
    bool any = false;
    for (const KeyTargetSet &t : hotkeyTargets())
        any = applyAddKeys(t.track, t.clip, t.props, seconds) || any;
    if (!any)
        return false;
    m_app->pushProjectEdit(before, tr("Add keyframes"));
    m_app->finishEdit(tr("Keyframes added"));
    return true;
}

bool KeyframeController::deleteKeysAtPlayhead()
{
    const double seconds = m_app->playheadSeconds();
    const drift::Project before = m_app->m_project;
    bool any = false;
    for (const KeyTargetSet &t : hotkeyTargets())
        any = applyRemoveKeys(t.track, t.clip, t.props, seconds) || any;
    if (!any)
        return false;
    m_app->pushProjectEdit(before, tr("Remove keyframes"));
    m_app->finishEdit(tr("Keyframes removed"));
    return true;
}

bool KeyframeController::snapEnabled() const
{
    return m_app->snapEnabled();
}

void KeyframeController::previewScale(int track, int clip, const drift::KeyframeScale &start, double scale)
{
    const double startX = start.scaleX;
    const double startY = start.scaleY;
    if (startX == 0.0 || !m_app->isValidClipIndex(track, clip))
        return;
    m_app->previewSetClipScale(track, clip, scale, scale * startY / startX);
}

bool KeyframeController::resolveKey(int track, int clip, const QString &prop, double seconds,
                                    KeyTarget *out) const
{
    int hostTrack = track;
    int hostClip = clip;
    m_app->redirectToKeyframeHost(&hostTrack, &hostClip, prop);
    if (!m_app->isValidClipIndex(hostTrack, hostClip))
        return false;
    const drift::Clip &host = m_app->m_project.tracks().at(hostTrack).clips.at(hostClip);
    const drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, prop);
    if (!kt)
        return false;
    const drift::TimeUs at = kt->nearestKeyframe(drift::secondsToUs(seconds) - host.timelineStart,
                                                 drift::kKeyframeToleranceUs);
    if (at < 0)
        return false;
    *out = KeyTarget{prop, hostTrack, hostClip, at, 0.0};
    return true;
}

// Adds the partner of every position X or Y key: the other axis key at the same time, or the nearest one within
// tolerance. Originals are kept first so a caller's dv is never lost to a mirror of the same key.
QList<KeyframeController::KeyTarget> KeyframeController::expandLinked(const QList<KeyTarget> &keys) const
{
    const auto same = [](const KeyTarget &a, const KeyTarget &b) {
        return a.track == b.track && a.clip == b.clip && a.rel == b.rel && a.prop == b.prop;
    };
    const auto contains = [&same](const QList<KeyTarget> &list, const KeyTarget &key) {
        return std::any_of(list.cbegin(), list.cend(), [&](const KeyTarget &o) { return same(o, key); });
    };

    QList<KeyTarget> out;
    for (const KeyTarget &key : keys) {
        if (!contains(out, key))
            out.append(key);
    }
    if (!m_app->m_positionLinked)
        return out;

    const int originals = out.size();
    for (int i = 0; i < originals; ++i) {
        const KeyTarget key = out.at(i);
        if (key.prop != QLatin1String("positionX") && key.prop != QLatin1String("positionY"))
            continue;
        KeyTarget mirror{key.prop == QLatin1String("positionX") ? QStringLiteral("positionY") : QStringLiteral("positionX"),
                         key.track, key.clip, -1, 0.0};
        const drift::Clip &host = m_app->m_project.tracks().at(key.track).clips.at(key.clip);
        const drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, mirror.prop);
        if (!kt)
            continue;
        mirror.rel = kt->nearestKeyframe(key.rel, drift::kKeyframeToleranceUs);
        if (mirror.rel >= 0 && !contains(out, mirror))
            out.append(mirror);
    }
    return out;
}

QStringList KeyframeController::mirrorLinkedProps(const QStringList &props) const
{
    QStringList out = props;
    out.removeDuplicates();
    if (!m_app->m_positionLinked)
        return out;
    const QString x = QStringLiteral("positionX");
    const QString y = QStringLiteral("positionY");
    if (props.contains(x) && !out.contains(y))
        out.append(y);
    if (props.contains(y) && !out.contains(x))
        out.append(x);
    return out;
}

// The value the property shows at `seconds`. A track with animation switched off reads as its
// first key, which is not what propertyValueAt evaluates.
double KeyframeController::shownValue(int track, int clip, const QString &prop, double seconds) const
{
    int hostTrack = track;
    int hostClip = clip;
    m_app->redirectToKeyframeHost(&hostTrack, &hostClip, prop);
    if (m_app->isValidClipIndex(hostTrack, hostClip)) {
        const drift::Clip &host = m_app->m_project.tracks().at(hostTrack).clips.at(hostClip);
        const drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, prop);
        if (kt && kt->isAnimated() && !kt->enabled())
            return kt->keyframes().first().value;
    }
    return m_app->propertyValueAt(track, clip, prop, seconds, 0.0);
}

bool KeyframeController::eraseKeys(const QList<KeyTarget> &keys)
{
    bool any = false;
    for (const KeyTarget &key : keys) {
        drift::Clip &host = m_app->m_project.tracks()[key.track].clips[key.clip];
        drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, key.prop, /*create=*/false);
        if (!kt || !kt->keyframes().contains(key.rel))
            continue;
        kt->removeKeyframe(key.rel);
        any = true;
    }
    return any;
}

bool KeyframeController::applyAddKeys(int track, int clip, const QStringList &props, double seconds)
{
    if (!m_app->isValidClipIndex(track, clip))
        return false;

    QStringList targets = props;
    targets = mirrorLinkedProps(targets);

    struct Write
    {
        QString prop;
        int track;
        int clip;
        drift::TimeUs rel;
        double value;
    };
    QList<Write> writes;
    for (const QString &prop : targets) {
        int hostTrack = track;
        int hostClip = clip;
        m_app->redirectToKeyframeHost(&hostTrack, &hostClip, prop);
        if (!m_app->isValidClipIndex(hostTrack, hostClip))
            continue;
        const drift::Clip &host = m_app->m_project.tracks().at(hostTrack).clips.at(hostClip);
        const drift::TimeUs rel = qBound<drift::TimeUs>(
            0, drift::secondsToUs(seconds) - host.timelineStart, host.timelineDuration);
        // A key already there keeps its tangents and its value, so it is not touched at all.
        const drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, prop);
        if (kt && kt->nearestKeyframe(rel, drift::kKeyframeToleranceUs) >= 0)
            continue;
        writes.append(Write{prop, hostTrack, hostClip, rel, shownValue(track, clip, prop, seconds)});
    }
    if (writes.isEmpty())
        return false;

    for (const Write &write : writes) {
        drift::Clip &host = m_app->m_project.tracks()[write.track].clips[write.clip];
        m_app->writeClipProp(host, write.prop, write.rel, write.value, drift::KeyWrite::Explicit, false);
    }
    return true;
}

bool KeyframeController::addKeysAt(int track, int clip, const QStringList &props, double seconds)
{
    if (!m_app->isValidClipIndex(track, clip))
        return false;
    const drift::Project before = m_app->m_project;
    if (!applyAddKeys(track, clip, props, seconds))
        return false;
    m_app->pushProjectEdit(before, tr("Add keyframes"));
    m_app->finishEdit(tr("Keyframes added"));
    return true;
}

bool KeyframeController::applyRemoveKeys(int track, int clip, const QStringList &props, double seconds)
{
    if (!m_app->isValidClipIndex(track, clip))
        return false;
    QList<KeyTarget> hits;
    for (const QString &prop : mirrorLinkedProps(props)) {
        KeyTarget key;
        if (resolveKey(track, clip, prop, seconds, &key))
            hits.append(key);
    }
    return eraseKeys(hits);
}

bool KeyframeController::removeKeysAt(int track, int clip, const QStringList &props, double seconds)
{
    if (!m_app->isValidClipIndex(track, clip))
        return false;
    const drift::Project before = m_app->m_project;
    if (!applyRemoveKeys(track, clip, props, seconds))
        return false;
    m_app->pushProjectEdit(before, tr("Remove keyframes"));
    m_app->finishEdit(tr("Keyframes removed"));
    return true;
}

QStringList KeyframeController::transformKeyProps(int track, int clip) const
{
    static const QStringList transform = {QStringLiteral("positionX"), QStringLiteral("positionY"),
                                          QStringLiteral("scaleX"), QStringLiteral("scaleY"),
                                          QStringLiteral("rotation")};
    QStringList props;
    for (const drift::KeyframePropEntry &entry : animatableProperties(track, clip)) {
        if (transform.contains(entry.prop))
            props.append(entry.prop);
    }
    return props;
}

QStringList KeyframeController::keyableProps(int track, int clip) const
{
    QStringList props = m_app->clipAnimatedProperties(track, clip);
    for (const drift::KeyframePropEntry &entry : animatableProperties(track, clip))
        props << entry.prop << entry.tracks;
    props.removeDuplicates();
    return props;
}

void KeyframeController::removeKeys(int track, int clip, const QList<drift::KeyframeRef> &keys)
{
    if (!m_app->isValidClipIndex(track, clip))
        return;
    const drift::Project before = m_app->m_project;

    QList<KeyTarget> hits;
    for (const drift::KeyframeRef &ref : keys) {
        KeyTarget key;
        if (resolveKey(track, clip, ref.prop, ref.seconds, &key))
            hits.append(key);
    }
    if (!eraseKeys(expandLinked(hits)))
        return;
    m_app->pushProjectEdit(before, tr("Delete keyframes"));
    m_app->finishEdit(tr("Keyframes deleted"));
}

void KeyframeController::clearProperties(int track, int clip, const QStringList &props)
{
    if (!m_app->isValidClipIndex(track, clip))
        return;
    const drift::Project before = m_app->m_project;

    struct Clear
    {
        QString prop;
        int track;
        int clip;
        double value;
    };
    QList<Clear> clears;
    const double playhead = m_app->playheadSeconds();
    for (const QString &prop : mirrorLinkedProps(props)) {
        int hostTrack = track;
        int hostClip = clip;
        m_app->redirectToKeyframeHost(&hostTrack, &hostClip, prop);
        if (!m_app->isValidClipIndex(hostTrack, hostClip))
            continue;
        const drift::Clip &host = m_app->m_project.tracks().at(hostTrack).clips.at(hostClip);
        const drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, prop);
        if (!kt || !kt->isAnimated())
            continue;
        clears.append(Clear{prop, hostTrack, hostClip, shownValue(track, clip, prop, playhead)});
    }
    if (clears.isEmpty())
        return;

    // Emptying the track and then editing with record off lands the value on the property's static
    // home: the track's static value for a transform, the param field for an effect.
    for (const Clear &c : clears) {
        drift::Clip &host = m_app->m_project.tracks()[c.track].clips[c.clip];
        drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, c.prop, /*create=*/false);
        const QList<drift::TimeUs> times = kt->keyframes().keys();
        for (drift::TimeUs time : times)
            kt->removeKeyframe(time);
        kt->setEnabled(true);
        m_app->writeClipProp(host, c.prop, 0, c.value, drift::KeyWrite::Edit, /*record=*/false);
    }
    m_app->pushProjectEdit(before, tr("Clear keyframes"));
    m_app->finishEdit(tr("Keyframes cleared"));
}

drift::KeyframeRef KeyframeController::keyRef(const KeyTarget &key, drift::TimeUs rel) const
{
    const drift::Clip &host = m_app->m_project.tracks().at(key.track).clips.at(key.clip);
    return drift::KeyframeRef{key.prop, drift::usToSeconds(host.timelineStart + rel)};
}

QList<KeyframeController::KeyTarget> KeyframeController::resolveKeys(int track, int clip,
                                                                     const QList<drift::KeyframeRef> &keys) const
{
    QList<KeyTarget> own;
    for (const drift::KeyframeRef &ref : keys) {
        KeyTarget key;
        if (!resolveKey(track, clip, ref.prop, ref.seconds, &key))
            continue;
        key.dv = ref.dv;
        own.append(key);
    }
    return own;
}

// Puts each affected track back to its pre-drag state, so every preview call starts from the press.
// A key moved over another one and back must not lose the other.
void KeyframeController::restorePreviewTracks(int track, int clip, const QList<drift::KeyframeRef> &keys)
{
    const drift::Project &original = m_app->m_previewDragBefore;
    for (const drift::KeyframeRef &ref : keys) {
        const QString prop = ref.prop;
        for (const QString &name : mirrorLinkedProps({prop})) {
            int hostTrack = track;
            int hostClip = clip;
            m_app->redirectToKeyframeHost(&hostTrack, &hostClip, name);
            if (!m_app->isValidClipIndex(hostTrack, hostClip))
                continue;
            const drift::KeyframeTrack<double> *source =
                m_app->propKeyframeTrack(original.tracks().at(hostTrack).clips.at(hostClip), name);
            if (!source)
                continue;
            drift::Clip &host = m_app->m_project.tracks()[hostTrack].clips[hostClip];
            *m_app->propKeyframeTrack(host, name, /*create=*/true) = *source;
        }
    }
}

// Lifts every key before placing any, so a key can land on the old spot of another.
void KeyframeController::relocate(const QList<Moved> &moved)
{
    for (const Moved &m : moved) {
        drift::Clip &host = m_app->m_project.tracks()[m.from.track].clips[m.from.clip];
        if (drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, m.from.prop, /*create=*/false))
            kt->removeKeyframe(m.from.rel);
    }
    for (const Moved &m : moved) {
        drift::Clip &host = m_app->m_project.tracks()[m.from.track].clips[m.from.clip];
        if (drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, m.from.prop, /*create=*/true))
            kt->setKeyframe(m.to, m.key);
    }
}

// Shared by moveKeys and previewMoveKeys. Reads the keys as they are in the project, so a preview
// caller restores its tracks first.
QList<drift::KeyframeRef> KeyframeController::applyMove(const QList<KeyTarget> &own, double dtSeconds, bool *changed)
{
    // Keys outside their clip are left where they are and do not limit the move.
    QList<KeyTarget> moving;
    drift::TimeUs low = std::numeric_limits<drift::TimeUs>::min();
    drift::TimeUs high = std::numeric_limits<drift::TimeUs>::max();
    for (const KeyTarget &key : expandLinked(own)) {
        const drift::Clip &host = m_app->m_project.tracks().at(key.track).clips.at(key.clip);
        if (key.rel < 0 || key.rel > host.timelineDuration)
            continue;
        low = qMax(low, -key.rel);
        high = qMin(high, host.timelineDuration - key.rel);
        moving.append(key);
    }
    if (moving.isEmpty())
        return {};
    const drift::TimeUs dt = qBound<drift::TimeUs>(low, drift::secondsToUs(dtSeconds), high);

    QList<Moved> moved;
    *changed = dt != 0;
    for (const KeyTarget &key : moving) {
        const drift::Clip &host = m_app->m_project.tracks().at(key.track).clips.at(key.clip);
        const drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, key.prop);
        drift::Keyframe<double> copy = kt->keyframes().value(key.rel);
        copy.value += key.dv;
        *changed = *changed || key.dv != 0.0;
        moved.append(Moved{key, key.rel + dt, copy});
    }

    QList<drift::KeyframeRef> refs;
    QList<drift::KeyframeRef> collisions;
    for (const Moved &m : moved) {
        refs.append(keyRef(m.from, m.to));
        if (m.to == m.from.rel)
            continue;
        const drift::Clip &host = m_app->m_project.tracks().at(m.from.track).clips.at(m.from.clip);
        const drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, m.from.prop);
        const bool movesAway = std::any_of(moved.cbegin(), moved.cend(), [&m](const Moved &o) {
            return o.from.track == m.from.track && o.from.clip == m.from.clip && o.from.prop == m.from.prop
                   && o.from.rel == m.to;
        });
        if (kt && kt->keyframes().contains(m.to) && !movesAway)
            collisions.append(refs.last());
    }
    setCollisions(collisions);
    if (*changed)
        relocate(moved);
    return refs;
}

void KeyframeController::setCollisions(const QList<drift::KeyframeRef> &collisions)
{
    if (m_collisions == collisions)
        return;
    m_collisions = collisions;
    emit collisionsChanged();
}

void KeyframeController::clearCollisions()
{
    setCollisions({});
}

bool KeyframeController::collides(const QString &prop, double seconds) const
{
    const qint64 us = qRound64(seconds * 1e6);
    return std::any_of(m_collisions.cbegin(), m_collisions.cend(), [&](const drift::KeyframeRef &c) {
        return c.prop == prop && qRound64(c.seconds * 1e6) == us;
    });
}

bool KeyframeController::collidesWith(const QList<drift::KeyframeRef> &refs) const
{
    return std::any_of(refs.cbegin(), refs.cend(),
                       [this](const drift::KeyframeRef &r) { return collides(r.prop, r.seconds); });
}

double KeyframeController::baseValue(int track, int clip, const QString &prop) const
{
    return m_app->propertyBaseValue(track, clip, prop, 0.0);
}

drift::KeyframeRange KeyframeController::curveRange(const QString &prop, const QList<drift::KeyframePointView> &points,
                                             double base, bool hasRange, double min, double max) const
{
    QList<KeyframeCurves::Point> pts;
    for (const drift::KeyframePointView &p : points)
        pts.append(KeyframeCurves::pointFromView(p));
    const KeyframeCurves::Range range = KeyframeCurves::valueRange(prop, pts, base, hasRange, min, max);
    return {range.min, range.max};
}

// Shared by previewStretchKeys. A factor that would merge two selected keys is refused, leaving the
// tracks at the press state, so the drag does not hand over a key that the next move cannot restore.
QList<drift::KeyframeRef> KeyframeController::applyStretch(const QList<KeyTarget> &own, double pivotSeconds, double factor)
{
    const double scale = qMax(factor, 0.05);

    QList<Moved> moved;
    for (const KeyTarget &key : expandLinked(own)) {
        const drift::Clip &host = m_app->m_project.tracks().at(key.track).clips.at(key.clip);
        if (key.rel < 0 || key.rel > host.timelineDuration)
            continue;
        const drift::TimeUs pivot = drift::secondsToUs(pivotSeconds) - host.timelineStart;
        const drift::TimeUs to = qBound<drift::TimeUs>(
            drift::TimeUs{0}, pivot + qRound64(static_cast<double>(key.rel - pivot) * scale),
            host.timelineDuration);
        const drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, key.prop);
        drift::Keyframe<double> copy = kt->keyframes().value(key.rel);
        copy.inDx *= scale;
        copy.outDx *= scale;
        moved.append(Moved{key, to, copy});
    }

    bool collides = false;
    for (qsizetype i = 0; i < moved.size() && !collides; ++i) {
        for (qsizetype j = i + 1; j < moved.size() && !collides; ++j) {
            const KeyTarget &a = moved.at(i).from;
            const KeyTarget &b = moved.at(j).from;
            collides = moved.at(i).to == moved.at(j).to && a.track == b.track && a.clip == b.clip
                       && a.prop == b.prop;
        }
    }

    QList<drift::KeyframeRef> refs;
    if (collides) {
        for (const Moved &m : moved)
            refs.append(keyRef(m.from, m.from.rel));
        return refs;
    }
    for (const Moved &m : moved)
        refs.append(keyRef(m.from, m.to));
    relocate(moved);
    return refs;
}

double KeyframeController::snapKeyTime(double seconds, double pxPerSecond, const QList<double> &otherKeyTimes,
                                       bool snap) const
{
    const double fps = std::max(1, m_app->m_project.fps());
    const double framed = std::round(seconds * fps) / fps;
    if (!snap || pxPerSecond <= 0.0)
        return framed;
    const double radius = 8.0 / pxPerSecond;
    double best = framed;
    double bestDist = radius;
    auto consider = [&](double target) {
        const double d = std::abs(target - seconds);
        if (d <= bestDist) {
            bestDist = d;
            best = target;
        }
    };
    consider(drift::usToSeconds(m_app->m_playheadUs));
    for (double t : otherKeyTimes)
        consider(t);
    return best;
}

double KeyframeController::gestureTime(double seconds, double pxPerSecond, const QList<double> &otherKeyTimes,
                                       bool suspend, bool timeline) const
{
    const bool snap = snapEnabled() && !suspend;
    if (snap && timeline) {
        const double snapped = m_app->snapTime(seconds);
        if (snapped != seconds)
            return snapped;
    }
    return snapKeyTime(seconds, pxPerSecond, otherKeyTimes, snap);
}

drift::manip::DragSession *KeyframeController::dragSession() const
{
    return m_app->drag();
}

void KeyframeController::previewTangents(int track, int clip, const QString &prop, double seconds, double inDx,
                                         double inDy, double outDx, double outDy, bool corner)
{
    m_app->previewSetKeyframeTangents(track, clip, prop, seconds, inDx, inDy, outDx, outDy, corner);
}

static QStringList propsOf(const QList<drift::KeyframeRef> &keys)
{
    QStringList props;
    for (const drift::KeyframeRef &ref : keys)
        props.append(ref.prop);
    return props;
}

QList<drift::KeyframeRef> KeyframeController::previewMoveKeys(int track, int clip, const QList<drift::KeyframeRef> &keys,
                                                 double dtSeconds)
{
    if (!m_app->isValidClipIndex(track, clip))
        return {};
    if (!m_app->previewDragActive())
        m_app->beginPreviewDrag(tr("Move keyframes"));
    restorePreviewTracks(track, clip, keys);
    bool changed = false;
    const QList<drift::KeyframeRef> refs = applyMove(resolveKeys(track, clip, keys), dtSeconds, &changed);
    m_app->emitPreviewEdit(track, clip, mirrorLinkedProps(propsOf(keys)));
    return refs;
}

QList<drift::KeyframeRef> KeyframeController::moveKeys(int track, int clip, const QList<drift::KeyframeRef> &keys,
                                          double dtSeconds)
{
    if (!m_app->isValidClipIndex(track, clip))
        return {};
    const drift::Project before = m_app->m_project;

    bool changed = false;
    const QList<drift::KeyframeRef> refs = applyMove(resolveKeys(track, clip, keys), dtSeconds, &changed);
    if (changed) {
        m_app->pushProjectEdit(before, tr("Move keyframes"));
        m_app->finishEdit(tr("Keyframes moved"));
    }
    clearCollisions();
    return refs;
}

QList<drift::KeyframeRef> KeyframeController::previewStretchKeys(int track, int clip, const QList<drift::KeyframeRef> &keys,
                                                    double pivotSeconds, double factor)
{
    if (!m_app->isValidClipIndex(track, clip))
        return {};
    if (!m_app->previewDragActive())
        m_app->beginPreviewDrag(tr("Stretch keyframes"));
    restorePreviewTracks(track, clip, keys);
    const QList<drift::KeyframeRef> refs = applyStretch(resolveKeys(track, clip, keys), pivotSeconds, factor);
    m_app->emitPreviewEdit(track, clip, mirrorLinkedProps(propsOf(keys)));
    return refs;
}

void KeyframeController::setSegmentsEasing(int track, int clip, const QList<drift::KeyframeRef> &keys,
                                           const drift::EasingSpecView &spec)
{
    const drift::Project before = m_app->m_project;
    const drift::EasingSpec easing = drift::easingSpecFromView(spec);
    bool any = false;
    for (const drift::KeyframeRef &ref : keys) {
        any = m_app->shapeKeyframeSegments(track, clip, ref.prop, ref.seconds, easing,
                                           /*allSegments=*/false)
              || any;
    }
    if (!any)
        return;
    m_app->pushProjectEdit(before, tr("Set easing"));
    m_app->finishEdit(tr("Easing set"));
}

int KeyframeController::copyKeys(int track, int clip, const QList<drift::KeyframeRef> &keys)
{
    const QList<KeyTarget> hits = resolveKeys(track, clip, keys);

    drift::TimeUs earliest = std::numeric_limits<drift::TimeUs>::max();
    for (const KeyTarget &hit : hits) {
        const drift::Clip &host = m_app->m_project.tracks().at(hit.track).clips.at(hit.clip);
        earliest = qMin(earliest, host.timelineStart + hit.rel);
    }

    QList<ClipKey> copied;
    for (const KeyTarget &hit : hits) {
        const drift::Clip &host = m_app->m_project.tracks().at(hit.track).clips.at(hit.clip);
        ClipKey entry;
        entry.prop = hit.prop;
        entry.offsetUs = host.timelineStart + hit.rel - earliest;
        entry.key = m_app->propKeyframeTrack(host, hit.prop)->keyframes().value(hit.rel);

        const bool audio = hit.prop.startsWith(QLatin1String("afx."));
        if (audio || hit.prop.startsWith(QLatin1String("fx."))) {
            const auto &effects = audio ? host.audioEffects : host.effects;
            const int index = hit.prop.section(QLatin1Char('.'), 1, 1).toInt();
            entry.catalogId = effects.at(index).catalogId;
            entry.occurrence = 0;
            for (int i = 0; i < index; ++i) {
                if (effects.at(i).catalogId == entry.catalogId)
                    ++entry.occurrence;
            }
        }
        copied.append(entry);
    }

    m_clipboard = copied;
    emit clipboardChanged();
    return m_clipboard.size();
}

QList<drift::KeyframeRef> KeyframeController::pasteKeys(int track, int clip, double atSeconds)
{
    if (m_clipboard.isEmpty() || !m_app->isValidClipIndex(track, clip))
        return {};
    const drift::Project before = m_app->m_project;

    QSet<QString> offered;
    for (const drift::KeyframePropEntry &row : animatableProperties(track, clip)) {
        for (const QString &name : row.tracks)
            offered.insert(name);
    }

    // An effect key follows its effect to the target: same catalogId, same occurrence among those.
    const auto remap = [this, track, clip](const ClipKey &entry, QString *prop) {
        const bool audio = entry.prop.startsWith(QLatin1String("afx."));
        if (!audio && !entry.prop.startsWith(QLatin1String("fx."))) {
            *prop = entry.prop;
            return true;
        }
        const drift::Clip *host = m_app->effectHostClip(
            track, clip, audio ? drift::AdjustmentKind::AudioEffects : drift::AdjustmentKind::VideoEffects);
        if (!host)
            return false;
        const auto &effects = audio ? host->audioEffects : host->effects;
        int seen = 0;
        for (int i = 0; i < effects.size(); ++i) {
            if (effects.at(i).catalogId != entry.catalogId)
                continue;
            if (seen++ == entry.occurrence) {
                const QString kind = audio ? QStringLiteral("afx") : QStringLiteral("fx");
                *prop = QStringLiteral("%1.%2.%3").arg(kind).arg(i).arg(entry.prop.section(QLatin1Char('.'), 2));
                return true;
            }
        }
        return false;
    };

    const drift::TimeUs base = drift::secondsToUs(atSeconds);
    QList<drift::KeyframeRef> pasted;
    int skipped = 0;
    for (const ClipKey &entry : m_clipboard) {
        QString prop;
        if (!remap(entry, &prop) || !offered.contains(prop)) {
            ++skipped;
            continue;
        }
        int hostTrack = track;
        int hostClip = clip;
        m_app->redirectToKeyframeHost(&hostTrack, &hostClip, prop);
        if (!m_app->isValidClipIndex(hostTrack, hostClip)) {
            ++skipped;
            continue;
        }
        drift::Clip &host = m_app->m_project.tracks()[hostTrack].clips[hostClip];
        const drift::TimeUs rel = base + entry.offsetUs - host.timelineStart;
        if (rel < 0 || rel > host.timelineDuration) {
            ++skipped;
            continue;
        }
        drift::KeyframeTrack<double> *kt = m_app->propKeyframeTrack(host, prop, /*create=*/true);
        if (!kt) {
            ++skipped;
            continue;
        }
        const drift::TimeUs existing = kt->nearestKeyframe(rel, drift::kKeyframeToleranceUs);
        const drift::TimeUs time = existing >= 0 ? existing : rel;
        kt->setEnabled(true);
        kt->setKeyframe(time, entry.key);
        pasted.append(drift::KeyframeRef{prop, drift::usToSeconds(host.timelineStart + time)});
    }

    if (!pasted.isEmpty()) {
        m_app->pushProjectEdit(before, tr("Paste keyframes"));
        m_app->finishEdit(tr("Keyframes pasted"));
    }
    if (skipped > 0)
        m_app->setLastMessage(tr("%n keyframe(s) not pasted", "", skipped), QStringLiteral("warning"));
    return pasted;
}

#include "moc_KeyframeController.cpp"
