#include "engine/encode/export/Exporter.h"
#include "core/project/media/SourceFrameFit.h"
#include "app/mcp/GadgetJson.h"
#include "app/mcp/tools/McpCatalog.h"
#include "app/mcp/McpDetail.h"
#include "app/mcp/GadgetJson.h"
#include "app/editor/AppControllerDetail.h"
#include "app/jobs/vision/SceneDetectController.h"
#include "app/editor/PreferencesController.h"
#include "engine/encode/proxies/ProxyLocation.h"
#include "app/jobs/audio/DenoiseController.h"
#include "app/jobs/audio/VoiceIsolationController.h"
#include "app/jobs/vision/DepthController.h"
#include "app/jobs/vision/FaceTrackingController.h"
#include "app/jobs/vision/StabilizeController.h"
#include "app/editor/sessions/CurveEditorController.h"
#include "app/editor/sessions/CaptionStyleController.h"
#include "app/editor/sessions/SubtitleController.h"
#include "app/editor/sessions/TeleprompterController.h"
#include "app/editor/sessions/MaskingController.h"
#include "app/jobs/vision/SegmentationController.h"
#include "app/mcp/GadgetJson.h"
#include "app/mcp/McpController.h"
#include "app/mcp/tools/McpDispatcher.h"
#include "app/jobs/capture/CaptureController.h"

#include <QColor>
#include <QFutureWatcher>

#include "core/shapes/ShapeStyle.h"
#include "engine/render2d/shapes/SvgShapeImport.h"
#include "engine/render2d/shapes/UserShapeStore.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "engine/packages/animations/AnimationCatalog.h"
#include "core/text/TextPresetStore.h"
#include "core/text/TextStyle.h"
#include "core/text/TextLook.h"
#include "app/editor/TextCatalogViews.h"
#include "app/mcp/tools/McpEffectAuthoring.h"
#include "app/mcp/tools/McpProceduralAuthoring.h"
#include "app/mcp/tools/McpProjectFolder.h"
#include "app/mcp/tools/McpWorkspace.h"
#include "core/project/sources/GeneratorKinds.h"
#include "core/text/TextScriptPresets.h"
#include "app/mcp/protocol/McpJson.h"
#include "app/mcp/tools/McpMarket.h"

#include "app/editor/AppController.h"
#include "app/bin/AssetLibrary.h"
#include "app/bin/SourceLabController.h"
#include "app/bin/MediaRepairController.h"
#include "app/bin/MediaRepairFileModel.h"
#include "app/jobs/render/BakeController.h"
#include "app/bin/MediaBinController.h"
#include "core/interchange/TimelineExporter.h"
#include "playback/PlaybackEngine.h"
#include "app/editor/ProjectFileController.h"
#include "ui/preview/PreviewController.h"
#include "ui/theme/ThemeManager.h"
#include "engine/render3d/scene/EditorView3d.h"
#include "engine/render3d/scene/SceneCamera3d.h"

#include <QByteArray>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <algorithm>
#include <memory>

namespace drift::mcp {
namespace {

QJsonObject unknownShapeId(const QString &raw)
{
    QStringList ids;
    for (const drift::ShapeCatalogEntry &entry : drift::shapeCatalog())
        ids.append(entry.id);
    for (const drift::UserShape &shape : drift::UserShapeStore::instance().all())
        ids.append(shape.id);
    const QStringList nearest = nearestStrings(raw, ids, 3);
    return err("not_found", QStringLiteral("Unknown shape id \"%1\"%2. Call list_shapes")
                                .arg(raw, nearest.isEmpty() ? QString()
                                                            : QStringLiteral("; did you mean %1?").arg(nearest.join(QStringLiteral(", ")))));
}

QJsonObject unknownTextPresetId(AppController *controller, const QString &raw)
{
    QStringList ids;
    for (const drift::TextPreset &preset : drift::textPresets())
        ids.append(preset.id);
    for (const drift::TextPresetView &preset : controller->userTextPresets())
        ids.append(preset.id);
    const QStringList nearest = nearestStrings(raw, ids, 3);
    return err("not_found", QStringLiteral("Unknown text preset \"%1\"%2. Call list_text_presets or list_user_text_presets")
                                .arg(raw, nearest.isEmpty() ? QString()
                                                            : QStringLiteral("; did you mean %1?").arg(nearest.join(QStringLiteral(", ")))));
}

// The keyed options and patches the controller takes as KeyValueEntry lists.
QList<drift::KeyValueEntry> entriesFromMap(const QVariantMap &map)
{
    QList<drift::KeyValueEntry> entries;
    entries.reserve(map.size());
    for (auto it = map.cbegin(); it != map.cend(); ++it)
        entries.append(drift::KeyValueEntry{it.key(), it.value()});
    return entries;
}

int jsonInt(const QJsonValue &v, int fallback = -1)
{
    if (v.isDouble())
        return v.toInt(fallback);
    if (v.isString()) {
        bool ok = false;
        const int n = v.toString().toInt(&ok);
        return ok ? n : fallback;
    }
    return fallback;
}

double jsonNumber(const QJsonValue &v, double fallback)
{
    if (v.isDouble())
        return v.toDouble(fallback);
    if (v.isString()) {
        bool ok = false;
        const double n = v.toString().toDouble(&ok);
        return ok ? n : fallback;
    }
    return fallback;
}

bool jsonBool(const QJsonValue &v, bool fallback = false)
{
    if (v.isBool())
        return v.toBool();
    if (v.isDouble())
        return v.toInt() != 0;
    if (v.isString()) {
        const QString s = v.toString().toLower();
        if (s == QLatin1String("true") || s == QLatin1String("1"))
            return true;
        if (s == QLatin1String("false") || s == QLatin1String("0"))
            return false;
    }
    return fallback;
}

QString argString(const QJsonObject &args, const QString &a, const QString &b = {})
{
    if (args.contains(a) && args.value(a).isString())
        return args.value(a).toString().trimmed();
    if (!b.isEmpty() && args.contains(b) && args.value(b).isString())
        return args.value(b).toString().trimmed();
    return {};
}

// Ids of every clip in the project, lane tracks included (AppController::tracks() lists lanes as rows,
// but the project's own track list is what the masking controller edits).
QSet<QString> maskClipIds(const drift::Project &p)
{
    QSet<QString> ids;
    for (const drift::Track &track : p.tracks())
        for (const drift::Clip &clip : track.clips)
            ids.insert(clip.id);
    return ids;
}

// Same pair as in McpDispatcher.cpp: several ops mint clips through void controller methods and
// have to discover the new id by diffing. Duplicated rather than shared for the same reason the
// json helpers above are — this file is a continuation of that one, not a client of it.
QSet<QString> clipIdSet(AppController *c)
{
    QSet<QString> ids;
    for (const TrackView &track : c->tracks())
        for (const TrackClipEntry &clip : track.clips)
            ids.insert(clip.id);
    return ids;
}

QString findNewClipId(const QSet<QString> &before, const QSet<QString> &after)
{
    for (const QString &id : after) {
        if (!before.contains(id))
            return id;
    }
    return {};
}

// The history replies keep their MCP shapes here: a failure is {ok:false, error, detail} with the
// detail only when there is one, as err() always wrote it.
QJsonObject historyFailure(const QString &error, const QString &detail)
{
    QJsonObject out{{QStringLiteral("ok"), false}, {QStringLiteral("error"), error}};
    if (!detail.isEmpty())
        out.insert(QStringLiteral("detail"), detail);
    return out;
}

QJsonObject historyJumpJson(const drift::HistoryJump &jump)
{
    if (!jump.ok)
        return historyFailure(jump.error, jump.detail);
    QJsonObject out{{QStringLiteral("ok"), true},
                    {QStringLiteral("index"), jump.index},
                    {QStringLiteral("hash"), jump.hash},
                    {QStringLiteral("short"), jump.shortHash}};
    if (jump.reset)
        out.insert(QStringLiteral("reset"), true);
    return out;
}

QJsonObject historyTakeJson(const drift::HistoryTake &take)
{
    if (!take.ok)
        return historyFailure(take.error, take.detail);
    return QJsonObject{{QStringLiteral("ok"), true},
                       {QStringLiteral("hash"), take.hash},
                       {QStringLiteral("short"), take.shortHash},
                       {QStringLiteral("path"), take.path},
                       {QStringLiteral("index"), take.index},
                       {QStringLiteral("existed"), take.existed},
                       {QStringLiteral("bytes"), qint64(take.bytes)},
                       {QStringLiteral("label"), take.label}};
}

QJsonObject historyLimitJson(const drift::HistoryLimitResult &result)
{
    if (!result.ok)
        return historyFailure(result.error, result.detail);
    return QJsonObject{{QStringLiteral("ok"), true},
                       {QStringLiteral("mode"), result.settings.mode},
                       {QStringLiteral("steps"), result.settings.steps},
                       {QStringLiteral("source"), result.settings.source},
                       {QStringLiteral("steps_kept"), result.stepsKept}};
}

QJsonObject historySnapshotListJson(const drift::HistorySnapshotList &list)
{
    QJsonArray snapshots;
    for (const drift::HistorySnapshot &snapshot : list.snapshots) {
        snapshots.append(QJsonObject{{QStringLiteral("hash"), snapshot.hash},
                                     {QStringLiteral("short"), snapshot.shortHash},
                                     {QStringLiteral("path"), snapshot.path},
                                     {QStringLiteral("bytes"), qint64(snapshot.bytes)},
                                     {QStringLiteral("savedAt"), snapshot.savedAt}});
    }
    return ok({{QStringLiteral("snapshots"), snapshots}, {QStringLiteral("n"), snapshots.size()}});
}

QJsonObject replyMintedClips(AppController *c, const QSet<QString> &before)
{
    QJsonArray ids;
    QString first;
    int track = -1;
    int index = -1;
    const QSet<QString> after = clipIdSet(c);
    for (const QString &id : after) {
        if (before.contains(id))
            continue;
        ids.append(id);
        if (first.isEmpty()) {
            first = id;
            const QPair<int, int> loc = c->mcp()->locateClip(id);
            track = loc.first;
            index = loc.second;
        }
    }
    QJsonObject extra;
    if (!first.isEmpty()) {
        extra.insert(QStringLiteral("id"), first);
        extra.insert(QStringLiteral("track"), track);
        extra.insert(QStringLiteral("index"), index);
    }
    extra.insert(QStringLiteral("ids"), ids);
    extra.insert(QStringLiteral("n"), ids.size());
    return ok(extra);
}

QString localPath(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.startsWith(QLatin1String("file:")))
        return QUrl(trimmed).toLocalFile();
    return trimmed;
}

// A model clip's `lights` array flattened into the light<n>_<field> options setModel3dOptions takes.
void insertModel3dLights(const QJsonObject &args, QVariantMap *opts)
{
    const QJsonArray lights = args.value(QStringLiteral("lights")).toArray();
    for (int i = 0; i < lights.size(); ++i) {
        const QJsonObject light = lights.at(i).toObject();
        for (auto it = light.constBegin(); it != light.constEnd(); ++it)
            opts->insert(QStringLiteral("light%1_%2").arg(i + 1).arg(it.key()), it.value().toVariant());
    }
}

QJsonObject compactCatalogItem(const QVariantMap &item)
{
    QJsonObject o;
    const QString id = item.value(QStringLiteral("id")).toString();
    if (!id.isEmpty())
        o.insert(QStringLiteral("id"), id);
    const QString label = item.value(QStringLiteral("label")).toString();
    if (!label.isEmpty())
        o.insert(QStringLiteral("label"), label);
    else if (item.contains(QStringLiteral("displayName")))
        o.insert(QStringLiteral("label"), item.value(QStringLiteral("displayName")).toString());
    const QString category = item.value(QStringLiteral("category")).toString();
    if (!category.isEmpty())
        o.insert(QStringLiteral("cat"), category);
    if (item.value(QStringLiteral("user")).toBool())
        o.insert(QStringLiteral("user"), true);
    const QVariantList params = item.value(QStringLiteral("params")).toList();
    if (!params.isEmpty()) {
        QJsonArray compactParams;
        for (const QVariant &param : params) {
            const QVariantMap p = param.toMap();
            QJsonObject row;
            const QString key = p.value(QStringLiteral("key")).toString();
            if (!key.isEmpty())
                row.insert(QStringLiteral("key"), key);
            const QString type = p.value(QStringLiteral("type")).toString();
            if (!type.isEmpty())
                row.insert(QStringLiteral("type"), type);
            if (p.contains(QStringLiteral("default")))
                row.insert(QStringLiteral("default"), QJsonValue::fromVariant(p.value(QStringLiteral("default"))));
            if (p.contains(QStringLiteral("min")))
                row.insert(QStringLiteral("min"), p.value(QStringLiteral("min")).toDouble());
            if (p.contains(QStringLiteral("max")))
                row.insert(QStringLiteral("max"), p.value(QStringLiteral("max")).toDouble());
            if (p.value(QStringLiteral("isBoolean")).toBool())
                row.insert(QStringLiteral("bool"), true);
            if (!row.isEmpty())
                compactParams.append(row);
        }
        if (!compactParams.isEmpty())
            o.insert(QStringLiteral("params"), compactParams);
    }
    return o;
}

QJsonArray compactCatalogList(const QVariantList &list)
{
    QJsonArray out;
    for (const QVariant &v : list)
        out.append(compactCatalogItem(v.toMap()));
    return out;
}

QJsonObject compactEmojiItem(const QVariantMap &item)
{
    return {{QStringLiteral("id"), item.value(QStringLiteral("emoji")).toString()},
            {QStringLiteral("label"), item.value(QStringLiteral("name")).toString()},
            {QStringLiteral("cat"), item.value(QStringLiteral("group")).toString()}};
}

// list_shapes keeps the geometry facts add_shape / set_shape_style care about.
QJsonObject compactShapeItem(const QVariantMap &item)
{
    QJsonObject o = compactCatalogItem(item);
    o.insert(QStringLiteral("kind"), item.value(QStringLiteral("kind")).toString());
    o.insert(QStringLiteral("aspect"), item.value(QStringLiteral("aspect")).toDouble());
    return o;
}

// list_text_presets: enough of the pack to tell "hormozi" from "title" without applying it.
QJsonObject compactTextPresetItem(const QVariantMap &item)
{
    QJsonObject o = compactCatalogItem(item);
    const QVariantMap style = item.value(QStringLiteral("style")).toMap();
    const QString sample = item.value(QStringLiteral("sampleText")).toString();
    if (!sample.isEmpty())
        o.insert(QStringLiteral("sampleText"), sample);
    o.insert(QStringLiteral("font"), style.value(QStringLiteral("fontFamily")).toString());
    const QString accent = style.value(QStringLiteral("accent")).toMap().value(QStringLiteral("rule")).toString();
    if (!accent.isEmpty() && accent != QLatin1String("none"))
        o.insert(QStringLiteral("accent"), accent);
    QJsonObject anim;
    const QVariantMap animation = style.value(QStringLiteral("animation")).toMap();
    for (const char *slot : {"in", "out", "loop"}) {
        const QString preset = animation.value(QLatin1String(slot)).toMap().value(QStringLiteral("preset")).toString();
        if (!preset.isEmpty())
            anim.insert(QLatin1String(slot), preset);
    }
    if (!anim.isEmpty())
        o.insert(QStringLiteral("anim"), anim);
    const QStringList effects = item.value(QStringLiteral("effects")).toStringList();
    if (!effects.isEmpty())
        o.insert(QStringLiteral("effects"), QJsonArray::fromStringList(effects));
    return o;
}

QJsonObject compactFontItem(const QVariantMap &item)
{
    return {{QStringLiteral("id"), item.value(QStringLiteral("id")).toString()},
            {QStringLiteral("label"), item.value(QStringLiteral("family")).toString()},
            {QStringLiteral("cat"), item.value(QStringLiteral("category")).toString()}};
}

template<typename T>
QVariantList gadgetRows(const QList<T> &items)
{
    QVariantList out;
    for (const T &item : items)
        out.append(drift::mcp::gadgetToVariant(item));
    return out;
}

// q is matched against every string field of the source row (so emoji keywords count even
// though the compact row drops them); limit ≤ 0 means unlimited.
QJsonObject filterCatalog(const QVariantList &list, const QString &q, int limit, const char *key,
                          QJsonObject (*compact)(const QVariantMap &) = compactCatalogItem)
{
    QJsonArray out;
    int n = 0;
    for (const QVariant &v : list) {
        const QVariantMap item = v.toMap();
        if (!q.isEmpty()) {
            bool hit = false;
            for (auto it = item.begin(); it != item.end() && !hit; ++it)
                hit = it.value().typeId() == QMetaType::QString && it.value().toString().contains(q, Qt::CaseInsensitive);
            if (!hit)
                continue;
        }
        ++n;
        if (limit <= 0 || out.size() < limit)
            out.append(compact(item));
    }
    return ok({{QString::fromUtf8(key), out}, {QStringLiteral("n"), n}});
}

QList<FadeCurvePoint> fadeCurvePointsFromJson(const QJsonArray &points)
{
    QList<FadeCurvePoint> out;
    for (const QJsonValue &entry : points) {
        const QJsonObject map = entry.toObject();
        out.append(FadeCurvePoint{jsonNumber(map.value(QStringLiteral("t")), 0), jsonNumber(map.value(QStringLiteral("g")), 0)});
    }
    return out;
}

QJsonArray fadeCurvePointsToJson(const QList<FadeCurvePoint> &points)
{
    QJsonArray out;
    for (const FadeCurvePoint &point : points)
        out.append(gadgetToJson(point));
    return out;
}

QList<drift::SegmentPoint> segmentationPointsFromJson(const QJsonArray &points)
{
    QList<drift::SegmentPoint> out;
    for (const QJsonValue &entry : points) {
        const QJsonObject map = entry.toObject();
        out.append(drift::SegmentPoint{
            .x = jsonNumber(map.value(QStringLiteral("x")), 0),
            .y = jsonNumber(map.value(QStringLiteral("y")), 0),
            .include = jsonBool(map.value(QStringLiteral("include")), true),
        });
    }
    return out;
}

QVariantList subtitleWordsFromJson(const QJsonArray &entries)
{
    QVariantList words;
    for (const QJsonValue &entry : entries) {
        const QJsonObject word = entry.toObject();
        QVariantMap map = word.toVariantMap();
        map.insert(QStringLiteral("start"), jsonNumber(word.value(QStringLiteral("start")), 0));
        map.insert(QStringLiteral("end"), jsonNumber(word.value(QStringLiteral("end")), 0));
        map.insert(QStringLiteral("text"), word.value(QStringLiteral("text")).toString());
        if (word.contains(QStringLiteral("role")))
            map.insert(QStringLiteral("role"), word.value(QStringLiteral("role")).toInt(-1));
        words.append(map);
    }
    return words;
}

QList<drift::SubtitleCueView> subtitleCuesFromJson(const QJsonArray &cues, const QList<drift::SubtitleCue> &existing)
{
    QList<drift::SubtitleCueView> out;
    int index = 0;
    for (const QJsonValue &entry : cues) {
        const QJsonObject cue = entry.toObject();
        drift::SubtitleCueView view;
        view.start = jsonNumber(cue.value(QStringLiteral("start")), 0);
        view.end = jsonNumber(cue.value(QStringLiteral("end")), 0);
        view.text = cue.value(QStringLiteral("text")).toString();
        const drift::SubtitleCue *old = index < existing.size() ? &existing.at(index) : nullptr;
        ++index;
        if (cue.contains(QStringLiteral("words")))
            view.words = drift::cueWordViews(drift::cueWordsFromVariants(subtitleWordsFromJson(cue.value(QStringLiteral("words")).toArray())));
        else if (old)
            view.words = drift::cueWordViews(old->words);
        if (cue.contains(QStringLiteral("styleId")))
            view.styleId = cue.value(QStringLiteral("styleId")).toString();
        else if (old)
            view.styleId = old->styleId;
        if (cue.contains(QStringLiteral("styleOverride")))
            view.styleOverride = drift::styleOverrideEntries(cue.value(QStringLiteral("styleOverride")).toObject());
        else if (old)
            view.styleOverride = drift::styleOverrideEntries(old->styleOverride);
        if (old)
            view.source = old->source;
        out.append(view);
    }
    return out;
}

// The keys the old map builders left out of a spec row: unit and group when empty, the scalar range
// off scalars and the enum values off enums. The default goes out as "default".
QVariantList paramSpecsJson(const QList<drift::TextParamSpecView> &specs)
{
    const QString scalar = drift::textAnimParamTypeToString(drift::TextAnimParamSpec::Type::Scalar);
    const QString enumType = drift::textAnimParamTypeToString(drift::TextAnimParamSpec::Type::Enum);
    QVariantList out;
    for (const drift::TextParamSpecView &spec : specs) {
        QVariantMap m = gadgetToVariant(spec).toMap();
        const QVariant defaultValue = m.take(QStringLiteral("defaultValue"));
        m.insert(QStringLiteral("default"), defaultValue);
        if (spec.unit.isEmpty())
            m.remove(QStringLiteral("unit"));
        if (spec.group.isEmpty())
            m.remove(QStringLiteral("group"));
        if (spec.type != scalar) {
            m.remove(QStringLiteral("min"));
            m.remove(QStringLiteral("max"));
            m.remove(QStringLiteral("step"));
        }
        if (spec.type != enumType)
            m.remove(QStringLiteral("values"));
        out.append(m);
    }
    return out;
}

template<typename T>
QJsonArray paramCatalogJson(const QList<T> &rows)
{
    QJsonArray out;
    for (const T &row : rows) {
        QVariantMap m = gadgetToVariant(row).toMap();
        m.insert(QStringLiteral("params"), paramSpecsJson(row.params));
        out.append(QJsonObject::fromVariantMap(m));
    }
    return out;
}

QJsonObject opFailure(const QVariantMap &result)
{
    return drift::mcp::err(result.value(QStringLiteral("error")).toString().toLatin1().constData(),
                           result.value(QStringLiteral("message")).toString());
}

QJsonObject splitReply(const QVariantMap &result)
{
    QJsonArray clips;
    for (const QString &id : result.value(QStringLiteral("clips")).toStringList())
        clips.append(id);
    QJsonArray at;
    for (const QVariant &t : result.value(QStringLiteral("at")).toList())
        at.append(t.toDouble());
    return drift::mcp::ok({{QStringLiteral("clips"), clips},
                           {QStringLiteral("at"), at},
                           {QStringLiteral("n"), clips.size()}});
}

} // namespace

QJsonObject McpDispatcher::opSplitOnBeats(const QJsonObject &args)
{
    const ClipRef ref = resolveClip(args);
    if (!ref.valid())
        return clipRefError(args);

    const QVariantMap result = m_controller->splitClipOnBeats(
        ref.track, ref.clip, argString(args, QStringLiteral("unit")),
        jsonNumber(args.value(QStringLiteral("min_strength")), 0.0),
        jsonNumber(args.value(QStringLiteral("min_gap")), 0.1));
    return result.contains(QStringLiteral("error")) ? opFailure(result) : splitReply(result);
}

QJsonObject McpDispatcher::opSplitOnScenes(const QJsonObject &args)
{
    const ClipRef ref = resolveClip(args);
    if (!ref.valid())
        return clipRefError(args);

    const QVariantMap result = m_controller->scenes()->splitClipAtScenes(
        ref.track, ref.clip, jsonNumber(args.value(QStringLiteral("min_score")), 0.0),
        argString(args, QStringLiteral("label")),
        jsonNumber(args.value(QStringLiteral("min_gap")), 0.1));
    return result.contains(QStringLiteral("error")) ? opFailure(result) : splitReply(result);
}

QJsonObject McpDispatcher::opSnapClipsToBeats(const QJsonObject &args)
{
    QStringList clips;
    for (const QJsonValue &v : args.value(QStringLiteral("clips")).toArray())
        clips.append(v.toString());
    std::optional<int> track;
    if (args.contains(QStringLiteral("track")))
        track = jsonInt(args.value(QStringLiteral("track")));

    const QVariantMap result = m_controller->snapClipsToBeats(
        clips, track, argString(args, QStringLiteral("unit")),
        jsonNumber(args.value(QStringLiteral("min_strength")), 0.0),
        jsonNumber(args.value(QStringLiteral("max_distance")), 0.25));
    if (result.contains(QStringLiteral("error")))
        return opFailure(result);

    QJsonArray moved;
    for (const QVariant &v : result.value(QStringLiteral("moved")).toList()) {
        const QVariantMap m = v.toMap();
        moved.append(QJsonObject{{QStringLiteral("clip"), m.value(QStringLiteral("clip")).toString()},
                                 {QStringLiteral("from"), m.value(QStringLiteral("from")).toDouble()},
                                 {QStringLiteral("to"), m.value(QStringLiteral("to")).toDouble()}});
    }
    QJsonArray skipped;
    for (const QVariant &v : result.value(QStringLiteral("skipped")).toList()) {
        const QVariantMap m = v.toMap();
        skipped.append(QJsonObject{{QStringLiteral("clip"), m.value(QStringLiteral("clip")).toString()},
                                   {QStringLiteral("reason"), m.value(QStringLiteral("reason")).toString()}});
    }
    return ok({{QStringLiteral("moved"), moved},
               {QStringLiteral("skipped"), skipped},
               {QStringLiteral("n"), moved.size()}});
}

QJsonObject McpDispatcher::resolveCamera(const QJsonObject &args, double at, CameraState *state)
{
    if (args.contains(QStringLiteral("clip"))) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        *state = m_controller->cameraStateAt(at, ref.track, ref.clip);
        if (!state->active)
            return err("type_mismatch", QStringLiteral("%1 is not a camera clip; add_camera makes one").arg(ref.id));
        return {};
    }
    *state = m_controller->cameraStateAt(at);
    if (state->active)
        return {};
    if (!m_controller->hasCameraTrack())
        return err("not_found", QStringLiteral("There is no scene camera; call add_camera first"));
    return err("not_found", QStringLiteral("No camera clip covers %1 s; pass clip, or add_camera with `at`").arg(at));
}

namespace {

drift::SceneCamera3d cameraFromState(const CameraState &state)
{
    drift::SceneCamera3d camera;
    camera.positionX = state.x;
    camera.positionY = state.y;
    camera.positionZ = state.z;
    camera.rotationX = state.rotationX;
    camera.rotationY = state.rotationY;
    camera.rotationZ = state.rotation;
    camera.aimAtTarget = state.aim;
    camera.targetX = state.poiX;
    camera.targetY = state.poiY;
    camera.targetZ = state.poiZ;
    camera.zoom = state.zoom;
    return camera;
}

QJsonArray eyeArray(const drift::SceneCamera3d &camera)
{
    const QVector3D eye = drift::sceneCameraEye(camera);
    return QJsonArray{eye.x(), eye.y(), eye.z()};
}

// Camera props in the order the tools write them; the dispatcher's clip prop spellings.
struct CameraProp
{
    const char *name;
    double drift::SceneCamera3d::*field;
};
constexpr CameraProp kCameraProps[] = {
    {"positionX", &drift::SceneCamera3d::positionX}, {"positionY", &drift::SceneCamera3d::positionY},
    {"z", &drift::SceneCamera3d::positionZ},       {"rotationX", &drift::SceneCamera3d::rotationX},
    {"rotationY", &drift::SceneCamera3d::rotationY}, {"rotation", &drift::SceneCamera3d::rotationZ},
    {"perspective", &drift::SceneCamera3d::zoom},
    {"anchorX", &drift::SceneCamera3d::targetX},   {"anchorY", &drift::SceneCamera3d::targetY},
    {"anchorZ", &drift::SceneCamera3d::targetZ},
};

} // namespace

QJsonObject McpDispatcher::opGetCameraState(const QJsonObject &args)
{
    const double at = args.contains(QStringLiteral("at")) ? jsonNumber(args.value(QStringLiteral("at")), 0)
                                                          : m_controller->playheadSeconds();
    CameraState state;
    if (args.contains(QStringLiteral("clip"))) {
        if (const QJsonObject bad = resolveCamera(args, at, &state); !bad.isEmpty())
            return bad;
    } else {
        state = m_controller->cameraStateAt(at);
    }
    if (!state.active)
        return ok({{QStringLiteral("active"), false}, {QStringLiteral("at"), at}});
    const drift::SceneCamera3d camera = cameraFromState(state);
    const int track = state.track;
    const int index = state.clip;
    return ok({{QStringLiteral("active"), true},
               {QStringLiteral("at"), at},
               {QStringLiteral("clip"), m_controller->mcp()->clipId(track, index)},
               {QStringLiteral("track"), track},
               {QStringLiteral("x"), camera.positionX},
               {QStringLiteral("y"), camera.positionY},
               {QStringLiteral("z"), camera.positionZ},
               {QStringLiteral("rotationX"), camera.rotationX},
               {QStringLiteral("rotationY"), camera.rotationY},
               {QStringLiteral("rotation"), camera.rotationZ},
               {QStringLiteral("aimAtTarget"), camera.aimAtTarget},
               {QStringLiteral("poi"), QJsonArray{camera.targetX, camera.targetY, camera.targetZ}},
               {QStringLiteral("zoom"), camera.zoom},
               {QStringLiteral("focalLength"), state.focalLength},
               {QStringLiteral("fov"), state.fov},
               {QStringLiteral("eye"), eyeArray(camera)}});
}

QJsonObject McpDispatcher::opResetCamera(const QJsonObject &args)
{
    CameraState state;
    if (const QJsonObject bad = resolveCamera(args, m_controller->playheadSeconds(), &state); !bad.isEmpty())
        return bad;
    const int track = state.track;
    const int index = state.clip;
    if (!m_controller->preview()->resetSceneCamera(track, index))
        return err("failed", QStringLiteral("Could not reset the camera"));
    return ok({{QStringLiteral("clip"), m_controller->mcp()->clipId(track, index)}});
}

QJsonObject McpDispatcher::opCameraLookAt(const QJsonObject &args)
{
    if (!args.contains(QStringLiteral("target")))
        return err("bad_args", QStringLiteral("target required: a clip id or {x,y,z}"));
    const double at = args.contains(QStringLiteral("at")) ? jsonNumber(args.value(QStringLiteral("at")), 0)
                                                          : m_controller->playheadSeconds();
    CameraState state;
    if (const QJsonObject bad = resolveCamera(args, at, &state); !bad.isEmpty())
        return bad;
    const int track = state.track;
    const int index = state.clip;

    QVector3D target;
    const QJsonValue targetValue = args.value(QStringLiteral("target"));
    if (targetValue.isObject()) {
        const QJsonObject point = targetValue.toObject();
        for (const char *key : {"x", "y"}) {
            if (!point.value(QLatin1String(key)).isDouble())
                return err("bad_args", QStringLiteral("target needs numeric x and y (z optional)"));
        }
        target = QVector3D(float(point.value(QStringLiteral("x")).toDouble()),
                           float(point.value(QStringLiteral("y")).toDouble()),
                           float(point.value(QStringLiteral("z")).toDouble()));
    } else if (targetValue.isString()) {
        const ClipRef ref = resolveClip(QJsonObject{{QStringLiteral("clip"), targetValue.toString()}});
        if (!ref.valid())
            return clipRefError(QJsonObject{{QStringLiteral("clip"), targetValue.toString()}});
        if (ref.track == track && ref.clip == index)
            return err("bad_args", QStringLiteral("A camera cannot look at itself"));
        const QVariantList centre = m_controller->clipWorldCentreAt(ref.track, ref.clip, at);
        target = QVector3D(float(centre.value(0).toDouble()), float(centre.value(1).toDouble()),
                           float(centre.value(2).toDouble()));
    } else {
        return err("bad_args", QStringLiteral("target must be a clip id or {x,y,z}"));
    }

    drift::SceneCamera3d from = cameraFromState(state);
    const bool aimRequested = args.contains(QStringLiteral("aimAtTarget"));
    if (aimRequested)
        from.aimAtTarget = args.value(QStringLiteral("aimAtTarget")).toBool();
    const drift::SceneCamera3d aimed = drift::aimAt(from, target);
    const bool keyframe = args.value(QStringLiteral("keyframe")).toBool();
    QVariantMap plain;
    m_controller->mcp()->beginBatch();
    const QStringList written = aimed.aimAtTarget
        ? QStringList{"positionX", "positionY", "z", "anchorX", "anchorY", "anchorZ", "rotation"}
        : QStringList{"positionX", "positionY", "z", "rotationX", "rotationY", "rotation"};
    QList<QPair<QString, double>> keyed;
    for (const QString &prop : written) {
        double value = 0.0;
        for (const CameraProp &p : kCameraProps) {
            if (prop == QLatin1String(p.name))
                value = aimed.*p.field;
        }
        // set_transform's rule: a property that already animates takes a key, a constant takes the value.
        const bool animated = m_controller->clipPropertyKeyframesEnabled(track, index, prop)
                              && m_controller->clipKeyframes(track, index, prop).size() > 1;
        if (keyframe || animated)
            keyed.append({prop, value});
        else
            plain.insert(prop, value);
    }
    // The plain writes go first, at the same time as the keys: setClipCanvas refuses before writing
    // anything (auto-key on and `at` outside the clip), and then nothing of the move has landed.
    // Nothing else is touched before this point either, the aim mode included.
    if (!plain.isEmpty()) {
        if (const auto set = m_controller->mcp()->setClipCanvas(track, index, plain, at); !set) {
            m_controller->mcp()->endBatch(QStringLiteral("Camera look at"), false);
            return err("bad_args", set.error().isEmpty() ? QStringLiteral("Camera move refused") : set.error());
        }
    }
    if (aimRequested)
        m_controller->setCameraAimAtTarget(track, index, from.aimAtTarget);
    for (const auto &[prop, value] : std::as_const(keyed))
        m_controller->setClipKeyframe(track, index, prop, at, value);
    m_controller->mcp()->endBatch(QStringLiteral("Camera look at"), true);

    const CameraState after = m_controller->cameraStateAt(at, track, index);
    const drift::SceneCamera3d result = cameraFromState(after);
    return ok({{QStringLiteral("clip"), m_controller->mcp()->clipId(track, index)},
               {QStringLiteral("at"), at},
               {QStringLiteral("keyframed"), keyframe},
               {QStringLiteral("x"), result.positionX},
               {QStringLiteral("y"), result.positionY},
               {QStringLiteral("z"), result.positionZ},
               {QStringLiteral("rotationX"), result.rotationX},
               {QStringLiteral("rotationY"), result.rotationY},
               {QStringLiteral("rotation"), result.rotationZ},
               {QStringLiteral("aimAtTarget"), result.aimAtTarget},
               {QStringLiteral("poi"), QJsonArray{result.targetX, result.targetY, result.targetZ}},
               {QStringLiteral("eye"), eyeArray(result)}});
}

