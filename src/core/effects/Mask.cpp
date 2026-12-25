#include "core/effects/Mask.h"

#include "core/effects/EffectJson.h"

namespace drift {

QString maskShapeToString(MaskShape shape)
{
    return json::enumName(shape);
}

MaskShape maskShapeFromString(const QString &shape)
{
    // "matte" is what Media was called before v5.
    if (shape == QStringLiteral("matte"))
        return MaskShape::Media;
    return json::enumFromName<MaskShape>(shape).value_or(MaskShape::None);
}

QString maskMediaFitToString(MaskMediaFit fit)
{
    return json::enumName(fit);
}

MaskMediaFit maskMediaFitFromString(const QString &fit)
{
    return json::enumFromName<MaskMediaFit>(fit).value_or(MaskMediaFit::Stretch);
}

QString maskMediaChannelToString(MaskMediaChannel channel)
{
    return json::enumName(channel);
}

MaskMediaChannel maskMediaChannelFromString(const QString &channel)
{
    return json::enumFromName<MaskMediaChannel>(channel).value_or(MaskMediaChannel::Luma);
}

QString maskMediaTimeBaseToString(MaskMediaTimeBase base)
{
    return json::enumName(base);
}

MaskMediaTimeBase maskMediaTimeBaseFromString(const QString &base)
{
    return json::enumFromName<MaskMediaTimeBase>(base).value_or(MaskMediaTimeBase::HostSource);
}

QString maskOpToString(MaskOp op)
{
    return json::enumName(op);
}

MaskOp maskOpFromString(const QString &op)
{
    return json::enumFromName<MaskOp>(op).value_or(MaskOp::Add);
}

void migrateMaskJson(json::Generic &mask)
{
    using Object = json::Generic::object_t;
    auto *object = mask.get_if<Object>();
    if (!object)
        return;

    // M1: media was called "matte" before v5, and only ever backed a segmentation cutout.
    const std::pair<const char *, const char *> renames[] = {{"mattePath", "mediaPath"},
                                                             {"matteFgrPath", "mediaFgrPath"},
                                                             {"matteSrcOffsetUs", "mediaSrcOffsetUs"}};
    for (const auto &[from, to] : renames) {
        const auto it = object->find(std::string_view(from));
        if (it == object->end())
            continue;
        if (!object->contains(std::string_view(to))) {
            json::Generic value = it->second;
            mask[to] = std::move(value);
        }
        object->erase(std::string_view(from));
    }

    // M2: a pre-v5 matte had no geometry. Media is placed by that rect, so the defaults would
    // shrink an old cutout to 60% and crop the subject; full-frame is what it always rendered as.
    const auto shape = object->find(std::string_view("shape"));
    if (shape != object->end() && shape->second.is_string() && shape->second.get_string() == "matte") {
        shape->second.data = std::string("media");
        for (const char *key : {"x", "y"})
            mask[key].data = 0.5;
        for (const char *key : {"w", "h"})
            mask[key].data = 1.0;
        for (const char *key : {"rotation", "feather"})
            mask[key].data = 0.0;
    }

    // M3: shapes of a vertex that no version wrote. Three to five numbers read as the point alone,
    // and fewer than two were skipped.
    const auto fixVertices = [](json::Generic &list) {
        auto *vertices = list.get_if<json::Generic::array_t>();
        if (!vertices)
            return;
        std::erase_if(*vertices, [](json::Generic &v) {
            auto *a = v.get_if<json::Generic::array_t>();
            return !a || a->size() < 2;
        });
        for (json::Generic &v : *vertices) {
            auto &a = v.get_array();
            if (a.size() < 6)
                a.resize(2);
            else if (a.size() > 7)
                a.resize(7);
        }
    };
    if (const auto it = object->find(std::string_view("points")); it != object->end())
        fixVertices(it->second);
    if (const auto it = object->find(std::string_view("pathKeys")); it != object->end()) {
        if (auto *entries = it->second.get_if<json::Generic::array_t>()) {
            std::erase_if(*entries, [](json::Generic &e) {
                auto *a = e.get_if<json::Generic::array_t>();
                return !a || a->size() < 2;
            });
            for (json::Generic &e : *entries) {
                auto &a = e.get_array();
                a.resize(2);
                fixVertices(a[1]);
            }
        }
    }

    if (const auto it = object->find(std::string_view("keyframes")); it != object->end()) {
        if (auto *tracks = it->second.get_if<Object>()) {
            for (auto &entry : *tracks)
                migrateKeyframesJson(entry.second);
        }
    }
}

const QStringList &maskKeyframeProperties()
{
    static const QStringList props{QStringLiteral("x"),        QStringLiteral("y"),
                                   QStringLiteral("w"),        QStringLiteral("h"),
                                   QStringLiteral("rotation"), QStringLiteral("feather"),
                                   QStringLiteral("roundness")};
    return props;
}

TimeUs Mask::patchKeyAt(TimeUs mediaUs, TimeUs tolerance) const
{
    if (mediaPatches.isEmpty())
        return -1;
    auto it = mediaPatches.lowerBound(mediaUs);
    TimeUs best = -1;
    TimeUs bestDistance = tolerance + 1;
    if (it != mediaPatches.constEnd() && it.key() - mediaUs < bestDistance) {
        best = it.key();
        bestDistance = it.key() - mediaUs;
    }
    if (it != mediaPatches.constBegin()) {
        --it;
        if (mediaUs - it.key() < bestDistance)
            best = it.key();
    }
    return best;
}

QString Mask::patchAt(TimeUs mediaUs, TimeUs tolerance) const
{
    const TimeUs key = patchKeyAt(mediaUs, tolerance);
    return key < 0 ? QString() : mediaPatches.value(key);
}

bool Mask::isAnimated() const
{
    // One path key is a static shape, not an animation — two are needed before anything moves.
    if (pathKeys.size() > 1)
        return true;
    for (auto it = keyframes.constBegin(); it != keyframes.constEnd(); ++it) {
        if (!it->isEmpty() && it->enabled())
            return true;
    }
    return false;
}

double Mask::valueAt(const QString &key, TimeUs maskTimeUs) const
{
    const auto it = keyframes.constFind(key);
    if (it != keyframes.constEnd() && !it->isEmpty())
        return it->evaluateAt(maskTimeUs);

    if (key == QStringLiteral("x"))
        return x;
    if (key == QStringLiteral("y"))
        return y;
    if (key == QStringLiteral("w"))
        return w;
    if (key == QStringLiteral("h"))
        return h;
    if (key == QStringLiteral("rotation"))
        return rotation;
    if (key == QStringLiteral("feather"))
        return feather;
    if (key == QStringLiteral("roundness"))
        return roundness;
    return 0.0;
}

namespace {

// Vertices between the two bracketing keys. A vertex-count mismatch means the path was
// reshaped rather than moved, and there is no honest correspondence between the two lists, so the
// earlier key holds until the later one arrives.
QVector<ShapeVertex> verticesAt(const QMap<TimeUs, QVector<ShapeVertex>> &pathKeys, TimeUs maskTimeUs,
                                const QVector<ShapeVertex> &fallback)
{
    if (pathKeys.isEmpty())
        return fallback;
    if (pathKeys.size() == 1)
        return pathKeys.first();

    auto after = pathKeys.lowerBound(maskTimeUs);
    if (after == pathKeys.constEnd())
        return std::prev(after).value();
    if (after.key() == maskTimeUs || after == pathKeys.constBegin())
        return after.value();

    const auto before = std::prev(after);
    const QVector<ShapeVertex> &a = before.value();
    const QVector<ShapeVertex> &b = after.value();
    if (a.size() != b.size())
        return a;

    const double span = double(after.key() - before.key());
    const double t = span > 0.0 ? double(maskTimeUs - before.key()) / span : 0.0;

    QVector<ShapeVertex> out = a;
    for (int i = 0; i < a.size(); ++i) {
        out[i].p = a.at(i).p + (b.at(i).p - a.at(i).p) * t;
        out[i].in = a.at(i).in + (b.at(i).in - a.at(i).in) * t;
        out[i].out = a.at(i).out + (b.at(i).out - a.at(i).out) * t;
    }
    return out;
}

} // namespace

Mask Mask::resolvedAt(TimeUs maskTimeUs) const
{
    Mask out = *this;
    for (auto it = keyframes.constBegin(); it != keyframes.constEnd(); ++it) {
        if (it->isEmpty())
            continue;
        const double value = it->evaluateAt(maskTimeUs);
        const QString &key = it.key();
        if (key == QStringLiteral("x"))
            out.x = value;
        else if (key == QStringLiteral("y"))
            out.y = value;
        else if (key == QStringLiteral("w"))
            out.w = value;
        else if (key == QStringLiteral("h"))
            out.h = value;
        else if (key == QStringLiteral("rotation"))
            out.rotation = value;
        else if (key == QStringLiteral("feather"))
            out.feather = value;
        else if (key == QStringLiteral("roundness"))
            out.roundness = value;
    }
    if (!pathKeys.isEmpty())
        out.vertices = verticesAt(pathKeys, maskTimeUs, vertices);
    return out;
}

bool masksAreInert(const QList<Mask> &masks)
{
    for (const Mask &mask : masks) {
        if (mask.contributes())
            return false;
    }
    return true;
}

Mask fullFrameMediaMask(const QString &path, TimeUs srcOffsetUs)
{
    Mask mask;
    mask.shape = MaskShape::Media;
    mask.mediaPath = path;
    mask.mediaSrcOffsetUs = srcOffsetUs;
    mask.w = 1.0;
    mask.h = 1.0;
    return mask;
}

} // namespace drift
