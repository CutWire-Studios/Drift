#include "core/project/parts/PartTypes.h"

#include <QHash>
#include <QRegularExpression>

#include <cmath>

namespace drift::parts {

namespace {

// 2 adds audioEffectsRing, audioEffectsBypassed and spatial, which default when absent.
void migrateAudioTo2(QJsonObject &) {}

// 2 adds spatialAudio, which defaults when absent.
void migrateProjectTo2(QJsonObject &) {}

PartTable buildTable()
{
    PartTable table;
    const auto add = [&table](const char *name, bool essential = false) {
        PartType type;
        type.name = QLatin1String(name);
        type.essential = essential;
        table.append(type);
    };
    add("project", true);
    table.last().version = 2;
    table.last().migrations = {migrateProjectTo2};
    add("track", true);
    // Its tracks have no place without it.
    add("sequence", true);
    for (const char *name : {"bin", "markers", "guides", "session", "rhythm", "recovery", "asset", "transcript", "history"})
        add(name);
    for (const ClipFeature &feature : clipFeatures()) {
        PartType type;
        type.name = feature.name;
        if (feature.name == QLatin1String("audio")) {
            type.version = 2;
            type.migrations = {migrateAudioTo2};
        }
        table.append(type);
    }
    return table;
}

QStringList list(std::initializer_list<const char *> names)
{
    QStringList out;
    for (const char *name : names)
        out.append(QLatin1String(name));
    return out;
}

// Integer value of a reserved key; 0 when it is not a positive integer.
int positiveInt(const QJsonValue &value)
{
    const double number = value.toDouble();
    return number >= 1 && number <= 1e6 && number == std::floor(number) ? int(number) : 0;
}

} // namespace

const PartTable &partTable()
{
    static const PartTable table = buildTable();
    return table;
}

const PartType *findPartType(const PartTable &table, const QString &name)
{
    for (const PartType &type : table) {
        if (type.name == name)
            return &type;
    }
    return nullptr;
}

const QList<ClipFeature> &clipFeatures()
{
    static const QList<ClipFeature> features{
        {QStringLiteral("transform"),
         list({"positionX", "positionY", "scaleX", "scaleY", "rotation", "anchorX", "anchorY", "frameW", "frameH",
               "flipH", "flipV", "opacity", "blendMode", "sourceFrame", "sourceFrameAngle", "rotationCorrection",
               "motionBlur"})},
        {QStringLiteral("speed"), list({"speed", "speedCurve", "preservePitch", "reverse", "loop", "loopOffsetUs"})},
        {QStringLiteral("audio"), list({"volume", "pan", "audioEffects", "audioEffectsRing", "audioEffectsBypassed", "audioStreamIndex",
               "suppressEmbeddedAudio", "spatial"})},
        {QStringLiteral("fades"),
         list({"fadeInUs", "fadeInCurve", "fadeInShape", "fadeOutUs", "fadeOutCurve", "fadeOutShape", "audioFadeInUs",
               "audioFadeOutUs", "animIn", "animOut"})},
        {QStringLiteral("text"),
         list({"textContent", "textStyle", "textScript", "textLayoutMode", "textPaddingInsideBounds", "textWordRoles"})},
        {QStringLiteral("subtitles"), list({"subtitleCues"})},
        {QStringLiteral("shape"), list({"shapeStyle"})},
        {QStringLiteral("effects"), list({"effects"})},
        {QStringLiteral("masks"), list({"mask"})},
        {QStringLiteral("media3d"), list({"model3d"})},
        {QStringLiteral("scene3d"),
         list({"layer3d", "rotationX", "rotationY", "z", "perspective", "anchorZ", "depthOcclude", "ignoreCamera",
               "aimAtTarget", "sceneLighting", "sceneToneMap", "sceneExposure", "castShadow", "light", "lens"})},
        {QStringLiteral("sources"), list({"vector", "pdf", "procedural", "emoji"})},
        {QStringLiteral("tracking"), list({"motionTrackers", "faceTrackPath", "faceTrackSrcOffsetUs", "depthPath"})},
        {QStringLiteral("stabilize"),
         list({"stabilizeMode", "stabilizeSmoothing", "stabilizeTripod", "stabilizeAppliedMode",
               "stabilizeAppliedSmoothing", "stabilizeAppliedTripod", "stabilizeHasRestPose", "stabilizeRestX",
               "stabilizeRestY", "stabilizeRestW", "stabilizeRestH", "stabilizeRestRot"})},
        {QStringLiteral("cache"), list({"thumbnailPath", "filmstripPath"})},
    };
    return features;
}

const ClipFeature *findClipFeature(const QString &name)
{
    for (const ClipFeature &feature : clipFeatures()) {
        if (feature.name == name)
            return &feature;
    }
    return nullptr;
}

const ClipFeature *featureOfKey(const QString &key)
{
    static const QHash<QString, const ClipFeature *> byKey = [] {
        QHash<QString, const ClipFeature *> out;
        for (const ClipFeature &feature : clipFeatures()) {
            for (const QString &name : feature.keys)
                out.insert(name, &feature);
        }
        return out;
    }();
    return byKey.value(key);
}

const QStringList &clipCoreKeys()
{
    static const QStringList keys =
        list({"id", "type", "adjustmentKind", "name", "label", "enabled", "timelineStartUs", "timelineDurationUs",
              "srcInUs", "srcOutUs", "assetId", "path", "sequenceId", "linkId", "linkLoose", "linkedClipId",
              "sourceVideoClipId", "hiddenInLane", "generatedBy"});
    return keys;
}

const QStringList &clipTypeKeys()
{
    static const QStringList keys = list({"light", "lens", "model3d", "vector", "pdf", "procedural"});
    return keys;
}

QString trackDirOf(const QString &path)
{
    static const QRegularExpression pattern(
        QStringLiteral("^((?:timeline|sequences/[^/]+)/tracks/[^/]+)/[^/]+\\.json$"));
    return pattern.match(path).captured(1);
}

QString partTypeForPath(const QString &path)
{
    // The name of a part written beside one of a newer Drift: "text.v1.json" (PartDocument.cpp).
    static const QRegularExpression versioned(QStringLiteral("\\.v\\d+$"));
    static const QStringList singles =
        list({"project", "bin", "markers", "guides", "session", "rhythm", "recovery"});
    if (!path.endsWith(QLatin1String(".json")))
        return {};
    QString stem = path.section(QLatin1Char('/'), -1).chopped(5);
    stem.remove(versioned);
    if (!trackDirOf(path).isEmpty())
        return stem == QLatin1String("track") || findClipFeature(stem) ? stem : QString();
    const qsizetype depth = path.count(QLatin1Char('/'));
    if (depth == 0)
        return singles.contains(stem) ? stem : QString();
    if (depth == 1 && path.startsWith(QLatin1String("assets/")))
        return QStringLiteral("asset");
    if (depth == 1 && path.startsWith(QLatin1String("transcripts/")))
        return QStringLiteral("transcript");
    if (path == QLatin1String("history/steps.json"))
        return QStringLiteral("history");
    if (depth == 2 && path.startsWith(QLatin1String("sequences/")) && path.endsWith(QLatin1String("/sequence.json")))
        return QStringLiteral("sequence");
    return {};
}

bool isReservedKey(const QString &key)
{
    return key == QLatin1String("$type") || key == QLatin1String("$version") || key == QLatin1String("$minReader")
        || key == QLatin1String("$schema");
}

void removeReservedKeys(QJsonObject &part)
{
    for (const char *key : {"$type", "$version", "$minReader", "$schema"})
        part.remove(QLatin1String(key));
}

PartHeader partHeader(const PartTable &table, const QString &path, const QJsonObject &part)
{
    PartHeader header;
    const QString implied = partTypeForPath(path);
    const QString trackDir = trackDirOf(path);
    const QJsonValue named = part.value(QStringLiteral("$type"));
    header.type = named.isUndefined() ? implied : named.toString();
    if (!named.isUndefined() && header.type.isEmpty()) {
        header.state = PartHeader::State::Damaged;
        return header;
    }
    const PartType *type = findPartType(table, header.type);
    // Any file name will do for a feature, as its $type says what it is. A known type anywhere else than
    // its own place, like a track under assets/, is not something a writer made.
    const bool feature = !trackDir.isEmpty() && type && header.type != QLatin1String("track")
        && implied != QLatin1String("track") && findClipFeature(header.type);
    if (type && header.type != implied && !feature) {
        header.state = implied.isEmpty() ? PartHeader::State::Unknown : PartHeader::State::Damaged;
        return header;
    }
    const QJsonValue version = part.value(QStringLiteral("$version"));
    header.version = version.isUndefined() ? (type ? type->version : 1) : positiveInt(version);
    if (header.version == 0) {
        header.state = PartHeader::State::Damaged;
        return header;
    }
    if (!type) {
        header.state = PartHeader::State::Unknown;
        return header;
    }
    if (header.version <= type->version) {
        header.state = PartHeader::State::Sound;
        return header;
    }
    const QJsonValue least = part.value(QStringLiteral("$minReader"));
    const int minReader = least.isUndefined() ? header.version : positiveInt(least);
    header.state = minReader > 0 && minReader <= type->version ? PartHeader::State::Tolerant : PartHeader::State::Newer;
    return header;
}

void migratePart(const PartType &type, int fromVersion, QJsonObject &part)
{
    for (int version = fromVersion; version < type.version; ++version)
        type.migrations.at(version - 1)(part);
}

} // namespace drift::parts