QJsonObject McpDispatcher::opCameraMove(const QJsonObject &args)
{
    const QString move = args.value(QStringLiteral("move")).toString();
    const QStringList moves = AppController::cameraMoveIds();
    if (!moves.contains(move))
        return err("bad_args", QStringLiteral("move must be one of %1").arg(moves.join(QLatin1Char('|'))));
    if (!args.contains(QStringLiteral("start")) || !args.contains(QStringLiteral("end")))
        return err("bad_args", QStringLiteral("start and end required (timeline seconds)"));
    const double start = jsonNumber(args.value(QStringLiteral("start")), 0);
    const double end = jsonNumber(args.value(QStringLiteral("end")), 0);
    if (!(end > start))
        return err("bad_args", QStringLiteral("end must be greater than start"));
    const QString easing = args.contains(QStringLiteral("easing")) ? args.value(QStringLiteral("easing")).toString()
                                                                   : QStringLiteral("ease");
    if (easing != QLatin1String("ease") && easing != QLatin1String("linear"))
        return err("bad_args", QStringLiteral("easing must be ease or linear"));

    CameraState state;
    if (const QJsonObject bad = resolveCamera(args, start, &state); !bad.isEmpty())
        return bad;
    const int track = state.track;
    const int index = state.clip;
    const double clipStart = state.start;
    const double clipEnd = clipStart + state.dur;
    if (start < clipStart - 1e-6 || end > clipEnd + 1e-6)
        return err("bad_args", QStringLiteral("start..end must fall inside the camera clip (%1..%2 s)")
                                   .arg(clipStart).arg(clipEnd));

    const bool hasAmount = args.contains(QStringLiteral("amount"));
    const double amountArg = hasAmount ? jsonNumber(args.value(QStringLiteral("amount")), 0) : 0.0;
    if (hasAmount && !(amountArg > 0.0))
        return err("bad_args", QStringLiteral("amount must be positive"));

    bool hasCentre = false;
    QVector3D centre;
    if (move.startsWith(QLatin1String("orbit_"))) {
        const QJsonValue targetValue = args.value(QStringLiteral("target"));
        if (targetValue.isObject()) {
            const QJsonObject point = targetValue.toObject();
            hasCentre = true;
            centre = QVector3D(float(point.value(QStringLiteral("x")).toDouble()),
                               float(point.value(QStringLiteral("y")).toDouble()),
                               float(point.value(QStringLiteral("z")).toDouble()));
        } else if (targetValue.isString()) {
            const ClipRef ref = resolveClip(QJsonObject{{QStringLiteral("clip"), targetValue.toString()}});
            if (!ref.valid())
                return clipRefError(QJsonObject{{QStringLiteral("clip"), targetValue.toString()}});
            const QVariantList c = m_controller->clipWorldCentreAt(ref.track, ref.clip, start);
            hasCentre = true;
            centre = QVector3D(float(c.value(0).toDouble()), float(c.value(1).toDouble()), float(c.value(2).toDouble()));
        } else if (!targetValue.isUndefined()) {
            return err("bad_args", QStringLiteral("target must be a clip id or {x,y,z}"));
        }
    }

    const QVariantMap moved = m_controller->applyCameraMove(track, index, move, start, end, easing, hasAmount,
                                                            amountArg, hasCentre, centre);
    if (moved.contains(QStringLiteral("error")))
        return err("bad_args", moved.value(QStringLiteral("error")).toString());

    return ok({{QStringLiteral("clip"), m_controller->mcp()->clipId(track, index)},
               {QStringLiteral("move"), move},
               {QStringLiteral("start"), start},
               {QStringLiteral("end"), end},
               {QStringLiteral("easing"), easing},
               {QStringLiteral("props"), QJsonArray::fromStringList(moved.value(QStringLiteral("props")).toStringList())},
               {QStringLiteral("from"), QJsonObject::fromVariantMap(moved.value(QStringLiteral("from")).toMap())},
               {QStringLiteral("to"), QJsonObject::fromVariantMap(moved.value(QStringLiteral("to")).toMap())}});
}

