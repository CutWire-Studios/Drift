#include "engine/encode/export/Exporter.h"
#include "core/project/media/SourceFrameFit.h"
#include "app/mcp/ViewJson.h"
#include "app/mcp/tools/McpCatalog.h"
#include "app/mcp/McpDetail.h"
#include "app/editor/AppControllerDetail.h"
#include "app/jobs/vision/SceneDetectController.h"
#include "app/editor/PreferencesController.h"
#include "app/editor/StorageController.h"
#include "engine/encode/proxies/ProxyLocation.h"
#include "app/jobs/audio/DenoiseController.h"
#include "app/jobs/vision/DepthController.h"
#include "app/jobs/vision/FaceTrackingController.h"
#include "app/jobs/vision/StabilizeController.h"
#include "app/editor/sessions/CurveEditorController.h"
#include "app/editor/sessions/CaptionStyleController.h"
#include "app/editor/sessions/SubtitleController.h"
#include "app/editor/sessions/TeleprompterController.h"
#include "app/editor/sessions/MaskingController.h"
#include "app/jobs/vision/SegmentationController.h"
#include "app/mcp/McpController.h"
#include "engine/compositor/FrameCompositor.h"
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
#include "app/mcp/tools/McpSceneGraph.h"
#include "app/mcp/tools/McpProjectFolder.h"
#include "app/mcp/tools/McpWorkspace.h"
#include "core/project/sources/GeneratorKinds.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "core/text/TextScriptPresets.h"
#include "app/mcp/protocol/McpJson.h"
#include "app/mcp/tools/McpMarket.h"

#include "app/editor/AppController.h"
#include "app/bin/AssetLibrary.h"
#include "app/bin/MediaRepairController.h"
#include "app/bin/MediaRepairFileModel.h"
#include "app/bin/SourceLabController.h"
#include "app/jobs/audio/VoiceIsolationController.h"
#include "app/jobs/render/BakeController.h"
#include "app/bin/MediaBinController.h"
#include "core/interchange/TimelineExporter.h"
#include "playback/PlaybackEngine.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/ProjectFolderController.h"
#include "ui/preview/PreviewController.h"
#include "ui/theme/ThemeManager.h"
#include "engine/render3d/scene/EditorView3d.h"
#include "engine/render3d/scene/EnvironmentMap.h"
#include "engine/render3d/scene/SceneLights.h"
#include "engine/render3d/scene/SceneCamera3d.h"

#include <QByteArray>
#include <QDir>
#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>

#include <limits>
#include <QSet>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <memory>

template <>
struct glz::meta<drift::HistoryStats>
{
    using T = drift::HistoryStats;
    static constexpr auto modify = glz::object("saved_with_project", &T::savedWithProject, "history_only_media",
                                               &T::historyOnlyMedia, "history_only_media_paths",
                                               &T::historyOnlyMediaPaths, "json_bytes", &T::jsonBytes);
};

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
void insertModel3dLights(const Model3dLights &lights, QVariantMap *opts)
{
    for (size_t i = 0; i < lights.size(); ++i) {
        if (!lights[i])
            continue;
        const Model3dLightArgs &light = *lights[i];
        const auto put = [&](const char *field, const auto &value) {
            if (value)
                opts->insert(QStringLiteral("light%1_%2").arg(i + 1).arg(QLatin1String(field)), QVariant::fromValue(*value));
        };
        put("enabled", light.enabled);
        put("x", light.x);
        put("y", light.y);
        put("z", light.z);
        put("color", light.color);
        put("intensity", light.intensity);
        put("radius", light.radius);
        put("cone", light.cone);
        put("aimX", light.aimX);
        put("aimY", light.aimY);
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
        out.append(drift::json::toVariant(item));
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

QJsonArray fadeCurvePointsToJson(const QList<FadeCurvePoint> &points)
{
    QJsonArray out;
    for (const FadeCurvePoint &point : points)
        out.append(drift::json::toObject(point));
    return out;
}

QList<drift::SegmentPoint> segmentationPointsFromArgs(const QList<SegmentationPointArgs> &points)
{
    QList<drift::SegmentPoint> out;
    for (const SegmentationPointArgs &point : points) {
        out.append(drift::SegmentPoint{
            .x = point.x.value_or(0),
            .y = point.y.value_or(0),
            .include = point.include.value_or(true),
        });
    }
    return out;
}

template<typename Word>
QVariantList subtitleWordsFromArgs(const QList<Word> &entries)
{
    QVariantList words;
    for (const Word &word : entries) {
        QVariantMap map;
        map.insert(QStringLiteral("start"), word.start.value_or(0));
        map.insert(QStringLiteral("end"), word.end.value_or(0));
        map.insert(QStringLiteral("text"), word.text.value_or(QString()));
        if (word.role)
            map.insert(QStringLiteral("role"), *word.role);
        if (word.emoji)
            map.insert(QStringLiteral("emoji"), *word.emoji);
        if (word.confidence)
            map.insert(QStringLiteral("confidence"), *word.confidence);
        if (word.hidden)
            map.insert(QStringLiteral("hidden"), *word.hidden);
        if (word.locked)
            map.insert(QStringLiteral("locked"), *word.locked);
        if (word.style) {
            QVariantMap style;
            if (word.style->color)
                style.insert(QStringLiteral("color"), *word.style->color);
            if (word.style->scale)
                style.insert(QStringLiteral("scale"), *word.style->scale);
            if (word.style->bold)
                style.insert(QStringLiteral("bold"), *word.style->bold);
            if (word.style->italic)
                style.insert(QStringLiteral("italic"), *word.style->italic);
            map.insert(QStringLiteral("style"), style);
        }
        words.append(map);
    }
    return words;
}

QList<drift::SubtitleCueView> subtitleCuesFromArgs(const QList<SubtitleCueArgs> &cues, const QList<drift::SubtitleCue> &existing)
{
    QList<drift::SubtitleCueView> out;
    int index = 0;
    for (const SubtitleCueArgs &cue : cues) {
        drift::SubtitleCueView view;
        view.start = cue.start.value_or(0);
        view.end = cue.end.value_or(0);
        view.text = cue.text.value_or(QString());
        const drift::SubtitleCue *old = index < existing.size() ? &existing.at(index) : nullptr;
        ++index;
        if (cue.words)
            view.words = drift::cueWordViews(drift::cueWordsFromVariants(subtitleWordsFromArgs(*cue.words)));
        else if (old)
            view.words = drift::cueWordViews(old->words);
        if (cue.styleId)
            view.styleId = *cue.styleId;
        else if (old)
            view.styleId = old->styleId;
        if (cue.styleOverride)
            view.styleOverride = drift::styleOverrideEntries(QJsonObject::fromVariantMap(*cue.styleOverride));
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
        QVariantMap m = drift::json::toVariant(spec).toMap();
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
        QVariantMap m = drift::json::toVariant(row).toMap();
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

namespace {

QString beatUnitName(const std::optional<BeatUnit> &unit)
{
    switch (unit.value_or(BeatUnit::beat)) {
    case BeatUnit::beat:
        break;
    case BeatUnit::bar:
        return QStringLiteral("bar");
    case BeatUnit::onset:
        return QStringLiteral("onset");
    }
    return QStringLiteral("beat");
}

QJsonValue audioAssetValue(const AudioAssetRef &ref)
{
    return std::visit([](const auto &v) { return QJsonValue(v); }, ref);
}

QJsonObject teleprompterState(TeleprompterController *prompter, bool withScript)
{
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
    return drift::mcp::ok(out);
}

} // namespace

QJsonObject McpDispatcher::opSplitOnBeats(const SplitOnBeatsArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));

    const QVariantMap result = m_controller->splitClipOnBeats(
        ref.track, ref.clip, beatUnitName(args.unit), args.min_strength.value_or(0.0), args.min_gap.value_or(0.1));
    return result.contains(QStringLiteral("error")) ? opFailure(result) : splitReply(result);
}

QJsonObject McpDispatcher::opSplitOnScenes(const SplitOnScenesArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));

    const QVariantMap result = m_controller->scenes()->splitClipAtScenes(
        ref.track, ref.clip, args.min_score.value_or(0.0), QString(), args.min_gap.value_or(0.1));
    return result.contains(QStringLiteral("error")) ? opFailure(result) : splitReply(result);
}

