#include "core/project/sources/SourcesJson.h"

#include <QCoreApplication>
#include <QDebug>

#include <algorithm>
#include <cmath>

namespace drift {

namespace {

// A light's keyframeable scalars, in the order model3dKeyframeProperties lists them.
const QStringList &lightScalarNames()
{
    static const QStringList names{QStringLiteral("x"),      QStringLiteral("y"),
                                   QStringLiteral("z"),      QStringLiteral("intensity"),
                                   QStringLiteral("radius"), QStringLiteral("cone"),
                                   QStringLiteral("aimX"),   QStringLiteral("aimY")};
    return names;
}

// "light<n>_<name>" -> the light's index and the name. False for anything else.
bool parseLightKey(const QString &key, int *index, QString *name)
{
    if (!key.startsWith(QLatin1String("light")) || key.size() < 8 || key.at(6) != QLatin1Char('_'))
        return false;
    const int n = key.at(5).digitValue();
    if (n < 1 || n > kModelLightCount)
        return false;
    *index = n - 1;
    *name = key.mid(7);
    return true;
}

double *lightScalar(ModelLight &light, const QString &name)
{
    if (name == QLatin1String("x"))
        return &light.x;
    if (name == QLatin1String("y"))
        return &light.y;
    if (name == QLatin1String("z"))
        return &light.z;
    if (name == QLatin1String("intensity"))
        return &light.intensity;
    if (name == QLatin1String("radius"))
        return &light.radius;
    if (name == QLatin1String("cone"))
        return &light.cone;
    if (name == QLatin1String("aimX"))
        return &light.aimX;
    if (name == QLatin1String("aimY"))
        return &light.aimY;
    return nullptr;
}

double clampLightScalar(const QString &name, double value)
{
    if (name == QLatin1String("x") || name == QLatin1String("y"))
        return std::clamp(value, -1.0, 2.0);
    if (name == QLatin1String("z"))
        return std::clamp(value, -3.0, 3.0);
    if (name == QLatin1String("intensity"))
        return std::clamp(value, 0.0, 4.0);
    if (name == QLatin1String("radius"))
        return std::clamp(value, 0.05, 5.0);
    if (name == QLatin1String("cone"))
        return std::clamp(value, 10.0, 180.0);
    return std::clamp(value, 0.0, 1.0); // aimX, aimY
}

// How far out, in clip heights, an old directional light is stood, and the reach it is given.
// Brightness is raised by the falloff at that distance, so the model's centre is lit as before.
constexpr double kSunDistance = 2.5;
constexpr double kSunReach = 5.0;
constexpr double kSunGain = 1.0 + (kSunDistance * kSunDistance) / (kSunReach * kSunReach);

// The point kSunDistance out along an old key light's direction, as light x, y, z. That light was
// screen-space (+x right, +y up, +z toward the viewer); this frame runs y down and z away.
QVector3D sunPosition(double yawDeg, double pitchDeg, double aspect)
{
    const double yaw = yawDeg * M_PI / 180.0;
    const double pitch = pitchDeg * M_PI / 180.0;
    const double dx = std::sin(yaw) * std::cos(pitch);
    const double dy = std::sin(pitch);
    const double dz = std::cos(yaw) * std::cos(pitch);
    return QVector3D(float(0.5 + kSunDistance * dx / std::max(1e-3, aspect)), float(0.5 - kSunDistance * dy),
                     float(-kSunDistance * dz));
}

// What a model from before format 15 carried for its one directional key light.
struct LegacyKeyLight
{
    double yaw = 30.0;
    double pitch = 20.0;
    double intensity = 1.0;
    KeyframeTrack<double> yawTrack;
    KeyframeTrack<double> pitchTrack;
    KeyframeTrack<double> intensityTrack;
};

// Before format 15 a model had one directional key light (lightYaw, lightPitch, lightIntensity).
// It becomes light 1, stood out along that direction; keys on any of the three are resampled onto
// the light's position and brightness at the same times.
void migrateKeyLight(Model3dSource &m, const LegacyKeyLight &legacy, double aspect)
{
    const double yaw = legacy.yaw;
    const double pitch = legacy.pitch;
    const double intensity = std::max(0.0, legacy.intensity);
    const KeyframeTrack<double> &yawTrack = legacy.yawTrack;
    const KeyframeTrack<double> &pitchTrack = legacy.pitchTrack;
    const KeyframeTrack<double> &intensityTrack = legacy.intensityTrack;

    m.lights = defaultModelLights();
    ModelLight &light = m.lights[0];
    light.enabled = true;
    light.color = QColor(Qt::white);
    light.radius = kSunReach;
    const QVector3D at = sunPosition(yaw, pitch, aspect);
    setModel3dScalar(m, QStringLiteral("light1_x"), at.x());
    setModel3dScalar(m, QStringLiteral("light1_y"), at.y());
    setModel3dScalar(m, QStringLiteral("light1_z"), at.z());
    setModel3dScalar(m, QStringLiteral("light1_intensity"), intensity * kSunGain);
    for (int n = 1; n < kModelLightCount; ++n)
        m.lights[static_cast<std::size_t>(n)].enabled = false;

    QList<TimeUs> times = yawTrack.keyframes().keys();
    times.append(pitchTrack.keyframes().keys());
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    if (!times.isEmpty()) {
        KeyframeTrack<double> x;
        KeyframeTrack<double> y;
        KeyframeTrack<double> z;
        for (const TimeUs t : times) {
            const QVector3D p = sunPosition(yawTrack.isEmpty() ? yaw : yawTrack.evaluateAt(t),
                                            pitchTrack.isEmpty() ? pitch : pitchTrack.evaluateAt(t), aspect);
            x.setKeyframe(t, clampLightScalar(QStringLiteral("x"), p.x()));
            y.setKeyframe(t, clampLightScalar(QStringLiteral("y"), p.y()));
            z.setKeyframe(t, clampLightScalar(QStringLiteral("z"), p.z()));
        }
        m.keyframes.insert(QStringLiteral("light1_x"), x);
        m.keyframes.insert(QStringLiteral("light1_y"), y);
        m.keyframes.insert(QStringLiteral("light1_z"), z);
    }
    if (!intensityTrack.isEmpty()) {
        KeyframeTrack<double> gained;
        for (auto it = intensityTrack.keyframes().cbegin(); it != intensityTrack.keyframes().cend(); ++it)
            gained.setKeyframe(it.key(), clampLightScalar(QStringLiteral("intensity"),
                                                          std::max(0.0, intensityTrack.evaluateAt(it.key())) * kSunGain));
        m.keyframes.insert(QStringLiteral("light1_intensity"), gained);
    }
}

} // namespace

ModelLight modelKeyLight(double yawDeg, double pitchDeg, double intensity, double aspect)
{
    const QVector3D at = sunPosition(yawDeg, pitchDeg, aspect);
    ModelLight light;
    light.enabled = true;
    light.color = QColor(Qt::white);
    light.radius = kSunReach;
    light.x = clampLightScalar(QStringLiteral("x"), at.x());
    light.y = clampLightScalar(QStringLiteral("y"), at.y());
    light.z = clampLightScalar(QStringLiteral("z"), at.z());
    light.intensity = clampLightScalar(QStringLiteral("intensity"), intensity * kSunGain);
    return light;
}

std::array<ModelLight, kModelLightCount> defaultModelLights()
{
    std::array<ModelLight, kModelLightCount> lights;
    // A warm key up and to the right, standing where the old default key light pointed from.
    lights[0].enabled = true;
    lights[0].x = 1.6;
    lights[0].y = -0.35;
    lights[0].z = -2.0;
    lights[0].color = QColor(QStringLiteral("#fff1e0"));
    lights[0].intensity = 1.25;
    lights[0].radius = 5.0;
    // A cool fill from the left, a top light and a rim behind: off until wanted.
    lights[1].x = -0.6;
    lights[1].y = 0.3;
    lights[1].z = -1.5;
    lights[1].color = QColor(QStringLiteral("#9fc4ff"));
    lights[1].intensity = 0.6;
    lights[2].x = 0.5;
    lights[2].y = -0.8;
    lights[2].z = -0.5;
    lights[3].x = 0.5;
    lights[3].y = 0.2;
    lights[3].z = 2.0;
    lights[3].color = QColor(QStringLiteral("#ff6fb0"));
    return lights;
}

TimeUs Model3dSource::animationDurationUs() const
{
    if (animation < 0 || animation >= animations.size())
        return 0;
    return animations.at(animation).durationUs;
}

bool Model3dSource::isAnimated() const
{
    for (auto it = keyframes.constBegin(); it != keyframes.constEnd(); ++it) {
        if (!it->isEmpty() && it->enabled())
            return true;
    }
    return false;
}

Model3dSource Model3dSource::resolvedAt(TimeUs clipTimeUs) const
{
    Model3dSource out = *this;
    for (auto it = keyframes.constBegin(); it != keyframes.constEnd(); ++it) {
        if (!it->isEmpty() && it->enabled())
            setModel3dScalar(out, it.key(), it->evaluateAt(clipTimeUs));
    }
    out.keyframes.clear();
    return out;
}

QJsonObject Model3dSource::toJson() const
{
    return QJsonDocument::fromJson(json::write(*this)).object();
}

Expected<Model3dSource> Model3dSource::fromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return Model3dSource{};
    json::Generic doc = json::toGeneric(o);
    const LegacyPose legacy = takeModel3dLegacyPoseJson(doc);
    migrateModel3dJson(doc);
    Expected<Model3dSource> m = json::readGeneric<Model3dSource>(doc);
    if (!m) {
        qWarning().noquote() << "Unreadable 3D model:" << m.error();
        return m;
    }
    m->legacyPose = legacy;
    return m;
}