QJsonObject McpDispatcher::opProxies(const QString &tool, const QJsonObject &args)
{
    AssetLibrary *lib = m_controller->assetLibrary();
    if (!lib)
        return err("unsupported", QStringLiteral("No media library"));
    // Every reply ends with the queue and the preview settings, as proxy_status gives them.
    const auto reply = [this, lib](QJsonObject out) {
        out.insert(QStringLiteral("queue"),
                   QJsonObject{{QStringLiteral("busy"), lib->proxyBusy()},
                               {QStringLiteral("progress"), lib->proxyProgress()},
                               {QStringLiteral("current"), lib->proxyCurrentName()},
                               {QStringLiteral("queued"), lib->proxyQueuedCount()}});
        // Named as in set_ui_preferences.
        out.insert(QStringLiteral("useProxies"), m_controller->playback()->useProxies());
        out.insert(QStringLiteral("proxySize"), m_controller->playback()->proxySize());
        out.insert(QStringLiteral("proxyLocation"), m_controller->preferences()->proxyLocation());
        out.insert(QStringLiteral("proxyFolder"), m_controller->preferences()->proxyFolder());
        return ok(out);
    };

    if (tool == QLatin1String("cancel_proxies")) {
        // Includes automatic proxies still waiting for their sidecar scan. A build whose last
        // frames already landed may still finish as ready.
        const int cancelled = lib->proxyQueuedCount() + lib->autoProxyPendingCount()
            + (lib->proxyBusy() && !lib->proxyCancelling(lib->proxyBuildingId()) ? 1 : 0);
        lib->cancelProxies();
        return reply({{QStringLiteral("cancelled"), cancelled}});
    }

    // Which assets: listed ones, the assets of listed clips, or (all / all_slow) every video.
    const drift::Project &project = *m_controller->project();
    QStringList ids;
    QStringList unknown;
    QJsonArray noMedia;
    bool picked = false;
    for (const QJsonValue &v : args.value(QStringLiteral("assets")).toArray()) {
        picked = true;
        const int index = resolveAsset(v);
        const QString id = index >= 0 ? lib->assetIdAt(index) : QString();
        if (id.isEmpty())
            unknown.append(v.isDouble() ? QString::number(v.toInt()) : v.toString());
        else if (!ids.contains(id))
            ids.append(id);
    }
    for (const QJsonValue &v : args.value(QStringLiteral("clips")).toArray()) {
        picked = true;
        if (!v.isString())
            return err("bad_args", QStringLiteral("clips must be clip ids"));
        const QString clipId = v.toString();
        const QPair<int, int> at = clipId.isEmpty() ? qMakePair(-1, -1) : m_controller->mcp()->locateClip(clipId);
        const drift::Clip *clip = at.first >= 0 && at.first < project.tracks().size()
                && at.second >= 0 && at.second < project.tracks().at(at.first).clips.size()
            ? &project.tracks().at(at.first).clips.at(at.second)
            : nullptr;
        if (!clip)
            unknown.append(clipId);
        else if (clip->assetId.isEmpty())
            noMedia.append(QJsonObject{{QStringLiteral("clip"), clipId}, {QStringLiteral("reason"), QStringLiteral("no_media")}});
        else if (!ids.contains(clip->assetId))
            ids.append(clip->assetId);
    }
    if (!unknown.isEmpty())
        return err("not_found", QStringLiteral("Unknown assets or clips: %1").arg(unknown.join(QStringLiteral(", "))));
    const bool allSlow = jsonBool(args.value(QStringLiteral("all_slow")), false);
    const bool all = jsonBool(args.value(QStringLiteral("all")), false) || allSlow;
    if (picked && all)
        return err("bad_args", QStringLiteral("Pass assets/clips or all/all_slow, not both"));
    if (!picked) {
        if (!all && tool != QLatin1String("proxy_status"))
            return err("bad_args", QStringLiteral("Pass assets, clips, all:true or all_slow:true"));
        for (const QString &id : project.assetOrder()) {
            const drift::MediaAsset *asset = project.asset(id);
            if (asset && asset->kind == drift::MediaKind::Video)
                ids.append(id);
        }
    }

    if (tool == QLatin1String("proxy_status")) {
        constexpr int kMaxRows = 500;
        QJsonArray rows;
        QJsonObject counts;
        QJsonArray skipped = noMedia;
        for (const QString &id : std::as_const(ids)) {
            const QString state = lib->proxyState(id);
            if (state.isEmpty()) {
                if (picked)
                    skipped.append(QJsonObject{{QStringLiteral("asset"), id}, {QStringLiteral("reason"), QStringLiteral("not_video")}});
                continue;
            }
            counts.insert(state, counts.value(state).toInt() + 1);
            if (rows.size() >= kMaxRows)
                continue;
            QJsonObject row{{QStringLiteral("asset"), id},
                            {QStringLiteral("name"), project.asset(id)->name},
                            {QStringLiteral("state"), state}};
            if (state == QLatin1String("none")) {
                if (const QString error = lib->proxyError(id); !error.isEmpty())
                    row.insert(QStringLiteral("error"), error);
            } else if (state == QLatin1String("ready") || state == QLatin1String("linked")) {
                row.insert(QStringLiteral("location"), lib->proxyWhere(id));
                row.insert(QStringLiteral("path"), lib->proxyPath(id));
            }
            rows.append(row);
        }
        QJsonObject out{{QStringLiteral("proxies"), rows}, {QStringLiteral("counts"), counts}};
        if (!skipped.isEmpty())
            out.insert(QStringLiteral("skipped"), skipped);
        int total = 0;
        for (const QJsonValue &n : std::as_const(counts))
            total += n.toInt();
        if (total > rows.size())
            out.insert(QStringLiteral("truncated"), true);
        return reply(out);
    }

    if (tool == QLatin1String("remove_proxies")) {
        QStringList removable;
        QJsonArray kept = noMedia;
        for (const QString &id : std::as_const(ids)) {
            const QString state = lib->proxyState(id);
            if (state == QLatin1String("queued") || state == QLatin1String("building")
                || state == QLatin1String("ready") || lib->isAutoProxyPending(id)) {
                removable.append(id);
            } else if (picked) {
                kept.append(QJsonObject{
                    {QStringLiteral("asset"), id},
                    // Drift never deletes a proxy made elsewhere.
                    {QStringLiteral("reason"), state.isEmpty() ? QStringLiteral("not_video") : state}});
            }
        }
        lib->removeProxies(removable);
        return reply({{QStringLiteral("removed"), QJsonArray::fromStringList(removable)},
                      {QStringLiteral("kept"), kept}});
    }

    // create_proxies
    QStringList candidates;
    QJsonArray already;
    QJsonArray skipped = noMedia;
    for (const QString &id : std::as_const(ids)) {
        const QString state = lib->proxyState(id);
        if (state.isEmpty()) {
            skipped.append(QJsonObject{{QStringLiteral("asset"), id}, {QStringLiteral("reason"), QStringLiteral("not_video")}});
        } else if (lib->isMissing(id)) {
            skipped.append(QJsonObject{{QStringLiteral("asset"), id}, {QStringLiteral("reason"), QStringLiteral("missing")}});
        } else if (state != QLatin1String("none") && !lib->proxyCancelling(id)) {
            already.append(QJsonObject{{QStringLiteral("asset"), id}, {QStringLiteral("state"), state}});
        } else {
            candidates.append(id);
        }
    }
    QJsonObject out;
    QStringList queue = candidates;
    if (allSlow) {
        // Probing every file can take a while on slow storage: wait without freezing the UI,
        // and only so long.
        constexpr int kProbeTimeoutMs = 60000;
        QFuture<QStringList> slow = lib->slowToPreview(candidates);
        if (!slow.isFinished()) {
            QEventLoop loop;
            QFutureWatcher<QStringList> watcher;
            QObject::connect(&watcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
            QTimer timeout;
            timeout.setSingleShot(true);
            QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
            watcher.setFuture(slow);
            timeout.start(kProbeTimeoutMs);
            if (!slow.isFinished())
                loop.exec();
        }
        if (!slow.isFinished())
            return err("timeout", QStringLiteral("Probing the footage took over a minute; pass assets or all:true instead"));
        queue.clear();
        // The project may have changed while the loop ran.
        for (const QString &id : slow.result()) {
            const QString state = lib->proxyState(id);
            if (state.isEmpty())
                skipped.append(QJsonObject{{QStringLiteral("asset"), id}, {QStringLiteral("reason"), QStringLiteral("gone")}});
            else if (lib->isMissing(id))
                skipped.append(QJsonObject{{QStringLiteral("asset"), id}, {QStringLiteral("reason"), QStringLiteral("missing")}});
            else if (state == QLatin1String("none") || lib->proxyCancelling(id))
                queue.append(id);
            else
                already.append(QJsonObject{{QStringLiteral("asset"), id}, {QStringLiteral("state"), state}});
        }
        out.insert(QStringLiteral("not_slow"), int(candidates.size() - slow.result().size()));
    }
    lib->createProxies(queue);
    out.insert(QStringLiteral("queued"), QJsonArray::fromStringList(queue));
    out.insert(QStringLiteral("already"), already);
    out.insert(QStringLiteral("skipped"), skipped);
    return reply(out);
}

QJsonObject McpDispatcher::opBakes(const QString &tool, const QJsonObject &args)
{
    BakeController *bakes = m_controller->bakes();
    static const QStringList qualityNames = {QStringLiteral("compact"), QStringLiteral("balanced"),
                                             QStringLiteral("high")};
    const auto qualityName = [](int preset) { return qualityNames.at(qBound(0, preset, 2)); };
    // Every reply ends with the queue state, as list_bakes gives it.
    const auto tail = [bakes](QJsonObject out) {
        out.insert(QStringLiteral("busy"), bakes->busy());
        out.insert(QStringLiteral("queued"), bakes->queuedCount());
        return ok(out);
    };
    const auto cacheError = [this, bakes]() {
        return !bakes->busy() && bakes->queuedCount() == 0
            ? err("io_error", m_controller->lastMessage())
            : QJsonObject();
    };
    const int fps = qMax(1, m_controller->project()->fps());
    const auto bakeIds = [bakes]() {
        QStringList ids;
        for (const drift::BakeEntry &row : bakes->bakes())
            ids.append(row.id);
        return ids;
    };

    if (tool == QLatin1String("list_bakes")) {
        bakes->refreshStale();
        QJsonArray rows;
        for (const drift::BakeEntry &b : bakes->bakes()) {
            QJsonObject row{{QStringLiteral("id"), b.id},
                            {QStringLiteral("start"), b.start},
                            {QStringLiteral("end"), b.end},
                            {QStringLiteral("state"), b.state},
                            {QStringLiteral("bytes"), b.bytes},
                            {QStringLiteral("quality"), qualityName(b.quality)},
                            {QStringLiteral("width"), b.width},
                            {QStringLiteral("height"), b.height}};
            if (b.state == QLatin1String("baking"))
                row.insert(QStringLiteral("progress"), b.progress);
            rows.append(row);
        }
        QJsonObject out{{QStringLiteral("bakes"), rows},
                        {QStringLiteral("n"), rows.size()},
                        {QStringLiteral("stale"), bakes->staleCount()},
                        {QStringLiteral("file_bytes"), bakes->totalBytes()},
                        {QStringLiteral("quality"), qualityName(bakes->bakeQuality())}};
        if (bakes->busy())
            out.insert(QStringLiteral("progress"), bakes->progress());
        return tail(out);
    }

    if (tool == QLatin1String("cancel_bake")) {
        const bool had = bakes->busy() || bakes->queuedCount() > 0;
        bakes->cancelBake();
        return tail({{QStringLiteral("cancelled"), had}});
    }

    if (tool == QLatin1String("bake_range")) {
        if (!m_controller->activeSequenceId().isEmpty())
            return err("bad_args", QStringLiteral("Bakes are of the main timeline: open_composite({main:true}) first"));
        const double from = jsonNumber(args.value(QStringLiteral("from")), -1.0);
        const double to = jsonNumber(args.value(QStringLiteral("to")), -1.0);
        if (from < 0 || to <= from)
            return err("bad_args", QStringLiteral("from must be >= 0 and to greater than from"));
        // Clamped first, so a huge value can't overflow the microsecond conversion.
        const double end = drift::usToSeconds(m_controller->project()->sequenceDurationUs({}));
        const auto f = bakes->bakeRange(drift::secondsToUs(qMin(from, end)), drift::secondsToUs(qMin(to, end)));
        if (f.second <= f.first)
            return err("bad_args", QStringLiteral("Nothing to bake: the range holds no frame of the main timeline "
                                                  "(it ends at %1 s)").arg(end));
        if (const QJsonObject e = cacheError(); !e.isEmpty())
            return e;
        return tail({{QStringLiteral("start"), double(f.first) / fps}, {QStringLiteral("end"), double(f.second) / fps}});
    }

    if (tool == QLatin1String("rebake")) {
        const bool hasId = args.contains(QStringLiteral("id"));
        const bool stale = jsonBool(args.value(QStringLiteral("stale")));
        if (hasId == stale)
            return err("bad_args", QStringLiteral("Pass exactly one of id or stale:true"));
        if (bakes->busy() || bakes->queuedCount() > 0)
            return err("conflict", QStringLiteral("A bake is running: wait_idle({kinds:[\"bake\"]}) or cancel_bake first"));
        bakes->refreshStale();
        if (stale) {
            const int n = bakes->rebakeAllStale();
            if (n > 0)
                if (const QJsonObject e = cacheError(); !e.isEmpty())
                    return e;
            return tail({{QStringLiteral("n"), n}});
        }
        const QString id = args.value(QStringLiteral("id")).toString();
        if (id == QLatin1String("pending") || !bakeIds().contains(id))
            return err("not_found", QStringLiteral("No bake %1; read ids from list_bakes (\"pending\" is the running "
                                                   "bake, which has no id yet)").arg(id));
        const auto f = bakes->rebakeRange(id);
        if (f.second <= f.first)
            return err("bad_args", QStringLiteral("Bake %1 now lies past the end of the main timeline; delete_bake it").arg(id));
        if (const QJsonObject e = cacheError(); !e.isEmpty())
            return e;
        return tail({{QStringLiteral("start"), double(f.first) / fps}, {QStringLiteral("end"), double(f.second) / fps}});
    }

    // delete_bake
    bakes->refreshStale();
    const bool hasId = args.contains(QStringLiteral("id"));
    const bool all = jsonBool(args.value(QStringLiteral("all")));
    if (hasId == all)
        return err("bad_args", QStringLiteral("Pass exactly one of id or all:true"));
    if (all) {
        QJsonArray deleted;
        for (const QString &id : bakeIds()) {
            if (id != QLatin1String("pending"))
                deleted.append(id);
        }
        const bool wasBusy = bakes->busy();
        bakes->deleteAllBakes();
        QJsonObject out{{QStringLiteral("deleted"), deleted}};
        if (wasBusy)
            out.insert(QStringLiteral("pending"), true);
        return tail(out);
    }
    if (bakes->busy())
        return err("conflict", QStringLiteral("A bake is running: cancel_bake or wait_idle({kinds:[\"bake\"]}) first"));
    const QString id = args.value(QStringLiteral("id")).toString();
    if (!bakeIds().contains(id))
        return err("not_found", QStringLiteral("No bake %1; read ids from list_bakes").arg(id));
    bakes->deleteBake(id);
    return tail({{QStringLiteral("deleted"), QJsonArray{id}}});
}

// Typed handlers that were inline branches of applyOneExtended, one section per toolbox (as in
// McpDispatcher.h), so parallel migrations never edit the same lines.

// media

// timeline

// canvas

// playback

// text

// effects

// project

QJsonObject McpDispatcher::opExportChapters(const ExportChaptersArgs &args)
{
    const drift::Project &project = *m_controller->project();
    const int count = static_cast<int>(drift::interchange::chapterSpans(project).size());
    const ChapterFormat format = args.format.value_or(ChapterFormat::txt);
    // YouTube timestamps have no empty form; csv and json write a header with no rows.
    if (format == ChapterFormat::txt && count == 0)
        return err("not_found", QStringLiteral("Project has no bookmarks to export as chapters"));
    QByteArray bytes;
    QString formatName;
    switch (format) {
    case ChapterFormat::txt:
        bytes = drift::interchange::exportToChaptersTxt(project);
        formatName = QStringLiteral("txt");
        break;
    case ChapterFormat::csv:
        bytes = drift::interchange::exportToChaptersCsv(project);
        formatName = QStringLiteral("csv");
        break;
    case ChapterFormat::json:
        bytes = drift::interchange::exportToChaptersJson(project);
        formatName = QStringLiteral("json");
        break;
    }

    QJsonObject reply{{QStringLiteral("format"), formatName},
                      {QStringLiteral("count"), count},
                      {QStringLiteral("content"), QString::fromUtf8(bytes)}};
    if (args.path) {
        const QString path = localPath(*args.path);
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path must be non-empty when given"));
        const QFileInfo info(path);
        if (!info.absoluteDir().exists() && !QDir().mkpath(info.absolutePath()))
            return err("bad_args", QStringLiteral("Could not create parent folder"));
        QSaveFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            return err("io_error", QStringLiteral("Could not write %1").arg(info.absoluteFilePath()));
        reply.insert(QStringLiteral("path"), info.absoluteFilePath());
        if (const QString url = workspace::fileUrl(info.absoluteFilePath()); !url.isEmpty())
            reply.insert(QStringLiteral("url"), url);
    }
    return ok(reply);
}

// keyframes

// speed

// ui

// shapes

// motion

// model3d

// subtitles

// segmentation

// ai

// audio

// scene

// multicam

// market

// transcript

// voice

// procedural

// generators

QJsonObject McpDispatcher::applyOneExtended(const QString &tool, const QJsonObject &args)
{
    if (tool == QLatin1String("create_proxies") || tool == QLatin1String("proxy_status")
        || tool == QLatin1String("remove_proxies") || tool == QLatin1String("cancel_proxies"))
        return opProxies(tool, args);
    if (tool == QLatin1String("list_bakes") || tool == QLatin1String("bake_range") || tool == QLatin1String("rebake")
        || tool == QLatin1String("delete_bake") || tool == QLatin1String("cancel_bake"))
        return opBakes(tool, args);

    // --- media ---
    if (tool == QLatin1String("remove_asset")) {
        const int index = resolveAsset(args.value(QStringLiteral("asset")));
        if (index < 0)
            return err("not_found", QStringLiteral("Unknown asset"));
        if (m_controller->clipCountForAsset(index) > 0)
            return err("in_use", QStringLiteral("Clips use this asset; delete them first, or use "
                                                "remove_unused_assets for media nothing uses"));
        if (!m_controller->removeAsset(index))
            return err("locked", QStringLiteral("This is a timeline with a locked track; unlock the "
                                                "track and try again. Nothing was removed"));
        return ok({{QStringLiteral("removed"), index}});
    }

    if (tool == QLatin1String("source_lab_import_chapters")) {
        SourceLabController *lab = m_controller->sourceLab();
        if (!lab)
            return err("not_found", QStringLiteral("Source Lab unavailable"));
        if (args.contains(QStringLiteral("asset"))) {
            const int index = resolveAsset(args.value(QStringLiteral("asset")));
            if (index < 0)
                return err("not_found", QStringLiteral("Unknown asset"));
            AssetLibrary *lib = m_controller->assetLibrary();
            const QString assetId = lib ? lib->assetIdAt(index) : QString();
            if (assetId.isEmpty() || !lab->load(assetId))
                return err("not_found", QStringLiteral("Could not load asset into Source Lab"));
        } else if (lab->currentAssetId().isEmpty()) {
            return err("bad_args", QStringLiteral("asset required (no asset loaded in Source Lab)"));
        }
        const int imported = lab->importChapters();
        if (!lab->lastError().isEmpty())
            return err("apply_failed", lab->lastError());
        return ok({{QStringLiteral("asset"), lab->currentAssetId()},
                   {QStringLiteral("imported"), imported},
                   {QStringLiteral("ranges"), lab->ranges().size()}});
    }

    if (tool == QLatin1String("list_folders")) {
        const BinFolderListModel *folders = m_controller->bin()->folderModel();
        AssetLibrary *lib = m_controller->assetLibrary();
        QHash<QString, int> counts;
        for (int i = 0; lib && i < lib->count(); ++i)
            ++counts[lib->assetAt(i).folderId];
        QJsonArray out;
        for (int i = 0; i < folders->count(); ++i) {
            const drift::BinFolder f = folders->folderAt(i);
            const QString id = f.id;
            out.append(QJsonObject{{QStringLiteral("id"), id},
                                   {QStringLiteral("name"), f.name},
                                   {QStringLiteral("parentId"), f.parentId},
                                   {QStringLiteral("count"), counts.value(id)}});
        }
        return ok({{QStringLiteral("folders"), out}});
    }

    if (tool == QLatin1String("create_folder")) {
        const QString name = argString(args, QStringLiteral("name")).trimmed();
        if (name.isEmpty())
            return err("bad_args", QStringLiteral("name required"));
        QString parent;
        if (!resolveFolder(args.value(QStringLiteral("parent")), &parent))
            return err("not_found", QStringLiteral("Unknown or ambiguous parent folder"));
        const QString id = m_controller->bin()->createFolder(name, parent);
        if (id.isEmpty())
            return err("failed", QStringLiteral("Folder not created"));
        return ok({{QStringLiteral("id"), id}});
    }

    if (tool == QLatin1String("move_asset_to_folder")) {
        const int index = resolveAsset(args.value(QStringLiteral("asset")));
        if (index < 0)
            return err("not_found", QStringLiteral("Unknown asset"));
        QString folder;
        if (!resolveFolder(args.value(QStringLiteral("folder")), &folder))
            return err("not_found", QStringLiteral("Unknown or ambiguous folder"));
        const bool changed = m_controller->bin()->moveAssetToFolder(index, folder);
        return ok({{QStringLiteral("asset"), m_controller->assetLibrary()->assetIdAt(index)},
                   {QStringLiteral("folderId"), folder}, {QStringLiteral("changed"), changed}});
    }

    if (tool == QLatin1String("rename_folder")) {
        QString folder;
        if (!resolveFolder(args.value(QStringLiteral("folder")), &folder) || folder.isEmpty())
            return err("not_found", QStringLiteral("Unknown or ambiguous folder"));
        const QString name = argString(args, QStringLiteral("name")).trimmed();
        if (name.isEmpty())
            return err("bad_args", QStringLiteral("name required"));
        const bool changed = m_controller->bin()->renameFolder(folder, name);
        return ok({{QStringLiteral("id"), folder}, {QStringLiteral("name"), name}, {QStringLiteral("changed"), changed}});
    }

    if (tool == QLatin1String("delete_folder")) {
        QString folder;
        if (!resolveFolder(args.value(QStringLiteral("folder")), &folder) || folder.isEmpty())
            return err("not_found", QStringLiteral("Unknown or ambiguous folder"));
        MediaBinController *bin = m_controller->bin();
        if (!jsonBool(args.value(QStringLiteral("recursive")))) {
            if (!bin->deleteFolder(folder))
                return err("failed", QStringLiteral("Folder not deleted"));
            return ok({{QStringLiteral("deleted"), QJsonArray{folder}}, {QStringLiteral("removedAssets"), 0}});
        }

        // Parents before children, so deleting from the back never lifts a doomed subfolder.
        const BinFolderListModel *folders = bin->folderModel();
        QStringList subtree{folder};
        for (int n = 0; n < subtree.size(); ++n) {
            for (int i = 0; i < folders->count(); ++i) {
                const drift::BinFolder f = folders->folderAt(i);
                const QString id = f.id;
                if (f.parentId == subtree.at(n) && !subtree.contains(id))
                    subtree.append(id);
            }
        }
        AssetLibrary *lib = m_controller->assetLibrary();
        QStringList assets;
        QJsonArray inUse;
        for (int i = 0; lib && i < lib->count(); ++i) {
            if (!subtree.contains(lib->assetAt(i).folderId))
                continue;
            assets.append(lib->assetIdAt(i));
            if (m_controller->clipCountForAsset(i) > 0)
                inUse.append(lib->assetIdAt(i));
        }
        if (!inUse.isEmpty())
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("in_use")},
                    {QStringLiteral("detail"), QStringLiteral("Assets under this folder have clips on the timeline")},
                    {QStringLiteral("assets"), inUse}};

        // A timeline with a locked track can't be deleted. Checked before the batch opens, so a
        // refusal leaves the edit revision and the change feed alone. The open timeline's stored
        // copy is stale: its live tracks are the project's.
        {
            const drift::Project *project = m_controller->project();
            for (const QString &id : std::as_const(assets)) {
                const auto it = project->assets().constFind(id);
                if (it == project->assets().constEnd() || it->kind != drift::MediaKind::Composite
                    || it->sequenceId.isEmpty())
                    continue;
                const QList<drift::Track> &tracks = project->activeSequenceId() == it->sequenceId
                                                        ? project->tracks()
                                                        : project->sequenceTracks(it->sequenceId);
                for (const drift::Track &track : tracks) {
                    if (track.locked)
                        return err("locked", QStringLiteral("A timeline under this folder has a locked track; unlock it "
                                                            "and try again. Nothing was deleted"));
                }
            }
        }
        m_controller->mcp()->beginBatch();
        const int removed = assets.isEmpty() ? 0 : m_controller->removeAssets(assets);
        if (!assets.isEmpty() && removed == 0) {
            m_controller->mcp()->endBatch(QStringLiteral("Folder deleted"), false);
            return err("locked", QStringLiteral("A timeline under this folder has a locked track; unlock it "
                                                "and try again. Nothing was deleted"));
        }
        for (int i = subtree.size() - 1; i >= 0; --i)
            bin->deleteFolder(subtree.at(i));
        m_controller->mcp()->endBatch(QStringLiteral("Folder deleted"), true);
        return ok({{QStringLiteral("deleted"), QJsonArray::fromStringList(subtree)},
                   {QStringLiteral("removedAssets"), removed}});
    }

    if (tool == QLatin1String("replace_asset")) {
        const int index = resolveAsset(args.value(QStringLiteral("asset")));
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (index < 0)
            return err("not_found", QStringLiteral("Unknown asset"));
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path required"));
        if (!QFileInfo::exists(path))
            return err("not_found", QStringLiteral("File not found"));
        // The replace re-probes the file (same path or not, with the same cache invalidation as
        // refresh_asset), but asynchronously: wait for it, like import_media does, so the reply
        // carries the new duration rather than the old one.
        const QString id = m_controller->assetLibrary()->assetIdAt(index);
        if (m_controller->assetLibrary()->isImportPending(id))
            return err("busy", QStringLiteral("The asset is already being re-read; try again when it lands"));
        AssetLibrary *lib = m_controller->assetLibrary();
        bool finished = false;
        bool replaced = false;
        bool starting = true;
        quint64 ourProbe = 0;
        QString message;
        // Only this replace's outcome: its own synchronous refusal while replaceSource runs, then
        // the result of the probe it started. Other replaces -- of other assets, or of this one
        // once ours has landed -- can finish during the wait below and are not ours.
        // The bin emits on this thread, so the connection is direct and never outlives this frame.
        const QMetaObject::Connection watch = QObject::connect(
            m_controller->bin(), &MediaBinController::replaceFinishedFor, m_controller->bin(),
            [&](const QString &assetId, bool succeeded, const QString &detail) {
                if (assetId != id || finished) // clazy:exclude=lambda-in-connect
                    return;
                if (!starting && (ourProbe == 0 || lib->completingProbeToken() != ourProbe)) // clazy:exclude=lambda-in-connect
                    return;
                finished = true;
                replaced = succeeded; // clazy:exclude=lambda-in-connect
                message = detail; // clazy:exclude=lambda-in-connect
            });
        const bool started = m_controller->bin()->replaceSource(index, QUrl::fromLocalFile(path));
        starting = false;
        if (!started) {
            QObject::disconnect(watch);
            return err("bad_args", message.isEmpty() ? QStringLiteral("Replace refused") : message);
        }
        ourProbe = lib->probeTokenFor(id);
        QJsonObject result = waitImport({id});
        QObject::disconnect(watch);
        if (!result.value(QStringLiteral("ok")).toBool())
            return result; // still probing (import_timeout) or no bin
        // Success only on this replace's own confirmation: a probe cancelled underneath (the
        // project replaced during the wait) ends without one.
        if (!finished || !replaced)
            return err("replace_failed", !message.isEmpty() ? message
                                                            : QStringLiteral("The replace did not complete"));
        result.insert(QStringLiteral("index"), m_controller->assetLibrary()->indexOfId(id));
        result.insert(QStringLiteral("path"), path);
        result.insert(QStringLiteral("reprobed"), QJsonArray{id});
        return result;
    }

    if (tool == QLatin1String("refresh_asset")) {
        const int index = resolveAsset(args.value(QStringLiteral("asset")));
        if (index < 0)
            return err("not_found", QStringLiteral("Unknown asset"));
        AssetLibrary *lib = m_controller->assetLibrary();
        const QString id = lib->assetIdAt(index);
        if (!m_controller->bin()->refreshSource(index))
            return err("bad_args", QStringLiteral("Not a file on disk, or already being re-read"));
        QJsonObject result = waitImport({id});
        QJsonObject outcome;
        addRefreshOutcome(outcome, {id});
        result.insert(QStringLiteral("stale"), outcome.contains(QStringLiteral("stale")));
        return result;
    }

    if (tool == QLatin1String("export_asset_image")) {
        const int index = resolveAsset(args.value(QStringLiteral("asset")));
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (index < 0)
            return err("not_found", QStringLiteral("Unknown asset"));
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path required"));
        const QFileInfo info(path);
        if (!info.absoluteDir().exists() && !QDir().mkpath(info.absolutePath()))
            return err("bad_args", QStringLiteral("Could not create parent folder"));
        if (!m_controller->bin()->exportImage(index, QUrl::fromLocalFile(path)))
            return err("bad_args", QStringLiteral("Export refused"));
        QJsonObject result{{QStringLiteral("index"), index}, {QStringLiteral("path"), path}};
        if (const QString url = workspace::fileUrl(path); !url.isEmpty())
            result.insert(QStringLiteral("url"), url);
        return ok(result);
    }

    // Listed and reachable only in a headless process; checkOp refuses them elsewhere.
    if (tool == QLatin1String("list_files"))
        return workspace::listFiles(argString(args, QStringLiteral("dir")), argString(args, QStringLiteral("glob")));

    if (tool == QLatin1String("import_url"))
        return workspace::importUrl(m_controller, argString(args, QStringLiteral("url")),
                                    argString(args, QStringLiteral("name")),
                                    jsonBool(args.value(QStringLiteral("import")), true));

    if (tool == QLatin1String("import_media_bytes")) {
        AssetLibrary *lib = m_controller->assetLibrary();
        if (!lib)
            return err("not_found", QStringLiteral("No media bin"));
        const QByteArray data = QByteArray::fromBase64(args.value(QStringLiteral("data")).toString().toUtf8());
        if (data.isEmpty())
            return err("bad_args", QStringLiteral("data required (base64)"));
        QString writePath = localPath(argString(args, QStringLiteral("path")));
        std::unique_ptr<QTemporaryDir> tempDir;
        if (writePath.isEmpty()) {
            const QString name = argString(args, QStringLiteral("name"));
            if (name.isEmpty())
                return err("bad_args", QStringLiteral("name required when path omitted"));
            tempDir = std::make_unique<QTemporaryDir>();
            if (!tempDir->isValid())
                return err("bad_args", QStringLiteral("Could not create temp directory"));
            writePath = tempDir->filePath(name);
        } else {
            const QFileInfo info(writePath);
            if (!info.absoluteDir().exists() && !QDir().mkpath(info.absolutePath()))
                return err("bad_args", QStringLiteral("Could not create parent folder"));
        }
        QFile file(writePath);
        if (!file.open(QIODevice::WriteOnly))
            return err("bad_args", QStringLiteral("Could not write file"));
        if (file.write(data) != data.size())
            return err("bad_args", QStringLiteral("Write incomplete"));
        file.close();
        const QStringList ids = lib->importLocalPaths({writePath});
        if (ids.isEmpty())
            return err("import_failed", QStringLiteral("Import refused"));
        return waitImport(ids);
    }

    // --- project ---
    if (tool == QLatin1String("load_project")) {
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path required"));
        ProjectFileController *projectFile = m_controller->projectFile();
        if (projectFile->projectLoadPending())
            return err("busy", QStringLiteral("Another project is still opening"));

        // The load runs on a worker; answer once the document is in, so the agent's next call
        // sees it rather than the project it replaced.
        bool loaded = false;
        QString message;
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        QObject::connect(projectFile, &ProjectFileController::projectLoadFinished, &loop,
                         [&](bool success, const QString &text) {
                             loaded = success;
                             message = text;
                             loop.quit();
                         });
        projectFile->loadProject(QUrl::fromLocalFile(path));
        if (projectFile->projectLoadPending()) {
            timeout.start(300000);
            loop.exec();
        }
        if (projectFile->projectLoadPending())
            return err("load_timeout", QStringLiteral("Project is still opening"));
        if (!loaded)
            return err("load_failed", message);
        // Desktop already leaves the start screen on projectLoadFinished; Android's Home does
        // not, since its own open paths push the editor themselves.
        emit projectFile->startScreenRequested(false);
        // Opening re-probes media rewritten in place since the project was saved (started by
        // the same projectLoadFinished this waited on). Answer once those land too, or the
        // agent's next place_clip would size itself from the duration saved with the project.
        QStringList assetIds;
        if (AssetLibrary *lib = m_controller->assetLibrary()) {
            for (int i = 0; i < lib->count(); ++i)
                assetIds.append(lib->assetIdAt(i));
        }
        // The load itself succeeded either way; a refresh still running at the cap is reported
        // in stale rather than turning that into an error.
        const QStringList refreshing = refreshingIds(assetIds);
        if (!refreshing.isEmpty())
            waitImport(refreshing);
        QJsonObject result = ok({{QStringLiteral("path"), path}});
        addRefreshOutcome(result, refreshing);
        if (!projectFile->lastImportedFonts().isEmpty())
            result.insert(QStringLiteral("importedFonts"),
                          QJsonArray::fromStringList(projectFile->lastImportedFonts()));
        if (!projectFile->lastMissingFonts().isEmpty())
            result.insert(QStringLiteral("missingFonts"),
                          QJsonArray::fromVariantList(projectFile->lastMissingFonts()));
        return result;
    }

    if (tool == QLatin1String("new_project")) {
        // An agent-created project never prompts for a layout: the canvas is either the one passed
        // here or the project defaults. Validated before anything is discarded.
        const bool hasSize = args.contains(QStringLiteral("width")) || args.contains(QStringLiteral("height"));
        const int width = jsonInt(args.value(QStringLiteral("width")));
        const int height = jsonInt(args.value(QStringLiteral("height")));
        const bool hasFps = args.contains(QStringLiteral("fps"));
        const int fps = jsonInt(args.value(QStringLiteral("fps")));
        if (hasSize && (width <= 0 || height <= 0))
            return err("bad_args", QStringLiteral("width and height must both be > 0"));
        if (hasFps && fps <= 0)
            return err("bad_args", QStringLiteral("fps must be > 0"));
        ProjectFileController *projectFile = m_controller->projectFile();
        projectFile->newProject();
        if (hasSize || hasFps)
            projectFile->setProjectSetup(hasSize ? width : projectFile->projectWidth(),
                                         hasSize ? height : projectFile->projectHeight(),
                                         hasFps ? fps : projectFile->projectFps());
        m_controller->markProjectLayoutChosen();
        // After close_project the start screen is up; a new project is the way off it.
        emit projectFile->startScreenRequested(false);
        return ok({{QStringLiteral("w"), projectFile->projectWidth()},
                   {QStringLiteral("h"), projectFile->projectHeight()},
                   {QStringLiteral("fps"), projectFile->projectFps()}});
    }

    if (tool == QLatin1String("close_project")) {
        // Same discard as new_project, but the GUI lands on the start screen rather than an
        // empty editor. Raised before the reset so the layout chooser that newProject() reopens
        // defers to the start screen, exactly as the header's Close project does. The GUI posts
        // its own "Project closed" message from the same handler.
        ProjectFileController *projectFile = m_controller->projectFile();
        if (projectFile->projectLoadPending())
            return err("busy", QStringLiteral("A project is still opening"));
        emit projectFile->startScreenRequested(true);
        projectFile->newProject(/*silent=*/true);
        return ok({{QStringLiteral("closed"), true}});
    }

    if (tool == QLatin1String("package_project")) {
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path required"));
        m_controller->projectFile()->packageProject(QUrl::fromLocalFile(path));
        return ok({{QStringLiteral("started"), true}, {QStringLiteral("path"), path}});
    }

    if (tool == QLatin1String("cancel_package")) {
        m_controller->projectFile()->cancelPackage();
        return ok({{QStringLiteral("cancelled"), true}});
    }

    if (tool == QLatin1String("cancel_export")) {
        m_controller->cancelExport();
        return ok({{QStringLiteral("cancelled"), true}});
    }

    if (tool == QLatin1String("apply_canvas_crop")) {
        const double x = jsonNumber(args.value(QStringLiteral("x")), 0);
        const double y = jsonNumber(args.value(QStringLiteral("y")), 0);
        const double w = jsonNumber(args.value(QStringLiteral("width")), 0);
        const double h = jsonNumber(args.value(QStringLiteral("height")), 0);
        if (w <= 0 || h <= 0)
            return err("bad_args", QStringLiteral("width and height must be > 0"));
        m_controller->applyCanvasCrop(x, y, w, h);
        return ok({{QStringLiteral("x"), x},
                   {QStringLiteral("y"), y},
                   {QStringLiteral("width"), w},
                   {QStringLiteral("height"), h}});
    }

    // --- timeline ---
    if (tool == QLatin1String("move_track")) {
        const int from = jsonInt(args.value(QStringLiteral("from")));
        const int to = jsonInt(args.value(QStringLiteral("to")));
        if (from < 0 || to < 0)
            return err("bad_args", QStringLiteral("from and to required"));
        m_controller->moveTrack(from, to);
        return ok({{QStringLiteral("from"), from}, {QStringLiteral("to"), to}});
    }

    if (tool == QLatin1String("set_track_waveform")) {
        const int track = jsonInt(args.value(QStringLiteral("track")));
        if (track < 0 || track >= m_controller->tracks().size())
            return err("not_found", QStringLiteral("No such track"));
        if (!args.contains(QStringLiteral("show")))
            return err("bad_args", QStringLiteral("show required"));
        const bool show = jsonBool(args.value(QStringLiteral("show")));
        m_controller->setTrackClipDisplay(track, static_cast<int>(show ? Track::ClipDisplay::Waveform
                                                                       : Track::ClipDisplay::Both));
        return ok({{QStringLiteral("track"), track}, {QStringLiteral("show"), show}});
    }

    if (tool == QLatin1String("set_track_height")) {
        const int track = jsonInt(args.value(QStringLiteral("track")));
        if (track < 0 || track >= m_controller->tracks().size())
            return err("not_found", QStringLiteral("No such track"));
        if (!args.contains(QStringLiteral("scale")))
            return err("bad_args", QStringLiteral("scale required"));
        const double scale = jsonNumber(args.value(QStringLiteral("scale")), 1.0);
        m_controller->setTrackHeightScale(track, scale);
        return ok({{QStringLiteral("track"), track}, {QStringLiteral("scale"), m_controller->trackHeightScale(track)}});
    }

    if (tool == QLatin1String("select_clip")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        m_controller->selectClip(ref.track, ref.clip);
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("clear_selection")) {
        m_controller->clearSelection();
        return ok({});
    }

    if (tool == QLatin1String("select_all_clips")) {
        m_controller->selectAllClips();
        return ok({});
    }

    if (tool == QLatin1String("copy_selection")) {
        m_controller->copySelection();
        return ok({});
    }

    if (tool == QLatin1String("cut_selection")) {
        m_controller->cutSelection();
        return ok({});
    }

    if (tool == QLatin1String("paste_at_playhead")) {
        const QSet<QString> before = clipIdSet(m_controller);
        m_controller->pasteAtPlayhead();
        return replyMintedClips(m_controller, before);
    }

    if (tool == QLatin1String("separate_audio")) {
        if (!m_controller->canSeparateAudioSelection())
            return err("bad_args", QStringLiteral("No separable clip selected"));
        m_controller->separateAudioFromSelection();
        return ok({});
    }

    if (tool == QLatin1String("make_composite")) {
        if (!m_controller->canMakeCompositeFromSelection())
            return err("bad_args", QStringLiteral(
                "Select clips on the main timeline first; composites cannot contain composites"));
        m_controller->makeCompositeFromSelection();
        const drift::Project *project = m_controller->project();
        const int track = m_controller->selectedTrack();
        const int index = m_controller->selectedClip();
        if (track < 0 || index < 0)
            return err("apply_failed", QStringLiteral("No composite was made"));
        const drift::Clip &clip = project->tracks().at(track).clips.at(index);
        return ok({{QStringLiteral("clip"), clip.id},
                   {QStringLiteral("sequence"), clip.sequenceId},
                   {QStringLiteral("asset"), clip.assetId}});
    }

    if (tool == QLatin1String("dissolve_composite")) {
        const drift::Project *project = m_controller->project();
        const int track = m_controller->selectedTrack();
        const int index = m_controller->selectedClip();
        if (!m_controller->canDissolveComposite(track, index))
            return err("bad_args", QStringLiteral(
                "Select a composite clip on the main timeline first"));
        const drift::Clip &composite = project->tracks().at(track).clips.at(index);
        const QString compositeId = composite.id;
        const bool retimed = composite.hasSpeedCurve() || composite.reverse || !qFuzzyCompare(composite.effectiveSpeed(), 1.0);
        m_controller->dissolveComposite(track, index);
        for (const drift::Track &t : m_controller->project()->tracks()) {
            for (const drift::Clip &c : t.clips) {
                if (c.id != compositeId)
                    continue;
                if (retimed)
                    return err("apply_failed", QStringLiteral(
                        "The composite could not be dissolved (ramped, reversed or retimed composites are refused)"));
                return err("locked", QStringLiteral(
                    "Dissolving would change or delete a locked track; unlock it and try again"));
            }
        }
        return ok({});
    }

    if (tool == QLatin1String("open_composite")) {
        QString sequenceId;
        if (args.value(QStringLiteral("main")).toBool()) {
            sequenceId.clear();
        } else if (args.contains(QStringLiteral("sequence"))) {
            sequenceId = argString(args, QStringLiteral("sequence"));
            if (sequenceId.isEmpty() || !m_controller->project()->hasSequence(sequenceId))
                return err("not_found", QStringLiteral("Unknown sequence"));
        } else {
            const ClipRef ref = resolveClip(args);
            if (!ref.valid())
                return clipRefError(args);
            const drift::Clip &clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
            if (clip.type != drift::ClipType::Composite)
                return err("type_mismatch", QStringLiteral("Not a composite clip"));
            sequenceId = clip.sequenceId;
        }
        m_controller->openSequence(sequenceId);
        return ok({{QStringLiteral("activeSequence"), m_controller->activeSequenceId()}});
    }

    if (tool == QLatin1String("new_timeline")) {
        QString name;
        if (args.contains(QStringLiteral("name"))) {
            name = argString(args, QStringLiteral("name")).trimmed();
            if (name.isEmpty())
                return err("bad_args", QStringLiteral("name must be non-empty"));
        }
        QString folder = m_controller->bin()->currentFolderId();
        if (args.contains(QStringLiteral("folder")) && !resolveFolder(args.value(QStringLiteral("folder")), &folder))
            return err("not_found", QStringLiteral("Unknown or ambiguous folder"));
        const QString assetId = m_controller->createTimeline(name, folder);
        const drift::MediaAsset *asset = assetId.isEmpty() ? nullptr : m_controller->project()->asset(assetId);
        if (!asset)
            return err("apply_failed", QStringLiteral("No timeline was made"));
        const QString sequenceId = asset->sequenceId;
        const QString assetName = asset->name;
        if (jsonBool(args.value(QStringLiteral("open")), true))
            m_controller->openSequence(sequenceId);
        return ok({{QStringLiteral("sequence"), sequenceId},
                   {QStringLiteral("asset"), assetId},
                   {QStringLiteral("name"), assetName},
                   {QStringLiteral("activeSequence"), m_controller->activeSequenceId()}});
    }

    if (tool == QLatin1String("close_timeline")) {
        const QString sequenceId = argString(args, QStringLiteral("sequence")).trimmed();
        // Checked first: hasSequence("") is true for the main timeline.
        if (sequenceId.isEmpty())
            return err("bad_args", QStringLiteral("sequence required; the main timeline has no tab to close"));
        if (!m_controller->project()->hasSequence(sequenceId))
            return err("not_found", QStringLiteral("Unknown sequence"));
        const bool wasOpen = m_controller->project()->openSequenceTabs().contains(sequenceId)
                             || m_controller->activeSequenceId() == sequenceId;
        m_controller->closeSequenceTab(sequenceId);
        return ok({{QStringLiteral("closed"), wasOpen},
                   {QStringLiteral("activeSequence"), m_controller->activeSequenceId()}});
    }

    if (tool == QLatin1String("list_composites")) {
        const drift::Project *project = m_controller->project();
        QJsonArray rows;
        for (const QString &id : project->assetOrder()) {
            const drift::MediaAsset *asset = project->asset(id);
            if (!asset || asset->kind != drift::MediaKind::Composite)
                continue;
            rows.append(QJsonObject{
                {QStringLiteral("sequence"), asset->sequenceId},
                {QStringLiteral("asset"), asset->id},
                {QStringLiteral("name"), asset->name},
                {QStringLiteral("duration"), drift::usToSeconds(project->sequenceDurationUs(asset->sequenceId))},
                {QStringLiteral("open"), project->openSequenceTabs().contains(asset->sequenceId)},
                {QStringLiteral("active"), project->activeSequenceId() == asset->sequenceId},
            });
        }
        return ok({{QStringLiteral("composites"), rows},
                   {QStringLiteral("activeSequence"), project->activeSequenceId()}});
    }

    if (tool == QLatin1String("flatten_composite")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).type
            != drift::ClipType::Composite)
            return err("type_mismatch", QStringLiteral("Not a composite clip"));
        if (m_controller->exportInProgress() || m_controller->imageExportInProgress())
            return err("export_busy", QStringLiteral("An export is already running"));
        m_controller->setExportRequestedByAgent(true);
        const bool started = m_controller->flattenComposite(ref.track, ref.clip);
        m_controller->setExportRequestedByAgent(false);
        if (!started)
            return err("export_failed", QStringLiteral("Could not start flattening"));
        return ok({{QStringLiteral("started"), true}});
    }

    if (tool == QLatin1String("unlink_audio")) {
        if (!m_controller->canUnlinkSelection())
            return err("bad_args", QStringLiteral("No linked clips selected"));
        m_controller->unlinkSelectedClips();
        return ok({});
    }

    if (tool == QLatin1String("link_clips")) {
        if (!m_controller->canLinkSelection())
            return err("bad_args", QStringLiteral("Select two or more unlinked clips first"));
        m_controller->linkSelectedClips();
        return ok({});
    }

    if (tool == QLatin1String("merge_clips")) {
        if (args.contains(QStringLiteral("track"))) {
            const int track = jsonInt(args.value(QStringLiteral("track")));
            if (!m_controller->canMergeAllSubtitlesOnTrack(track))
                return err("bad_args", QStringLiteral("Track has fewer than two subtitle clips"));
            m_controller->mergeAllSubtitlesOnTrack(track);
            return ok({});
        }
        if (!m_controller->canMergeSelection())
            return err("bad_args", QStringLiteral("Cannot merge selection"));
        m_controller->mergeSelectedClips();
        return ok({});
    }

    if (tool == QLatin1String("align_clip_left")) {
        m_controller->alignSelectedClipLeft();
        return ok({});
    }

    if (tool == QLatin1String("align_clip_right")) {
        m_controller->alignSelectedClipRight();
        return ok({});
    }

    if (tool == QLatin1String("set_clip_name")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString name = args.value(QStringLiteral("name")).toString();
        if (name.trimmed().isEmpty())
            return err("bad_args", QStringLiteral("name required"));
        m_controller->setClipName(ref.track, ref.clip, name);
        return ok(clipFeedback(ref, {{QStringLiteral("name"), name}}));
    }

    if (tool == QLatin1String("set_clip_label")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!args.value(QStringLiteral("label")).isString())
            return err("bad_args", QStringLiteral("label required (a string; empty clears it)"));
        m_controller->setClipLabel(ref.track, ref.clip, args.value(QStringLiteral("label")).toString());
        const ClipRef after = resolveClip(QJsonObject{{QStringLiteral("clip"), ref.id}});
        return ok(clipFeedback(after, {{QStringLiteral("label"),
                                        m_controller->project()->tracks().at(after.track).clips.at(after.clip).label}}));
    }

    if (tool == QLatin1String("find_clips")) {
        // An explicit empty label finds the unlabelled clips.
        const bool byLabel = args.contains(QStringLiteral("label"));
        if (byLabel && !args.value(QStringLiteral("label")).isString())
            return err("bad_args", QStringLiteral("label must be a string (\"\" finds unlabelled clips)"));
        const QString label = argString(args, QStringLiteral("label"));
        const QString name = argString(args, QStringLiteral("name"));
        const QString kind = argString(args, QStringLiteral("kind"));
        const int track = args.contains(QStringLiteral("track")) ? jsonInt(args.value(QStringLiteral("track")), -1) : -1;
        if (args.contains(QStringLiteral("track")) && (track < 0 || track >= m_controller->project()->tracks().size()))
            return err("not_found", QStringLiteral("No such track"));
        QString assetId;
        if (args.contains(QStringLiteral("asset"))) {
            const int asset = resolveAsset(args.value(QStringLiteral("asset")));
            if (asset < 0)
                return err("not_found", QStringLiteral("Unknown asset"));
            assetId = m_controller->assetLibrary()->assetIdAt(asset);
        }
        struct Hit
        {
            int track;
            int clip;
            drift::TimeUs start;
        };
        QList<Hit> hits;
        const QList<drift::Track> &tracks = m_controller->project()->tracks();
        for (int t = 0; t < tracks.size(); ++t) {
            if (track >= 0 && t != track)
                continue;
            for (int c = 0; c < tracks.at(t).clips.size(); ++c) {
                const drift::Clip &clip = tracks.at(t).clips.at(c);
                if (byLabel && (label.isEmpty() ? !clip.label.isEmpty() : !drift::labelMatches(clip.label, label)))
                    continue;
                if (!name.isEmpty() && !clip.name.contains(name, Qt::CaseInsensitive))
                    continue;
                if (!assetId.isEmpty() && clip.assetId != assetId)
                    continue;
                if (!kind.isEmpty() && drift::clipTypeToString(clip.type) != kind)
                    continue;
                hits.append({t, c, clip.timelineStart});
            }
        }
        std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) {
            return a.start != b.start ? a.start < b.start : a.track < b.track;
        });
        QJsonArray clips;
        for (const Hit &hit : std::as_const(hits)) {
            QJsonObject clip = QJsonObject::fromVariantMap(m_controller->mcp()->compactClip(hit.track, hit.clip));
            clip.insert(QStringLiteral("track"), hit.track);
            clips.append(clip);
        }
        return ok({{QStringLiteral("clips"), clips}});
    }

    if (tool == QLatin1String("changes")) {
        const int since = args.contains(QStringLiteral("since")) ? jsonInt(args.value(QStringLiteral("since")), -1) : -1;
        if (args.contains(QStringLiteral("since")) && since < 0)
            return err("bad_args", QStringLiteral("since must be a revision (0 or more)"));
        const int limit = qBound(1, jsonInt(args.value(QStringLiteral("limit")), 50), 500);
        m_controller->mcp()->startChangeFeed();
        if (since < 0)
            return ok({{QStringLiteral("revision"), m_controller->mcp()->revision()}, {QStringLiteral("changes"), QJsonArray()}});
        return m_controller->mcp()->changesSince(since, limit);
    }

    if (tool == QLatin1String("diff")) {
        const QString from = argString(args, QStringLiteral("from"));
        if (from.isEmpty())
            return err("bad_args", QStringLiteral("from required"));
        return m_controller->mcp()->diffStates(from, argString(args, QStringLiteral("to")));
    }

    if (tool == QLatin1String("add_bookmark")) {
        if (!args.contains(QStringLiteral("at")))
            return err("bad_args", QStringLiteral("at required"));
        const double at = jsonNumber(args.value(QStringLiteral("at")), 0);
        const QString label = args.value(QStringLiteral("label")).toString();
        m_controller->addBookmark(at, label);
        return ok({{QStringLiteral("at"), at}, {QStringLiteral("label"), label}});
    }

    if (tool == QLatin1String("remove_bookmark")) {
        const int index = jsonInt(args.value(QStringLiteral("index")));
        if (index < 0)
            return err("bad_args", QStringLiteral("index required"));
        m_controller->removeBookmark(index);
        return ok({{QStringLiteral("removed"), index}});
    }

    if (tool == QLatin1String("update_bookmark")) {
        const int index = jsonInt(args.value(QStringLiteral("index")));
        if (index < 0)
            return err("bad_args", QStringLiteral("index required"));
        const QList<drift::Bookmark> marks = m_controller->bookmarks();
        if (index >= marks.size())
            return err("not_found", QStringLiteral("No bookmark at index %1 (%2 bookmarks)").arg(index).arg(marks.size()));
        const drift::Bookmark &current = marks.at(index);
        const double at = args.contains(QStringLiteral("at"))
                              ? jsonNumber(args.value(QStringLiteral("at")), 0)
                              : current.seconds();
        const QString label = args.contains(QStringLiteral("label"))
                                  ? args.value(QStringLiteral("label")).toString()
                                  : current.label;
        m_controller->updateBookmark(index, at, label);
        return ok({{QStringLiteral("index"), index}, {QStringLiteral("at"), at}, {QStringLiteral("label"), label}});
    }

    if (tool == QLatin1String("go_to_bookmark")) {
        const int index = jsonInt(args.value(QStringLiteral("index")));
        if (index < 0)
            return err("bad_args", QStringLiteral("index required"));
        m_controller->goToBookmark(index);
        return ok({{QStringLiteral("index"), index}});
    }

    if (tool == QLatin1String("bookmark_chapters")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (const QJsonObject mismatch = requireKind(ref, {QStringLiteral("video"), QStringLiteral("audio")},
                                                     "bookmark_chapters");
            !mismatch.isEmpty())
            return mismatch;
        const int added = m_controller->importClipChapters(ref.track, ref.clip);
        return ok({{QStringLiteral("added"), added},
                   {QStringLiteral("bookmarks"), m_controller->bookmarks().size()}});
    }

    if (tool == QLatin1String("freeze_frame")) {
        const QSet<QString> before = clipIdSet(m_controller);
        m_controller->freezeFrameAtPlayhead();
        return replyMintedClips(m_controller, before);
    }

    // --- canvas ---
    if (tool == QLatin1String("set_flip")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!args.contains(QStringLiteral("flipH")) && !args.contains(QStringLiteral("flipV")))
            return err("bad_args", QStringLiteral("flipH or flipV required"));
        const bool flipH = args.contains(QStringLiteral("flipH")) ? jsonBool(args.value(QStringLiteral("flipH")))
                                                                  : m_controller->clipAt(ref.track, ref.clip).flipH;
        const bool flipV = args.contains(QStringLiteral("flipV")) ? jsonBool(args.value(QStringLiteral("flipV")))
                                                                  : m_controller->clipAt(ref.track, ref.clip).flipV;
        m_controller->setClipFlip(ref.track, ref.clip, flipH, flipV);
        return ok(clipFeedback(ref, {{QStringLiteral("flipH"), flipH}, {QStringLiteral("flipV"), flipV}}));
    }

    if (tool == QLatin1String("get_clip_crop") || tool == QLatin1String("set_clip_crop")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QByteArray name = tool.toUtf8();
        if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("video"), QStringLiteral("image")}, name.constData());
            !wrong.isEmpty())
            return wrong;
        QJsonObject crop = m_controller->mcp()->clipCrop(ref.track, ref.clip);
        if (tool == QLatin1String("get_clip_crop"))
            return ok(clipFeedback(ref, {{QStringLiteral("crop"), crop}}));

        double x = 0, y = 0, w = 1, h = 1, angle = 0;
        QString warning;
        if (!jsonBool(args.value(QStringLiteral("reset")))) {
            const QJsonValue turn = args.value(QStringLiteral("angle"));
            if (!turn.isUndefined() && !turn.isNull() && !turn.isDouble())
                return err("bad_args", QStringLiteral("angle must be a number"));
            angle = turn.isDouble() ? turn.toDouble() : qQNaN();
            const QString units = args.value(QStringLiteral("units")).toString(QStringLiteral("normalized"));
            double sx = 1, sy = 1;
            if (units == QLatin1String("pixels")) {
                sx = crop.value(QStringLiteral("sourceWidth")).toDouble();
                sy = crop.value(QStringLiteral("sourceHeight")).toDouble();
                if (sx <= 0 || sy <= 0)
                    return err("unsupported", QStringLiteral("source size of %1 is unknown; use units normalized").arg(ref.id));
            } else if (units != QLatin1String("normalized")) {
                return err("bad_args", QStringLiteral("units must be normalized or pixels"));
            }
            const auto field = [&](const char *key, double current, double scale) {
                const QJsonValue v = args.value(QLatin1String(key));
                return v.isUndefined() || v.isNull() ? current : jsonNumber(v, current * scale) / scale;
            };
            x = field("x", crop.value(QStringLiteral("x")).toDouble(), sx);
            y = field("y", crop.value(QStringLiteral("y")).toDouble(), sy);
            w = field("w", crop.value(QStringLiteral("w")).toDouble(), sx);
            h = field("h", crop.value(QStringLiteral("h")).toDouble(), sy);
            if (!(w > 0) || !(h > 0))
                return err("bad_args", QStringLiteral("w and h must be > 0"));

            // Keep the window inside the turned picture. Default: on when only the angle is given
            // (an explicit window is the caller's choice); `fit` overrides either way.
            const auto given = [&](const char *key) {
                const QJsonValue v = args.value(QLatin1String(key));
                return !v.isUndefined() && !v.isNull();
            };
            const bool boxGiven = given("x") || given("y") || given("w") || given("h");
            const bool fit = given("fit")
                                 ? jsonBool(args.value(QStringLiteral("fit")))
                                 : (!boxGiven && !std::isnan(angle));
            const double finalAngle = std::isnan(angle) ? crop.value(QStringLiteral("angle")).toDouble() : angle;
            if (fit && drift::normalizedSourceAngle(finalAngle) != 0.0) {
                const double sw = crop.value(QStringLiteral("sourceWidth")).toDouble();
                const double sh = crop.value(QStringLiteral("sourceHeight")).toDouble();
                if (sw > 0 && sh > 0) {
                    const QRectF fitted = drift::fitCropInsideRotation(
                        drift::normalizedSourceFrame(x, y, w, h), drift::normalizedSourceAngle(finalAngle), sw, sh);
                    x = fitted.x();
                    y = fitted.y();
                    w = fitted.width();
                    h = fitted.height();
                } else {
                    warning = QStringLiteral("source size unknown; box not fitted");
                }
            }
        }
        if (!m_controller->setClipSourceFrame(ref.id, x, y, w, h, angle))
            return err("failed", QStringLiteral("could not crop %1").arg(ref.id));
        QJsonObject extra{{QStringLiteral("crop"), m_controller->mcp()->clipCrop(ref.track, ref.clip)}};
        if (!warning.isEmpty())
            extra.insert(QStringLiteral("warning"), warning);
        return ok(clipFeedback(ref, extra));
    }

    if (tool == QLatin1String("set_blend_mode")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString mode = args.value(QStringLiteral("mode")).toString().trimmed();
        if (mode.isEmpty())
            return err("bad_args", QStringLiteral("mode required"));
        m_controller->setClipBlendMode(ref.track, ref.clip, mode);
        return ok(clipFeedback(ref, {{QStringLiteral("mode"), mode}}));
    }

    if (tool == QLatin1String("set_mask")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        // The keys sent define the mask; omitted ones take their defaults. lockAspect is the user's
        // editing preference, not part of the look, so an omitted one keeps the clip's current
        // value: an agent that builds a mask from scratch must not clear it (jmn8718/Drift#78).
        QJsonObject patch = args.value(QStringLiteral("mask")).toObject();
        drift::MaskView mask;
        if (!patch.contains(QStringLiteral("lockAspect")))
            mask.lockAspect = m_controller->clipMaskView(ref.track, ref.clip).lockAspect;
        if (patch.contains(QStringLiteral("points"))) {
            mask.points = drift::MaskVertexView::fromShapes(
                drift::appdetail::maskVerticesFromVariant(patch.value(QStringLiteral("points")).toArray().toVariantList()));
            patch.remove(QStringLiteral("points"));
        }
        patch.remove(QStringLiteral("keyframes"));
        drift::mcp::gadgetPatchFromJson(&drift::MaskView::staticMetaObject, &mask, patch);
        m_controller->setClipMask(ref.track, ref.clip, mask);
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("use_as_mask")) {
        const drift::Project *project = m_controller->project();
        if (!project->activeSequenceId().isEmpty())
            return err("bad_args", QStringLiteral("use_as_mask works on the main timeline only; call open_composite({main:true}) first"));
        QList<ClipRefView> refs;
        QStringList seen;
        for (const QJsonValue &v : args.value(QStringLiteral("clips")).toArray()) {
            const QString id = v.toString().trimmed();
            if (id.isEmpty() || seen.contains(id))
                continue;
            const QPair<int, int> at = m_controller->mcp()->locateClip(id);
            if (at.first < 0)
                return err("not_found", QStringLiteral("Unknown clip %1").arg(id));
            const drift::Clip &clip = project->tracks().at(at.first).clips.at(at.second);
            // The kinds MaskingController's canBecomeSequenceMask takes, less composites (one level of nesting).
            const bool kindOk = clip.sequenceId.isEmpty()
                && (clip.type == drift::ClipType::Video || clip.type == drift::ClipType::Image
                    || clip.type == drift::ClipType::Text || clip.type == drift::ClipType::Shape
                    || clip.type == drift::ClipType::Vector || clip.type == drift::ClipType::Pdf);
            if (!kindOk)
                return err("type_mismatch", QStringLiteral("%1 is a %2 clip; only video, image, text, shape, vector and PDF clips can become a mask")
                                                .arg(id, drift::clipTypeToString(clip.type)));
            seen.append(id);
            refs.append(ClipRefView{at.first, at.second});
        }
        if (refs.isEmpty())
            return err("bad_args", QStringLiteral("clips must name at least one clip"));
        if (!m_controller->masking()->canConvertClipsToSequenceMask(refs))
            return err("bad_args", QStringLiteral("Needs a video track below the lowest of the clips"));
        const QSet<QString> before = maskClipIds(*project);
        m_controller->masking()->convertClipsToSequenceMask(refs);
        // A locked track refuses the edit after the fact and puts the project back, so check what landed.
        for (const drift::Track &track : m_controller->project()->tracks())
            for (const drift::Clip &clip : track.clips)
                if (clip.adjustmentKind == drift::AdjustmentKind::Mask && clip.mask.isSequence()
                    && !before.contains(clip.id) && m_controller->project()->hasSequence(clip.mask.sequenceId)) {
                    QString assetId;
                    for (const drift::MediaAsset &asset : m_controller->project()->assets())
                        if (asset.kind == drift::MediaKind::Composite && asset.sequenceId == clip.mask.sequenceId)
                            assetId = asset.id;
                    return ok({{QStringLiteral("sequence"), clip.mask.sequenceId},
                               {QStringLiteral("asset"), assetId},
                               {QStringLiteral("mask_clip"), clip.id}});
                }
        return err("apply_failed", QStringLiteral("The edit was refused (a locked track, or nothing to convert)"));
    }

    if (tool == QLatin1String("convert_clip_to_mask")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const drift::ClipType type = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).type;
        if (type != drift::ClipType::Video && type != drift::ClipType::Image)
            return err("type_mismatch", QStringLiteral("Only video and image clips convert to a matte; use_as_mask takes titles, shapes and the rest"));
        const QString blocker = m_controller->masking()->convertClipToMaskBlocker(ref.track, ref.clip);
        if (!blocker.isEmpty())
            return err("bad_args", blocker);
        const QSet<QString> before = maskClipIds(*m_controller->project());
        m_controller->masking()->convertClipToMask(ref.track, ref.clip);
        for (const drift::Track &track : m_controller->project()->tracks())
            for (const drift::Clip &clip : track.clips)
                if (clip.adjustmentKind == drift::AdjustmentKind::Mask && clip.mask.shape == drift::MaskShape::Media && !before.contains(clip.id))
                    return ok({{QStringLiteral("mask_clip"), clip.id}});
        return err("apply_failed", QStringLiteral("The edit was refused (a locked track, or nothing to convert)"));
    }

    if (tool == QLatin1String("set_fade")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const ClipView clip = m_controller->clipAt(ref.track, ref.clip);
        const double fadeIn = args.contains(QStringLiteral("in")) ? jsonNumber(args.value(QStringLiteral("in")), 0)
                                                                  : clip.fadeIn;
        const double fadeOut = args.contains(QStringLiteral("out")) ? jsonNumber(args.value(QStringLiteral("out")), 0)
                                                                    : clip.fadeOut;
        m_controller->setClipFade(ref.track, ref.clip, fadeIn, fadeOut);
        return ok(clipFeedback(ref, {{QStringLiteral("in"), fadeIn}, {QStringLiteral("out"), fadeOut}}));
    }

    if (tool == QLatin1String("set_fade_curve")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString edge = args.value(QStringLiteral("edge")).toString(QStringLiteral("both"));
        if (edge != QLatin1String("in") && edge != QLatin1String("out") && edge != QLatin1String("both"))
            return err("bad_args", QStringLiteral("edge must be in, out or both"));
        if (args.contains(QStringLiteral("points"))) {
            const QJsonArray pointArray = args.value(QStringLiteral("points")).toArray();
            if (pointArray.size() < 2)
                return err("bad_args", QStringLiteral("points needs at least two entries"));
            if (m_controller->curves()->fadeActive())
                m_controller->curves()->endFade();
            for (const QString &one : edge == QLatin1String("both") ? QStringList{QStringLiteral("in"), QStringLiteral("out")}
                                                                   : QStringList{edge}) {
                m_controller->curves()->beginFade(ref.track, ref.clip, one);
                if (!m_controller->curves()->fadeActive())
                    return err("bad_args", QStringLiteral("Clip cannot use a custom fade curve"));
                m_controller->curves()->setFadePoints(fadeCurvePointsFromJson(pointArray));
                m_controller->curves()->applyFade();
                m_controller->curves()->endFade();
            }
            return ok(clipFeedback(ref));
        }
        const QString curve = args.value(QStringLiteral("curve")).toString().trimmed();
        if (curve.isEmpty())
            return err("bad_args", QStringLiteral("curve or points required"));
        m_controller->setClipFadeCurve(ref.track, ref.clip, edge, curve);
        return ok(clipFeedback(ref, {{QStringLiteral("curve"), curve}}));
    }

    if (tool == QLatin1String("set_clip_speed")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!args.contains(QStringLiteral("speed")))
            return err("bad_args", QStringLiteral("speed required"));
        const double speed = jsonNumber(args.value(QStringLiteral("speed")), 1.0);
        if (!m_controller->setClipSpeed(ref.track, ref.clip, speed))
            return err("bad_args", QStringLiteral("Speed applies to video, audio and composite clips"));
        return ok(clipFeedback(ref, {{QStringLiteral("speed"), speed}}));
    }

    if (tool == QLatin1String("set_clip_preserve_pitch")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!args.contains(QStringLiteral("preservePitch")))
            return err("bad_args", QStringLiteral("preservePitch required"));
        const bool preservePitch = jsonBool(args.value(QStringLiteral("preservePitch")));
        if (!m_controller->setClipPreservePitch(ref.track, ref.clip, preservePitch))
            return err("bad_args", QStringLiteral("Preserve pitch applies to video and audio clips"));
        return ok(clipFeedback(ref, {{QStringLiteral("preservePitch"), preservePitch}}));
    }

    if (tool == QLatin1String("set_clip_reverse")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!args.contains(QStringLiteral("reverse")))
            return err("bad_args", QStringLiteral("reverse required"));
        const bool reverse = jsonBool(args.value(QStringLiteral("reverse")));
        m_controller->setClipReverse(ref.track, ref.clip, reverse);
        return ok(clipFeedback(ref, {{QStringLiteral("reverse"), reverse}}));
    }

    if (tool == QLatin1String("set_clip_loop")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!args.contains(QStringLiteral("loop")))
            return err("bad_args", QStringLiteral("loop required"));
        const bool loop = jsonBool(args.value(QStringLiteral("loop")));
        if (!m_controller->setClipLoop(ref.track, ref.clip, loop))
            return err("bad_args", QStringLiteral("Only video and audio clips without a speed curve can loop"));
        const drift::Clip &clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
        return ok(clipFeedback(ref, {{QStringLiteral("loop"), loop},
                                     {QStringLiteral("duration"), drift::usToSeconds(clip.timelineDuration)}}));
    }

    if (tool == QLatin1String("set_clip_enabled")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!args.contains(QStringLiteral("enabled")))
            return err("bad_args", QStringLiteral("enabled required"));
        const bool enabled = jsonBool(args.value(QStringLiteral("enabled")));
        m_controller->setClipEnabled(ref.track, ref.clip, enabled);
        return ok(clipFeedback(ref, {{QStringLiteral("enabled"), enabled}}));
    }

    if (tool == QLatin1String("cancel_reverse_render")) {
        m_controller->cancelReverseRender();
        return ok({{QStringLiteral("cancelled"), true}});
    }

    if (tool == QLatin1String("set_animation")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString which = args.value(QStringLiteral("which")).toString().trimmed();
        if (which != QLatin1String("animIn") && which != QLatin1String("animOut"))
            return err("bad_args", QStringLiteral("which must be animIn or animOut"));
        QVariantMap patch;
        if (args.contains(QStringLiteral("kind")))
            patch.insert(QStringLiteral("kind"), args.value(QStringLiteral("kind")).toString());
        if (args.contains(QStringLiteral("duration")))
            patch.insert(QStringLiteral("duration"), jsonNumber(args.value(QStringLiteral("duration")), 0));
        if (args.contains(QStringLiteral("ease")))
            patch.insert(QStringLiteral("ease"), args.value(QStringLiteral("ease")).toString());
        if (args.contains(QStringLiteral("curve")))
            patch.insert(QStringLiteral("curve"), args.value(QStringLiteral("curve")).toString());
        if (patch.isEmpty())
            return err("bad_args", QStringLiteral("At least one animation field required"));
        if (patch.value(QStringLiteral("kind")).toString() == QLatin1String("fade")) {
            m_controller->applyClipAnimationPreset(ref.track, ref.clip, which, QStringLiteral("fade"));
            if (patch.contains(QStringLiteral("duration"))) {
                const ClipView clip = m_controller->clipAt(ref.track, ref.clip);
                const double seconds = patch.value(QStringLiteral("duration")).toDouble();
                const bool isIn = which == QLatin1String("animIn");
                m_controller->setClipFade(ref.track, ref.clip, isIn ? seconds : clip.fadeIn,
                                          isIn ? clip.fadeOut : seconds);
            }
            if (patch.contains(QStringLiteral("curve")))
                m_controller->setClipFadeCurve(ref.track, ref.clip,
                                               which == QLatin1String("animIn") ? QStringLiteral("in")
                                                                                : QStringLiteral("out"),
                                               patch.value(QStringLiteral("curve")).toString());
            return ok(clipFeedback(ref, {{QStringLiteral("which"), which}}));
        }
        m_controller->setClipAnimation(ref.track, ref.clip, which, patch);
        return ok(clipFeedback(ref, {{QStringLiteral("which"), which}}));
    }

    // The *_text_layer and *_shape_layer spellings are one set of tools: the shading stack is
    // the same on both clip kinds, and the controller dispatches on the clip.
    if (tool == QLatin1String("add_text_layer") || tool == QLatin1String("add_shape_layer")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const int at = args.contains(QStringLiteral("at")) ? int(jsonNumber(args.value(QStringLiteral("at")), -1)) : -1;
        const QString id = m_controller->addStyleLayer(ref.track, ref.clip, args.value(QStringLiteral("kind")).toString(), at);
        if (id.isEmpty())
            return err("bad_args", QStringLiteral("not a text or shape clip"));
        // `id` in the feedback is the clip's; the new layer's goes under its own key.
        return ok(clipFeedback(ref, {{QStringLiteral("layerId"), id}}));
    }

    if (tool == QLatin1String("set_text_layer") || tool == QLatin1String("set_shape_layer")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        QVariantMap layer = args.value(QStringLiteral("layer")).toObject().toVariantMap();
        if (args.contains(QStringLiteral("id")))
            layer.insert(QStringLiteral("id"), args.value(QStringLiteral("id")).toString());
        else if (args.contains(QStringLiteral("index")))
            layer.insert(QStringLiteral("index"), int(jsonNumber(args.value(QStringLiteral("index")), 0)));
        else
            return err("bad_args", QStringLiteral("id or index required"));
        if (const QJsonObject bad = textureAssetError(layer); !bad.isEmpty())
            return bad;
        const QString id = layer.value(QStringLiteral("id")).toString();
        if (!id.isEmpty()) {
            layer.remove(QStringLiteral("id"));
            m_controller->patchStyleLayer(ref.track, ref.clip, id, layer);
        } else if (m_controller->clipAt(ref.track, ref.clip).kind == QLatin1String("shape")) {
            m_controller->setShapeStyle(ref.track, ref.clip, {drift::KeyValueEntry{QStringLiteral("layer"), layer}});
        } else {
            m_controller->patchTextStyle(ref.track, ref.clip, QVariantMap{{QStringLiteral("layer"), layer}});
        }
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("remove_text_layer") || tool == QLatin1String("remove_shape_layer")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!m_controller->removeStyleLayer(ref.track, ref.clip, args.value(QStringLiteral("id")).toString()))
            return err("bad_args", QStringLiteral("no such layer"));
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("move_text_layer") || tool == QLatin1String("move_shape_layer")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        m_controller->moveStyleLayer(ref.track, ref.clip, args.value(QStringLiteral("id")).toString(),
                                     int(jsonNumber(args.value(QStringLiteral("to")), 0)));
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("list_title_templates")) {
        QJsonArray templates;
        for (const drift::TitleTemplateView &tpl : m_controller->titleTemplates()) {
            templates.append(gadgetToJson(tpl));
        }
        return ok({{QStringLiteral("templates"), templates}});
    }

    if (tool == QLatin1String("insert_title_template")) {
        const QVariantMap result = m_controller->insertTitleTemplate(
            argString(args, QStringLiteral("template")),
            args.contains(QStringLiteral("at")) ? jsonNumber(args.value(QStringLiteral("at")), -1.0) : -1.0,
            args.value(QStringLiteral("texts")).toObject().toVariantMap());
        if (result.contains(QStringLiteral("error")))
            return opFailure(result);
        return ok({{QStringLiteral("clips"), QJsonArray::fromStringList(result.value(QStringLiteral("clips")).toStringList())},
                   {QStringLiteral("start"), result.value(QStringLiteral("start")).toDouble()},
                   {QStringLiteral("duration"), result.value(QStringLiteral("duration")).toDouble()},
                   {QStringLiteral("text_clip"), result.value(QStringLiteral("text_clip")).toString()}});
    }

    if (tool == QLatin1String("save_title_template")) {
        QStringList ids;
        for (const QJsonValue &v : args.value(QStringLiteral("clips")).toArray())
            ids.append(v.toString());
        const QVariantMap result = m_controller->saveClipsAsTitleTemplate(
            ids, argString(args, QStringLiteral("name")), argString(args, QStringLiteral("category")));
        if (result.contains(QStringLiteral("error")))
            return opFailure(result);
        return ok(QJsonObject::fromVariantMap(result));
    }

    if (tool == QLatin1String("list_text_looks")) {
        return ok({{QStringLiteral("looks"), paramCatalogJson(m_controller->textLooks())}});
    }

    if (tool == QLatin1String("apply_text_look")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")}, "apply_text_look"); !wrong.isEmpty())
            return wrong;
        const QString look = args.value(QStringLiteral("look")).toString();
        if (!drift::textLookForId(look))
            return err("bad_args", QStringLiteral("unknown look '%1'").arg(look));
        const QVariantMap params = args.value(QStringLiteral("params")).toObject().toVariantMap();
        const QString currentLook = m_controller->clipAt(ref.track, ref.clip).textStyle.lookId;
        // Re-applying the look the clip already wears adjusts it: the params merge over the
        // current ones like the inspector's sliders, instead of resetting every other param.
        if (!params.isEmpty() && currentLook == look) {
            for (auto it = params.constBegin(); it != params.constEnd(); ++it)
                m_controller->setTextLookParam(ref.track, ref.clip, it.key(), it.value());
        } else {
            QList<drift::KeyValueEntry> entries;
            for (auto it = params.constBegin(); it != params.constEnd(); ++it)
                entries.append({it.key(), it.value()});
            m_controller->applyTextLook(ref.track, ref.clip, look, entries);
        }
        return ok(clipFeedback(ref, {{QStringLiteral("look"), look}}));
    }

    if (tool == QLatin1String("list_text_animations")) {
        const QString q = args.value(QStringLiteral("q")).toString().trimmed().toLower();
        QJsonArray presets;
        for (const drift::TextAnimationPresetView &preset : m_controller->textAnimationPresets(args.value(QStringLiteral("which")).toString())) {
            if (!q.isEmpty() && !preset.id.contains(q) && !preset.label.toLower().contains(q))
                continue;
            QVariantMap m = gadgetToVariant(preset).toMap();
            m.insert(QStringLiteral("slots"), m.take(QStringLiteral("slotNames")));
            m.insert(QStringLiteral("params"), paramSpecsJson(preset.params));
            QVariantMap flags;
            for (const drift::KeyValueEntry &flag : preset.flags)
                flags.insert(flag.key, flag.value);
            m.insert(QStringLiteral("flags"), flags);
            for (const char *key : {"durationLocked", "unitLocked", "orderLocked", "easeLocked"})
                m.remove(QLatin1String(key));
            presets.append(QJsonObject::fromVariantMap(m));
        }
        return ok({{QStringLiteral("presets"), presets}, {QStringLiteral("n"), presets.size()}});
    }

    if (tool == QLatin1String("set_text_animation")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")}, "set_text_animation"); !wrong.isEmpty())
            return wrong;
        const QString which = args.value(QStringLiteral("which")).toString().trimmed();
        if (which != QLatin1String("in") && which != QLatin1String("out") && which != QLatin1String("loop"))
            return err("bad_args", QStringLiteral("which must be in, out or loop"));
        QVariantMap patch = args.toVariantMap();
        patch.remove(QStringLiteral("which"));
        patch.remove(QStringLiteral("clip"));
        patch.remove(QStringLiteral("track"));
        patch.remove(QStringLiteral("index"));
        if (patch.contains(QStringLiteral("preset"))) {
            const QString preset = patch.value(QStringLiteral("preset")).toString();
            if (drift::isShaderTextAnimationId(preset)) {
                const AnimationPresetEntry *pkg = animationDefForId(drift::shaderTextAnimationPackageId(preset));
                if (!pkg || !pkg->gpu.valid)
                    return err("bad_args", QStringLiteral("unknown animation package '%1'; see list_text_animations").arg(preset));
                if (!pkg->directions.contains(which))
                    return err("bad_args", QStringLiteral("'%1' does not support the %2 slot; see list_text_animations").arg(preset, which));
            } else if (!preset.isEmpty() && preset != QLatin1String("none")
                       && !drift::TextAnimationPresetCatalog::instance().presetForId(preset))
                return err("bad_args", QStringLiteral("unknown preset '%1'; see list_text_animations").arg(preset));
        }
        m_controller->patchTextAnimationSlot(ref.track, ref.clip, which, patch);
        return ok(clipFeedback(ref, {{QStringLiteral("which"), which}}));
    }

    if (tool == QLatin1String("clear_text_animation")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")}, "clear_text_animation"); !wrong.isEmpty())
            return wrong;
        m_controller->clearTextAnimationSlot(ref.track, ref.clip, args.value(QStringLiteral("which")).toString());
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("import_text_animation")) {
        const QString path = args.value(QStringLiteral("path")).toString();
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path required"));
        const drift::TextAnimationImportView result =
            m_controller->importTextAnimationPreset(QUrl::fromLocalFile(path), args.value(QStringLiteral("which")).toString());
        if (!result.ok)
            return err("bad_args", result.error);
        return ok({{QStringLiteral("id"), result.id}, {QStringLiteral("unsupported"), QJsonArray::fromStringList(result.unsupported)}});
    }

    if (tool == QLatin1String("apply_text_style_to_all")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")}, "apply_text_style_to_all"); !wrong.isEmpty())
            return wrong;
        const int changed = m_controller->applyTextStyleToCaptions(ref.track, ref.clip,
                                                                   args.value(QStringLiteral("scope")).toString(QStringLiteral("track")));
        return ok(clipFeedback(ref, {{QStringLiteral("changed"), changed}}));
    }

    if (tool == QLatin1String("set_shape_style")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("shape")}, "set_shape_style"); !wrong.isEmpty())
            return wrong;
        const QVariantMap style = args.value(QStringLiteral("style")).toObject().toVariantMap();
        if (style.contains(QStringLiteral("kind"))) {
            const QString kind = style.value(QStringLiteral("kind")).toString();
            if (!drift::shapeCatalogEntry(kind) && drift::shapeKindToString(drift::shapeKindFromString(kind)) != kind)
                return unknownShapeId(kind);
        }
        if (style.contains(QStringLiteral("path"))) {
            QVector<drift::ShapeContour> contours;
            if (const auto parsed = drift::contoursFromSvgPath(style.value(QStringLiteral("path")).toString(), &contours, nullptr); !parsed)
                return err("bad_args", QStringLiteral("path: %1").arg(parsed.error()));
        }
        m_controller->setShapeStyle(ref.track, ref.clip, entriesFromMap(style));
        return ok(clipFeedback(ref));
    }

    // --- motion (Lottie / SVG vector clips) ---
    if (tool == QLatin1String("add_lottie") || tool == QLatin1String("add_svg")) {
        const bool svg = tool == QLatin1String("add_svg");
        const QString source = argString(args, svg ? QStringLiteral("svg") : QStringLiteral("json"));
        if (source.isEmpty())
            return err("bad_args", svg ? QStringLiteral("svg required") : QStringLiteral("json required"));
        if (!m_controller->vectorSupportAvailable())
            return err("unsupported", QStringLiteral("this build has no vector renderer"));
        const double at = args.contains(QStringLiteral("at"))
                              ? jsonNumber(args.value(QStringLiteral("at")), m_controller->playheadSeconds())
                              : m_controller->playheadSeconds();
        QVariantMap opts;
        opts.insert(QStringLiteral("kind"), svg ? QStringLiteral("svg") : QStringLiteral("lottie"));
        for (const char *key : {"duration", "fit", "loop", "offset", "name", "slots"}) {
            if (args.contains(QLatin1String(key)))
                opts.insert(QString::fromUtf8(key), args.value(QLatin1String(key)).toVariant());
        }
        const drift::VectorClipResult reply = m_controller->addVectorClip(
            source, jsonInt(args.value(QStringLiteral("track"))), at, entriesFromMap(opts));
        if (!reply.report.ok)
            return err("bad_args", reply.report.error);
        QJsonObject out = QJsonObject::fromVariantMap(drift::appdetail::vectorClipResultToVariant(reply));
        out.insert(QStringLiteral("n"), 1);
        return out;
    }

    if (tool == QLatin1String("inspect_lottie")) {
        if (args.contains(QStringLiteral("clip")) || args.contains(QStringLiteral("track"))
            || args.contains(QStringLiteral("index"))) {
            const ClipRef ref = resolveClip(args);
            if (!ref.valid())
                return clipRefError(args);
            const drift::VectorInspectView report = m_controller->inspectVectorClip(ref.track, ref.clip);
            if (!report.ok)
                return err("bad_args", report.error);
            return QJsonObject::fromVariantMap(drift::appdetail::vectorInspectViewToVariant(report));
        }
        QString source = argString(args, QStringLiteral("json"));
        QString kind = QStringLiteral("lottie");
        if (source.isEmpty()) {
            source = argString(args, QStringLiteral("svg"));
            kind = QStringLiteral("svg");
        }
        if (source.isEmpty()) {
            source = argString(args, QStringLiteral("path"));
            kind.clear();
        }
        if (source.isEmpty())
            return err("bad_args", QStringLiteral("json, svg, path or clip required"));
        const drift::VectorInspectView report = m_controller->inspectVector(source, kind);
        if (!report.ok)
            return err("bad_args", report.error);
        return QJsonObject::fromVariantMap(drift::appdetail::vectorInspectViewToVariant(report));
    }

    if (tool == QLatin1String("set_lottie_source")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        QString source = argString(args, QStringLiteral("json"));
        QString kind = QStringLiteral("lottie");
        if (source.isEmpty()) {
            source = argString(args, QStringLiteral("svg"));
            kind = QStringLiteral("svg");
        }
        if (source.isEmpty()) {
            source = argString(args, QStringLiteral("path"));
            kind.clear();
        }
        if (source.isEmpty())
            return err("bad_args", QStringLiteral("json, svg or path required"));
        const drift::VectorClipResult reply = m_controller->setVectorSource(
            ref.track, ref.clip, source, {drift::KeyValueEntry{QStringLiteral("kind"), kind}});
        if (!reply.report.ok)
            return err("bad_args", reply.report.error);
        QJsonObject out = QJsonObject::fromVariantMap(drift::appdetail::vectorClipResultToVariant(reply));
        out.insert(QStringLiteral("track"), ref.track);
        out.insert(QStringLiteral("index"), ref.clip);
        return out;
    }

    if (tool == QLatin1String("set_lottie_options")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        QVariantMap opts;
        for (const char *key : {"fit", "loop", "offset", "name"}) {
            if (args.contains(QLatin1String(key)))
                opts.insert(QString::fromUtf8(key), args.value(QLatin1String(key)).toVariant());
        }
        const QString error = m_controller->setVectorOptions(ref.track, ref.clip, entriesFromMap(opts));
        if (!error.isEmpty())
            return err("bad_args", error);
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("set_lottie_slot")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString name = argString(args, QStringLiteral("name"));
        if (name.isEmpty())
            return err("bad_args", QStringLiteral("name required"));
        const QJsonValue value = args.value(QStringLiteral("value"));
        const QString error = m_controller->setVectorSlot(
            ref.track, ref.clip, name, value.isUndefined() || value.isNull() ? QVariant() : value.toVariant());
        if (!error.isEmpty())
            return err("bad_args", error);
        return ok(clipFeedback(ref, {{QStringLiteral("name"), name},
                                     {QStringLiteral("cleared"), value.isUndefined() || value.isNull()}}));
    }

    if (tool == QLatin1String("list_lottie_slots")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (m_controller->clipAt(ref.track, ref.clip).kind != QLatin1String("vector"))
            return err("bad_args", QStringLiteral("not a vector clip"));
        const QList<drift::VectorSlotView> rows = m_controller->vectorSlots(ref.track, ref.clip);
        QJsonArray slotRows;
        for (const drift::VectorSlotView &row : rows)
            slotRows.append(QJsonObject::fromVariantMap(drift::appdetail::vectorSlotViewToVariant(row)));
        return ok({{QStringLiteral("slots"), slotRows}, {QStringLiteral("n"), rows.size()}});
    }

    if (tool == QLatin1String("get_lottie_source")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const ClipView clip = m_controller->clipAt(ref.track, ref.clip);
        if (clip.kind != QLatin1String("vector"))
            return err("bad_args", QStringLiteral("not a vector clip"));
        return ok({{QStringLiteral("kind"), clip.vector.kind},
                   {QStringLiteral("inline"), clip.vector.isInline},
                   {QStringLiteral("path"), clip.vector.path},
                   {QStringLiteral("hash"), clip.vector.hash},
                   {QStringLiteral("source"), m_controller->vectorSourceText(ref.track, ref.clip)}});
    }

    // --- model3d (glTF binary clips) ---
    if (tool == QLatin1String("add_model3d")) {
        const QString path = argString(args, QStringLiteral("path"));
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path required"));
        const double at = args.contains(QStringLiteral("at"))
                              ? jsonNumber(args.value(QStringLiteral("at")), m_controller->playheadSeconds())
                              : m_controller->playheadSeconds();
        QVariantMap opts;
        for (const char *key : {"duration", "animation", "loop", "offset", "name", "scale", "depth", "rotX",
                                "rotY", "rotZ", "ambient", "modelScale", "modelScaleZ"}) {
            if (args.contains(QLatin1String(key)))
                opts.insert(QString::fromUtf8(key), args.value(QLatin1String(key)).toVariant());
        }
        insertModel3dLights(args, &opts);
        const drift::Model3dClipResult reply = m_controller->addModel3dClip(
            path, jsonInt(args.value(QStringLiteral("track"))), at, entriesFromMap(opts));
        if (!reply.report.ok)
            return err("bad_args", reply.report.error);
        QJsonObject out = QJsonObject::fromVariantMap(drift::appdetail::model3dClipResultToVariant(reply));
        out.insert(QStringLiteral("n"), 1);
        return out;
    }

    if (tool == QLatin1String("inspect_model3d")) {
        if (args.contains(QStringLiteral("clip")) || args.contains(QStringLiteral("track"))
            || args.contains(QStringLiteral("index"))) {
            const ClipRef ref = resolveClip(args);
            if (!ref.valid())
                return clipRefError(args);
            const drift::Model3dClipResult report = m_controller->inspectModel3dClip(ref.track, ref.clip);
            if (!report.report.ok)
                return err("bad_args", report.report.error);
            return QJsonObject::fromVariantMap(drift::appdetail::model3dClipResultToVariant(report));
        }
        const QString path = argString(args, QStringLiteral("path"));
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path or clip required"));
        const drift::Model3dInspectView report = m_controller->inspectModel3d(path);
        if (!report.ok)
            return err("bad_args", report.error);
        return QJsonObject::fromVariantMap(drift::appdetail::model3dInspectViewToVariant(report));
    }

    if (tool == QLatin1String("set_model3d_source")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString path = argString(args, QStringLiteral("path"));
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path required"));
        const drift::Model3dClipResult reply = m_controller->setModel3dSource(ref.track, ref.clip, path);
        if (!reply.report.ok)
            return err("bad_args", reply.report.error);
        QJsonObject out = QJsonObject::fromVariantMap(drift::appdetail::model3dClipResultToVariant(reply));
        out.insert(QStringLiteral("track"), ref.track);
        out.insert(QStringLiteral("index"), ref.clip);
        return out;
    }

    if (tool == QLatin1String("set_model3d_options")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        QVariantMap opts;
        for (const char *key : {"animation", "loop", "offset", "name", "scale", "depth", "rotX", "rotY", "rotZ",
                                "ambient", "modelScale", "modelScaleZ"}) {
            if (args.contains(QLatin1String(key)))
                opts.insert(QString::fromUtf8(key), args.value(QLatin1String(key)).toVariant());
        }
        insertModel3dLights(args, &opts);
        const QString error = m_controller->setModel3dOptions(ref.track, ref.clip, entriesFromMap(opts));
        if (!error.isEmpty())
            return err("bad_args", error);
        return ok(clipFeedback(ref));
    }

    // --- pdf ---
    if (tool == QLatin1String("inspect_pdf")) {
        if (args.contains(QStringLiteral("clip")) || args.contains(QStringLiteral("track"))
            || args.contains(QStringLiteral("index"))) {
            const ClipRef ref = resolveClip(args);
            if (!ref.valid())
                return clipRefError(args);
            const drift::PdfClipInspectView report = m_controller->inspectPdfClip(ref.track, ref.clip);
            if (!report.ok)
                return err("bad_args", report.error);
            QJsonObject out = QJsonObject::fromVariantMap(drift::appdetail::pdfSourceViewToVariant(report.pdf));
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("addonId"), report.addonId);
            return out;
        }
        const QString path = argString(args, QStringLiteral("path"));
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path or clip required"));
        const drift::PdfInspectView report = m_controller->inspectPdf(path);
        if (!report.ok)
            return err("bad_args", report.error);
        QJsonObject out = drift::mcp::gadgetToJson(report);
        out.remove(QStringLiteral("error"));
        return out;
    }

    if (tool == QLatin1String("set_pdf_options")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        QList<drift::KeyValueEntry> entries;
        for (const char *key : {"firstPage", "lastPage", "layout", "gridColumns", "gap"}) {
            if (args.contains(QLatin1String(key)))
                entries.append(drift::KeyValueEntry{QString::fromUtf8(key), args.value(QLatin1String(key)).toVariant()});
        }
        const QString error = m_controller->setPdfOptions(ref.track, ref.clip, entries);
        if (!error.isEmpty())
            return err("bad_args", error);
        return ok(clipFeedback(ref));
    }

    // --- shapes ---
    if (tool == QLatin1String("list_shapes"))
        return filterCatalog(gadgetRows(m_controller->builtinShapes()), argString(args, QStringLiteral("q")), 0, "shapes", compactShapeItem);

    if (tool == QLatin1String("list_stickers"))
        return filterCatalog(gadgetRows(m_controller->builtinStickers()), argString(args, QStringLiteral("q")), 0, "stickers");

    if (tool == QLatin1String("list_emoji")) {
        const QString q = argString(args, QStringLiteral("q"));
        const QString group = argString(args, QStringLiteral("group"));
        if (q.isEmpty() && group.isEmpty())
            return err("bad_args", QStringLiteral("q or group required; groups: %1")
                                       .arg(m_controller->emojiGroups().join(QStringLiteral(", "))));
        QList<drift::EmojiView> pool;
        for (const drift::EmojiView &emoji : m_controller->emojiCatalog()) {
            if (group.isEmpty() || emoji.group.compare(group, Qt::CaseInsensitive) == 0)
                pool.append(emoji);
        }
        QJsonObject out = filterCatalog(gadgetRows(pool), q, qBound(1, jsonInt(args.value(QStringLiteral("limit")), 50), 2000),
                                        "emoji", compactEmojiItem);
        out.insert(QStringLiteral("groups"), QJsonArray::fromStringList(m_controller->emojiGroups()));
        return out;
    }

    if (tool == QLatin1String("list_text_presets")) {
        // Flatten the searchable facts so q can match the font or an animation id too.
        QVariantList rows;
        for (const drift::TextPresetView &preset : m_controller->textPresets()) {
            QVariantMap row = gadgetToVariant(preset).toMap();
            row.insert(QStringLiteral("font"), preset.style.fontFamily);
            row.insert(QStringLiteral("accentRule"), preset.style.accent.rule);
            rows.append(row);
        }
        return filterCatalog(rows, argString(args, QStringLiteral("q")), 0, "presets", compactTextPresetItem);
    }

    if (tool == QLatin1String("list_gradient_presets")) {
        const QString q = argString(args, QStringLiteral("q"));
        QJsonArray presets;
        for (const drift::TextGradientPresetView &preset : m_controller->textGradientPresets()) {
            if (!q.isEmpty() && !preset.id.contains(q, Qt::CaseInsensitive)
                && !preset.label.contains(q, Qt::CaseInsensitive))
                continue;
            presets.append(gadgetToJson(preset));
        }
        return ok({{QStringLiteral("presets"), presets}, {QStringLiteral("n"), presets.size()}});
    }

    if (tool == QLatin1String("list_text_effects")) {
        const QJsonArray effects = paramCatalogJson(m_controller->textPaintEffects());
        return ok({{QStringLiteral("effects"), effects}, {QStringLiteral("n"), effects.size()}});
    }

    if (tool == QLatin1String("duplicate_text_layer") || tool == QLatin1String("duplicate_shape_layer")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString id = m_controller->duplicateStyleLayer(ref.track, ref.clip, args.value(QStringLiteral("id")).toString());
        if (id.isEmpty())
            return err("bad_args", QStringLiteral("no such layer, or not a text or shape clip"));
        return ok(clipFeedback(ref, {{QStringLiteral("layerId"), id}}));
    }

    if (tool == QLatin1String("rename_user_text_preset") || tool == QLatin1String("delete_user_text_preset")
        || tool == QLatin1String("export_user_text_preset")) {
        const QString preset = argString(args, QStringLiteral("preset"));
        if (!drift::isUserTextPresetId(preset) || !drift::textPresetForId(preset))
            return err("not_found", QStringLiteral("No user text preset \"%1\"; see list_user_text_presets").arg(preset));
        if (tool == QLatin1String("rename_user_text_preset")) {
            const QString label = argString(args, QStringLiteral("label"));
            if (label.isEmpty())
                return err("bad_args", QStringLiteral("label required"));
            if (!m_controller->renameUserTextPreset(preset, label))
                return err("bad_args", QStringLiteral("Could not rename the preset"));
            return ok({{QStringLiteral("id"), preset}, {QStringLiteral("label"), label}});
        }
        if (tool == QLatin1String("delete_user_text_preset")) {
            if (!m_controller->deleteUserTextPreset(preset))
                return err("bad_args", QStringLiteral("Could not delete the preset"));
            return ok({{QStringLiteral("id"), preset}, {QStringLiteral("deleted"), true}});
        }
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty() || !QDir::isAbsolutePath(path))
            return err("bad_args", QStringLiteral("path must be absolute"));
        if (!m_controller->exportUserTextPreset(preset, QUrl::fromLocalFile(path)))
            return err("bad_args", QStringLiteral("Could not write %1").arg(path));
        return ok({{QStringLiteral("id"), preset}, {QStringLiteral("path"), path}});
    }

    if (tool == QLatin1String("import_user_text_preset")) {
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty() || !QDir::isAbsolutePath(path))
            return err("bad_args", QStringLiteral("path must be absolute"));
        if (!QFileInfo::exists(path))
            return err("not_found", QStringLiteral("%1 does not exist").arg(path));
        QSet<QString> before;
        for (const drift::TextPresetView &preset : m_controller->userTextPresets())
            before.insert(preset.id);
        if (!m_controller->importUserTextPreset(QUrl::fromLocalFile(path)))
            return err("bad_args", QStringLiteral("%1 is not a text preset file").arg(path));
        for (const drift::TextPresetView &preset : m_controller->userTextPresets()) {
            if (!before.contains(preset.id))
                return ok({{QStringLiteral("id"), preset.id}, {QStringLiteral("label"), preset.label}});
        }
        return ok({{QStringLiteral("replaced"), true}});
    }

    if (tool == QLatin1String("rename_text_animation_preset") || tool == QLatin1String("delete_text_animation_preset")
        || tool == QLatin1String("export_text_animation_preset")) {
        const QString preset = argString(args, QStringLiteral("preset"));
        const std::optional<drift::TextAnimationPreset> found = drift::TextAnimationPresetCatalog::instance().presetForId(preset);
        if (!found || !preset.startsWith(QLatin1String("user:")))
            return err("not_found", QStringLiteral("No user animation preset \"%1\"; user: ids come from import_text_animation").arg(preset));
        if (tool == QLatin1String("rename_text_animation_preset")) {
            const QString label = argString(args, QStringLiteral("label"));
            if (label.isEmpty())
                return err("bad_args", QStringLiteral("label required"));
            if (!m_controller->renameUserTextAnimationPreset(preset, label))
                return err("bad_args", QStringLiteral("Could not rename the preset"));
            return ok({{QStringLiteral("id"), preset}, {QStringLiteral("label"), label}});
        }
        if (tool == QLatin1String("delete_text_animation_preset")) {
            if (!m_controller->deleteUserTextAnimationPreset(preset))
                return err("bad_args", QStringLiteral("Could not delete the preset"));
            return ok({{QStringLiteral("id"), preset}, {QStringLiteral("deleted"), true}});
        }
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty() || !QDir::isAbsolutePath(path))
            return err("bad_args", QStringLiteral("path must be absolute"));
        if (!m_controller->exportUserTextAnimationPreset(preset, QUrl::fromLocalFile(path)))
            return err("bad_args", QStringLiteral("Could not write %1").arg(path));
        return ok({{QStringLiteral("id"), preset}, {QStringLiteral("path"), path}});
    }

    if (tool == QLatin1String("set_asset_rotation")) {
        const int index = resolveAsset(args.value(QStringLiteral("asset")));
        if (index < 0)
            return err("not_found", QStringLiteral("No such asset"));
        const int degrees = jsonInt(args.value(QStringLiteral("degrees")), 0);
        const bool changed = m_controller->setAssetRotation(index, degrees);
        const drift::AssetView asset = m_controller->assetLibrary()->assetAt(index);
        return ok({{QStringLiteral("asset"), asset.id},
                   {QStringLiteral("index"), index}, {QStringLiteral("degrees"), degrees},
                   {QStringLiteral("changed"), changed}});
    }

    if (tool == QLatin1String("set_clip_orientation")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("video")}, "set_clip_orientation"); !wrong.isEmpty())
            return wrong;
        m_controller->setClipOrientation(ref.track, ref.clip, jsonInt(args.value(QStringLiteral("degrees")), 0));
        const ClipView clip = m_controller->clipAt(ref.track, ref.clip);
        return ok(clipFeedback(ref, {{QStringLiteral("orientation"), clip.orientation},
                                     {QStringLiteral("rotationCorrection"), clip.rotationCorrection}}));
    }

    if (tool == QLatin1String("list_fonts")) {
        QVariantList families;
        for (const drift::FontFamilyView &family : m_controller->fontCatalog())
            families.append(gadgetToVariant(family));
        return filterCatalog(families, argString(args, QStringLiteral("q")),
                             qBound(1, jsonInt(args.value(QStringLiteral("limit")), 100), 2000), "fonts", compactFontItem);
    }

    if (tool == QLatin1String("add_shape")) {
        const QString shapeId = argString(args, QStringLiteral("shape"));
        if (shapeId.isEmpty())
            return err("bad_args", QStringLiteral("shape required"));
        const bool known = drift::UserShapeStore::isUserId(shapeId)
                               ? drift::UserShapeStore::instance().find(shapeId).has_value()
                               : drift::shapeCatalogEntry(shapeId) != nullptr;
        if (!known)
            return unknownShapeId(shapeId);
        const double at = args.contains(QStringLiteral("at"))
                              ? jsonNumber(args.value(QStringLiteral("at")), m_controller->playheadSeconds())
                              : m_controller->playheadSeconds();
        const QSet<QString> before = clipIdSet(m_controller);
        if (args.contains(QStringLiteral("track")))
            m_controller->addShapeClipAt(shapeId, jsonInt(args.value(QStringLiteral("track"))), at);
        else
            m_controller->addShapeClip(shapeId, at);
        return replyMintedClips(m_controller, before);
    }

    if (tool == QLatin1String("add_sticker")) {
        const QString stickerId = argString(args, QStringLiteral("sticker"));
        if (stickerId.isEmpty())
            return err("bad_args", QStringLiteral("sticker required"));
        const double at = args.contains(QStringLiteral("at"))
                              ? jsonNumber(args.value(QStringLiteral("at")), m_controller->playheadSeconds())
                              : m_controller->playheadSeconds();
        const QSet<QString> before = clipIdSet(m_controller);
        m_controller->addStickerClip(stickerId, at, jsonInt(args.value(QStringLiteral("track")), -1));
        return replyMintedClips(m_controller, before);
    }

    if (tool == QLatin1String("add_emoji")) {
        const QString emoji = argString(args, QStringLiteral("emoji"));
        if (emoji.isEmpty())
            return err("bad_args", QStringLiteral("emoji required"));
        const QString name = argString(args, QStringLiteral("name"));
        const double at = args.contains(QStringLiteral("at"))
                              ? jsonNumber(args.value(QStringLiteral("at")), m_controller->playheadSeconds())
                              : m_controller->playheadSeconds();
        const QSet<QString> before = clipIdSet(m_controller);
        m_controller->addEmojiClip(emoji, name, at, jsonInt(args.value(QStringLiteral("track")), -1));
        return replyMintedClips(m_controller, before);
    }

    // --- subtitles ---
    if (tool == QLatin1String("add_subtitle_clip")) {
        const double at = args.contains(QStringLiteral("at"))
                              ? jsonNumber(args.value(QStringLiteral("at")), m_controller->playheadSeconds())
                              : m_controller->playheadSeconds();
        const QSet<QString> before = clipIdSet(m_controller);
        m_controller->addSubtitleClip(at);
        return replyMintedClips(m_controller, before);
    }

    if (tool == QLatin1String("import_subtitle_file")) {
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path required"));
        const double at = args.contains(QStringLiteral("at"))
                              ? jsonNumber(args.value(QStringLiteral("at")), -1.0)
                              : -1.0;
        const QSet<QString> before = clipIdSet(m_controller);
        if (!m_controller->importSubtitleFile(QUrl::fromLocalFile(path), at))
            return err("bad_args", QStringLiteral("Import refused"));
        return replyMintedClips(m_controller, before);
    }

    if (tool == QLatin1String("import_subtitle_into_clip")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path required"));
        if (!m_controller->importSubtitleFileIntoClip(ref.track, ref.clip, QUrl::fromLocalFile(path)))
            return err("bad_args", QStringLiteral("Import refused"));
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("export_subtitle_file")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty())
            return err("bad_args", QStringLiteral("path required"));
        const bool timelineTimes = jsonBool(args.value(QStringLiteral("timeline_times")));
        if (!m_controller->exportSubtitleFile(ref.track, ref.clip, QUrl::fromLocalFile(path), timelineTimes))
            return err("bad_args", QStringLiteral("Export refused"));
        return ok(clipFeedback(ref, {{QStringLiteral("path"), path}}));
    }

    if (tool == QLatin1String("set_subtitle_cues")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QJsonArray cueArray = args.value(QStringLiteral("cues")).toArray();
        if (cueArray.isEmpty())
            return err("bad_args", QStringLiteral("cues required"));
        m_controller->setSubtitleCues(
            ref.track, ref.clip,
            subtitleCuesFromJson(cueArray, m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).subtitleCues));
        return ok(clipFeedback(ref, {{QStringLiteral("n"), cueArray.size()}}));
    }

    if (tool == QLatin1String("upsert_subtitle_cue")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString text = args.value(QStringLiteral("text")).toString();
        if (text.trimmed().isEmpty())
            return err("bad_args", QStringLiteral("text required"));
        const QVariantList words = subtitleWordsFromJson(args.value(QStringLiteral("words")).toArray());
        m_controller->upsertSubtitleCueAtPlayhead(ref.track, ref.clip, text, words);
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("set_subtitle_word") || tool == QLatin1String("split_subtitle_cue")
        || tool == QLatin1String("merge_subtitle_cues")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!args.contains(QStringLiteral("cue")))
            return err("bad_args", QStringLiteral("cue required"));
        const int cue = jsonInt(args.value(QStringLiteral("cue")));
        const int word = jsonInt(args.value(QStringLiteral("word")));
        SubtitleController *subtitles = m_controller->subtitles();
        bool done = false;
        if (tool == QLatin1String("merge_subtitle_cues")) {
            done = subtitles->mergeCueWithNext(ref.track, ref.clip, cue);
        } else if (tool == QLatin1String("split_subtitle_cue")) {
            done = subtitles->splitCueAtWord(ref.track, ref.clip, cue, word);
        } else {
            QVariantMap patch = args.toVariantMap();
            for (const char *key : {"clip", "track", "index", "cue", "word"})
                patch.remove(QLatin1String(key));
            done = subtitles->setWord(ref.track, ref.clip, cue, word, patch);
        }
        if (!done)
            return err("bad_args", QStringLiteral("Cue or word out of range, or the values are not usable"));
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("list_whisper_languages")) {
        // Rows key the language by "code", which compactCatalogItem would drop.
        QJsonArray languages;
        for (const drift::WhisperLanguageView &language : m_controller->whisperLanguages()) {
            QJsonObject o{{QStringLiteral("label"), language.label}};
            if (!language.code.isEmpty())
                o.insert(QStringLiteral("id"), language.code);
            languages.append(o);
        }
        return ok({{QStringLiteral("languages"), languages}});
    }

    if (tool == QLatin1String("generate_subtitles")) {
        const QString language = args.value(QStringLiteral("language")).toString();
        const int maxWords =
            static_cast<int>(jsonNumber(args.value(QStringLiteral("max_words_per_cue")), 0.0));
        const QJsonArray ids = args.value(QStringLiteral("clips")).toArray();
        if (!ids.isEmpty()) {
            QList<QPair<int, int>> pairs;
            for (const QJsonValue &v : ids) {
                const QString id = v.toString().trimmed();
                const QPair<int, int> loc = m_controller->mcp()->locateClip(id);
                if (loc.first < 0)
                    return clipRefError(QJsonObject{{QStringLiteral("clip"), id}});
                pairs.append(loc);
            }
            if (!m_controller->generateSubtitlesForClips(pairs, language, maxWords))
                return err("bad_args", m_controller->lastMessage());
            return ok({{QStringLiteral("started"), true}});
        }
        if (args.contains(QStringLiteral("start")) || args.contains(QStringLiteral("end"))) {
            if (!args.contains(QStringLiteral("track")) || !args.contains(QStringLiteral("start"))
                || !args.contains(QStringLiteral("end")))
                return err("bad_args", QStringLiteral("track, start and end are required together"));
            const int track = jsonInt(args.value(QStringLiteral("track")));
            if (track < 0 || track >= m_controller->tracks().size())
                return err("bad_args", QStringLiteral("track out of range"));
            if (!m_controller->generateSubtitlesForRange(track, jsonNumber(args.value(QStringLiteral("start")), 0.0),
                                                         jsonNumber(args.value(QStringLiteral("end")), 0.0),
                                                         language, maxWords))
                return err("bad_args", m_controller->lastMessage());
            return ok({{QStringLiteral("started"), true}});
        }
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        m_controller->generateSubtitlesForClip(ref.track, ref.clip, language, maxWords);
        return ok(clipFeedback(ref, {{QStringLiteral("started"), true}}));
    }

    // --- transcript ---
    if (tool == QLatin1String("transcribe")) {
        QStringList assets;
        const QString asset = argString(args, QStringLiteral("asset"));
        if (!asset.isEmpty())
            assets.append(asset);
        for (const QJsonValue &v : args.value(QStringLiteral("clips")).toArray()) {
            const QPair<int, int> loc = m_controller->mcp()->locateClip(v.toString().trimmed());
            if (loc.first < 0)
                return clipRefError(QJsonObject{{QStringLiteral("clip"), v.toString()}});
            const QString id = m_controller->project()->tracks().at(loc.first).clips.at(loc.second).assetId;
            if (!id.isEmpty() && !assets.contains(id))
                assets.append(id);
        }
        if (assets.isEmpty()) {
            const ClipRef ref = resolveClip(args);
            if (!ref.valid())
                return err("bad_args", QStringLiteral("asset, clip or clips required"));
            const QString id = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).assetId;
            if (id.isEmpty())
                return err("type_mismatch", QStringLiteral("That clip has no media to transcribe"));
            assets.append(id);
        }
        return m_controller->mcp()->transcribe(assets, args);
    }

    if (tool == QLatin1String("get_transcript")) {
        const QString asset = argString(args, QStringLiteral("asset"));
        if (!asset.isEmpty())
            return m_controller->mcp()->getTranscript(asset, -1, -1, 0, 0, args);
        if (args.contains(QStringLiteral("start")) && args.contains(QStringLiteral("end"))
            && !args.contains(QStringLiteral("clip")))
            return m_controller->mcp()->getTranscript({}, -1, -1, jsonNumber(args.value(QStringLiteral("start")), 0.0),
                                                  jsonNumber(args.value(QStringLiteral("end")), 0.0), args);
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return err("bad_args", QStringLiteral("asset, clip, or start+end required"));
        return m_controller->mcp()->getTranscript({}, ref.track, ref.clip, 0, 0, args);
    }

    if (tool == QLatin1String("keep_ranges")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        return m_controller->mcp()->keepRanges(ref.track, ref.clip, args.value(QStringLiteral("ranges")).toArray(),
                                           jsonNumber(args.value(QStringLiteral("padding")), 0.0),
                                           jsonNumber(args.value(QStringLiteral("declick")), 0.03),
                                           !args.contains(QStringLiteral("ripple")) || jsonBool(args.value(QStringLiteral("ripple"))));
    }

    if (tool == QLatin1String("assemble")) {
        return m_controller->mcp()->assemble(args.value(QStringLiteral("edl")).toArray(),
                                         args.contains(QStringLiteral("track")) ? jsonInt(args.value(QStringLiteral("track"))) : -1,
                                         args.contains(QStringLiteral("at")), jsonNumber(args.value(QStringLiteral("at")), 0.0),
                                         jsonNumber(args.value(QStringLiteral("padding")), 0.0),
                                         jsonNumber(args.value(QStringLiteral("declick")), 0.03));
    }

    if (tool == QLatin1String("cut_words")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        return m_controller->mcp()->cutWords(ref.track, ref.clip, args);
    }

    if (tool == QLatin1String("diarize")) {
        QString asset = argString(args, QStringLiteral("asset"));
        if (asset.isEmpty()) {
            const ClipRef ref = resolveClip(args);
            if (!ref.valid())
                return err("bad_args", QStringLiteral("asset or clip required"));
            asset = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).assetId;
        }
        return m_controller->mcp()->diarize(asset, args);
    }

    // --- voice ---
    if (tool == QLatin1String("tts_generate"))
        return m_controller->mcp()->ttsGenerate(args);
    if (tool == QLatin1String("sfx_generate"))
        return m_controller->mcp()->sfxGenerate(args);
    if (tool == QLatin1String("list_voices"))
        return m_controller->mcp()->listVoices(args);
    if (tool == QLatin1String("cloud_provider_status"))
        return m_controller->mcp()->cloudProviderStatus();
    if (tool == QLatin1String("local_tts_status"))
        return m_controller->mcp()->localTtsStatus(jsonBool(args.value(QStringLiteral("warm_up"))));
    if (tool == QLatin1String("list_local_voices"))
        return m_controller->mcp()->listLocalVoices();
    if (tool == QLatin1String("add_voice")) {
        const bool hasClip = args.contains(QStringLiteral("clip")) || args.contains(QStringLiteral("track"));
        if (!hasClip)
            return m_controller->mcp()->addVoice(args, -1, -1);
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        return m_controller->mcp()->addVoice(args, ref.track, ref.clip);
    }
    if (tool == QLatin1String("rename_voice"))
        return m_controller->mcp()->renameVoice(argString(args, QStringLiteral("voice")), argString(args, QStringLiteral("name")));
    if (tool == QLatin1String("remove_voice"))
        return m_controller->mcp()->removeVoice(argString(args, QStringLiteral("voice")));
    if (tool == QLatin1String("voiceover_from_subtitles")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        return m_controller->mcp()->voiceoverFromSubtitles(ref.track, ref.clip, args);
    }
    if (tool == QLatin1String("get_teleprompter") || tool == QLatin1String("set_teleprompter")) {
        TeleprompterController *prompter = m_controller->teleprompter();
        const auto state = [&](bool withScript) {
            const QString script = prompter->script();
            QJsonObject out{{QStringLiteral("lines"), script.isEmpty() ? 0 : int(script.count(QLatin1Char('\n'))) + 1},
                            {QStringLiteral("chars"), int(script.size())},
                            {QStringLiteral("speed"), prompter->speed()},
                            {QStringLiteral("font_size"), prompter->fontSize()},
                            {QStringLiteral("overlay"), prompter->overlayEnabled()},
                            {QStringLiteral("follow_recording"), prompter->followRecording()},
                            {QStringLiteral("playing"), prompter->playing()},
                            {QStringLiteral("position"), prompter->position()}};
            if (withScript)
                out.insert(QStringLiteral("script"), script);
            return ok(out);
        };
        if (tool == QLatin1String("get_teleprompter"))
            return state(true);
        // Checked before anything changes, so a refusal changes nothing.
        QString script;
        // Only null counts as absent and leaves that setting unchanged. A wrongly typed value fails
        // type_mismatch in checkOp before it gets here; numeric strings and 0/1 booleans pass it and
        // are coerced by jsonNumber/jsonInt/jsonBool.
        const auto given = [&](const char *key) {
            const QJsonValue v = args.value(QLatin1String(key));
            return !v.isNull() && !v.isUndefined();
        };
        const bool hasScript = args.value(QStringLiteral("script")).isString();
        if (hasScript) {
            script = args.value(QStringLiteral("script")).toString();
            script.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
            QString current = prompter->script();
            current.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));   // echoing back what get returned never conflicts
            if (!current.isEmpty() && current != script && !jsonBool(args.value(QStringLiteral("replace")), false))
                return err("conflict", QStringLiteral("The teleprompter holds a different script (%1 characters), and it can't be undone; "
                                                      "read it with get_teleprompter and pass replace:true to overwrite it")
                                           .arg(prompter->script().size()));
        }
        if (given("speed"))
            prompter->setSpeed(jsonNumber(args.value(QStringLiteral("speed")), prompter->speed()));
        if (given("font_size"))
            // Through jsonNumber, not jsonInt: "40.0" and "4e1" pass the integer validator but
            // QString::toInt rejects them, which would leave the old size and still answer ok.
            prompter->setFontSize(int(jsonNumber(args.value(QStringLiteral("font_size")), prompter->fontSize())));
        if (given("overlay"))
            prompter->setOverlayEnabled(jsonBool(args.value(QStringLiteral("overlay"))));
        if (given("follow_recording"))
            prompter->setFollowRecording(jsonBool(args.value(QStringLiteral("follow_recording"))));
        if (hasScript && script != prompter->script()) {
            prompter->setScript(script);   // marks the project unsaved; not an undo step
            prompter->reset();             // a new script is read from the top
        }
        return state(false);
    }

    if (tool == QLatin1String("get_job"))
        return m_controller->mcp()->getJob(argString(args, QStringLiteral("id"), QStringLiteral("job_id")));
    if (tool == QLatin1String("cancel_job"))
        return m_controller->mcp()->cancelJob(argString(args, QStringLiteral("id"), QStringLiteral("job_id")));

    // --- Media Repair ---
    if (tool == QLatin1String("repair_health")) {
        const QString assetId = argString(args, QStringLiteral("asset"));
        AssetLibrary *lib = m_controller->assetLibrary();
        if (!lib || !lib->project() || !lib->project()->asset(assetId))
            return err("not_found", QStringLiteral("asset %1 not found").arg(assetId));
        const QString health = lib->mediaHealth(assetId);
        QJsonObject out{{QStringLiteral("asset"), assetId},
                        {QStringLiteral("health"), health.isEmpty() ? QStringLiteral("unknown") : health}};
        if (const QString reason = lib->mediaHealthReason(assetId); !reason.isEmpty())
            out.insert(QStringLiteral("reason"), reason);
        return ok(out);
    }

    if (tool.startsWith(QLatin1String("repair_"))) {
        MediaRepairController *repair = m_controller->mediaRepair();
        // Refusals land in lastError (and a toast for the user); the agent gets the same sentence.
        const auto refused = [repair](const char *code) { return err(code, repair->lastError()); };
        const QString fileId = argString(args, QStringLiteral("file"));
        const auto knownFile = [&]() { return repair->reportFor(fileId).valid; };
        const auto unknownFile = [&]() {
            return err("not_found", QStringLiteral("file %1 is not in the Media Repair list — see repair_list").arg(fileId));
        };

        if (tool == QLatin1String("repair_list")) {
            QJsonArray files;
            const MediaRepairFileModel *model = repair->files();
            for (int row = 0; row < model->rowCount(); ++row) {
                const QModelIndex at = model->index(row);
                QJsonObject file{
                    {QStringLiteral("file"), at.data(MediaRepairFileModel::FileIdRole).toString()},
                    {QStringLiteral("name"), at.data(MediaRepairFileModel::NameRole).toString()},
                    {QStringLiteral("path"), at.data(MediaRepairFileModel::PathRole).toString()},
                    {QStringLiteral("state"), at.data(MediaRepairFileModel::StateRole).toString()},
                    {QStringLiteral("progress"), at.data(MediaRepairFileModel::ProgressRole).toDouble()},
                    {QStringLiteral("verdict"), at.data(MediaRepairFileModel::VerdictRole).toString()},
                    {QStringLiteral("frames"), at.data(MediaRepairFileModel::FrameCountRole).toInt()},
                };
                const QString health = at.data(MediaRepairFileModel::HealthRole).toString();
                file.insert(QStringLiteral("health"), health.isEmpty() ? QStringLiteral("unknown") : health);
                if (const QString asset = at.data(MediaRepairFileModel::AssetIdRole).toString(); !asset.isEmpty())
                    file.insert(QStringLiteral("asset"), asset);
                if (const QString error = at.data(MediaRepairFileModel::ErrorRole).toString(); !error.isEmpty())
                    file.insert(QStringLiteral("error"), error);
                files.append(file);
            }
            return ok({{QStringLiteral("files"), files}, {QStringLiteral("current"), repair->currentFileId()}});
        }

        if (tool == QLatin1String("repair_add_file")) {
            const QString assetId = argString(args, QStringLiteral("asset"));
            const QString path = localPath(argString(args, QStringLiteral("path")));
            if (assetId.isEmpty() == path.isEmpty())
                return err("bad_args", QStringLiteral("path or asset required (one of them)"));
            const QString id = assetId.isEmpty() ? repair->addPath(path) : repair->addAssets({assetId}).value(0);
            if (id.isEmpty())
                return refused(assetId.isEmpty() ? "not_found" : "bad_args");
            if (jsonBool(args.value(QStringLiteral("current"))))
                repair->setCurrentFile(id);
            return ok({{QStringLiteral("file"), id}});
        }

        if (!knownFile())
            return unknownFile();

        if (tool == QLatin1String("repair_remove_file")) {
            repair->removeFile(fileId);
            return ok({{QStringLiteral("removed"), true}});
        }

        if (tool == QLatin1String("repair_set_reference")) {
            const QString assetId = argString(args, QStringLiteral("asset"));
            const bool set = assetId.isEmpty()
                ? repair->setReferencePath(fileId, localPath(argString(args, QStringLiteral("path"))))
                : repair->setReferenceAsset(fileId, assetId);
            if (!set)
                return refused("bad_args");
            return ok({{QStringLiteral("file"), fileId},
                       {QStringLiteral("reference"), repair->reportFor(fileId).referencePath}});
        }

        if (tool == QLatin1String("repair_scan")) {
            if (args.contains(QStringLiteral("reference"))
                && !repair->setReferencePath(fileId, localPath(argString(args, QStringLiteral("reference")))))
                return refused("bad_args");
            const QString job = repair->scan(fileId);
            if (job.isEmpty())
                return refused("failed");
            return ok({{QStringLiteral("job_id"), job}, {QStringLiteral("file"), fileId}});
        }

        if (tool == QLatin1String("repair_report")) {
            const MediaRepairReport r = repair->reportFor(fileId);
            QJsonObject out{
                {QStringLiteral("file"), r.fileId},
                {QStringLiteral("name"), r.name},
                {QStringLiteral("path"), r.path},
                {QStringLiteral("state"), r.state},
                {QStringLiteral("progress"), r.progress},
                {QStringLiteral("verdict"), r.verdict},
                {QStringLiteral("health"), r.health.isEmpty() ? QStringLiteral("unknown") : r.health},
            };
            if (!r.assetId.isEmpty())
                out.insert(QStringLiteral("asset"), r.assetId);
            if (!r.phase.isEmpty())
                out.insert(QStringLiteral("phase"), r.phase);
            if (!r.error.isEmpty())
                out.insert(QStringLiteral("error"), r.error);
            if (!r.referencePath.isEmpty())
                out.insert(QStringLiteral("reference"), r.referencePath);
            if (r.scanned) {
                out.insert(QStringLiteral("file_size"), r.fileSize);
                out.insert(QStringLiteral("container"), r.container);
                out.insert(QStringLiteral("opens"), r.opens);
                out.insert(QStringLiteral("has_index"), r.hasIndex);
                out.insert(QStringLiteral("fragmented"), r.fragmented);
                if (r.truncatedAt >= 0)
                    out.insert(QStringLiteral("truncated_at"), r.truncatedAt);
                out.insert(QStringLiteral("codec"), r.codec);
                out.insert(QStringLiteral("width"), r.width);
                out.insert(QStringLiteral("height"), r.height);
                out.insert(QStringLiteral("fps"), r.fps);
                out.insert(QStringLiteral("duration"), r.durationSeconds);
                out.insert(QStringLiteral("frames"), r.frameCount);
                out.insert(QStringLiteral("keyframes"), r.keyframes);
                out.insert(QStringLiteral("decoded_ok"), r.decodedOk);
                out.insert(QStringLiteral("concealed"), r.concealed);
                out.insert(QStringLiteral("errors"), r.errors);
                out.insert(QStringLiteral("missing_samples"), r.missingSamples);
                out.insert(QStringLiteral("carved"), r.carved);
                if (r.carved) {
                    out.insert(QStringLiteral("recovered"), r.carvedComplete + r.carvedPartial);
                    out.insert(QStringLiteral("recovered_partial"), r.carvedPartial);
                    out.insert(QStringLiteral("recovered_keys"), r.carvedKeys);
                    out.insert(QStringLiteral("param_source"), r.paramSource);
                }
                out.insert(QStringLiteral("needs_reference"), r.needsReference);
                out.insert(QStringLiteral("findings"), QJsonArray::fromStringList(r.findings));
                if (r.cleanOutSeconds > r.cleanInSeconds)
                    out.insert(QStringLiteral("clean"), QJsonObject{{QStringLiteral("in"), r.cleanInSeconds},
                                                                    {QStringLiteral("out"), r.cleanOutSeconds}});
                out.insert(QStringLiteral("can_export_frames"), r.canExportFrames);
                out.insert(QStringLiteral("can_rebuild"), r.canRebuild);
                out.insert(QStringLiteral("can_trim"), r.canTrim);
            }
            if (r.scanned && jsonBool(args.value(QStringLiteral("layout")))) {
                const int cells = std::clamp(jsonInt(args.value(QStringLiteral("cells")), 128), 8, 4096);
                const QList<int> map = repair->blockMapFor(fileId, cells, r.carved);
                const QStringList kinds = repair->kindNames();
                const QStringList healths = repair->healthNames();
                QJsonArray runs;
                for (int c = 0; c < map.size();) {
                    int end = c + 1;
                    while (end < map.size() && map.at(end) == map.at(c))
                        ++end;
                    const int cell = map.at(c);
                    const double from = r.fileSize * c / map.size();
                    const double to = r.fileSize * end / map.size();
                    QJsonObject run{{QStringLiteral("offset"), std::floor(from)},
                                    {QStringLiteral("size"), std::floor(to) - std::floor(from)},
                                    {QStringLiteral("kind"), kinds.value(cell & 0xff)},
                                    {QStringLiteral("health"), healths.value((cell >> 8) & 0xff)}};
                    if ((cell >> 16) & 0x1)
                        run.insert(QStringLiteral("partial"), true);
                    runs.append(run);
                    c = end;
                }
                out.insert(QStringLiteral("layout"), runs);
            }
            return ok(out);
        }

        const bool import = jsonBool(args.value(QStringLiteral("import")));
        if (tool == QLatin1String("repair_export_frames")) {
            QString directory = localPath(argString(args, QStringLiteral("directory")));
            if (directory.isEmpty())
                directory = repair->suggestedOutputPath(fileId, QStringLiteral("frames"));
            QString format = argString(args, QStringLiteral("format"));
            if (format.isEmpty())
                format = QStringLiteral("png");
            const QString job = repair->exportFrames(fileId, directory, jsonInt(args.value(QStringLiteral("first")), 0),
                                                     jsonInt(args.value(QStringLiteral("last")), -1),
                                                     jsonBool(args.value(QStringLiteral("keys_only"))), format, import);
            if (job.isEmpty())
                return refused("failed");
            return ok({{QStringLiteral("job_id"), job}, {QStringLiteral("directory"), directory}});
        }

        if (tool == QLatin1String("repair_rebuild")) {
            QString output = localPath(argString(args, QStringLiteral("output")));
            if (output.isEmpty())
                output = repair->suggestedOutputPath(fileId, QStringLiteral("rebuild"));
            const QString job =
                repair->rebuildClip(fileId, output, jsonNumber(args.value(QStringLiteral("fps")), 0), import);
            if (job.isEmpty())
                return refused("failed");
            return ok({{QStringLiteral("job_id"), job}, {QStringLiteral("output"), output}});
        }

        if (tool == QLatin1String("repair_trim")) {
            QString output = localPath(argString(args, QStringLiteral("output")));
            if (output.isEmpty())
                output = repair->suggestedOutputPath(fileId, QStringLiteral("trim"));
            const QString job = repair->trimToClean(fileId, output, import);
            if (job.isEmpty())
                return refused("failed");
            const MediaRepairReport r = repair->reportFor(fileId);
            return ok({{QStringLiteral("job_id"), job},
                       {QStringLiteral("output"), output},
                       {QStringLiteral("in"), r.cleanInSeconds},
                       {QStringLiteral("out"), r.cleanOutSeconds}});
        }
    }

    if (tool == QLatin1String("cancel_subtitle_generation")) {
        m_controller->cancelSubtitleGeneration();
        return ok({{QStringLiteral("cancelled"), true}});
    }

    // --- effects ---
    if (tool == QLatin1String("set_effect_enabled")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!args.contains(QStringLiteral("enabled")))
            return err("bad_args", QStringLiteral("enabled required"));
        const QList<EffectView> stack = m_controller->clipAt(ref.track, ref.clip).effects;
        int index = -1;
        const QJsonValue effect = args.value(QStringLiteral("effect"));
        bool numeric = false;
        const int asNumber = effect.isString() ? effect.toString().trimmed().toInt(&numeric) : -1;
        if (effect.isString() && !numeric) {
            // Matched like add_effect matches ids: case-insensitive, '.' and '_' interchangeable.
            const QString catalogId = effect.toString().trimmed();
            const QString key = effectCatalogKey(catalogId);
            QJsonArray matches;
            for (int i = 0; i < stack.size(); ++i) {
                if (effectCatalogKey(stack.at(i).catalogId) == key)
                    matches.append(i);
            }
            if (matches.isEmpty())
                return err("not_found", QStringLiteral("The clip has no %1 effect").arg(catalogId));
            if (matches.size() > 1)
                return err("bad_args", QStringLiteral("The clip has %1 %2 effects, at positions %3; pass one as effect or index")
                                           .arg(matches.size())
                                           .arg(catalogId, QString::fromUtf8(QJsonDocument(matches).toJson(QJsonDocument::Compact))));
            index = matches.first().toInt();
        } else if (numeric) {
            index = asNumber; // "1" is a stack position, not a catalog id
        } else {
            index = jsonInt(effect.isUndefined() ? args.value(QStringLiteral("index")) : effect);
        }
        if (index < 0)
            return err("bad_args", QStringLiteral("index or effect required"));
        if (index >= stack.size())
            return err("not_found", QStringLiteral("No such effect index"));
        const bool enabled = jsonBool(args.value(QStringLiteral("enabled")));
        m_controller->setEffectEnabled(ref.track, ref.clip, index, enabled);
        // effectIndex, not index: clipFeedback reports the clip's own position as index.
        return ok(clipFeedback(ref, {{QStringLiteral("effectIndex"), index}, {QStringLiteral("enabled"), enabled}}));
    }

    if (tool == QLatin1String("move_effect")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const int from = jsonInt(args.value(QStringLiteral("from")));
        const int to = jsonInt(args.value(QStringLiteral("to")));
        if (from < 0 || to < 0)
            return err("bad_args", QStringLiteral("from and to required"));
        m_controller->moveEffect(ref.track, ref.clip, from, to);
        return ok(clipFeedback(ref, {{QStringLiteral("from"), from}, {QStringLiteral("to"), to}}));
    }

    if (tool == QLatin1String("set_effect_color_param")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const int index = jsonInt(args.value(QStringLiteral("index")));
        const QString key = args.value(QStringLiteral("key")).toString().trimmed();
        const QString value = args.value(QStringLiteral("value")).toString().trimmed();
        if (index < 0 || key.isEmpty() || value.isEmpty())
            return err("bad_args", QStringLiteral("index, key, and value required"));
        if (!m_controller->setEffectColorParam(ref.track, ref.clip, index, key, value)) {
            return err("not_found",
                       QStringLiteral("effect %1 has no colour parameter '%2' — list_effects({id}) "
                                      "names its parameters and their types")
                           .arg(index)
                           .arg(key));
        }
        // Alpha is dropped on purpose: effect colours bind as vec3. Echo what was stored so a
        // caller can see it rather than assuming the value it sent survived intact.
        return ok(clipFeedback(ref, {{QStringLiteral("effectIndex"), index},
                                     {QStringLiteral("key"), key},
                                     {QStringLiteral("value"), QColor(value).name(QColor::HexRgb)}}));
    }

    if (tool == QLatin1String("set_audio_effect_enabled")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const int index = jsonInt(args.value(QStringLiteral("index")));
        if (index < 0 || !args.contains(QStringLiteral("enabled")))
            return err("bad_args", QStringLiteral("index and enabled required"));
        const bool enabled = jsonBool(args.value(QStringLiteral("enabled")));
        m_controller->setAudioEffectEnabled(ref.track, ref.clip, index, enabled);
        return ok(clipFeedback(ref, {{QStringLiteral("effectIndex"), index}, {QStringLiteral("enabled"), enabled}}));
    }

    if (tool == QLatin1String("move_audio_effect")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const int from = jsonInt(args.value(QStringLiteral("from")));
        const int to = jsonInt(args.value(QStringLiteral("to")));
        if (from < 0 || to < 0)
            return err("bad_args", QStringLiteral("from and to required"));
        m_controller->moveAudioEffect(ref.track, ref.clip, from, to);
        return ok(clipFeedback(ref, {{QStringLiteral("from"), from}, {QStringLiteral("to"), to}}));
    }

    if (tool == QLatin1String("list_effect_templates"))
        return ok({{QStringLiteral("templates"), compactCatalogList(drift::mcp::gadgetListToVariant(m_controller->effectTemplateCatalog()))}});

    if (tool == QLatin1String("apply_effect_template")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString templateId = argString(args, QStringLiteral("template"));
        if (templateId.isEmpty())
            return err("bad_args", QStringLiteral("template required"));
        m_controller->applyEffectTemplate(ref.track, ref.clip, templateId);
        return ok(clipFeedback(ref, {{QStringLiteral("template"), templateId}}));
    }

    if (tool == QLatin1String("set_transition_kind")) {
        const int track = jsonInt(args.value(QStringLiteral("track")));
        const QString id = args.value(QStringLiteral("id")).toString().trimmed();
        const QString raw = args.value(QStringLiteral("kind")).toString().trimmed();
        if (track < 0 || id.isEmpty() || raw.isEmpty())
            return err("bad_args", QStringLiteral("track, id, and kind required"));
        QStringList kinds;
        for (const QVariant &v : transitionCatalog())
            kinds.append(v.toMap().value(QStringLiteral("id")).toString());
        QString kind;
        for (const QString &known : kinds) {
            if (known.compare(raw, Qt::CaseInsensitive) == 0)
                kind = known;
        }
        if (kind.isEmpty()) {
            const QStringList nearest = nearestStrings(raw, kinds, 3);
            return err("not_found", QStringLiteral("Unknown transition id \"%1\"%2; see list_transitions")
                                        .arg(raw, nearest.isEmpty() ? QString()
                                                                    : QStringLiteral(" — did you mean %1?").arg(nearest.join(QStringLiteral(", ")))));
        }
        m_controller->setTransitionKind(track, id, kind);
        return ok({{QStringLiteral("track"), track}, {QStringLiteral("id"), id}, {QStringLiteral("kind"), kind}});
    }

    if (tool == QLatin1String("set_transition_duration")) {
        const int track = jsonInt(args.value(QStringLiteral("track")));
        const QString id = args.value(QStringLiteral("id")).toString().trimmed();
        if (track < 0 || id.isEmpty() || !args.contains(QStringLiteral("duration")))
            return err("bad_args", QStringLiteral("track, id, and duration required"));
        const double duration = jsonNumber(args.value(QStringLiteral("duration")), 0);
        m_controller->setTransitionDuration(track, id, duration);
        return ok({{QStringLiteral("track"), track}, {QStringLiteral("id"), id}, {QStringLiteral("duration"), duration}});
    }

    if (tool == QLatin1String("set_transition_param")) {
        const int track = jsonInt(args.value(QStringLiteral("track")));
        const QString id = args.value(QStringLiteral("id")).toString().trimmed();
        const QString key = args.value(QStringLiteral("key")).toString().trimmed();
        if (track < 0 || id.isEmpty() || key.isEmpty() || !args.contains(QStringLiteral("value")))
            return err("bad_args", QStringLiteral("track, id, key, and value required"));
        const double value = jsonNumber(args.value(QStringLiteral("value")), 0);
        if (!m_controller->setTransitionParam(track, id, key, value)) {
            return err("not_found",
                       QStringLiteral("no transition '%1' on track %2 with a parameter '%3' — "
                                      "list_transitions({id}) names the parameters")
                           .arg(id)
                           .arg(track)
                           .arg(key));
        }
        return ok({{QStringLiteral("track"), track}, {QStringLiteral("id"), id}, {QStringLiteral("key"), key}});
    }

    // --- keyframes ---
    if (tool == QLatin1String("move_keyframe")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString prop = args.value(QStringLiteral("prop")).toString().trimmed();
        if (prop.isEmpty() || !args.contains(QStringLiteral("from")) || !args.contains(QStringLiteral("to")))
            return err("bad_args", QStringLiteral("prop, from, and to required"));
        const double fromSec = jsonNumber(args.value(QStringLiteral("from")), 0);
        const double toSec = jsonNumber(args.value(QStringLiteral("to")), 0);
        const double value = args.contains(QStringLiteral("value"))
                                 ? jsonNumber(args.value(QStringLiteral("value")), 0)
                                 : m_controller->propertyValueAt(ref.track, ref.clip, prop, fromSec, 0);
        const bool wasLinked = m_controller->positionLinked();
        m_controller->setPositionLinked(false);
        m_controller->previewMoveClipKeyframe(ref.track, ref.clip, prop, fromSec, toSec, value);
        m_controller->commitPreviewDrag();
        m_controller->setPositionLinked(wasLinked);
        return ok(clipFeedback(ref, {{QStringLiteral("prop"), prop}, {QStringLiteral("from"), fromSec}, {QStringLiteral("to"), toSec}}));
    }

    // --- speed (custom fade curve) ---
    if (tool == QLatin1String("list_fade_curve")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (m_controller->curves()->fadeActive())
            m_controller->curves()->endFade();
        const QString edge = args.value(QStringLiteral("edge")).toString(QStringLiteral("in"));
        if (edge != QLatin1String("in") && edge != QLatin1String("out"))
            return err("bad_args", QStringLiteral("edge must be in or out"));
        m_controller->curves()->beginFade(ref.track, ref.clip, edge);
        if (!m_controller->curves()->fadeActive())
            return err("bad_args", QStringLiteral("Clip cannot use a custom fade curve"));
        const QJsonArray points = fadeCurvePointsToJson(m_controller->curves()->fadePoints());
        m_controller->curves()->endFade();
        return ok({{QStringLiteral("points"), points}});
    }

    // --- segmentation ---
    if (tool == QLatin1String("segmentation_status")) {
        return ok({{QStringLiteral("available"), m_controller->segmentation()->available()},
                   {QStringLiteral("model"), m_controller->segmentation()->modelVariant()},
                   {QStringLiteral("backends"),
                    QJsonArray::fromStringList(m_controller->segmentation()->backends())}});
    }

    if (tool == QLatin1String("begin_segmentation_session")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const double at = args.contains(QStringLiteral("at"))
                              ? jsonNumber(args.value(QStringLiteral("at")), m_controller->playheadSeconds())
                              : m_controller->playheadSeconds();
        const bool forTemplate = jsonBool(args.value(QStringLiteral("forTemplate")));
        m_controller->segmentation()->beginSession(ref.track, ref.clip, at, forTemplate);
        return ok(clipFeedback(ref, {{QStringLiteral("at"), at}, {QStringLiteral("forTemplate"), forTemplate}}));
    }

    if (tool == QLatin1String("end_segmentation_session")) {
        m_controller->segmentation()->endSession();
        return ok({});
    }

    if (tool == QLatin1String("set_segmentation_frame")) {
        if (!args.contains(QStringLiteral("at")))
            return err("bad_args", QStringLiteral("at required"));
        const double at = jsonNumber(args.value(QStringLiteral("at")), 0);
        m_controller->segmentation()->setFrame(at);
        return ok({{QStringLiteral("at"), at}});
    }

    if (tool == QLatin1String("add_segmentation_point")) {
        if (!args.contains(QStringLiteral("x")) || !args.contains(QStringLiteral("y")))
            return err("bad_args", QStringLiteral("x and y required"));
        const double x = jsonNumber(args.value(QStringLiteral("x")), 0);
        const double y = jsonNumber(args.value(QStringLiteral("y")), 0);
        const bool include = jsonBool(args.value(QStringLiteral("include")), true);
        m_controller->segmentation()->addPoint(x, y, include);
        return ok({{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("include"), include}});
    }

    if (tool == QLatin1String("remove_segmentation_point")) {
        const int index = jsonInt(args.value(QStringLiteral("index")));
        if (index < 0)
            return err("bad_args", QStringLiteral("index required"));
        m_controller->segmentation()->removePoint(index);
        return ok({{QStringLiteral("removed"), index}});
    }

    if (tool == QLatin1String("clear_segmentation_points")) {
        m_controller->segmentation()->clearPoints();
        return ok({});
    }

    if (tool == QLatin1String("run_segmentation")) {
        const QString output = argString(args, QStringLiteral("output"));
        const QString backend = argString(args, QStringLiteral("backend"));
        if (!backend.isEmpty())
            m_controller->segmentation()->setBackend(backend);
        m_controller->segmentation()->runSession(output.isEmpty() ? QStringLiteral("adjustment") : output);
        return ok({{QStringLiteral("output"), output.isEmpty() ? QStringLiteral("adjustment") : output},
                   {QStringLiteral("backend"), m_controller->segmentation()->backend()}});
    }

    if (tool == QLatin1String("segment_clip")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QJsonArray pointArray = args.value(QStringLiteral("points")).toArray();
        const QString backend = argString(args, QStringLiteral("backend"));
        const bool rvm = backend == QLatin1String("rvm");
        // RVM takes no prompt, so requiring points there would be a lie about what it needs.
        if (!rvm && pointArray.isEmpty())
            return err("bad_args", QStringLiteral("points required for the sam2 backend"));
        const QString output = argString(args, QStringLiteral("output"));
        m_controller->segmentation()->segmentClip(ref.track, ref.clip, segmentationPointsFromJson(pointArray),
                                  output.isEmpty() ? QStringLiteral("adjustment") : output, backend);
        return ok(clipFeedback(ref, {{QStringLiteral("output"), output.isEmpty() ? QStringLiteral("adjustment") : output},
                                     {QStringLiteral("backend"), rvm ? QStringLiteral("rvm") : QStringLiteral("sam2")}}));
    }

    if (tool == QLatin1String("cancel_segmentation")) {
        m_controller->segmentation()->cancel();
        return ok({{QStringLiteral("cancelled"), true}});
    }

    // --- ai ---
    if (tool == QLatin1String("denoise_status"))
        return ok({{QStringLiteral("available"), m_controller->denoise()->available()}});

    if (tool == QLatin1String("apply_denoise")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        m_controller->denoise()->apply(ref.track, ref.clip);
        return ok(clipFeedback(ref, {{QStringLiteral("started"), true}}));
    }

    if (tool == QLatin1String("cancel_denoise")) {
        m_controller->denoise()->cancel();
        return ok({{QStringLiteral("cancelled"), true}});
    }

    if (tool == QLatin1String("voice_isolation_status"))
        return ok({{QStringLiteral("available"), m_controller->voiceIsolation()->available()}});

    if (tool == QLatin1String("isolate_voice")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString stem = argString(args, QStringLiteral("stem"));
        if (stem != QLatin1String("vocals") && stem != QLatin1String("accompaniment"))
            return err("bad_args", QStringLiteral("stem must be vocals or accompaniment"));
        m_controller->voiceIsolation()->apply(ref.track, ref.clip, stem);
        return ok(clipFeedback(ref, {{QStringLiteral("started"), true}}));
    }

    if (tool == QLatin1String("cancel_voice_isolation")) {
        m_controller->voiceIsolation()->cancel();
        return ok({{QStringLiteral("cancelled"), true}});
    }

    if (tool == QLatin1String("face_detection_status"))
        return ok({{QStringLiteral("available"), m_controller->faces()->available()}});

    if (tool == QLatin1String("detect_faces")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        m_controller->faces()->detect(ref.track, ref.clip);
        return ok(clipFeedback(ref, {{QStringLiteral("started"), true}}));
    }

    if (tool == QLatin1String("cancel_face_detection")) {
        m_controller->faces()->cancel();
        return ok({{QStringLiteral("cancelled"), true}});
    }

    if (tool == QLatin1String("clear_face_track")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        m_controller->faces()->clearTrack(ref.track, ref.clip);
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("mask_faces")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const double padding = jsonNumber(args.value(QStringLiteral("padding")), 1.4);
        const int faces = m_controller->faces()->addFaceMasks(ref.track, ref.clip, padding);
        // The controller has already said why in the app's own message line; an agent cannot see
        // that, so the reason has to come back through the error.
        if (faces <= 0)
            return err("no_faces", QStringLiteral("No masks were created. This clip has no face "
                                                  "track yet — run detect_faces first — or the "
                                                  "scan found no faces in it."));
        return ok(clipFeedback(ref, {{QStringLiteral("faces"), faces}}));
    }

    if (tool == QLatin1String("list_capture_devices")) {
        CaptureController *capture = m_controller->capture();
        QJsonArray cameras;
        for (const drift::CameraDevice &camera : capture->cameras())
            cameras.append(drift::mcp::gadgetToJson(camera));
        QJsonArray audioInputs;
        for (const drift::AudioInputDevice &input : capture->audioInputs())
            audioInputs.append(drift::mcp::gadgetToJson(input));
        return ok({{QStringLiteral("screen"), capture->screenAvailable()},
                   {QStringLiteral("camera"), capture->cameraAvailable()},
                   {QStringLiteral("platformChoosesScreen"), capture->platformChoosesScreen()},
                   {QStringLiteral("cameras"), cameras},
                   {QStringLiteral("audioInputs"), audioInputs},
                   {QStringLiteral("systemAudioInput"), capture->systemAudioInput()},
                   {QStringLiteral("systemAudio"), capture->systemAudioAvailable()}});
    }

    if (tool == QLatin1String("record_screen")) {
        CaptureController *capture = m_controller->capture();
        if (!capture->screenAvailable()) {
            return err("unsupported",
                       QStringLiteral("This system has no screen-capture backend. On Linux it "
                                      "needs xdg-desktop-portal and PipeWire."));
        }
        const int fps = args.contains(QStringLiteral("fps"))
                            ? int(jsonNumber(args.value(QStringLiteral("fps")), 30))
                            : 30;
        const bool systemAudio = jsonBool(args.value(QStringLiteral("system_audio")));
        if (systemAudio && !capture->systemAudioAvailable()) {
            return err("unsupported",
                       QStringLiteral("This system cannot record its own sound. Record a "
                                      "microphone from list_capture_devices instead."));
        }
        if (!capture->recordScreen(argString(args, QStringLiteral("audio_input")), fps,
                                   systemAudio))
            return err("failed", QStringLiteral("Could not start the screen recording."));
        // Said here rather than left to the agent to infer: on Wayland nothing is recorded until
        // somebody answers the compositor's dialog, and an agent cannot.
        return ok({{QStringLiteral("started"), true},
                   {QStringLiteral("needsPersonToChooseSource"),
                    capture->platformChoosesScreen()}});
    }

    if (tool == QLatin1String("record_camera")) {
        CaptureController *capture = m_controller->capture();
        if (!capture->cameraAvailable())
            return err("unsupported", QStringLiteral("No camera is connected."));
        const int fps = args.contains(QStringLiteral("fps"))
                            ? int(jsonNumber(args.value(QStringLiteral("fps")), 30))
                            : 30;
        if (!capture->recordCamera(argString(args, QStringLiteral("camera")),
                                   argString(args, QStringLiteral("audio_input")), fps))
            return err("failed", QStringLiteral("Could not start the camera recording."));
        return ok({{QStringLiteral("started"), true}});
    }

    if (tool == QLatin1String("capture_status")) {
        CaptureController *capture = m_controller->capture();
        return ok({{QStringLiteral("recording"), capture->recording()},
                   {QStringLiteral("seconds"), capture->recordedSeconds()},
                   {QStringLiteral("status"), capture->status()}});
    }

    if (tool == QLatin1String("stop_recording")) {
        m_controller->capture()->stop();
        return ok({{QStringLiteral("stopped"), true}});
    }

    if (tool == QLatin1String("cancel_recording")) {
        m_controller->capture()->cancel();
        return ok({{QStringLiteral("cancelled"), true}});
    }

    if (tool == QLatin1String("estimate_depth")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!m_controller->depth()->available())
            return err("addon_missing", QStringLiteral("Depth estimation needs the depth-model addon: "
                                                       "list_addons, then install_addon."));
        const bool high = argString(args, QStringLiteral("quality")) == QLatin1String("high");
        const QString id = m_controller->depth()->estimate(ref.track, ref.clip, high);
        if (id.isEmpty())
            return err("failed", m_controller->lastMessage());
        return ok(clipFeedback(ref, {{QStringLiteral("job_id"), id}}));
    }

    if (tool == QLatin1String("clear_depth")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        m_controller->depth()->clear(ref.track, ref.clip);
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("sample_depth")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const double time = args.contains(QStringLiteral("time"))
                                ? args.value(QStringLiteral("time")).toDouble()
                                : -1.0;
        const double depth = m_controller->depth()->sampleAt(
            ref.track, ref.clip, args.value(QStringLiteral("x")).toDouble(),
            args.value(QStringLiteral("y")).toDouble(), time);
        if (depth < 0.0)
            return err("no_depth", QStringLiteral("This clip has no estimated depth; run estimate_depth."));
        return ok({{QStringLiteral("depth"), depth}});
    }

    // --- audio ---
    if (tool == QLatin1String("audio_summary"))
        return m_controller->mcp()->audioSummary();

    if (tool == QLatin1String("get_waveform")) {
        const int buckets = qBound(1, jsonInt(args.value(QStringLiteral("buckets")), 400), 4096);
        const bool image = jsonBool(args.value(QStringLiteral("image")));
        const auto waveformImage = [&](const QString &mode, int track, int clipIndex,
                                       const QString &assetId, double start, double duration) {
            return m_controller->mcp()->waveformImage(
                mode, track, clipIndex, assetId, start, duration,
                jsonInt(args.value(QStringLiteral("width")), 1400),
                jsonInt(args.value(QStringLiteral("height")), 300),
                jsonBool(args.value(QStringLiteral("spectrogram"))),
                jsonInt(args.value(QStringLiteral("summary_buckets")), 50),
                !args.contains(QStringLiteral("words")) || jsonBool(args.value(QStringLiteral("words"))));
        };

        // Mode is chosen by what was passed, most specific first: a clip reference names one
        // clip's source window, an asset names a whole file, and neither means the mix.
        if (args.contains(QStringLiteral("clip")) || args.contains(QStringLiteral("index"))
            || (args.contains(QStringLiteral("track")) && !args.contains(QStringLiteral("asset")))) {
            const ClipRef ref = resolveClip(args);
            if (!ref.valid())
                return clipRefError(args);
            if (image)
                return waveformImage(QStringLiteral("clip"), ref.track, ref.clip, {}, 0.0, 0.0);
            return m_controller->mcp()->waveformForClip(ref.track, ref.clip, buckets);
        }

        if (args.contains(QStringLiteral("asset"))) {
            const int index = resolveAsset(args.value(QStringLiteral("asset")));
            if (index < 0)
                return err("not_found", QStringLiteral("Unknown asset"));
            AssetLibrary *lib = m_controller->assetLibrary();
            const QString assetId = lib ? lib->assetIdAt(index) : QString();
            const double start = jsonNumber(args.value(QStringLiteral("start")), 0.0);
            const double duration = jsonNumber(args.value(QStringLiteral("duration")), 0.0);
            if (image)
                return waveformImage(QStringLiteral("asset"), -1, -1, assetId, start, duration);
            return m_controller->mcp()->waveformForAsset(assetId, start, duration, buckets);
        }

        if (!args.contains(QStringLiteral("duration"))) {
            return err("bad_args",
                       QStringLiteral("duration required for a timeline waveform (or pass clip/asset)"));
        }
        if (image) {
            return waveformImage(QStringLiteral("timeline"), -1, -1, {},
                                 jsonNumber(args.value(QStringLiteral("start")), 0.0),
                                 jsonNumber(args.value(QStringLiteral("duration")), 0.0));
        }
        return m_controller->mcp()->waveformForTimeline(
            jsonNumber(args.value(QStringLiteral("start")), 0.0),
            jsonNumber(args.value(QStringLiteral("duration")), 0.0), buckets);
    }

    if (tool == QLatin1String("detect_beats")) {
        if (!args.contains(QStringLiteral("duration")))
            return err("bad_args", QStringLiteral("duration required"));
        return m_controller->mcp()->detectBeats(jsonNumber(args.value(QStringLiteral("start")), 0.0),
                                            jsonNumber(args.value(QStringLiteral("duration")), 0.0),
                                            jsonBool(args.value(QStringLiteral("force"))));
    }

    if (tool == QLatin1String("set_beat_layers")) {
        return m_controller->mcp()->setBeatLayers(
            jsonBool(args.value(QStringLiteral("grid")), true),
            jsonBool(args.value(QStringLiteral("onsets")), false));
    }

    if (tool == QLatin1String("bookmark_beats")) {
        const QString unit = argString(args, QStringLiteral("unit"));
        const int added = m_controller->bookmarkBeats(
            jsonNumber(args.value(QStringLiteral("start")), 0.0),
            jsonNumber(args.value(QStringLiteral("duration")), 0.0),
            unit.isEmpty() ? QStringLiteral("beat") : unit,
            jsonNumber(args.value(QStringLiteral("min_strength")), 0.0),
            argString(args, QStringLiteral("label")).isEmpty() ? QStringLiteral("Beat")
                                                               : argString(args, QStringLiteral("label")));
        if (added == 0 && m_controller->beatTimes(unit, 0.0).isEmpty())
            return err("not_found", QStringLiteral("No beat analysis yet — call detect_beats first"));
        return ok({{QStringLiteral("added"), added}});
    }

    if (tool == QLatin1String("split_on_beats"))
        return opSplitOnBeats(args);

    if (tool == QLatin1String("snap_clips_to_beats"))
        return opSnapClipsToBeats(args);

    if (tool == QLatin1String("add_beat_markers")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QVariantMap result =
            m_controller->addBeatMarkersForClip(ref.id, jsonInt(args.value(QStringLiteral("every")), 1));
        if (result.contains(QStringLiteral("error")))
            return opFailure(result);
        return ok({{QStringLiteral("added"), result.value(QStringLiteral("added")).toInt()},
                   {QStringLiteral("beats"), result.value(QStringLiteral("beats")).toInt()},
                   {QStringLiteral("bpm"), result.value(QStringLiteral("bpm")).toDouble()},
                   {QStringLiteral("confidence"), result.value(QStringLiteral("confidence")).toDouble()}});
    }

    if (tool == QLatin1String("auto_cut_to_beat")) {
        QStringList clips;
        for (const QJsonValue &v : args.value(QStringLiteral("clips")).toArray())
            clips.append(v.toString());
        const QVariantMap result = m_controller->autoCutToBeat(
            argString(args, QStringLiteral("music")), clips,
            jsonInt(args.value(QStringLiteral("beats_per_cut")), 2),
            jsonBool(args.value(QStringLiteral("from_playhead"))),
            !args.contains(QStringLiteral("sync_downbeats")) || jsonBool(args.value(QStringLiteral("sync_downbeats"))));
        if (result.contains(QStringLiteral("error")))
            return opFailure(result);
        QJsonArray placed;
        for (const QVariant &v : result.value(QStringLiteral("placed")).toList()) {
            const QVariantMap m = v.toMap();
            placed.append(QJsonObject{{QStringLiteral("clip"), m.value(QStringLiteral("clip")).toString()},
                                      {QStringLiteral("start"), m.value(QStringLiteral("start")).toDouble()},
                                      {QStringLiteral("duration"), m.value(QStringLiteral("duration")).toDouble()}});
        }
        return ok({{QStringLiteral("placed"), placed},
                   {QStringLiteral("track"), result.value(QStringLiteral("track")).toInt()},
                   {QStringLiteral("bpm"), result.value(QStringLiteral("bpm")).toDouble()},
                   {QStringLiteral("short"), result.value(QStringLiteral("short")).toInt()},
                   {QStringLiteral("unused"), result.value(QStringLiteral("unused")).toInt()}});
    }

    if (tool == QLatin1String("get_camera_state"))
        return opGetCameraState(args);
    if (tool == QLatin1String("reset_camera"))
        return opResetCamera(args);
    if (tool == QLatin1String("camera_look_at"))
        return opCameraLookAt(args);
    if (tool == QLatin1String("camera_move"))
        return opCameraMove(args);

    // --- scene ---
    if (tool == QLatin1String("detect_scenes")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        return m_controller->mcp()->detectScenes(
            ref.track, ref.clip, jsonNumber(args.value(QStringLiteral("threshold")), 0.0),
            jsonNumber(args.value(QStringLiteral("min_scene")), 0.0),
            jsonBool(args.value(QStringLiteral("with_objects"))));
    }

    if (tool == QLatin1String("list_scenes") || tool == QLatin1String("describe_clip")) {
        int track = -1;
        int clipIndex = -1;
        if (args.contains(QStringLiteral("clip")) || args.contains(QStringLiteral("track"))
            || args.contains(QStringLiteral("index"))) {
            const ClipRef ref = resolveClip(args);
            if (!ref.valid())
                return clipRefError(args);
            track = ref.track;
            clipIndex = ref.clip;
        }
        if (tool == QLatin1String("describe_clip"))
            return m_controller->mcp()->describeClip(int(jsonNumber(args.value(QStringLiteral("top")), 5)), track, clipIndex);
        return m_controller->mcp()->listScenes(
            argString(args, QStringLiteral("label")),
            jsonNumber(args.value(QStringLiteral("min_score")), 0.0),
            argString(args, QStringLiteral("sort")),
            int(jsonNumber(args.value(QStringLiteral("limit")), 200)), track, clipIndex);
    }

    if (tool == QLatin1String("find_scenes")) {
        return m_controller->mcp()->findScenes(
            argString(args, QStringLiteral("label")),
            jsonNumber(args.value(QStringLiteral("min_score")), 0.0),
            args.contains(QStringLiteral("track"))
                ? int(jsonNumber(args.value(QStringLiteral("track")), -1))
                : -1,
            int(jsonNumber(args.value(QStringLiteral("limit")), 50)));
    }

    if (tool == QLatin1String("split_on_scenes"))
        return opSplitOnScenes(args);

    if (tool == QLatin1String("bookmark_scenes")) {
        const int added = m_controller->scenes()->bookmarkScenes(
            jsonNumber(args.value(QStringLiteral("min_score")), 0.0),
            argString(args, QStringLiteral("label")),
            args.contains(QStringLiteral("prefix"))
                ? argString(args, QStringLiteral("prefix"))
                : QStringLiteral("Scene"));
        if (added == 0) {
            return err("not_found",
                       QStringLiteral("No scene analysis to mark — call detect_scenes first"));
        }
        QJsonArray at;
        for (double t : m_controller->scenes()->cutTimes(
                 jsonNumber(args.value(QStringLiteral("min_score")), 0.0),
                 argString(args, QStringLiteral("label")))) {
            at.append(t);
        }
        return ok({{QStringLiteral("added"), added}, {QStringLiteral("at"), at}});
    }

    if (tool == QLatin1String("ai_capabilities"))
        return m_controller->mcp()->aiCapabilities();

    if (tool == QLatin1String("set_volume")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!args.contains(QStringLiteral("value")))
            return err("bad_args", QStringLiteral("value required"));
        const bool atGiven = args.contains(QStringLiteral("at"));
        return m_controller->mcp()->setClipVolume(
            ref.track, ref.clip, jsonNumber(args.value(QStringLiteral("value")), 1.0), atGiven,
            jsonNumber(args.value(QStringLiteral("at")), 0.0));
    }

    // --- ui ---
    if (tool == QLatin1String("set_ui_preferences")) {
        // Checked first, so a bad size changes nothing.
        const int proxySize = jsonInt(args.value(QStringLiteral("proxySize")), 0);
        if (args.contains(QStringLiteral("proxySize")) && proxySize != 360 && proxySize != 540
            && proxySize != 720 && proxySize != 1080)
            return err("bad_args", QStringLiteral("proxySize must be 360, 540, 720 or 1080"));
        // Same checks as the Settings page; nothing changes unless all of them pass.
        PreferencesController *prefs = m_controller->preferences();
        const bool hasLocation = args.contains(QStringLiteral("proxyLocation"));
        const bool hasFolder = args.contains(QStringLiteral("proxyFolder"));
        const QString location = args.value(QStringLiteral("proxyLocation")).toString();
        if (hasLocation && !drift::proxyLocationFromString(location))
            return err("bad_args", QStringLiteral("proxyLocation must be beside, cache or folder"));
        if (hasFolder && !args.value(QStringLiteral("proxyFolder")).isString())
            return err("bad_args", QStringLiteral("proxyFolder must be a folder path"));
        if ((hasFolder || (hasLocation && location == QLatin1String("folder")))
            && !PreferencesController::proxyFolderSupported())
            return err("unsupported", QStringLiteral("A proxy folder isn't supported on this device"));
        if (hasLocation && location == QLatin1String("folder") && !hasFolder && prefs->proxyFolder().isEmpty())
            return err("bad_args", QStringLiteral("Set proxyFolder first"));
        if (hasFolder) {
            // Validated by setProxyFolder itself; an invalid folder changes nothing, but earlier
            // keys in this call must not have been applied yet, so it runs before them.
            if (const QString reason = prefs->setProxyFolder(args.value(QStringLiteral("proxyFolder")).toString());
                !reason.isEmpty())
                return err("bad_args", reason);
        }
        if (hasLocation)
            prefs->setProxyLocation(location);
        if (args.contains(QStringLiteral("autoKey")))
            m_controller->setAutoKeyEnabled(jsonBool(args.value(QStringLiteral("autoKey"))));
        if (args.contains(QStringLiteral("mediaGrid")))
            m_controller->setMediaGridMode(jsonBool(args.value(QStringLiteral("mediaGrid"))));
        if (args.contains(QStringLiteral("reopenLastProject")))
            m_controller->preferences()->setReopenLastProject(jsonBool(args.value(QStringLiteral("reopenLastProject"))));
        if (args.contains(QStringLiteral("followSystem")) && jsonBool(args.value(QStringLiteral("followSystem"))))
            m_controller->preferences()->clearDarkModePreference();
        if (args.contains(QStringLiteral("agentNotifications")))
            m_controller->preferences()->setAgentNotifications(args.value(QStringLiteral("agentNotifications")).toString());
        if (args.contains(QStringLiteral("proxySuggestion")))
            m_controller->preferences()->setProxySuggestion(args.value(QStringLiteral("proxySuggestion")).toString());
        if (args.contains(QStringLiteral("useProxies")))
            m_controller->playback()->setUseProxies(jsonBool(args.value(QStringLiteral("useProxies"))));
        if (args.contains(QStringLiteral("proxySize")))
            m_controller->playback()->setProxySize(proxySize);
        return ok({
            {QStringLiteral("useProxies"), m_controller->playback()->useProxies()},
            {QStringLiteral("proxySize"), m_controller->playback()->proxySize()},
            {QStringLiteral("proxyLocation"), m_controller->preferences()->proxyLocation()},
            {QStringLiteral("proxyFolder"), m_controller->preferences()->proxyFolder()},
            {QStringLiteral("agentNotifications"), m_controller->preferences()->agentNotifications()},
            {QStringLiteral("proxySuggestion"), m_controller->preferences()->proxySuggestion()},
            {QStringLiteral("autoKey"), m_controller->autoKeyEnabled()},
            {QStringLiteral("mediaGrid"), m_controller->mediaGridMode()},
            {QStringLiteral("reopenLastProject"), m_controller->preferences()->reopenLastProject()},
            {QStringLiteral("theme"),
             QJsonObject{{QStringLiteral("overridden"), m_controller->preferences()->darkModeOverridden()},
                         {QStringLiteral("dark"), m_controller->preferences()->darkModePreferred()}}},
        });
    }

    if (tool == QLatin1String("set_preview_view")) {
        PreviewController *preview = m_controller->preview();
        const QString mode = args.value(QStringLiteral("mode")).toString();
        if (args.contains(QStringLiteral("mode")) && mode != QLatin1String("2d") && mode != QLatin1String("3d"))
            return err("bad_args", QStringLiteral("mode must be 2d or 3d"));
        const QString axis = args.value(QStringLiteral("axis")).toString();
        static const QStringList axes = {QStringLiteral("front"), QStringLiteral("back"), QStringLiteral("left"),
                                         QStringLiteral("right"), QStringLiteral("top"), QStringLiteral("bottom")};
        if (args.contains(QStringLiteral("axis")) && !axes.contains(axis))
            return err("bad_args", QStringLiteral("axis must be one of %1").arg(axes.join(QLatin1Char('|'))));
        auto pair = [&](const char *key, double out[2]) {
            const QJsonValue v = args.value(QLatin1String(key));
            if (v.isUndefined())
                return 0;
            const QJsonArray a = v.toArray();
            if (a.size() != 2 || !a.at(0).isDouble() || !a.at(1).isDouble())
                return -1;
            out[0] = a.at(0).toDouble();
            out[1] = a.at(1).toDouble();
            return 1;
        };
        double orbit[2] = {}, pan[2] = {};
        const int hasOrbit = pair("orbit", orbit);
        const int hasPan = pair("pan", pan);
        if (hasOrbit < 0 || hasPan < 0)
            return err("bad_args", QStringLiteral("%1 must be [dx, dy] numbers")
                                       .arg(hasOrbit < 0 ? QStringLiteral("orbit") : QStringLiteral("pan")));
        if (args.contains(QStringLiteral("dolly")) && !args.value(QStringLiteral("dolly")).isDouble())
            return err("bad_args", QStringLiteral("dolly must be a number"));
        if (args.contains(QStringLiteral("fov")) && !args.value(QStringLiteral("fov")).isDouble())
            return err("bad_args", QStringLiteral("fov must be a number"));
        const QString orientation = args.value(QStringLiteral("orientation")).toString();
        if (args.contains(QStringLiteral("orientation")) && orientation != QLatin1String("world")
            && orientation != QLatin1String("local") && orientation != QLatin1String("view"))
            return err("bad_args", QStringLiteral("orientation must be world|local|view"));

        if (mode == QLatin1String("3d"))
            preview->requestViewport3d();
        preview->placeView();
        if (jsonBool(args.value(QStringLiteral("reset"))))
            preview->resetView();
        if (args.contains(QStringLiteral("axis")))
            preview->setAxisView(axis);
        if (args.contains(QStringLiteral("ortho")))
            preview->setOrthographic(jsonBool(args.value(QStringLiteral("ortho"))));
        if (args.contains(QStringLiteral("fov")))
            preview->setEditorFov(args.value(QStringLiteral("fov")).toDouble());
        if (args.contains(QStringLiteral("orientation")))
            preview->setGizmoOrientation(orientation);
        if (jsonBool(args.value(QStringLiteral("frame_selection"))))
            preview->frameSelection();
        if (jsonBool(args.value(QStringLiteral("frame_all"))))
            preview->frameAll();
        if (hasOrbit > 0)
            preview->orbit(orbit[0], orbit[1]);
        if (hasPan > 0)
            preview->pan(pan[0], pan[1]);
        if (args.contains(QStringLiteral("dolly")))
            preview->dolly(args.value(QStringLiteral("dolly")).toDouble());
        if (args.contains(QStringLiteral("look_through"))
            && jsonBool(args.value(QStringLiteral("look_through"))) != preview->lookThrough())
            preview->toggleLookThrough();

        const drift::EditorView3d view = preview->currentView();
        const QVector3D eye = drift::editorViewEye(view);
        return ok({
            {QStringLiteral("mode"), preview->viewport3dOpen() ? QStringLiteral("3d") : QStringLiteral("2d")},
            {QStringLiteral("look_through"), view.lookThrough},
            {QStringLiteral("target"), QJsonArray{view.target.x(), view.target.y(), view.target.z()}},
            {QStringLiteral("yaw"), view.yaw},
            {QStringLiteral("pitch"), view.pitch},
            {QStringLiteral("distance"), view.distance},
            {QStringLiteral("fov"), view.fovY},
            {QStringLiteral("ortho"), view.ortho},
            {QStringLiteral("orientation"), preview->gizmoOrientation()},
            {QStringLiteral("eye"), QJsonArray{eye.x(), eye.y(), eye.z()}},
        });
    }

    if (tool == QLatin1String("list_history"))
        return m_controller->mcp()->listHistory(qBound(1, jsonInt(args.value(QStringLiteral("limit")), 20), 10000));

    if (tool == QLatin1String("undo_to")) {
        const QString hash = argString(args, QStringLiteral("hash"));
        if (!hash.isEmpty())
            return historyJumpJson(m_controller->jumpToHistory(-1, hash));
        if (!args.contains(QStringLiteral("index")))
            return err("bad_args", QStringLiteral("index or hash required"));
        return historyJumpJson(m_controller->jumpToHistory(jsonInt(args.value(QStringLiteral("index")), -1), {}));
    }

    if (tool == QLatin1String("take_snapshot"))
        return historyTakeJson(m_controller->takeSnapshot(argString(args, QStringLiteral("label"))));

    if (tool == QLatin1String("clear_history"))
        return m_controller->mcp()->clearHistory(jsonInt(args.value(QStringLiteral("keep_last")), 0));

    if (tool == QLatin1String("set_history_limit")) {
        // Through the usual helpers: the validator accepts "5" and "true" without converting them.
        std::optional<int> steps;
        if (args.contains(QStringLiteral("steps")))
            steps = jsonInt(args.value(QStringLiteral("steps")), -3);
        std::optional<bool> persist;
        if (args.contains(QStringLiteral("persist")))
            persist = jsonBool(args.value(QStringLiteral("persist")), true);
        return historyLimitJson(m_controller->setHistoryLimit(jsonBool(args.value(QStringLiteral("reset")), false),
                                                              steps, persist));
    }

    if (tool == QLatin1String("history_stats")) {
        const bool size = jsonBool(args.value(QStringLiteral("size")), false);
        QJsonObject reply = gadgetToJson(m_controller->historyStats(size));
        if (!size)
            reply.remove(QStringLiteral("json_bytes"));
        return reply;
    }

    if (tool == QLatin1String("list_snapshots"))
        return historySnapshotListJson(m_controller->listSnapshots());

    if (tool == QLatin1String("restore_snapshot")) {
        const QString hash = argString(args, QStringLiteral("hash"));
        if (hash.isEmpty())
            return err("bad_args", QStringLiteral("hash required"));
        return historyJumpJson(m_controller->restoreSnapshot(hash));
    }

    if (tool == QLatin1String("set_ripple")) {
        if (!args.contains(QStringLiteral("enabled")))
            return err("bad_args", QStringLiteral("enabled required"));
        m_controller->setRippleEnabled(jsonBool(args.value(QStringLiteral("enabled"))));
        return ok({{QStringLiteral("ripple"), m_controller->rippleEnabled()}});
    }

    if (tool == QLatin1String("close_gap")) {
        if (!args.contains(QStringLiteral("track")) || !args.contains(QStringLiteral("at")))
            return err("bad_args", QStringLiteral("track and at required"));
        if (jsonBool(args.value(QStringLiteral("all_tracks")), false)) {
            const int track = jsonInt(args.value(QStringLiteral("track")), -1);
            const double at = jsonNumber(args.value(QStringLiteral("at")), 0.0);
            if (at < 0)
                return err("bad_args", QStringLiteral("at must be >= 0"));
            const AppController::GapCloseResult closed =
                m_controller->closeGapAllTracksAt(track, qRound64(at * 1e6)); // rounded, not truncated
            if (!closed.error.isEmpty())
                return err(closed.error == QLatin1String("No such track") ? "not_found" : "bad_args", closed.error);
            const auto seconds = [](drift::TimeUs us) { return drift::mcpdetail::round3(drift::usToSeconds(us)); };
            QJsonArray movedTracks;
            for (const int t : closed.movedTracks)
                movedTracks.append(t);
            QJsonArray skippedTracks;
            for (const auto &entry : closed.skippedTracks) {
                QJsonObject skip{{QStringLiteral("track"), entry.second.track}, {QStringLiteral("reason"), entry.second.reason}};
                if (!entry.second.blocker.isEmpty())
                    skip.insert(QStringLiteral("blocker"), entry.second.blocker);
                skippedTracks.append(skip);
            }
            QJsonArray moved;
            for (const QString &id : closed.moved) {
                const ClipRef ref = resolveClip(QJsonObject{{QStringLiteral("clip"), id}});
                if (ref.valid())
                    moved.append(QJsonObject{{QStringLiteral("id"), id},
                                             {QStringLiteral("start"),
                                              seconds(m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).timelineStart)}});
            }
            return ok({{QStringLiteral("closed"), QJsonObject{{QStringLiteral("at"), seconds(closed.closed.first().first)},
                                                                {QStringLiteral("width"), seconds(closed.closed.first().second)}}},
                       {QStringLiteral("moved_tracks"), movedTracks},
                       {QStringLiteral("skipped_tracks"), skippedTracks},
                       {QStringLiteral("moved"), moved}});
        }
        m_controller->closeGap(jsonInt(args.value(QStringLiteral("track"))),
                               jsonNumber(args.value(QStringLiteral("at")), 0.0));
        return ok({});
    }

    if (tool == QLatin1String("close_gaps")) {
        if (!args.contains(QStringLiteral("track")))
            return err("bad_args", QStringLiteral("track required"));
        const int track = jsonInt(args.value(QStringLiteral("track")), -1);
        const drift::TimeUs fromUs = drift::secondsToUs(jsonNumber(args.value(QStringLiteral("from")), 0.0));
        const drift::TimeUs toUs = args.contains(QStringLiteral("to"))
                                       ? drift::secondsToUs(jsonNumber(args.value(QStringLiteral("to")), 0.0))
                                       : -1;
        if (fromUs < 0 || (args.contains(QStringLiteral("to")) && toUs < fromUs))
            return err("bad_args", QStringLiteral("from must be >= 0 and to >= from"));
        const bool allTracks = jsonBool(args.value(QStringLiteral("all_tracks")), false);
        const AppController::GapCloseResult closed = m_controller->closeGapsRippled(track, fromUs, toUs, allTracks);
        if (!closed.error.isEmpty())
            return err(closed.error == QLatin1String("No such track") ? "not_found" : "bad_args", closed.error);
        const auto seconds = [](drift::TimeUs us) { return drift::mcpdetail::round3(drift::usToSeconds(us)); };
        QJsonArray closedJson;
        for (const auto &gap : closed.closed)
            closedJson.append(QJsonObject{{QStringLiteral("at"), seconds(gap.first)}, {QStringLiteral("width"), seconds(gap.second)}});
        QJsonArray skippedJson;
        for (const auto &gap : closed.skipped)
            skippedJson.append(QJsonObject{{QStringLiteral("at"), seconds(gap.first.first)},
                                           {QStringLiteral("width"), seconds(gap.first.second)},
                                           {QStringLiteral("blocker"), gap.second}});
        QJsonArray moved;
        for (const QString &id : closed.moved) {
            const ClipRef ref = resolveClip(QJsonObject{{QStringLiteral("clip"), id}});
            if (ref.valid())
                moved.append(QJsonObject{{QStringLiteral("id"), id},
                                         {QStringLiteral("start"),
                                          seconds(m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).timelineStart)}});
        }
        QJsonObject reply{{QStringLiteral("closed"), closedJson}, {QStringLiteral("skipped"), skippedJson}, {QStringLiteral("moved"), moved}};
        if (allTracks) {
            QJsonArray movedTracks;
            for (const int t : closed.movedTracks)
                movedTracks.append(t);
            QJsonArray skippedTracks;
            for (const auto &entry : closed.skippedTracks) {
                QJsonObject skip{{QStringLiteral("track"), entry.second.track},
                                 {QStringLiteral("at"), seconds(entry.first)},
                                 {QStringLiteral("reason"), entry.second.reason}};
                if (!entry.second.blocker.isEmpty())
                    skip.insert(QStringLiteral("blocker"), entry.second.blocker);
                skippedTracks.append(skip);
            }
            reply.insert(QStringLiteral("moved_tracks"), movedTracks);
            reply.insert(QStringLiteral("skipped_tracks"), skippedTracks);
        }
        return ok(reply);
    }

    if (tool == QLatin1String("set_snap")) {
        if (!args.contains(QStringLiteral("enabled")))
            return err("bad_args", QStringLiteral("enabled required"));
        m_controller->setSnapEnabled(jsonBool(args.value(QStringLiteral("enabled"))));
        return ok({{QStringLiteral("snap"), m_controller->snapEnabled()}});
    }

    if (tool == QLatin1String("set_loop_work_area")) {
        if (!args.contains(QStringLiteral("enabled")))
            return err("bad_args", QStringLiteral("enabled required"));
        m_controller->setLoopWorkAreaEnabled(jsonBool(args.value(QStringLiteral("enabled"))));
        return ok({{QStringLiteral("loop"), m_controller->loopWorkAreaEnabled()}});
    }

    if (tool == QLatin1String("select_clips")) {
        const QJsonArray ids = args.value(QStringLiteral("clips")).toArray();
        if (ids.isEmpty())
            return err("bad_args", QStringLiteral("clips required"));
        QList<ClipRefView> pairs;
        for (const QJsonValue &v : ids) {
            const QString id = v.toString().trimmed();
            const QPair<int, int> loc = m_controller->mcp()->locateClip(id);
            if (loc.first < 0)
                return clipRefError(QJsonObject{{QStringLiteral("clip"), id}});
            pairs.append({loc.first, loc.second});
        }
        m_controller->setSelection(pairs);
        return ok({{QStringLiteral("n"), pairs.size()}});
    }

    if (tool == QLatin1String("copy_clip_effects")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        m_controller->copyClipEffectsToClipboard(ref.track, ref.clip);
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("paste_clip_effects")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (!m_controller->clipboardHasEffects())
            return err("bad_args", QStringLiteral("Effect clipboard is empty"));
        m_controller->pasteEffectsFromClipboard(ref.track, ref.clip);
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("set_effect_string_param")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString key = argString(args, QStringLiteral("key"));
        if (key.isEmpty() || !args.contains(QStringLiteral("index")))
            return err("bad_args", QStringLiteral("index and key required"));
        const QString value = argString(args, QStringLiteral("value"));
        const QUrl url = value.isEmpty() ? QUrl() : QUrl::fromLocalFile(localPath(value));
        const int index = jsonInt(args.value(QStringLiteral("index")));
        if (!m_controller->setEffectStringParam(ref.track, ref.clip, index, key, url)) {
            return err("not_found",
                       QStringLiteral("effect %1 has no file parameter '%2' — list_effects({id}) "
                                      "names its parameters and their types")
                           .arg(index)
                           .arg(key));
        }
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("apply_text_preset") || tool == QLatin1String("apply_user_text_preset")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")}, "apply_text_preset"); !wrong.isEmpty())
            return wrong;
        const QString preset = argString(args, QStringLiteral("preset"));
        if (preset.isEmpty())
            return err("bad_args", QStringLiteral("preset required"));
        if (!drift::textStyleForPresetId(preset))
            return unknownTextPresetId(m_controller, preset);
        m_controller->applyTextPreset(ref.track, ref.clip, preset);
        QJsonObject extra{{QStringLiteral("preset"), preset}};
        QJsonArray effects;
        for (const drift::TextPresetEffect &effect : drift::textPresetForId(preset)->effects)
            effects.append(effect.id);
        if (!effects.isEmpty())
            extra.insert(QStringLiteral("effects"), effects);
        return ok(clipFeedback(ref, extra));
    }

    if (tool == QLatin1String("list_caption_styles")) {
        const QList<drift::CaptionStyleCell> styles = m_controller->captions()->styles(
            argString(args, QStringLiteral("chip")).isEmpty() ? QStringLiteral("all") : argString(args, QStringLiteral("chip")),
            argString(args, QStringLiteral("q")));
        return ok({{QStringLiteral("styles"), QJsonArray::fromVariantList(drift::mcp::gadgetListToVariant(styles))}, {QStringLiteral("n"), styles.size()}});
    }

    if (tool == QLatin1String("run_caption_emphasis")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("subtitle")}, "run_caption_emphasis"); !wrong.isEmpty())
            return wrong;
        const int from = args.value(QStringLiteral("from")).toInt(-1);
        const int to = args.value(QStringLiteral("to")).toInt(-1);
        const int changed = m_controller->captions()->runEmphasis(ref.track, ref.clip, from, to,
                                                                  jsonBool(args.value(QStringLiteral("emoji"))));
        return ok(clipFeedback(ref, {{QStringLiteral("changed"), changed}}));
    }

    if (tool == QLatin1String("apply_caption_style")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("subtitle")}, "apply_caption_style"); !wrong.isEmpty())
            return wrong;
        const QString style = argString(args, QStringLiteral("style"));
        if (!style.isEmpty() && !drift::textPresetForId(style))
            return unknownTextPresetId(m_controller, style);
        if (args.contains(QStringLiteral("cues"))) {
            const int changed = m_controller->captions()->applyToCues(
                ref.track, ref.clip, args.value(QStringLiteral("cues")).toArray().toVariantList(), style);
            if (changed == 0)
                return err("bad_args", QStringLiteral("no cue index in range"));
            return ok(clipFeedback(ref, {{QStringLiteral("style"), style}, {QStringLiteral("cues"), changed}}));
        }
        if (!m_controller->captions()->applyStyle(ref.track, ref.clip, style))
            return err("bad_args", QStringLiteral("Could not apply the caption style"));
        return ok(clipFeedback(ref, {{QStringLiteral("style"), style}}));
    }

    if (tool == QLatin1String("list_user_text_presets"))
        return ok({{QStringLiteral("presets"), compactCatalogList(drift::mcp::gadgetListToVariant(m_controller->userTextPresets()))}});

    if (tool == QLatin1String("save_text_preset")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString label = argString(args, QStringLiteral("label"));
        if (label.isEmpty())
            return err("bad_args", QStringLiteral("label required"));
        const QString id = m_controller->saveTextStyleAsPreset(ref.track, ref.clip, label);
        if (id.isEmpty())
            return err("bad_args", QStringLiteral("Could not save text preset"));
        return ok({{QStringLiteral("id"), id}, {QStringLiteral("label"), label}});
    }

    if (tool == QLatin1String("list_user_effect_presets")) {
        QJsonArray presets;
        for (const UserEffectPreset &preset : m_controller->userEffectPresets()) {
            presets.append(QJsonObject{
                {QStringLiteral("id"), preset.id},
                {QStringLiteral("label"), preset.label},
                {QStringLiteral("effectCount"), int(preset.effectCount)},
                {QStringLiteral("audioEffectCount"), int(preset.audioEffectCount)},
                {QStringLiteral("labels"), QJsonArray::fromStringList(preset.labels)},
            });
        }
        return ok({{QStringLiteral("presets"), presets}});
    }

    if (tool == QLatin1String("apply_effect_preset")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString preset = argString(args, QStringLiteral("preset"));
        if (preset.isEmpty())
            return err("bad_args", QStringLiteral("preset required"));
        m_controller->applyEffectPreset(ref.track, ref.clip, preset);
        return ok(clipFeedback(ref, {{QStringLiteral("preset"), preset}}));
    }

    if (tool == QLatin1String("save_effect_preset")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const QString label = argString(args, QStringLiteral("label"));
        if (label.isEmpty())
            return err("bad_args", QStringLiteral("label required"));
        QString id;
        if (args.contains(QStringLiteral("effect_index"))) {
            const int index = jsonInt(args.value(QStringLiteral("effect_index")), -1);
            id = jsonBool(args.value(QStringLiteral("audio")))
                     ? m_controller->saveAudioEffectAsPreset(ref.track, ref.clip, index, label)
                     : m_controller->saveEffectAsPreset(ref.track, ref.clip, index, label);
            if (id.isEmpty())
                return err("bad_args", QStringLiteral("No effect at effect_index %1 on this clip").arg(index));
        } else {
            id = m_controller->saveClipEffectsAsPreset(ref.track, ref.clip, label);
            if (id.isEmpty())
                return err("bad_args", QStringLiteral("Could not save effect preset"));
        }
        return ok({{QStringLiteral("id"), id}, {QStringLiteral("label"), label}});
    }

    if (tool == QLatin1String("rename_effect_preset") || tool == QLatin1String("delete_effect_preset")
        || tool == QLatin1String("export_effect_preset")) {
        const QString preset = argString(args, QStringLiteral("preset"));
        bool found = false;
        for (const UserEffectPreset &item : m_controller->userEffectPresets())
            found = found || item.id == preset;
        if (!found)
            return err("not_found", QStringLiteral("No effect preset \"%1\"; see list_user_effect_presets").arg(preset));
        if (tool == QLatin1String("rename_effect_preset")) {
            const QString label = argString(args, QStringLiteral("label"));
            if (label.isEmpty())
                return err("bad_args", QStringLiteral("label required"));
            if (!m_controller->renameUserEffectPreset(preset, label))
                return err("bad_args", QStringLiteral("Could not rename the preset"));
            return ok({{QStringLiteral("id"), preset}, {QStringLiteral("label"), label}});
        }
        if (tool == QLatin1String("delete_effect_preset")) {
            if (!m_controller->deleteUserEffectPreset(preset))
                return err("bad_args", QStringLiteral("Could not delete the preset"));
            return ok({{QStringLiteral("id"), preset}, {QStringLiteral("deleted"), true}});
        }
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty() || !QDir::isAbsolutePath(path))
            return err("bad_args", QStringLiteral("path must be absolute"));
        if (!m_controller->exportUserEffectPreset(preset, QUrl::fromLocalFile(path)))
            return err("bad_args", QStringLiteral("Could not write %1").arg(path));
        return ok({{QStringLiteral("id"), preset}, {QStringLiteral("path"), path}});
    }

    if (tool == QLatin1String("import_effect_preset")) {
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty() || !QDir::isAbsolutePath(path))
            return err("bad_args", QStringLiteral("path must be absolute"));
        if (!QFileInfo::exists(path))
            return err("not_found", QStringLiteral("%1 does not exist").arg(path));
        QSet<QString> before;
        for (const UserEffectPreset &item : m_controller->userEffectPresets())
            before.insert(item.id);
        if (!m_controller->importUserEffectPreset(QUrl::fromLocalFile(path)))
            return err("bad_args", QStringLiteral("%1 is not an effect preset file").arg(path));
        for (const UserEffectPreset &item : m_controller->userEffectPresets()) {
            if (!before.contains(item.id))
                return ok({{QStringLiteral("id"), item.id}, {QStringLiteral("label"), item.label}});
        }
        return ok({{QStringLiteral("replaced"), true}});
    }

    if (tool == QLatin1String("list_export_presets"))
    {
        QJsonArray presets;
        for (const drift::ExportPreset &preset : m_controller->exportPresets()) {
            presets.append(compactCatalogItem(QVariantMap{{QStringLiteral("id"), preset.id},
                                                          {QStringLiteral("label"), preset.label}}));
        }
        return ok({{QStringLiteral("presets"), presets}});
    }

    if (tool == QLatin1String("export_with_preset")) {
        if (m_controller->exportInProgress() || m_controller->imageExportInProgress())
            return err("export_busy", QStringLiteral("Export already in progress"));
        const QString path = localPath(argString(args, QStringLiteral("path")));
        const QString preset = argString(args, QStringLiteral("preset"));
        if (path.isEmpty() || preset.isEmpty())
            return err("bad_args", QStringLiteral("path and preset required"));
        // The schema's enum has already refused anything but fresh, all or none.
        const QString bakeMode = args.value(QStringLiteral("bakes")).toString(QStringLiteral("fresh"));
        // The preset carries no range (the whole timeline) but does set the output height.
        const ExportScalePreset *scale = Exporter::scalePresetById(preset);
        drift::ExportOptions reviewed;
        reviewed.bakes = bakeMode;
        reviewed.targetHeight = scale ? scale->targetHeight : 0;
        QJsonObject reply = bakeReuseReply(bakeMode, reviewed);
        m_controller->setExportRequestedByAgent(true);
        if (args.contains(QStringLiteral("embed_chapters")) || args.contains(QStringLiteral("embedChapters"))) {
            drift::ExportOptions options = m_controller->exportDefaultSettings();
            if (scale) {
                options.scaleId = scale->id;
                options.targetHeight = scale->targetHeight;
                options.videoBitrateKbps = scale->videoBitrateKbps;
            }
            if (!bakeMode.isEmpty())
                options.bakes = bakeMode;
            options.embedChapters = jsonBool(args.contains(QStringLiteral("embed_chapters"))
                                                 ? args.value(QStringLiteral("embed_chapters"))
                                                 : args.value(QStringLiteral("embedChapters")),
                                             true);
            m_controller->exportWithSettings(QUrl::fromLocalFile(path), options);
        } else {
            m_controller->exportWithPreset(QUrl::fromLocalFile(path), preset, bakeMode);
        }
        m_controller->setExportRequestedByAgent(false);
        reply.insert(QStringLiteral("started"), true);
        reply.insert(QStringLiteral("path"), path);
        reply.insert(QStringLiteral("preset"), preset);
        return ok(reply);
    }

    if (tool == QLatin1String("stabilize_clip")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        if (args.contains(QStringLiteral("smoothing")))
            m_controller->stabilize()->setSmoothing(ref.track, ref.clip,
                                                          jsonInt(args.value(QStringLiteral("smoothing")), 15));
        if (args.contains(QStringLiteral("tripod")))
            m_controller->stabilize()->setTripod(ref.track, ref.clip,
                                                       jsonBool(args.value(QStringLiteral("tripod"))));
        if (args.contains(QStringLiteral("mode")))
            m_controller->stabilize()->setMode(ref.track, ref.clip,
                                                     argString(args, QStringLiteral("mode")));
        m_controller->stabilize()->run(ref.track, ref.clip);
        return ok(clipFeedback(ref, {{QStringLiteral("started"), true}}));
    }

    if (tool == QLatin1String("cancel_stabilize")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        m_controller->stabilize()->cancel(ref.track, ref.clip);
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("remove_stabilize")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const drift::Clip &clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
        if (clip.stabilizeAppliedSmoothing < 0
            || clip.stabilizeAppliedMode != drift::StabilizeMode::Keyframes)
            return err("not_keyframe_stabilized",
                       QStringLiteral("Only keyframe stabilization can be removed; a stabilized "
                                      "video is a bin asset, so point the clip back at the original"));
        m_controller->stabilize()->remove(ref.track, ref.clip);
        return ok(clipFeedback(ref));
    }

    if (tool == QLatin1String("effect_authoring_guide"))
        return authoring::guide(argString(args, QStringLiteral("kind")));
    if (tool == QLatin1String("create_effect"))
        return authoring::create(m_controller, args);
    if (tool == QLatin1String("update_effect"))
        return authoring::update(m_controller, args);
    if (tool == QLatin1String("get_effect_source"))
        return authoring::source(m_controller, args);
    if (tool == QLatin1String("delete_effect"))
        return authoring::remove(m_controller, args);
    if (tool == QLatin1String("export_effect"))
        return authoring::exportPackage(args);
    if (tool == QLatin1String("import_effect"))
        return authoring::importPackage(m_controller, args);

    if (tool == QLatin1String("project_folder_guide"))
        return projectfolder::guide();
    if (tool == QLatin1String("project_lint"))
        return projectfolder::lint(m_controller, args);
    if (tool == QLatin1String("template_render"))
        return projectfolder::renderTemplate(args);

    if (tool == QLatin1String("procedural_authoring_guide"))
        return procedural::guide();
    if (tool == QLatin1String("list_procedurals"))
        return procedural::list();
    if (tool == QLatin1String("create_procedural"))
        return procedural::create(args);
    if (tool == QLatin1String("update_procedural"))
        return procedural::update(args);
    if (tool == QLatin1String("get_procedural_source"))
        return procedural::source(m_controller, args);
    if (tool == QLatin1String("delete_procedural"))
        return procedural::remove(m_controller, args);
    if (tool == QLatin1String("list_generators")) {
        QJsonArray kinds;
        for (const drift::GeneratorKind &kind : drift::generatorKinds()) {
            QJsonArray params;
            for (const drift::EffectParamSpec &spec : kind.parameters) {
                QJsonObject p{{QStringLiteral("key"), spec.key},
                              {QStringLiteral("label"), spec.label},
                              {QStringLiteral("type"), spec.typeName()}};
                if (spec.isColor()) {
                    p.insert(QStringLiteral("default"), spec.defaultColorHex);
                } else if (spec.isVec2()) {
                    p.insert(QStringLiteral("min"), spec.min);
                    p.insert(QStringLiteral("max"), spec.max);
                    p.insert(QStringLiteral("default"), QJsonArray{spec.defaultX, spec.defaultY});
                } else if (spec.isFilePath()) {
                    p.insert(QStringLiteral("default"), spec.defaultString);
                } else {
                    p.insert(QStringLiteral("min"), spec.min);
                    p.insert(QStringLiteral("max"), spec.max);
                    p.insert(QStringLiteral("default"), spec.defaultValue);
                    if (!spec.options.isEmpty())
                        p.insert(QStringLiteral("options"), QJsonArray::fromStringList(spec.options));
                }
                params.append(p);
            }
            kinds.append(QJsonObject{{QStringLiteral("id"), kind.id},
                                     {QStringLiteral("name"), kind.label},
                                     {QStringLiteral("category"), kind.category},
                                     {QStringLiteral("description"), kind.description},
                                     {QStringLiteral("defaultDuration"), kind.defaultDurationSec},
                                     {QStringLiteral("params"), params}});
        }
        QJsonArray presets;
        for (const drift::GeneratorPreset &preset : drift::generatorPresets()) {
            presets.append(QJsonObject{{QStringLiteral("id"), preset.id},
                                       {QStringLiteral("name"), preset.label},
                                       {QStringLiteral("kind"), preset.kindId},
                                       {QStringLiteral("duration"), preset.durationSec}});
        }
        return QJsonObject{{QStringLiteral("generators"), kinds}, {QStringLiteral("presets"), presets}};
    }
    if (tool == QLatin1String("add_generator")) {
        const QString id = argString(args, QStringLiteral("id"));
        if (id.isEmpty())
            return err("bad_args", QStringLiteral("id required - call list_generators"));
        if (!drift::generatorKind(id) && !drift::generatorPreset(id))
            return err("not_found", QStringLiteral("No generator or preset %1 - call list_generators").arg(id));
        const double at = args.contains(QStringLiteral("at"))
                              ? jsonNumber(args.value(QStringLiteral("at")), m_controller->playheadSeconds())
                              : m_controller->playheadSeconds();
        drift::GeneratorClipOptions opts;
        opts.duration = args.value(QStringLiteral("duration")).toVariant().toDouble();
        if (args.contains(QStringLiteral("seed"))) {
            opts.seeded = true;
            opts.seed = args.value(QStringLiteral("seed")).toVariant().toInt();
        }
        opts.name = args.value(QStringLiteral("name")).toVariant().toString();
        const QVariantMap params = args.value(QStringLiteral("params")).toVariant().toMap();
        for (auto it = params.cbegin(); it != params.cend(); ++it)
            opts.params.append(drift::KeyValueEntry{it.key(), it.value()});
        const drift::GeneratorClipResult reply = m_controller->addGeneratorClip(
            id, args.contains(QStringLiteral("track")) ? jsonInt(args.value(QStringLiteral("track")), -1) : -1, at, opts);
        if (!reply.ok)
            return err("bad_args", reply.error);
        QJsonObject out = drift::mcp::gadgetToJson(reply);
        out.remove(QStringLiteral("error"));
        out.insert(QStringLiteral("n"), 1);
        return out;
    }
    if (tool == QLatin1String("set_generator")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        const drift::Clip clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
        if (clip.type != drift::ClipType::Generator)
            return err("type_mismatch", QStringLiteral("clip is not a generator clip"));
        const drift::GeneratorKind *kind = drift::generatorKind(clip.procedural.packageId);
        if (!kind)
            return err("not_found", QStringLiteral("unknown generator kind %1").arg(clip.procedural.packageId));
        const QJsonObject params = args.value(QStringLiteral("params")).toObject();
        for (auto it = params.constBegin(); it != params.constEnd(); ++it) {
            const drift::EffectParamSpec *spec = nullptr;
            for (const drift::EffectParamSpec &candidate : kind->parameters) {
                if (candidate.key == it.key() || it.key().startsWith(candidate.key + QLatin1Char('.'))) {
                    spec = &candidate;
                    break;
                }
            }
            if (!spec)
                return err("bad_args", QStringLiteral("%1 has no param \"%2\" - see list_generators").arg(kind->id, it.key()));
            bool ok = false;
            if (spec->isColor()) {
                ok = m_controller->setProceduralColorParam(ref.track, ref.clip, spec->key, it.value().toString());
            } else if (spec->isVec2()) {
                const bool isX = it.key().endsWith(QLatin1String(".x"));
                const bool isY = it.key().endsWith(QLatin1String(".y"));
                if (!isX && !isY)
                    return err("bad_args", QStringLiteral("%1 is a point: set %1.x and %1.y").arg(spec->key));
                const QMap<QString, QVariant> &stored = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).procedural.parameters;
                const double x = isX ? it.value().toDouble() : stored.value(spec->key + QLatin1String(".x"), spec->defaultX).toDouble();
                const double y = isY ? it.value().toDouble() : stored.value(spec->key + QLatin1String(".y"), spec->defaultY).toDouble();
                ok = m_controller->setProceduralVec2Param(ref.track, ref.clip, spec->key, x, y);
            } else if (spec->isFilePath()) {
                ok = m_controller->setProceduralTextParam(ref.track, ref.clip, spec->key, it.value().toString());
            } else {
                const double v = it.value().isBool() ? (it.value().toBool() ? 1.0 : 0.0) : it.value().toDouble();
                ok = m_controller->setProceduralParam(ref.track, ref.clip, spec->key, v);
            }
            if (!ok)
                return err("bad_args", QStringLiteral("could not set %1").arg(it.key()));
        }
        if (args.contains(QStringLiteral("seed")))
            m_controller->setProceduralSeed(ref.track, ref.clip, jsonInt(args.value(QStringLiteral("seed"))));
        return QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("n"), 1}};
    }
    if (tool == QLatin1String("list_text_scripts")) {
        QJsonArray list;
        for (const drift::TextScriptPreset &preset : drift::textScriptPresets()) {
            list.append(QJsonObject{{QStringLiteral("id"), preset.id},
                                    {QStringLiteral("name"), preset.label},
                                    {QStringLiteral("script"), preset.script}});
        }
        return QJsonObject{{QStringLiteral("presets"), list}};
    }
    if (tool == QLatin1String("set_text_script")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        QString script = args.value(QStringLiteral("script")).toString();
        const QString presetId = argString(args, QStringLiteral("preset"));
        if (!presetId.isEmpty()) {
            const drift::TextScriptPreset *preset = drift::textScriptPreset(presetId);
            if (!preset)
                return err("not_found", QStringLiteral("No text script preset %1 - call list_text_scripts").arg(presetId));
            script = preset->script;
        }
        if (!args.contains(QStringLiteral("script")) && presetId.isEmpty())
            return err("bad_args", QStringLiteral("script or preset required (an empty script switches scripting off)"));
        if (!m_controller->setTextScript(ref.track, ref.clip, script))
            return err("type_mismatch", QStringLiteral("clip is not a text clip"));
        const drift::TextScriptStatusView status = m_controller->textScriptStatus(ref.track, ref.clip);
        QJsonObject out{{QStringLiteral("ok"), status.error.isEmpty()},
                        {QStringLiteral("n"), 1},
                        {QStringLiteral("text"), status.text}};
        if (!status.error.isEmpty())
            out.insert(QStringLiteral("error"), status.error);
        return out;
    }
    if (tool == QLatin1String("add_procedural"))
        return procedural::add(m_controller, args);
    if (tool == QLatin1String("evaluate_procedural")) {
        const bool byClip = args.contains(QStringLiteral("clip"))
            || (args.contains(QStringLiteral("track")) && args.contains(QStringLiteral("index")));
        if (!byClip)
            return procedural::evaluate(m_controller, args, nullptr);
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        return procedural::evaluate(m_controller, args, &m_controller->project()->tracks().at(ref.track).clips.at(ref.clip));
    }

    if (tool == QLatin1String("list_themes")) {
        ThemeManager *themes = ThemeManager::shared();
        QJsonArray list;
        for (const ThemePickerEntry &row : themes->themes()) {
            list.append(QJsonObject{
                {QStringLiteral("id"), row.id},
                {QStringLiteral("name"), row.name},
                {QStringLiteral("variant"), row.variant},
                {QStringLiteral("builtIn"), row.builtIn},
                {QStringLiteral("hasVariants"), row.hasVariants},
                {QStringLiteral("hasOverrides"), row.hasOverrides},
            });
        }
        QJsonObject result{{QStringLiteral("themes"), list},
                           {QStringLiteral("selection"), themes->selection()},
                           {QStringLiteral("current"), themes->currentTheme()},
                           {QStringLiteral("schemaVersion"), ThemeManager::kSchemaVersion},
                           {QStringLiteral("themesFolder"), themes->themesFolderUrl().toLocalFile()}};
        if (!themes->lastWarning().isEmpty())
            result.insert(QStringLiteral("warning"), themes->lastWarning());
        return ok(result);
    }

    if (tool == QLatin1String("export_theme")) {
        ThemeManager *themes = ThemeManager::shared();
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty() || !QDir::isAbsolutePath(path))
            return err("bad_args", QStringLiteral("path must be absolute"));
        const QString name = argString(args, QStringLiteral("name"));
        if (name.isEmpty())
            return err("bad_args", QStringLiteral("name required"));
        QString source = argString(args, QStringLiteral("theme"));
        if (source.isEmpty())
            source = themes->currentTheme();
        const QString mode = argString(args, QStringLiteral("mode"));
        if (!mode.isEmpty() && mode != QLatin1String("copy") && mode != QLatin1String("starter"))
            return err("bad_args", QStringLiteral("mode must be copy or starter"));
        if (mode == QLatin1String("starter") && name == source)
            return err("bad_args", QStringLiteral("A starter cannot extend itself; use mode copy to edit "
                                                  "an installed theme under the same name"));
        const auto templ = themes->themeTemplate(source, name, mode == QLatin1String("starter"));
        if (!templ)
            return err("bad_args", templ.error().isEmpty() ? QStringLiteral("Could not read theme \"%1\"").arg(source) : templ.error());
        const QByteArray &bytes = *templ;
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(bytes) != bytes.size())
            return err("bad_args", QStringLiteral("Could not write %1").arg(path));
        return ok({{QStringLiteral("path"), path},
                   {QStringLiteral("name"), name},
                   {QStringLiteral("from"), source},
                   {QStringLiteral("mode"), mode.isEmpty() ? QStringLiteral("copy") : mode}});
    }

    if (tool == QLatin1String("import_theme")) {
        ThemeManager *themes = ThemeManager::shared();
        const QString path = localPath(argString(args, QStringLiteral("path")));
        if (path.isEmpty() || !QDir::isAbsolutePath(path))
            return err("bad_args", QStringLiteral("path must be absolute"));
        if (!QFileInfo::exists(path))
            return err("not_found", QStringLiteral("%1 does not exist").arg(path));
        const bool replace = jsonBool(args.value(QStringLiteral("replace")));
        const QString id = themes->importTheme(QUrl::fromLocalFile(path), replace);
        if (id.isEmpty()) {
            const QString detail = themes->lastError();
            return err(detail.contains(QLatin1String("already installed")) ? "exists" : "bad_args", detail);
        }
        QJsonObject result{{QStringLiteral("id"), id}};
        if (jsonBool(args.value(QStringLiteral("select")))) {
            if (!themes->select(id))
                return err("bad_args", themes->lastError());
            result.insert(QStringLiteral("selected"), true);
        }
        if (themes->currentTheme() == id && !themes->lastWarning().isEmpty())
            result.insert(QStringLiteral("warning"), themes->lastWarning());
        return ok(result);
    }

    if (tool == QLatin1String("select_theme")) {
        ThemeManager *themes = ThemeManager::shared();
        const QString theme = argString(args, QStringLiteral("theme"));
        if (theme.isEmpty())
            return err("bad_args", QStringLiteral("theme required"));
        if (!themes->select(theme))
            return err("not_found", themes->lastError());
        QJsonObject result{{QStringLiteral("selection"), themes->selection()},
                           {QStringLiteral("current"), themes->currentTheme()}};
        if (!themes->lastWarning().isEmpty())
            result.insert(QStringLiteral("warning"), themes->lastWarning());
        return ok(result);
    }

    if (tool == QLatin1String("list_addons"))
        return m_controller->mcp()->listAddons();

    if (tool == QLatin1String("install_addon"))
        return m_controller->mcp()->installAddon(argString(args, QStringLiteral("id")));

    if (tool == QLatin1String("install_addons")) {
        QStringList ids;
        for (const QJsonValue &v : args.value(QStringLiteral("ids")).toArray())
            ids.append(v.toString());
        return m_controller->mcp()->installAddons(ids);
    }

    if (tool == QLatin1String("addon_details"))
        return m_controller->mcp()->addonDetails(argString(args, QStringLiteral("id")));

    if (tool == QLatin1String("cancel_addon_install"))
        return m_controller->mcp()->cancelAddonInstall(argString(args, QStringLiteral("id")));

    if (tool == QLatin1String("set_acceleration"))
        return m_controller->mcp()->setAcceleration(argString(args, QStringLiteral("variant")));

    if (tool == QLatin1String("list_face_track")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        return m_controller->mcp()->listFaceTrack(ref.track, ref.clip);
    }

    if (tool == QLatin1String("auto_reframe")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        double aspect = jsonNumber(args.value(QStringLiteral("aspect")), 0.0);
        if (aspect <= 0.01) {
            const double h = jsonNumber(args.value(QStringLiteral("height")), 0.0);
            if (h > 0.0)
                aspect = jsonNumber(args.value(QStringLiteral("width")), 0.0) / h;
        }
        const QString mode = args.contains(QStringLiteral("mode"))
                                 ? argString(args, QStringLiteral("mode"))
                                 : QStringLiteral("face");
        const QVariantMap result = m_controller->autoReframeClip(ref.track, ref.clip, aspect, mode);
        if (result.contains(QStringLiteral("error")))
            return opFailure(result);
        return ok(QJsonObject::fromVariantMap(result));
    }

    if (tool == QLatin1String("set_scene_threshold")) {
        if (!args.contains(QStringLiteral("threshold")))
            return err("bad_args", QStringLiteral("threshold required"));
        m_controller->scenes()->setThreshold(jsonNumber(args.value(QStringLiteral("threshold")), 0.0));
        return ok({{QStringLiteral("threshold"), jsonNumber(args.value(QStringLiteral("threshold")), 0.0)}});
    }

    if (tool == QLatin1String("clear_scenes")) {
        m_controller->scenes()->clear();
        return ok({});
    }

    if (tool == QLatin1String("cancel_scene_detection")) {
        m_controller->scenes()->cancel();
        return ok({});
    }

    if (tool == QLatin1String("clear_beat_analysis")) {
        m_controller->clearBeatAnalysis();
        return ok({});
    }

    if (tool == QLatin1String("detect_silence")) {
        const ClipRef ref = resolveClip(args);
        const QString method = argString(args, QStringLiteral("method")).isEmpty()
                                   ? QStringLiteral("energy")
                                   : argString(args, QStringLiteral("method"));
        const double threshold =
            jsonNumber(args.value(QStringLiteral("threshold")), method == QLatin1String("vad") ? 0.5 : 0.02);
        const double minDuration = jsonNumber(args.value(QStringLiteral("min_duration")), 0.35);
        const double padding = jsonNumber(args.value(QStringLiteral("padding")), 0.08);
        if (ref.valid()) {
            return m_controller->mcp()->detectSilence(ref.track, ref.clip, 0, 0, threshold, minDuration,
                                                  padding, method);
        }
        if (!args.contains(QStringLiteral("start")) || !args.contains(QStringLiteral("duration")))
            return err("bad_args", QStringLiteral("clip, or start+duration, required"));
        return m_controller->mcp()->detectSilence(-1, -1,
                                              jsonNumber(args.value(QStringLiteral("start")), 0.0),
                                              jsonNumber(args.value(QStringLiteral("duration")), 0.0),
                                              threshold, minDuration, padding, method);
    }

    if (tool == QLatin1String("remove_silence")) {
        const ClipRef ref = resolveClip(args);
        const QString method = argString(args, QStringLiteral("method")).isEmpty()
                                   ? QStringLiteral("energy")
                                   : argString(args, QStringLiteral("method"));
        const double threshold =
            jsonNumber(args.value(QStringLiteral("threshold")), method == QLatin1String("vad") ? 0.5 : 0.02);
        const double minDuration = jsonNumber(args.value(QStringLiteral("min_duration")), 0.35);
        const double padding = jsonNumber(args.value(QStringLiteral("padding")), 0.08);
        const double declick = jsonNumber(args.value(QStringLiteral("declick")), 0.03);
        if (ref.valid())
            return m_controller->mcp()->removeSilence(ref.track, ref.clip, threshold, minDuration, padding,
                                                  declick, method);
        if (!args.contains(QStringLiteral("track")))
            return err("bad_args", QStringLiteral("clip or track required"));
        return m_controller->mcp()->removeSilence(jsonInt(args.value(QStringLiteral("track"))), -1,
                                              threshold, minDuration, padding, declick, method);
    }

    if (tool == QLatin1String("audio_measure") || tool == QLatin1String("audio_events")
        || tool == QLatin1String("audio_sync") || tool == QLatin1String("audio_sheet")
        || tool == QLatin1String("audio_tag") || tool == QLatin1String("audio_find")
        || tool == QLatin1String("audio_rank") || tool == QLatin1String("audio_presence")) {
        McpController::AudioRequest req;
        req.start = jsonNumber(args.value(QStringLiteral("start")), 0.0);
        req.duration = jsonNumber(args.value(QStringLiteral("duration")), 0.0);
        req.curve = jsonBool(args.value(QStringLiteral("curve")));
        req.limit = jsonInt(args.value(QStringLiteral("limit")), 200);
        req.minProminence = jsonNumber(args.value(QStringLiteral("min_prominence_db")), 0.0);
        req.toleranceMs = jsonNumber(args.value(QStringLiteral("tolerance_ms")), 40.0);
        req.width = jsonInt(args.value(QStringLiteral("width")), 2000);
        req.frames = jsonBool(args.value(QStringLiteral("frames")), true);
        req.toPath = argString(args, QStringLiteral("return")) == QLatin1String("path");
        req.tags = jsonBool(args.value(QStringLiteral("tags")), true);
        req.term = argString(args, QStringLiteral("term"));
        req.top = jsonInt(args.value(QStringLiteral("top")), 5);
        req.tagLimit = jsonInt(args.value(QStringLiteral("limit")), 20);
        req.sections = jsonBool(args.value(QStringLiteral("sections")), true);
        if (args.contains(QStringLiteral("at"))) {
            req.hasAt = true;
            for (const QJsonValue &v : args.value(QStringLiteral("at")).toArray())
                req.at.append(jsonNumber(v, 0.0));
        }
        if (args.contains(QStringLiteral("clip")) || args.contains(QStringLiteral("index"))
            || (args.contains(QStringLiteral("track")) && !args.contains(QStringLiteral("asset")))) {
            const ClipRef ref = resolveClip(args);
            if (!ref.valid())
                return clipRefError(args);
            req.mode = QStringLiteral("clip");
            req.track = ref.track;
            req.clip = ref.clip;
        } else if (args.contains(QStringLiteral("asset"))) {
            const int index = resolveAsset(args.value(QStringLiteral("asset")));
            if (index < 0)
                return err("not_found", QStringLiteral("Unknown asset"));
            AssetLibrary *lib = m_controller->assetLibrary();
            req.mode = QStringLiteral("asset");
            req.assetId = lib ? lib->assetIdAt(index) : QString();
        }
        if (tool == QLatin1String("audio_rank")) {
            AssetLibrary *lib = m_controller->assetLibrary();
            for (const QJsonValue &v : args.value(QStringLiteral("assets")).toArray()) {
                const int index = resolveAsset(v);
                if (index < 0)
                    return err("not_found", QStringLiteral("Unknown asset: %1").arg(v.toVariant().toString()));
                req.assetIds.append(lib ? lib->assetIdAt(index) : QString());
            }
            return m_controller->mcp()->audioRank(req);
        }
        McpController *mcp = m_controller->mcp();
        if (tool == QLatin1String("audio_tag"))
            return mcp->audioTag(req);
        if (tool == QLatin1String("audio_find"))
            return mcp->audioFind(req);
        if (tool == QLatin1String("audio_presence"))
            return mcp->audioPresence(req);
        if (tool == QLatin1String("audio_measure"))
            return mcp->audioMeasure(req);
        if (tool == QLatin1String("audio_events"))
            return mcp->audioEvents(req);
        if (tool == QLatin1String("audio_sync"))
            return mcp->audioSync(req);
        return mcp->audioSheet(req);
    }

    if (tool == QLatin1String("analyze_loudness")) {
        const ClipRef ref = resolveClip(args);
        if (ref.valid())
            return m_controller->mcp()->analyzeLoudness(ref.track, ref.clip, 0, 0);
        if (!args.contains(QStringLiteral("start")) || !args.contains(QStringLiteral("duration")))
            return err("bad_args", QStringLiteral("clip, or start+duration, required"));
        return m_controller->mcp()->analyzeLoudness(-1, -1,
                                                jsonNumber(args.value(QStringLiteral("start")), 0.0),
                                                jsonNumber(args.value(QStringLiteral("duration")), 0.0));
    }

    if (tool == QLatin1String("normalize_volume")) {
        const ClipRef ref = resolveClip(args);
        if (!ref.valid())
            return clipRefError(args);
        return m_controller->mcp()->normalizeVolume(
            ref.track, ref.clip, jsonNumber(args.value(QStringLiteral("target_lufs")), -16.0));
    }

    if (tool == QLatin1String("duck_under")) {
        const ClipRef music = resolveClip(args);
        if (!music.valid())
            return err("not_found", QStringLiteral("Unknown music clip"));
        QStringList overClips;
        for (const QJsonValue &v : args.value(QStringLiteral("over_clips")).toArray())
            overClips.append(v.toString().trimmed());
        const int overTrack = args.contains(QStringLiteral("over_track"))
                                  ? jsonInt(args.value(QStringLiteral("over_track")))
                                  : -1;
        drift::DuckSettings settings;
        const double amount = qBound(0.0, jsonNumber(args.value(QStringLiteral("amount")), 0.3), 1.0);
        settings.reduceDb = args.contains(QStringLiteral("reduce_db"))
                                ? qMin(0.0, jsonNumber(args.value(QStringLiteral("reduce_db")), -12.0))
                                : (amount > 0.0 ? 20.0 * std::log10(amount) : -120.0);
        settings.attackSeconds = jsonNumber(args.value(QStringLiteral("attack")), 0.12);
        settings.releaseSeconds = jsonNumber(args.value(QStringLiteral("release")), 0.25);
        settings.holdSeconds = jsonNumber(args.value(QStringLiteral("hold")), 0.5);
        return m_controller->mcp()->duckUnder(
            music.track, music.clip, overTrack, overClips, settings,
            jsonNumber(args.value(QStringLiteral("sensitivity")), 0.5),
            args.value(QStringLiteral("method")).toString(QStringLiteral("auto")));
    }

    if (tool == QLatin1String("setup_multicam")) {
        if (!m_controller->beginMulticamSession())
            return err("bad_args",
                       QStringLiteral("Need two video clips on different tracks, or two video assets"));
        if (m_controller->multicamAngles().size() < 2)
            m_controller->setUpMulticamFromAssets();
        if (!m_controller->multicamActive() || m_controller->multicamAngles().size() < 2) {
            return err("bad_args",
                       QStringLiteral("Need two video clips on different tracks, or two video assets"));
        }
        return ok({{QStringLiteral("active"), true},
                   {QStringLiteral("angles"),
                    QJsonArray::fromVariantList(drift::mcp::gadgetListToVariant(m_controller->multicamAngles()))}});
    }

    if (tool == QLatin1String("switch_angle")) {
        if (!args.contains(QStringLiteral("angle")))
            return err("bad_args", QStringLiteral("angle required"));
        m_controller->switchMulticamAngle(jsonInt(args.value(QStringLiteral("angle"))));
        return ok({{QStringLiteral("angle"), m_controller->multicamActiveAngle()}});
    }

    if (tool == QLatin1String("end_multicam")) {
        m_controller->endMulticamSession();
        return ok({{QStringLiteral("active"), m_controller->multicamActive()}});
    }

    if (tool == QLatin1String("save_multicam_separate")) {
        m_controller->saveMulticamAsSeparateTracks();
        return ok({{QStringLiteral("active"), m_controller->multicamActive()}});
    }

    if (tool == QLatin1String("save_multicam_combined")) {
        m_controller->saveMulticamCombined();
        return ok({{QStringLiteral("active"), m_controller->multicamActive()}});
    }

    if (tool.startsWith(QLatin1String("market_"))) {
        const McpMarketContext &market = m_controller->marketplace();
        if (tool == QLatin1String("market_status"))
            return marketStatus(market, args);
        if (tool == QLatin1String("market_search"))
            return marketSearch(market, args);
        if (tool == QLatin1String("market_item"))
            return marketItem(market, args);
        if (tool == QLatin1String("market_resolve"))
            return marketResolve(market, args);
        if (tool == QLatin1String("market_preview"))
            return marketPreview(market, args);
        if (tool == QLatin1String("market_downloads"))
            return marketDownloads(market, args);
        if (tool == QLatin1String("market_cancel_download"))
            return marketCancelDownload(market, argString(args, QStringLiteral("id")));
        if (tool == QLatin1String("market_retry_download"))
            return marketRetryDownload(market, argString(args, QStringLiteral("id")));
        if (tool == QLatin1String("market_open"))
            return marketOpen(market, args);
        if (tool == QLatin1String("market_install") || tool == QLatin1String("market_download")) {
            const bool place = args.contains(QStringLiteral("place"));
            if (place && args.value(QStringLiteral("wait")).toInt(0) <= 0)
                return err("bad_args", QStringLiteral("place needs wait > 0 so the item is installed before it is placed"));
            if (place && args.value(QStringLiteral("source")).toString().startsWith(QLatin1String("community.")))
                return err("bad_args", QStringLiteral("place only applies to items that land in the media bin"));
            QJsonObject installed = marketInstall(market, args);
            if (!place || !installed.value(QStringLiteral("ok")).toBool())
                return installed;
            const QString asset = installed.value(QStringLiteral("result")).toObject().value(QStringLiteral("asset")).toString();
            if (asset.isEmpty()) {
                QJsonObject out = err("bad_args", QStringLiteral("place only applies to items that land in the media bin; this one did not"));
                out.insert(QStringLiteral("job"), installed.value(QStringLiteral("job")));
                out.insert(QStringLiteral("result"), installed.value(QStringLiteral("result")));
                return out;
            }
            QJsonObject placeArgs = args.value(QStringLiteral("place")).toObject();
            placeArgs.insert(QStringLiteral("asset"), asset);
            const QJsonObject placed = applyOne(QStringLiteral("place_clip"), placeArgs, /*reportGeometry=*/false);
            if (!placed.value(QStringLiteral("ok")).toBool()) {
                QJsonObject out = placed;
                out.insert(QStringLiteral("job"), installed.value(QStringLiteral("job")));
                out.insert(QStringLiteral("result"), installed.value(QStringLiteral("result")));
                return out;
            }
            installed.insert(QStringLiteral("clip"), placed.value(QStringLiteral("id")));
            installed.insert(QStringLiteral("placed"), placed.value(QStringLiteral("placed")));
            installed.insert(QStringLiteral("requested"), placed.value(QStringLiteral("requested")));
            if (placed.contains(QStringLiteral("reason")))
                installed.insert(QStringLiteral("reason"), placed.value(QStringLiteral("reason")));
            return installed;
        }
    }

    return unknownOpError(tool);
}

} // namespace drift::mcp