QJsonObject McpDispatcher::opSnapClipsToBeats(const SnapClipsToBeatsArgs &args)
{
    QStringList clips;
    for (const QString &id : args.clips.value_or(std::vector<QString>()))
        clips.append(id);
    const QVariantMap result = m_controller->snapClipsToBeats(
        clips, args.track, beatUnitName(args.unit), args.min_strength.value_or(0.0),
        args.max_distance.value_or(0.25));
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

QJsonObject McpDispatcher::resolveCamera(const ClipRefArgs &clipArgs, double at, CameraState *state)
{
    if (clipArgs.clip) {
        const ClipRef ref = resolveClip(clipArgs);
        if (!ref.valid())
            return clipRefError(clipArgs);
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

QJsonObject McpDispatcher::opGetCameraState(const GetCameraStateArgs &args)
{
    const double at = args.at.value_or(m_controller->playheadSeconds());
    CameraState state;
    if (args.clip) {
        if (const QJsonObject bad = resolveCamera(clipRef(args), at, &state); !bad.isEmpty())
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
               {QStringLiteral("eye"), eyeArray(camera)},
               {QStringLiteral("lens"), m_controller->mcp()->lensState(track, index, at)},
               {QStringLiteral("lens_skipped"),
                QJsonArray::fromStringList(
                    FrameCompositor::lensSkippedClipIds(*m_controller->project(), drift::secondsToUs(at)))}});
}

QJsonObject McpDispatcher::opSetCameraLens(const SetCameraLensArgs &args)
{
    const double at = args.at.value_or(m_controller->playheadSeconds());
    if (at < 0.0)
        return err("bad_args", QStringLiteral("at must be >= 0 timeline seconds"));
    CameraState state;
    if (const QJsonObject bad = resolveCamera(clipRef(args), at, &state); !bad.isEmpty())
        return bad;
    if (!args.depth_of_field && !args.focus_distance && !args.focus_on && !args.f_stop && !args.fog && !args.fog_color
        && !args.fog_start && !args.fog_density)
        return err("bad_args", QStringLiteral("No lens fields"));
    if (args.focus_distance && args.focus_on)
        return err("bad_args", QStringLiteral("Pass focus_distance or focus_on, not both"));
    const auto outOfRange = [](const std::optional<double> &v, double lo, double hi) { return v && !(*v >= lo && *v <= hi); };
    constexpr double far = std::numeric_limits<double>::max();
    if (outOfRange(args.focus_distance, drift::kMinLensFocusDistance, far))
        return err("bad_args", QStringLiteral("focus_distance must be at least %1 px").arg(drift::kMinLensFocusDistance));
    if (outOfRange(args.f_stop, drift::kMinLensFStop, drift::kMaxLensFStop))
        return err("bad_args", QStringLiteral("f_stop must be %1 to %2").arg(drift::kMinLensFStop).arg(drift::kMaxLensFStop));
    if (outOfRange(args.fog_start, 0.0, far))
        return err("bad_args", QStringLiteral("fog_start must be >= 0"));
    if (outOfRange(args.fog_density, 0.0, drift::kMaxFogDensity))
        return err("bad_args", QStringLiteral("fog_density must be 0 to %1").arg(drift::kMaxFogDensity));
    AppController::LensPatch patch{.depthOfField = args.depth_of_field,
                                   .focusDistance = args.focus_distance,
                                   .fStop = args.f_stop,
                                   .fog = args.fog,
                                   .fogColor = {},
                                   .fogStart = args.fog_start,
                                   .fogDensity = args.fog_density};
    if (args.fog_color) {
        patch.fogColor = QColor(*args.fog_color);
        if (!patch.fogColor->isValid())
            return err("bad_args", QStringLiteral("fog_color must be #rrggbb"));
    }
    const int track = state.track;
    const int index = state.clip;
    if (args.focus_on) {
        const ClipRefArgs targetRef{.clip = args.focus_on, .track = {}, .index = {}};
        const ClipRef ref = resolveClip(targetRef);
        if (!ref.valid())
            return clipRefError(targetRef);
        if (ref.track == track && ref.clip == index)
            return err("bad_args", QStringLiteral("A camera cannot focus on itself"));
        patch.focusDistance = m_controller->cameraFocusDistanceTo(track, index, ref.track, ref.clip, at);
        if (!patch.focusDistance)
            return err("bad_args", QStringLiteral("%1 is not in front of the camera at %2 s").arg(ref.id).arg(at));
    }
    if (const Expected<bool> set = m_controller->setCameraLens(track, index, patch, at, args.keyframe.value_or(false),
                                                               QStringLiteral("Set camera lens"));
        !set)
        return err("bad_args", set.error());
    QJsonObject reply{{QStringLiteral("clip"), m_controller->mcp()->clipId(track, index)},
                      {QStringLiteral("track"), track},
                      {QStringLiteral("index"), index},
                      {QStringLiteral("lens"), m_controller->mcp()->lensState(track, index, at)}};
    if (const QStringList skipped = FrameCompositor::lensSkippedClipIds(*m_controller->project(), drift::secondsToUs(at));
        !skipped.isEmpty())
        reply.insert(QStringLiteral("skipped"), QJsonArray::fromStringList(skipped));
    return ok(reply);
}

QJsonObject McpDispatcher::opResetCamera(const ResetCameraArgs &args)
{
    CameraState state;
    if (const QJsonObject bad = resolveCamera(clipRef(args), m_controller->playheadSeconds(), &state); !bad.isEmpty())
        return bad;
    const int track = state.track;
    const int index = state.clip;
    if (!m_controller->preview()->resetSceneCamera(track, index))
        return err("failed", QStringLiteral("Could not reset the camera"));
    return ok({{QStringLiteral("clip"), m_controller->mcp()->clipId(track, index)}});
}

QJsonObject McpDispatcher::opCameraLookAt(const CameraLookAtArgs &args)
{
    const double at = args.at.value_or(m_controller->playheadSeconds());
    CameraState state;
    if (const QJsonObject bad = resolveCamera(clipRef(args), at, &state); !bad.isEmpty())
        return bad;
    const int track = state.track;
    const int index = state.clip;

    QVector3D target;
    if (const auto *point = std::get_if<CameraPointArgs>(&args.target)) {
        target = QVector3D(float(point->x), float(point->y), float(point->z.value_or(0.0)));
    } else {
        const ClipRefArgs targetRef{.clip = std::get<QString>(args.target), .track = {}, .index = {}};
        const ClipRef ref = resolveClip(targetRef);
        if (!ref.valid())
            return clipRefError(targetRef);
        if (ref.track == track && ref.clip == index)
            return err("bad_args", QStringLiteral("A camera cannot look at itself"));
        const QVariantList centre = m_controller->clipWorldCentreAt(ref.track, ref.clip, at);
        target = QVector3D(float(centre.value(0).toDouble()), float(centre.value(1).toDouble()),
                           float(centre.value(2).toDouble()));
    }

    drift::SceneCamera3d from = cameraFromState(state);
    const bool aimRequested = args.aimAtTarget.has_value();
    if (aimRequested)
        from.aimAtTarget = *args.aimAtTarget;
    const drift::SceneCamera3d aimed = drift::aimAt(from, target);
    const bool keyframe = args.keyframe.value_or(false);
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
    // anything (record keyframes on and `at` outside the clip), and then nothing of the move has landed.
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

McpDispatcher::ClipRef McpDispatcher::resolveLight(const ClipRefArgs &clipArgs, QJsonObject *error) const
{
    const ClipRef ref = resolveClip(clipArgs);
    if (!ref.valid())
        *error = clipRefError(clipArgs);
    else if (!drift::isLightClip(m_controller->project()->tracks().at(ref.track).clips.at(ref.clip)))
        *error = err("type_mismatch", QStringLiteral("%1 is not a light clip; add_light makes one").arg(ref.id));
    return ref;
}

QJsonObject McpDispatcher::lightTarget(const CameraTarget &target, const ClipRef &light, double at,
                                       QVector3D *point) const
{
    if (const auto *given = std::get_if<CameraPointArgs>(&target)) {
        *point = QVector3D(float(given->x), float(given->y), float(given->z.value_or(0.0)));
        return {};
    }
    const ClipRefArgs targetArgs{.clip = std::get<QString>(target), .track = {}, .index = {}};
    const ClipRef ref = resolveClip(targetArgs);
    if (!ref.valid())
        return clipRefError(targetArgs);
    if (!drift::isTransformableTrack(m_controller->project()->tracks().at(ref.track)))
        return err("bad_args", QStringLiteral("target must be a clip that is seen, or a point {x,y,z}"));
    *point = m_controller->clipCentreForLight(light.track, ref.track, ref.clip, at);
    return {};
}

template <typename Args>
QJsonObject McpDispatcher::writeLight(const ClipRef &light, const Args &args, double at, const QString &undoText)
{
    AppController::LightPatch fixed{.type = args.type,
                                    .color = {},
                                    .castsShadow = args.casts_shadow,
                                    .shadowArea = args.shadow_area,
                                    .aimAtTarget = args.aim_at_target};
    if (args.color) {
        fixed.color = QColor(*args.color);
        if (!fixed.color->isValid())
            return err("bad_args", QStringLiteral("color must be #rrggbb"));
    }
    QVariantMap values;
    const auto put = [&values](const char *prop, const std::optional<double> &value) {
        if (value)
            values.insert(QString::fromLatin1(prop), *value);
    };
    put("lightIntensity", args.intensity);
    put("lightRange", args.range);
    put("lightCone", args.cone);
    if (args.position) {
        put("positionX", args.position->x);
        put("positionY", args.position->y);
        put("z", args.position->z);
    }
    if (args.target) {
        QVector3D point;
        if (const QJsonObject bad = lightTarget(*args.target, light, at, &point); !bad.isEmpty())
            return bad;
        put("anchorX", point.x());
        put("anchorY", point.y());
        put("anchorZ", point.z());
        fixed.aimAtTarget = args.aim_at_target.value_or(true);
    }
    McpController *mcp = m_controller->mcp();
    mcp->beginBatch();
    // First, because it refuses before it writes anything.
    if (!values.isEmpty()) {
        if (const auto set = mcp->setClipCanvas(light.track, light.clip, values, at); !set) {
            mcp->endBatch(undoText, false);
            return err("bad_args", set.error().isEmpty() ? QStringLiteral("Light change refused") : set.error());
        }
    }
    m_controller->setLight(light.track, light.clip, fixed, undoText);
    mcp->endBatch(undoText, mcp->batchChangedProject());
    return {};
}

QJsonObject McpDispatcher::opAddLight(const AddLightArgs &args)
{
    const double at = args.at.value_or(0.0);
    if (at < 0.0)
        return err("bad_args", QStringLiteral("at must be >= 0 timeline seconds"));
    // Checked before the light exists, so a refused call adds nothing.
    if (args.color && !QColor(*args.color).isValid())
        return err("bad_args", QStringLiteral("color must be #rrggbb"));
    if (args.target) {
        QVector3D point;
        if (const QJsonObject bad = lightTarget(*args.target, ClipRef{}, at, &point); !bad.isEmpty())
            return bad;
    }
    const QString undoText = QStringLiteral("Add light");
    m_controller->mcp()->beginBatch();
    const QString id = m_controller->addLight(at, args.dur.value_or(-1.0));
    const ClipRefArgs lightArgs{.clip = id, .track = {}, .index = {}};
    const ClipRef ref = resolveClip(lightArgs);
    if (args.name)
        m_controller->setClipName(ref.track, ref.clip, *args.name);
    const QJsonObject bad = writeLight(ref, args, at, undoText);
    m_controller->mcp()->endBatch(undoText, true);
    if (!bad.isEmpty())
        return bad;
    return ok({{QStringLiteral("clip"), id},
               {QStringLiteral("track"), ref.track},
               {QStringLiteral("index"), ref.clip},
               {QStringLiteral("ignoring"),
                QJsonArray::fromStringList(m_controller->clipsIgnoringLight(ref.track, ref.clip))}});
}

QJsonObject McpDispatcher::opSetLight(const SetLightArgs &args)
{
    QJsonObject bad;
    const ClipRef ref = resolveLight(clipRef(args), &bad);
    if (!bad.isEmpty())
        return bad;
    const bool moves = args.position && (args.position->x || args.position->y || args.position->z);
    if (!args.type && !args.color && !args.intensity && !args.range && !args.cone && !moves && !args.target
        && !args.aim_at_target && !args.casts_shadow && !args.shadow_area)
        return err("bad_args", QStringLiteral("No light fields"));
    const double at = args.at.value_or(m_controller->playheadSeconds());
    if (at < 0.0)
        return err("bad_args", QStringLiteral("at must be >= 0 timeline seconds"));
    if (bad = writeLight(ref, args, at, QStringLiteral("Set light")); !bad.isEmpty())
        return bad;
    return ok({{QStringLiteral("clip"), ref.id},
               {QStringLiteral("track"), ref.track},
               {QStringLiteral("index"), ref.clip},
               {QStringLiteral("light"), m_controller->mcp()->lightState(ref.track, ref.clip, at)}});
}

QJsonObject McpDispatcher::opLightLookAt(const LightLookAtArgs &args)
{
    QJsonObject bad;
    const ClipRef ref = resolveLight(clipRef(args), &bad);
    if (!bad.isEmpty())
        return bad;
    const double at = args.at.value_or(m_controller->playheadSeconds());
    if (at < 0.0)
        return err("bad_args", QStringLiteral("at must be >= 0 timeline seconds"));
    const drift::Clip &clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
    if (clip.light.type == drift::LightType::Point)
        return err("bad_args", QStringLiteral("A point light shines every way: it has nothing to aim"));
    QVector3D target;
    if (bad = lightTarget(args.target, ref, at, &target); !bad.isEmpty())
        return bad;
    const bool keyframe = args.keyframe.value_or(false);
    if (keyframe && (drift::secondsToUs(at) < clip.timelineStart || drift::secondsToUs(at) > clip.timelineEnd()))
        return err("bad_args", QStringLiteral("at is outside the light clip"));

    const drift::SceneCamera3d aimed = drift::aimAt(
        drift::lightPose(clip, drift::secondsToUs(at),
                         QSizeF(m_controller->project()->width(), m_controller->project()->height())),
        target);
    QList<QPair<QString, double>> writes{{QStringLiteral("rotationX"), aimed.rotationX},
                                         {QStringLiteral("rotationY"), aimed.rotationY},
                                         {QStringLiteral("rotation"), aimed.rotationZ}};
    if (aimed.aimAtTarget) {
        writes.append({{QStringLiteral("anchorX"), aimed.targetX},
                       {QStringLiteral("anchorY"), aimed.targetY},
                       {QStringLiteral("anchorZ"), aimed.targetZ}});
    }
    const QString undoText = QStringLiteral("Aim light");
    McpController *mcp = m_controller->mcp();
    mcp->beginBatch();
    if (keyframe) {
        for (const auto &[prop, value] : std::as_const(writes))
            m_controller->setClipKeyframe(ref.track, ref.clip, prop, at, value);
    } else {
        QVariantMap plain;
        for (const auto &[prop, value] : std::as_const(writes))
            plain.insert(prop, value);
        if (const auto set = mcp->setClipCanvas(ref.track, ref.clip, plain, at); !set) {
            mcp->endBatch(undoText, false);
            return err("bad_args", set.error().isEmpty() ? QStringLiteral("Light aim refused") : set.error());
        }
    }
    mcp->endBatch(undoText, mcp->batchChangedProject());
    return ok({{QStringLiteral("clip"), ref.id},
               {QStringLiteral("track"), ref.track},
               {QStringLiteral("index"), ref.clip},
               {QStringLiteral("light"), mcp->lightState(ref.track, ref.clip, at)}});
}

namespace {

// What keeps `file` from being the surroundings, said before anything is written.
QJsonObject environmentFileError(const std::optional<QString> &file, bool alsoRig)
{
    if (!file)
        return {};
    if (alsoRig)
        return err("bad_args", QStringLiteral("rig and file exclude each other"));
    const QString path = localPath(*file);
    const QString problem = drift::environmentFileProblem(path);
    if (problem.isEmpty())
        return {};
    return QFileInfo(path).isFile() ? err("bad_args", problem) : err("not_found", QStringLiteral("File not found"));
}

} // namespace

template <typename Args>
QJsonObject McpDispatcher::writeEnvironment(const ClipRef &environment, const Args &args, double at,
                                            const QString &undoText)
{
    QVariantMap values;
    if (args.intensity)
        values.insert(QStringLiteral("lightIntensity"), *args.intensity);
    if (args.rotation)
        values.insert(QStringLiteral("environmentRotation"), *args.rotation);
    McpController *mcp = m_controller->mcp();
    mcp->beginBatch();
    // First, because it refuses before it writes anything.
    if (!values.isEmpty()) {
        if (const auto set = mcp->setClipCanvas(environment.track, environment.clip, values, at); !set) {
            mcp->endBatch(undoText, false);
            return err("bad_args", set.error().isEmpty() ? QStringLiteral("Environment change refused") : set.error());
        }
    }
    if (args.rig) {
        static constexpr const char *kRigs[] = {"even", "studio", "threePoint", "sunset"};
        m_controller->setEnvironmentRig(environment.track, environment.clip,
                                        QString::fromLatin1(kRigs[int(*args.rig)]));
    }
    if (args.file)
        m_controller->setEnvironmentFile(environment.track, environment.clip, QUrl::fromLocalFile(localPath(*args.file)));
    mcp->endBatch(undoText, mcp->batchChangedProject());
    return {};
}

QJsonObject McpDispatcher::opAddEnvironment(const AddEnvironmentArgs &args)
{
    const double at = args.at.value_or(0.0);
    if (at < 0.0)
        return err("bad_args", QStringLiteral("at must be >= 0 timeline seconds"));
    if (const QJsonObject bad = environmentFileError(args.file, args.rig.has_value()); !bad.isEmpty())
        return bad;
    const QString undoText = QStringLiteral("Add environment");
    m_controller->mcp()->beginBatch();
    const QString id = m_controller->addEnvironment(at, args.dur.value_or(-1.0));
    const ClipRefArgs clipArgs{.clip = id, .track = {}, .index = {}};
    const ClipRef ref = resolveClip(clipArgs);
    if (args.name)
        m_controller->setClipName(ref.track, ref.clip, *args.name);
    const QJsonObject bad = writeEnvironment(ref, args, at, undoText);
    m_controller->mcp()->endBatch(undoText, true);
    if (!bad.isEmpty())
        return bad;
    return ok({{QStringLiteral("clip"), id},
               {QStringLiteral("track"), ref.track},
               {QStringLiteral("index"), ref.clip},
               {QStringLiteral("environment"), m_controller->mcp()->environmentState(ref.track, ref.clip, at)},
               {QStringLiteral("ignoring"),
                QJsonArray::fromStringList(m_controller->clipsIgnoringLight(ref.track, ref.clip))}});
}

QJsonObject McpDispatcher::opSetEnvironment(const SetEnvironmentArgs &args)
{
    const ClipRefArgs clipArgs = clipRef(args);
    const ClipRef ref = resolveClip(clipArgs);
    if (!ref.valid())
        return clipRefError(clipArgs);
    if (!drift::isEnvironmentClip(m_controller->project()->tracks().at(ref.track).clips.at(ref.clip)))
        return err("type_mismatch", QStringLiteral("%1 is not an environment clip; add_environment makes one").arg(ref.id));
    if (!args.rig && !args.file && !args.intensity && !args.rotation)
        return err("bad_args", QStringLiteral("No environment fields"));
    const double at = args.at.value_or(m_controller->playheadSeconds());
    if (at < 0.0)
        return err("bad_args", QStringLiteral("at must be >= 0 timeline seconds"));
    if (const QJsonObject bad = environmentFileError(args.file, args.rig.has_value()); !bad.isEmpty())
        return bad;
    if (const QJsonObject bad = writeEnvironment(ref, args, at, QStringLiteral("Set environment")); !bad.isEmpty())
        return bad;
    return ok({{QStringLiteral("clip"), ref.id},
               {QStringLiteral("track"), ref.track},
               {QStringLiteral("index"), ref.clip},
               {QStringLiteral("environment"), m_controller->mcp()->environmentState(ref.track, ref.clip, at)}});
}

QJsonObject McpDispatcher::opGetSceneLights(const GetSceneLightsArgs &args) const
{
    const double at = args.at.value_or(m_controller->playheadSeconds());
    const QList<drift::Track> &tracks = m_controller->project()->tracks();
    QJsonArray lights;
    for (const drift::ActiveSceneLight &light : drift::activeSceneLights(tracks, drift::secondsToUs(at))) {
        QJsonObject row{{QStringLiteral("clip"), tracks.at(light.track).clips.at(light.clip).id},
                        {QStringLiteral("track"), light.track},
                        {QStringLiteral("index"), light.clip},
                        {QStringLiteral("light"), m_controller->mcp()->lightState(light.track, light.clip, at)},
                        {QStringLiteral("has_shadow"), light.shadowSlot >= 0}};
        if (light.overLimit)
            row.insert(QStringLiteral("over_limit"), true);
        if (light.shadowOverLimit)
            row.insert(QStringLiteral("shadow_over_limit"), true);
        if (const QStringList warnings = m_controller->lightWarnings(light.track, light.clip, at); !warnings.isEmpty())
            row.insert(QStringLiteral("warnings"), QJsonArray::fromStringList(warnings));
        if (const QJsonArray parented = transformedBy(light.track); !parented.isEmpty())
            row.insert(QStringLiteral("parented"), parented);
        lights.append(row);
    }
    QJsonObject reply{{QStringLiteral("at"), at},
                      {QStringLiteral("lights"), lights},
                      {QStringLiteral("limits"), QJsonObject{{QStringLiteral("lights"), drift::kMaxSceneLights},
                                                             {QStringLiteral("shadows"), drift::kMaxSceneShadows}}}};
    if (const drift::ActiveEnvironment on = drift::activeEnvironment(tracks, drift::secondsToUs(at)); on.track >= 0) {
        QJsonObject row = m_controller->mcp()->environmentState(on.track, on.clip, at);
        row.insert(QStringLiteral("clip"), tracks.at(on.track).clips.at(on.clip).id);
        row.insert(QStringLiteral("track"), on.track);
        row.insert(QStringLiteral("index"), on.clip);
        if (const QStringList warnings = m_controller->lightWarnings(on.track, on.clip, at); !warnings.isEmpty())
            row.insert(QStringLiteral("warnings"), QJsonArray::fromStringList(warnings));
        if (const QJsonArray parented = transformedBy(on.track); !parented.isEmpty())
            row.insert(QStringLiteral("parented"), parented);
        reply.insert(QStringLiteral("environment"), row);
    }
    return ok(reply);
}

QJsonObject McpDispatcher::opCameraMove(const CameraMoveArgs &args)
{
    const QString move = QString::fromLatin1(cameraMoveName(args.move));
    const double start = args.start;
    const double end = args.end;
    if (!(end > start))
        return err("bad_args", QStringLiteral("end must be greater than start"));
    const QString easing = args.easing.value_or(CameraEasing::ease) == CameraEasing::linear
                               ? QStringLiteral("linear")
                               : QStringLiteral("ease");

    CameraState state;
    if (const QJsonObject bad = resolveCamera(clipRef(args), start, &state); !bad.isEmpty())
        return bad;
    const int track = state.track;
    const int index = state.clip;
    const double clipStart = state.start;
    const double clipEnd = clipStart + state.dur;
    if (start < clipStart - 1e-6 || end > clipEnd + 1e-6)
        return err("bad_args", QStringLiteral("start..end must fall inside the camera clip (%1..%2 s)")
                                   .arg(clipStart).arg(clipEnd));

    const bool hasAmount = args.amount.has_value();
    const double amountArg = args.amount.value_or(0.0);

    bool hasCentre = false;
    QVector3D centre;
    if (args.move == CameraMoveKind::orbit_left || args.move == CameraMoveKind::orbit_right) {
        if (const auto *point = args.target ? std::get_if<CameraPointArgs>(&*args.target) : nullptr) {
            hasCentre = true;
            centre = QVector3D(float(point->x), float(point->y), float(point->z.value_or(0.0)));
        } else if (args.target) {
            const ClipRefArgs targetRef{.clip = std::get<QString>(*args.target), .track = {}, .index = {}};
            const ClipRef ref = resolveClip(targetRef);
            if (!ref.valid())
                return clipRefError(targetRef);
            const QVariantList c = m_controller->clipWorldCentreAt(ref.track, ref.clip, start);
            hasCentre = true;
            centre = QVector3D(float(c.value(0).toDouble()), float(c.value(1).toDouble()), float(c.value(2).toDouble()));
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

// Typed op handlers, one section per toolbox (as in McpDispatcher.h).

// media

QJsonObject McpDispatcher::proxyReply(QJsonObject out) const
{
    AssetLibrary *lib = m_controller->assetLibrary();
    // Every reply ends with the queue and the preview settings, as proxy_status gives them.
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
}

QJsonObject McpDispatcher::pickProxyAssets(const std::optional<QList<MediaAssetRef>> &assets,
                                           const std::optional<std::vector<QString>> &clips, bool all, bool requirePick,
                                           ProxyPick *pick) const
{
    AssetLibrary *lib = m_controller->assetLibrary();
    const drift::Project &project = *m_controller->project();
    QStringList unknown;
    for (const MediaAssetRef &ref : assets.value_or(QList<MediaAssetRef>())) {
        pick->picked = true;
        const int index = resolveAsset(assetRefJson(ref));
        const QString id = index >= 0 ? lib->assetIdAt(index) : QString();
        if (id.isEmpty())
            unknown.append(std::holds_alternative<int>(ref) ? QString::number(std::get<int>(ref)) : std::get<QString>(ref));
        else if (!pick->ids.contains(id))
            pick->ids.append(id);
    }
    for (const QString &clipId : clips.value_or(std::vector<QString>())) {
        pick->picked = true;
        const QPair<int, int> at = clipId.isEmpty() ? qMakePair(-1, -1) : m_controller->mcp()->locateClip(clipId);
        const drift::Clip *clip = at.first >= 0 && at.first < project.tracks().size()
                && at.second >= 0 && at.second < project.tracks().at(at.first).clips.size()
            ? &project.tracks().at(at.first).clips.at(at.second)
            : nullptr;
        if (!clip)
            unknown.append(clipId);
        else if (clip->assetId.isEmpty())
            pick->noMedia.append(QJsonObject{{QStringLiteral("clip"), clipId}, {QStringLiteral("reason"), QStringLiteral("no_media")}});
        else if (!pick->ids.contains(clip->assetId))
            pick->ids.append(clip->assetId);
    }
    if (!unknown.isEmpty())
        return err("not_found", QStringLiteral("Unknown assets or clips: %1").arg(unknown.join(QStringLiteral(", "))));
    if (pick->picked && all)
        return err("bad_args", QStringLiteral("Pass assets/clips or all/all_slow, not both"));
    if (!pick->picked) {
        if (!all && requirePick)
            return err("bad_args", QStringLiteral("Pass assets, clips, all:true or all_slow:true"));
        for (const QString &id : project.assetOrder()) {
            const drift::MediaAsset *asset = project.asset(id);
            if (asset && asset->kind == drift::MediaKind::Video)
                pick->ids.append(id);
        }
    }
    return {};
}

QJsonObject McpDispatcher::opProxyStatus(const ProxyStatusArgs &args)
{
    AssetLibrary *lib = m_controller->assetLibrary();
    if (!lib)
        return err("unsupported", QStringLiteral("No media library"));
    const drift::Project &project = *m_controller->project();
    ProxyPick pick;
    if (const QJsonObject invalid = pickProxyAssets(args.assets, args.clips, false, false, &pick); !invalid.isEmpty())
        return invalid;
    constexpr int kMaxRows = 500;
    QJsonArray rows;
    QJsonObject counts;
    QJsonArray skipped = pick.noMedia;
    for (const QString &id : std::as_const(pick.ids)) {
        const QString state = lib->proxyState(id);
        if (state.isEmpty()) {
            if (pick.picked)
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
    return proxyReply(out);
}

QJsonObject McpDispatcher::opRemoveProxies(const RemoveProxiesArgs &args)
{
    AssetLibrary *lib = m_controller->assetLibrary();
    if (!lib)
        return err("unsupported", QStringLiteral("No media library"));
    ProxyPick pick;
    if (const QJsonObject invalid = pickProxyAssets(args.assets, args.clips, args.all.value_or(false), true, &pick); !invalid.isEmpty())
        return invalid;
    QStringList removable;
    QJsonArray kept = pick.noMedia;
    for (const QString &id : std::as_const(pick.ids)) {
        const QString state = lib->proxyState(id);
        if (state == QLatin1String("queued") || state == QLatin1String("building")
            || state == QLatin1String("ready") || lib->isAutoProxyPending(id)) {
            removable.append(id);
        } else if (pick.picked) {
            kept.append(QJsonObject{
                {QStringLiteral("asset"), id},
                // Drift never deletes a proxy made elsewhere.
                {QStringLiteral("reason"), state.isEmpty() ? QStringLiteral("not_video") : state}});
        }
    }
    lib->removeProxies(removable);
    return proxyReply({{QStringLiteral("removed"), QJsonArray::fromStringList(removable)},
                       {QStringLiteral("kept"), kept}});
}

QJsonObject McpDispatcher::opCreateProxies(const CreateProxiesArgs &args)
{
    AssetLibrary *lib = m_controller->assetLibrary();
    if (!lib)
        return err("unsupported", QStringLiteral("No media library"));
    const bool allSlow = args.all_slow.value_or(false);
    ProxyPick pick;
    if (const QJsonObject invalid = pickProxyAssets(args.assets, args.clips, args.all.value_or(false) || allSlow, true, &pick); !invalid.isEmpty())
        return invalid;
    QStringList candidates;
    QJsonArray already;
    QJsonArray skipped = pick.noMedia;
    for (const QString &id : std::as_const(pick.ids)) {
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
    return proxyReply(out);
}

QJsonObject McpDispatcher::opCancelProxies(const MediaNoArgs &)
{
    AssetLibrary *lib = m_controller->assetLibrary();
    if (!lib)
        return err("unsupported", QStringLiteral("No media library"));
    // Includes automatic proxies still waiting for their sidecar scan. A build whose last
    // frames already landed may still finish as ready.
    const int cancelled = lib->proxyQueuedCount() + lib->autoProxyPendingCount()
        + (lib->proxyBusy() && !lib->proxyCancelling(lib->proxyBuildingId()) ? 1 : 0);
    lib->cancelProxies();
    return proxyReply({{QStringLiteral("cancelled"), cancelled}});
}

QJsonObject McpDispatcher::opRemoveAsset(const RemoveAssetArgs &args)
{
    const int index = resolveAsset(assetRefJson(args.asset));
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

QJsonObject McpDispatcher::opSourceLabImportChapters(const SourceLabImportChaptersArgs &args)
{
    SourceLabController *lab = m_controller->sourceLab();
    if (!lab)
        return err("not_found", QStringLiteral("Source Lab unavailable"));
    if (args.asset) {
        const int index = resolveAsset(assetRefJson(*args.asset));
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

QJsonObject McpDispatcher::opListFolders(const MediaNoArgs &)
{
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

QJsonObject McpDispatcher::opCreateFolder(const CreateFolderArgs &args)
{
    const QString name = args.name.trimmed();
    if (name.isEmpty())
        return err("bad_args", QStringLiteral("name required"));
    QString parent;
    if (!resolveFolder(args.parent.value_or(QString()), &parent))
        return err("not_found", QStringLiteral("Unknown or ambiguous parent folder"));
    const QString id = m_controller->bin()->createFolder(name, parent);
    if (id.isEmpty())
        return err("failed", QStringLiteral("Folder not created"));
    return ok({{QStringLiteral("id"), id}});
}

QJsonObject McpDispatcher::opMoveAssetToFolder(const MoveAssetToFolderArgs &args)
{
    const int index = resolveAsset(assetRefJson(args.asset));
    if (index < 0)
        return err("not_found", QStringLiteral("Unknown asset"));
    QString folder;
    if (!resolveFolder(args.folder, &folder))
        return err("not_found", QStringLiteral("Unknown or ambiguous folder"));
    const bool changed = m_controller->bin()->moveAssetToFolder(index, folder);
    return ok({{QStringLiteral("asset"), m_controller->assetLibrary()->assetIdAt(index)},
               {QStringLiteral("folderId"), folder}, {QStringLiteral("changed"), changed}});
}

QJsonObject McpDispatcher::opRenameFolder(const RenameFolderArgs &args)
{
    QString folder;
    if (!resolveFolder(args.folder, &folder) || folder.isEmpty())
        return err("not_found", QStringLiteral("Unknown or ambiguous folder"));
    const QString name = args.name.trimmed();
    if (name.isEmpty())
        return err("bad_args", QStringLiteral("name required"));
    const bool changed = m_controller->bin()->renameFolder(folder, name);
    return ok({{QStringLiteral("id"), folder}, {QStringLiteral("name"), name}, {QStringLiteral("changed"), changed}});
}

QJsonObject McpDispatcher::opDeleteFolder(const DeleteFolderArgs &args)
{
    QString folder;
    if (!resolveFolder(args.folder, &folder) || folder.isEmpty())
        return err("not_found", QStringLiteral("Unknown or ambiguous folder"));
    MediaBinController *bin = m_controller->bin();
    if (!args.recursive.value_or(false)) {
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

QJsonObject McpDispatcher::opReplaceAsset(const ReplaceAssetArgs &args)
{
    const int index = resolveAsset(assetRefJson(args.asset));
    const QString path = localPath(args.path);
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

QJsonObject McpDispatcher::opRefreshAsset(const RefreshAssetArgs &args)
{
    const int index = resolveAsset(assetRefJson(args.asset));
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

QJsonObject McpDispatcher::opExportAssetImage(const ExportAssetImageArgs &args)
{
    const int index = resolveAsset(assetRefJson(args.asset));
    const QString path = localPath(args.path);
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
QJsonObject McpDispatcher::opListFiles(const ListFilesArgs &args)
{
    return workspace::listFiles(args.dir.value_or(QString()).trimmed(), args.glob.value_or(QString()).trimmed());
}

QJsonObject McpDispatcher::opImportUrl(const ImportUrlArgs &args)
{
    return workspace::importUrl(m_controller, args.url.trimmed(), args.name.value_or(QString()).trimmed(),
                                args.dir.value_or(QString()).trimmed(), args.import_.value_or(true));
}

QJsonObject McpDispatcher::opImportMediaBytes(const ImportMediaBytesArgs &args)
{
    AssetLibrary *lib = m_controller->assetLibrary();
    if (!lib)
        return err("not_found", QStringLiteral("No media bin"));
    const QByteArray data = QByteArray::fromBase64(args.data.toUtf8());
    if (data.isEmpty())
        return err("bad_args", QStringLiteral("data required (base64)"));
    QString writePath = localPath(args.path.value_or(QString()));
    std::unique_ptr<QTemporaryDir> tempDir;
    if (writePath.isEmpty()) {
        const QString name = args.name.value_or(QString()).trimmed();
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

QJsonObject McpDispatcher::opInspectPdf(const InspectPdfArgs &args)
{
    if (args.clip || args.track || args.index) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return clipRefError(clipRef(args));
        const drift::PdfClipInspectView report = m_controller->inspectPdfClip(ref.track, ref.clip);
        if (!report.ok)
            return err("bad_args", report.error);
        QJsonObject out = QJsonObject::fromVariantMap(drift::appdetail::pdfSourceViewToVariant(report.pdf));
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("addonId"), report.addonId);
        return out;
    }
    const QString path = args.path.value_or(QString()).trimmed();
    if (path.isEmpty())
        return err("bad_args", QStringLiteral("path or clip required"));
    const drift::PdfInspectView report = m_controller->inspectPdf(path);
    if (!report.ok)
        return err("bad_args", report.error);
    QJsonObject out = drift::json::toObject(report);
    out.remove(QStringLiteral("error"));
    return out;
}

QJsonObject McpDispatcher::opSetPdfOptions(const SetPdfOptionsArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    QList<drift::KeyValueEntry> entries;
    if (args.firstPage)
        entries.append(drift::KeyValueEntry{QStringLiteral("firstPage"), *args.firstPage});
    if (args.lastPage)
        entries.append(drift::KeyValueEntry{QStringLiteral("lastPage"), *args.lastPage});
    if (args.layout) {
        QString layout;
        switch (*args.layout) {
        case PdfLayout::column:
            layout = QStringLiteral("column");
            break;
        case PdfLayout::row:
            layout = QStringLiteral("row");
            break;
        case PdfLayout::grid:
            layout = QStringLiteral("grid");
            break;
        }
        entries.append(drift::KeyValueEntry{QStringLiteral("layout"), layout});
    }
    if (args.gridColumns)
        entries.append(drift::KeyValueEntry{QStringLiteral("gridColumns"), *args.gridColumns});
    if (args.gap)
        entries.append(drift::KeyValueEntry{QStringLiteral("gap"), *args.gap});
    const QString error = m_controller->setPdfOptions(ref.track, ref.clip, entries);
    if (!error.isEmpty())
        return err("bad_args", error);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opListCaptureDevices(const MediaNoArgs &)
{
    CaptureController *capture = m_controller->capture();
    QJsonArray cameras;
    for (const drift::CameraDevice &camera : capture->cameras())
        cameras.append(drift::json::toObject(camera));
    // Listing cameras blocks, so this answers from the last scan and starts the next one: a camera
    // plugged in since shows up on the following call.
    capture->refreshCameras();
    QJsonArray audioInputs;
    for (const drift::AudioInputDevice &input : capture->audioInputs())
        audioInputs.append(drift::json::toObject(input));
    return ok({{QStringLiteral("screen"), capture->screenAvailable()},
               {QStringLiteral("camera"), capture->cameraAvailable()},
               {QStringLiteral("platformChoosesScreen"), capture->platformChoosesScreen()},
               {QStringLiteral("cameras"), cameras},
               {QStringLiteral("audioInputs"), audioInputs},
               {QStringLiteral("systemAudioInput"), capture->systemAudioInput()},
               {QStringLiteral("systemAudio"), capture->systemAudioAvailable()}});
}

QJsonObject McpDispatcher::opRecordScreen(const RecordScreenArgs &args)
{
    CaptureController *capture = m_controller->capture();
    if (!capture->screenAvailable()) {
        return err("unsupported",
                   QStringLiteral("This system has no screen-capture backend. On Linux it "
                                  "needs xdg-desktop-portal and PipeWire."));
    }
    const int fps = args.fps.value_or(30);
    const bool systemAudio = args.system_audio.value_or(false);
    if (systemAudio && !capture->systemAudioAvailable()) {
        return err("unsupported",
                   QStringLiteral("This system cannot record its own sound. Record a "
                                  "microphone from list_capture_devices instead."));
    }
    if (!capture->recordScreen(args.audio_input.value_or(QString()).trimmed(), fps,
                               systemAudio))
        return err("failed", QStringLiteral("Could not start the screen recording."));
    // Said here rather than left to the agent to infer: on Wayland nothing is recorded until
    // somebody answers the compositor's dialog, and an agent cannot.
    return ok({{QStringLiteral("started"), true},
               {QStringLiteral("needsPersonToChooseSource"),
                capture->platformChoosesScreen()}});
}

QJsonObject McpDispatcher::opRecordCamera(const RecordCameraArgs &args)
{
    CaptureController *capture = m_controller->capture();
    if (!capture->cameraAvailable())
        return err("unsupported", QStringLiteral("No camera is connected."));
    const int fps = args.fps.value_or(30);
    if (!capture->recordCamera(args.camera.value_or(QString()).trimmed(),
                               args.audio_input.value_or(QString()).trimmed(), fps))
        return err("failed", QStringLiteral("Could not start the camera recording."));
    return ok({{QStringLiteral("started"), true}});
}

QJsonObject McpDispatcher::opCaptureStatus(const MediaNoArgs &)
{
    CaptureController *capture = m_controller->capture();
    return ok({{QStringLiteral("recording"), capture->recording()},
               {QStringLiteral("seconds"), capture->recordedSeconds()},
               {QStringLiteral("status"), capture->status()}});
}

QJsonObject McpDispatcher::opStopRecording(const MediaNoArgs &)
{
    m_controller->capture()->stop();
    return ok({{QStringLiteral("stopped"), true}});
}

QJsonObject McpDispatcher::opCancelRecording(const MediaNoArgs &)
{
    m_controller->capture()->cancel();
    return ok({{QStringLiteral("cancelled"), true}});
}

QJsonObject McpDispatcher::opSetAssetRotation(const SetAssetRotationArgs &args)
{
    const int index = resolveAsset(assetRefJson(args.asset));
    if (index < 0)
        return err("not_found", QStringLiteral("No such asset"));
    const int degrees = args.degrees;
    const bool changed = m_controller->setAssetRotation(index, degrees);
    const drift::AssetView asset = m_controller->assetLibrary()->assetAt(index);
    return ok({{QStringLiteral("asset"), asset.id},
               {QStringLiteral("index"), index}, {QStringLiteral("degrees"), degrees},
               {QStringLiteral("changed"), changed}});
}

namespace {

QJsonObject unknownRepairFile(const QString &fileId)
{
    return err("not_found",
               QStringLiteral("file %1 is not in the Media Repair list — see repair_list").arg(fileId));
}

QString repairImageFormatName(RepairImageFormat format)
{
    return format == RepairImageFormat::jpg ? QStringLiteral("jpg") : QStringLiteral("png");
}

} // namespace

QJsonObject McpDispatcher::opRepairHealth(const RepairHealthArgs &args)
{
    AssetLibrary *lib = m_controller->assetLibrary();
    if (!lib || !lib->project() || !lib->project()->asset(args.asset))
        return err("not_found", QStringLiteral("asset %1 not found").arg(args.asset));
    const QString health = lib->mediaHealth(args.asset);
    QJsonObject out{{QStringLiteral("asset"), args.asset},
                    {QStringLiteral("health"), health.isEmpty() ? QStringLiteral("unknown") : health}};
    if (const QString reason = lib->mediaHealthReason(args.asset); !reason.isEmpty())
        out.insert(QStringLiteral("reason"), reason);
    return ok(out);
}

QJsonObject McpDispatcher::opRepairList(const MediaNoArgs &)
{
    MediaRepairController *repair = m_controller->mediaRepair();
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

QJsonObject McpDispatcher::opRepairAddFile(const RepairAddFileArgs &args)
{
    MediaRepairController *repair = m_controller->mediaRepair();
    const auto refused = [repair](const char *code) { return err(code, repair->lastError()); };
    const QString assetId = args.asset.value_or(QString());
    const QString path = localPath(args.path.value_or(QString()));
    if (assetId.isEmpty() == path.isEmpty())
        return err("bad_args", QStringLiteral("path or asset required (one of them)"));
    const QString id = assetId.isEmpty() ? repair->addPath(path) : repair->addAssets({assetId}).value(0);
    if (id.isEmpty())
        return refused(assetId.isEmpty() ? "not_found" : "bad_args");
    if (args.current.value_or(false))
        repair->setCurrentFile(id);
    return ok({{QStringLiteral("file"), id}});
}

QJsonObject McpDispatcher::opRepairRemoveFile(const RepairFileArgs &args)
{
    MediaRepairController *repair = m_controller->mediaRepair();
    if (!repair->reportFor(args.file).valid)
        return unknownRepairFile(args.file);
    repair->removeFile(args.file);
    return ok({{QStringLiteral("removed"), true}});
}

QJsonObject McpDispatcher::opRepairSetReference(const RepairSetReferenceArgs &args)
{
    MediaRepairController *repair = m_controller->mediaRepair();
    if (!repair->reportFor(args.file).valid)
        return unknownRepairFile(args.file);
    const QString assetId = args.asset.value_or(QString());
    const bool set = assetId.isEmpty()
                         ? repair->setReferencePath(args.file, localPath(args.path.value_or(QString())))
                         : repair->setReferenceAsset(args.file, assetId);
    if (!set)
        return err("bad_args", repair->lastError());
    return ok({{QStringLiteral("file"), args.file},
               {QStringLiteral("reference"), repair->reportFor(args.file).referencePath}});
}

QJsonObject McpDispatcher::opRepairScan(const RepairScanArgs &args)
{
    MediaRepairController *repair = m_controller->mediaRepair();
    if (!repair->reportFor(args.file).valid)
        return unknownRepairFile(args.file);
    if (args.reference
        && !repair->setReferencePath(args.file, localPath(*args.reference)))
        return err("bad_args", repair->lastError());
    const QString job = repair->scan(args.file);
    if (job.isEmpty())
        return err("failed", repair->lastError());
    return ok({{QStringLiteral("job_id"), job}, {QStringLiteral("file"), args.file}});
}

QJsonObject McpDispatcher::opRepairReport(const RepairReportArgs &args)
{
    MediaRepairController *repair = m_controller->mediaRepair();
    if (!repair->reportFor(args.file).valid)
        return unknownRepairFile(args.file);
    const MediaRepairReport r = repair->reportFor(args.file);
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
    if (r.scanned && args.layout.value_or(false)) {
        const int cells = args.cells.value_or(128);
        const QList<int> map = repair->blockMapFor(args.file, cells, r.carved);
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

QJsonObject McpDispatcher::opRepairExportFrames(const RepairExportFramesArgs &args)
{
    MediaRepairController *repair = m_controller->mediaRepair();
    if (!repair->reportFor(args.file).valid)
        return unknownRepairFile(args.file);
    QString directory = localPath(args.directory.value_or(QString()));
    if (directory.isEmpty())
        directory = repair->suggestedOutputPath(args.file, QStringLiteral("frames"));
    const QString format = repairImageFormatName(args.format.value_or(RepairImageFormat::png));
    const bool import = args.import.value_or(false);
    const QString job = repair->exportFrames(args.file, directory, args.first.value_or(0), args.last.value_or(-1),
                                             args.keys_only.value_or(false), format, import);
    if (job.isEmpty())
        return err("failed", repair->lastError());
    return ok({{QStringLiteral("job_id"), job}, {QStringLiteral("directory"), directory}});
}

QJsonObject McpDispatcher::opRepairRebuild(const RepairRebuildArgs &args)
{
    MediaRepairController *repair = m_controller->mediaRepair();
    if (!repair->reportFor(args.file).valid)
        return unknownRepairFile(args.file);
    QString output = localPath(args.output.value_or(QString()));
    if (output.isEmpty())
        output = repair->suggestedOutputPath(args.file, QStringLiteral("rebuild"));
    const QString job = repair->rebuildClip(args.file, output, args.fps.value_or(0), args.import.value_or(false));
    if (job.isEmpty())
        return err("failed", repair->lastError());
    return ok({{QStringLiteral("job_id"), job}, {QStringLiteral("output"), output}});
}

QJsonObject McpDispatcher::opRepairTrim(const RepairTrimArgs &args)
{
    MediaRepairController *repair = m_controller->mediaRepair();
    if (!repair->reportFor(args.file).valid)
        return unknownRepairFile(args.file);
    QString output = localPath(args.output.value_or(QString()));
    if (output.isEmpty())
        output = repair->suggestedOutputPath(args.file, QStringLiteral("trim"));
    const bool import = args.import.value_or(false);
    const QString job = repair->trimToClean(args.file, output, import);
    if (job.isEmpty())
        return err("failed", repair->lastError());
    const MediaRepairReport r = repair->reportFor(args.file);
    return ok({{QStringLiteral("job_id"), job},
               {QStringLiteral("output"), output},
               {QStringLiteral("in"), r.cleanInSeconds},
               {QStringLiteral("out"), r.cleanOutSeconds}});
}

// timeline

// timeline (McpDispatcherExtended)

QJsonObject McpDispatcher::opListHistory(const ListHistoryArgs &args)
{
    return m_controller->mcp()->listHistory(args.limit.value_or(20));
}

QJsonObject McpDispatcher::opUndoTo(const UndoToArgs &args)
{
    const QString hash = args.hash.value_or(QString()).trimmed();
    if (!hash.isEmpty())
        return historyJumpJson(m_controller->jumpToHistory(-1, hash));
    if (!args.index)
        return err("bad_args", QStringLiteral("index or hash required"));
    return historyJumpJson(m_controller->jumpToHistory(*args.index, {}));
}

QJsonObject McpDispatcher::opTakeSnapshot(const TakeSnapshotArgs &args)
{
    return historyTakeJson(m_controller->takeSnapshot(args.label.value_or(QString()).trimmed()));
}

QJsonObject McpDispatcher::opClearHistory(const ClearHistoryArgs &args)
{
    return m_controller->mcp()->clearHistory(args.keep_last.value_or(0));
}

QJsonObject McpDispatcher::opSetHistoryLimit(const SetHistoryLimitArgs &args)
{
    return historyLimitJson(m_controller->setHistoryLimit(args.reset.value_or(false), args.steps, args.persist));
}

QJsonObject McpDispatcher::opHistoryStats(const HistoryStatsArgs &args)
{
    const bool size = args.size.value_or(false);
    QJsonObject reply = drift::json::toObject(m_controller->historyStats(size));
    if (!size)
        reply.remove(QStringLiteral("json_bytes"));
    return reply;
}

QJsonObject McpDispatcher::opListSnapshots(const TimelineNoArgs &)
{
    return historySnapshotListJson(m_controller->listSnapshots());
}

QJsonObject McpDispatcher::opRestoreSnapshot(const RestoreSnapshotArgs &args)
{
    const QString hash = args.hash.trimmed();
    if (hash.isEmpty())
        return err("bad_args", QStringLiteral("hash required"));
    return historyJumpJson(m_controller->restoreSnapshot(hash));
}

QJsonObject McpDispatcher::opChanges(const ChangesArgs &args)
{
    const int limit = args.limit.value_or(50);
    m_controller->mcp()->startChangeFeed();
    if (!args.since)
        return ok({{QStringLiteral("revision"), m_controller->mcp()->revision()}, {QStringLiteral("changes"), QJsonArray()}});
    return m_controller->mcp()->changesSince(*args.since, limit);
}

QJsonObject McpDispatcher::opDiff(const DiffArgs &args)
{
    const QString from = args.from.trimmed();
    if (from.isEmpty())
        return err("bad_args", QStringLiteral("from required"));
    return m_controller->mcp()->diffStates(from, args.to.value_or(QString()).trimmed());
}

QJsonObject McpDispatcher::opMoveTrack(const MoveTrackArgs &args)
{
    m_controller->moveTrack(args.from, args.to);
    return ok({{QStringLiteral("from"), args.from}, {QStringLiteral("to"), args.to}});
}

QJsonObject McpDispatcher::opSetTrackWaveform(const SetTrackWaveformArgs &args)
{
    if (args.track < 0 || args.track >= m_controller->tracks().size())
        return err("not_found", QStringLiteral("No such track"));
    m_controller->setTrackClipDisplay(args.track, static_cast<int>(args.show ? Track::ClipDisplay::Waveform
                                                                             : Track::ClipDisplay::Both));
    return ok({{QStringLiteral("track"), args.track}, {QStringLiteral("show"), args.show}});
}

QJsonObject McpDispatcher::opSetTrackHeight(const SetTrackHeightArgs &args)
{
    if (args.track < 0 || args.track >= m_controller->tracks().size())
        return err("not_found", QStringLiteral("No such track"));
    m_controller->setTrackHeightScale(args.track, args.scale);
    return ok({{QStringLiteral("track"), args.track},
               {QStringLiteral("scale"), m_controller->trackHeightScale(args.track)}});
}

QJsonObject McpDispatcher::opSelectClip(const SelectClipArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->selectClip(ref.track, ref.clip);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opClearSelection(const TimelineNoArgs &)
{
    m_controller->clearSelection();
    return ok({});
}

QJsonObject McpDispatcher::opSelectAllClips(const TimelineNoArgs &)
{
    m_controller->selectAllClips();
    return ok({});
}

QJsonObject McpDispatcher::opCopySelection(const TimelineNoArgs &)
{
    m_controller->copySelection();
    return ok({});
}

QJsonObject McpDispatcher::opCutSelection(const TimelineNoArgs &)
{
    m_controller->cutSelection();
    return ok({});
}

QJsonObject McpDispatcher::opPasteAtPlayhead(const TimelineNoArgs &)
{
    const QSet<QString> before = clipIdSet(m_controller);
    m_controller->pasteAtPlayhead();
    return replyMintedClips(m_controller, before);
}

QJsonObject McpDispatcher::opSeparateAudio(const TimelineNoArgs &)
{
    if (!m_controller->canSeparateAudioSelection())
        return err("bad_args", QStringLiteral("No separable clip selected"));
    m_controller->separateAudioFromSelection();
    return ok({});
}

QJsonObject McpDispatcher::opUnlinkAudio(const TimelineNoArgs &)
{
    if (!m_controller->canUnlinkSelection())
        return err("bad_args", QStringLiteral("No linked clips selected"));
    m_controller->unlinkSelectedClips();
    return ok({});
}

QJsonObject McpDispatcher::opLinkClips(const TimelineNoArgs &)
{
    if (!m_controller->canLinkSelection())
        return err("bad_args", QStringLiteral("Select two or more unlinked clips first"));
    m_controller->linkSelectedClips();
    return ok({});
}

QJsonObject McpDispatcher::opMakeComposite(const MakeCompositeArgs &args)
{
    if (!m_controller->canMakeCompositeFromSelection())
        return err("bad_args", QStringLiteral(
            "Select clips on the main timeline first; composites cannot contain composites"));
    m_controller->makeCompositeFromSelection(args.name.value_or(QString()));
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

QJsonObject McpDispatcher::opDissolveComposite(const TimelineNoArgs &)
{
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

QJsonObject McpDispatcher::opOpenComposite(const OpenCompositeArgs &args)
{
    QString sequenceId;
    if (args.main.value_or(false)) {
        sequenceId.clear();
    } else if (args.sequence) {
        sequenceId = args.sequence->trimmed();
        if (sequenceId.isEmpty() || !m_controller->project()->hasSequence(sequenceId))
            return err("not_found", QStringLiteral("Unknown sequence"));
    } else {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return clipRefError(clipRef(args));
        const drift::Clip &clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
        if (clip.type != drift::ClipType::Composite)
            return err("type_mismatch", QStringLiteral("Not a composite clip"));
        sequenceId = clip.sequenceId;
    }
    m_controller->openSequence(sequenceId);
    return ok({{QStringLiteral("activeSequence"), m_controller->activeSequenceId()}});
}

QJsonObject McpDispatcher::opListComposites(const TimelineNoArgs &)
{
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

QJsonObject McpDispatcher::opNewTimeline(const NewTimelineArgs &args)
{
    QString name;
    if (args.name) {
        name = args.name->trimmed();
        if (name.isEmpty())
            return err("bad_args", QStringLiteral("name must be non-empty"));
    }
    QString folder = m_controller->bin()->currentFolderId();
    if (args.folder && !resolveFolder(*args.folder, &folder))
        return err("not_found", QStringLiteral("Unknown or ambiguous folder"));
    const QString assetId = m_controller->createTimeline(name, folder);
    const drift::MediaAsset *asset = assetId.isEmpty() ? nullptr : m_controller->project()->asset(assetId);
    if (!asset)
        return err("apply_failed", QStringLiteral("No timeline was made"));
    const QString sequenceId = asset->sequenceId;
    const QString assetName = asset->name;
    if (args.open.value_or(true))
        m_controller->openSequence(sequenceId);
    return ok({{QStringLiteral("sequence"), sequenceId},
               {QStringLiteral("asset"), assetId},
               {QStringLiteral("name"), assetName},
               {QStringLiteral("activeSequence"), m_controller->activeSequenceId()}});
}

QJsonObject McpDispatcher::opCloseTimeline(const CloseTimelineArgs &args)
{
    const QString sequenceId = args.sequence.trimmed();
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

QJsonObject McpDispatcher::opFlattenComposite(const FlattenCompositeArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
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

QJsonObject McpDispatcher::opMergeClips(const MergeClipsArgs &args)
{
    if (args.track) {
        if (!m_controller->canMergeAllSubtitlesOnTrack(*args.track))
            return err("bad_args", QStringLiteral("Track has fewer than two subtitle clips"));
        m_controller->mergeAllSubtitlesOnTrack(*args.track);
        return ok({});
    }
    if (!m_controller->canMergeSelection())
        return err("bad_args", QStringLiteral("Cannot merge selection"));
    m_controller->mergeSelectedClips();
    return ok({});
}

QJsonObject McpDispatcher::opAlignClipLeft(const TimelineNoArgs &)
{
    m_controller->alignSelectedClipLeft();
    return ok({});
}

QJsonObject McpDispatcher::opAlignClipRight(const TimelineNoArgs &)
{
    m_controller->alignSelectedClipRight();
    return ok({});
}

QJsonObject McpDispatcher::opSetClipName(const SetClipNameArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (args.name.trimmed().isEmpty())
        return err("bad_args", QStringLiteral("name required"));
    m_controller->setClipName(ref.track, ref.clip, args.name);
    return ok(clipFeedback(ref, {{QStringLiteral("name"), args.name}}));
}

QJsonObject McpDispatcher::opSetClipLabel(const SetClipLabelArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->setClipLabel(ref.track, ref.clip, args.label);
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    return ok(clipFeedback(after, {{QStringLiteral("label"),
                                    m_controller->project()->tracks().at(after.track).clips.at(after.clip).label}}));
}

QJsonObject McpDispatcher::opFindClips(const FindClipsArgs &args)
{
    // An explicit empty label finds the unlabelled clips.
    const bool byLabel = args.label.has_value();
    const QString label = args.label.value_or(QString()).trimmed();
    const QString name = args.name.value_or(QString()).trimmed();
    const QString kind = args.kind.value_or(QString()).trimmed();
    const int track = args.track.value_or(-1);
    if (args.track && (track < 0 || track >= m_controller->project()->tracks().size()))
        return err("not_found", QStringLiteral("No such track"));
    QString assetId;
    if (args.asset) {
        const int asset = resolveAsset(assetRefJson(*args.asset));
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

QJsonObject McpDispatcher::opAddBookmark(const AddBookmarkArgs &args)
{
    const QString label = args.label.value_or(QString());
    m_controller->addBookmark(args.at, label);
    return ok({{QStringLiteral("at"), args.at}, {QStringLiteral("label"), label}});
}

QJsonObject McpDispatcher::opRemoveBookmark(const RemoveBookmarkArgs &args)
{
    m_controller->removeBookmark(args.index);
    return ok({{QStringLiteral("removed"), args.index}});
}

QJsonObject McpDispatcher::opUpdateBookmark(const UpdateBookmarkArgs &args)
{
    const QList<drift::Bookmark> marks = m_controller->bookmarks();
    if (args.index >= marks.size())
        return err("not_found", QStringLiteral("No bookmark at index %1 (%2 bookmarks)").arg(args.index).arg(marks.size()));
    const drift::Bookmark &current = marks.at(args.index);
    const double at = args.at.value_or(current.seconds());
    const QString label = args.label.value_or(current.label);
    m_controller->updateBookmark(args.index, at, label);
    return ok({{QStringLiteral("index"), args.index}, {QStringLiteral("at"), at}, {QStringLiteral("label"), label}});
}

QJsonObject McpDispatcher::opGoToBookmark(const GoToBookmarkArgs &args)
{
    m_controller->goToBookmark(args.index);
    return ok({{QStringLiteral("index"), args.index}});
}

QJsonObject McpDispatcher::opBookmarkChapters(const BookmarkChaptersArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject mismatch = requireKind(ref, {QStringLiteral("video"), QStringLiteral("audio")},
                                                 "bookmark_chapters");
        !mismatch.isEmpty())
        return mismatch;
    const int added = m_controller->importClipChapters(ref.track, ref.clip);
    return ok({{QStringLiteral("added"), added},
               {QStringLiteral("bookmarks"), m_controller->bookmarks().size()}});
}

QJsonObject McpDispatcher::opFreezeFrame(const TimelineNoArgs &)
{
    const QSet<QString> before = clipIdSet(m_controller);
    m_controller->freezeFrameAtPlayhead();
    return replyMintedClips(m_controller, before);
}

QJsonObject McpDispatcher::opSetRipple(const SetRippleArgs &args)
{
    m_controller->setRippleEnabled(args.enabled);
    return ok({{QStringLiteral("ripple"), m_controller->rippleEnabled()}});
}

QJsonObject McpDispatcher::opCloseGap(const CloseGapArgs &args)
{
    if (args.all_tracks.value_or(false)) {
        if (args.at < 0)
            return err("bad_args", QStringLiteral("at must be >= 0"));
        const AppController::GapCloseResult closed =
            m_controller->closeGapAllTracksAt(args.track, qRound64(args.at * 1e6)); // rounded, not truncated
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
            const ClipRef ref = resolveClip(ClipRefArgs{.clip = id, .track = {}, .index = {}});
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
    m_controller->closeGap(args.track, args.at);
    return ok({});
}

QJsonObject McpDispatcher::opCloseGaps(const CloseGapsArgs &args)
{
    const drift::TimeUs fromUs = drift::secondsToUs(args.from.value_or(0.0));
    const drift::TimeUs toUs = args.to ? drift::secondsToUs(*args.to) : -1;
    if (args.to && toUs < fromUs)
        return err("bad_args", QStringLiteral("from must be >= 0 and to >= from"));
    const bool allTracks = args.all_tracks.value_or(false);
    const AppController::GapCloseResult closed = m_controller->closeGapsRippled(args.track, fromUs, toUs, allTracks);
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
        const ClipRef ref = resolveClip(ClipRefArgs{.clip = id, .track = {}, .index = {}});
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

QJsonObject McpDispatcher::opSetSnap(const SetSnapArgs &args)
{
    m_controller->setSnapEnabled(args.enabled);
    return ok({{QStringLiteral("snap"), m_controller->snapEnabled()}});
}

QJsonObject McpDispatcher::opSelectClips(const SelectClipsArgs &args)
{
    if (args.clips.isEmpty())
        return err("bad_args", QStringLiteral("clips required"));
    QList<ClipRefView> pairs;
    for (const QString &raw : args.clips) {
        const QString id = raw.trimmed();
        const QPair<int, int> loc = m_controller->mcp()->locateClip(id);
        if (loc.first < 0)
            return clipRefError(ClipRefArgs{.clip = id, .track = {}, .index = {}});
        pairs.append({loc.first, loc.second});
    }
    m_controller->setSelection(pairs);
    return ok({{QStringLiteral("n"), pairs.size()}});
}

// canvas

QJsonObject McpDispatcher::opSetFlip(const SetFlipArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!args.flipH && !args.flipV)
        return err("bad_args", QStringLiteral("flipH or flipV required"));
    const bool flipH = args.flipH.value_or(m_controller->clipAt(ref.track, ref.clip).flipH);
    const bool flipV = args.flipV.value_or(m_controller->clipAt(ref.track, ref.clip).flipV);
    m_controller->setClipFlip(ref.track, ref.clip, flipH, flipV);
    return ok(clipFeedback(ref, {{QStringLiteral("flipH"), flipH}, {QStringLiteral("flipV"), flipV}}));
}

QJsonObject McpDispatcher::opGetClipCrop(const GetClipCropArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("video"), QStringLiteral("image")}, "get_clip_crop");
        !wrong.isEmpty())
        return wrong;
    return ok(clipFeedback(ref, {{QStringLiteral("crop"), m_controller->mcp()->clipCrop(ref.track, ref.clip)}}));
}

QJsonObject McpDispatcher::opSetClipCrop(const SetClipCropArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("video"), QStringLiteral("image")}, "set_clip_crop");
        !wrong.isEmpty())
        return wrong;
    const QJsonObject crop = m_controller->mcp()->clipCrop(ref.track, ref.clip);

    double x = 0, y = 0, w = 1, h = 1, angle = 0;
    QString warning;
    if (!args.reset.value_or(false)) {
        angle = args.angle ? *args.angle : qQNaN();
        double sx = 1, sy = 1;
        if (args.units.value_or(CanvasCropUnits::normalized) == CanvasCropUnits::pixels) {
            sx = crop.value(QStringLiteral("sourceWidth")).toDouble();
            sy = crop.value(QStringLiteral("sourceHeight")).toDouble();
            if (sx <= 0 || sy <= 0)
                return err("unsupported", QStringLiteral("source size of %1 is unknown; use units normalized").arg(ref.id));
        }
        const auto field = [](const std::optional<double> &value, double current, double scale) {
            return value ? *value / scale : current;
        };
        x = field(args.x, crop.value(QStringLiteral("x")).toDouble(), sx);
        y = field(args.y, crop.value(QStringLiteral("y")).toDouble(), sy);
        w = field(args.w, crop.value(QStringLiteral("w")).toDouble(), sx);
        h = field(args.h, crop.value(QStringLiteral("h")).toDouble(), sy);
        if (!(w > 0) || !(h > 0))
            return err("bad_args", QStringLiteral("w and h must be > 0"));

        // Keep the window inside the turned picture. Default: on when only the angle is given
        // (an explicit window is the caller's choice); `fit` overrides either way.
        const bool boxGiven = args.x || args.y || args.w || args.h;
        const bool fit = args.fit.value_or(!boxGiven && !std::isnan(angle));
        const double finalAngle = std::isnan(angle) ? crop.value(QStringLiteral("angle")).toDouble() : angle;
        if (fit && drift::normalizedSourceAngle(finalAngle) != 0.0) {
            const double sw = crop.value(QStringLiteral("sourceWidth")).toDouble();
            const double sh = crop.value(QStringLiteral("sourceHeight")).toDouble();
            if (sw > 0 && sh > 0) {
                const QRectF fitted = drift::fitCropInsideRotation(drift::normalizedSourceFrame(x, y, w, h),
                                                                   drift::normalizedSourceAngle(finalAngle), sw, sh);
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

QJsonObject McpDispatcher::opSetBlendMode(const SetBlendModeArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString mode = toName(args.mode);
    m_controller->setClipBlendMode(ref.track, ref.clip, mode);
    return ok(clipFeedback(ref, {{QStringLiteral("mode"), mode}}));
}

QJsonObject McpDispatcher::opSetMask(const SetMaskArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    // The keys sent define the mask; omitted ones take their defaults. lockAspect is the user's
    // editing preference, not part of the look, so an omitted one keeps the clip's current
    // value: an agent that builds a mask from scratch must not clear it (jmn8718/Drift#78).
    drift::MaskView mask;
    if (!args.mask.lockAspect)
        mask.lockAspect = m_controller->clipMaskView(ref.track, ref.clip).lockAspect;
    if (args.mask.points)
        mask.points = drift::MaskVertexView::fromShapes(drift::appdetail::maskVerticesFromVariant(*args.mask.points));
    const CanvasMaskArgs &patch = args.mask;
    if (patch.shape)
        mask.shape = toName(*patch.shape);
    if (patch.op)
        mask.op = toName(*patch.op);
    if (patch.enabled)
        mask.enabled = *patch.enabled;
    if (patch.name)
        mask.name = *patch.name;
    if (patch.x)
        mask.x = *patch.x;
    if (patch.y)
        mask.y = *patch.y;
    if (patch.w)
        mask.w = *patch.w;
    if (patch.h)
        mask.h = *patch.h;
    if (patch.rotation)
        mask.rotation = *patch.rotation;
    if (patch.feather)
        mask.feather = *patch.feather;
    if (patch.roundness)
        mask.roundness = *patch.roundness;
    if (patch.invert)
        mask.invert = *patch.invert;
    if (patch.lockAspect)
        mask.lockAspect = *patch.lockAspect;
    if (patch.mediaPath)
        mask.mediaPath = *patch.mediaPath;
    if (patch.mediaFgrPath)
        mask.mediaFgrPath = *patch.mediaFgrPath;
    if (patch.mediaSrcOffsetUs)
        mask.mediaSrcOffsetUs = *patch.mediaSrcOffsetUs;
    if (patch.mediaFit)
        mask.mediaFit = toName(*patch.mediaFit);
    if (patch.mediaChannel)
        mask.mediaChannel = toName(*patch.mediaChannel);
    if (patch.sequenceId)
        mask.sequenceId = *patch.sequenceId;
    if (patch.mediaLoop)
        mask.mediaLoop = *patch.mediaLoop;
    if (patch.mediaTimeBase)
        mask.mediaTimeBase = *patch.mediaTimeBase == CanvasMaskTimeBase::host ? QStringLiteral("hostSource")
                                                                              : QStringLiteral("adjustment");
    m_controller->setClipMask(ref.track, ref.clip, mask);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opUseAsMask(const UseAsMaskArgs &args)
{
    const drift::Project *project = m_controller->project();
    if (!project->activeSequenceId().isEmpty())
        return err("bad_args", QStringLiteral("use_as_mask works on the main timeline only; call open_composite({main:true}) first"));
    QList<ClipRefView> refs;
    QStringList seen;
    for (const QString &raw : args.clips) {
        const QString id = raw.trimmed();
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

QJsonObject McpDispatcher::opConvertClipToMask(const ConvertClipToMaskArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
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

QJsonObject McpDispatcher::opSetFade(const SetFadeArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const ClipView clip = m_controller->clipAt(ref.track, ref.clip);
    const double fadeIn = args.in.value_or(clip.fadeIn);
    const double fadeOut = args.out.value_or(clip.fadeOut);
    m_controller->setClipFade(ref.track, ref.clip, fadeIn, fadeOut);
    return ok(clipFeedback(ref, {{QStringLiteral("in"), fadeIn}, {QStringLiteral("out"), fadeOut}}));
}

QJsonObject McpDispatcher::opSetFadeCurve(const SetFadeCurveArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const CanvasFadeEdge edge = args.edge.value_or(CanvasFadeEdge::both);
    if (args.points) {
        if (args.points->size() < 2)
            return err("bad_args", QStringLiteral("points needs at least two entries"));
        QList<FadeCurvePoint> points;
        for (const CanvasFadePointArgs &point : *args.points)
            points.append(FadeCurvePoint{point.t, point.g});
        if (m_controller->curves()->fadeActive())
            m_controller->curves()->endFade();
        for (const QString &one : edge == CanvasFadeEdge::both ? QStringList{QStringLiteral("in"), QStringLiteral("out")}
                                                               : QStringList{toName(edge)}) {
            m_controller->curves()->beginFade(ref.track, ref.clip, one);
            if (!m_controller->curves()->fadeActive())
                return err("bad_args", QStringLiteral("Clip cannot use a custom fade curve"));
            m_controller->curves()->setFadePoints(points);
            m_controller->curves()->applyFade();
            m_controller->curves()->endFade();
        }
        return ok(clipFeedback(ref));
    }
    if (!args.curve)
        return err("bad_args", QStringLiteral("curve or points required"));
    const QString curve = toName(*args.curve);
    m_controller->setClipFadeCurve(ref.track, ref.clip, toName(edge), curve);
    return ok(clipFeedback(ref, {{QStringLiteral("curve"), curve}}));
}

QJsonObject McpDispatcher::opSetClipSpeed(const SetClipSpeedArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->setClipSpeed(ref.track, ref.clip, args.speed))
        return err("bad_args", QStringLiteral("Speed applies to video, audio and composite clips"));
    return ok(clipFeedback(ref, {{QStringLiteral("speed"), args.speed}}));
}

QJsonObject McpDispatcher::opSetClipPreservePitch(const SetClipPreservePitchArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->setClipPreservePitch(ref.track, ref.clip, args.preservePitch))
        return err("bad_args", QStringLiteral("Preserve pitch applies to video and audio clips"));
    return ok(clipFeedback(ref, {{QStringLiteral("preservePitch"), args.preservePitch}}));
}

QJsonObject McpDispatcher::opSetClipReverse(const SetClipReverseArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->setClipReverse(ref.track, ref.clip, args.reverse);
    return ok(clipFeedback(ref, {{QStringLiteral("reverse"), args.reverse}}));
}

QJsonObject McpDispatcher::opSetClipLoop(const SetClipLoopArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->setClipLoop(ref.track, ref.clip, args.loop))
        return err("bad_args", QStringLiteral("Only video and audio clips without a speed curve can loop"));
    const drift::Clip &clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
    return ok(clipFeedback(ref, {{QStringLiteral("loop"), args.loop},
                                 {QStringLiteral("duration"), drift::usToSeconds(clip.timelineDuration)}}));
}

QJsonObject McpDispatcher::opSetClipEnabled(const SetClipEnabledArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->setClipEnabled(ref.track, ref.clip, args.enabled);
    return ok(clipFeedback(ref, {{QStringLiteral("enabled"), args.enabled}}));
}

QJsonObject McpDispatcher::opCancelReverseRender(const CancelReverseRenderArgs &)
{
    m_controller->cancelReverseRender();
    return ok({{QStringLiteral("cancelled"), true}});
}

QJsonObject McpDispatcher::opSetAnimation(const SetAnimationArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString which = toName(args.which);
    QVariantMap patch;
    if (args.kind)
        patch.insert(QStringLiteral("kind"), *args.kind);
    if (args.duration)
        patch.insert(QStringLiteral("duration"), *args.duration);
    if (args.ease)
        patch.insert(QStringLiteral("ease"), toName(*args.ease));
    if (args.curve)
        patch.insert(QStringLiteral("curve"), toName(*args.curve));
    if (patch.isEmpty())
        return err("bad_args", QStringLiteral("At least one animation field required"));
    if (patch.value(QStringLiteral("kind")).toString() == QLatin1String("fade")) {
        m_controller->applyClipAnimationPreset(ref.track, ref.clip, which, QStringLiteral("fade"));
        if (patch.contains(QStringLiteral("duration"))) {
            const ClipView clip = m_controller->clipAt(ref.track, ref.clip);
            const double seconds = patch.value(QStringLiteral("duration")).toDouble();
            const bool isIn = args.which == CanvasAnimWhich::animIn;
            m_controller->setClipFade(ref.track, ref.clip, isIn ? seconds : clip.fadeIn,
                                      isIn ? clip.fadeOut : seconds);
        }
        if (patch.contains(QStringLiteral("curve")))
            m_controller->setClipFadeCurve(ref.track, ref.clip,
                                           args.which == CanvasAnimWhich::animIn ? QStringLiteral("in")
                                                                                 : QStringLiteral("out"),
                                           patch.value(QStringLiteral("curve")).toString());
        return ok(clipFeedback(ref, {{QStringLiteral("which"), which}}));
    }
    m_controller->setClipAnimation(ref.track, ref.clip, which, patch);
    return ok(clipFeedback(ref, {{QStringLiteral("which"), which}}));
}

QJsonObject McpDispatcher::opSetShapeStyle(const SetShapeStyleArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("shape")}, "set_shape_style"); !wrong.isEmpty())
        return wrong;
    const QVariantMap style = shapeStylePatch(args.style);
    if (style.contains(QStringLiteral("kind"))) {
        const QString kind = style.value(QStringLiteral("kind")).toString();
        if (!drift::shapeCatalogEntry(kind) && drift::shapeKindToString(drift::shapeKindFromString(kind)) != kind)
            return err("bad_args", QStringLiteral("unknown shape kind \"%1\"").arg(kind));
    }
    if (style.contains(QStringLiteral("path"))) {
        QVector<drift::ShapeContour> contours;
        if (const auto parsed = drift::contoursFromSvgPath(style.value(QStringLiteral("path")).toString(), &contours, nullptr); !parsed)
            return err("bad_args", QStringLiteral("path: %1").arg(parsed.error()));
    }
    m_controller->setShapeStyle(ref.track, ref.clip, entriesFromMap(style));
    return ok(clipFeedback(ref));
}

// The *_text_layer and *_shape_layer spellings are one set of tools: the shading stack is
// the same on both clip kinds, and the controller dispatches on the clip.
QJsonObject McpDispatcher::opAddShapeLayer(const AddShapeLayerArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString id = m_controller->addStyleLayer(ref.track, ref.clip, toName(args.kind), args.at.value_or(-1));
    if (id.isEmpty())
        return err("bad_args", QStringLiteral("not a text or shape clip"));
    // `id` in the feedback is the clip's; the new layer's goes under its own key.
    return ok(clipFeedback(ref, {{QStringLiteral("layerId"), id}}));
}

QJsonObject McpDispatcher::opSetShapeLayer(const SetShapeLayerArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    QVariantMap layer = styleLayerPatch(args.layer);
    if (args.id)
        layer.insert(QStringLiteral("id"), *args.id);
    else if (args.index)
        layer.insert(QStringLiteral("index"), *args.index);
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

QJsonObject McpDispatcher::opRemoveShapeLayer(const RemoveShapeLayerArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->removeStyleLayer(ref.track, ref.clip, args.id))
        return err("bad_args", QStringLiteral("no such layer"));
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opMoveShapeLayer(const MoveShapeLayerArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->moveStyleLayer(ref.track, ref.clip, args.id, args.to);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opDuplicateShapeLayer(const DuplicateShapeLayerArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString id = m_controller->duplicateStyleLayer(ref.track, ref.clip, args.id);
    if (id.isEmpty())
        return err("bad_args", QStringLiteral("no such layer, or not a text or shape clip"));
    return ok(clipFeedback(ref, {{QStringLiteral("layerId"), id}}));
}

QJsonObject McpDispatcher::opSetClipOrientation(const SetClipOrientationArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("video")}, "set_clip_orientation"); !wrong.isEmpty())
        return wrong;
    m_controller->setClipOrientation(ref.track, ref.clip, args.degrees);
    const ClipView clip = m_controller->clipAt(ref.track, ref.clip);
    return ok(clipFeedback(ref, {{QStringLiteral("orientation"), clip.orientation},
                                 {QStringLiteral("rotationCorrection"), clip.rotationCorrection}}));
}

QJsonObject McpDispatcher::opStabilizeClip(const StabilizeClipArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (args.smoothing)
        m_controller->stabilize()->setSmoothing(ref.track, ref.clip, *args.smoothing);
    if (args.tripod)
        m_controller->stabilize()->setTripod(ref.track, ref.clip, *args.tripod);
    if (args.mode)
        m_controller->stabilize()->setMode(ref.track, ref.clip, toName(*args.mode));
    m_controller->stabilize()->run(ref.track, ref.clip);
    return ok(clipFeedback(ref, {{QStringLiteral("started"), true}}));
}

QJsonObject McpDispatcher::opCancelStabilize(const CancelStabilizeArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->stabilize()->cancel(ref.track, ref.clip);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opRemoveStabilize(const RemoveStabilizeArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const drift::Clip &clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
    if (clip.stabilizeAppliedSmoothing < 0
        || clip.stabilizeAppliedMode != drift::StabilizeMode::Keyframes)
        return err("not_keyframe_stabilized",
                   QStringLiteral("Only keyframe stabilization can be removed; a stabilized "
                                  "video is a bin asset, so point the clip back at the original"));
    m_controller->stabilize()->remove(ref.track, ref.clip);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opAutoReframe(const AutoReframeArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    double aspect = args.aspect.value_or(0.0);
    if (aspect <= 0.01) {
        const double h = args.height.value_or(0);
        if (h > 0.0)
            aspect = args.width.value_or(0) / h;
    }
    const QString mode = toName(args.mode.value_or(CanvasReframeMode::face));
    const QVariantMap result = m_controller->autoReframeClip(ref.track, ref.clip, aspect, mode);
    if (result.contains(QStringLiteral("error")))
        return opFailure(result);
    return ok(QJsonObject::fromVariantMap(result));
}

// playback

namespace {

QString bakeQualityName(int preset)
{
    static const QStringList qualityNames = {QStringLiteral("compact"), QStringLiteral("balanced"),
                                             QStringLiteral("high")};
    return qualityNames.at(qBound(0, preset, 2));
}

// Every bake reply ends with the queue state, as list_bakes gives it.
QJsonObject bakeReply(BakeController *bakes, QJsonObject out)
{
    out.insert(QStringLiteral("busy"), bakes->busy());
    out.insert(QStringLiteral("queued"), bakes->queuedCount());
    return ok(out);
}

QJsonObject bakeCacheError(BakeController *bakes, const QString &message)
{
    return !bakes->busy() && bakes->queuedCount() == 0 ? err("io_error", message) : QJsonObject();
}

QStringList bakeIds(BakeController *bakes)
{
    QStringList ids;
    for (const drift::BakeEntry &row : bakes->bakes())
        ids.append(row.id);
    return ids;
}

} // namespace

QJsonObject McpDispatcher::opListBakes(const PlaybackNoArgs &)
{
    BakeController *bakes = m_controller->bakes();
    bakes->refreshStale();
    QJsonArray rows;
    for (const drift::BakeEntry &b : bakes->bakes()) {
        QJsonObject row{{QStringLiteral("id"), b.id},
                        {QStringLiteral("start"), b.start},
                        {QStringLiteral("end"), b.end},
                        {QStringLiteral("state"), b.state},
                        {QStringLiteral("bytes"), b.bytes},
                        {QStringLiteral("quality"), bakeQualityName(b.quality)},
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
                    {QStringLiteral("quality"), bakeQualityName(bakes->bakeQuality())}};
    if (bakes->busy())
        out.insert(QStringLiteral("progress"), bakes->progress());
    return bakeReply(bakes, out);
}

QJsonObject McpDispatcher::opBakeRange(const BakeRangeArgs &args)
{
    BakeController *bakes = m_controller->bakes();
    if (!m_controller->activeSequenceId().isEmpty())
        return err("bad_args", QStringLiteral("Bakes are of the main timeline: open_composite({main:true}) first"));
    if (args.to <= args.from)
        return err("bad_args", QStringLiteral("to must be greater than from"));
    const int fps = qMax(1, m_controller->project()->fps());
    // Clamped first, so a huge value can't overflow the microsecond conversion.
    const double end = drift::usToSeconds(m_controller->project()->sequenceDurationUs({}));
    const auto f = bakes->bakeRange(drift::secondsToUs(qMin(args.from, end)), drift::secondsToUs(qMin(args.to, end)));
    if (f.second <= f.first)
        return err("bad_args", QStringLiteral("Nothing to bake: the range holds no frame of the main timeline "
                                              "(it ends at %1 s)").arg(end));
    if (const QJsonObject e = bakeCacheError(bakes, m_controller->lastMessage()); !e.isEmpty())
        return e;
    return bakeReply(bakes, {{QStringLiteral("start"), double(f.first) / fps}, {QStringLiteral("end"), double(f.second) / fps}});
}

QJsonObject McpDispatcher::opRebake(const RebakeArgs &args)
{
    BakeController *bakes = m_controller->bakes();
    const bool hasId = args.id.has_value();
    const bool stale = args.stale.value_or(false);
    if (hasId == stale)
        return err("bad_args", QStringLiteral("Pass exactly one of id or stale:true"));
    if (bakes->busy() || bakes->queuedCount() > 0)
        return err("conflict", QStringLiteral("A bake is running: wait_idle({kinds:[\"bake\"]}) or cancel_bake first"));
    bakes->refreshStale();
    if (stale) {
        const int n = bakes->rebakeAllStale();
        if (n > 0)
            if (const QJsonObject e = bakeCacheError(bakes, m_controller->lastMessage()); !e.isEmpty())
                return e;
        return bakeReply(bakes, {{QStringLiteral("n"), n}});
    }
    const QString id = *args.id;
    if (id == QLatin1String("pending") || !bakeIds(bakes).contains(id))
        return err("not_found", QStringLiteral("No bake %1; read ids from list_bakes (\"pending\" is the running "
                                               "bake, which has no id yet)").arg(id));
    const int fps = qMax(1, m_controller->project()->fps());
    const auto f = bakes->rebakeRange(id);
    if (f.second <= f.first)
        return err("bad_args", QStringLiteral("Bake %1 now lies past the end of the main timeline; delete_bake it").arg(id));
    if (const QJsonObject e = bakeCacheError(bakes, m_controller->lastMessage()); !e.isEmpty())
        return e;
    return bakeReply(bakes, {{QStringLiteral("start"), double(f.first) / fps}, {QStringLiteral("end"), double(f.second) / fps}});
}

QJsonObject McpDispatcher::opDeleteBake(const DeleteBakeArgs &args)
{
    BakeController *bakes = m_controller->bakes();
    bakes->refreshStale();
    const bool hasId = args.id.has_value();
    const bool all = args.all.value_or(false);
    if (hasId == all)
        return err("bad_args", QStringLiteral("Pass exactly one of id or all:true"));
    if (all) {
        QJsonArray deleted;
        for (const QString &id : bakeIds(bakes)) {
            if (id != QLatin1String("pending"))
                deleted.append(id);
        }
        const bool wasBusy = bakes->busy();
        bakes->deleteAllBakes();
        QJsonObject out{{QStringLiteral("deleted"), deleted}};
        if (wasBusy)
            out.insert(QStringLiteral("pending"), true);
        return bakeReply(bakes, out);
    }
    if (bakes->busy())
        return err("conflict", QStringLiteral("A bake is running: cancel_bake or wait_idle({kinds:[\"bake\"]}) first"));
    const QString id = *args.id;
    if (!bakeIds(bakes).contains(id))
        return err("not_found", QStringLiteral("No bake %1; read ids from list_bakes").arg(id));
    bakes->deleteBake(id);
    return bakeReply(bakes, {{QStringLiteral("deleted"), QJsonArray{id}}});
}

QJsonObject McpDispatcher::opCancelBake(const PlaybackNoArgs &)
{
    BakeController *bakes = m_controller->bakes();
    const bool had = bakes->busy() || bakes->queuedCount() > 0;
    bakes->cancelBake();
    return bakeReply(bakes, {{QStringLiteral("cancelled"), had}});
}

QJsonObject McpDispatcher::opSetLoopWorkArea(const SetLoopWorkAreaArgs &args)
{
    m_controller->setLoopWorkAreaEnabled(args.enabled);
    return ok({{QStringLiteral("loop"), m_controller->loopWorkAreaEnabled()}});
}

// text

static QString textAnimSlotName(TextAnimSlot slot)
{
    static constexpr const char *names[] = {"in", "out", "loop"};
    return QLatin1String(names[int(slot)]);
}

QJsonObject McpDispatcher::opListTitleTemplates(const ListTitleTemplatesArgs &)
{
    QJsonArray templates;
    for (const drift::TitleTemplateView &tpl : m_controller->titleTemplates()) {
        templates.append(drift::json::toObject(tpl));
    }
    return ok({{QStringLiteral("templates"), templates}});
}

QJsonObject McpDispatcher::opInsertTitleTemplate(const InsertTitleTemplateArgs &args)
{
    const QVariantMap result = m_controller->insertTitleTemplate(
        args.template_.trimmed(), args.at.value_or(-1.0), args.texts.value_or(QVariantMap()));
    if (result.contains(QStringLiteral("error")))
        return opFailure(result);
    return ok({{QStringLiteral("clips"), QJsonArray::fromStringList(result.value(QStringLiteral("clips")).toStringList())},
               {QStringLiteral("start"), result.value(QStringLiteral("start")).toDouble()},
               {QStringLiteral("duration"), result.value(QStringLiteral("duration")).toDouble()},
               {QStringLiteral("text_clip"), result.value(QStringLiteral("text_clip")).toString()}});
}

QJsonObject McpDispatcher::opSaveTitleTemplate(const SaveTitleTemplateArgs &args)
{
    QStringList ids;
    for (const QString &id : args.clips.value_or(std::vector<QString>()))
        ids.append(id);
    const QVariantMap result = m_controller->saveClipsAsTitleTemplate(
        ids, args.name.trimmed(), args.category.value_or(QString()).trimmed());
    if (result.contains(QStringLiteral("error")))
        return opFailure(result);
    return ok(QJsonObject::fromVariantMap(result));
}

QJsonObject McpDispatcher::opListTextPresets(const ListTextPresetsArgs &args)
{
    // Flatten the searchable facts so q can match the font or an animation id too.
    QVariantList rows;
    for (const drift::TextPresetView &preset : m_controller->textPresets()) {
        QVariantMap row = drift::json::toVariant(preset).toMap();
        row.insert(QStringLiteral("font"), preset.style.fontFamily);
        row.insert(QStringLiteral("accentRule"), preset.style.accent.rule);
        rows.append(row);
    }
    return filterCatalog(rows, args.q.value_or(QString()).trimmed(), 0, "presets", compactTextPresetItem);
}

QJsonObject McpDispatcher::opListFonts(const ListFontsArgs &args)
{
    QVariantList families;
    for (const drift::FontFamilyView &family : m_controller->fontCatalog())
        families.append(drift::json::toVariant(family));
    return filterCatalog(families, args.q.value_or(QString()).trimmed(), qBound(1, args.limit.value_or(100), 2000),
                         "fonts", compactFontItem);
}

QJsonObject McpDispatcher::opAddTextLayer(const AddTextLayerArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    static constexpr const char *kinds[] = {"fill", "stroke", "shadow", "glow", "extrude"};
    const QString id = m_controller->addStyleLayer(ref.track, ref.clip, QLatin1String(kinds[int(args.kind)]),
                                                   args.at.value_or(-1));
    if (id.isEmpty())
        return err("bad_args", QStringLiteral("not a text or shape clip"));
    // `id` in the feedback is the clip's; the new layer's goes under its own key.
    return ok(clipFeedback(ref, {{QStringLiteral("layerId"), id}}));
}

QJsonObject McpDispatcher::opSetTextLayer(const SetTextLayerArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    QVariantMap layer = args.layer;
    if (args.id)
        layer.insert(QStringLiteral("id"), *args.id);
    else if (args.index)
        layer.insert(QStringLiteral("index"), *args.index);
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

QJsonObject McpDispatcher::opRemoveTextLayer(const RemoveTextLayerArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->removeStyleLayer(ref.track, ref.clip, args.id))
        return err("bad_args", QStringLiteral("no such layer"));
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opMoveTextLayer(const MoveTextLayerArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->moveStyleLayer(ref.track, ref.clip, args.id, args.to);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opDuplicateTextLayer(const DuplicateTextLayerArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString id = m_controller->duplicateStyleLayer(ref.track, ref.clip, args.id);
    if (id.isEmpty())
        return err("bad_args", QStringLiteral("no such layer, or not a text or shape clip"));
    return ok(clipFeedback(ref, {{QStringLiteral("layerId"), id}}));
}

QJsonObject McpDispatcher::opListTextLooks(const ListTextLooksArgs &)
{
    return ok({{QStringLiteral("looks"), paramCatalogJson(m_controller->textLooks())}});
}

QJsonObject McpDispatcher::opApplyTextLook(const ApplyTextLookArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")}, "apply_text_look"); !wrong.isEmpty())
        return wrong;
    const QString &look = args.look;
    if (!drift::textLookForId(look))
        return err("bad_args", QStringLiteral("unknown look '%1'").arg(look));
    const QVariantMap params = args.params.value_or(QVariantMap());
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

QJsonObject McpDispatcher::opListTextAnimations(const ListTextAnimationsArgs &args)
{
    const QString q = args.q.value_or(QString()).trimmed().toLower();
    QJsonArray presets;
    for (const drift::TextAnimationPresetView &preset :
         m_controller->textAnimationPresets(args.which ? textAnimSlotName(*args.which) : QString())) {
        if (!q.isEmpty() && !preset.id.contains(q) && !preset.label.toLower().contains(q))
            continue;
        QVariantMap m = drift::json::toVariant(preset).toMap();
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

QJsonObject McpDispatcher::lockedTextAnimationError(const ClipRef &ref, const QString &which,
                                                    const QVariantMap &patch) const
{
    if (patch.contains(QStringLiteral("animators")))
        return {};
    const drift::TextAnimationSet &set =
        m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).textStyle.animation;
    const drift::TextAnimationSlot &slot = which == QLatin1String("in")    ? set.in
                                           : which == QLatin1String("out") ? set.out
                                                                           : set.loop;
    const QString preset = patch.value(QStringLiteral("preset"), slot.presetId).toString();
    const QList<drift::TextAnimationPresetView> views = m_controller->textAnimationPresets(which);
    const auto view = std::find_if(views.cbegin(), views.cend(),
                                   [&](const drift::TextAnimationPresetView &v) { return v.id == preset; });
    if (view == views.cend())
        return {};

    const QVariantMap params = patch.value(QStringLiteral("params")).toMap();
    // The value the preset or the slot already has changes nothing: inspect reports it, so a style
    // read there can be sent back.
    const auto changes = [&](const QString &key, const QVariant &given) {
        const QVariant value = given.typeId() == QMetaType::QVariantMap ? given.toMap().value(QStringLiteral("value")) : given;
        const auto same = [&value](const QVariant &held) {
            bool numeric = false;
            const double number = held.toDouble(&numeric);
            return numeric ? qAbs(number - value.toDouble()) < 1e-6 : held.toString() == value.toString();
        };
        for (const drift::TextParamSpecView &spec : view->params) {
            if (spec.id == key && same(spec.defaultValue))
                return false;
        }
        const auto held = slot.params.constFind(key);
        if (preset != slot.presetId || held == slot.params.constEnd())
            return true;
        return !same(held->type == drift::VectorSlotValue::Type::Scalar ? QVariant(held->scalar) : QVariant(held->text));
    };
    QStringList locked;
    for (const auto &[key, isLocked] : {std::pair{QStringLiteral("unit"), view->unitLocked},
                                        std::pair{QStringLiteral("order"), view->orderLocked},
                                        std::pair{QStringLiteral("ease"), view->easeLocked},
                                        std::pair{QStringLiteral("stagger"), view->staggerLocked},
                                        std::pair{QStringLiteral("duration"), view->durationLocked}}) {
        if (isLocked
            && ((patch.contains(key) && changes(key, patch.value(key)))
                || (params.contains(key) && changes(key, params.value(key)))))
            locked.append(key);
    }
    if (locked.isEmpty())
        return {};
    return err("bad_args", QStringLiteral("preset '%1' locks %2; see its flags in list_text_animations")
                               .arg(preset, locked.join(QStringLiteral(", "))));
}

QJsonObject McpDispatcher::opSetTextAnimation(const SetTextAnimationArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")}, "set_text_animation"); !wrong.isEmpty())
        return wrong;
    const QString which = textAnimSlotName(args.which);
    static constexpr const char *units[] = {"block", "character", "word", "line"};
    static constexpr const char *orders[] = {"forward", "backward", "centerOut", "random"};
    static constexpr const char *eases[] = {"linear", "easeIn", "easeOut", "easeInOut", "back", "bounce", "smooth"};
    QVariantMap patch;
    if (args.preset)
        patch.insert(QStringLiteral("preset"), *args.preset);
    if (args.params)
        patch.insert(QStringLiteral("params"), *args.params);
    if (args.duration)
        patch.insert(QStringLiteral("duration"), *args.duration);
    if (args.stagger)
        patch.insert(QStringLiteral("stagger"), *args.stagger);
    if (args.unit)
        patch.insert(QStringLiteral("unit"), QLatin1String(units[int(*args.unit)]));
    if (args.order)
        patch.insert(QStringLiteral("order"), QLatin1String(orders[int(*args.order)]));
    if (args.ease)
        patch.insert(QStringLiteral("ease"), QLatin1String(eases[int(*args.ease)]));
    if (args.period)
        patch.insert(QStringLiteral("period"), *args.period);
    if (args.amount)
        patch.insert(QStringLiteral("amount"), *args.amount);
    if (args.delay)
        patch.insert(QStringLiteral("delay"), *args.delay);
    if (args.durationOverride)
        patch.insert(QStringLiteral("durationOverride"), *args.durationOverride);
    if (args.keepControls)
        patch.insert(QStringLiteral("keepControls"), *args.keepControls);
    if (args.enabled)
        patch.insert(QStringLiteral("enabled"), *args.enabled);
    if (args.animators)
        patch.insert(QStringLiteral("animators"), *args.animators);
    if (args.preset) {
        const QString &preset = *args.preset;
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
    if (const QJsonObject locked = lockedTextAnimationError(ref, which, patch); !locked.isEmpty())
        return locked;
    m_controller->patchTextAnimationSlot(ref.track, ref.clip, which, patch);
    return ok(clipFeedback(ref, {{QStringLiteral("which"), which}}));
}

QJsonObject McpDispatcher::opClearTextAnimation(const ClearTextAnimationArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")}, "clear_text_animation"); !wrong.isEmpty())
        return wrong;
    m_controller->clearTextAnimationSlot(ref.track, ref.clip, textAnimSlotName(args.which));
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opImportTextAnimation(const ImportTextAnimationArgs &args)
{
    if (args.path.isEmpty())
        return err("bad_args", QStringLiteral("path required"));
    const drift::TextAnimationImportView result = m_controller->importTextAnimationPreset(
        QUrl::fromLocalFile(args.path), args.which ? textAnimSlotName(*args.which) : QString());
    if (!result.ok)
        return err("bad_args", result.error);
    return ok({{QStringLiteral("id"), result.id}, {QStringLiteral("unsupported"), QJsonArray::fromStringList(result.unsupported)}});
}

QJsonObject McpDispatcher::opApplyTextStyleToAll(const ApplyTextStyleToAllArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")}, "apply_text_style_to_all"); !wrong.isEmpty())
        return wrong;
    const bool project = args.scope.value_or(TextStyleScope::track) == TextStyleScope::project;
    const int changed = m_controller->applyTextStyleToCaptions(ref.track, ref.clip,
                                                               project ? QStringLiteral("project") : QStringLiteral("track"));
    return ok(clipFeedback(ref, {{QStringLiteral("changed"), changed}}));
}

QJsonObject McpDispatcher::opListTextScripts(const ListTextScriptsArgs &)
{
    QJsonArray list;
    for (const drift::TextScriptPreset &preset : drift::textScriptPresets()) {
        list.append(QJsonObject{{QStringLiteral("id"), preset.id},
                                {QStringLiteral("name"), preset.label},
                                {QStringLiteral("script"), preset.script}});
    }
    return ok({{QStringLiteral("presets"), list}});
}

QJsonObject McpDispatcher::opSetTextScript(const SetTextScriptArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    QString script = args.script.value_or(QString());
    const QString presetId = args.preset.value_or(QString()).trimmed();
    if (!presetId.isEmpty()) {
        const drift::TextScriptPreset *preset = drift::textScriptPreset(presetId);
        if (!preset)
            return err("not_found", QStringLiteral("No text script preset %1 - call list_text_scripts").arg(presetId));
        script = preset->script;
    }
    if (!args.script && presetId.isEmpty())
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

QJsonObject McpDispatcher::opApplyTextPreset(const ApplyTextPresetArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")}, "apply_text_preset"); !wrong.isEmpty())
        return wrong;
    const QString preset = args.preset.trimmed();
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

QJsonObject McpDispatcher::opApplyUserTextPreset(const ApplyUserTextPresetArgs &args)
{
    return opApplyTextPreset({args.clip, args.track, args.index, args.preset});
}

QJsonObject McpDispatcher::opListUserTextPresets(const ListUserTextPresetsArgs &)
{
    return ok({{QStringLiteral("presets"), compactCatalogList(drift::json::toVariantList(m_controller->userTextPresets()))}});
}

QJsonObject McpDispatcher::opUpdateTextPreset(const UpdateTextPresetArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")},
                                              "update_text_preset"); !wrong.isEmpty())
        return wrong;
    const auto result = m_controller->updateTextStylePreset(ref.track, ref.clip, args.scope);
    if (!result.value(QStringLiteral("ok")).toBool())
        return err("bad_args", result.value(QStringLiteral("error")).toString());
    return QJsonObject::fromVariantMap(result);
}

QJsonObject McpDispatcher::opApplySavedTextPreset(const ApplySavedTextPresetArgs &args)
{
    const QVariantMap result = m_controller->applySavedTextPreset(args.preset, args.skipLocalChanges.value_or(true));
    if (!result.value(QStringLiteral("ok")).toBool())
        return err("bad_args", result.value(QStringLiteral("error")).toString());
    return QJsonObject::fromVariantMap(result);
}

QJsonObject McpDispatcher::opRefreshTextStyle(const RefreshTextStyleArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")},
                                              "refresh_text_style"); !wrong.isEmpty())
        return wrong;
    const bool updated = m_controller->refreshTextStyle(ref.track, ref.clip, args.resetLocalChanges.value_or(false));
    return ok({{QStringLiteral("updated"), updated}});
}

QJsonObject McpDispatcher::opSaveTextPreset(const SaveTextPresetArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString label = args.label.trimmed();
    if (label.isEmpty())
        return err("bad_args", QStringLiteral("label required"));
    const QString id = m_controller->saveTextStyleAsPreset(ref.track, ref.clip, label);
    if (id.isEmpty())
        return err("bad_args", QStringLiteral("Could not save text preset"));
    return ok({{QStringLiteral("id"), id}, {QStringLiteral("label"), label}});
}

QJsonObject McpDispatcher::opRenameUserTextPreset(const RenameUserTextPresetArgs &args)
{
    const QString preset = args.preset.trimmed();
    if (!drift::isUserTextPresetId(preset) || !drift::textPresetForId(preset))
        return err("not_found", QStringLiteral("No user text preset \"%1\"; see list_user_text_presets").arg(preset));
    const QString label = args.label.trimmed();
    if (label.isEmpty())
        return err("bad_args", QStringLiteral("label required"));
    if (!m_controller->renameUserTextPreset(preset, label))
        return err("bad_args", QStringLiteral("Could not rename the preset"));
    return ok({{QStringLiteral("id"), preset}, {QStringLiteral("label"), label}});
}

QJsonObject McpDispatcher::opDeleteUserTextPreset(const DeleteUserTextPresetArgs &args)
{
    const QString preset = args.preset.trimmed();
    if (!drift::isUserTextPresetId(preset) || !drift::textPresetForId(preset))
        return err("not_found", QStringLiteral("No user text preset \"%1\"; see list_user_text_presets").arg(preset));
    if (!m_controller->deleteUserTextPreset(preset))
        return err("bad_args", QStringLiteral("Could not delete the preset"));
    return ok({{QStringLiteral("id"), preset}, {QStringLiteral("deleted"), true}});
}

QJsonObject McpDispatcher::opExportUserTextPreset(const ExportUserTextPresetArgs &args)
{
    const QString preset = args.preset.trimmed();
    if (!drift::isUserTextPresetId(preset) || !drift::textPresetForId(preset))
        return err("not_found", QStringLiteral("No user text preset \"%1\"; see list_user_text_presets").arg(preset));
    const QString path = localPath(args.path);
    if (path.isEmpty() || !QDir::isAbsolutePath(path))
        return err("bad_args", QStringLiteral("path must be absolute"));
    if (!m_controller->exportUserTextPreset(preset, QUrl::fromLocalFile(path)))
        return err("bad_args", QStringLiteral("Could not write %1").arg(path));
    return ok({{QStringLiteral("id"), preset}, {QStringLiteral("path"), path}});
}

QJsonObject McpDispatcher::opImportUserTextPreset(const ImportUserTextPresetArgs &args)
{
    const QString path = localPath(args.path);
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

QJsonObject McpDispatcher::opRenameTextAnimationPreset(const RenameTextAnimationPresetArgs &args)
{
    const QString preset = args.preset.trimmed();
    if (!drift::TextAnimationPresetCatalog::instance().presetForId(preset) || !preset.startsWith(QLatin1String("user:")))
        return err("not_found", QStringLiteral("No user animation preset \"%1\"; user: ids come from import_text_animation").arg(preset));
    const QString label = args.label.trimmed();
    if (label.isEmpty())
        return err("bad_args", QStringLiteral("label required"));
    if (!m_controller->renameUserTextAnimationPreset(preset, label))
        return err("bad_args", QStringLiteral("Could not rename the preset"));
    return ok({{QStringLiteral("id"), preset}, {QStringLiteral("label"), label}});
}

QJsonObject McpDispatcher::opDeleteTextAnimationPreset(const DeleteTextAnimationPresetArgs &args)
{
    const QString preset = args.preset.trimmed();
    if (!drift::TextAnimationPresetCatalog::instance().presetForId(preset) || !preset.startsWith(QLatin1String("user:")))
        return err("not_found", QStringLiteral("No user animation preset \"%1\"; user: ids come from import_text_animation").arg(preset));
    if (!m_controller->deleteUserTextAnimationPreset(preset))
        return err("bad_args", QStringLiteral("Could not delete the preset"));
    return ok({{QStringLiteral("id"), preset}, {QStringLiteral("deleted"), true}});
}

QJsonObject McpDispatcher::opExportTextAnimationPreset(const ExportTextAnimationPresetArgs &args)
{
    const QString preset = args.preset.trimmed();
    if (!drift::TextAnimationPresetCatalog::instance().presetForId(preset) || !preset.startsWith(QLatin1String("user:")))
        return err("not_found", QStringLiteral("No user animation preset \"%1\"; user: ids come from import_text_animation").arg(preset));
    const QString path = localPath(args.path);
    if (path.isEmpty() || !QDir::isAbsolutePath(path))
        return err("bad_args", QStringLiteral("path must be absolute"));
    if (!m_controller->exportUserTextAnimationPreset(preset, QUrl::fromLocalFile(path)))
        return err("bad_args", QStringLiteral("Could not write %1").arg(path));
    return ok({{QStringLiteral("id"), preset}, {QStringLiteral("path"), path}});
}

QJsonObject McpDispatcher::opListGradientPresets(const ListGradientPresetsArgs &args)
{
    const QString q = args.q.value_or(QString()).trimmed();
    QJsonArray presets;
    for (const drift::TextGradientPresetView &preset : m_controller->textGradientPresets()) {
        if (!q.isEmpty() && !preset.id.contains(q, Qt::CaseInsensitive)
            && !preset.label.contains(q, Qt::CaseInsensitive))
            continue;
        presets.append(drift::json::toObject(preset));
    }
    return ok({{QStringLiteral("presets"), presets}, {QStringLiteral("n"), presets.size()}});
}

QJsonObject McpDispatcher::opListTextEffects(const ListTextEffectsArgs &)
{
    const QJsonArray effects = paramCatalogJson(m_controller->textPaintEffects());
    return ok({{QStringLiteral("effects"), effects}, {QStringLiteral("n"), effects.size()}});
}

// effects

QJsonObject McpDispatcher::opSetEffectEnabled(const SetEffectEnabledArgs &args)
{
    const ClipRefArgs clipArg{.clip = args.clip, .track = {}, .index = {}};
    const ClipRef ref = resolveClip(clipArg);
    if (!ref.valid())
        return clipRefError(clipArg);
    const QList<EffectView> stack = m_controller->clipAt(ref.track, ref.clip).effects;
    int index = -1;
    if (args.effect && std::holds_alternative<QString>(*args.effect)) {
        const QString catalogId = std::get<QString>(*args.effect).trimmed();
        bool numeric = false;
        const int asNumber = catalogId.toInt(&numeric);
        if (numeric) {
            index = asNumber; // "1" is a stack position, not a catalog id
        } else {
            // Matched like add_effect matches ids: case-insensitive, '.' and '_' interchangeable.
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
        }
    } else if (args.effect) {
        index = std::get<int>(*args.effect);
    } else {
        index = args.index.value_or(-1);
    }
    if (index < 0)
        return err("bad_args", QStringLiteral("index or effect required"));
    if (index >= stack.size())
        return err("not_found", QStringLiteral("No such effect index"));
    m_controller->setEffectEnabled(ref.track, ref.clip, index, args.enabled);
    // effectIndex, not index: clipFeedback reports the clip's own position as index.
    return ok(clipFeedback(ref, {{QStringLiteral("effectIndex"), index}, {QStringLiteral("enabled"), args.enabled}}));
}

QJsonObject McpDispatcher::opMoveEffect(const MoveEffectArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->moveEffect(ref.track, ref.clip, args.from, args.to);
    return ok(clipFeedback(ref, {{QStringLiteral("from"), args.from}, {QStringLiteral("to"), args.to}}));
}

QJsonObject McpDispatcher::opSetEffectColorParam(const SetEffectColorParamArgs &args)
{
    const ClipRefArgs clipArg{.clip = args.clip, .track = {}, .index = {}};
    const ClipRef ref = resolveClip(clipArg);
    if (!ref.valid())
        return clipRefError(clipArg);
    const int index = args.index;
    const QString key = args.key.trimmed();
    const QString value = args.value.trimmed();
    if (key.isEmpty() || value.isEmpty())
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

QJsonObject McpDispatcher::opSetAudioEffectEnabled(const SetAudioEffectEnabledArgs &args)
{
    const ClipRefArgs clipArg{.clip = args.clip, .track = {}, .index = {}};
    const ClipRef ref = resolveClip(clipArg);
    if (!ref.valid())
        return clipRefError(clipArg);
    m_controller->setAudioEffectEnabled(ref.track, ref.clip, args.index, args.enabled);
    return ok(clipFeedback(ref, {{QStringLiteral("effectIndex"), args.index}, {QStringLiteral("enabled"), args.enabled}}));
}

QJsonObject McpDispatcher::opMoveAudioEffect(const MoveAudioEffectArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->moveAudioEffect(ref.track, ref.clip, args.from, args.to);
    return ok(clipFeedback(ref, {{QStringLiteral("from"), args.from}, {QStringLiteral("to"), args.to}}));
}

QJsonObject McpDispatcher::opListEffectTemplates(const EffectsNoArgs &)
{
    return ok({{QStringLiteral("templates"), compactCatalogList(drift::json::toVariantList(m_controller->effectTemplateCatalog()))}});
}

QJsonObject McpDispatcher::opApplyEffectTemplate(const ApplyEffectTemplateArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString templateId = args.template_.trimmed();
    if (templateId.isEmpty())
        return err("bad_args", QStringLiteral("template required"));
    m_controller->applyEffectTemplate(ref.track, ref.clip, templateId);
    return ok(clipFeedback(ref, {{QStringLiteral("template"), templateId}}));
}

QJsonObject McpDispatcher::opSetTransitionKind(const SetTransitionKindArgs &args)
{
    const int track = args.track;
    const QString id = args.id.trimmed();
    const QString raw = args.kind.trimmed();
    if (id.isEmpty() || raw.isEmpty())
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

QJsonObject McpDispatcher::opSetTransitionDuration(const SetTransitionDurationArgs &args)
{
    const int track = args.track;
    const QString id = args.id.trimmed();
    if (id.isEmpty())
        return err("bad_args", QStringLiteral("track, id, and duration required"));
    m_controller->setTransitionDuration(track, id, args.duration);
    return ok({{QStringLiteral("track"), track}, {QStringLiteral("id"), id}, {QStringLiteral("duration"), args.duration}});
}

QJsonObject McpDispatcher::opSetTransitionParam(const SetTransitionParamArgs &args)
{
    const int track = args.track;
    const QString id = args.id.trimmed();
    const QString key = args.key.trimmed();
    if (id.isEmpty() || key.isEmpty())
        return err("bad_args", QStringLiteral("track, id, key, and value required"));
    if (!m_controller->setTransitionParam(track, id, key, args.value)) {
        return err("not_found",
                   QStringLiteral("no transition '%1' on track %2 with a parameter '%3' — "
                                  "list_transitions({id}) names the parameters")
                       .arg(id)
                       .arg(track)
                       .arg(key));
    }
    return ok({{QStringLiteral("track"), track}, {QStringLiteral("id"), id}, {QStringLiteral("key"), key}});
}

QJsonObject McpDispatcher::opCopyClipEffects(const CopyClipEffectsArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->copyClipEffectsToClipboard(ref.track, ref.clip);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opPasteClipEffects(const PasteClipEffectsArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->clipboardHasEffects())
        return err("bad_args", QStringLiteral("Effect clipboard is empty"));
    m_controller->pasteEffectsFromClipboard(ref.track, ref.clip);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opSetEffectStringParam(const SetEffectStringParamArgs &args)
{
    const ClipRefArgs clipArg{.clip = args.clip, .track = {}, .index = {}};
    const ClipRef ref = resolveClip(clipArg);
    if (!ref.valid())
        return clipRefError(clipArg);
    const QString key = args.key.trimmed();
    if (key.isEmpty())
        return err("bad_args", QStringLiteral("index and key required"));
    const QString value = args.value.trimmed();
    const QUrl url = value.isEmpty() ? QUrl() : QUrl::fromLocalFile(localPath(value));
    const int index = args.index;
    if (!m_controller->setEffectStringParam(ref.track, ref.clip, index, key, url)) {
        return err("not_found",
                   QStringLiteral("effect %1 has no file parameter '%2' — list_effects({id}) "
                                  "names its parameters and their types")
                       .arg(index)
                       .arg(key));
    }
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opListUserEffectPresets(const EffectsNoArgs &)
{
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

QJsonObject McpDispatcher::opApplyEffectPreset(const ApplyEffectPresetArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString preset = args.preset.trimmed();
    if (preset.isEmpty())
        return err("bad_args", QStringLiteral("preset required"));
    m_controller->applyEffectPreset(ref.track, ref.clip, preset);
    return ok(clipFeedback(ref, {{QStringLiteral("preset"), preset}}));
}

QJsonObject McpDispatcher::opSaveEffectPreset(const SaveEffectPresetArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString label = args.label.trimmed();
    if (label.isEmpty())
        return err("bad_args", QStringLiteral("label required"));
    QString id;
    if (args.effect_index) {
        const int index = *args.effect_index;
        id = args.audio.value_or(false)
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

// Empty when the preset exists.
static QJsonObject missingEffectPreset(AppController *controller, const QString &preset)
{
    for (const UserEffectPreset &item : controller->userEffectPresets()) {
        if (item.id == preset)
            return {};
    }
    return err("not_found", QStringLiteral("No effect preset \"%1\"; see list_user_effect_presets").arg(preset));
}

QJsonObject McpDispatcher::opRenameEffectPreset(const RenameEffectPresetArgs &args)
{
    const QString preset = args.preset.trimmed();
    if (const QJsonObject missing = missingEffectPreset(m_controller, preset); !missing.isEmpty())
        return missing;
    const QString label = args.label.trimmed();
    if (label.isEmpty())
        return err("bad_args", QStringLiteral("label required"));
    if (!m_controller->renameUserEffectPreset(preset, label))
        return err("bad_args", QStringLiteral("Could not rename the preset"));
    return ok({{QStringLiteral("id"), preset}, {QStringLiteral("label"), label}});
}

QJsonObject McpDispatcher::opDeleteEffectPreset(const DeleteEffectPresetArgs &args)
{
    const QString preset = args.preset.trimmed();
    if (const QJsonObject missing = missingEffectPreset(m_controller, preset); !missing.isEmpty())
        return missing;
    if (!m_controller->deleteUserEffectPreset(preset))
        return err("bad_args", QStringLiteral("Could not delete the preset"));
    return ok({{QStringLiteral("id"), preset}, {QStringLiteral("deleted"), true}});
}

QJsonObject McpDispatcher::opExportEffectPreset(const ExportEffectPresetArgs &args)
{
    const QString preset = args.preset.trimmed();
    if (const QJsonObject missing = missingEffectPreset(m_controller, preset); !missing.isEmpty())
        return missing;
    const QString path = localPath(args.path);
    if (path.isEmpty() || !QDir::isAbsolutePath(path))
        return err("bad_args", QStringLiteral("path must be absolute"));
    if (!m_controller->exportUserEffectPreset(preset, QUrl::fromLocalFile(path)))
        return err("bad_args", QStringLiteral("Could not write %1").arg(path));
    return ok({{QStringLiteral("id"), preset}, {QStringLiteral("path"), path}});
}

QJsonObject McpDispatcher::opImportEffectPreset(const ImportEffectPresetArgs &args)
{
    const QString path = localPath(args.path);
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

QJsonObject McpDispatcher::opEffectAuthoringGuide(const EffectAuthoringGuideArgs &args)
{
    return authoring::guide(args.kind ? toName(*args.kind) : QString());
}

// The package installer reads its args as JSON.
QJsonObject McpDispatcher::opCreateEffect(const CreateEffectArgs &args)
{
    QJsonObject json{{QStringLiteral("kind"), toName(args.kind)},
                     {QStringLiteral("slug"), args.slug},
                     {QStringLiteral("manifest"), QJsonObject::fromVariantMap(args.manifest)}};
    if (args.files)
        json.insert(QStringLiteral("files"), QJsonObject::fromVariantMap(*args.files));
    if (args.binary_files)
        json.insert(QStringLiteral("binary_files"), QJsonObject::fromVariantMap(*args.binary_files));
    return authoring::create(m_controller, json);
}

QJsonObject McpDispatcher::opUpdateEffect(const UpdateEffectArgs &args)
{
    QJsonObject json{{QStringLiteral("kind"), toName(args.kind)},
                     {QStringLiteral("id"), args.id},
                     {QStringLiteral("manifest"), QJsonObject::fromVariantMap(args.manifest)}};
    if (args.files)
        json.insert(QStringLiteral("files"), QJsonObject::fromVariantMap(*args.files));
    if (args.binary_files)
        json.insert(QStringLiteral("binary_files"), QJsonObject::fromVariantMap(*args.binary_files));
    return authoring::update(m_controller, json);
}

QJsonObject McpDispatcher::opGetEffectSource(const GetEffectSourceArgs &args)
{
    return authoring::source(m_controller, {{QStringLiteral("kind"), toName(args.kind)}, {QStringLiteral("id"), args.id}});
}

QJsonObject McpDispatcher::opImportEffect(const ImportEffectArgs &args)
{
    return authoring::importPackage(m_controller, {{QStringLiteral("path"), args.path},
                                                   {QStringLiteral("overwrite"), args.overwrite.value_or(false)}});
}

QJsonObject McpDispatcher::opDeleteEffect(const DeleteEffectArgs &args)
{
    return authoring::remove(m_controller, {{QStringLiteral("kind"), toName(args.kind)},
                                            {QStringLiteral("id"), args.id},
                                            {QStringLiteral("force"), args.force.value_or(false)}});
}

QJsonObject McpDispatcher::opExportEffect(const ExportEffectArgs &args)
{
    QJsonObject json{{QStringLiteral("kind"), toName(args.kind)}, {QStringLiteral("id"), args.id}};
    if (args.path)
        json.insert(QStringLiteral("path"), *args.path);
    if (args.author)
        json.insert(QStringLiteral("author"), *args.author);
    if (args.description)
        json.insert(QStringLiteral("description"), *args.description);
    return authoring::exportPackage(json);
}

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

QJsonObject McpDispatcher::opGetPerformance(const ProjectNoArgs &)
{
    return m_controller->mcp()->performance();
}

QJsonObject McpDispatcher::opSetPerformance(const SetPerformanceArgs &args)
{
    return m_controller->mcp()->setPerformance(args);
}

QJsonObject McpDispatcher::opMemoryStats(const ProjectNoArgs &)
{
    return m_controller->mcp()->memoryStats();
}

QJsonObject McpDispatcher::opClearCache(const ProjectNoArgs &)
{
    return m_controller->mcp()->clearCache();
}

// The storage view's rows, once `storage` is idle; it measures and clears on a worker.
static bool awaitStorage(StorageController *storage, int timeoutMs)
{
    if (!storage->busy())
        return true;
    QEventLoop loop;
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    QObject::connect(storage, &StorageController::busyChanged, &loop, [&] {
        if (!storage->busy())
            loop.quit();
    });
    loop.exec();
    return !storage->busy();
}

static QJsonObject storageReply(const StorageController &storage)
{
    QJsonArray rows;
    for (const drift::StorageCategory &row : storage.categories()) {
        rows.append(QJsonObject{{QStringLiteral("id"), row.id},
                                {QStringLiteral("name"), row.name},
                                {QStringLiteral("description"), row.description},
                                {QStringLiteral("bytes"), row.bytes},
                                {QStringLiteral("share"), row.share},
                                {QStringLiteral("clearable"), StorageController::clearableIds().contains(row.id)}});
    }
    QJsonObject reply{{QStringLiteral("total_bytes"), storage.totalBytes()}, {QStringLiteral("categories"), rows}};
    if (!storage.unusedBlocked().isEmpty())
        reply.insert(QStringLiteral("unused_blocked"), storage.unusedBlocked());
    return reply;
}

QJsonObject McpDispatcher::opStorageUsage(const ProjectNoArgs &)
{
    constexpr int kTimeoutMs = 120000;
    StorageController *storage = m_controller->storage();
    if (awaitStorage(storage, kTimeoutMs))
        storage->refresh();
    if (!awaitStorage(storage, kTimeoutMs))
        return err("timeout", QStringLiteral("Storage is still being measured or cleared; call again later"));
    return ok(storageReply(*storage));
}

QJsonObject McpDispatcher::opClearStorage(const ClearStorageArgs &args)
{
    const QStringList known = StorageController::clearableIds();
    QStringList ids;
    for (const QString &id : args.categories) {
        if (!known.contains(id))
            return err("bad_args", QStringLiteral("'%1' cannot be cleared; categories: %2")
                                       .arg(id, known.join(QStringLiteral(", "))));
        ids.append(id);
    }
    StorageController *storage = m_controller->storage();
    // The Storage page may be measuring.
    if (!awaitStorage(storage, 120000))
        return err("busy", QStringLiteral("Storage is still being measured or cleared; try again later"));
    qint64 freed = 0;
    QStringList problems;
    QObject scope;
    bool done = false;
    QObject::connect(storage, &StorageController::clearFinished, &scope,
                     [&](qint64 bytes, const QStringList &reasons) {
                         freed = bytes;
                         problems = reasons;
                         done = true;
                     });
    if (const QString refusal = storage->clear(ids); !refusal.isEmpty())
        return err("busy", refusal);
    if (!awaitStorage(storage, 600000) || !done)
        return err("timeout", QStringLiteral("Still clearing; storage_usage answers when it is done"));
    QJsonObject reply = storageReply(*storage);
    reply.insert(QStringLiteral("freed_bytes"), freed);
    reply.insert(QStringLiteral("problems"), QJsonArray::fromStringList(problems));
    return ok(reply);
}

QJsonObject McpDispatcher::opProjectLint(const ProjectLintArgs &args)
{
    // projectfolder::lint reads a key/value object.
    QJsonObject given;
    if (args.folder)
        given.insert(QStringLiteral("folder"), *args.folder);
    if (args.info)
        given.insert(QStringLiteral("info"), *args.info);
    return projectfolder::lint(m_controller, given);
}

QJsonObject McpDispatcher::opProjectFolderGuide(const ProjectNoArgs &)
{
    return projectfolder::guide();
}

QJsonObject McpDispatcher::opTemplateRender(const TemplateRenderArgs &args)
{
    // projectfolder::renderTemplate reads a key/value object.
    QJsonObject given{{QStringLiteral("folder"), args.folder}};
    if (args.data)
        given.insert(QStringLiteral("data"), *args.data);
    if (args.row)
        given.insert(QStringLiteral("row"), *args.row);
    if (args.all)
        given.insert(QStringLiteral("all"), *args.all);
    if (args.output)
        given.insert(QStringLiteral("output"), *args.output);
    if (args.wait)
        given.insert(QStringLiteral("wait"), *args.wait);
    if (args.target) {
        switch (*args.target) {
        case TemplateTarget::now:
            given.insert(QStringLiteral("target"), QStringLiteral("now"));
            break;
        case TemplateTarget::queue:
            given.insert(QStringLiteral("target"), QStringLiteral("queue"));
            break;
        case TemplateTarget::farm:
            given.insert(QStringLiteral("target"), QStringLiteral("farm"));
            break;
        }
    }
    return projectfolder::renderTemplate(given);
}

QJsonObject McpDispatcher::opLoadProject(const LoadProjectArgs &args)
{
    const QString path = localPath(args.path);
    if (path.isEmpty())
        return err("bad_args", QStringLiteral("path required"));
    return awaitProjectLoad([this, path] { m_controller->projectFile()->loadProject(QUrl::fromLocalFile(path)); },
                            {{QStringLiteral("path"), path}});
}

QJsonObject McpDispatcher::opRestoreProjectBackup(const RestoreProjectBackupArgs &args)
{
    const QList<drift::BackupInfo> backups = m_controller->projectFile()->projectBackups();
    if (std::ranges::none_of(backups, [&](const drift::BackupInfo &backup) { return backup.id == args.id; }))
        return err("not_found", QStringLiteral("No backup %1 — see list_project_backups").arg(args.id));
    return awaitProjectLoad([this, id = args.id] { m_controller->projectFile()->restoreBackup(id); },
                            {{QStringLiteral("id"), args.id}});
}

QJsonObject McpDispatcher::awaitProjectLoad(const std::function<void()> &open, const QJsonObject &reply)
{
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
    open();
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
    QJsonObject result = ok(reply);
    addRefreshOutcome(result, refreshing);
    if (const drift::ProjectLoadReport report = projectFile->loadReport(); !report.isEmpty()) {
        result.insert(QStringLiteral("loadReport"),
                      QJsonObject{{QStringLiteral("lost"), QJsonArray::fromStringList(report.lost)},
                                  {QStringLiteral("repaired"), QJsonArray::fromStringList(report.repaired)},
                                  {QStringLiteral("newer"), QJsonArray::fromStringList(report.newer)}});
    }
    if (!projectFile->lastImportedFonts().isEmpty())
        result.insert(QStringLiteral("importedFonts"),
                      QJsonArray::fromStringList(projectFile->lastImportedFonts()));
    if (!projectFile->lastMissingFonts().isEmpty())
        result.insert(QStringLiteral("missingFonts"),
                      QJsonArray::fromVariantList(projectFile->lastMissingFonts()));
    if (const QStringList waiting = procedural::waitingForPermission(); !waiting.isEmpty())
        result.insert(QStringLiteral("scenesWaitingForPermission"), QJsonArray::fromStringList(waiting));
    return result;
}

QJsonObject McpDispatcher::opSaveProjectAsFolder(const SaveProjectAsFolderArgs &args)
{
    const QString parent = localPath(args.parent);
    if (parent.isEmpty() || args.name.trimmed().isEmpty())
        return err("bad_args", QStringLiteral("parent and name required"));
    ProjectFileController *project = m_controller->projectFile();
    if (project->projectLoadPending())
        return err("busy", QStringLiteral("A project is still opening"));
    project->folder()->saveAsFolder(QUrl::fromLocalFile(parent), args.name);
    // The controller reports a refusal or a failed write only through the status message.
    if (m_controller->lastMessageSeverity() == QLatin1String("error"))
        return err("save_failed", m_controller->lastMessage());
    return ok({{QStringLiteral("path"), project->folder()->folderPath()}});
}

QJsonObject McpDispatcher::opListProjectBackups(const ProjectNoArgs &)
{
    QJsonArray backups;
    const QList<drift::BackupInfo> entries = m_controller->projectFile()->projectBackups();
    for (const drift::BackupInfo &backup : entries) {
        backups.append(QJsonObject{{QStringLiteral("id"), backup.id},
                                   {QStringLiteral("savedAt"), backup.savedAt.toString(Qt::ISODate)},
                                   {QStringLiteral("size"), backup.size}});
    }
    return ok({{QStringLiteral("backups"), backups}});
}

QJsonObject McpDispatcher::opNewProject(const NewProjectArgs &args)
{
    // An agent-created project never prompts for a layout: the canvas is either the one passed
    // here or the project defaults. Validated before anything is discarded.
    const bool hasSize = args.width || args.height;
    const int width = args.width.value_or(0);
    const int height = args.height.value_or(0);
    const bool hasFps = args.fps.has_value();
    const int fps = args.fps.value_or(0);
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

QJsonObject McpDispatcher::opCloseProject(const ProjectNoArgs &)
{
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

QJsonObject McpDispatcher::opPackageProject(const PackageProjectArgs &args)
{
    const QString path = localPath(args.path);
    if (path.isEmpty())
        return err("bad_args", QStringLiteral("path required"));
    m_controller->projectFile()->packageProject(QUrl::fromLocalFile(path));
    return ok({{QStringLiteral("started"), true}, {QStringLiteral("path"), path}});
}

QJsonObject McpDispatcher::opCancelPackage(const ProjectNoArgs &)
{
    m_controller->projectFile()->cancelPackage();
    return ok({{QStringLiteral("cancelled"), true}});
}

QJsonObject McpDispatcher::opCancelExport(const ProjectNoArgs &)
{
    m_controller->cancelExport();
    return ok({{QStringLiteral("cancelled"), true}});
}

QJsonObject McpDispatcher::opApplyCanvasCrop(const ApplyCanvasCropArgs &args)
{
    if (args.width <= 0 || args.height <= 0)
        return err("bad_args", QStringLiteral("width and height must be > 0"));
    m_controller->applyCanvasCrop(args.x, args.y, args.width, args.height);
    return ok({{QStringLiteral("x"), args.x},
               {QStringLiteral("y"), args.y},
               {QStringLiteral("width"), args.width},
               {QStringLiteral("height"), args.height}});
}

QJsonObject McpDispatcher::opListExportPresets(const ProjectNoArgs &)
{
    QJsonArray presets;
    for (const drift::ExportPreset &preset : m_controller->exportPresets()) {
        presets.append(compactCatalogItem(QVariantMap{{QStringLiteral("id"), preset.id},
                                                      {QStringLiteral("label"), preset.label}}));
    }
    return ok({{QStringLiteral("presets"), presets}});
}

QJsonObject McpDispatcher::opExportWithPreset(const ExportWithPresetArgs &args)
{
    if (m_controller->exportInProgress() || m_controller->imageExportInProgress())
        return err("export_busy", QStringLiteral("Export already in progress"));
    const QString path = localPath(args.path);
    const QString preset = args.preset.trimmed();
    if (path.isEmpty() || preset.isEmpty())
        return err("bad_args", QStringLiteral("path and preset required"));
    const QString bakeMode = bakeModeName(args.bakes.value_or(BakeMode::fresh));
    // The preset carries no range (the whole timeline) but does set the output height.
    const ExportScalePreset *scale = Exporter::scalePresetById(preset);
    drift::ExportOptions reviewed;
    reviewed.bakes = bakeMode;
    reviewed.targetHeight = scale ? scale->targetHeight : 0;
    if (m_controller->exportNeedsSceneCode(reviewed))
        return err("untrusted_scene_code", Exporter::sceneCodeMessage());
    QJsonObject reply = bakeReuseReply(bakeMode, reviewed);
    m_controller->setExportRequestedByAgent(true);
    if (args.embed_chapters) {
        drift::ExportOptions options = m_controller->exportDefaultSettings();
        if (scale) {
            options.scaleId = scale->id;
            options.targetHeight = scale->targetHeight;
            options.videoBitrateKbps = scale->videoBitrateKbps;
        }
        options.bakes = bakeMode;
        options.embedChapters = *args.embed_chapters;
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

// keyframes

QJsonObject McpDispatcher::opMoveKeyframe(const MoveKeyframeArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString prop = args.prop.trimmed();
    if (prop.isEmpty())
        return err("bad_args", QStringLiteral("prop required"));
    const double value = args.value ? *args.value
                                    : m_controller->propertyValueAt(ref.track, ref.clip, prop, args.from, 0);
    const bool wasLinked = m_controller->positionLinked();
    m_controller->setPositionLinked(false);
    const bool moved = m_controller->previewMoveClipKeyframe(ref.track, ref.clip, prop, args.from, args.to, value);
    if (moved)
        m_controller->commitPreviewDrag();
    m_controller->setPositionLinked(wasLinked);
    if (!moved)
        return err("bad_args", QStringLiteral("No key at from, or another key already sits at to. Check list_keyframes"));
    return ok(clipFeedback(ref, {{QStringLiteral("prop"), prop}, {QStringLiteral("from"), args.from}, {QStringLiteral("to"), args.to}}));
}

// speed
QJsonObject McpDispatcher::opListFadeCurve(const ListFadeCurveArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (m_controller->curves()->fadeActive())
        m_controller->curves()->endFade();
    const QString edge = args.edge.value_or(FadeEdge::in) == FadeEdge::out ? QStringLiteral("out")
                                                                           : QStringLiteral("in");
    m_controller->curves()->beginFade(ref.track, ref.clip, edge);
    if (!m_controller->curves()->fadeActive())
        return err("bad_args", QStringLiteral("Clip cannot use a custom fade curve"));
    const QJsonArray points = fadeCurvePointsToJson(m_controller->curves()->fadePoints());
    m_controller->curves()->endFade();
    return ok({{QStringLiteral("points"), points}});
}


// ui

QJsonObject McpDispatcher::opSetUiPreferences(const SetUiPreferencesArgs &args)
{
    // Checked first, so a bad size changes nothing.
    if (args.proxySize && *args.proxySize != 360 && *args.proxySize != 540 && *args.proxySize != 720
        && *args.proxySize != 1080)
        return err("bad_args", QStringLiteral("proxySize must be 360, 540, 720 or 1080"));
    // Same checks as the Settings page; nothing changes unless all of them pass.
    PreferencesController *prefs = m_controller->preferences();
    const bool hasFolder = args.proxyFolder.has_value();
    const bool toFolder = args.proxyLocation == ProxyLocation::folder;
    if ((hasFolder || toFolder) && !PreferencesController::proxyFolderSupported())
        return err("unsupported", QStringLiteral("A proxy folder isn't supported on this device"));
    if (toFolder && !hasFolder && prefs->proxyFolder().isEmpty())
        return err("bad_args", QStringLiteral("Set proxyFolder first"));
    if (hasFolder) {
        // Validated by setProxyFolder itself; an invalid folder changes nothing, but earlier
        // keys in this call must not have been applied yet, so it runs before them.
        if (const QString reason = prefs->setProxyFolder(*args.proxyFolder); !reason.isEmpty())
            return err("bad_args", reason);
    }
    if (args.proxyLocation)
        prefs->setProxyLocation(toName(*args.proxyLocation));
    if (args.autoKey)
        m_controller->setRecordKeyframes(*args.autoKey);
    if (args.mediaGrid)
        m_controller->setMediaGridMode(*args.mediaGrid);
    if (args.reopenLastProject)
        m_controller->preferences()->setReopenLastProject(*args.reopenLastProject);
    if (args.followSystem.value_or(false))
        m_controller->preferences()->clearDarkModePreference();
    if (args.agentNotifications)
        m_controller->preferences()->setAgentNotifications(toName(*args.agentNotifications));
    if (args.proxySuggestion)
        m_controller->preferences()->setProxySuggestion(toName(*args.proxySuggestion));
    if (args.useProxies)
        m_controller->playback()->setUseProxies(*args.useProxies);
    if (args.proxySize)
        m_controller->playback()->setProxySize(*args.proxySize);
    if (args.audioScrubbing)
        m_controller->playback()->setAudioScrubbing(*args.audioScrubbing);
    return ok({
        {QStringLiteral("useProxies"), m_controller->playback()->useProxies()},
        {QStringLiteral("proxySize"), m_controller->playback()->proxySize()},
        {QStringLiteral("proxyLocation"), m_controller->preferences()->proxyLocation()},
        {QStringLiteral("proxyFolder"), m_controller->preferences()->proxyFolder()},
        {QStringLiteral("audioScrubbing"), m_controller->playback()->audioScrubbing()},
        {QStringLiteral("agentNotifications"), m_controller->preferences()->agentNotifications()},
        {QStringLiteral("proxySuggestion"), m_controller->preferences()->proxySuggestion()},
        {QStringLiteral("autoKey"), m_controller->recordKeyframes()},
        {QStringLiteral("mediaGrid"), m_controller->mediaGridMode()},
        {QStringLiteral("reopenLastProject"), m_controller->preferences()->reopenLastProject()},
        {QStringLiteral("theme"),
         QJsonObject{{QStringLiteral("overridden"), m_controller->preferences()->darkModeOverridden()},
                     {QStringLiteral("dark"), m_controller->preferences()->darkModePreferred()}}},
    });
}

QJsonObject McpDispatcher::opSetPreviewView(const SetPreviewViewArgs &args)
{
    PreviewController *preview = m_controller->preview();
    if (args.mode == PreviewMode::mode3d)
        preview->requestViewport3d();
    preview->placeView();
    if (args.reset.value_or(false))
        preview->resetView();
    if (args.axis)
        preview->setAxisView(toName(*args.axis));
    if (args.ortho)
        preview->setOrthographic(*args.ortho);
    if (args.fov)
        preview->setEditorFov(*args.fov);
    if (args.orientation)
        preview->setGizmoOrientation(toName(*args.orientation));
    if (args.frame_selection.value_or(false))
        preview->frameSelection();
    if (args.frame_all.value_or(false))
        preview->frameAll();
    if (args.orbit)
        preview->orbit((*args.orbit)[0], (*args.orbit)[1]);
    if (args.pan)
        preview->pan((*args.pan)[0], (*args.pan)[1]);
    if (args.dolly)
        preview->dolly(*args.dolly);
    if (args.look_through && *args.look_through != preview->lookThrough())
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

QJsonObject McpDispatcher::opListThemes(const UiNoArgs &)
{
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

QJsonObject McpDispatcher::opExportTheme(const ExportThemeArgs &args)
{
    ThemeManager *themes = ThemeManager::shared();
    const QString path = localPath(args.path.trimmed());
    if (path.isEmpty() || !QDir::isAbsolutePath(path))
        return err("bad_args", QStringLiteral("path must be absolute"));
    const QString name = args.name.trimmed();
    if (name.isEmpty())
        return err("bad_args", QStringLiteral("name required"));
    QString source = args.theme.value_or(QString()).trimmed();
    if (source.isEmpty())
        source = themes->currentTheme();
    const ThemeExportMode mode = args.mode.value_or(ThemeExportMode::copy);
    if (mode == ThemeExportMode::starter && name == source)
        return err("bad_args", QStringLiteral("A starter cannot extend itself; use mode copy to edit "
                                              "an installed theme under the same name"));
    const auto templ = themes->themeTemplate(source, name, mode == ThemeExportMode::starter);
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
               {QStringLiteral("mode"), toName(mode)}});
}

QJsonObject McpDispatcher::opImportTheme(const ImportThemeArgs &args)
{
    ThemeManager *themes = ThemeManager::shared();
    const QString path = localPath(args.path.trimmed());
    if (path.isEmpty() || !QDir::isAbsolutePath(path))
        return err("bad_args", QStringLiteral("path must be absolute"));
    if (!QFileInfo::exists(path))
        return err("not_found", QStringLiteral("%1 does not exist").arg(path));
    const QString id = themes->importTheme(QUrl::fromLocalFile(path), args.replace.value_or(false));
    if (id.isEmpty()) {
        const QString detail = themes->lastError();
        return err(detail.contains(QLatin1String("already installed")) ? "exists" : "bad_args", detail);
    }
    QJsonObject result{{QStringLiteral("id"), id}};
    if (args.select.value_or(false)) {
        if (!themes->select(id))
            return err("bad_args", themes->lastError());
        result.insert(QStringLiteral("selected"), true);
    }
    if (themes->currentTheme() == id && !themes->lastWarning().isEmpty())
        result.insert(QStringLiteral("warning"), themes->lastWarning());
    return ok(result);
}

QJsonObject McpDispatcher::opSelectTheme(const SelectThemeArgs &args)
{
    ThemeManager *themes = ThemeManager::shared();
    const QString theme = args.theme.trimmed();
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

// shapes

QJsonObject McpDispatcher::opListShapes(const ListShapesArgs &args)
{
    return filterCatalog(gadgetRows(m_controller->builtinShapes()), args.q.value_or(QString()).trimmed(), 0, "shapes", compactShapeItem);
}

QJsonObject McpDispatcher::opListStickers(const ListStickersArgs &args)
{
    return filterCatalog(gadgetRows(m_controller->builtinStickers()), args.q.value_or(QString()).trimmed(), 0, "stickers");
}

QJsonObject McpDispatcher::opListEmoji(const ListEmojiArgs &args)
{
    const QString q = args.q.value_or(QString()).trimmed();
    const QString group = args.group.value_or(QString()).trimmed();
    if (q.isEmpty() && group.isEmpty())
        return err("bad_args", QStringLiteral("q or group required; groups: %1")
                                   .arg(m_controller->emojiGroups().join(QStringLiteral(", "))));
    QList<drift::EmojiView> pool;
    for (const drift::EmojiView &emoji : m_controller->emojiCatalog()) {
        if (group.isEmpty() || emoji.group.compare(group, Qt::CaseInsensitive) == 0)
            pool.append(emoji);
    }
    QJsonObject out = filterCatalog(gadgetRows(pool), q, args.limit.value_or(50), "emoji", compactEmojiItem);
    out.insert(QStringLiteral("groups"), QJsonArray::fromStringList(m_controller->emojiGroups()));
    return out;
}

QJsonObject McpDispatcher::opAddShape(const AddShapeArgs &args)
{
    const QString shapeId = args.shape.trimmed();
    if (shapeId.isEmpty())
        return err("bad_args", QStringLiteral("shape required"));
    const bool known = drift::UserShapeStore::isUserId(shapeId)
                           ? drift::UserShapeStore::instance().find(shapeId).has_value()
                           : drift::shapeCatalogEntry(shapeId) != nullptr;
    if (!known)
        return unknownShapeId(shapeId);
    const double at = args.at.value_or(m_controller->playheadSeconds());
    const QSet<QString> before = clipIdSet(m_controller);
    if (args.track)
        m_controller->addShapeClipAt(shapeId, *args.track, at);
    else
        m_controller->addShapeClip(shapeId, at);
    return replyMintedClips(m_controller, before);
}

QJsonObject McpDispatcher::opAddSticker(const AddStickerArgs &args)
{
    const QString stickerId = args.sticker.trimmed();
    if (stickerId.isEmpty())
        return err("bad_args", QStringLiteral("sticker required"));
    const QSet<QString> before = clipIdSet(m_controller);
    m_controller->addStickerClip(stickerId, args.at.value_or(m_controller->playheadSeconds()), -1);
    return replyMintedClips(m_controller, before);
}

QJsonObject McpDispatcher::opAddEmoji(const AddEmojiArgs &args)
{
    const QString emoji = args.emoji.trimmed();
    if (emoji.isEmpty())
        return err("bad_args", QStringLiteral("emoji required"));
    const QSet<QString> before = clipIdSet(m_controller);
    m_controller->addEmojiClip(emoji, args.name.value_or(QString()).trimmed(),
                               args.at.value_or(m_controller->playheadSeconds()), args.track.value_or(-1));
    return replyMintedClips(m_controller, before);
}

// motion

namespace {

void insertVectorOption(QVariantMap *opts, const char *key, const auto &value)
{
    if (value)
        opts->insert(QString::fromUtf8(key), QVariant::fromValue(*value));
}

QString vectorSourceFrom(const std::optional<QString> &json, const std::optional<QString> &svg,
                         const std::optional<QString> &path, QString *kind)
{
    *kind = QStringLiteral("lottie");
    QString source = json.value_or(QString()).trimmed();
    if (source.isEmpty()) {
        source = svg.value_or(QString()).trimmed();
        *kind = QStringLiteral("svg");
    }
    if (source.isEmpty()) {
        source = path.value_or(QString()).trimmed();
        kind->clear();
    }
    return source;
}

} // namespace

QJsonObject McpDispatcher::opAddLottie(const AddLottieArgs &args)
{
    const QString source = args.json.trimmed();
    if (source.isEmpty())
        return err("bad_args", QStringLiteral("json required"));
    if (!m_controller->vectorSupportAvailable())
        return err("unsupported", QStringLiteral("this build has no vector renderer"));
    QVariantMap opts;
    opts.insert(QStringLiteral("kind"), QStringLiteral("lottie"));
    insertVectorOption(&opts, "duration", args.duration);
    if (args.fit)
        opts.insert(QStringLiteral("fit"), toName(*args.fit));
    if (args.loop)
        opts.insert(QStringLiteral("loop"), toName(*args.loop));
    insertVectorOption(&opts, "offset", args.offset);
    insertVectorOption(&opts, "name", args.name);
    insertVectorOption(&opts, "slots", args.slots_);
    const drift::VectorClipResult reply = m_controller->addVectorClip(
        source, args.track.value_or(-1), args.at.value_or(m_controller->playheadSeconds()), entriesFromMap(opts));
    if (!reply.report.ok)
        return err("bad_args", reply.report.error);
    QJsonObject out = QJsonObject::fromVariantMap(drift::appdetail::vectorClipResultToVariant(reply));
    out.insert(QStringLiteral("n"), 1);
    return out;
}

QJsonObject McpDispatcher::opAddSvg(const AddSvgArgs &args)
{
    const QString source = args.svg.trimmed();
    if (source.isEmpty())
        return err("bad_args", QStringLiteral("svg required"));
    if (!m_controller->vectorSupportAvailable())
        return err("unsupported", QStringLiteral("this build has no vector renderer"));
    QVariantMap opts;
    opts.insert(QStringLiteral("kind"), QStringLiteral("svg"));
    insertVectorOption(&opts, "duration", args.duration);
    if (args.fit)
        opts.insert(QStringLiteral("fit"), toName(*args.fit));
    insertVectorOption(&opts, "name", args.name);
    insertVectorOption(&opts, "slots", args.slots_);
    const drift::VectorClipResult reply = m_controller->addVectorClip(
        source, args.track.value_or(-1), args.at.value_or(m_controller->playheadSeconds()), entriesFromMap(opts));
    if (!reply.report.ok)
        return err("bad_args", reply.report.error);
    QJsonObject out = QJsonObject::fromVariantMap(drift::appdetail::vectorClipResultToVariant(reply));
    out.insert(QStringLiteral("n"), 1);
    return out;
}

QJsonObject McpDispatcher::opInspectLottie(const InspectLottieArgs &args)
{
    if (args.clip || args.track || args.index) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return clipRefError(clipRef(args));
        const drift::VectorInspectView report = m_controller->inspectVectorClip(ref.track, ref.clip);
        if (!report.ok)
            return err("bad_args", report.error);
        return QJsonObject::fromVariantMap(drift::appdetail::vectorInspectViewToVariant(report));
    }
    QString kind;
    const QString source = vectorSourceFrom(args.json, args.svg, args.path, &kind);
    if (source.isEmpty())
        return err("bad_args", QStringLiteral("json, svg, path or clip required"));
    const drift::VectorInspectView report = m_controller->inspectVector(source, kind);
    if (!report.ok)
        return err("bad_args", report.error);
    return QJsonObject::fromVariantMap(drift::appdetail::vectorInspectViewToVariant(report));
}

QJsonObject McpDispatcher::opSetLottieSource(const SetLottieSourceArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    QString kind;
    const QString source = vectorSourceFrom(args.json, args.svg, args.path, &kind);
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

QJsonObject McpDispatcher::opSetLottieOptions(const SetLottieOptionsArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    QVariantMap opts;
    if (args.fit)
        opts.insert(QStringLiteral("fit"), toName(*args.fit));
    if (args.loop)
        opts.insert(QStringLiteral("loop"), toName(*args.loop));
    insertVectorOption(&opts, "offset", args.offset);
    insertVectorOption(&opts, "name", args.name);
    const QString error = m_controller->setVectorOptions(ref.track, ref.clip, entriesFromMap(opts));
    if (!error.isEmpty())
        return err("bad_args", error);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opSetLottieSlot(const SetLottieSlotArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString name = args.name.trimmed();
    if (name.isEmpty())
        return err("bad_args", QStringLiteral("name required"));
    const bool cleared = !args.value || !args.value->isValid();
    const QString error = m_controller->setVectorSlot(ref.track, ref.clip, name, cleared ? QVariant() : *args.value);
    if (!error.isEmpty())
        return err("bad_args", error);
    return ok(clipFeedback(ref, {{QStringLiteral("name"), name}, {QStringLiteral("cleared"), cleared}}));
}

QJsonObject McpDispatcher::opListLottieSlots(const ListLottieSlotsArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (m_controller->clipAt(ref.track, ref.clip).kind != QLatin1String("vector"))
        return err("bad_args", QStringLiteral("not a vector clip"));
    const QList<drift::VectorSlotView> rows = m_controller->vectorSlots(ref.track, ref.clip);
    QJsonArray slotRows;
    for (const drift::VectorSlotView &row : rows)
        slotRows.append(QJsonObject::fromVariantMap(drift::appdetail::vectorSlotViewToVariant(row)));
    return ok({{QStringLiteral("slots"), slotRows}, {QStringLiteral("n"), rows.size()}});
}

QJsonObject McpDispatcher::opGetLottieSource(const GetLottieSourceArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const ClipView clip = m_controller->clipAt(ref.track, ref.clip);
    if (clip.kind != QLatin1String("vector"))
        return err("bad_args", QStringLiteral("not a vector clip"));
    return ok({{QStringLiteral("kind"), clip.vector.kind},
               {QStringLiteral("inline"), clip.vector.isInline},
               {QStringLiteral("path"), clip.vector.path},
               {QStringLiteral("hash"), clip.vector.hash},
               {QStringLiteral("source"), m_controller->vectorSourceText(ref.track, ref.clip)}});
}

// model3d

QJsonObject McpDispatcher::opAddModel3d(const AddModel3dArgs &args)
{
    const QString path = args.path.trimmed();
    if (path.isEmpty())
        return err("bad_args", QStringLiteral("path required"));
    QVariantMap opts;
    insertVectorOption(&opts, "duration", args.duration);
    insertVectorOption(&opts, "animation", args.animation);
    if (args.loop)
        opts.insert(QStringLiteral("loop"), toName(*args.loop));
    insertVectorOption(&opts, "offset", args.offset);
    insertVectorOption(&opts, "name", args.name);
    insertVectorOption(&opts, "scale", args.scale);
    insertVectorOption(&opts, "depth", args.depth);
    insertVectorOption(&opts, "rotX", args.rotX);
    insertVectorOption(&opts, "rotY", args.rotY);
    insertVectorOption(&opts, "rotZ", args.rotZ);
    insertVectorOption(&opts, "ambient", args.ambient);
    insertVectorOption(&opts, "modelScale", args.modelScale);
    insertVectorOption(&opts, "modelScaleZ", args.modelScaleZ);
    if (args.lights)
        insertModel3dLights(*args.lights, &opts);
    const drift::Model3dClipResult reply = m_controller->addModel3dClip(
        path, args.track.value_or(-1), args.at.value_or(m_controller->playheadSeconds()), entriesFromMap(opts));
    if (!reply.report.ok)
        return err("bad_args", reply.report.error);
    QJsonObject out = QJsonObject::fromVariantMap(drift::appdetail::model3dClipResultToVariant(reply));
    out.insert(QStringLiteral("n"), 1);
    return out;
}

QJsonObject McpDispatcher::opInspectModel3d(const InspectModel3dArgs &args)
{
    if (args.clip || args.track || args.index) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return clipRefError(clipRef(args));
        const drift::Model3dClipResult report = m_controller->inspectModel3dClip(ref.track, ref.clip);
        if (!report.report.ok)
            return err("bad_args", report.report.error);
        return QJsonObject::fromVariantMap(drift::appdetail::model3dClipResultToVariant(report));
    }
    const QString path = args.path.value_or(QString()).trimmed();
    if (path.isEmpty())
        return err("bad_args", QStringLiteral("path or clip required"));
    const drift::Model3dInspectView report = m_controller->inspectModel3d(path);
    if (!report.ok)
        return err("bad_args", report.error);
    return QJsonObject::fromVariantMap(drift::appdetail::model3dInspectViewToVariant(report));
}

QJsonObject McpDispatcher::opSetModel3dSource(const SetModel3dSourceArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString path = args.path.trimmed();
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

QJsonObject McpDispatcher::opSetModel3dOptions(const SetModel3dOptionsArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    QVariantMap opts;
    insertVectorOption(&opts, "animation", args.animation);
    if (args.loop)
        opts.insert(QStringLiteral("loop"), toName(*args.loop));
    insertVectorOption(&opts, "offset", args.offset);
    insertVectorOption(&opts, "name", args.name);
    insertVectorOption(&opts, "scale", args.scale);
    insertVectorOption(&opts, "depth", args.depth);
    insertVectorOption(&opts, "rotX", args.rotX);
    insertVectorOption(&opts, "rotY", args.rotY);
    insertVectorOption(&opts, "rotZ", args.rotZ);
    insertVectorOption(&opts, "ambient", args.ambient);
    insertVectorOption(&opts, "modelScale", args.modelScale);
    insertVectorOption(&opts, "modelScaleZ", args.modelScaleZ);
    if (args.lights)
        insertModel3dLights(*args.lights, &opts);
    const QString error = m_controller->setModel3dOptions(ref.track, ref.clip, entriesFromMap(opts));
    if (!error.isEmpty())
        return err("bad_args", error);
    return ok(clipFeedback(ref));
}

// subtitles

QJsonObject McpDispatcher::opAddSubtitleClip(const AddSubtitleClipArgs &args)
{
    const double at = args.at.value_or(m_controller->playheadSeconds());
    const QSet<QString> before = clipIdSet(m_controller);
    m_controller->addSubtitleClip(at);
    return replyMintedClips(m_controller, before);
}

QJsonObject McpDispatcher::opImportSubtitleFile(const ImportSubtitleFileArgs &args)
{
    const QString path = localPath(args.path);
    if (path.isEmpty())
        return err("bad_args", QStringLiteral("path required"));
    const QSet<QString> before = clipIdSet(m_controller);
    if (!m_controller->importSubtitleFile(QUrl::fromLocalFile(path), args.at.value_or(-1.0)))
        return err("bad_args", QStringLiteral("Import refused"));
    return replyMintedClips(m_controller, before);
}

QJsonObject McpDispatcher::opImportSubtitleIntoClip(const ImportSubtitleIntoClipArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString path = localPath(args.path);
    if (path.isEmpty())
        return err("bad_args", QStringLiteral("path required"));
    if (!m_controller->importSubtitleFileIntoClip(ref.track, ref.clip, QUrl::fromLocalFile(path)))
        return err("bad_args", QStringLiteral("Import refused"));
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opExportSubtitleFile(const ExportSubtitleFileArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString path = localPath(args.path);
    if (path.isEmpty())
        return err("bad_args", QStringLiteral("path required"));
    if (!m_controller->exportSubtitleFile(ref.track, ref.clip, QUrl::fromLocalFile(path),
                                          args.timeline_times.value_or(false)))
        return err("bad_args", QStringLiteral("Export refused"));
    return ok(clipFeedback(ref, {{QStringLiteral("path"), path}}));
}

QJsonObject McpDispatcher::opSetSubtitleCues(const SetSubtitleCuesArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (args.cues.isEmpty())
        return err("bad_args", QStringLiteral("cues required"));
    m_controller->setSubtitleCues(
        ref.track, ref.clip,
        subtitleCuesFromArgs(args.cues, m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).subtitleCues));
    return ok(clipFeedback(ref, {{QStringLiteral("n"), static_cast<int>(args.cues.size())}}));
}

QJsonObject McpDispatcher::opUpsertSubtitleCue(const UpsertSubtitleCueArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (args.text.trimmed().isEmpty())
        return err("bad_args", QStringLiteral("text required"));
    const QVariantList words = subtitleWordsFromArgs(args.words.value_or(QList<SubtitleUpsertWordArgs>()));
    m_controller->upsertSubtitleCueAtPlayhead(ref.track, ref.clip, args.text, words);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opSetSubtitleWord(const SetSubtitleWordArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    QVariantMap patch;
    if (args.start)
        patch.insert(QStringLiteral("start"), *args.start);
    if (args.end)
        patch.insert(QStringLiteral("end"), *args.end);
    if (args.text)
        patch.insert(QStringLiteral("text"), *args.text);
    if (args.role)
        patch.insert(QStringLiteral("role"), *args.role);
    if (args.emoji)
        patch.insert(QStringLiteral("emoji"), *args.emoji);
    if (args.hidden)
        patch.insert(QStringLiteral("hidden"), *args.hidden);
    if (args.locked)
        patch.insert(QStringLiteral("locked"), *args.locked);
    if (args.style) {
        QVariantMap style;
        if (args.style->color)
            style.insert(QStringLiteral("color"), *args.style->color);
        if (args.style->scale)
            style.insert(QStringLiteral("scale"), *args.style->scale);
        if (args.style->bold)
            style.insert(QStringLiteral("bold"), *args.style->bold);
        if (args.style->italic)
            style.insert(QStringLiteral("italic"), *args.style->italic);
        patch.insert(QStringLiteral("style"), style);
    }
    if (!m_controller->subtitles()->setWord(ref.track, ref.clip, args.cue, args.word, patch))
        return err("bad_args", QStringLiteral("Cue or word out of range, or the values are not usable"));
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opSplitSubtitleCue(const SplitSubtitleCueArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->subtitles()->splitCueAtWord(ref.track, ref.clip, args.cue, args.word))
        return err("bad_args", QStringLiteral("Cue or word out of range, or the values are not usable"));
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opMergeSubtitleCues(const MergeSubtitleCuesArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->subtitles()->mergeCueWithNext(ref.track, ref.clip, args.cue))
        return err("bad_args", QStringLiteral("Cue or word out of range, or the values are not usable"));
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opListWhisperLanguages(const ListWhisperLanguagesArgs &)
{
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

QJsonObject McpDispatcher::opGenerateSubtitles(const GenerateSubtitlesArgs &args)
{
    const QString language = args.language.value_or(QString());
    const int maxWords = args.max_words_per_cue.value_or(0);
    if (args.clips && !args.clips->empty()) {
        QList<QPair<int, int>> pairs;
        for (const QString &raw : *args.clips) {
            const QString id = raw.trimmed();
            const QPair<int, int> loc = m_controller->mcp()->locateClip(id);
            if (loc.first < 0)
                return clipRefError(ClipRefArgs{.clip = id, .track = {}, .index = {}});
            pairs.append(loc);
        }
        if (!m_controller->generateSubtitlesForClips(pairs, language, maxWords))
            return err("bad_args", m_controller->lastMessage());
        return ok({{QStringLiteral("started"), true}});
    }
    if (args.start || args.end) {
        if (!args.track || !args.start || !args.end)
            return err("bad_args", QStringLiteral("track, start and end are required together"));
        if (*args.track < 0 || *args.track >= m_controller->tracks().size())
            return err("bad_args", QStringLiteral("track out of range"));
        if (!m_controller->generateSubtitlesForRange(*args.track, *args.start, *args.end, language, maxWords))
            return err("bad_args", m_controller->lastMessage());
        return ok({{QStringLiteral("started"), true}});
    }
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->generateSubtitlesForClip(ref.track, ref.clip, language, maxWords);
    return ok(clipFeedback(ref, {{QStringLiteral("started"), true}}));
}

QJsonObject McpDispatcher::opCancelSubtitleGeneration(const CancelSubtitleGenerationArgs &)
{
    m_controller->cancelSubtitleGeneration();
    return ok({{QStringLiteral("cancelled"), true}});
}

QJsonObject McpDispatcher::opListCaptionStyles(const ListCaptionStylesArgs &args)
{
    const QString chip = args.chip.value_or(QString()).trimmed();
    const QList<drift::CaptionStyleCell> styles = m_controller->captions()->styles(
        chip.isEmpty() ? QStringLiteral("all") : chip, args.q.value_or(QString()).trimmed());
    return ok({{QStringLiteral("styles"), QJsonArray::fromVariantList(drift::json::toVariantList(styles))},
               {QStringLiteral("n"), static_cast<int>(styles.size())}});
}

QJsonObject McpDispatcher::opRunCaptionEmphasis(const RunCaptionEmphasisArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("subtitle")}, "run_caption_emphasis"); !wrong.isEmpty())
        return wrong;
    const int changed = m_controller->captions()->runEmphasis(ref.track, ref.clip, args.from.value_or(-1),
                                                              args.to.value_or(-1), args.emoji.value_or(false));
    return ok(clipFeedback(ref, {{QStringLiteral("changed"), changed}}));
}

QJsonObject McpDispatcher::opApplyCaptionStyle(const ApplyCaptionStyleArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("subtitle")}, "apply_caption_style"); !wrong.isEmpty())
        return wrong;
    const QString style = args.style.value_or(QString()).trimmed();
    if (!style.isEmpty() && !drift::textPresetForId(style))
        return unknownTextPresetId(m_controller, style);
    if (args.cues) {
        QVariantList cues;
        for (const int cue : *args.cues)
            cues.append(cue);
        const int changed = m_controller->captions()->applyToCues(ref.track, ref.clip, cues, style);
        if (changed == 0)
            return err("bad_args", QStringLiteral("no cue index in range"));
        return ok(clipFeedback(ref, {{QStringLiteral("style"), style}, {QStringLiteral("cues"), changed}}));
    }
    if (!m_controller->captions()->applyStyle(ref.track, ref.clip, style))
        return err("bad_args", QStringLiteral("Could not apply the caption style"));
    return ok(clipFeedback(ref, {{QStringLiteral("style"), style}}));
}

// segmentation

static QString segmentationOutputName(SegmentationOutput output)
{
    switch (output) {
    case SegmentationOutput::adjustment:
        return QStringLiteral("adjustment");
    case SegmentationOutput::clips:
        return QStringLiteral("clips");
    case SegmentationOutput::mask:
        return QStringLiteral("mask");
    }
    return QStringLiteral("adjustment");
}

static QString segmentationBackendName(SegmentationBackend backend)
{
    return backend == SegmentationBackend::rvm ? QStringLiteral("rvm") : QStringLiteral("sam2");
}

QJsonObject McpDispatcher::opSegmentationStatus(const SegmentationStatusArgs &)
{
    return ok({{QStringLiteral("available"), m_controller->segmentation()->available()},
               {QStringLiteral("model"), m_controller->segmentation()->modelVariant()},
               {QStringLiteral("backends"), QJsonArray::fromStringList(m_controller->segmentation()->backends())}});
}

QJsonObject McpDispatcher::opBeginSegmentationSession(const BeginSegmentationSessionArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const double at = args.at.value_or(m_controller->playheadSeconds());
    const bool forTemplate = args.forTemplate.value_or(false);
    m_controller->segmentation()->beginSession(ref.track, ref.clip, at, forTemplate);
    return ok(clipFeedback(ref, {{QStringLiteral("at"), at}, {QStringLiteral("forTemplate"), forTemplate}}));
}

QJsonObject McpDispatcher::opEndSegmentationSession(const EndSegmentationSessionArgs &)
{
    m_controller->segmentation()->endSession();
    return ok({});
}

QJsonObject McpDispatcher::opSetSegmentationFrame(const SetSegmentationFrameArgs &args)
{
    m_controller->segmentation()->setFrame(args.at);
    return ok({{QStringLiteral("at"), args.at}});
}

QJsonObject McpDispatcher::opAddSegmentationPoint(const AddSegmentationPointArgs &args)
{
    const bool include = args.include.value_or(true);
    m_controller->segmentation()->addPoint(args.x, args.y, include);
    return ok({{QStringLiteral("x"), args.x}, {QStringLiteral("y"), args.y}, {QStringLiteral("include"), include}});
}

QJsonObject McpDispatcher::opRemoveSegmentationPoint(const RemoveSegmentationPointArgs &args)
{
    if (args.index < 0)
        return err("bad_args", QStringLiteral("index required"));
    m_controller->segmentation()->removePoint(args.index);
    return ok({{QStringLiteral("removed"), args.index}});
}

QJsonObject McpDispatcher::opClearSegmentationPoints(const ClearSegmentationPointsArgs &)
{
    m_controller->segmentation()->clearPoints();
    return ok({});
}

QJsonObject McpDispatcher::opRunSegmentation(const RunSegmentationArgs &args)
{
    const QString output = segmentationOutputName(args.output.value_or(SegmentationOutput::adjustment));
    if (args.backend)
        m_controller->segmentation()->setBackend(segmentationBackendName(*args.backend));
    m_controller->segmentation()->runSession(output);
    return ok({{QStringLiteral("output"), output}, {QStringLiteral("backend"), m_controller->segmentation()->backend()}});
}

QJsonObject McpDispatcher::opSegmentClip(const SegmentClipArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QList<SegmentationPointArgs> pointArgs = args.points.value_or(QList<SegmentationPointArgs>());
    const bool rvm = args.backend == SegmentationBackend::rvm;
    // RVM takes no prompt, so requiring points there would be a lie about what it needs.
    if (!rvm && pointArgs.isEmpty())
        return err("bad_args", QStringLiteral("points required for the sam2 backend"));
    const QString output = segmentationOutputName(args.output.value_or(SegmentationOutput::adjustment));
    const QString backend = args.backend ? segmentationBackendName(*args.backend) : QString();
    m_controller->segmentation()->segmentClip(ref.track, ref.clip, segmentationPointsFromArgs(pointArgs), output, backend);
    return ok(clipFeedback(ref, {{QStringLiteral("output"), output},
                                 {QStringLiteral("backend"), rvm ? QStringLiteral("rvm") : QStringLiteral("sam2")}}));
}

QJsonObject McpDispatcher::opCancelSegmentation(const CancelSegmentationArgs &)
{
    m_controller->segmentation()->cancel();
    return ok({{QStringLiteral("cancelled"), true}});
}

// ai

QJsonObject McpDispatcher::opDenoiseStatus(const DenoiseStatusArgs &)
{
    return ok({{QStringLiteral("available"), m_controller->denoise()->available()}});
}

QJsonObject McpDispatcher::opApplyDenoise(const ApplyDenoiseArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->denoise()->apply(ref.track, ref.clip);
    return ok(clipFeedback(ref, {{QStringLiteral("started"), true}}));
}

QJsonObject McpDispatcher::opCancelDenoise(const CancelDenoiseArgs &)
{
    m_controller->denoise()->cancel();
    return ok({{QStringLiteral("cancelled"), true}});
}

QJsonObject McpDispatcher::opVoiceIsolationStatus(const VoiceIsolationStatusArgs &)
{
    return ok({{QStringLiteral("available"), m_controller->voiceIsolation()->available()}});
}

QJsonObject McpDispatcher::opIsolateVoice(const IsolateVoiceArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString stem = args.stem == VoiceStem::accompaniment ? QStringLiteral("accompaniment")
                                                               : QStringLiteral("vocals");
    m_controller->voiceIsolation()->apply(ref.track, ref.clip, stem);
    return ok(clipFeedback(ref, {{QStringLiteral("started"), true}}));
}

QJsonObject McpDispatcher::opCancelVoiceIsolation(const CancelVoiceIsolationArgs &)
{
    m_controller->voiceIsolation()->cancel();
    return ok({{QStringLiteral("cancelled"), true}});
}

QJsonObject McpDispatcher::opAiCapabilities(const AiCapabilitiesArgs &)
{
    return m_controller->mcp()->aiCapabilities();
}

QJsonObject McpDispatcher::opFaceDetectionStatus(const FaceDetectionStatusArgs &)
{
    return ok({{QStringLiteral("available"), m_controller->faces()->available()}});
}

QJsonObject McpDispatcher::opDetectFaces(const DetectFacesArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->faces()->detect(ref.track, ref.clip);
    return ok(clipFeedback(ref, {{QStringLiteral("started"), true}}));
}

QJsonObject McpDispatcher::opCancelFaceDetection(const CancelFaceDetectionArgs &)
{
    m_controller->faces()->cancel();
    return ok({{QStringLiteral("cancelled"), true}});
}

QJsonObject McpDispatcher::opClearFaceTrack(const ClearFaceTrackArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->faces()->clearTrack(ref.track, ref.clip);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opMaskFaces(const MaskFacesArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const int faces = m_controller->faces()->addFaceMasks(ref.track, ref.clip, args.padding.value_or(1.4));
    // The controller has already said why in the app's own message line; an agent cannot see
    // that, so the reason has to come back through the error.
    if (faces <= 0)
        return err("no_faces", QStringLiteral("No masks were created. This clip has no face "
                                              "track yet — run detect_faces first — or the "
                                              "scan found no faces in it."));
    return ok(clipFeedback(ref, {{QStringLiteral("faces"), faces}}));
}

QJsonObject McpDispatcher::opEstimateDepth(const EstimateDepthArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->depth()->available())
        return err("addon_missing", QStringLiteral("Depth estimation needs the depth-model addon: "
                                                   "list_addons, then install_addon."));
    const bool high = args.quality.value_or(DepthQuality::draft) == DepthQuality::high;
    const QString id = m_controller->depth()->estimate(ref.track, ref.clip, high);
    if (id.isEmpty())
        return err("failed", m_controller->lastMessage());
    return ok(clipFeedback(ref, {{QStringLiteral("job_id"), id}}));
}

QJsonObject McpDispatcher::opClearDepth(const ClearDepthArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->depth()->clear(ref.track, ref.clip);
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opSampleDepth(const SampleDepthArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const double depth = m_controller->depth()->sampleAt(ref.track, ref.clip, args.x, args.y, args.time.value_or(-1.0));
    if (depth < 0.0)
        return err("no_depth", QStringLiteral("This clip has no estimated depth; run estimate_depth."));
    return ok({{QStringLiteral("depth"), depth}});
}

QJsonObject McpDispatcher::opListAddons(const ListAddonsArgs &)
{
    return m_controller->mcp()->listAddons();
}

QJsonObject McpDispatcher::opInstallAddon(const InstallAddonArgs &args)
{
    return m_controller->mcp()->installAddon(args.id.trimmed());
}

QJsonObject McpDispatcher::opInstallAddons(const InstallAddonsArgs &args)
{
    return m_controller->mcp()->installAddons(args.ids);
}

QJsonObject McpDispatcher::opAddonDetails(const AddonDetailsArgs &args)
{
    return m_controller->mcp()->addonDetails(args.id.trimmed());
}

QJsonObject McpDispatcher::opCancelAddonInstall(const CancelAddonInstallArgs &args)
{
    return m_controller->mcp()->cancelAddonInstall(args.id.trimmed());
}

QJsonObject McpDispatcher::opSetAcceleration(const SetAccelerationArgs &args)
{
    return m_controller->mcp()->setAcceleration(args.variant.trimmed());
}

QJsonObject McpDispatcher::opListFaceTrack(const ListFaceTrackArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    return m_controller->mcp()->listFaceTrack(ref.track, ref.clip);
}

QJsonObject McpDispatcher::opGetJob(const GetJobArgs &args)
{
    return m_controller->mcp()->getJob(args.id.trimmed());
}

QJsonObject McpDispatcher::opCancelJob(const CancelJobArgs &args)
{
    return m_controller->mcp()->cancelJob(args.id.trimmed());
}

// audio

QJsonObject McpDispatcher::audioScope(const ClipRefArgs &ref, const std::optional<AudioAssetRef> &asset,
                                      QString *mode, int *track, int *clip, QString *assetId)
{
    // Mode is chosen by what was passed, most specific first: a clip reference names one
    // clip's source window, an asset names a whole file, and neither means the mix.
    if (ref.clip || ref.index || (ref.track && !asset)) {
        const ClipRef resolved = resolveClip(ref);
        if (!resolved.valid())
            return clipRefError(ref);
        *mode = QStringLiteral("clip");
        *track = resolved.track;
        *clip = resolved.clip;
    } else if (asset) {
        const int index = resolveAsset(audioAssetValue(*asset));
        if (index < 0)
            return err("not_found", QStringLiteral("Unknown asset"));
        AssetLibrary *lib = m_controller->assetLibrary();
        *mode = QStringLiteral("asset");
        *assetId = lib ? lib->assetIdAt(index) : QString();
    }
    return {};
}

QJsonObject McpDispatcher::opAudioSummary(const AudioSummaryArgs &)
{
    return m_controller->mcp()->audioSummary();
}

QJsonObject McpDispatcher::opGetWaveform(const GetWaveformArgs &args)
{
    const int buckets = args.buckets.value_or(400);
    const bool image = args.image.value_or(false);
    const auto waveformImage = [&](const QString &mode, int track, int clipIndex,
                                   const QString &assetId, double start, double duration) {
        return m_controller->mcp()->waveformImage(
            mode, track, clipIndex, assetId, start, duration, args.width.value_or(1400), args.height.value_or(300),
            args.spectrogram.value_or(false), args.summary_buckets.value_or(50), args.words.value_or(true));
    };

    QString mode = QStringLiteral("timeline");
    int track = -1;
    int clip = -1;
    QString assetId;
    if (const QJsonObject bad = audioScope(clipRef(args), args.asset, &mode, &track, &clip, &assetId); !bad.isEmpty())
        return bad;

    if (mode == QLatin1String("clip")) {
        if (image)
            return waveformImage(mode, track, clip, {}, 0.0, 0.0);
        return m_controller->mcp()->waveformForClip(track, clip, buckets);
    }

    if (mode == QLatin1String("asset")) {
        const double start = args.start.value_or(0.0);
        const double duration = args.duration.value_or(0.0);
        if (image)
            return waveformImage(mode, -1, -1, assetId, start, duration);
        return m_controller->mcp()->waveformForAsset(assetId, start, duration, buckets);
    }

    if (!args.duration) {
        return err("bad_args",
                   QStringLiteral("duration required for a timeline waveform (or pass clip/asset)"));
    }
    if (image)
        return waveformImage(mode, -1, -1, {}, args.start.value_or(0.0), *args.duration);
    return m_controller->mcp()->waveformForTimeline(args.start.value_or(0.0), *args.duration, buckets);
}

QJsonObject McpDispatcher::opDetectBeats(const DetectBeatsArgs &args)
{
    return m_controller->mcp()->detectBeats(args.start.value_or(0.0), args.duration, args.force.value_or(false),
                                            args.include_onsets.value_or(false), args.method == RhythmMethod::dsp);
}

QJsonObject McpDispatcher::opAnalyzeRhythm(const AnalyzeRhythmArgs &args)
{
    QString clip;
    if (args.clip || args.track || args.index) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return clipRefError(clipRef(args));
        clip = ref.id;
    }
    if (!clip.isEmpty() && args.source)
        return err("bad_args", QStringLiteral("Pass clip or source, not both"));
    QStringList parts;
    if (args.parts) {
        static const char *const names[] = {"beats", "onsets", "hits", "sections", "drops", "energy"};
        for (const RhythmPart part : *args.parts)
            parts.append(QLatin1String(names[static_cast<int>(part)]));
    } else {
        parts = {QStringLiteral("beats"), QStringLiteral("sections"), QStringLiteral("drops")};
    }
    return m_controller->mcp()->analyzeRhythm(clip, args.source.value_or(QString()), parts, args.force.value_or(false),
                                              args.method == RhythmMethod::dsp);
}

QJsonObject McpDispatcher::opCorrectBeats(const CorrectBeatsArgs &args)
{
    QString clip;
    if (args.clip || args.track || args.index) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return clipRefError(clipRef(args));
        clip = ref.id;
    }
    if (!clip.isEmpty() && args.source)
        return err("bad_args", QStringLiteral("Pass clip or source, not both"));
    if (args.tempo_scale && *args.tempo_scale != 0.5 && *args.tempo_scale != 1.0 && *args.tempo_scale != 2.0)
        return err("bad_args", QStringLiteral("tempo_scale is 0.5, 1 or 2"));
    if (args.beats_per_bar && *args.beats_per_bar == 1)
        return err("bad_args", QStringLiteral("beats_per_bar is 2 to 12, or 0 for the detected meter"));

    drift::RhythmCorrectionEdit edit;
    edit.shift = args.shift.value_or(0.0);
    edit.tempoScale = args.tempo_scale;
    edit.downbeatShift = args.downbeat_shift.value_or(0);
    edit.beatsPerBar = args.beats_per_bar;
    edit.reset = args.reset.value_or(false);
    for (const double t : args.add.value_or(std::vector<double>()))
        edit.add.append(t);
    for (const double t : args.remove.value_or(std::vector<double>()))
        edit.remove.append(t);
    return m_controller->mcp()->correctBeats(clip, args.source.value_or(QString()), edit, false);
}

QJsonObject McpDispatcher::opSetBeatSource(const SetBeatSourceArgs &args)
{
    QString clip;
    if (args.clip || args.track || args.index) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return clipRefError(clipRef(args));
        clip = ref.id;
    }
    if (clip.isEmpty() && !args.automatic.value_or(false))
        return err("bad_args", QStringLiteral("Pass a clip, or automatic:true"));
    if (!clip.isEmpty() && args.automatic.value_or(false))
        return err("bad_args", QStringLiteral("Pass a clip or automatic:true, not both"));
    return m_controller->mcp()->setBeatSource(clip);
}

QJsonObject McpDispatcher::opSetBeatLayers(const SetBeatLayersArgs &args)
{
    return m_controller->mcp()->setBeatLayers(args.grid.value_or(true), args.onsets.value_or(false));
}

QJsonObject McpDispatcher::opBookmarkBeats(const BookmarkBeatsArgs &args)
{
    const QString unit = beatUnitName(args.unit);
    const QString label = args.label.value_or(QString()).trimmed();
    const int added = m_controller->bookmarkBeats(args.start.value_or(0.0), args.duration.value_or(0.0), unit,
                                                  args.min_strength.value_or(0.0),
                                                  label.isEmpty() ? QStringLiteral("Beat") : label);
    if (added == 0 && m_controller->beatTimes(unit, 0.0).isEmpty())
        return err("not_found", QStringLiteral("No beat analysis yet — call detect_beats first"));
    return ok({{QStringLiteral("added"), added}});
}

QJsonObject McpDispatcher::opAddBeatMarkers(const AddBeatMarkersArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QVariantMap result = m_controller->addBeatMarkersForClip(ref.id, args.every.value_or(1));
    if (result.contains(QStringLiteral("error")))
        return opFailure(result);
    return ok({{QStringLiteral("added"), result.value(QStringLiteral("added")).toInt()},
               {QStringLiteral("beats"), result.value(QStringLiteral("beats")).toInt()},
               {QStringLiteral("bpm"), result.value(QStringLiteral("bpm")).toDouble()},
               {QStringLiteral("confidence"), result.value(QStringLiteral("confidence")).toDouble()}});
}

QJsonObject McpDispatcher::opAutoCutToBeat(const AutoCutToBeatArgs &args)
{
    const QVariantMap result = m_controller->autoCutToBeat(args.music.trimmed(), args.clips, args.beats_per_cut.value_or(2),
                                                           args.from_playhead.value_or(false),
                                                           args.sync_downbeats.value_or(true));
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

QJsonObject McpDispatcher::opSetVolume(const SetVolumeArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    return m_controller->mcp()->setClipVolume(ref.track, ref.clip, args.value, args.at.has_value(),
                                              args.at.value_or(0.0));
}

QJsonObject McpDispatcher::opAdjustVolume(const AdjustVolumeArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->offsetClipVolume(ref.track, ref.clip, args.gain_db);
    const drift::Clip &clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
    return ok({{QStringLiteral("id"), clip.id},
               {QStringLiteral("volume"),
                drift::mcpdetail::round3(clip.volume.isEmpty() ? 1.0 : clip.volume.evaluateAt(0))}});
}

QJsonObject McpDispatcher::opSetClipSpatial(const SetClipSpatialArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));

    SpatialPatch patch;
    patch.enabled = args.enabled;
    patch.x = args.x;
    patch.y = args.y;
    patch.z = args.z;
    patch.direction = args.direction;
    patch.height = args.height;
    patch.distance = args.distance;
    patch.width = args.width;
    patch.roomSend = args.room;
    patch.orbitEnabled = args.orbit;
    patch.orbitSecondsPerTurn = args.orbit_seconds_per_turn;
    patch.orbitClockwise = args.orbit_clockwise;
    patch.orbitPhaseDegrees = args.orbit_phase_degrees;

    const bool cartesian = args.x || args.y || args.z;
    const bool spherical = args.direction || args.height || args.distance;
    if (cartesian && spherical)
        return err("bad_args", QStringLiteral("Give the position as x/y/z or as direction/height/distance, not both"));
    if (!args.enabled && !cartesian && !spherical && !args.width && !args.room && !args.orbit
        && !args.orbit_seconds_per_turn && !args.orbit_clockwise && !args.orbit_phase_degrees)
        return err("bad_args", QStringLiteral("Nothing to change: pass enabled, a position, width, room or an orbit field"));

    const drift::Track &track = m_controller->project()->tracks().at(ref.track);
    if (!AppController::clipCarriesAudio(track.clips.at(ref.clip)))
        return err("unsupported", QStringLiteral("This clip has no audio to place in 3D"));
    if (track.locked)
        return err("locked", QStringLiteral("The clip's track is locked"));

    const QString error = m_controller->editClipSpatial(ref.track, ref.clip, patch, args.at);
    if (!error.isEmpty())
        return err("failed", error);
    return ok(m_controller->mcp()->spatialState(ref.track, ref.clip, args.at));
}

QJsonObject McpDispatcher::opSetSpatialAudio(const SetSpatialAudioArgs &args)
{
    if (!args.output && !args.room && !args.ears)
        return err("bad_args", QStringLiteral("Nothing to change: pass output, room and/or ears"));
    ProjectFileController *file = m_controller->projectFile();
    if (args.ears) {
        QStringList known;
        for (const QVariant &set : file->earsSets())
            known.append(set.toMap().value(QStringLiteral("id")).toString());
        if (!known.contains(*args.ears))
            return err("not_found", QStringLiteral("No ears \"%1\"; ears_sets lists: %2")
                                        .arg(*args.ears, known.join(QLatin1String(", "))));
    }
    if (args.output)
        file->setSpatialOutput(*args.output == SpatialOutputName::speakers ? QStringLiteral("speakers")
                                                                          : QStringLiteral("headphones"));
    if (args.room) {
        static const QStringList rooms = {QStringLiteral("none"),       QStringLiteral("smallRoom"),
                                          QStringLiteral("livingRoom"), QStringLiteral("studio"),
                                          QStringLiteral("hall"),       QStringLiteral("cathedral"),
                                          QStringLiteral("outdoors")};
        file->setSpatialRoom(rooms.at(static_cast<int>(*args.room)));
    }
    if (args.ears)
        file->setSpatialEars(*args.ears);
    return ok(m_controller->mcp()->spatialAudioState());
}

QJsonObject McpDispatcher::opManageEars(const ManageEarsArgs &args)
{
    ProjectFileController *file = m_controller->projectFile();
    if (args.action == EarsAction::import_) {
        if (!args.path || args.path->isEmpty())
            return err("bad_args", QStringLiteral("import needs path"));
        if (file->earsImporting())
            return err("busy", QStringLiteral("Another import is still running"));
        QString id;
        QString error;
        QEventLoop loop;
        QObject::connect(file, &ProjectFileController::earsImportFinished, &loop,
                         [&](const QString &newId, const QString &message) {
                             id = newId;
                             error = message;
                             loop.quit();
                         });
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, &loop, &QEventLoop::quit);
        file->importEars(QUrl::fromLocalFile(*args.path), args.name.value_or(QString()));
        if (loop.exec() != 0 || (id.isEmpty() && error.isEmpty()))
            return err("failed", QStringLiteral("Drift is shutting down"));
        if (id.isEmpty())
            return err("failed", error);
        QJsonObject reply = m_controller->mcp()->spatialAudioState();
        reply.insert(QStringLiteral("id"), id);
        return ok(reply);
    }
    if (!args.id || args.id->isEmpty())
        return err("bad_args", QStringLiteral("rename and remove need id"));
    if (args.action == EarsAction::rename) {
        if (!args.name)
            return err("bad_args", QStringLiteral("rename needs name"));
        if (!file->renameEars(*args.id, *args.name))
            return err("failed", file->earsError());
    } else if (!file->removeEars(*args.id)) {
        return err("failed", file->earsError());
    }
    return ok(m_controller->mcp()->spatialAudioState());
}

QJsonObject McpDispatcher::opClearBeatAnalysis(const ClearBeatAnalysisArgs &)
{
    m_controller->clearBeatAnalysis();
    return ok({});
}

QJsonObject McpDispatcher::opDetectSilence(const DetectSilenceArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    const bool vad = args.method == SilenceMethod::vad;
    const QString method = vad ? QStringLiteral("vad") : QStringLiteral("energy");
    const double threshold = args.threshold.value_or(vad ? 0.5 : 0.02);
    const double minDuration = args.min_duration.value_or(0.35);
    const double padding = args.padding.value_or(0.08);
    if (ref.valid())
        return m_controller->mcp()->detectSilence(ref.track, ref.clip, 0, 0, threshold, minDuration, padding, method);
    if (!args.start || !args.duration)
        return err("bad_args", QStringLiteral("clip, or start+duration, required"));
    return m_controller->mcp()->detectSilence(-1, -1, *args.start, *args.duration, threshold, minDuration, padding,
                                              method);
}

QJsonObject McpDispatcher::opRemoveSilence(const RemoveSilenceArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    const bool vad = args.method == SilenceMethod::vad;
    const QString method = vad ? QStringLiteral("vad") : QStringLiteral("energy");
    const double threshold = args.threshold.value_or(vad ? 0.5 : 0.02);
    const double minDuration = args.min_duration.value_or(0.35);
    const double padding = args.padding.value_or(0.08);
    const double declick = args.declick.value_or(0.03);
    if (ref.valid())
        return m_controller->mcp()->removeSilence(ref.track, ref.clip, threshold, minDuration, padding, declick, method);
    if (!args.track)
        return err("bad_args", QStringLiteral("clip or track required"));
    return m_controller->mcp()->removeSilence(*args.track, -1, threshold, minDuration, padding, declick, method);
}

QJsonObject McpDispatcher::opAnalyzeLoudness(const AnalyzeLoudnessArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (ref.valid())
        return m_controller->mcp()->analyzeLoudness(ref.track, ref.clip, 0, 0);
    if (!args.start || !args.duration)
        return err("bad_args", QStringLiteral("clip, or start+duration, required"));
    return m_controller->mcp()->analyzeLoudness(-1, -1, *args.start, *args.duration);
}

QJsonObject McpDispatcher::opAudioMeasure(const AudioMeasureArgs &args)
{
    McpController::AudioRequest req;
    req.start = args.start.value_or(0.0);
    req.duration = args.duration.value_or(0.0);
    req.curve = args.curve.value_or(false);
    if (const QJsonObject bad = audioScope(clipRef(args), args.asset, &req.mode, &req.track, &req.clip, &req.assetId);
        !bad.isEmpty())
        return bad;
    return m_controller->mcp()->audioMeasure(req);
}

QJsonObject McpDispatcher::opAudioEvents(const AudioEventsArgs &args)
{
    McpController::AudioRequest req;
    req.start = args.start.value_or(0.0);
    req.duration = args.duration.value_or(0.0);
    req.limit = args.limit.value_or(200);
    req.minProminence = args.min_prominence_db.value_or(0.0);
    if (const QJsonObject bad = audioScope(clipRef(args), args.asset, &req.mode, &req.track, &req.clip, &req.assetId);
        !bad.isEmpty())
        return bad;
    return m_controller->mcp()->audioEvents(req);
}

QJsonObject McpDispatcher::opAudioSync(const AudioSyncArgs &args)
{
    McpController::AudioRequest req;
    req.start = args.start.value_or(0.0);
    req.duration = args.duration.value_or(0.0);
    req.toleranceMs = args.tolerance_ms.value_or(40.0);
    if (args.at) {
        req.hasAt = true;
        req.at = *args.at;
    }
    if (const QJsonObject bad = audioScope(clipRef(args), args.asset, &req.mode, &req.track, &req.clip, &req.assetId);
        !bad.isEmpty())
        return bad;
    return m_controller->mcp()->audioSync(req);
}

QJsonObject McpDispatcher::opAudioTag(const AudioTagArgs &args)
{
    McpController::AudioRequest req;
    req.start = args.start.value_or(0.0);
    req.duration = args.duration.value_or(0.0);
    req.limit = args.limit.value_or(200);
    req.tagLimit = args.limit.value_or(20);
    req.sections = args.sections.value_or(true);
    if (args.at) {
        req.hasAt = true;
        req.at = *args.at;
    }
    if (const QJsonObject bad = audioScope(clipRef(args), args.asset, &req.mode, &req.track, &req.clip, &req.assetId);
        !bad.isEmpty())
        return bad;
    return m_controller->mcp()->audioTag(req);
}

QJsonObject McpDispatcher::opAudioFind(const AudioFindArgs &args)
{
    McpController::AudioRequest req;
    req.start = args.start.value_or(0.0);
    req.duration = args.duration.value_or(0.0);
    req.term = args.term.trimmed();
    req.top = args.top.value_or(5);
    if (const QJsonObject bad = audioScope(clipRef(args), args.asset, &req.mode, &req.track, &req.clip, &req.assetId);
        !bad.isEmpty())
        return bad;
    return m_controller->mcp()->audioFind(req);
}

QJsonObject McpDispatcher::opAudioRank(const AudioRankArgs &args)
{
    McpController::AudioRequest req;
    req.term = args.term.trimmed();
    req.top = args.top.value_or(5);
    AssetLibrary *lib = m_controller->assetLibrary();
    for (const AudioAssetRef &asset : args.assets.value_or(QList<AudioAssetRef>())) {
        const QJsonValue value = audioAssetValue(asset);
        const int index = resolveAsset(value);
        if (index < 0)
            return err("not_found", QStringLiteral("Unknown asset: %1").arg(value.toVariant().toString()));
        req.assetIds.append(lib ? lib->assetIdAt(index) : QString());
    }
    return m_controller->mcp()->audioRank(req);
}

QJsonObject McpDispatcher::opAudioPresence(const AudioPresenceArgs &args)
{
    McpController::AudioRequest req;
    req.start = args.start.value_or(0.0);
    req.duration = args.duration.value_or(0.0);
    if (const QJsonObject bad = audioScope(clipRef(args), args.asset, &req.mode, &req.track, &req.clip, &req.assetId);
        !bad.isEmpty())
        return bad;
    return m_controller->mcp()->audioPresence(req);
}

QJsonObject McpDispatcher::opAudioSheet(const AudioSheetArgs &args)
{
    McpController::AudioRequest req;
    req.start = args.start.value_or(0.0);
    req.duration = args.duration.value_or(0.0);
    req.width = args.width.value_or(2000);
    req.frames = args.frames.value_or(true);
    req.toPath = args.return_ == SheetReturn::path;
    req.tags = args.tags.value_or(true);
    if (args.at) {
        req.hasAt = true;
        req.at = *args.at;
    }
    if (const QJsonObject bad = audioScope(clipRef(args), args.asset, &req.mode, &req.track, &req.clip, &req.assetId);
        !bad.isEmpty())
        return bad;
    return m_controller->mcp()->audioSheet(req);
}

QJsonObject McpDispatcher::opNormalizeVolume(const NormalizeVolumeArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    return m_controller->mcp()->normalizeVolume(ref.track, ref.clip, args.target_lufs.value_or(-16.0));
}

QJsonObject McpDispatcher::opDuckUnder(const DuckUnderArgs &args)
{
    const ClipRef music = resolveClip(clipRef(args));
    if (!music.valid())
        return err("not_found", QStringLiteral("Unknown music clip"));
    QStringList overClips;
    for (const QString &id : args.over_clips.value_or(std::vector<QString>()))
        overClips.append(id.trimmed());
    drift::DuckSettings settings;
    const double amount = args.amount.value_or(0.3);
    settings.reduceDb = args.reduce_db ? qMin(0.0, *args.reduce_db) : (amount > 0.0 ? 20.0 * std::log10(amount) : -120.0);
    settings.attackSeconds = args.attack.value_or(0.12);
    settings.releaseSeconds = args.release.value_or(0.25);
    settings.holdSeconds = args.hold.value_or(0.5);
    return m_controller->mcp()->duckUnder(music.track, music.clip, args.over_track.value_or(-1), overClips, settings,
                                          args.sensitivity.value_or(0.5), args.method.value_or(QStringLiteral("auto")));
}

// scene

QJsonObject McpDispatcher::opDetectScenes(const DetectScenesArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    return m_controller->mcp()->detectScenes(ref.track, ref.clip, args.threshold.value_or(0.0),
                                             args.min_scene.value_or(0.0), args.with_objects.value_or(false));
}

QJsonObject McpDispatcher::opListScenes(const ListScenesArgs &args)
{
    int track = -1;
    int clipIndex = -1;
    if (args.clip || args.track || args.index) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return clipRefError(clipRef(args));
        track = ref.track;
        clipIndex = ref.clip;
    }
    const QString sort = args.sort.value_or(SceneSort::time) == SceneSort::score ? QStringLiteral("score")
                                                                                 : QStringLiteral("time");
    return m_controller->mcp()->listScenes(args.label.value_or(QString()).trimmed(), args.min_score.value_or(0.0), sort,
                                           args.limit.value_or(200), track, clipIndex);
}

QJsonObject McpDispatcher::opDescribeClip(const DescribeClipArgs &args)
{
    int track = -1;
    int clipIndex = -1;
    if (args.clip || args.track || args.index) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return clipRefError(clipRef(args));
        track = ref.track;
        clipIndex = ref.clip;
    }
    return m_controller->mcp()->describeClip(args.top.value_or(5), track, clipIndex);
}

QJsonObject McpDispatcher::opFindScenes(const FindScenesArgs &args)
{
    return m_controller->mcp()->findScenes(args.label.value_or(QString()).trimmed(), args.min_score.value_or(0.0),
                                           args.track.value_or(-1), args.limit.value_or(50));
}

QJsonObject McpDispatcher::opBookmarkScenes(const BookmarkScenesArgs &args)
{
    const double minScore = args.min_score.value_or(0.0);
    const QString label = args.label.value_or(QString()).trimmed();
    const int added = m_controller->scenes()->bookmarkScenes(
        minScore, label, args.prefix ? args.prefix->trimmed() : QStringLiteral("Scene"));
    if (added == 0) {
        return err("not_found",
                   QStringLiteral("No scene analysis to mark — call detect_scenes first"));
    }
    QJsonArray at;
    for (double t : m_controller->scenes()->cutTimes(minScore, label))
        at.append(t);
    return ok({{QStringLiteral("added"), added}, {QStringLiteral("at"), at}});
}

QJsonObject McpDispatcher::opSetSceneThreshold(const SetSceneThresholdArgs &args)
{
    m_controller->scenes()->setThreshold(args.threshold);
    return ok({{QStringLiteral("threshold"), args.threshold}});
}

QJsonObject McpDispatcher::opClearScenes(const ClearScenesArgs &)
{
    m_controller->scenes()->clear();
    return ok({});
}

QJsonObject McpDispatcher::opCancelSceneDetection(const CancelSceneDetectionArgs &)
{
    m_controller->scenes()->cancel();
    return ok({});
}

// multicam

QJsonObject McpDispatcher::opSetupMulticam(const SetupMulticamArgs &)
{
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
                QJsonArray::fromVariantList(drift::json::toVariantList(m_controller->multicamAngles()))}});
}

QJsonObject McpDispatcher::opSwitchAngle(const SwitchAngleArgs &args)
{
    m_controller->switchMulticamAngle(args.angle);
    return ok({{QStringLiteral("angle"), m_controller->multicamActiveAngle()}});
}

QJsonObject McpDispatcher::opEndMulticam(const EndMulticamArgs &)
{
    m_controller->endMulticamSession();
    return ok({{QStringLiteral("active"), m_controller->multicamActive()}});
}

QJsonObject McpDispatcher::opSaveMulticamSeparate(const SaveMulticamSeparateArgs &)
{
    m_controller->saveMulticamAsSeparateTracks();
    return ok({{QStringLiteral("active"), m_controller->multicamActive()}});
}

QJsonObject McpDispatcher::opSaveMulticamCombined(const SaveMulticamCombinedArgs &)
{
    m_controller->saveMulticamCombined();
    return ok({{QStringLiteral("active"), m_controller->multicamActive()}});
}

// market

QJsonObject McpDispatcher::opMarketStatus(const MarketStatusArgs &args)
{
    return marketStatus(m_controller->marketplace(), args);
}

QJsonObject McpDispatcher::opMarketSearch(const MarketSearchArgs &args)
{
    return marketSearch(m_controller->marketplace(), args);
}

QJsonObject McpDispatcher::opMarketItem(const MarketItemArgs &args)
{
    return marketItem(m_controller->marketplace(), args);
}

QJsonObject McpDispatcher::opMarketResolve(const MarketResolveArgs &args)
{
    return marketResolve(m_controller->marketplace(), args);
}

QJsonObject McpDispatcher::opMarketPreview(const MarketPreviewArgs &args)
{
    return marketPreview(m_controller->marketplace(), args);
}

QJsonObject McpDispatcher::opMarketDownloads(const MarketDownloadsArgs &args)
{
    return marketDownloads(m_controller->marketplace(), args);
}

QJsonObject McpDispatcher::opMarketCancelDownload(const MarketCancelDownloadArgs &args)
{
    return marketCancelDownload(m_controller->marketplace(), args.id);
}

QJsonObject McpDispatcher::opMarketRetryDownload(const MarketRetryDownloadArgs &args)
{
    return marketRetryDownload(m_controller->marketplace(), args.id);
}

QJsonObject McpDispatcher::opMarketOpen(const MarketOpenArgs &args)
{
    return marketOpen(m_controller->marketplace(), args);
}

QJsonObject McpDispatcher::opMarketInstall(const MarketInstallArgs &args)
{
    const McpMarketContext &market = m_controller->marketplace();
    const bool place = args.place.has_value();
    if (place && args.wait.value_or(0) <= 0)
        return err("bad_args", QStringLiteral("place needs wait > 0 so the item is installed before it is placed"));
    if (place && args.source.startsWith(QLatin1String("community.")))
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
    QJsonObject placeArgs;
    if (args.place->at)
        placeArgs.insert(QStringLiteral("at"), *args.place->at);
    if (args.place->track)
        placeArgs.insert(QStringLiteral("track"), *args.place->track);
    if (args.place->new_track)
        placeArgs.insert(QStringLiteral("new_track"), *args.place->new_track);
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

// transcript

QJsonObject McpDispatcher::opTranscribe(const TranscribeArgs &args)
{
    QStringList assets;
    const QString asset = args.asset.value_or(QString()).trimmed();
    if (!asset.isEmpty())
        assets.append(asset);
    for (const QString &clipId : args.clips.value_or(std::vector<QString>())) {
        const QPair<int, int> loc = m_controller->mcp()->locateClip(clipId.trimmed());
        if (loc.first < 0)
            return clipRefError(ClipRefArgs{.clip = clipId, .track = {}, .index = {}});
        const QString id = m_controller->project()->tracks().at(loc.first).clips.at(loc.second).assetId;
        if (!id.isEmpty() && !assets.contains(id))
            assets.append(id);
    }
    if (assets.isEmpty()) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return err("bad_args", QStringLiteral("asset, clip or clips required"));
        const QString id = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).assetId;
        if (id.isEmpty())
            return err("type_mismatch", QStringLiteral("That clip has no media to transcribe"));
        assets.append(id);
    }
    return m_controller->mcp()->transcribe(assets, args);
}

QJsonObject McpDispatcher::opGetTranscript(const GetTranscriptArgs &args)
{
    const QString asset = args.asset.value_or(QString()).trimmed();
    if (!asset.isEmpty())
        return m_controller->mcp()->getTranscript(asset, -1, -1, 0, 0, args);
    if (args.start && args.end && !args.clip)
        return m_controller->mcp()->getTranscript({}, -1, -1, *args.start, *args.end, args);
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return err("bad_args", QStringLiteral("asset, clip, or start+end required"));
    return m_controller->mcp()->getTranscript({}, ref.track, ref.clip, 0, 0, args);
}

QJsonObject McpDispatcher::opCutWords(const CutWordsArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    return m_controller->mcp()->cutWords(ref.track, ref.clip, args);
}

QJsonObject McpDispatcher::opKeepRanges(const KeepRangesArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    QJsonArray ranges;
    for (const KeepRange &range : args.ranges)
        ranges.append(QJsonObject{{QStringLiteral("start"), range.start}, {QStringLiteral("end"), range.end}});
    return m_controller->mcp()->keepRanges(ref.track, ref.clip, ranges, args.padding.value_or(0.0),
                                           args.declick.value_or(0.03), args.ripple.value_or(true));
}

QJsonObject McpDispatcher::opAssemble(const AssembleArgs &args)
{
    QJsonArray edl;
    for (const AssembleTake &take : args.edl)
        edl.append(QJsonObject{{QStringLiteral("asset"), take.asset},
                               {QStringLiteral("start"), take.start},
                               {QStringLiteral("end"), take.end}});
    return m_controller->mcp()->assemble(edl, args.track.value_or(-1), args.at.has_value(), args.at.value_or(0.0),
                                         args.padding.value_or(0.0), args.declick.value_or(0.03));
}

QJsonObject McpDispatcher::opDiarize(const DiarizeArgs &args)
{
    QString asset = args.asset.value_or(QString()).trimmed();
    if (asset.isEmpty()) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return err("bad_args", QStringLiteral("asset or clip required"));
        asset = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).assetId;
    }
    return m_controller->mcp()->diarize(asset, args);
}

// voice

QJsonObject McpDispatcher::opTtsGenerate(const TtsGenerateArgs &args)
{
    return m_controller->mcp()->ttsGenerate(args);
}

QJsonObject McpDispatcher::opSfxGenerate(const SfxGenerateArgs &args)
{
    return m_controller->mcp()->sfxGenerate(args);
}

QJsonObject McpDispatcher::opListVoices(const ListVoicesArgs &args)
{
    return m_controller->mcp()->listVoices(args);
}

QJsonObject McpDispatcher::opCloudProviderStatus(const CloudProviderStatusArgs &)
{
    return m_controller->mcp()->cloudProviderStatus();
}

QJsonObject McpDispatcher::opLocalTtsStatus(const LocalTtsStatusArgs &args)
{
    return m_controller->mcp()->localTtsStatus(args.warm_up.value_or(false));
}

QJsonObject McpDispatcher::opListLocalVoices(const ListLocalVoicesArgs &)
{
    return m_controller->mcp()->listLocalVoices();
}

QJsonObject McpDispatcher::opAddVoice(const AddVoiceArgs &args)
{
    if (!args.clip && !args.track)
        return m_controller->mcp()->addVoice(args, -1, -1);
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    return m_controller->mcp()->addVoice(args, ref.track, ref.clip);
}

QJsonObject McpDispatcher::opRenameVoice(const RenameVoiceArgs &args)
{
    return m_controller->mcp()->renameVoice(args.voice.trimmed(), args.name.trimmed());
}

QJsonObject McpDispatcher::opRemoveVoice(const RemoveVoiceArgs &args)
{
    return m_controller->mcp()->removeVoice(args.voice.trimmed());
}

QJsonObject McpDispatcher::opVoiceoverFromSubtitles(const VoiceoverFromSubtitlesArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    return m_controller->mcp()->voiceoverFromSubtitles(ref.track, ref.clip, args);
}

QJsonObject McpDispatcher::opGetTeleprompter(const GetTeleprompterArgs &)
{
    return teleprompterState(m_controller->teleprompter(), true);
}

QJsonObject McpDispatcher::opSetTeleprompter(const SetTeleprompterArgs &args)
{
    TeleprompterController *prompter = m_controller->teleprompter();
    // Checked before anything changes, so a refusal changes nothing.
    QString script;
    if (args.script) {
        script = *args.script;
        script.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        QString current = prompter->script();
        current.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));   // echoing back what get returned never conflicts
        if (!current.isEmpty() && current != script && !args.replace.value_or(false))
            return err("conflict", QStringLiteral("The teleprompter holds a different script (%1 characters), and it can't be undone; "
                                                  "read it with get_teleprompter and pass replace:true to overwrite it")
                                       .arg(prompter->script().size()));
    }
    if (args.speed)
        prompter->setSpeed(*args.speed);
    if (args.font_size)
        prompter->setFontSize(*args.font_size);
    if (args.overlay)
        prompter->setOverlayEnabled(*args.overlay);
    if (args.follow_recording)
        prompter->setFollowRecording(*args.follow_recording);
    if (args.script && script != prompter->script()) {
        prompter->setScript(script);   // marks the project unsaved; not an undo step
        prompter->reset();             // a new script is read from the top
    }
    return teleprompterState(prompter, false);
}

// procedural

QJsonObject McpDispatcher::opProceduralAuthoringGuide(const ProceduralAuthoringGuideArgs &)
{
    return procedural::guide();
}

QJsonObject McpDispatcher::opListProcedurals(const ListProceduralsArgs &)
{
    return procedural::list();
}

QJsonObject McpDispatcher::opListMaterialPresets(const ListMaterialPresetsArgs &)
{
    return procedural::materialPresets();
}

QJsonObject McpDispatcher::opCreateProcedural(const CreateProceduralArgs &args)
{
    return procedural::create(m_controller, args);
}

QJsonObject McpDispatcher::opUpdateProcedural(const UpdateProceduralArgs &args)
{
    return procedural::update(m_controller, args);
}

QJsonObject McpDispatcher::opGetProceduralSource(const GetProceduralSourceArgs &args)
{
    return procedural::source(m_controller, args);
}

QJsonObject McpDispatcher::opDeleteProcedural(const DeleteProceduralArgs &args)
{
    return procedural::remove(m_controller, args);
}

QJsonObject McpDispatcher::opSaveProceduralToLibrary(const SaveProceduralToLibraryArgs &args)
{
    return procedural::saveToLibrary(m_controller, args);
}

QJsonObject McpDispatcher::opAcceptSceneCode(const AcceptSceneCodeArgs &args)
{
    return procedural::acceptSceneCode(m_controller, args);
}

QJsonObject McpDispatcher::opAddProcedural(const AddProceduralArgs &args)
{
    return procedural::add(m_controller, args);
}

QJsonObject McpDispatcher::opListSceneTemplates(const ListSceneTemplatesArgs &args)
{
    return procedural::templates(args);
}

QJsonObject McpDispatcher::opAddSceneTemplate(const AddSceneTemplateArgs &args)
{
    return procedural::addTemplate(m_controller, args);
}

QJsonObject McpDispatcher::opReplaceSceneTemplate(const ReplaceSceneTemplateArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    return procedural::replaceTemplate(m_controller, args, ref.track, ref.clip);
}

QJsonObject McpDispatcher::opEvaluateProcedural(const EvaluateProceduralArgs &args)
{
    const bool byClip = args.clip || (args.track && args.index);
    if (!byClip)
        return procedural::evaluate(m_controller, args, nullptr);
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    return procedural::evaluate(m_controller, args, &m_controller->project()->tracks().at(ref.track).clips.at(ref.clip));
}

QJsonObject McpDispatcher::opListSceneNodes(const ListSceneNodesArgs &args)
{
    return scenegraph::nodes(args);
}

QJsonObject McpDispatcher::opSceneGraphGet(const SceneGraphGetArgs &args)
{
    return scenegraph::get(m_controller, args);
}

QJsonObject McpDispatcher::opSceneGraphUpdate(const SceneGraphUpdateArgs &args)
{
    return scenegraph::update(m_controller, args);
}

QJsonObject McpDispatcher::opSceneToScript(const SceneToScriptArgs &args)
{
    return scenegraph::toScript(m_controller, args);
}

// generators

QJsonObject McpDispatcher::opListGenerators(const ListGeneratorsArgs &)
{
    QJsonArray kinds;
    for (const drift::GeneratorKind &kind : drift::generatorKinds()) {
        QJsonArray params;
        for (const drift::EffectParamSpec &spec : kind.parameters) {
            QJsonObject p{{QStringLiteral("key"), spec.key},
                          {QStringLiteral("label"), spec.label},
                          {QStringLiteral("type"), spec.typeName()}};
            if (spec.isColor()) {
                p.insert(QStringLiteral("default"), spec.defaultColorHex);
                // Which colours carry opacity, so a caller knows where the last two digits of
                // "#rrggbbaa" are kept and where they are dropped.
                p.insert(QStringLiteral("alpha"), spec.alpha);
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
        // The params a preset starts from, so a caller can see what it has already decided: the
        // fireworks preset turns rainbow on, which otherwise silently overrides a colour given
        // alongside it.
        QJsonObject params;
        for (auto it = preset.params.constBegin(); it != preset.params.constEnd(); ++it)
            params.insert(it.key(), QJsonValue::fromVariant(it.value()));
        QJsonObject row{{QStringLiteral("id"), preset.id},
                        {QStringLiteral("name"), preset.label},
                        {QStringLiteral("kind"), preset.kindId},
                        {QStringLiteral("duration"), preset.durationSec}};
        if (!params.isEmpty())
            row.insert(QStringLiteral("params"), params);
        presets.append(row);
    }
    return ok({{QStringLiteral("generators"), kinds}, {QStringLiteral("presets"), presets}});
}

QJsonObject McpDispatcher::opAddGenerator(const AddGeneratorArgs &args)
{
    const QString id = args.id.trimmed();
    if (id.isEmpty())
        return err("bad_args", QStringLiteral("id required - call list_generators"));
    if (!drift::generatorKind(id) && !drift::generatorPreset(id))
        return err("not_found", QStringLiteral("No generator or preset %1 - call list_generators").arg(id));
    const double at = args.at.value_or(m_controller->playheadSeconds());
    drift::GeneratorClipOptions opts;
    opts.duration = args.duration.value_or(0.0);
    if (args.seed) {
        opts.seeded = true;
        opts.seed = *args.seed;
    }
    opts.name = args.name.value_or(QString());
    const QVariantMap params = args.params.value_or(QVariantMap());
    for (auto it = params.cbegin(); it != params.cend(); ++it)
        opts.params.append(drift::KeyValueEntry{it.key(), it.value()});
    const drift::GeneratorClipResult reply = m_controller->addGeneratorClip(id, args.track.value_or(-1), at, opts);
    if (!reply.ok)
        return err("bad_args", reply.error);
    QJsonObject out = drift::json::toObject(reply);
    out.remove(QStringLiteral("error"));
    out.insert(QStringLiteral("n"), 1);
    return out;
}

QJsonObject McpDispatcher::opSetGenerator(const SetGeneratorArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const drift::Clip clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
    if (clip.type != drift::ClipType::Generator && clip.type != drift::ClipType::Procedural)
        return err("type_mismatch", QStringLiteral("clip is not a generator or procedural clip"));
    // A generator's schema is its kind's, an add_procedural clip's is its package's. The setters
    // below already take either, so the op does too rather than leaving procedural params
    // reachable only through proc.<param> keyframes.
    const bool isGenerator = clip.type == drift::ClipType::Generator;
    QString kindId = clip.procedural.packageId;
    QList<drift::EffectParamSpec> specs;
    if (isGenerator) {
        const drift::GeneratorKind *kind = drift::generatorKind(kindId);
        if (!kind)
            return err("not_found", QStringLiteral("unknown generator kind %1").arg(kindId));
        specs = kind->parameters;
    } else {
        const drift::ProceduralPackage pkg = proceduralForId(kindId);
        if (pkg.id.isEmpty())
            return err("not_found", QStringLiteral("unknown procedural package %1").arg(kindId));
        specs = pkg.parameters;
    }
    const char *listOp = isGenerator ? "list_generators" : "list_procedurals";
    const QVariantMap params = args.params.value_or(QVariantMap());
    for (auto it = params.constBegin(); it != params.constEnd(); ++it) {
        const drift::EffectParamSpec *spec = nullptr;
        for (const drift::EffectParamSpec &candidate : specs) {
            if (candidate.key == it.key() || it.key().startsWith(candidate.key + QLatin1Char('.'))) {
                spec = &candidate;
                break;
            }
        }
        if (!spec)
            return err("bad_args", QStringLiteral("%1 has no param \"%2\" - see %3")
                                       .arg(kindId, it.key(), QString::fromUtf8(listOp)));
        bool ok = false;
        if (spec->isColor()) {
            ok = m_controller->setProceduralColorParam(ref.track, ref.clip, spec->key, it.value().toString());
        } else if (spec->isVec2()) {
            const bool isX = it.key().endsWith(QLatin1String(".x"));
            const bool isY = it.key().endsWith(QLatin1String(".y"));
            if (!isX && !isY) {
                // list_generators reports a point's default as [x, y], so take that form too
                // rather than only the split keys; add_generator reads both as well.
                const QVariantList xy = it.value().toList();
                if (xy.size() != 2)
                    return err("bad_args", QStringLiteral("%1 is a point: give [x, y], or %1.x and %1.y").arg(spec->key));
                ok = m_controller->setProceduralVec2Param(ref.track, ref.clip, spec->key,
                                                          xy.at(0).toDouble(), xy.at(1).toDouble());
            } else {
                const QMap<QString, QVariant> &stored = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).procedural.parameters;
                const double x = isX ? it.value().toDouble() : stored.value(spec->key + QLatin1String(".x"), spec->defaultX).toDouble();
                const double y = isY ? it.value().toDouble() : stored.value(spec->key + QLatin1String(".y"), spec->defaultY).toDouble();
                ok = m_controller->setProceduralVec2Param(ref.track, ref.clip, spec->key, x, y);
            }
        } else if (spec->isFilePath()) {
            ok = m_controller->setProceduralTextParam(ref.track, ref.clip, spec->key, it.value().toString());
        } else {
            const double v = it.value().typeId() == QMetaType::Bool ? (it.value().toBool() ? 1.0 : 0.0) : it.value().toDouble();
            ok = m_controller->setProceduralParam(ref.track, ref.clip, spec->key, v);
        }
        if (!ok)
            return err("bad_args", QStringLiteral("could not set %1").arg(it.key()));
    }
    if (args.seed)
        m_controller->setProceduralSeed(ref.track, ref.clip, *args.seed);
    return QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("n"), 1}};
}

} // namespace drift::mcp