namespace {

using Object = json::Generic::object_t;

json::Generic *member(json::Generic &value, std::string_view key)
{
    auto *object = value.get_if<Object>();
    if (!object)
        return nullptr;
    const auto it = object->find(key);
    return it == object->end() ? nullptr : &it->second;
}

double numberOr(json::Generic &object, std::string_view key, double fallback)
{
    const json::Generic *value = member(object, key);
    return value && value->is_number() ? value->as_number() : fallback;
}

KeyframeTrack<double> trackFromJson(json::Generic &track)
{
    migrateKeyframesJson(track);
    const Expected<KeyframeTrack<double>> parsed = json::readGeneric<KeyframeTrack<double>>(track);
    if (!parsed) {
        qWarning().noquote() << "Ignoring unreadable keyframes:" << parsed.error();
        return {};
    }
    return *parsed;
}

} // namespace

// S5
Model3dSource::LegacyPose takeModel3dLegacyPoseJson(json::Generic &model)
{
    Model3dSource::LegacyPose legacy;
    auto *object = model.get_if<Object>();
    if (!object)
        return legacy;
    static const QStringList legacyKeys{QStringLiteral("scale"), QStringLiteral("depth"), QStringLiteral("rotX"),
                                        QStringLiteral("rotY"), QStringLiteral("rotZ")};
    for (const QString &key : legacyKeys) {
        const std::string name = key.toStdString();
        if (!object->contains(std::string_view(name)))
            continue;
        legacy.present = true;
        const double v = numberOr(model, name, 0.0);
        if (key == legacyKeys.at(0))
            legacy.scale = std::max(0.01, v);
        else if (key == legacyKeys.at(1))
            legacy.depth = std::clamp(v, 0.0, 1.0);
        else if (key == legacyKeys.at(2))
            legacy.rotX = v;
        else if (key == legacyKeys.at(3))
            legacy.rotY = v;
        else
            legacy.rotZ = v;
        object->erase(std::string_view(name));
    }
    json::Generic *keyframes = member(model, "keyframes");
    auto *tracks = keyframes ? keyframes->get_if<Object>() : nullptr;
    if (!tracks)
        return legacy;
    for (const QString &key : legacyKeys) {
        const std::string name = key.toStdString();
        const auto it = tracks->find(std::string_view(name));
        if (it == tracks->end())
            continue;
        legacy.present = true;
        legacy.keyframes.insert(key, trackFromJson(it->second));
        tracks->erase(std::string_view(name));
    }
    return legacy;
}

