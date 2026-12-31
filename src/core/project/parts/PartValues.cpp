#include "core/project/parts/PartValues.h"

#include "core/project/parts/PartTypes.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>

namespace drift::parts {

namespace {

QByteArray compact(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject parsed(const QByteArray &bytes)
{
    return QJsonDocument::fromJson(bytes).object();
}

template <class T>
QJsonValue written(const T &value)
{
    // Wrapped, because QJsonDocument does not take a bare number or string.
    return QJsonDocument::fromJson('[' + json::write(value) + ']').array().at(0);
}

// `value` read tolerantly as T and written again, with only the keys it had.
template <class T>
Expected<QJsonObject> reduced(const QJsonObject &value)
{
    const auto read = json::readTolerant<T>(compact(value));
    if (!read)
        return std::unexpected(read.error());
    QJsonObject out = parsed(json::write(*read));
    for (const QString &key : out.keys()) {
        if (!value.contains(key))
            out.remove(key);
    }
    return out;
}

Expected<QJsonObject> reducedClip(const QJsonObject &clip)
{
    // A type this build does not know makes a placeholder, which needs the clip as it is.
    if ((clip.contains(QStringLiteral("type")) && !isKnownClipType(clip.value(QStringLiteral("type")).toString()))
        || (clip.contains(QStringLiteral("adjustmentKind"))
            && !isKnownAdjustmentKind(clip.value(QStringLiteral("adjustmentKind")).toString())))
        return clip;
    // Some payloads are only written for their own clip type, which a feature entry does not state.
    QJsonObject out;
    QJsonObject rest = clip;
    for (const QString &key : clipTypeKeys()) {
        if (!clip.contains(key))
            continue;
        if (const auto read = json::readTolerant<Clip>(compact({{key, clip.value(key)}})); !read)
            return std::unexpected(read.error());
        else if (key == QLatin1String("light"))
            out.insert(key, written(read->light));
        else if (key == QLatin1String("lens"))
            out.insert(key, written(read->lens));
        else if (key == QLatin1String("model3d"))
            out.insert(key, written(read->model3d));
        else if (key == QLatin1String("vector"))
            out.insert(key, written(read->vector));
        else if (key == QLatin1String("pdf"))
            out.insert(key, written(read->pdf));
        else
            out.insert(key, written(read->procedural));
        rest.remove(key);
    }
    const auto known = reduced<Clip>(rest);
    if (!known)
        return known;
    for (auto it = known->constBegin(); it != known->constEnd(); ++it)
        out.insert(it.key(), it.value());
    return out;
}

} // namespace

Expected<Clip> readClipJson(const QJsonObject &clip)
{
    return json::read<Clip>(compact(clip));
}

Expected<Track> readTrackJson(const QJsonObject &track)
{
    return json::read<Track>(compact(track));
}

Expected<SavedAsset> readAssetJson(const QJsonObject &asset)
{
    return json::read<SavedAsset>(compact(asset));
}

Expected<TranscriptPtr> readTranscriptJson(const QJsonObject &transcript)
{
    auto read = json::read<Transcript>(compact(transcript));
    if (!read)
        return std::unexpected(read.error());
    return std::make_shared<const Transcript>(std::move(*read));
}

Expected<ProjectDoc> readProjectJson(const QJsonObject &project)
{
    return json::read<ProjectDoc>(compact(project));
}

Expected<json::wire::GuidesDoc> readGuidesJson(const QJsonObject &guides)
{
    return json::read<json::wire::GuidesDoc>(compact(guides));
}

Expected<json::wire::SessionDoc> readSessionJson(const QJsonObject &session)
{
    return json::read<json::wire::SessionDoc>(compact(session));
}

Expected<json::wire::RecoveryMeta> readRecoveryJson(const QJsonObject &recovery)
{
    return json::read<json::wire::RecoveryMeta>(compact(recovery));
}

QJsonObject projectDocJson(const ProjectDoc &doc)
{
    return parsed(json::write(doc));
}

QJsonObject sessionJson(const json::wire::SessionDoc &session)
{
    return parsed(json::write(session));
}

QJsonObject recoveryJson(const json::wire::RecoveryMeta &recovery)
{
    return parsed(json::write(recovery));
}

QByteArray trackBytes(const Track &track)
{
    return json::write(track, false);
}

QByteArray projectDocBytes(const ProjectDoc &doc)
{
    return json::write(doc);
}

QJsonObject defaultClipJson(const QString &type, const QString &adjustmentKind)
{
    static QMutex mutex;
    static QHash<QString, QJsonObject> cache;
    const QMutexLocker lock(&mutex);
    const QString key = type + QLatin1Char('/') + adjustmentKind;
    if (const auto it = cache.constFind(key); it != cache.cend())
        return *it;

    Clip clip;
    clip.type = clipTypeFromString(type);
    clip.adjustmentKind = adjustmentKindFromString(adjustmentKind);
    QJsonObject out = parsed(json::write(clip, false));
    // What the clip writer leaves out at its default. tst_saveparts checks these against the reader.
    const QJsonValue emptyTrack = written(KeyframeTrack<double>());
    for (const char *name : {"anchorX", "anchorY", "anchorZ", "rotationX", "rotationY", "z", "perspective"})
        out.insert(QLatin1String(name), emptyTrack);
    for (const char *name : {"aimAtTarget", "depthOcclude", "ignoreCamera", "layer3d", "textPaddingInsideBounds"})
        out.insert(QLatin1String(name), false);
    out.insert(QStringLiteral("castShadow"), clip.castShadow);
    out.insert(QStringLiteral("preservePitch"), clip.preservePitch);
    out.insert(QStringLiteral("audioEffectsRing"), clip.audioEffectsRing);
    out.insert(QStringLiteral("audioEffectsBypassed"), clip.audioEffectsBypassed);
    out.insert(QStringLiteral("spatial"), written(clip.spatial));
    out.insert(QStringLiteral("audioFadeInUs"), written(clip.audioFadeInUs));
    out.insert(QStringLiteral("audioFadeOutUs"), written(clip.audioFadeOutUs));
    out.insert(QStringLiteral("frameW"), written(clip.frameW));
    out.insert(QStringLiteral("frameH"), written(clip.frameH));
    out.insert(QStringLiteral("motionBlur"), written(clip.motionBlur));
    out.insert(QStringLiteral("motionTrackers"), QJsonArray());
    out.insert(QStringLiteral("sceneExposure"), written(clip.sceneExposure));
    out.insert(QStringLiteral("sceneLighting"), sceneLightingToString(clip.sceneLighting));
    out.insert(QStringLiteral("sceneToneMap"), sceneToneMapToString(clip.sceneToneMap));
    out.insert(QStringLiteral("sourceFrame"), written(clip.sourceFrame));
    out.insert(QStringLiteral("sourceFrameAngle"), written(clip.sourceFrameAngle));
    out.insert(QStringLiteral("textLayoutMode"), textLayoutModeToString(clip.textLayoutMode));
    out.insert(QStringLiteral("textScript"), clip.textScript);
    out.insert(QStringLiteral("textWordRoles"), QJsonObject());
    cache.insert(key, out);
    return out;
}

bool isKnownClipType(const QString &type)
{
    return json::enumFromName<ClipType>(type).has_value();
}

bool isKnownAdjustmentKind(const QString &kind)
{
    return json::enumFromName<AdjustmentKind>(kind).has_value();
}

Expected<QJsonObject> tolerantPart(const QString &type, const QJsonObject &part)
{
    const json::TolerantScope scope;
    if (const ClipFeature *feature = findClipFeature(type)) {
        QJsonObject clips;
        const QJsonObject from = part.value(QStringLiteral("clips")).toObject();
        for (auto it = from.constBegin(); it != from.constEnd(); ++it) {
            const QJsonObject whole = it->toObject();
            QJsonObject known;
            for (const QString &key : feature->keys) {
                if (whole.contains(key))
                    known.insert(key, whole.value(key));
            }
            const auto clip = reducedClip(known);
            if (!clip)
                return clip;
            clips.insert(it.key(), *clip);
        }
        return QJsonObject{{QStringLiteral("clips"), clips}};
    }
    if (type == QLatin1String("track")) {
        QJsonObject settings = part;
        settings.remove(QStringLiteral("clips"));
        auto out = reduced<Track>(settings);
        if (!out)
            return out;
        QJsonArray clips;
        for (const QJsonValue &value : part.value(QStringLiteral("clips")).toArray()) {
            const auto clip = reducedClip(value.toObject());
            if (!clip)
                return clip;
            clips.append(*clip);
        }
        out->insert(QStringLiteral("clips"), clips);
        return out;
    }
    if (type == QLatin1String("sequence"))
        return QJsonObject{{QStringLiteral("id"), part.value(QStringLiteral("id"))}};
    if (type == QLatin1String("asset"))
        return reduced<AssetEntry>(part);
    if (type == QLatin1String("transcript"))
        return reduced<Transcript>(part);
    if (type == QLatin1String("guides"))
        return reduced<json::wire::GuidesDoc>(part);
    if (type == QLatin1String("session"))
        return reduced<json::wire::SessionDoc>(part);
    if (type == QLatin1String("recovery"))
        return reduced<json::wire::RecoveryMeta>(part);
    if (type == QLatin1String("bin")) {
        const auto folders = reduced<ProjectDoc>({{QStringLiteral("binFolders"), part.value(QStringLiteral("folders")).toArray()}});
        if (!folders)
            return folders;
        return QJsonObject{{QStringLiteral("assetOrder"), part.value(QStringLiteral("assetOrder")).toArray()},
                           {QStringLiteral("folders"), folders->value(QStringLiteral("binFolders")).toArray()}};
    }
    if (type == QLatin1String("markers")) {
        const auto markers = reduced<ProjectDoc>({{QStringLiteral("bookmarks"), part.value(QStringLiteral("markers")).toArray()}});
        if (!markers)
            return markers;
        return QJsonObject{{QStringLiteral("markers"), markers->value(QStringLiteral("bookmarks")).toArray()}};
    }
    if (type == QLatin1String("rhythm")) {
        const auto maps = reduced<ProjectDoc>({{QStringLiteral("rhythm"), part.value(QStringLiteral("maps")).toArray()}});
        if (!maps)
            return maps;
        return QJsonObject{{QStringLiteral("beatSourceClipId"), part.value(QStringLiteral("beatSourceClipId")).toString()},
                           {QStringLiteral("maps"), maps->value(QStringLiteral("rhythm")).toArray()}};
    }
    return reduced<ProjectDoc>(part);
}

} // namespace drift::parts