// E1, S6 and S7
void migrateModel3dJson(json::Generic &model)
{
    auto *object = model.get_if<Object>();
    if (!object || object->empty())
        return;
    json::Generic *keyframes = member(model, "keyframes");
    auto *tracks = keyframes ? keyframes->get_if<Object>() : nullptr;
    if (tracks) {
        for (auto &entry : *tracks)
            migrateKeyframesJson(entry.second);
    }
    if (!object->contains(std::string_view("loop")))
        model["loop"].data = std::string("hold");

    const bool keyLight = object->contains(std::string_view("lightYaw")) && !object->contains(std::string_view("light1_enabled"));
    LegacyKeyLight legacy;
    if (keyLight) {
        legacy.yaw = numberOr(model, "lightYaw", legacy.yaw);
        legacy.pitch = numberOr(model, "lightPitch", legacy.pitch);
        legacy.intensity = numberOr(model, "lightIntensity", legacy.intensity);
        // A disabled or empty track is no track, as it never moved the light.
        const auto take = [tracks](const char *key) {
            KeyframeTrack<double> track;
            if (tracks) {
                const auto it = tracks->find(std::string_view(key));
                if (it != tracks->end()) {
                    track = trackFromJson(it->second);
                    tracks->erase(std::string_view(key));
                }
            }
            return !track.isEmpty() && track.enabled() ? track : KeyframeTrack<double>();
        };
        legacy.yawTrack = take("lightYaw");
        legacy.pitchTrack = take("lightPitch");
        legacy.intensityTrack = take("lightIntensity");
    }
    for (const char *key : {"lightYaw", "lightPitch", "lightIntensity"})
        object->erase(std::string_view(key));
    if (!keyLight)
        return;

    Expected<Model3dSource> parsed = json::readGeneric<Model3dSource>(model);
    if (!parsed)
        return;
    // The clip's rect is the box's front face, so the box gives the light frame's aspect.
    const QVector3D extent = parsed->aabbMax - parsed->aabbMin;
    const double aspect = extent.x() > 1e-6f && extent.y() > 1e-6f ? double(extent.x()) / extent.y() : 1.0;
    migrateKeyLight(*parsed, legacy, aspect);
    model = json::toGeneric(*parsed);
}

namespace json::wire {

void model3dFromWire(Model3dSource &m, const Model3dJson &in)
{
    m = Model3dSource{};
    m.path = in.path;
    for (const Model3dAnimationRef &a : in.animations)
        m.animations.append(a);
    m.aabbMin = QVector3D(float(in.aabbMin[0]), float(in.aabbMin[1]), float(in.aabbMin[2]));
    m.aabbMax = QVector3D(float(in.aabbMax[0]), float(in.aabbMax[1]), float(in.aabbMax[2]));
    m.animation = in.animation;
    if (in.loop)
        m.loop = *in.loop;
    m.startOffsetUs = in.startOffsetUs;
    const auto scalar = [&m](const char *key, const std::optional<double> &value) {
        if (value)
            setModel3dScalar(m, QString::fromLatin1(key), *value);
    };
    scalar("ambient", in.ambient);
    scalar("modelScale", in.modelScale);
    scalar("modelScaleZ", in.modelScaleZ);
#define DRIFT_LIGHT_READ(n)                                                                            \
    scalar("light" #n "_aimX", in.light##n##_aimX);                                                    \
    scalar("light" #n "_aimY", in.light##n##_aimY);                                                    \
    scalar("light" #n "_cone", in.light##n##_cone);                                                    \
    scalar("light" #n "_intensity", in.light##n##_intensity);                                          \
    scalar("light" #n "_radius", in.light##n##_radius);                                                \
    scalar("light" #n "_x", in.light##n##_x);                                                          \
    scalar("light" #n "_y", in.light##n##_y);                                                          \
    scalar("light" #n "_z", in.light##n##_z);                                                          \
    if (in.light##n##_enabled)                                                                         \
        setModel3dLightOption(m, QStringLiteral("light" #n "_enabled"), *in.light##n##_enabled);       \
    if (in.light##n##_color)                                                                           \
        setModel3dLightOption(m, QStringLiteral("light" #n "_color"), *in.light##n##_color);
    DRIFT_LIGHT_READ(1)
    DRIFT_LIGHT_READ(2)
    DRIFT_LIGHT_READ(3)
    DRIFT_LIGHT_READ(4)
#undef DRIFT_LIGHT_READ
    if (in.keyframes)
        m.keyframes = *in.keyframes;
}

Model3dJson model3dToWire(const Model3dSource &m)
{
    Model3dJson out;
    out.path = m.path;
    out.animations.assign(m.animations.begin(), m.animations.end());
    out.aabbMin = {double(m.aabbMin.x()), double(m.aabbMin.y()), double(m.aabbMin.z())};
    out.aabbMax = {double(m.aabbMax.x()), double(m.aabbMax.y()), double(m.aabbMax.z())};
    out.animation = m.animation;
    out.loop = m.loop;
    out.startOffsetUs = m.startOffsetUs;
    out.ambient = m.ambient;
    out.modelScale = m.modelScale;
    out.modelScaleZ = m.modelScaleZ;
#define DRIFT_LIGHT_WRITE(n)                                                                           \
    out.light##n##_aimX = m.lights[n - 1].aimX;                                                        \
    out.light##n##_aimY = m.lights[n - 1].aimY;                                                        \
    out.light##n##_color = m.lights[n - 1].color.name();                                               \
    out.light##n##_cone = m.lights[n - 1].cone;                                                        \
    out.light##n##_enabled = m.lights[n - 1].enabled;                                                  \
    out.light##n##_intensity = m.lights[n - 1].intensity;                                              \
    out.light##n##_radius = m.lights[n - 1].radius;                                                    \
    out.light##n##_x = m.lights[n - 1].x;                                                              \
    out.light##n##_y = m.lights[n - 1].y;                                                              \
    out.light##n##_z = m.lights[n - 1].z;
    DRIFT_LIGHT_WRITE(1)
    DRIFT_LIGHT_WRITE(2)
    DRIFT_LIGHT_WRITE(3)
    DRIFT_LIGHT_WRITE(4)
#undef DRIFT_LIGHT_WRITE
    out.keyframes = savedTracks(m.keyframes);
    return out;
}

} // namespace json::wire

const QStringList &model3dKeyframeProperties()
{
    static const QStringList keys = [] {
        QStringList out{QStringLiteral("ambient"), QStringLiteral("modelScale"), QStringLiteral("modelScaleZ")};
        for (int n = 1; n <= kModelLightCount; ++n) {
            for (const QString &name : lightScalarNames())
                out.append(QStringLiteral("light%1_%2").arg(n).arg(name));
        }
        return out;
    }();
    return keys;
}

bool model3dScalar(const Model3dSource &source, const QString &key, double *out)
{
    double v = 0.0;
    int index = 0;
    QString name;
    if (key == QLatin1String("ambient")) {
        v = source.ambient;
    } else if (key == QLatin1String("modelScale")) {
        v = source.modelScale;
    } else if (key == QLatin1String("modelScaleZ")) {
        v = source.modelScaleZ;
    } else if (parseLightKey(key, &index, &name)) {
        ModelLight light = source.lights[size_t(index)];
        const double *field = lightScalar(light, name);
        if (!field)
            return false;
        v = *field;
    } else {
        return false;
    }
    if (out)
        *out = v;
    return true;
}

bool setModel3dScalar(Model3dSource &source, const QString &key, double value)
{
    int index = 0;
    QString name;
    if (key == QLatin1String("ambient")) {
        source.ambient = std::clamp(value, 0.0, 1.0);
        return true;
    }
    if (key == QLatin1String("modelScale")) {
        source.modelScale = std::clamp(value, 0.01, 100.0);
        return true;
    }
    if (key == QLatin1String("modelScaleZ")) {
        source.modelScaleZ = std::clamp(value, 0.01, 100.0);
        return true;
    }
    if (!parseLightKey(key, &index, &name))
        return false;
    double *field = lightScalar(source.lights[size_t(index)], name);
    if (!field)
        return false;
    *field = clampLightScalar(name, value);
    return true;
}

bool setModel3dLightOption(Model3dSource &source, const QString &key, const QVariant &value)
{
    int index = 0;
    QString name;
    if (!parseLightKey(key, &index, &name))
        return false;
    ModelLight &light = source.lights[size_t(index)];
    if (name == QLatin1String("enabled")) {
        light.enabled = value.toBool();
        return true;
    }
    if (name == QLatin1String("color")) {
        const QColor c = value.typeId() == QMetaType::QColor ? value.value<QColor>() : QColor(value.toString());
        if (!c.isValid())
            return false;
        light.color = c;
        return true;
    }
    return false;
}

QString model3dKeyframeLabel(const QString &key)
{
    if (key == QLatin1String("ambient"))
        return QCoreApplication::translate("Model3dSource", "Ambient light");
    if (key == QLatin1String("modelScale"))
        return QCoreApplication::translate("Model3dSource", "Model scale");
    if (key == QLatin1String("modelScaleZ"))
        return QCoreApplication::translate("Model3dSource", "Model depth scale");
    int index = 0;
    QString name;
    if (!parseLightKey(key, &index, &name))
        return key;
    QString what;
    if (name == QLatin1String("x"))
        what = QCoreApplication::translate("Model3dSource", "left / right");
    else if (name == QLatin1String("y"))
        what = QCoreApplication::translate("Model3dSource", "up / down");
    else if (name == QLatin1String("z"))
        what = QCoreApplication::translate("Model3dSource", "near / far");
    else if (name == QLatin1String("intensity"))
        what = QCoreApplication::translate("Model3dSource", "brightness");
    else if (name == QLatin1String("radius"))
        what = QCoreApplication::translate("Model3dSource", "reach");
    else if (name == QLatin1String("cone"))
        what = QCoreApplication::translate("Model3dSource", "spot angle");
    else if (name == QLatin1String("aimX"))
        what = QCoreApplication::translate("Model3dSource", "aim left / right");
    else if (name == QLatin1String("aimY"))
        what = QCoreApplication::translate("Model3dSource", "aim up / down");
    else
        return key;
    return QCoreApplication::translate("Model3dSource", "Light %1 %2").arg(index + 1).arg(what);
}

} // namespace drift

namespace drift::json {

template Expected<Model3dSource> read<Model3dSource>(QByteArrayView);
template Expected<Model3dSource> readTolerant<Model3dSource>(QByteArrayView);
template QByteArray write<Model3dSource>(const Model3dSource &, bool);

} // namespace drift::json
