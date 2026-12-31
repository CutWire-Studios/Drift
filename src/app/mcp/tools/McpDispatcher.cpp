#include "app/mcp/tools/McpDispatcher.h"
#include "engine/packages/animations/AnimationCatalog.h"
#include "app/forge/PackageInstaller.h"
#include "engine/packages/audio/AudioEffectCatalog.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/encode/export/Exporter.h"
#include "core/storage/StorageManager.h"
#include "core/edit/TimelineOps.h"
#include "app/editor/PreferencesController.h"
#include "app/editor/keymap/KeymapPresets.h"
#include "app/editor/sessions/SpeedCurveController.h"
#include "app/editor/sessions/KeyframeController.h"
#include "app/mcp/ViewJson.h"
#include "app/mcp/args/McpOpRegistry.h"
#include "app/mcp/McpController.h"
#include "app/mcp/tools/McpCatalog.h"
#include "app/mcp/tools/McpWorkspace.h"
#include "app/mcp/protocol/McpJson.h"
#include "app/mcp/McpDetail.h"

#include "core/text/TextStyle.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/base/Time.h"
#include "core/animation/Easing.h"
#include "core/animation/EasingPresetStore.h"
#include "app/editor/AppController.h"
#include "app/jobs/render/BakeController.h"
#include "app/editor/ProjectFileController.h"
#include "app/bin/AssetLibrary.h"
#include "app/bin/MediaBinController.h"
#include "app/bin/MediaBinHealth.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

namespace drift::mcp {

QString effectCatalogKey(const QString &id)
{
    QString k = id.trimmed().toLower();
    if (k.startsWith(QLatin1String("builtin.effects.")))
        k.remove(0, 16);
    k.replace(QLatin1Char('.'), QLatin1Char('_'));
    return k;
}

namespace {

QSet<QString> clipIdSet(AppController *c)
{
    QSet<QString> ids;
    for (const TrackView &track : c->tracks())
        for (const TrackClipEntry &clip : track.clips)
            ids.insert(clip.id);
    return ids;
}

// The editor's X/Y link is a UI convenience that quietly writes the other axis. Agents address each
// property on its own, so keyframe ops run with it off unless they ask for it.
struct PositionLinkGuard
{
    PositionLinkGuard(AppController *controller, bool linked)
        : m_controller(controller), m_was(controller->positionLinked())
    {
        m_controller->setPositionLinked(linked);
    }
    ~PositionLinkGuard() { m_controller->setPositionLinked(m_was); }
    AppController *m_controller;
    bool m_was;
};

// Snapping exists because a pointer is imprecise. A time given over MCP is not: it was computed, so
// an op that is handed one places the clip there and lets a real collision be the only thing that
// moves it. The armed beat grid is the exception, because set_beat_layers({grid:true}) is an agent
// asking for quantisation and snapping is how that is delivered. The editor's setting is restored
// either way.
struct SnapOffGuard
{
    explicit SnapOffGuard(AppController *controller)
        : m_controller(controller), m_was(controller->snapEnabled())
    {
        if (!m_controller->beatGridVisible())
            m_controller->setSnapEnabled(false);
    }
    ~SnapOffGuard() { m_controller->setSnapEnabled(m_was); }
    AppController *m_controller;
    bool m_was;
};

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
            const QStringList options = p.value(QStringLiteral("options")).toStringList();
            if (!options.isEmpty())
                row.insert(QStringLiteral("options"), QJsonArray::fromStringList(options));
            // Audio effect hints; only present when the manifest set them.
            const QString unit = p.value(QStringLiteral("unit")).toString();
            if (!unit.isEmpty())
                row.insert(QStringLiteral("unit"), unit);
            for (const char *flag : {"advanced", "logScale", "tempoSync"}) {
                if (p.value(QLatin1String(flag)).toBool())
                    row.insert(QLatin1String(flag), true);
            }
            if (!row.isEmpty())
                compactParams.append(row);
        }
        if (!compactParams.isEmpty())
            o.insert(QStringLiteral("params"), compactParams);
    }
    const QVariantList presets = item.value(QStringLiteral("presets")).toList();
    if (!presets.isEmpty()) {
        QJsonArray rows;
        for (const QVariant &preset : presets) {
            const QVariantMap p = preset.toMap();
            rows.append(QJsonObject{{QStringLiteral("id"), p.value(QStringLiteral("id")).toString()},
                                    {QStringLiteral("label"), p.value(QStringLiteral("displayName")).toString()},
                                    {QStringLiteral("values"),
                                     QJsonObject::fromVariantMap(p.value(QStringLiteral("values")).toMap())}});
        }
        o.insert(QStringLiteral("presets"), rows);
    }
    return o;
}

QString findNewClipId(const QSet<QString> &before, const QSet<QString> &after)
{
    for (const QString &id : after) {
        if (!before.contains(id))
            return id;
    }
    return {};
}

QString catalogKey(const QString &id)
{
    return effectCatalogKey(id);
}

QStringList catalogIds(const QVariantList &catalog)
{
    QStringList ids;
    for (const QVariant &v : catalog)
        ids.append(v.toMap().value(QStringLiteral("id")).toString());
    return ids;
}

// Exact, then case-insensitive, then with '.'≡'_' and the builtin.effects. prefix dropped. On a
// miss, *nearest gets the closest ids for the error message.
QString resolveCatalogId(const QString &raw, const QStringList &ids, QStringList *nearest)
{
    if (ids.contains(raw))
        return raw;
    for (const QString &id : ids) {
        if (id.compare(raw, Qt::CaseInsensitive) == 0)
            return id;
    }
    const QString key = catalogKey(raw);
    if (!key.isEmpty()) {
        for (const QString &id : ids) {
            if (catalogKey(id) == key)
                return id;
        }
    }
    if (nearest)
        *nearest = nearestStrings(raw, ids, 3);
    return {};
}

QJsonObject unknownCatalogId(const char *what, const QString &raw, const QStringList &nearest, const char *listOp)
{
    QString detail = QStringLiteral("Unknown %1 id \"%2\"").arg(QString::fromUtf8(what), raw);
    if (!nearest.isEmpty())
        detail += QStringLiteral("; did you mean %1?").arg(nearest.join(QStringLiteral(", ")));
    detail += QStringLiteral(". Call %1({q:\"%2\"})").arg(QString::fromUtf8(listOp), raw);
    return err("not_found", detail);
}

bool catalogItemMatches(const QVariantMap &item, const QString &q)
{
    for (auto it = item.begin(); it != item.end(); ++it) {
        if (it.value().typeId() == QMetaType::QString && it.value().toString().contains(q, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

// Default: {cats:{cat:[{id,label}]}, n}. id → that item with params; cat → the category with
// params; q → substring hits, with params when there are five or fewer.
template <class Args>
QJsonObject catalogListing(const QVariantList &catalog, const Args &args, const char *key, const char *what,
                           const char *listOp)
{
    const QString id = args.id.value_or(QString()).trimmed();
    const QString cat = args.cat.value_or(QString()).trimmed();
    const QString q = args.q.value_or(QString()).trimmed();
    const int limit = args.limit.value_or(50);

    if (!id.isEmpty()) {
        QStringList nearest;
        const QString canonical = resolveCatalogId(id, catalogIds(catalog), &nearest);
        if (canonical.isEmpty())
            return unknownCatalogId(what, id, nearest, listOp);
        for (const QVariant &v : catalog) {
            const QVariantMap item = v.toMap();
            if (item.value(QStringLiteral("id")).toString() == canonical)
                return ok({{QString::fromUtf8(key), QJsonArray{compactCatalogItem(item)}}, {QStringLiteral("n"), 1}});
        }
    }

    if (!cat.isEmpty() || !q.isEmpty()) {
        QList<QVariantMap> hits;
        for (const QVariant &v : catalog) {
            const QVariantMap item = v.toMap();
            if (!cat.isEmpty() && item.value(QStringLiteral("category")).toString().compare(cat, Qt::CaseInsensitive) != 0)
                continue;
            if (!q.isEmpty() && !catalogItemMatches(item, q))
                continue;
            hits.append(item);
        }
        const bool withParams = !cat.isEmpty() || hits.size() <= 5;
        QJsonArray items;
        for (const QVariantMap &item : hits) {
            if (items.size() >= limit)
                break;
            QJsonObject row = compactCatalogItem(item);
            if (!withParams) {
                row.remove(QStringLiteral("params"));
                row.remove(QStringLiteral("presets"));
            }
            items.append(row);
        }
        return ok({{QString::fromUtf8(key), items}, {QStringLiteral("n"), hits.size()}});
    }

    QJsonObject cats;
    int n = 0;
    for (const QVariant &v : catalog) {
        const QVariantMap item = v.toMap();
        QString category = item.value(QStringLiteral("category")).toString();
        if (category.isEmpty())
            category = QStringLiteral("other");
        QJsonArray rows = cats.value(category).toArray();
        rows.append(QJsonObject{{QStringLiteral("id"), item.value(QStringLiteral("id")).toString()},
                                {QStringLiteral("label"), item.value(QStringLiteral("label")).toString()}});
        cats.insert(category, rows);
        ++n;
    }
    return ok({{QStringLiteral("cats"), cats}, {QStringLiteral("n"), n}});
}

template<typename Codec>
QJsonArray compactAvailableCodecs(const QList<Codec> &list)
{
    QJsonArray out;
    for (const Codec &codec : list) {
        if (!codec.available)
            continue;
        out.append(QJsonObject{{QStringLiteral("id"), codec.id}, {QStringLiteral("label"), codec.label}});
    }
    return out;
}

drift::ExportOptions mergedExportSettings(AppController *c)
{
    // Carrying a codec or a bitrate over is a convenience. Carrying a *mode* over is a trap:
    // one build asked for a video export, left audio_only out of the args, inherited the true
    // from an earlier audio-only mix check, and got an audio file back with no warning.
    // The bake mode is one too: a stale "all" must not come back.
    const drift::ExportOptions defaults = c->exportDefaultSettings();
    drift::ExportOptions merged = c->mcp()->lastExportSettings();
    merged.audioOnly = defaults.audioOnly;
    merged.gifExport = defaults.gifExport;
    merged.bakes = defaults.bakes;
    merged.useBakes = defaults.useBakes;
    return merged;
}

void applyScaleId(AppController *c, drift::ExportOptions &options, const QString &scaleId)
{
    if (scaleId.isEmpty())
        return;
    options.scaleId = scaleId;
    for (const drift::ExportScaleOption &opt : c->exportScaleOptions()) {
        if (opt.id == scaleId) {
            options.targetHeight = opt.targetHeight;
            return;
        }
    }
}

bool applyFps(AppController *c, drift::ExportOptions &options, const QJsonValue &value)
{
    if (value.isString()) {
        const QString id = value.toString().trimmed().toLower();
        if (id == QLatin1String("project") || id == QLatin1String("0")) {
            options.fpsNum = 0;
            options.fpsDen = 1;
            return true;
        }
        for (const drift::ExportFrameRateOption &opt : c->exportFrameRateOptions()) {
            if (opt.id.compare(id, Qt::CaseInsensitive) == 0) {
                options.fpsNum = opt.fpsNum;
                options.fpsDen = opt.fpsDen;
                return true;
            }
        }
        bool ok = false;
        const double n = id.toDouble(&ok);
        if (!ok)
            return false;
        return applyFps(c, options, QJsonValue(n));
    }
    if (!value.isDouble())
        return false;
    const double fps = value.toDouble();
    if (fps <= 0) {
        options.fpsNum = 0;
        options.fpsDen = 1;
        return true;
    }
    for (const drift::ExportFrameRateOption &opt : c->exportFrameRateOptions()) {
        const int num = opt.fpsNum;
        const int den = qMax(1, opt.fpsDen);
        if (num <= 0)
            continue;
        if (qAbs((double(num) / double(den)) - fps) < 0.01) {
            options.fpsNum = num;
            options.fpsDen = den;
            return true;
        }
    }
    options.fpsNum = qMax(1, qRound(fps));
    options.fpsDen = 1;
    return true;
}

// Both export_video and queue_chapter_exports take these; the range and container fields only
// exist on export_video.
template <class Args>
[[nodiscard]] Expected<> applyExportPatch(AppController *c, drift::ExportOptions &options, const Args &args)
{
    if (args.scale && !args.scale->trimmed().isEmpty())
        applyScaleId(c, options, args.scale->trimmed());

    if (args.height)
        options.targetHeight = qMax(0, *args.height);

    if (args.fps) {
        const QJsonValue fps = std::visit([](const auto &v) { return QJsonValue(v); }, *args.fps);
        if (!applyFps(c, options, fps))
            return std::unexpected(QStringLiteral("Unknown fps"));
    }

    if (args.video && !args.video->trimmed().isEmpty())
        options.videoCodecId = args.video->trimmed();
    if (args.audio && !args.audio->trimmed().isEmpty())
        options.audioCodecId = args.audio->trimmed();
    if (args.rate)
        options.rateControl = *args.rate == RateMode::crf ? QStringLiteral("crf") : QStringLiteral("bitrate");
    if (args.crf)
        options.crf = *args.crf;
    if (args.bitrate)
        options.videoBitrateKbps = *args.bitrate;
    if (args.preset && !args.preset->trimmed().isEmpty())
        options.videoPreset = args.preset->trimmed();
    if (args.audio_bitrate)
        options.audioBitrateKbps = *args.audio_bitrate;
    if (args.audio_only)
        options.audioOnly = *args.audio_only;

    bool workAreaRequested = false;
    std::optional<double> inSec;
    std::optional<double> outSec;
    if constexpr (requires { args.gif; }) {
        if (args.gif)
            options.gifExport = *args.gif;
        if (args.embed_chapters)
            options.embedChapters = *args.embed_chapters;
        workAreaRequested = args.work_area.has_value();
        if (args.work_area)
            options.exportWorkAreaOnly = *args.work_area;
        inSec = args.in;
        outSec = args.out;
    }

    if (options.gifExport) {
        options.audioOnly = false;
        if (options.fpsNum <= 0) {
            options.fpsNum = 15;
            options.fpsDen = 1;
        }
    }

    if (inSec || outSec) {
        if (outSec && *outSec <= inSec.value_or(0)) {
            return std::unexpected(QStringLiteral("out must be greater than in"));
        }
        options.startUs = drift::secondsToUs(inSec.value_or(0));
        if (outSec)
            options.endUs = drift::secondsToUs(*outSec);
        options.exportWorkAreaOnly = false;
    } else if (options.exportWorkAreaOnly) {
        if (!c->workAreaActive()) {
            if (workAreaRequested) {
                return std::unexpected(QStringLiteral("No In/Out work area is set"));
            }
            options.exportWorkAreaOnly = false;
            options.startUs = 0;
            options.endUs = 0;
        } else {
            options.startUs = drift::secondsToUs(c->workAreaInSeconds());
            options.endUs = drift::secondsToUs(c->workAreaOutSeconds());
        }
    } else {
        options.startUs = 0;
        options.endUs = 0;
    }
    return {};
}

QJsonObject compactExportSettings(AppController *c, const drift::ExportOptions &options)
{
    const int num = options.fpsNum;
    const int den = qMax(1, options.fpsDen);
    const bool gif = options.gifExport;
    const bool audioOnly = options.audioOnly;
    const QString &video = options.videoCodecId;
    const QString &audio = options.audioCodecId;
    const QString container = gif ? QStringLiteral("gif")
                                  : audioOnly ? c->exportPreferredAudioOnlyContainer(audio)
                                              : c->exportPreferredContainer(video, audio);
    QJsonObject o{
        {QStringLiteral("scale"), options.scaleId},
        {QStringLiteral("height"), options.targetHeight},
        {QStringLiteral("fps"), num <= 0 ? 0.0 : (double(num) / double(den))},
        {QStringLiteral("video"), video},
        {QStringLiteral("audio"), audio},
        {QStringLiteral("rate"), options.rateControl},
        {QStringLiteral("crf"), options.crf},
        {QStringLiteral("bitrate"), options.videoBitrateKbps},
        {QStringLiteral("preset"), options.videoPreset},
        {QStringLiteral("audio_bitrate"), options.audioBitrateKbps},
        {QStringLiteral("audio_only"), audioOnly},
        {QStringLiteral("gif"), gif},
        {QStringLiteral("work_area"), options.exportWorkAreaOnly},
        {QStringLiteral("embed_chapters"), options.embedChapters},
        {QStringLiteral("container"), container},
        {QStringLiteral("suffix"), c->exportDefaultSuffix(container, audioOnly && !gif)},
    };
    // A range is written with both ends; an unset range has both at 0.
    if (options.endUs != 0) {
        o.insert(QStringLiteral("in"), drift::usToSeconds(options.startUs));
        o.insert(QStringLiteral("out"), drift::usToSeconds(options.endUs));
    }
    return o;
}

QString localExportPath(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.startsWith(QLatin1String("file:")))
        return QUrl(trimmed).toLocalFile();
    return trimmed;
}

ChapterQueueHook &chapterQueueHook()
{
    static ChapterQueueHook hook;
    return hook;
}

} // namespace

void setChapterQueueHook(ChapterQueueHook hook)
{
    chapterQueueHook() = std::move(hook);
}

McpDispatcher::McpDispatcher(AppController *controller)
    : m_controller(controller)
{
}

McpDispatcher::ClipRef McpDispatcher::resolveClip(const ClipRefArgs &args) const
{
    ClipRef ref;
    const QString id = args.clip.value_or(QString()).trimmed();
    if (!id.isEmpty()) {
        const QPair<int, int> loc = m_controller->mcp()->locateClip(id);
        ref.track = loc.first;
        ref.clip = loc.second;
        ref.id = id;
        return ref;
    }
    ref.track = args.track.value_or(-1);
    ref.clip = args.index.value_or(-1);
    if (ref.valid()) {
        ref.id = m_controller->mcp()->clipId(ref.track, ref.clip);
        if (ref.id.isEmpty())
            return {};
    }
    return ref;
}

int McpDispatcher::resolveAsset(const QJsonValue &value) const
{
    AssetLibrary *lib = m_controller->assetLibrary();
    if (!lib)
        return -1;
    if (value.isDouble()) {
        const int index = value.toInt(-1);
        return lib->assetAt(index).id.isEmpty() ? -1 : index;
    }
    const QString key = value.toString().trimmed();
    if (key.isEmpty())
        return -1;
    bool asInt = false;
    const int numeric = key.toInt(&asInt);
    if (asInt && !key.contains(QLatin1Char('-'))) {
        if (!lib->assetAt(numeric).id.isEmpty())
            return numeric;
    }
    const int byId = lib->indexOfId(key);
    if (byId >= 0)
        return byId;
    for (int i = 0; i < lib->count(); ++i) {
        if (lib->assetAt(i).name.compare(key, Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}

bool McpDispatcher::resolveFolder(const QJsonValue &value, QString *id) const
{
    const QString key = value.toString().trimmed();
    if (key.isEmpty()) {
        *id = QString();
        return true;
    }
    const BinFolderListModel *folders = m_controller->bin()->folderModel();
    if (folders->indexOfId(key) >= 0) {
        *id = key;
        return true;
    }
    QString match;
    for (int i = 0; i < folders->count(); ++i) {
        if (folders->folderAt(i).name.compare(key, Qt::CaseInsensitive) != 0)
            continue;
        if (!match.isEmpty())
            return false;
        match = folders->idAt(i);
    }
    if (match.isEmpty())
        return false;
    *id = match;
    return true;
}

QJsonObject McpDispatcher::clipFeedback(const ClipRef &ref, const QJsonObject &extra) const
{
    if (!ref.valid())
        return extra;
    const QVariantMap clip = m_controller->mcp()->compactClip(ref.track, ref.clip);
    QJsonObject out = extra;
    out.insert(QStringLiteral("id"), clip.value(QStringLiteral("id")).toString());
    out.insert(QStringLiteral("track"), ref.track);
    out.insert(QStringLiteral("index"), ref.clip);
    auto copyNum = [&](const char *src, const char *dst) {
        if (clip.contains(QLatin1String(src)))
            out.insert(QString::fromUtf8(dst), clip.value(QLatin1String(src)).toDouble());
    };
    copyNum("start", "start");
    copyNum("duration", "dur");
    copyNum("inPoint", "in");
    copyNum("outPoint", "out");
    copyNum("positionX", "positionX");
    copyNum("positionY", "positionY");
    copyNum("scaleX", "scaleX");
    copyNum("scaleY", "scaleY");
    copyNum("frameW", "frameW");
    copyNum("frameH", "frameH");
    if (clip.contains(QStringLiteral("box")))
        out.insert(QStringLiteral("box"), QJsonObject::fromVariantMap(clip.value(QStringLiteral("box")).toMap()));
    if (clip.value(QStringLiteral("layer3d")).toBool())
        out.insert(QStringLiteral("layer3d"), true);
    if (clip.value(QStringLiteral("depthOcclude")).toBool())
        out.insert(QStringLiteral("depth_occlude"), true);
    if (clip.value(QStringLiteral("ignoreCamera")).toBool())
        out.insert(QStringLiteral("ignore_camera"), true);
    if (clip.contains(QStringLiteral("sceneLighting")))
        out.insert(QStringLiteral("scene_lighting"), clip.value(QStringLiteral("sceneLighting")).toString());
    if (clip.contains(QStringLiteral("castShadow")))
        out.insert(QStringLiteral("cast_shadow"), clip.value(QStringLiteral("castShadow")).toBool());
    if (clip.contains(QStringLiteral("sceneToneMap")))
        out.insert(QStringLiteral("scene_tone_map"), clip.value(QStringLiteral("sceneToneMap")).toString());
    copyNum("sceneExposure", "scene_exposure");
    copyNum("rotationX", "rotationX");
    copyNum("rotationY", "rotationY");
    copyNum("z", "z");
    copyNum("perspective", "perspective");
    copyNum("anchorX", "anchorX");
    copyNum("anchorY", "anchorY");
    copyNum("anchorZ", "anchorZ");
    return out;
}

void McpDispatcher::moveClipToRequested(const ClipRef &ref, double at)
{
    if (!ref.valid() || !m_controller->allowClipOverlap())
        return;
    const QVariantMap clip = m_controller->mcp()->compactClip(ref.track, ref.clip);
    if (qAbs(clip.value(QStringLiteral("start")).toDouble() - at) <= 0.001)
        return;
    m_controller->selectClip(ref.track, ref.clip);
    m_controller->moveClip(ref.track, ref.clip, at);
}

QJsonObject McpDispatcher::inspect(const QJsonObject &args)
{
    return runRegisteredOp(*homepageOp(QStringLiteral("inspect")), this, args);
}

QJsonObject McpDispatcher::apply(const QJsonObject &args)
{
    return runRegisteredOp(*homepageOp(QStringLiteral("apply")), this, args);
}

QJsonObject McpDispatcher::capture(const QJsonObject &args)
{
    return runRegisteredOp(*homepageOp(QStringLiteral("capture")), this, args);
}

QJsonObject McpDispatcher::frames(const QJsonObject &args)
{
    return runRegisteredOp(*homepageOp(QStringLiteral("frames")), this, args);
}

QJsonObject McpDispatcher::activity(const QJsonObject &args)
{
    return runRegisteredOp(*homepageOp(QStringLiteral("activity")), this, args);
}

QJsonObject McpDispatcher::opInspect(const InspectArgs &args)
{
    McpController::InspectOptions options;
    options.clips = args.clips.value_or(false);
    options.detail = args.detail.value_or(false);
    options.cues = args.cues.value_or(false);
    options.verbose = args.verbose.value_or(false);
    options.since = args.since.value_or(-1);
    options.track = args.track.value_or(-1);
    options.clip = args.clip.value_or(QString());
    for (const int t : args.tracks.value_or(std::vector<int>()))
        options.tracks.append(t);
    for (const QString &f : args.fields.value_or(std::vector<QString>()))
        options.fields.append(f);
    options.dirtyDetail = args.dirty_detail.value_or(false);
    return m_controller->mcp()->inspect(options);
}

bool McpDispatcher::isUndoable(const QString &tool) const
{
    if (isReadOnlyOp(tool))
        return false;
    return !undoExemptOps().contains(tool);
}

namespace {

// Ops whose image:true reply is raw image content, which a batch has no slot for.
const QSet<QString> kRawResultOps = {QStringLiteral("get_waveform"), QStringLiteral("market_preview"),
                                     QStringLiteral("audio_sheet")};

} // namespace

namespace {

struct ClipGeometry
{
    QString trackId; // compared by id: a track added or removed above shifts indexes, not clips
    int track = -1;
    drift::TimeUs start = 0;
    drift::TimeUs duration = 0;
    drift::TimeUs in = 0;
    drift::TimeUs out = 0;
    bool sameAs(const ClipGeometry &o) const
    {
        return trackId == o.trackId && start == o.start && duration == o.duration && in == o.in && out == o.out;
    }
};

// Where each clip of the open timeline sits, by id. Effects pinned to a clip are left out: they
// follow it. A free clip on a nested lane (an unpinned mask) counts.
QHash<QString, ClipGeometry> clipGeometry(const drift::Project &project)
{
    QHash<QString, ClipGeometry> out;
    const QList<drift::Track> &tracks = project.tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        for (const drift::Clip &clip : tracks.at(t).clips) {
            if (tracks.at(t).isAdjustmentLane() && !clip.linkedClipId.isEmpty())
                continue;
            out.insert(clip.id, {tracks.at(t).id, t, clip.timelineStart, clip.timelineDuration, clip.srcIn, clip.srcOut});
        }
    }
    return out;
}

// Which timeline is open: the document (a load, a new or closed project replaces it, and every
// clip with it; Save As doesn't) and the sequence within it. Clips are only compared within one.
QString timelineKey(const AppController &app)
{
    return QString::number(app.documentGeneration()) + QLatin1Char('/') + app.project()->activeSequenceId();
}

// Adds to `reply` the clips that are new in `after` or sit elsewhere than in `before`
// (geometry, by track and time) and those that are gone (removed_clips). At most kMaxGeometryRows rows;
// past that, geometry_total says how many there were.
void addGeometry(QJsonObject &reply, const QHash<QString, ClipGeometry> &before,
                 const QHash<QString, ClipGeometry> &after)
{
    constexpr int kMaxGeometryRows = 100;
    QList<QPair<QString, ClipGeometry>> changed;
    for (auto it = after.constBegin(); it != after.constEnd(); ++it) {
        const auto was = before.constFind(it.key());
        if (was == before.constEnd() || !was->sameAs(it.value()))
            changed.append({it.key(), it.value()});
    }
    QStringList removed;
    for (auto it = before.constBegin(); it != before.constEnd(); ++it)
        if (!after.contains(it.key()))
            removed.append(it.key());
    if (!changed.isEmpty()) {
        std::sort(changed.begin(), changed.end(), [](const auto &a, const auto &b) {
            return a.second.track != b.second.track ? a.second.track < b.second.track
                   : a.second.start != b.second.start ? a.second.start < b.second.start
                                                      : a.first < b.first;
        });
        QJsonArray rows;
        for (const auto &[id, g] : changed) {
            if (rows.size() == kMaxGeometryRows)
                break;
            rows.append(QJsonObject{{QStringLiteral("id"), id},
                                    {QStringLiteral("track"), g.track},
                                    {QStringLiteral("start"), drift::usToSeconds(g.start)},
                                    {QStringLiteral("dur"), drift::usToSeconds(g.duration)},
                                    {QStringLiteral("in"), drift::usToSeconds(g.in)},
                                    {QStringLiteral("out"), drift::usToSeconds(g.out)}});
        }
        reply.insert(QStringLiteral("geometry"), rows);
        if (changed.size() > kMaxGeometryRows) {
            reply.insert(QStringLiteral("geometry_total"), int(changed.size()));
            reply.insert(QStringLiteral("geometry_truncated"), true);
        }
    }
    // Not "removed": several ops already reply with one of their own (a track, an effect index).
    if (!removed.isEmpty()) {
        removed.sort();
        reply.insert(QStringLiteral("removed_clips"), QJsonArray::fromStringList(removed.mid(0, kMaxGeometryRows)));
        if (removed.size() > kMaxGeometryRows)
            reply.insert(QStringLiteral("removed_clips_total"), int(removed.size()));
    }
}


} // namespace

// Whether an op may run in an atomic batch: only ops whose effects stay inside the project, so
// putting the project back undoes them. An allow-list by toolbox, less the ops in those toolboxes
// that write files or settings, use a clipboard, start background work that lands later, or keep
// state the project doesn't (history, playback, stored analyses, sessions).
static bool allowedInAtomic(const QString &tool)
{
    if (isReadOnlyOp(tool))
        return true;
    static const QSet<QString> kProjectToolboxes{
        QStringLiteral("timeline"), QStringLiteral("canvas"),   QStringLiteral("effects"),
        QStringLiteral("keyframes"), QStringLiteral("motion"),  QStringLiteral("text"),
        QStringLiteral("shapes"),   QStringLiteral("speed"),    QStringLiteral("subtitles"),
        QStringLiteral("audio"),    QStringLiteral("procedural"), QStringLiteral("generators"), QStringLiteral("transcript"),
        QStringLiteral("media"),    QStringLiteral("project"),  QStringLiteral("scene"),
        QStringLiteral("playback")};
    static const QSet<QString> kOutside{
        // clipboards
        QStringLiteral("copy_selection"), QStringLiteral("cut_selection"), QStringLiteral("copy_clip_effects"),
        // files and on-disk stores
        QStringLiteral("freeze_frame"), QStringLiteral("export_subtitle_file"), QStringLiteral("export_asset_image"),
        QStringLiteral("export_with_preset"), QStringLiteral("save_text_preset"), QStringLiteral("save_effect_preset"),
        QStringLiteral("import_text_animation"),
        // background work that lands later, and probes
        QStringLiteral("generate_subtitles"), QStringLiteral("set_clip_reverse"), QStringLiteral("stabilize_clip"),
        QStringLiteral("auto_reframe"), QStringLiteral("detect_scenes"), QStringLiteral("replace_asset"),
        QStringLiteral("refresh_asset"), QStringLiteral("package_project"), QStringLiteral("set_asset_rotation"),
        QStringLiteral("set_pdf_options"),
        // stored analyses and settings outside the project
        QStringLiteral("clear_beat_analysis"), QStringLiteral("set_scene_threshold"), QStringLiteral("clear_scenes"),
        // other documents, and the playhead
        QStringLiteral("load_project"), QStringLiteral("new_project"), QStringLiteral("close_project"),
        QStringLiteral("restore_project_backup"),
        QStringLiteral("go_to_bookmark")};
    if (undoExemptOps().contains(tool) || kOutside.contains(tool) || tool.startsWith(QLatin1String("cancel_")))
        return false;
    return kProjectToolboxes.contains(toolboxForOp(tool));
}

// Ops a batch can't hold at all: image replies, and waiting (a batch holds undo suspended).
static QJsonObject batchRefusal(const QString &tool, const QJsonObject &args)
{
    if (kRawResultOps.contains(tool)
        && (tool == QLatin1String("audio_sheet")
                ? args.value(QStringLiteral("return")).toString() != QLatin1String("path")
                : args.value(QStringLiteral("image")).toBool(tool == QLatin1String("market_preview"))))
        return err("bad_args", QStringLiteral("%1 returns an image and cannot be batched — call it directly").arg(tool));
    if (tool == QLatin1String("wait_idle") && isKnownOp(tool))
        return err("bad_args", QStringLiteral("wait_idle cannot run inside apply — call it directly"));
    return {};
}

QJsonObject McpDispatcher::opApply(const ApplyArgs &args)
{
    // A history-limit trim still queued from the last edit runs before any op reads or moves
    // through history (undo, redo, list_history, undo_to).
    m_controller->flushUndoHistoryTrim();
    const std::vector<ApplyOpArgs> &ops = args.ops;
    const auto toolOf = [&](size_t i) { return ops[i].tool; };
    const auto argsOf = [&](size_t i) { return QJsonObject::fromVariantMap(ops[i].args.value_or(QVariantMap())); };

    // atomic: all or nothing. Refused up front, with nothing run, when an op's effects reach
    // outside the project, since putting the project back wouldn't undo that part.
    const bool atomic = args.atomic.value_or(false);
    const auto atomicRefusal = [](const QString &tool) {
        return err("bad_args", QStringLiteral("atomic: %1 has effects outside the project and can't be rolled "
                                              "back; run it in a batch of its own")
                                   .arg(tool));
    };

    if (atomic && m_controller->mcp()->editOpen())
        return err("conflict", QStringLiteral("atomic: another batch, edit, drag or multicam session is still open, "
                                              "and rolling back would undo it too; try again once it ends"));

    // dry_run: check every op, run none (jmn8718/Drift#56).
    if (args.dry_run.value_or(false)) {
        QJsonArray problems;
        for (size_t i = 0; i < ops.size(); ++i) {
            const QString tool = toolOf(i);
            const QJsonObject opArgs = argsOf(i);
            QJsonObject one = batchRefusal(tool, opArgs);
            if (one.isEmpty() && atomic && isKnownOp(tool) && !allowedInAtomic(tool))
                one = atomicRefusal(tool);
            if (one.isEmpty())
                one = dryRunOp(tool, opArgs);
            if (!one.value(QStringLiteral("ok")).toBool()) {
                one.remove(QStringLiteral("ok"));
                one.insert(QStringLiteral("i"), int(i));
                one.insert(QStringLiteral("tool"), tool);
                problems.append(one);
            }
        }
        QJsonObject reply{{QStringLiteral("dry_run"), true}, {QStringLiteral("n"), int(ops.size())}};
        if (problems.isEmpty())
            return ok(reply);
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"), QStringLiteral("dry_run_failed"));
        reply.insert(QStringLiteral("problems"), problems);
        return reply;
    }

    if (atomic) {
        for (const ApplyOpArgs &op : ops) {
            const QString &tool = op.tool;
            if (isKnownOp(tool) && !allowedInAtomic(tool))
                return atomicRefusal(tool);
        }
    }

    auto batchLabel = [&](int count) {
        QStringList names;
        for (size_t i = 0; i < ops.size() && names.size() < 3; ++i)
            names.append(toolOf(i));
        QString label = QStringLiteral("MCP: ") + names.join(QStringLiteral(", "));
        if (count > 3)
            label += QStringLiteral(" + %1 more").arg(count - 3);
        return label;
    };

    // history:false — no undo step of its own: the batch is folded into the newest one.
    const bool ownStep = args.history.value_or(true);
    const auto endBatch = [&](const QString &label, bool changed) {
        // A batch whose ops changed nothing adds no step (jmn8718/Drift#46) and, without its own
        // step, must not touch history (the fold would drop redo) or mark a clean project
        // unsaved. Asked before endBatch, whose finishEdit moves the edit revision either way.
        if (changed)
            changed = m_controller->mcp()->batchChangedProject();
        m_controller->mcp()->endBatch(label, ownStep && changed);
        if (!ownStep && changed) {
            m_controller->foldEditIntoHistory();
            // Nothing was pushed, and pushing is what marks an edit unsaved, so say it here: a save
            // in flight, autosave and the close prompt all go by it.
            m_controller->projectFile()->setDirty(true);
        }
    };

    // The batch says once where the clips ended up; its ops don't (see applyOne). When an op opens
    // another timeline (a composite's), the comparison starts again from there, so the edits made
    // in the timeline the batch ends in are still reported.
    // Its ops run with reportGeometry off; a request another transport delivers meanwhile is a
    // call of its own and reports its own.
    QHash<QString, ClipGeometry> geometryBefore = clipGeometry(*m_controller->project());
    QString timelineBefore = timelineKey(*m_controller);
    const auto followTimeline = [&] {
        const QString now = timelineKey(*m_controller);
        if (now == timelineBefore)
            return;
        geometryBefore = clipGeometry(*m_controller->project());
        timelineBefore = now;
    };
    const auto withGeometry = [&](QJsonObject reply) {
        addGeometry(reply, geometryBefore, clipGeometry(*m_controller->project()));
        return reply;
    };

    m_controller->mcp()->beginBatch();
    if (atomic)
        m_controller->mcp()->setRollbackPoint();
    bool hadUndoable = false;
    QJsonArray results;
    int i = 0;
    for (; i < int(ops.size()); ++i) {
        const QString tool = toolOf(i);
        const QJsonObject opArgs = argsOf(i);
        const QJsonObject refused = batchRefusal(tool, opArgs);
        const QJsonObject one = refused.isEmpty() ? applyOne(tool, opArgs, /*reportGeometry=*/false) : refused;
        followTimeline();
        if (!one.value(QStringLiteral("ok")).toBool()) {
            QJsonObject failed{{QStringLiteral("ok"), false},
                               {QStringLiteral("error"), QStringLiteral("apply_failed")},
                               {QStringLiteral("stopped"), i},
                               {QStringLiteral("tool"), tool},
                               {QStringLiteral("failed"), one},
                               {QStringLiteral("done"), results}};
            if (atomic) {
                // Back as it was: no undo step, the selection and unsaved flag restored too.
                m_controller->mcp()->rollbackBatch();
                m_controller->mcp()->endBatch(batchLabel(i), false);
                failed.insert(QStringLiteral("rolled_back"), true);
                return failed;
            }
            endBatch(batchLabel(i), hadUndoable && i > 0);
            // The ops before the failed one stay applied: say where they left the clips.
            return withGeometry(failed);
        }
        results.append(QJsonObject{{QStringLiteral("tool"), tool}, {QStringLiteral("result"), one}});
        // A re-read lands its "Media refreshed" edit inside this batch, where undo is suspended.
        const bool refreshed = tool == QLatin1String("import_media") && one.contains(QStringLiteral("reprobed"));
        if (isUndoable(tool) || refreshed)
            hadUndoable = true;
    }
    endBatch(batchLabel(int(ops.size())), hadUndoable);
    return withGeometry(ok({{QStringLiteral("n"), int(ops.size())}, {QStringLiteral("done"), results}}));
}

QJsonObject McpDispatcher::checkOp(const QString &tool, const QJsonObject &args) const
{
    if (!isKnownOp(tool))
        return unknownOpError(tool);
    if (const QJsonObject parsed = runRegisteredOp(*registeredOp(tool), nullptr, args); !parsed.value(QStringLiteral("ok")).toBool())
        return parsed;
    // Ops whose index is an effect's stack position address the clip by id only: with the id
    // blank, resolveClip would fall back to track+index and read the effect index as the clip's.
    static const QSet<QString> kEffectIndexOps{
        QStringLiteral("remove_effect"),           QStringLiteral("set_effect_param"),
        QStringLiteral("remove_audio_effect"),     QStringLiteral("set_audio_effect_param"),
        QStringLiteral("set_effect_enabled"),      QStringLiteral("set_effect_color_param"),
        QStringLiteral("set_audio_effect_enabled"), QStringLiteral("set_effect_string_param")};
    if (kEffectIndexOps.contains(tool) && args.value(QStringLiteral("clip")).toString().trimmed().isEmpty())
        return err("bad_args", QStringLiteral("clip required: a clip id from inspect({clips:true}); on %1, index is "
                                              "the effect's stack position, not the clip's").arg(tool));
    return {};
}

// dry_run: what checkOp checks, plus the clips, assets and tracks the args name, by key: clip /
// clips / before / after (clip ids, or track+index), asset, track, sequence. Nothing runs. An id an earlier
// op of the batch would create can't be known yet, so it reads as not_found.
QJsonObject McpDispatcher::dryRunOp(const QString &tool, const QJsonObject &args) const
{
    if (const QJsonObject invalid = checkOp(tool, args); !invalid.isEmpty())
        return invalid;
    const QJsonObject &checked = args;
    const drift::Project &project = *m_controller->project();
    const QJsonObject props = opInputSchema(tool).value(QStringLiteral("properties")).toObject();
    const auto takes = [&](const QString &key) { return props.contains(key) && checked.contains(key); };
    const auto intOf = [&](const QString &key, int *out) {
        *out = checked.value(key).toInt();
        return takes(key) && checked.value(key).isDouble();
    };
    // Trimmed, as resolveClip and argString read them.
    const auto clipExists = [&](const QString &id) { return m_controller->mcp()->locateClip(id.trimmed()).first >= 0; };
    const auto missingClip = [&](const QString &id) {
        return err("not_found", QStringLiteral("No clip %1 (unless an earlier op in this batch creates it)").arg(id));
    };
    for (const QString &key : {QStringLiteral("clip"), QStringLiteral("before"), QStringLiteral("after")}) {
        const QJsonValue v = checked.value(key);
        if (takes(key) && v.isString() && !v.toString().trimmed().isEmpty() && !clipExists(v.toString()))
            return missingClip(v.toString());
    }
    if (takes(QStringLiteral("clips")))
        for (const QJsonValue &v : checked.value(QStringLiteral("clips")).toArray())
            if (v.isString() && !clipExists(v.toString()))
                return missingClip(v.toString());
    const bool clipRef = props.contains(QStringLiteral("clip")) && props.contains(QStringLiteral("track"))
                         && props.contains(QStringLiteral("index"));
    const bool byId = takes(QStringLiteral("clip")) && !checked.value(QStringLiteral("clip")).toString().trimmed().isEmpty();
    const int trackCount = int(project.tracks().size());
    // `track` names an existing track, except where the op ignores it (a clip given by id) or
    // takes it as a place to insert a new one (new_track). A negative one means "pick" in the ops
    // that take it, so only one past the end is flagged.
    const bool newTrack = takes(QStringLiteral("new_track")) && checked.value(QStringLiteral("new_track")).toBool();
    for (const QString &key : {QStringLiteral("track"), QStringLiteral("to_track")}) {
        int t = 0;
        // With new_track the index is an insert position, so one past the last track is in range.
        if (!intOf(key, &t) || newTrack || (key == QLatin1String("track") && clipRef && byId))
            continue;
        // A destination (to_track) is never "pick": move_to_track refuses a negative one. Nor is a
        // track an op requires (remove_track, set_track…): only the placing ops, where it is
        // optional, take -1 as "pick".
        const bool required = opInputSchema(tool).value(QStringLiteral("required")).toArray().contains(key);
        if (t >= trackCount || (t < 0 && (key == QLatin1String("to_track") || required)))
            return err("not_found", QStringLiteral("No track %1; the timeline has %2 (unless an earlier op in this "
                                                   "batch adds it)").arg(t).arg(trackCount));
    }
    // A clip given by track+index. (A clip left out isn't flagged: some ops take none, and then act
    // on the whole timeline.)
    int t = 0;
    int index = 0;
    if (clipRef && !byId && intOf(QStringLiteral("track"), &t) && intOf(QStringLiteral("index"), &index)
        && (t < 0 || t >= trackCount || index < 0 || index >= project.tracks().at(t).clips.size()))
        return err("not_found", QStringLiteral("No clip %1 on track %2").arg(index).arg(t));
    if (takes(QStringLiteral("asset")) && resolveAsset(checked.value(QStringLiteral("asset"))) < 0)
        return err("not_found", QStringLiteral("No asset %1").arg(checked.value(QStringLiteral("asset")).toVariant().toString()));
    // A sequence id, trimmed as the ops read it. Empty is the main timeline, which exists, except
    // that close_timeline refuses it and open_composite reads it as unknown; main:true names none.
    if (takes(QStringLiteral("sequence")) && checked.value(QStringLiteral("sequence")).isString()
        && !(tool == QLatin1String("open_composite") && checked.value(QStringLiteral("main")).toBool())) {
        const QString sequenceId = checked.value(QStringLiteral("sequence")).toString().trimmed();
        if (sequenceId.isEmpty() && tool == QLatin1String("close_timeline"))
            return err("bad_args", QStringLiteral("sequence required; the main timeline has no tab to close"));
        if ((sequenceId.isEmpty() && tool == QLatin1String("open_composite")) || (!sequenceId.isEmpty() && !project.hasSequence(sequenceId)))
            return err("not_found", QStringLiteral("No sequence %1 (unless an earlier op in this batch creates it)")
                                        .arg(sequenceId));
    }
    return ok({});
}

QJsonObject McpDispatcher::applyOne(const QString &tool, const QJsonObject &args, bool reportGeometryArg)
{
    m_controller->flushUndoHistoryTrim(); // see apply()
    if (const QJsonObject invalid = checkOp(tool, args); !invalid.isEmpty())
        return invalid;
    // Every op that can change the timeline says where the clips it moved, trimmed or created
    // ended up (ripple followers, split pieces and linked partners included), so the agent needs
    // no inspect after it (jmn8718/Drift#20). Not when the op opened another timeline (another
    // project, or a composite's sequence): the two aren't comparable.
    const bool reportGeometry = reportGeometryArg && !isReadOnlyOp(tool);
    QHash<QString, ClipGeometry> before;
    QString timeline;
    if (reportGeometry) {
        before = clipGeometry(*m_controller->project());
        timeline = timelineKey(*m_controller);
    }
    // A request another transport delivers while this op waits in an event loop (a load, a
    // waveform) is a top-level call of its own and reports its own changes; this op's reply then
    // also counts them, having been open while they happened.
    QJsonObject result = applyOneUnchecked(tool, args);
    if (reportGeometry && timelineKey(*m_controller) == timeline)
        addGeometry(result, before, clipGeometry(*m_controller->project()));
    return result;
}

namespace {

// The bin's health replies in their MCP shapes. drift::json::toObject writes every property, so the keys a
// reply leaves out when they hold nothing (as the hand-built replies did) are removed here.
QJsonObject healthProblemJson(const drift::HealthProblem &problem)
{
    QJsonObject out = drift::json::toObject(problem);
    if (problem.track < 0)
        out.remove(QStringLiteral("track"));
    if (problem.clips < 0)
        out.remove(QStringLiteral("clips"));
    if (problem.sequence.isEmpty())
        out.remove(QStringLiteral("sequence"));
    if (problem.clip.isEmpty())
        out.remove(QStringLiteral("clip"));
    if (problem.asset.isEmpty())
        out.remove(QStringLiteral("asset"));
    if (problem.transition.isEmpty())
        out.remove(QStringLiteral("transition"));
    return out;
}

QJsonObject healthReportJson(const drift::HealthReport &report)
{
    QJsonObject out = drift::json::toObject(report);
    QJsonArray problems;
    for (const drift::HealthProblem &problem : report.problems)
        problems.append(healthProblemJson(problem));
    out.insert(QStringLiteral("problems"), problems);
    if (report.open_sequence.isEmpty())
        out.remove(QStringLiteral("open_sequence"));
    out.remove(QStringLiteral("counts"));
    if (!report.counts.isEmpty()) {
        QJsonObject counts;
        for (const drift::HealthCount &count : report.counts)
            counts.insert(count.kind, count.count);
        out.insert(QStringLiteral("counts"), counts);
    }
    if (!report.truncated)
        out.remove(QStringLiteral("truncated"));
    return out;
}

// An error reply carries ok, error and detail only.
QJsonObject errorReplyJson(bool ok, const QString &error, const QString &detail)
{
    QJsonObject out{{QStringLiteral("ok"), ok}, {QStringLiteral("error"), error}};
    if (!detail.isEmpty())
        out.insert(QStringLiteral("detail"), detail);
    return out;
}

QJsonObject removeReportJson(const drift::RemoveReport &report)
{
    if (!report.ok)
        return errorReplyJson(false, report.error, report.detail);
    QJsonObject out = drift::json::toObject(report);
    out.remove(QStringLiteral("error"));
    out.remove(QStringLiteral("detail"));
    return out;
}

QJsonObject relinkReportJson(const drift::RelinkReport &report)
{
    if (!report.ok)
        return errorReplyJson(false, report.error, report.detail);
    QJsonObject out = drift::json::toObject(report);
    out.remove(QStringLiteral("error"));
    out.remove(QStringLiteral("detail"));
    QJsonArray stillMissing;
    for (const drift::RelinkRow &row : report.still_missing) {
        QJsonObject item = drift::json::toObject(row);
        if (row.tried.isEmpty())
            item.remove(QStringLiteral("tried"));
        if (row.asset.isEmpty())
            item.remove(QStringLiteral("asset"));
        item.remove(QStringLiteral("candidates"));
        if (!row.candidates.isEmpty())
            item.insert(QStringLiteral("candidates"), QJsonArray::fromStringList(row.candidates));
        stillMissing.append(item);
    }
    out.insert(QStringLiteral("still_missing"), stillMissing);
    if (report.matched < 0)
        out.remove(QStringLiteral("matched"));
    if (!report.dry_run)
        out.remove(QStringLiteral("dry_run"));
    if (!report.truncated)
        out.remove(QStringLiteral("truncated"));
    return out;
}

} // namespace

QJsonObject McpDispatcher::applyOneUnchecked(const QString &tool, const QJsonObject &args)
{
    if (const RegisteredOp *op = registeredOp(tool))
        return runRegisteredOp(*op, this, args);
    return unknownOpError(tool);
}

QJsonObject McpDispatcher::opCapture(const CaptureArgs &args)
{
    const double at = args.at.value_or(-1.0);
    const bool full = args.full.value_or(false);
    const bool editor3d = args.view.value_or(CaptureView::program) == CaptureView::editor3d;
    const bool overwrite = args.overwrite.value_or(false);
    QString path = args.path.value_or(QString()).trimmed();
    if (!path.isEmpty()) {
        if (path.startsWith(QLatin1String("file://")))
            path = QUrl(path).toLocalFile();
        const QFileInfo info(path);
        if (info.fileName().isEmpty())
            return err("bad_args", QStringLiteral("path must name a file"));
        if (!info.isAbsolute())
            return err("bad_args", QStringLiteral("path must be absolute"));
        if (!info.dir().exists())
            return err("bad_args", QStringLiteral("path's folder does not exist: %1").arg(info.dir().path()));
        if (!path.endsWith(QLatin1String(".png"), Qt::CaseInsensitive))
            path += QStringLiteral(".png");
        // Never write through a symlink, and never replace a file unless asked to.
        const QFileInfo target(path);
        if (target.isSymLink())
            return err("bad_args", QStringLiteral("path is a symlink: %1").arg(path));
        if (target.exists() && !overwrite)
            return err("exists", QStringLiteral("%1 already exists; pass overwrite:true to replace it").arg(path));
    }
    return m_controller->mcp()->captureFrame(at, full, editor3d, path, !path.isEmpty() && overwrite);
}

QJsonObject McpDispatcher::opFrames(const FramesArgs &args)
{
    McpController::FrameSheetRequest req;
    req.start = args.start.value_or(-1.0);
    req.end = args.end.value_or(-1.0);
    for (const double t : args.at.value_or(std::vector<double>()))
        req.at.append(t);
    if (args.sample) {
        switch (*args.sample) {
        case FrameSample::changes:
            req.sample = QStringLiteral("changes");
            break;
        case FrameSample::uniform:
            req.sample = QStringLiteral("uniform");
            break;
        case FrameSample::scenes:
            req.sample = QStringLiteral("scenes");
            break;
        }
    }
    req.n = args.n.value_or(12);
    req.cols = args.cols.value_or(0);
    req.tileWidth = args.tile.value_or(0);
    req.minChange = args.min_change.value_or(12);
    req.label = args.label.value_or(true);
    req.toPath = args.return_.value_or(FrameReturn::inline_) == FrameReturn::path;
    if (args.clip || args.track || args.index) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return clipRefError(clipRef(args));
        req.track = ref.track;
        req.clip = ref.clip;
    }
    return m_controller->mcp()->frameSheet(req);
}

QJsonObject McpDispatcher::opActivity(const ActivityArgs &args)
{
    McpController::ActivityRequest req;
    req.start = args.start.value_or(-1.0);
    req.end = args.end.value_or(-1.0);
    req.samples = args.samples.value_or(200);
    req.peaks = args.peaks.value_or(8);
    req.audio = args.audio.value_or(true);
    if (args.clip || args.track || args.index) {
        const ClipRef ref = resolveClip(clipRef(args));
        if (!ref.valid())
            return clipRefError(clipRef(args));
        req.track = ref.track;
        req.clip = ref.clip;
    }
    return m_controller->mcp()->activity(req);
}

QJsonObject McpDispatcher::waitImport(const QStringList &ids)
{
    AssetLibrary *lib = m_controller->assetLibrary();
    if (!lib)
        return err("not_found", QStringLiteral("No media bin"));

    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    timeout.start(15000);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(lib, &AssetLibrary::assetMetadataChanged, &loop, &QEventLoop::quit);
    // Outcomes that change no metadata still clear the pending flag: a re-probe the bin refused
    // (unreadable, or now another kind of media) and a new import that could not be read. Without
    // these the loop would sleep out the whole cap before rechecking.
    QObject::connect(lib, &AssetLibrary::assetSourceProbed, &loop, &QEventLoop::quit);
    QObject::connect(lib, &AssetLibrary::assetImportFailed, &loop, &QEventLoop::quit);

    while (timeout.isActive()) {
        bool pending = false;
        for (const QString &id : ids) {
            if (lib->isImportPending(id)) {
                pending = true;
                break;
            }
        }
        if (!pending)
            break;
        loop.exec();
    }

    QJsonArray assets;
    bool anyTimeout = false;
    for (const QString &id : ids) {
        if (lib->isImportPending(id))
            anyTimeout = true;
        const int index = lib->indexOfId(id);
        const drift::AssetView a = lib->assetAt(index);
        assets.append(QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("index"), index},
            {QStringLiteral("name"), a.name},
            {QStringLiteral("kind"), a.kind},
            {QStringLiteral("dur"), a.durationSeconds},
            {QStringLiteral("pending"), lib->isImportPending(id)},
        });
    }
    if (anyTimeout) {
        return {{QStringLiteral("ok"), false},
                {QStringLiteral("error"), QStringLiteral("import_timeout")},
                {QStringLiteral("detail"), QStringLiteral("Probe still running")},
                {QStringLiteral("assets"), assets}};
    }
    return ok({{QStringLiteral("assets"), assets}});
}

QJsonObject McpDispatcher::opImportMedia(const ImportMediaArgs &args)
{
    AssetLibrary *lib = m_controller->assetLibrary();
    if (!lib)
        return err("not_found", QStringLiteral("No media bin"));
    QStringList paths = args.paths;
    if (paths.isEmpty())
        return err("bad_args", QStringLiteral("paths required"));

    // An agent capture lives in the session's image cache, which is swept; importing one copies it
    // into the project's media folder first, so the project never points into the cache.
    // Any session's folder counts (the agent-images root): another instance's, or a crashed
    // one's, is swept just the same. Resolved from the cache root itself, not by creating this
    // session's folder, so a failure there can't let a cache file be imported in place.
    QStringList adopted;
    QStringList uncopied;
    const QString cacheRoot = QFileInfo(drift::storage::dir(drift::storage::Location::AgentImages)).canonicalFilePath();
    if (!cacheRoot.isEmpty()) {
        const QString mediaDir = AppController::projectMediaDir(m_controller->project()->id());
        for (QString &path : paths) {
            const QString canonical = QFileInfo(path).canonicalFilePath();
            if (!canonical.startsWith(cacheRoot + QLatin1Char('/')))
                continue;
            // A fresh name every time, reserved by creating it exclusively (NewOnly fails on any
            // existing entry, a symlink included): an existing file is never taken as the copy, so
            // two captures called look.png stay two images.
            QString copy;
            if (!mediaDir.isEmpty()) {
                const QFileInfo source(canonical);
                const QString stem = source.completeBaseName();
                const QString suffix = source.suffix().isEmpty() ? QString() : QLatin1Char('.') + source.suffix();
                QFile in(canonical);
                if (in.open(QIODevice::ReadOnly)) {
                    for (int n = 1; n < 1000 && copy.isEmpty(); ++n) {
                        const QString candidate = QDir(mediaDir).filePath(
                            n == 1 ? stem + suffix : QStringLiteral("%1-%2%3").arg(stem).arg(n).arg(suffix));
                        QFile out(candidate);
                        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
                            continue; // taken (or not creatable): try the next name
                        bool ok = in.seek(0);
                        while (ok && !in.atEnd()) {
                            const QByteArray chunk = in.read(1 << 20);
                            ok = !chunk.isEmpty() && out.write(chunk) == chunk.size();
                        }
                        ok = ok && out.flush();
                        out.close();
                        if (ok)
                            copy = candidate;
                        else {
                            out.remove();
                            break;
                        }
                    }
                }
            }
            if (!copy.isEmpty()) {
                adopted.append(copy);
                path = copy;
            } else {
                uncopied.append(path); // never import it in place: the project would point into the cache
            }
        }
        for (const QString &path : std::as_const(uncopied))
            paths.removeAll(path);
        if (paths.isEmpty())
            return err("import_failed", QStringLiteral("Could not copy %1 into the project's media folder")
                                            .arg(uncopied.join(QStringLiteral(", "))));
    }

    QStringList missing;
    QStringList existing;
    for (const QString &path : paths) {
        if (!QFileInfo::exists(path) || !QFileInfo(path).isFile())
            missing.append(path);
        else if (lib->indexOfPath(path) >= 0)
            existing.append(path);
    }
    QString folder = m_controller->bin()->currentFolderId();
    if (args.folder && !resolveFolder(*args.folder, &folder))
        return err("not_found", QStringLiteral("Unknown or ambiguous folder"));
    lib->setImportFolderId(folder);
    // previews:false: probe only; thumbnails and filmstrips wait until something asks for them.
    lib->setDeferPreviews(!args.previews.value_or(true));
    const QStringList ids = lib->importLocalPaths(paths);
    lib->setDeferPreviews(false);
    lib->setImportFolderId(m_controller->bin()->currentFolderId());
    if (ids.isEmpty() && !missing.isEmpty())
        return err("import_failed", QStringLiteral("No readable files"));
    // Rows already in the bin whose file changed in place are re-probed by the import.
    const QStringList refreshing = refreshingIds(ids);
    QJsonObject result = waitImport(ids);
    if (!missing.isEmpty())
        result.insert(QStringLiteral("missing"), QJsonArray::fromStringList(missing));
    if (!adopted.isEmpty())
        result.insert(QStringLiteral("copied_into_project"), QJsonArray::fromStringList(adopted));
    if (!uncopied.isEmpty())
        result.insert(QStringLiteral("not_copied"), QJsonArray::fromStringList(uncopied));
    if (!existing.isEmpty())
        result.insert(QStringLiteral("refreshed"), QJsonArray::fromStringList(existing));
    addRefreshOutcome(result, refreshing);
    return result;
}

QStringList McpDispatcher::refreshingIds(const QStringList &ids) const
{
    QStringList out;
    if (AssetLibrary *lib = m_controller->assetLibrary()) {
        for (const QString &id : ids) {
            if (lib->isRefreshPending(id))
                out.append(id);
        }
    }
    return out;
}

void McpDispatcher::addRefreshOutcome(QJsonObject &result, const QStringList &refreshed)
{
    AssetLibrary *lib = m_controller->assetLibrary();
    QJsonArray reprobed;
    QJsonArray stale;
    for (const QString &id : refreshed) {
        // From the refresh's own outcome, not the fingerprint: a refused re-probe leaves the
        // fingerprint as it was, and an asset from an older project never had one to compare.
        const bool refused = m_controller->bin()->takeRefreshFailure(id);
        const bool unfinished = lib && lib->isRefreshPending(id);
        if (refused || unfinished)
            stale.append(id);
        else
            reprobed.append(id);
    }
    if (!reprobed.isEmpty())
        result.insert(QStringLiteral("reprobed"), reprobed);
    if (!stale.isEmpty())
        result.insert(QStringLiteral("stale"), stale);
}

QJsonObject McpDispatcher::opListAssets(const ListAssetsArgs &args) const
{
    AssetLibrary *lib = m_controller->assetLibrary();
    const bool usage = args.usage.value_or(false);
    const QHash<QString, int> counts = usage ? m_controller->clipCountsByAsset() : QHash<QString, int>();
    const QHash<QString, int> derived = usage ? m_controller->derivedAssetCounts() : QHash<QString, int>();
    QJsonArray assets;
    if (lib) {
        for (int i = 0; i < lib->count(); ++i) {
            const drift::AssetView a = lib->assetAt(i);
            QJsonObject row{
                {QStringLiteral("index"), i},
                {QStringLiteral("id"), a.id},
                {QStringLiteral("name"), a.name},
                {QStringLiteral("kind"), a.kind},
                {QStringLiteral("dur"), a.durationSeconds},
                {QStringLiteral("w"), a.width},
                {QStringLiteral("h"), a.height},
                {QStringLiteral("folderId"), a.folderId},
            };
            // Videos only: none, queued, building, ready or linked.
            if (const QString proxy = lib->proxyState(a.id); !proxy.isEmpty())
                row.insert(QStringLiteral("proxy"), proxy);
            if (usage) {
                const QString id = a.id;
                row.insert(QStringLiteral("clips"), counts.value(id));
                // Assets made from this one (a stabilized render): it is in use with no clips.
                if (const int made = derived.value(id); made > 0)
                    row.insert(QStringLiteral("derived"), made);
            }
            assets.append(row);
        }
    }
    return ok({{QStringLiteral("assets"), assets}});
}

QJsonObject McpDispatcher::opRemoveUnusedAssets(const RemoveUnusedAssetsArgs &args)
{
    return removeReportJson(m_controller->bin()->removeUnusedAssets(args.dry_run.value_or(false)));
}

QJsonObject McpDispatcher::opListMissingMedia(const MediaNoArgs &)
{
    return drift::json::toObject(m_controller->bin()->missingMedia());
}

QJsonObject McpDispatcher::opRelinkMedia(const RelinkMediaArgs &args)
{
    // MediaBinController::relinkMedia reads its arguments from the op's JSON object.
    QJsonObject json;
    if (args.from)
        json.insert(QStringLiteral("from"), *args.from);
    if (args.to)
        json.insert(QStringLiteral("to"), *args.to);
    if (args.search_dir)
        json.insert(QStringLiteral("search_dir"), *args.search_dir);
    if (args.dry_run)
        json.insert(QStringLiteral("dry_run"), *args.dry_run);
    return relinkReportJson(m_controller->bin()->relinkMedia(json));
}

QJsonObject McpDispatcher::opRenameAsset(const RenameAssetArgs &args)
{
    const int index = resolveAsset(assetRefJson(args.asset));
    const QString name = args.name.trimmed();
    if (index < 0)
        return err("not_found", QStringLiteral("Unknown asset"));
    if (name.isEmpty())
        return err("bad_args", QStringLiteral("name required"));
    if (!m_controller->renameAsset(index, name))
        return err("bad_args", QStringLiteral("Rename refused"));
    return ok({{QStringLiteral("index"), index}, {QStringLiteral("name"), name}});
}

QJsonObject McpDispatcher::transformSpanJson(int track) const
{
    const TransformLayerCoverage coverage = m_controller->transformLayerCoverage(track);
    QJsonArray covers;
    for (const int i : coverage.covers)
        covers.append(i);
    return {{QStringLiteral("end"), coverage.endIndex}, {QStringLiteral("covers"), covers}};
}

QJsonArray McpDispatcher::transformedBy(int track) const
{
    QJsonArray out;
    for (const int layer : m_controller->transformLayersCovering(track))
        out.append(layer);
    return out;
}

QJsonObject McpDispatcher::opMakeTransformLayer(const MakeTransformLayerArgs &args)
{
    QStringList ids;
    for (const QString &raw : args.clips) {
        const QString id = raw.trimmed();
        if (m_controller->mcp()->locateClip(id).first < 0)
            return err("not_found", QStringLiteral("Unknown clip %1").arg(id));
        ids << id;
    }
    if (ids.isEmpty())
        return err("bad_args", QStringLiteral("clips must name at least one clip"));
    const QVariantMap made = m_controller->makeTransformLayerForClips(ids, args.at.value_or(-1.0), args.dur.value_or(-1.0));
    if (made.isEmpty())
        return err("bad_args", QStringLiteral("None of the clips is on a video, text, subtitle or graphic track"));
    const QString id = made.value(QStringLiteral("id")).toString();
    ClipRef ref = resolveClip(ClipRefArgs{.clip = id, .track = {}, .index = {}});
    if (args.name && ref.valid()) {
        m_controller->setClipName(ref.track, ref.clip, *args.name);
        ref = resolveClip(ClipRefArgs{.clip = id, .track = {}, .index = {}});
    }
    return ok({{QStringLiteral("clip"), id},
               {QStringLiteral("track"), ref.track},
               {QStringLiteral("index"), ref.clip},
               {QStringLiteral("span"), transformSpanJson(ref.track)}});
}

QJsonObject McpDispatcher::opAddCamera(const AddCameraArgs &args)
{
    // Without `at` the camera covers the whole sequence, which is what a first camera wants; with
    // it, one clip at that time, which is how a cut to a second framing is made.
    if (args.at)
        m_controller->addCameraClip(*args.at, args.dur.value_or(-1.0));
    else
        m_controller->addCameraTrack();

    // Both paths select the clip they made, which is how its id is reported back.
    const QString id = m_controller->selectedClipData().id;
    if (id.isEmpty())
        return err("failed", QStringLiteral("Could not add the camera"));
    ClipRef ref = resolveClip(ClipRefArgs{.clip = id, .track = {}, .index = {}});
    if (args.name && ref.valid()) {
        m_controller->setClipName(ref.track, ref.clip, *args.name);
        ref = resolveClip(ClipRefArgs{.clip = id, .track = {}, .index = {}});
    }
    return ok({{QStringLiteral("clip"), id},
               {QStringLiteral("track"), ref.track},
               {QStringLiteral("index"), ref.clip}});
}

QJsonObject McpDispatcher::opSetTransformSpan(const SetTransformSpanArgs &args)
{
    const int track = args.track;
    const QList<TransformSpanOption> options = m_controller->transformSpanOptions(track);
    if (track < 0 || track >= m_controller->tracks().size()
        || !m_controller->tracks().at(track).isTransformLayer)
        return err("not_found", QStringLiteral("track %1 is not a transform layer").arg(track));
    int end = -1;
    if (args.end_clip) {
        end = m_controller->mcp()->locateClip(args.end_clip->trimmed()).first;
        if (end < 0)
            return err("not_found", QStringLiteral("Unknown end_clip"));
    } else if (args.end) {
        end = *args.end;
    } else {
        return err("bad_args", QStringLiteral("end or end_clip required"));
    }
    QStringList valid;
    for (const TransformSpanOption &o : options) {
        valid << QString::number(o.endIndex);
        if (o.endIndex == end) {
            m_controller->setTransformSpan(track, o.endId);
            return ok({{QStringLiteral("track"), track}, {QStringLiteral("span"), transformSpanJson(track)}});
        }
    }
    return err("bad_args", QStringLiteral("end %1 is not a valid span end; valid: [%2]")
                               .arg(end)
                               .arg(valid.join(QStringLiteral(", "))));
}

QJsonObject McpDispatcher::opAddTrack(const AddTrackArgs &args)
{
    const QString type = [&] {
        switch (args.type) {
        case AddTrackType::video: return QStringLiteral("video");
        case AddTrackType::audio: return QStringLiteral("audio");
        case AddTrackType::text: return QStringLiteral("text");
        case AddTrackType::subtitle: return QStringLiteral("subtitle");
        case AddTrackType::shape: return QStringLiteral("shape");
        case AddTrackType::transform: return QStringLiteral("transform");
        }
        return QString();
    }();
    if (args.type == AddTrackType::transform) {
        QString endId;
        if (args.span_end) {
            const QList<drift::Track> &tracks = m_controller->project()->tracks();
            const int end = *args.span_end;
            if (end < 0 || end >= tracks.size() || !drift::isTransformableTrack(tracks.at(end)))
                return err("bad_args", QStringLiteral("span_end must be a video, text, subtitle or graphic track"));
            // The new layer goes on top, so every existing layer above the end nests in it and
            // must not reach past it.
            for (int layer = 0; layer < end; ++layer) {
                if (tracks.at(layer).isTransformLayer() && drift::transformSpanEndIndex(tracks, layer) > end)
                    return err("bad_args", QStringLiteral("span_end %1 would cut through the transform "
                                                          "layer at track %2").arg(end).arg(layer));
            }
            endId = tracks.at(end).id;
        }
        m_controller->addTransformTrack();
        if (!endId.isEmpty())
            m_controller->setTransformSpan(0, endId);
        const ClipRef ref = resolveClip(ClipRefArgs{.clip = {}, .track = 0, .index = 0});
        return ok({{QStringLiteral("track"), 0},
                   {QStringLiteral("type"), type},
                   {QStringLiteral("clip"), ref.id},
                   {QStringLiteral("span"), transformSpanJson(0)}});
    }
    const int before = m_controller->tracks().size();
    m_controller->addTrack(type);
    if (m_controller->tracks().size() == before)
        return err("bad_args", QStringLiteral("type must be video|audio|text|subtitle|shape"));
    return ok({{QStringLiteral("track"), 0}, {QStringLiteral("type"), type}});
}

QJsonObject McpDispatcher::opRemoveTrack(const RemoveTrackArgs &args)
{
    const int track = args.track;
    if (track < 0 || track >= m_controller->tracks().size())
        return err("not_found", QStringLiteral("No such track"));
    m_controller->removeTrack(track);
    return ok({{QStringLiteral("removed"), track}});
}

QJsonObject McpDispatcher::opSetTrack(const SetTrackArgs &args)
{
    const int track = args.track;
    if (track < 0 || track >= m_controller->tracks().size())
        return err("not_found", QStringLiteral("No such track"));
    // Checked first, so a refusal changes nothing.
    if (args.exclude_from_export.value_or(false)) {
        const drift::Track &t = m_controller->project()->tracks().at(track);
        if (t.isTransformLayer() || t.isCameraLayer())
            return err("bad_args", QStringLiteral("A transform or camera layer can't be left out of export: everything under it would export reframed"));
        if (t.isLightLayer())
            return err("bad_args", QStringLiteral("A light layer can't be left out of export: everything it lights would export looking different"));
    }
    if (args.solo.value_or(false)) {
        const drift::Track &t = m_controller->project()->tracks().at(track);
        if (t.type != drift::TrackType::Audio && t.type != drift::TrackType::Video)
            return err("bad_args", QStringLiteral("Only an audio or video track carries sound: soloing this one would silence the whole mix"));
    }
    if (args.muted)
        m_controller->setTrackMuted(track, *args.muted);
    if (args.hidden)
        m_controller->setTrackHidden(track, *args.hidden);
    if (args.locked)
        m_controller->setTrackLocked(track, *args.locked);
    if (args.solo)
        m_controller->setTrackSolo(track, *args.solo);
    if (args.exclude_from_export)
        m_controller->setTrackExcludedFromExport(track, *args.exclude_from_export);
    return ok({{QStringLiteral("track"), track},
               {QStringLiteral("muted"), m_controller->trackMuted(track)},
               {QStringLiteral("hidden"), m_controller->trackHidden(track)},
               {QStringLiteral("locked"), m_controller->trackLocked(track)},
               {QStringLiteral("solo"), m_controller->trackSolo(track)},
               {QStringLiteral("exclude_from_export"), m_controller->trackExcludedFromExport(track)}});
}

QJsonObject McpDispatcher::opPlaceClip(const PlaceClipArgs &args)
{
    const int asset = resolveAsset(assetRefJson(args.asset));
    if (asset < 0)
        return err("not_found", QStringLiteral("Unknown asset"));
    const double at = args.at.value_or(m_controller->playheadSeconds());
    const SnapOffGuard exactTime(m_controller);
    const QSet<QString> before = clipIdSet(m_controller);
    if (args.new_track.value_or(false)) {
        const int insert = args.track.value_or(0);
        m_controller->addClipFromAssetOnNewTrackAt(asset, qMax(0, insert), at);
    } else if (args.track) {
        const int track = *args.track;
        if (!m_controller->trackAcceptsAsset(track, asset))
            return err("type_mismatch", QStringLiteral("Track does not accept this asset"));
        m_controller->addClipFromAssetAt(asset, track, at);
    } else {
        m_controller->addClipFromAssetAt(
            asset,
            [&] {
                for (int t = 0; t < m_controller->tracks().size(); ++t) {
                    if (m_controller->trackAcceptsAsset(t, asset))
                        return t;
                }
                return 0;
            }(),
            at);
        if (findNewClipId(before, clipIdSet(m_controller)).isEmpty())
            m_controller->addClipFromAssetOnNewTrackAt(asset, 0, at);
    }

    const QSet<QString> after = clipIdSet(m_controller);
    const QString newId = findNewClipId(before, after);
    if (newId.isEmpty())
        return err("type_mismatch", QStringLiteral("Clip was not placed"));
    const QPair<int, int> loc = m_controller->mcp()->locateClip(newId);
    ClipRef ref{loc.first, loc.second, newId};
    moveClipToRequested(ref, at);
    const ClipRef placedRef = resolveClip(ClipRefArgs{.clip = newId, .track = {}, .index = {}});
    const QVariantMap clip = m_controller->mcp()->compactClip(placedRef.track, placedRef.clip);
    const double placed = clip.value(QStringLiteral("start")).toDouble();
    QJsonObject extra{{QStringLiteral("requested"), at}};
    if (qAbs(placed - at) > 0.001)
        extra.insert(QStringLiteral("reason"), QStringLiteral("occupied"));
    extra.insert(QStringLiteral("placed"), placed);
    extra.insert(QStringLiteral("asset"), asset);
    return ok(clipFeedback(placedRef, extra));
}

QJsonObject McpDispatcher::opInsertClip(const InsertClipArgs &args)
{
    const int asset = resolveAsset(assetRefJson(args.asset));
    if (asset < 0)
        return err("not_found", QStringLiteral("Unknown asset"));

    const int anchors = int(args.at.has_value()) + int(args.before.has_value()) + int(args.after.has_value());
    if (anchors != 1)
        return err("bad_args", QStringLiteral("Pass exactly one of at, before, after"));

    int track = args.track.value_or(-1);
    drift::TimeUs atUs = 0;
    if (args.at) {
        atUs = drift::secondsToUs(*args.at);
    } else {
        const bool after = args.after.has_value();
        const QString neighbour = (after ? *args.after : *args.before).trimmed();
        const ClipRef ref = resolveClip(ClipRefArgs{.clip = neighbour, .track = {}, .index = {}});
        if (!ref.valid())
            return err("not_found", QStringLiteral("No clip %1").arg(neighbour));
        if (track >= 0 && track != ref.track)
            return err("bad_args", QStringLiteral("Clip %1 is on track %2, not %3").arg(neighbour).arg(ref.track).arg(track));
        track = ref.track;
        const drift::Clip &clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
        atUs = after ? clip.timelineEnd() : clip.timelineStart;
    }
    if (track < 0) {
        for (int t = 0; t < m_controller->tracks().size() && track < 0; ++t) {
            if (m_controller->trackAcceptsAsset(t, asset))
                track = t;
        }
        if (track < 0)
            return err("type_mismatch", QStringLiteral("No track accepts this asset; add one or pass track"));
    } else if (!m_controller->trackAcceptsAsset(track, asset)) {
        return err("type_mismatch", QStringLiteral("Track does not accept this asset"));
    }

    const drift::TimeUs inUs = args.in ? drift::secondsToUs(*args.in) : -1;
    const drift::TimeUs outUs = args.out ? drift::secondsToUs(*args.out) : -1;
    if (outUs >= 0 && outUs <= qMax<drift::TimeUs>(0, inUs))
        return err("bad_args", QStringLiteral("out must be after in"));
    const bool ripple = args.ripple.value_or(true);

    const AppController::InsertResult inserted =
        m_controller->insertClipFromAsset(asset, track, atUs, inUs, outUs, ripple);
    if (inserted.id.isEmpty())
        return err(inserted.errorCode.toLatin1().constData(), inserted.error);

    QJsonArray movedJson;
    for (const QString &movedId : inserted.moved) {
        const ClipRef ref = resolveClip(ClipRefArgs{.clip = movedId, .track = {}, .index = {}});
        if (!ref.valid())
            continue;
        movedJson.append(QJsonObject{
            {QStringLiteral("id"), movedId},
            {QStringLiteral("start"),
             drift::mcpdetail::round3(drift::usToSeconds(
                 m_controller->project()->tracks().at(ref.track).clips.at(ref.clip).timelineStart))}});
    }
    const ClipRef placed = resolveClip(ClipRefArgs{.clip = inserted.id, .track = {}, .index = {}});
    QJsonObject extra{{QStringLiteral("moved"), movedJson}};
    // A transition at the cut no longer has two touching clips, so it goes.
    if (!inserted.removedTransitions.isEmpty())
        extra.insert(QStringLiteral("removed_transitions"), QJsonArray::fromStringList(inserted.removedTransitions));
    return ok(clipFeedback(placed, extra));
}

namespace {

QJsonObject reorderReply(const AppController::ReorderResult &result, const drift::Project &project)
{
    const QSet<QString> moved(result.moved.cbegin(), result.moved.cend());
    QJsonArray movedJson;
    for (const drift::Track &track : project.tracks())
        for (const drift::Clip &clip : track.clips)
            if (moved.contains(clip.id))
                movedJson.append(QJsonObject{{QStringLiteral("id"), clip.id},
                                             {QStringLiteral("start"),
                                              drift::mcpdetail::round3(drift::usToSeconds(clip.timelineStart))}});
    QJsonObject reply{{QStringLiteral("moved"), movedJson}};
    if (!result.removedTransitions.isEmpty())
        reply.insert(QStringLiteral("removed_transitions"), QJsonArray::fromStringList(result.removedTransitions));
    return reply;
}

} // namespace

QJsonObject McpDispatcher::opSetSequence(const SetSequenceArgs &args)
{
    QList<AppController::SequenceEntry> entries;
    for (int i = 0; i < args.clips.size(); ++i) {
        const SetSequenceEntry &item = args.clips.at(i);
        const bool hasClip = item.clip.has_value();
        if (hasClip == item.asset.has_value())
            return err("bad_args", QStringLiteral("Entry %1: give exactly one of clip, asset").arg(i));
        AppController::SequenceEntry entry;
        if (hasClip) {
            const ClipRef ref = resolveClip(ClipRefArgs{.clip = item.clip, .track = {}, .index = {}});
            if (!ref.valid())
                return err("not_found", QStringLiteral("Entry %1: no clip %2").arg(i).arg(item.clip->trimmed()));
            entry.clipId = ref.id;
        } else {
            entry.assetIndex = resolveAsset(assetRefJson(*item.asset));
            if (entry.assetIndex < 0)
                return err("not_found", QStringLiteral("Entry %1: unknown asset").arg(i));
        }
        if (item.in)
            entry.srcInUs = drift::secondsToUs(*item.in);
        if (item.out)
            entry.srcOutUs = drift::secondsToUs(*item.out);
        if (entry.srcInUs >= 0 && entry.srcOutUs >= 0 && entry.srcOutUs <= entry.srcInUs)
            return err("bad_args", QStringLiteral("Entry %1: out must be after in").arg(i));
        if (item.name)
            entry.name = *item.name;
        entries.append(entry);
    }
    const drift::TimeUs startUs = drift::secondsToUs(args.start.value_or(0.0));
    const AppController::SequenceResult result = m_controller->setTrackSequence(args.track, entries, startUs);
    if (!result.error.isEmpty())
        return err(result.errorCode.toLatin1().constData(), result.error);

    QJsonArray clips;
    for (const QString &id : result.order) {
        const ClipRef ref = resolveClip(ClipRefArgs{.clip = id, .track = {}, .index = {}});
        if (!ref.valid())
            continue;
        const drift::Clip &clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
        clips.append(QJsonObject{{QStringLiteral("id"), id},
                                 {QStringLiteral("start"), drift::mcpdetail::round3(drift::usToSeconds(clip.timelineStart))},
                                 {QStringLiteral("dur"), drift::mcpdetail::round3(drift::usToSeconds(clip.timelineDuration))}});
    }
    QJsonObject reply{{QStringLiteral("clips"), clips},
                      {QStringLiteral("created"), QJsonArray::fromStringList(result.created)},
                      {QStringLiteral("removed"), QJsonArray::fromStringList(result.removed)}};
    if (!result.removedTransitions.isEmpty())
        reply.insert(QStringLiteral("removed_transitions"), QJsonArray::fromStringList(result.removedTransitions));
    return ok(reply);
}

QJsonObject McpDispatcher::opReplaceClip(const ReplaceClipArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const int asset = resolveAsset(assetRefJson(args.asset));
    if (asset < 0)
        return err("not_found", QStringLiteral("Unknown asset"));
    const drift::TimeUs inUs = args.in ? drift::secondsToUs(*args.in) : -1;
    const drift::TimeUs outUs = args.out ? drift::secondsToUs(*args.out) : -1;
    if (outUs >= 0 && outUs <= qMax<drift::TimeUs>(0, inUs))
        return err("bad_args", QStringLiteral("out must be after in"));
    const AppController::ReplaceResult replaced = m_controller->replaceClipRippled(
        ref.track, ref.clip, asset, inUs, outUs, args.ripple.value_or(true));
    if (!replaced.error.isEmpty())
        return err(replaced.errorCode.toLatin1().constData(), replaced.error);
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    AppController::ReorderResult moved;
    moved.moved = replaced.moved;
    moved.removedTransitions = replaced.removedTransitions;
    return ok(clipFeedback(after, reorderReply(moved, *m_controller->project())));
}

QJsonObject McpDispatcher::opSwapClips(const SwapClipsArgs &args)
{
    const QString a = args.a.trimmed();
    const QString b = args.b.trimmed();
    if (a.isEmpty() || b.isEmpty())
        return err("bad_args", QStringLiteral("a and b required"));
    const AppController::ReorderResult result = m_controller->swapClips(a, b);
    if (!result.error.isEmpty())
        return err(result.errorCode.toLatin1().constData(), result.error);
    return ok(reorderReply(result, *m_controller->project()));
}

QJsonObject McpDispatcher::opMoveClip(const MoveClipArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const bool hasBefore = args.before.has_value();
    const bool hasAfter = args.after.has_value();
    if (int(args.at.has_value()) + int(hasBefore) + int(hasAfter) != 1)
        return err("bad_args", QStringLiteral("give exactly one of at, before, after"));
    if (hasBefore || hasAfter) {
        const QString neighbour = (hasBefore ? *args.before : *args.after).trimmed();
        if (neighbour.isEmpty())
            return err("bad_args", QStringLiteral("before/after take a clip id"));
        const AppController::ReorderResult result = m_controller->moveClipNextTo(ref.id, neighbour, hasAfter);
        if (!result.error.isEmpty())
            return err(result.errorCode.toLatin1().constData(), result.error);
        const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
        return ok(clipFeedback(after, reorderReply(result, *m_controller->project())));
    }
    const double requested = *args.at;
    const SnapOffGuard exactTime(m_controller);
    if (m_controller->allowClipOverlap()) {
        m_controller->selectClip(ref.track, ref.clip);
        m_controller->moveClip(ref.track, ref.clip, requested);
    } else {
        m_controller->setClipStart(ref.track, ref.clip, requested);
    }
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    const QVariantMap clip = m_controller->mcp()->compactClip(after.track, after.clip);
    const double placed = clip.value(QStringLiteral("start")).toDouble();
    QJsonObject extra{{QStringLiteral("requested"), requested}, {QStringLiteral("placed"), placed}};
    if (qAbs(placed - requested) > 0.001)
        extra.insert(QStringLiteral("reason"), QStringLiteral("occupied"));
    return ok(clipFeedback(after, extra));
}

QJsonObject McpDispatcher::opSetDuration(const SetDurationArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const double requested = args.duration;
    if (requested <= 0)
        return err("bad_args", QStringLiteral("duration must be > 0"));
    m_controller->setClipDuration(ref.track, ref.clip, requested);
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    const QVariantMap clip = m_controller->mcp()->compactClip(after.track, after.clip);
    QJsonObject extra{{QStringLiteral("requested"), requested},
                      {QStringLiteral("dur"), clip.value(QStringLiteral("duration")).toDouble()}};
    return ok(clipFeedback(after, extra));
}

QJsonObject McpDispatcher::opSetTrim(const SetTrimArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const double in = args.in;
    const double out = args.out;
    if (!args.ripple.value_or(false)) {
        m_controller->setClipTrim(ref.track, ref.clip, in, out);
        const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
        return ok(clipFeedback(after));
    }
    const auto trimmed = m_controller->setClipTrimRippled(ref.track, ref.clip, in, out);
    if (!trimmed)
        return err("bad_args", trimmed.error());
    const QStringList &movedIds = *trimmed;
    QJsonArray moved;
    for (const QString &id : movedIds) {
        const ClipRef m = resolveClip(ClipRefArgs{.clip = id, .track = {}, .index = {}});
        if (m.valid())
            moved.append(QJsonObject{{QStringLiteral("id"), id},
                                     {QStringLiteral("start"),
                                      drift::mcpdetail::round3(drift::usToSeconds(
                                          m_controller->project()->tracks().at(m.track).clips.at(m.clip).timelineStart))}});
    }
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    return ok(clipFeedback(after, {{QStringLiteral("moved"), moved}}));
}

QJsonObject McpDispatcher::opSlipClip(const SlipClipArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const bool hasBy = args.by.has_value();
    const bool hasIn = args.in.has_value();
    if (hasBy == hasIn)
        return err("bad_args", QStringLiteral("give exactly one of by, in"));
    const drift::Clip &clip = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
    const double requested = hasBy ? *args.by : *args.in;
    if (hasIn && clip.loops())
        return err("bad_args", QStringLiteral("A looped clip repeats its whole range: slip it with by"));
    const drift::TimeUs requestedUs = qRound64(requested * 1e6);
    const drift::TimeUs delta = hasBy ? requestedUs : requestedUs - clip.srcIn;
    const AppController::SlipResult r = m_controller->slipClip(ref.track, ref.clip, delta);
    if (!r.error.isEmpty())
        return err(r.errorCode.toLatin1().constData(), r.error);
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    QJsonObject extra{{QStringLiteral("requested"), requested},
                      {QStringLiteral("slipped"), drift::mcpdetail::round3(drift::usToSeconds(r.appliedUs))}};
    if (r.limit != 0)
        extra.insert(QStringLiteral("reason"),
                     r.limit < 0 ? QStringLiteral("media_start") : QStringLiteral("media_end"));
    const drift::Clip &now = m_controller->project()->tracks().at(after.track).clips.at(after.clip);
    if (now.loops())
        extra.insert(QStringLiteral("loop_offset"), drift::mcpdetail::round3(drift::usToSeconds(now.loopOffsetUs)));
    if (!r.sourceData.isEmpty())
        extra.insert(QStringLiteral("source_data"), QJsonArray::fromStringList(r.sourceData));
    if (!r.bakedKeys.isEmpty())
        extra.insert(QStringLiteral("baked_keys"), QJsonArray::fromStringList(r.bakedKeys));
    if (!r.retimedSubtitles.isEmpty())
        extra.insert(QStringLiteral("retimed_subtitles"), QJsonArray::fromStringList(r.retimedSubtitles));
    return ok(clipFeedback(after, extra));
}

QJsonObject McpDispatcher::opMoveToTrack(const MoveToTrackArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const int toTrack = args.to_track;
    const bool onNewTrack = args.new_track.value_or(false);
    const int trackCount = m_controller->tracks().size();
    if (toTrack < 0 || toTrack > trackCount || (!onNewTrack && toTrack == trackCount))
        return err("not_found", QStringLiteral("No such track"));
    const QVariantMap before = m_controller->mcp()->compactClip(ref.track, ref.clip);
    const double at = args.at.value_or(before.value(QStringLiteral("start")).toDouble());
    if (onNewTrack) {
        m_controller->moveClipToNewTrack(ref.track, ref.clip, toTrack, at);
        // The only visible sign of a refusal: an adjustment clip or a locked source leaves the
        // track list untouched.
        if (m_controller->tracks().size() == trackCount)
            return err("type_mismatch", QStringLiteral("Move refused (type or locked)"));
    } else {
        m_controller->moveClipToTrack(ref.track, ref.clip, toTrack, at);
    }
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    if (!after.valid())
        return err("type_mismatch", QStringLiteral("Move refused (type or locked)"));
    moveClipToRequested(after, at);
    const ClipRef placed = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    return ok(clipFeedback(placed));
}

QJsonObject McpDispatcher::opSplitClip(const SplitClipArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const double at = args.at.value_or(m_controller->playheadSeconds());
    const QVariantMap clip = m_controller->mcp()->compactClip(ref.track, ref.clip);
    const double clipStart = clip.value(QStringLiteral("start")).toDouble();
    const double clipEnd = clipStart + clip.value(QStringLiteral("duration")).toDouble();
    const QSet<QString> before = clipIdSet(m_controller);
    m_controller->splitClipAt(ref.track, ref.clip, at);
    const QSet<QString> afterIds = clipIdSet(m_controller);
    QJsonArray ids;
    ids.append(ref.id);
    for (const QString &id : afterIds) {
        if (!before.contains(id))
            ids.append(id);
    }
    if (ids.size() < 2)
        return err("bad_args", QStringLiteral("at=%1 is outside clip [%2, %3)").arg(at).arg(clipStart).arg(clipEnd));
    return ok({{QStringLiteral("clips"), ids}, {QStringLiteral("at"), at}});
}

QJsonObject McpDispatcher::opDeleteClip(const DeleteClipArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->selectClip(ref.track, ref.clip);
    if (args.with_effects.value_or(false))
        m_controller->deleteSelectedClipWithEffects();
    else
        m_controller->deleteSelectedClip();
    if (m_controller->mcp()->locateClip(ref.id).first >= 0)
        return err("bad_args", QStringLiteral("Delete refused"));
    return ok({{QStringLiteral("removed"), ref.id}});
}

QJsonObject McpDispatcher::opDeleteClips(const DeleteClipsArgs &args)
{
    QStringList ids;
    QStringList unknown;
    for (const QString &raw : args.clips) {
        const QString id = raw.trimmed();
        if (id.isEmpty())
            return err("bad_args", QStringLiteral("clips must be non-empty clip ids"));
        if (m_controller->mcp()->locateClip(id).first < 0)
            unknown.append(id);
        else if (!ids.contains(id))
            ids.append(id);
    }
    if (!unknown.isEmpty())
        return err("not_found", QStringLiteral("Unknown clips: %1").arg(unknown.join(QStringLiteral(", "))));
    if (ids.isEmpty())
        return err("bad_args", QStringLiteral("clips must list at least one clip id"));

    QHash<QString, drift::TimeUs> starts;
    for (const drift::Track &t : m_controller->project()->tracks())
        for (const drift::Clip &c : t.clips)
            starts.insert(c.id, c.timelineStart);
    if (const auto deleted = m_controller->deleteClipsById(ids, args.with_effects.value_or(true),
                                                           args.ripple.value_or(true));
        !deleted)
        return err("bad_args", deleted.error());

    QJsonArray moved;
    QSet<QString> remaining;
    for (const drift::Track &t : m_controller->project()->tracks()) {
        for (const drift::Clip &c : t.clips) {
            remaining.insert(c.id);
            if (starts.contains(c.id) && starts.value(c.id) != c.timelineStart)
                moved.append(QJsonObject{{QStringLiteral("id"), c.id},
                                         {QStringLiteral("start"),
                                          drift::mcpdetail::round3(drift::usToSeconds(c.timelineStart))}});
        }
    }
    QJsonArray removed;
    for (auto it = starts.constBegin(); it != starts.constEnd(); ++it) {
        if (!remaining.contains(it.key()))
            removed.append(it.key());
    }
    for (const QString &id : std::as_const(ids)) {
        if (remaining.contains(id))
            return err("bad_args", QStringLiteral("Delete refused for %1").arg(id));
    }
    return ok({{QStringLiteral("removed"), removed}, {QStringLiteral("moved"), moved}});
}

QJsonObject McpDispatcher::opDuplicateClip(const DuplicateClipArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QSet<QString> before = clipIdSet(m_controller);
    m_controller->selectClip(ref.track, ref.clip);
    m_controller->duplicateSelectedClip();
    const QString newId = findNewClipId(before, clipIdSet(m_controller));
    if (newId.isEmpty())
        return err("bad_args", QStringLiteral("Duplicate refused"));
    const QPair<int, int> loc = m_controller->mcp()->locateClip(newId);
    return ok(clipFeedback({loc.first, loc.second, newId}));
}

QJsonObject McpDispatcher::opUndo(const TimelineNoArgs &)
{
    if (!m_controller->undoAvailable())
        return err("bad_args", QStringLiteral("Nothing to undo"));
    m_controller->undo();
    return ok({});
}

QJsonObject McpDispatcher::opRedo(const TimelineNoArgs &)
{
    if (!m_controller->redoAvailable())
        return err("bad_args", QStringLiteral("Nothing to redo"));
    m_controller->redo();
    return ok({});
}

QJsonObject McpDispatcher::opSetOverlap(const SetOverlapArgs &args)
{
    m_controller->setAllowClipOverlap(args.enabled);
    return ok({{QStringLiteral("overlap"), m_controller->allowClipOverlap()}});
}

QJsonObject McpDispatcher::opSetTransform(const SetTransformArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    QVariantMap patch;
    const auto put = [&patch](const char *key, const std::optional<double> &value) {
        if (value)
            patch.insert(QString::fromUtf8(key), *value);
    };
    put("positionX", args.positionX);
    put("positionY", args.positionY);
    put("scaleX", args.scaleX);
    put("scaleY", args.scaleY);
    put("scale", args.scale);
    put("rotation", args.rotation);
    put("rotationX", args.rotationX);
    put("rotationY", args.rotationY);
    put("z", args.z);
    put("perspective", args.perspective);
    put("anchorX", args.anchorX);
    put("anchorY", args.anchorY);
    put("anchorZ", args.anchorZ);
    put("opacity", args.opacity);
    if (args.layer3d)
        patch.insert(QStringLiteral("layer3d"), *args.layer3d);
    if (args.depth_occlude)
        patch.insert(QStringLiteral("depthOcclude"), *args.depth_occlude);
    if (args.ignore_camera)
        patch.insert(QStringLiteral("ignoreCamera"), *args.ignore_camera);
    if (args.scene_lighting) {
        static constexpr const char *kModes[] = {"off", "add", "replace"};
        patch.insert(QStringLiteral("sceneLighting"), QString::fromLatin1(kModes[int(*args.scene_lighting)]));
    }
    if (args.cast_shadow)
        patch.insert(QStringLiteral("castShadow"), *args.cast_shadow);
    if (args.scene_tone_map) {
        static constexpr const char *kToneMaps[] = {"none", "aces", "agx"};
        patch.insert(QStringLiteral("sceneToneMap"), QString::fromLatin1(kToneMaps[int(*args.scene_tone_map)]));
    }
    if (args.scene_exposure)
        patch.insert(QStringLiteral("sceneExposure"), *args.scene_exposure);
    if (args.motion_blur)
        patch.insert(QStringLiteral("motionBlur"), *args.motion_blur);
    if (args.shutter_angle)
        patch.insert(QStringLiteral("shutterAngle"), *args.shutter_angle);
    if (args.motion_blur_quality) {
        const char *quality = "auto";
        switch (*args.motion_blur_quality) {
        case MotionBlurQualityArg::low:
            quality = "low";
            break;
        case MotionBlurQualityArg::high:
            quality = "high";
            break;
        case MotionBlurQualityArg::automatic:
            break;
        }
        patch.insert(QStringLiteral("motionBlurQuality"), QString::fromLatin1(quality));
    }
    if (patch.isEmpty())
        return err("bad_args", QStringLiteral("No transform fields"));
    const double at = args.at.value_or(-1.0);
    if (args.at && at < 0.0)
        return err("bad_args", QStringLiteral("at must be >= 0 timeline seconds"));
    if (const auto set = m_controller->mcp()->setClipCanvas(ref.track, ref.clip, patch, at); !set)
        return err("bad_args", set.error().isEmpty() ? QStringLiteral("Transform refused") : set.error());
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    QJsonObject extra;
    const QJsonArray parented = transformedBy(after.track);
    if (!parented.isEmpty())
        extra.insert(QStringLiteral("parented"), parented);
    if ((args.scene_tone_map || args.scene_exposure)
        && m_controller->mcp()->compactClip(after.track, after.clip).value(QStringLiteral("sceneLighting"))
               == QLatin1String("off")) {
        extra.insert(QStringLiteral("note"),
                     QStringLiteral("scene_tone_map and scene_exposure act only while scene lights reach the clip; "
                                    "its scene_lighting is off"));
    }
    return ok(clipFeedback(after, extra));
}

QJsonObject McpDispatcher::opResetTransform(const ResetTransformArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->resetClipTransform(ref.track, ref.clip);
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    QJsonObject extra;
    const QJsonArray parented = transformedBy(after.track);
    if (!parented.isEmpty())
        extra.insert(QStringLiteral("parented"), parented);
    return ok(clipFeedback(after, extra));
}

QJsonObject McpDispatcher::opFitClipToFrame(const FitClipToFrameArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->fitClipToFrame(ref.track, ref.clip, args.mode == FitFrameMode::fill))
        return err("bad_args", QStringLiteral("Cannot fit this clip: audio clip, or a source with no size"));
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    QJsonObject extra;
    const QJsonArray parented = transformedBy(after.track);
    if (!parented.isEmpty())
        extra.insert(QStringLiteral("parented"), parented);
    return ok(clipFeedback(after, extra));
}

QJsonObject McpDispatcher::opSeek(const SeekArgs &args)
{
    m_controller->setPlayheadSeconds(args.at);
    return ok({{QStringLiteral("at"), m_controller->playheadSeconds()}});
}

QJsonObject McpDispatcher::opPlay(const PlaybackNoArgs &)
{
    m_controller->setPlaying(true);
    return ok({{QStringLiteral("playing"), m_controller->playing()}});
}

QJsonObject McpDispatcher::opPause(const PlaybackNoArgs &)
{
    m_controller->setPlaying(false);
    return ok({{QStringLiteral("playing"), m_controller->playing()}});
}

QJsonObject McpDispatcher::opSetWorkArea(const SetWorkAreaArgs &args)
{
    if (!m_controller->mcp()->setWorkArea(args.in, args.out))
        return err("bad_args", QStringLiteral("out must be greater than in"));
    return ok({{QStringLiteral("work_in"), m_controller->workAreaInSeconds()},
               {QStringLiteral("work_out"), m_controller->workAreaOutSeconds()}});
}

QJsonObject McpDispatcher::opClearWorkArea(const PlaybackNoArgs &)
{
    m_controller->clearWorkArea();
    return ok({{QStringLiteral("cleared"), true}});
}

QString McpDispatcher::clipKind(const ClipRef &ref) const
{
    return m_controller->clipAt(ref.track, ref.clip).kind;
}

QJsonObject McpDispatcher::requireKind(const ClipRef &ref, const QStringList &kinds, const char *what) const
{
    const QString kind = clipKind(ref);
    if (kinds.contains(kind))
        return {};
    return err("type_mismatch", QStringLiteral("%1 needs a %2 clip; %3 is a %4 clip")
                                    .arg(QString::fromUtf8(what), kinds.join(QStringLiteral(" or ")), ref.id, kind));
}

QJsonObject McpDispatcher::opAddText(const AddTextArgs &args)
{
    QString text = args.text.value_or(QString());
    if (text.trimmed().isEmpty())
        text = QStringLiteral("Text");
    const QString preset = args.preset.value_or(QString());
    if (!preset.isEmpty() && !drift::textStyleForPresetId(preset)) {
        QStringList ids;
        for (const drift::TextPreset &p : drift::textPresets())
            ids.append(p.id);
        return unknownCatalogId("text preset", preset, nearestStrings(preset, ids, 3), "list_text_presets");
    }
    const double at = args.at.value_or(m_controller->playheadSeconds());
    const QSet<QString> before = clipIdSet(m_controller);
    const SnapOffGuard exactTime(m_controller);
    m_controller->addTextClip(text, at, preset);
    const QString newId = findNewClipId(before, clipIdSet(m_controller));
    if (newId.isEmpty())
        return err("bad_args", QStringLiteral("Text clip not added"));
    const QPair<int, int> loc = m_controller->mcp()->locateClip(newId);
    const ClipRef ref{loc.first, loc.second, newId};
    moveClipToRequested(ref, at);
    const ClipRef after = resolveClip(ClipRefArgs{.clip = newId, .track = {}, .index = {}});
    // Say where it actually went, as place_clip does: a lane of its own is found first, so a move
    // in time now only happens when nothing could be freed.
    const double placed = m_controller->mcp()->compactClip(after.track, after.clip)
                              .value(QStringLiteral("start")).toDouble();
    QJsonObject extra{{QStringLiteral("requested"), at}, {QStringLiteral("placed"), placed}};
    if (qAbs(placed - at) > 0.001)
        extra.insert(QStringLiteral("reason"), QStringLiteral("occupied"));
    return ok(clipFeedback(after, extra));
}

QJsonObject McpDispatcher::textureAssetError(const QVariantMap &layerPatch) const
{
    const QVariantMap texture = layerPatch.value(QStringLiteral("paint")).toMap().value(QStringLiteral("texture")).toMap();
    const QString id = texture.value(QStringLiteral("asset")).toString();
    if (id.isEmpty())
        return {};
    const drift::MediaAsset *asset = m_controller->project()->asset(id);
    if (!asset)
        return err("not_found", QStringLiteral("No bin asset %1; list_assets has the ids").arg(id));
    if (asset->kind != drift::MediaKind::Video && asset->kind != drift::MediaKind::Image)
        return err("bad_args", QStringLiteral("A texture asset must be a video or an image, %1 is %2")
                                   .arg(id, drift::mediaKindToString(asset->kind)));
    return {};
}

QJsonObject McpDispatcher::opSetText(const SetTextArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text"), QStringLiteral("subtitle")}, "set_text"); !wrong.isEmpty())
        return wrong;
    if (args.layoutMode) {
        if (const QJsonObject wrong = requireKind(ref, {QStringLiteral("text")}, "set_text"); !wrong.isEmpty())
            return wrong;
        if (drift::textLayoutModeToString(drift::textLayoutModeFromString(*args.layoutMode)) != *args.layoutMode)
            return err("bad_args", QStringLiteral("layoutMode must be autoSize, autoHeight or fixedBox"));
    }
    if (args.style) {
        const QVariantMap animation = args.style->value(QStringLiteral("animation")).toMap();
        for (const QString &which : {QStringLiteral("in"), QStringLiteral("out"), QStringLiteral("loop")}) {
            if (const QJsonObject locked = lockedTextAnimationError(ref, which, animation.value(which).toMap()); !locked.isEmpty())
                return locked;
        }
        for (const QString &key : {QStringLiteral("animIn"), QStringLiteral("animOut")}) {
            QVariantMap patch = args.style->value(key).toMap();
            QString which = key == QLatin1String("animIn") ? QStringLiteral("in") : QStringLiteral("out");
            if (patch.contains(QStringLiteral("kind"))) {
                bool isLoop = false;
                const QString kind = patch.take(QStringLiteral("kind")).toString();
                patch.insert(QStringLiteral("preset"), drift::legacyTextAnimationSlot(kind, 0, {}, {}, 0, {}, &isLoop).presetId);
                if (isLoop)
                    which = QStringLiteral("loop");
            }
            if (const QJsonObject locked = lockedTextAnimationError(ref, which, patch); !locked.isEmpty())
                return locked;
        }
    }
    if (args.text) {
        // A caption clip keeps its words in cues, not in textContent, so setClipTextContent drops
        // the write. The op still takes a subtitle clip for the style keys, hence the late check.
        if (clipKind(ref) != QLatin1String("text"))
            return err("type_mismatch", QStringLiteral("set_text cannot write the words of a %1 clip; "
                                                       "use upsert_subtitle_cue or set_subtitle_cues")
                                            .arg(clipKind(ref)));
        m_controller->setClipTextContent(ref.track, ref.clip, *args.text);
    }
    if (args.wordRoles) {
        QList<drift::KeyValueEntry> entries;
        for (auto it = args.wordRoles->constBegin(); it != args.wordRoles->constEnd(); ++it)
            entries.append({it.key(), it.value()});
        m_controller->setClipWordRoles(ref.track, ref.clip, entries);
    }
    if (args.style) {
        const QVariantMap &style = *args.style;
        if (const QJsonObject bad = textureAssetError(style.value(QStringLiteral("layer")).toMap()); !bad.isEmpty())
            return bad;
        for (const QVariant &layer : style.value(QStringLiteral("layers")).toList())
            if (const QJsonObject bad = textureAssetError(layer.toMap()); !bad.isEmpty())
                return bad;
        m_controller->patchTextStyle(ref.track, ref.clip, style);
    }
    if (args.layoutMode)
        m_controller->setTextLayoutMode(ref.track, ref.clip, *args.layoutMode);
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    return ok(clipFeedback(after));
}

QJsonObject McpDispatcher::opListEffects(const ListEffectsArgs &args) const
{
    return catalogListing(drift::json::toVariantList(m_controller->effectCatalog()), args, "effects", "effect", "list_effects");
}

QJsonObject McpDispatcher::opListAudioEffects(const ListAudioEffectsArgs &args) const
{
    return catalogListing(drift::json::toVariantList(m_controller->audioEffectCatalog()), args, "effects", "audio effect", "list_audio_effects");
}

QVariantList McpDispatcher::transitionCatalog() const
{
    QVariantList out;
    for (const TransitionKindView &kind : m_controller->transitionKinds()) {
        QVariantMap row = drift::json::toVariant(kind).toMap();
        row.insert(QStringLiteral("id"), row.value(QStringLiteral("kind")));
        out.append(row);
    }
    return out;
}

QJsonObject McpDispatcher::opListTransitions(const ListTransitionsArgs &args) const
{
    return catalogListing(transitionCatalog(), args, "transitions", "transition", "list_transitions");
}

QJsonObject McpDispatcher::opListAnimations(const ListAnimationsArgs &args) const
{
    const QString id = args.id.value_or(QString()).trimmed();
    const QString q = args.q.value_or(QString()).trimmed();
    const auto kind = forge::packageKind(QStringLiteral("animation"));
    QJsonArray rows;
    for (const AnimationPresetEntry &entry : animationCatalog()) {
        if (!entry.directions.contains(QLatin1String("in")) && !entry.directions.contains(QLatin1String("out")))
            continue;
        if (!id.isEmpty() && entry.meta.id != id)
            continue;
        if (!q.isEmpty() && !entry.meta.id.contains(q, Qt::CaseInsensitive)
            && !entry.meta.displayName.contains(q, Qt::CaseInsensitive)
            && !entry.meta.category.contains(q, Qt::CaseInsensitive))
            continue;
        QJsonObject row{{QStringLiteral("id"), entry.meta.id},
                        {QStringLiteral("displayName"), entry.meta.displayName},
                        {QStringLiteral("category"), entry.meta.category},
                        {QStringLiteral("directions"), QJsonArray::fromStringList(entry.directions)},
                        {QStringLiteral("defaultDurationMs"), entry.defaultDurationMs}};
        if (forge::isUserDir(*kind, entry.gpu.packageDir))
            row.insert(QStringLiteral("user"), true);
        rows.append(row);
    }
    if (!id.isEmpty() && rows.isEmpty())
        return err("not_found", QStringLiteral("No animation package with id \"%1\". Call list_animations").arg(id));
    return ok({{QStringLiteral("animations"), rows}, {QStringLiteral("n"), rows.size()}});
}

QJsonObject McpDispatcher::opAddEffect(const AddEffectArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString raw = args.effect;
    QStringList nearest;
    const QString effect = resolveCatalogId(raw, catalogIds(drift::json::toVariantList(m_controller->effectCatalog())), &nearest);
    if (effect.isEmpty())
        return unknownCatalogId("effect", raw, nearest, "list_effects");
    if (const auto fits = m_controller->effectFitsTrack(ref.track, effect); !fits)
        return err("bad_args", fits.error());
    const QString id = m_controller->mcp()->clipId(ref.track, ref.clip);
    const qsizetype before = m_controller->clipAt(ref.track, ref.clip).effects.size();
    m_controller->addEffect(ref.track, ref.clip, effect);
    const qsizetype after = m_controller->clipAt(ref.track, ref.clip).effects.size();
    if (after <= before)
        return err("not_found", QStringLiteral("Unknown effect id"));
    // effectIndex, not only index: clipFeedback overwrites index with the clip's own position.
    return ok(clipFeedback(ref, effectHost(id, false, {{QStringLiteral("effectIndex"), after - 1},
                                                 {QStringLiteral("effect"), effect}})));
}

QJsonObject McpDispatcher::opAddAdjustmentLayer(const AddAdjustmentLayerArgs &args)
{
    QString effect;
    if (args.effect) {
        QStringList nearest;
        effect = resolveCatalogId(*args.effect, catalogIds(drift::json::toVariantList(m_controller->effectCatalog())), &nearest);
        if (effect.isEmpty())
            return unknownCatalogId("effect", *args.effect, nearest, "list_effects");
        if (const auto fits = m_controller->effectFitsTrack(-1, effect); !fits)
            return err("bad_args", fits.error());
    }
    const double at = args.at.value_or(m_controller->playheadSeconds());
    const double dur = args.dur.value_or(drift::usToSeconds(drift::imageClipDurationUs()));
    if (args.track) {
        const QList<drift::Track> &tracks = m_controller->project()->tracks();
        if (*args.track < 0 || *args.track >= tracks.size() || !tracks.at(*args.track).isAdjustment()
            || tracks.at(*args.track).adjustmentScope != drift::AdjustmentScope::AllBelow)
            return err("bad_args", QStringLiteral("track %1 is not a standalone adjustment track").arg(*args.track));
        const drift::Track &track = tracks.at(*args.track);
        if (track.locked)
            return err("bad_args", QStringLiteral("Track %1 is locked").arg(*args.track));
        for (const drift::Clip &clip : track.clips) {
            if (drift::secondsToUs(at) < clip.timelineEnd() && drift::secondsToUs(at + dur) > clip.timelineStart)
                return err("bad_args", QStringLiteral("%1 is in the way on track %2").arg(clip.id).arg(*args.track));
        }
    }
    const QSet<QString> before = clipIdSet(m_controller);
    m_controller->addAdjustmentClipWithEffect(effect, args.track.value_or(-1), at, dur);
    const QString id = findNewClipId(before, clipIdSet(m_controller));
    if (id.isEmpty())
        return err("failed", QStringLiteral("Could not add the adjustment layer"));
    ClipRef ref = resolveClip(ClipRefArgs{.clip = id, .track = {}, .index = {}});
    moveClipToRequested(ref, at);
    ref = resolveClip(ClipRefArgs{.clip = id, .track = {}, .index = {}});
    if (args.name)
        m_controller->setClipName(ref.track, ref.clip, *args.name);
    QJsonObject extra;
    if (!effect.isEmpty())
        extra = {{QStringLiteral("effectIndex"), 0}, {QStringLiteral("effect"), effect}};
    return ok(clipFeedback(ref, extra));
}

QJsonObject McpDispatcher::opRemoveEffect(const RemoveEffectArgs &args)
{
    const ClipRefArgs clipArg{.clip = args.clip, .track = {}, .index = {}};
    const ClipRef ref = resolveClip(clipArg);
    if (!ref.valid())
        return clipRefError(clipArg);
    const int index = args.index;
    const int before = int(m_controller->clipAt(ref.track, ref.clip).effects.size());
    m_controller->removeEffect(ref.track, ref.clip, index);
    const int after = int(m_controller->clipAt(ref.track, ref.clip).effects.size());
    if (after >= before)
        return err("not_found", QStringLiteral("No such effect index"));
    return ok(clipFeedback(ref, {{QStringLiteral("removed"), index}}));
}

QJsonObject McpDispatcher::opCopyEffects(const CopyEffectsArgs &args)
{
    McpController *mcp = m_controller->mcp();
    const QString fromId = args.from.trimmed();
    const QPair<int, int> from = mcp->locateClip(fromId);
    if (fromId.isEmpty() || from.first < 0)
        return err("not_found", QStringLiteral("Unknown source clip %1").arg(fromId));
    // Each target once, in the order given: a repeated id would get the stack twice.
    QStringList targets;
    for (const QString &id : args.to) {
        if (!targets.contains(id.trimmed()))
            targets.append(id.trimmed());
    }
    if (targets.isEmpty())
        return err("bad_args", QStringLiteral("to needs at least one clip id"));
    // Everything checked before anything changes, so a bad target never leaves a half-done copy.
    for (const QString &id : std::as_const(targets)) {
        const QPair<int, int> at = mcp->locateClip(id);
        if (at.first < 0)
            return err("not_found", QStringLiteral("Unknown target clip %1").arg(id));
        if (id == fromId)
            return err("bad_args", QStringLiteral("A clip can't be its own target"));
        if (m_controller->project()->tracks().at(at.first).clips.at(at.second).type == drift::ClipType::Adjustment)
            return err("bad_args", QStringLiteral("%1 is an adjustment, not a clip; copy onto the clip it grades").arg(id));
    }
    const drift::EffectStackPreset stack = mcp->effectStackOf(from.first, from.second);
    if (stack.isEmpty())
        return err("not_found", QStringLiteral("Clip %1 has no effects to copy").arg(fromId));
    // The same check add_effect makes: some effects (face, depth, masks) can't live on a track.
    for (const QString &id : std::as_const(targets)) {
        const int track = mcp->locateClip(id).first;
        for (const drift::Effect &effect : stack.effects) {
            if (const auto fits = m_controller->effectFitsTrack(track, effect.catalogId); !fits)
                return err("bad_args", QStringLiteral("%1 can't take %2: %3").arg(id, effect.catalogId, fits.error()));
        }
    }

    const auto counts = [&](const QString &id) {
        const QPair<int, int> at = mcp->locateClip(id);
        const ClipView clip = m_controller->clipAt(at.first, at.second);
        return qMakePair(int(clip.effects.size()), int(clip.audioEffects.size()));
    };
    // One undo step for all targets. Each is located again by id: applying a stack can add an
    // effect lane, which shifts the track indices after it.
    QJsonArray results;
    mcp->beginBatch();
    for (const QString &id : std::as_const(targets)) {
        const QPair<int, int> before = counts(id);
        const QPair<int, int> at = mcp->locateClip(id);
        mcp->appendEffectStack(at.first, at.second, stack);
        const QPair<int, int> after = counts(id);
        // What actually landed: audio effects only go onto clips that have audio, and a clip
        // kind that can't hold video effects takes none.
        results.append(QJsonObject{{QStringLiteral("id"), id},
                                   {QStringLiteral("effects"), after.first - before.first},
                                   {QStringLiteral("audioEffects"), after.second - before.second}});
    }
    mcp->endBatch(QStringLiteral("Copy effects"), true);

    // Copied effects whose addon isn't installed are carried over but won't show; say which,
    // resolved the way the paste itself resolves ids, and only for the halves that landed.
    bool videoLanded = false;
    bool audioLanded = false;
    for (const QJsonValue &r : std::as_const(results)) {
        videoLanded |= r.toObject().value(QStringLiteral("effects")).toInt() > 0;
        audioLanded |= r.toObject().value(QStringLiteral("audioEffects")).toInt() > 0;
    }
    QStringList missing;
    if (videoLanded) {
        for (const drift::Effect &effect : stack.effects)
            if (!effect.catalogId.isEmpty() && !effectDefForId(effect.catalogId) && !missing.contains(effect.catalogId))
                missing.append(effect.catalogId);
    }
    if (audioLanded) {
        for (const drift::Effect &effect : stack.audioEffects)
            if (!effect.catalogId.isEmpty() && !audioEffectDefForId(effect.catalogId) && !missing.contains(effect.catalogId))
                missing.append(effect.catalogId);
    }
    if (!missing.isEmpty()) {
        // endBatch's finishEdit cleared the warning applyEffectStack raised; raise it again.
        mcp->warn(QStringLiteral("Copied effects include %1, which isn't installed — open Extras to install it.")
                      .arg(missing.join(QStringLiteral(", "))));
    }
    QJsonObject reply{{QStringLiteral("from"), fromId}, {QStringLiteral("to"), results}};
    if (!missing.isEmpty())
        reply.insert(QStringLiteral("not_installed"), QJsonArray::fromStringList(missing));
    return ok(reply);
}

QJsonObject McpDispatcher::opRemoveAllEffects(const RemoveAllEffectsArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    // An effect host id (what add_effect reports as host) stands for the clip it is pinned to,
    // and is itself among what gets deleted, so the reply is about the clip.
    const drift::Clip &target = m_controller->project()->tracks().at(ref.track).clips.at(ref.clip);
    if (target.type == drift::ClipType::Adjustment && target.linkedClipId.isEmpty())
        return err("type_mismatch", QStringLiteral("A free adjustment is not a clip's effect stack; "
                                                   "use delete_clip to remove it"));
    const QString clipId = target.type == drift::ClipType::Adjustment && !target.linkedClipId.isEmpty()
                               ? target.linkedClipId
                               : ref.id;
    const int removed = m_controller->removeAllEffects(ref.track, ref.clip,
                                                       args.masks.value_or(false));
    // Removing a lane can shift track indices; report the clip where it is now.
    const QPair<int, int> loc = m_controller->mcp()->locateClip(clipId);
    return ok(clipFeedback({loc.first, loc.second, clipId}, {{QStringLiteral("removed"), removed}}));
}

QJsonObject McpDispatcher::opSetEffectParam(const SetEffectParamArgs &args)
{
    const ClipRefArgs clipArg{.clip = args.clip, .track = {}, .index = {}};
    const ClipRef ref = resolveClip(clipArg);
    if (!ref.valid())
        return clipRefError(clipArg);
    const int index = args.index;
    const QString key = args.key;
    // A string value is a clip id for a "clip" param (depth.occlude's target); "" is automatic.
    const bool set = std::holds_alternative<QString>(args.value)
                         ? m_controller->setEffectClipParam(ref.track, ref.clip, index, key,
                                                            std::get<QString>(args.value))
                         : m_controller->setEffectParam(ref.track, ref.clip, index, key,
                                                        std::get<double>(args.value));
    if (!set) {
        return err("not_found",
                   QStringLiteral("no parameter '%1' on effect %2 — check the stack index in "
                                  "inspect({clips:true, detail:true}) and the parameter names in "
                                  "list_effects({id})")
                       .arg(key)
                       .arg(index));
    }
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opAddAudioEffect(const AddAudioEffectArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString raw = args.effect;
    QStringList nearest;
    const QString effect = resolveCatalogId(raw, catalogIds(drift::json::toVariantList(m_controller->audioEffectCatalog())), &nearest);
    if (effect.isEmpty())
        return unknownCatalogId("audio effect", raw, nearest, "list_audio_effects");
    const QString id = m_controller->mcp()->clipId(ref.track, ref.clip);
    const int before =
        int(m_controller->clipAt(ref.track, ref.clip).audioEffects.size());
    m_controller->addAudioEffect(ref.track, ref.clip, effect);
    const int after =
        int(m_controller->clipAt(ref.track, ref.clip).audioEffects.size());
    if (after <= before)
        return err("not_found", QStringLiteral("Unknown audio effect id"));
    return ok(clipFeedback(ref, effectHost(id, true, {{QStringLiteral("effectIndex"), after - 1},
                                                 {QStringLiteral("effect"), effect}})));
}

// Effects live on an adjustment clip that hosts the target clip's stack (the app creates one on
// its own lane the first time). Every effect op still addresses the original clip, but the
// agent sees a new track and clip in inspect, so say where the stack went.
QJsonObject McpDispatcher::effectHost(const QString &clipId, bool audio, QJsonObject extra) const
{
    const auto [hostTrack, hostClip] = m_controller->mcp()->effectHostOf(clipId, audio);
    const QString hostId = m_controller->mcp()->clipId(hostTrack, hostClip);
    if (!hostId.isEmpty() && hostId != clipId) {
        extra.insert(QStringLiteral("host"),
                     QJsonObject{{QStringLiteral("track"), hostTrack},
                                 {QStringLiteral("index"), hostClip},
                                 {QStringLiteral("clip"), hostId},
                                 {QStringLiteral("kind"), QStringLiteral("adjustment")}});
    }
    return extra;
}

QJsonObject McpDispatcher::opRemoveAudioEffect(const RemoveAudioEffectArgs &args)
{
    const ClipRefArgs clipArg{.clip = args.clip, .track = {}, .index = {}};
    const ClipRef ref = resolveClip(clipArg);
    if (!ref.valid())
        return clipRefError(clipArg);
    const int index = args.index;
    const int before =
        int(m_controller->clipAt(ref.track, ref.clip).audioEffects.size());
    m_controller->removeAudioEffect(ref.track, ref.clip, index);
    const int after =
        int(m_controller->clipAt(ref.track, ref.clip).audioEffects.size());
    if (after >= before)
        return err("not_found", QStringLiteral("No such audio effect index"));
    return ok(clipFeedback(ref, {{QStringLiteral("removed"), index}}));
}

QJsonObject McpDispatcher::opSetAudioEffectParam(const SetAudioEffectParamArgs &args)
{
    const ClipRefArgs clipArg{.clip = args.clip, .track = {}, .index = {}};
    const ClipRef ref = resolveClip(clipArg);
    if (!ref.valid())
        return clipRefError(clipArg);
    const int index = args.index;
    const QString key = args.key;
    if (!m_controller->setAudioEffectParam(ref.track, ref.clip, index, key, args.value)) {
        return err("not_found",
                   QStringLiteral("no parameter '%1' on audio effect %2 — check the stack index in "
                                  "inspect({clips:true, detail:true}) and the parameter names in "
                                  "list_audio_effects({id})")
                       .arg(key)
                       .arg(index));
    }
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opApplyAudioEffectPreset(const ApplyAudioEffectPresetArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->applyAudioEffectPreset(ref.track, ref.clip, args.effect_index, args.preset.trimmed())) {
        return err("not_found",
                   QStringLiteral("no audio effect %1 with preset '%2' — presets are listed in "
                                  "list_audio_effects({id}) and the stack index in inspect({clips:true, detail:true})")
                       .arg(args.effect_index)
                       .arg(args.preset));
    }
    return ok(clipFeedback(ref, {{QStringLiteral("preset"), args.preset.trimmed()}}));
}

QJsonObject McpDispatcher::opAssistEqualizer(const AssistEqualizerArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const bool mud = args.goal == QLatin1String("reduce_mud");
    if (!mud && args.goal != QLatin1String("add_clarity"))
        return err("bad_args", QStringLiteral("goal is reduce_mud or add_clarity"));
    QJsonObject reply = m_controller->mcp()->assistEqualizer(
        ref.track, ref.clip, args.effect_index, mud ? drift::EqHelp::ReduceMud : drift::EqHelp::AddClarity);
    return reply.value(QStringLiteral("ok")).toBool() ? ok(clipFeedback(ref, reply)) : reply;
}

QJsonObject McpDispatcher::opSyncAudioEffectTempo(const SyncAudioEffectTempoArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!m_controller->beatsAvailable()) {
        return err("bad_args", QStringLiteral("no beats detected yet — run detect_beats first"));
    }
    if (!m_controller->setAudioEffectTempoSync(ref.track, ref.clip, args.effect_index, args.key, args.division)) {
        return err("bad_args",
                   QStringLiteral("'%1' is not a tempoSync parameter of audio effect %2, or '%3' is not a "
                                  "division like 1/4, 1/8, 1/8d, 1/8t")
                       .arg(args.key)
                       .arg(args.effect_index)
                       .arg(args.division));
    }
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opSetAudioChain(const SetAudioChainArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (!args.bypass && !args.ring && !args.swap_ab)
        return err("bad_args", QStringLiteral("pass bypass, ring or swap_ab"));
    bool done = true;
    if (args.bypass)
        done = m_controller->setAudioEffectsBypassed(ref.track, ref.clip, *args.bypass) && done;
    if (args.ring)
        done = m_controller->setAudioEffectsRing(ref.track, ref.clip, *args.ring) && done;
    if (args.swap_ab && *args.swap_ab)
        done = m_controller->swapAudioChainSlot(ref.track, ref.clip) && done;
    if (!done)
        return err("not_found", QStringLiteral("this clip has no audio effects — add_audio_effect first"));
    return ok(clipFeedback(ref));
}

QJsonObject McpDispatcher::opSaveAudioChain(const SaveAudioChainArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString label = args.label.trimmed();
    if (label.isEmpty())
        return err("bad_args", QStringLiteral("label required"));
    const QString id = m_controller->saveAudioChainAsPreset(ref.track, ref.clip, label);
    if (id.isEmpty())
        return err("bad_args", QStringLiteral("this clip has no audio effects to save"));
    return ok({{QStringLiteral("id"), id}, {QStringLiteral("label"), label}});
}

QJsonObject McpDispatcher::opApplyAudioChain(const ApplyAudioChainArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString preset = args.preset.trimmed();
    if (!m_controller->applyAudioChainPreset(ref.track, ref.clip, preset)) {
        return err("not_found",
                   QStringLiteral("no saved chain '%1' with audio effects; see list_user_effect_presets").arg(preset));
    }
    return ok(clipFeedback(ref, {{QStringLiteral("preset"), preset}}));
}

QJsonObject McpDispatcher::opAddTransition(const AddTransitionArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString raw = args.kind.value_or(QString()).trimmed();
    QString kind = QStringLiteral("crossfade");
    if (!raw.isEmpty()) {
        QStringList nearest;
        kind = resolveCatalogId(raw, catalogIds(transitionCatalog()), &nearest);
        if (kind.isEmpty())
            return unknownCatalogId("transition", raw, nearest, "list_transitions");
    }
    const double defaultDuration = m_controller->preferences()->transitionDurationSeconds();
    const double duration = args.duration.value_or(defaultDuration);
    if (m_controller->project()->tracks().at(ref.track).type == drift::TrackType::Audio) {
        bool audible = false;
        for (const TransitionKindView &k : m_controller->transitionKindsForTrack(ref.track))
            audible = audible || k.kind == kind;
        if (!audible)
            return err("bad_args", QStringLiteral("%1 has no sound; audio tracks take crossfade or dip").arg(kind));
    }
    const bool linkedAudio = args.linked_audio.value_or(true);
    m_controller->addTransition(ref.track, ref.clip, kind, duration, linkedAudio);
    const TransitionView tr = m_controller->transitionBetweenClips(ref.track, ref.clip);
    if (tr.id.isEmpty())
        return err("bad_args", QStringLiteral("No neighbour clip for a transition"));
    return ok({{QStringLiteral("id"), tr.id},
               {QStringLiteral("kind"), tr.kind},
               {QStringLiteral("dur"), tr.duration},
               {QStringLiteral("track"), ref.track}});
}

QJsonObject McpDispatcher::opRemoveTransition(const RemoveTransitionArgs &args)
{
    const int track = args.track;
    const QString id = args.id;
    if (id.isEmpty())
        return err("bad_args", QStringLiteral("track and id required"));
    m_controller->removeTransition(track, id);
    return ok({{QStringLiteral("removed"), id}});
}

QJsonObject McpDispatcher::opSetProjectSetup(const SetProjectSetupArgs &args)
{
    const int width = args.width;
    const int height = args.height;
    const int fps = args.fps;
    if (width <= 0 || height <= 0 || fps <= 0)
        return err("bad_args", QStringLiteral("width, height, fps required"));
    m_controller->projectFile()->setProjectSetup(width, height, fps);
    // The agent has decided the canvas, which is the question the layout chooser asks — mark it
    // answered so the chooser closes (or never opens) instead of waiting on the user.
    m_controller->markProjectLayoutChosen();
    return ok({{QStringLiteral("w"), width},
               {QStringLiteral("h"), height},
               {QStringLiteral("fps"), fps}});
}

QJsonObject McpDispatcher::opSetBackground(const SetBackgroundArgs &args)
{
    if (!args.kind && !args.color && !args.blurStrength && !args.blurScalePercent)
        return err("bad_args", QStringLiteral("At least one of kind, color, blurStrength, blurScalePercent required"));
    drift::ProjectBackground background = m_controller->projectFile()->background();
    if (args.kind) {
        switch (*args.kind) {
        case BackgroundMode::color:
            background.kind = QStringLiteral("color");
            break;
        case BackgroundMode::blur:
            background.kind = QStringLiteral("blur");
            break;
        case BackgroundMode::transparent:
            background.kind = QStringLiteral("transparent");
            break;
        }
    }
    if (args.color)
        background.color = *args.color;
    if (args.blurStrength)
        background.blurStrength = *args.blurStrength;
    if (args.blurScalePercent)
        background.blurScalePercent = *args.blurScalePercent;
    m_controller->projectFile()->setBackground(background);
    return ok(drift::json::toObject(m_controller->projectFile()->background()));
}

QJsonObject McpDispatcher::opSetMetadata(const SetMetadataArgs &args)
{
    const drift::ProjectMetadata current = m_controller->projectFile()->projectMetadata();
    const QString title = args.title.value_or(current.title);
    const QString author = args.author.value_or(current.author);
    const QString description = args.description.value_or(current.description);
    m_controller->projectFile()->setProjectMetadata(title, author, description);
    return ok({{QStringLiteral("title"), title},
               {QStringLiteral("author"), author},
               {QStringLiteral("description"), description}});
}

QJsonObject McpDispatcher::opSaveProject(const SaveProjectArgs &args)
{
    const bool saveAs = args.saveAs.value_or(false);
    QString path = args.path.value_or(QString());
    if (path.isEmpty() && !saveAs)
        path = m_controller->projectFile()->currentProjectPath();
    if (path.isEmpty())
        return err("bad_args",
                   saveAs ? QStringLiteral("path required with saveAs — it names the copy")
                          : QStringLiteral("path required — project has never been saved"));
    const QFileInfo info(path);
    if (!info.absoluteDir().exists() && !QDir().mkpath(info.absolutePath()))
        return err("bad_args", QStringLiteral("Could not create parent folder"));
    // Save As onto the open project would be a plain Save that also re-ids and renames it, which
    // is the opposite of what the caller asked for.
    if (saveAs && info.absoluteFilePath() == QFileInfo(m_controller->projectFile()->currentProjectPath()).absoluteFilePath())
        return err("bad_args", QStringLiteral("saveAs path is the open project — pick another"));
    if (saveAs)
        m_controller->projectFile()->saveProjectAs(QUrl::fromLocalFile(path));
    else
        m_controller->projectFile()->saveProject(QUrl::fromLocalFile(path));
    ProjectFileController *project = m_controller->projectFile();
    project->waitForSave();
    if (!project->lastSaveOk())
        return err("save_failed", project->lastSaveError());
    QJsonObject result{{QStringLiteral("path"), path}};
    if (project->lastSaveDroppedHistory())
        result.insert(QStringLiteral("history_dropped"), true);
    return ok(result);
}

QJsonObject McpDispatcher::opQuitInstance(const QuitInstanceArgs &args)
{
    ProjectFileController *project = m_controller->projectFile();
    // Never the user's own editor: only an instance an agent launched is the agent's to end,
    // whichever transport the request came in on.
    if (!project->isolatedSession()) {
        return err("not_isolated",
                   QStringLiteral("Only an instance started by launch_instance can be closed this way"));
    }
    if (project->packaging() || project->projectLoadPending())
        return err("busy", QStringLiteral("A save or load is still running; try again once it finishes"));
    if (project->hasUnsavedChanges()) {
        if (!args.discard.value_or(false)) {
            return err("unsaved_changes",
                       QStringLiteral("The project has unsaved changes: save_project first, or pass "
                                      "discard:true to lose them"));
        }
        // The discard is authorized here, so nothing downstream may ask again: where quitting
        // closes the windows first, the editor's close handler would otherwise stop at its
        // unsaved-changes prompt with nobody there to answer it.
        project->discardUnsavedChanges();
    }
    // Deferred so this reply is written before the server shuts down with the application.
    QTimer::singleShot(250, qApp, &QCoreApplication::quit);
    return ok({{QStringLiteral("quitting"), true}});
}

QJsonObject McpDispatcher::opListExportOptions(const ProjectNoArgs &) const
{
    QJsonArray scales;
    for (const drift::ExportScaleOption &opt : m_controller->exportScaleOptions()) {
        scales.append(QJsonObject{
            {QStringLiteral("id"), opt.id},
            {QStringLiteral("w"), opt.width},
            {QStringLiteral("h"), opt.height},
        });
    }
    QJsonArray fps;
    for (const drift::ExportFrameRateOption &opt : m_controller->exportFrameRateOptions()) {
        fps.append(QJsonObject{{QStringLiteral("id"), opt.id}});
    }
    return ok({
        {QStringLiteral("scales"), scales},
        {QStringLiteral("fps"), fps},
        {QStringLiteral("video"), compactAvailableCodecs(m_controller->exportVideoCodecs())},
        {QStringLiteral("audio"), compactAvailableCodecs(m_controller->exportAudioCodecs())},
        {QStringLiteral("gif"), m_controller->exportGifAvailable()},
        {QStringLiteral("folder"), m_controller->lastExportFolder()},
    });
}

// export_video / export_with_preset: the bake mode (default fresh) and what it reuses in the range.
// GIF and audio-only exports never read bakes, so they get no bakes_reused.
QJsonObject McpDispatcher::bakeReuseReply(const QString &mode, const drift::ExportOptions &options) const
{
    if (options.audioOnly || options.gifExport)
        return {{QStringLiteral("bakes"), mode}};
    BakeController::ExportBakeUse use;
    if (mode != QLatin1String("none")) {
        m_controller->bakes()->refreshStale();
        use = m_controller->bakes()->exportBakeUse(
            mode == QLatin1String("all"), m_controller->exportReviewSpans(),
            options.startUs, options.endUs, options.targetHeight);
    }
    return {{QStringLiteral("bakes"), mode},
            {QStringLiteral("bakes_reused"), QJsonObject{{QStringLiteral("n"), use.reused},
                                                         {QStringLiteral("stale"), use.stale},
                                                         {QStringLiteral("stale_skipped"), use.staleSkipped}}}};
}

QJsonObject McpDispatcher::opExportVideo(const ExportVideoArgs &args)
{
    if (m_controller->exportInProgress() || m_controller->imageExportInProgress())
        return err("export_busy", QStringLiteral("Export already in progress"));

    QString path = localExportPath(args.path);
    if (path.isEmpty())
        return err("bad_args", QStringLiteral("path required"));

    drift::ExportOptions options = mergedExportSettings(m_controller);
    if (const auto patched = applyExportPatch(m_controller, options, args); !patched)
        return err("bad_args", patched.error());
    const QString bakeMode = bakeModeName(args.bakes.value_or(BakeMode::fresh));

    const QJsonObject compact = compactExportSettings(m_controller, options);
    const QString suffix = compact.value(QStringLiteral("suffix")).toString();
    QFileInfo info(path);
    if (info.isDir() || path.endsWith(QLatin1Char('/')) || path.endsWith(QLatin1Char('\\'))) {
        const QString name = m_controller->projectFile()->projectName().isEmpty()
                                 ? QStringLiteral("export")
                                 : m_controller->projectFile()->projectName();
        path = QDir(path).filePath(name + QLatin1Char('.') + suffix);
        info.setFile(path);
    } else if (info.suffix().isEmpty() && !suffix.isEmpty()) {
        path += QLatin1Char('.') + suffix;
        info.setFile(path);
    }

    const QString folder = info.absolutePath();
    if (!folder.isEmpty() && !QDir().mkpath(folder))
        return err("bad_args", QStringLiteral("Could not create output folder"));

    if (m_controller->exportNeedsSceneCode(options))
        return err("untrusted_scene_code", Exporter::sceneCodeMessage());

    // A refused export reports failure synchronously, from inside exportWithSettings.
    bool finished = false;
    bool success = false;
    const auto conn = QObject::connect(m_controller, &AppController::exportFinished, m_controller, [&](bool ok) {
        finished = true; // clazy:exclude=lambda-in-connect (disconnected before return)
        success = ok; // clazy:exclude=lambda-in-connect
    });

    // Remember what the agent chose in the agent's own store, so the export dialog still
    // offers the user what they last picked themselves.
    m_controller->mcp()->rememberExportSettings(options);
    drift::ExportOptions run = options;
    run.bakes = bakeMode;
    // Counted before the export starts, while the project is still the one it will render.
    const QJsonObject reuse = bakeReuseReply(bakeMode, run);
    m_controller->setExportRequestedByAgent(true);
    m_controller->exportWithSettings(QUrl::fromLocalFile(info.absoluteFilePath()), run,
                                     /*rememberChoice=*/false);
    m_controller->setExportRequestedByAgent(false);

    QObject::disconnect(conn);
    if (finished && !success)
        return err("export_failed", m_controller->lastMessage());
    QJsonObject started{{QStringLiteral("started"), true},
                        {QStringLiteral("path"), info.absoluteFilePath()},
                        {QStringLiteral("busy"), m_controller->exportInProgress()}};
    if (const QString url = workspace::fileUrl(info.absoluteFilePath()); !url.isEmpty())
        started.insert(QStringLiteral("url"), url);
    for (auto it = reuse.begin(); it != reuse.end(); ++it)
        started.insert(it.key(), it.value());
    return ok(started);
}

QJsonObject McpDispatcher::opQueueChapterExports(const QueueChapterExportsArgs &args)
{
    const QString dirPath = localExportPath(args.output_dir);
    if (dirPath.isEmpty())
        return err("bad_args", QStringLiteral("output_dir required"));

    const QString target = args.target.value_or(QueueTarget::local) == QueueTarget::farm
                               ? QStringLiteral("farm")
                               : QStringLiteral("local");

    const bool hold = args.hold.value_or(false);

    drift::ExportOptions options = mergedExportSettings(m_controller);
    if (const auto patched = applyExportPatch(m_controller, options, args); !patched)
        return err("bad_args", patched.error());

    if (!chapterQueueHook())
        return err("unsupported", QStringLiteral("Render queue is not available in this process"));

    const QString absDir = QFileInfo(dirPath).absoluteFilePath();
    const ChapterQueueResult res = chapterQueueHook()(QUrl::fromLocalFile(absDir), options, target, hold);
    if (!res.error.isEmpty())
        return err("queue_failed", res.error);

    return ok({{QStringLiteral("queued"), int(res.jobIds.size())},
               {QStringLiteral("job_ids"), QJsonArray::fromStringList(res.jobIds)},
               {QStringLiteral("output_dir"), absDir}});
}

// Waits for background work to settle, or for the timeout, keeping the event loop going so the
// UI and other MCP calls are served meanwhile (as import_media's probe wait does). Polled every
// 50 ms: background work signals completion in a dozen different ways. Idle has to hold on two
// polls in a row, since some work (filmstrips, waveforms) is only asked for on the next repaint.
QJsonObject McpDispatcher::opWaitIdle(const WaitIdleArgs &args)
{
    QStringList kinds;
    const QStringList &known = McpController::backgroundKinds();
    for (const QString &kind : args.kinds.value_or(std::vector<QString>())) {
        if (!known.contains(kind))
            return err("bad_args", QStringLiteral("Unknown kind '%1'; kinds: %2").arg(kind, known.join(QStringLiteral(", "))));
        kinds.append(kind);
    }
    const qint64 timeoutMs = qint64(qBound(0.0, args.timeout.value_or(30.0), 600.0) * 1000.0);
    QElapsedTimer elapsed;
    elapsed.start();
    QStringList suspended;
    QJsonObject busy = m_controller->mcp()->backgroundWork(kinds, &suspended);
    // Access already on its way off: don't hold the call that it waits for.
    bool quitting = m_controller->mcp()->transportChangePending();
    QEventLoop loop;
    QTimer tick;
    tick.setSingleShot(true);
    QObject::connect(&tick, &QTimer::timeout, &loop, &QEventLoop::quit);
    const auto stop = [&] {
        quitting = true;
        loop.quit();
    };
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, &loop, stop);
    // Access being turned off waits for this call to return.
    QObject::connect(m_controller->mcp(), &McpController::transportStopping, &loop, stop);
    bool idleOnce = false;
    while (!quitting && elapsed.elapsed() < timeoutMs) {
        if (busy.isEmpty() && idleOnce)
            break;
        idleOnce = busy.isEmpty();
        tick.start(int(qBound(qint64(0), timeoutMs - elapsed.elapsed(), qint64(50))));
        // Non-zero once the application is shutting down: its loops no longer wait.
        if (loop.exec() != 0)
            quitting = true;
        suspended.clear();
        busy = m_controller->mcp()->backgroundWork(kinds, &suspended);
    }
    QJsonObject reply{{QStringLiteral("idle"), busy.isEmpty()},
                      {QStringLiteral("waited"), double(elapsed.elapsed()) / 1000.0}};
    if (!busy.isEmpty())
        reply.insert(QStringLiteral("busy"), busy);
    if (!suspended.isEmpty())
        reply.insert(QStringLiteral("suspended"), QJsonArray::fromStringList(suspended));
    return ok(reply);
}

QJsonObject McpDispatcher::opValidateProject(const ValidateProjectArgs &args)
{
    return ok(healthReportJson(m_controller->bin()->validateProject(args.limit.value_or(200))));
}

QJsonObject McpDispatcher::opExportStatus(const ProjectNoArgs &) const
{
    return ok({
        {QStringLiteral("busy"), m_controller->exportInProgress()},
        {QStringLiteral("progress"), m_controller->exportProgress()},
        {QStringLiteral("message"), m_controller->lastMessage()},
    });
}

QJsonArray McpDispatcher::speedPointsToJson(const QList<drift::SpeedPoint> &points)
{
    QJsonArray out;
    for (const drift::SpeedPoint &point : points)
        out.append(drift::json::toObject(point));
    return out;
}

QList<drift::SpeedPoint> McpDispatcher::speedPointsFromArgs(const QList<SpeedPointArgs> &points)
{
    QList<drift::SpeedPoint> out;
    for (const SpeedPointArgs &entry : points) {
        drift::SpeedPoint point;
        point.pos = entry.pos.value_or(0.0);
        point.speed = entry.speed.value_or(1.0);
        point.inDx = entry.inDx.value_or(0.0);
        point.inDy = entry.inDy.value_or(0.0);
        point.outDx = entry.outDx.value_or(0.0);
        point.outDy = entry.outDy.value_or(0.0);
        point.corner = entry.corner.value_or(false);
        out.append(point);
    }
    return out;
}

QJsonObject McpDispatcher::opListAnimatedProperties(const ListAnimatedPropertiesArgs &args) const
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QStringList props = m_controller->clipAnimatedProperties(ref.track, ref.clip);
    QJsonArray list;
    for (const QString &prop : props)
        list.append(prop);
    return ok({{QStringLiteral("props"), list}});
}

QJsonObject McpDispatcher::opListKeyframes(const ListKeyframesArgs &args) const
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString prop = args.prop.trimmed();
    if (prop.isEmpty())
        return err("bad_args", QStringLiteral("prop required"));
    const QList<drift::KeyframePointView> keys = m_controller->clipKeyframes(ref.track, ref.clip, prop);
    QJsonArray points;
    for (qsizetype i = 0; i < keys.size(); ++i) {
        const drift::KeyframePointView &key = keys.at(i);
        QJsonObject point{
            {QStringLiteral("seconds"), key.seconds},
            {QStringLiteral("value"), key.value},
            {QStringLiteral("inDx"), key.inDx},
            {QStringLiteral("inDy"), key.inDy},
            {QStringLiteral("outDx"), key.outDx},
            {QStringLiteral("outDy"), key.outDy},
            {QStringLiteral("corner"), key.corner},
            {QStringLiteral("hold"), key.hold},
            {QStringLiteral("easing"), key.easing},
            {QStringLiteral("custom"), key.custom},
        };
        if (i + 1 < keys.size()) {
            const drift::KeyframeSegmentEasing segment =
                m_controller->keyframeSegmentEasing(ref.track, ref.clip, prop, key.seconds);
            point.insert(QStringLiteral("segmentEasing"),
                         segment.presetId.isEmpty() ? QJsonValue(drift::easingSpecFromView(segment.spec).toJson())
                                                    : QJsonValue(segment.presetId));
        }
        points.append(point);
    }
    const bool enabled = m_controller->clipPropertyKeyframesEnabled(ref.track, ref.clip, prop);
    return ok({{QStringLiteral("prop"), prop}, {QStringLiteral("enabled"), enabled}, {QStringLiteral("keys"), points}});
}

QJsonObject McpDispatcher::opSetKeyframe(const SetKeyframeArgs &args)
{
    const PositionLinkGuard unlinked(m_controller, false);
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString prop = args.prop.trimmed();
    if (prop.isEmpty())
        return err("bad_args", QStringLiteral("prop required"));
    if (!m_controller->setClipKeyframe(ref.track, ref.clip, prop, args.at, args.value)) {
        return err("bad_args", QStringLiteral("%1 has no property \"%2\"; the spellings are in the set_keyframe schema")
                                   .arg(ref.id, prop));
    }
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    return ok(clipFeedback(after, {{QStringLiteral("prop"), prop}, {QStringLiteral("at"), args.at}}));
}

QJsonObject McpDispatcher::opSetKeyframes(const SetKeyframesArgs &args)
{
    const PositionLinkGuard unlinked(m_controller, false);
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (args.keys.isEmpty())
        return err("bad_args", QStringLiteral("keys required: {prop: [[seconds, value], ...]}"));
    const QString interpolation = args.interpolation ? toName(*args.interpolation) : QString();

    QList<AppController::KeyframeBatch> batches;
    for (auto it = args.keys.constBegin(); it != args.keys.constEnd(); ++it) {
        if (it.value().isEmpty())
            return err("bad_args", QStringLiteral("keys.%1 must be a non-empty array of [seconds, value] or {at, value}").arg(it.key()));
        AppController::KeyframeBatch batch;
        batch.prop = it.key().trimmed();
        for (const KeyframeEntry &entry : it.value()) {
            if (const auto *pair = std::get_if<std::array<double, 2>>(&entry))
                batch.keys.append(QPointF((*pair)[0], (*pair)[1]));
            else
                batch.keys.append(QPointF(std::get<KeyframeAtValue>(entry).at, std::get<KeyframeAtValue>(entry).value));
        }
        batches.append(batch);
    }

    // Replacing is the default: the caller describes the whole curve, and keys left over from an
    // earlier one would bend it.
    const QString bad = m_controller->setClipKeyframes(ref.track, ref.clip, batches, args.replace.value_or(true),
                                                       interpolation);
    if (!bad.isEmpty()) {
        return err("bad_args", QStringLiteral("%1 has no property \"%2\"; the spellings are in the set_keyframe schema")
                                   .arg(ref.id, bad));
    }
    QJsonObject written;
    for (const AppController::KeyframeBatch &batch : batches)
        written.insert(batch.prop, int(batch.keys.size()));
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    return ok(clipFeedback(after, {{QStringLiteral("written"), written}}));
}

QJsonObject McpDispatcher::opSeekKeyframe(const SeekKeyframeArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const double at = m_controller->keyframes()->adjacentKeyTime(
        ref.track, ref.clip, args.direction == KeyframeDirection::next);
    if (at >= 0)
        m_controller->setPlayheadSeconds(at);
    return ok({{QStringLiteral("moved"), at >= 0}, {QStringLiteral("at"), m_controller->playheadSeconds()}});
}

QJsonObject McpDispatcher::opInsertKeyframes(const KeyframesAtArgs &args)
{
    return keyframesAt(args, true);
}

QJsonObject McpDispatcher::opDeleteKeyframes(const KeyframesAtArgs &args)
{
    return keyframesAt(args, false);
}

QJsonObject McpDispatcher::keyframesAt(const KeyframesAtArgs &args, bool insert)
{
    const PositionLinkGuard unlinked(m_controller, false);
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    KeyframeController *keys = m_controller->keyframes();
    QStringList props;
    if (args.props) {
        const QStringList keyable = keys->keyableProps(ref.track, ref.clip);
        for (const QString &raw : *args.props) {
            const QString prop = raw.trimmed();
            if (!keyable.contains(prop)) {
                return err("bad_args", QStringLiteral("%1 has no property \"%2\"; the spellings are in the set_keyframe schema")
                                           .arg(ref.id, prop));
            }
            props.append(prop);
        }
    } else {
        props = keys->transformKeyProps(ref.track, ref.clip);
    }
    if (props.isEmpty())
        return err("bad_args", QStringLiteral("%1 has no transform properties to key; pass props").arg(ref.id));
    const double at = args.at.value_or(m_controller->playheadSeconds());
    const bool changed = insert ? keys->addKeysAt(ref.track, ref.clip, props, at)
                                : keys->removeKeysAt(ref.track, ref.clip, props, at);
    return ok({{QStringLiteral("at"), at},
               {QStringLiteral("props"), QJsonArray::fromStringList(props)},
               {QStringLiteral("changed"), changed}});
}

QJsonObject McpDispatcher::opOffsetKeyframes(const OffsetKeyframesArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (args.deltas.isEmpty())
        return err("bad_args", QStringLiteral("deltas required: {prop: delta, ...}"));
    KeyframeController *keys = m_controller->keyframes();
    const QStringList keyable = keys->keyableProps(ref.track, ref.clip);
    QVariantMap deltas;
    QStringList changed;
    for (auto it = args.deltas.constBegin(); it != args.deltas.constEnd(); ++it) {
        const QString prop = it.key().trimmed();
        if (!keyable.contains(prop)) {
            return err("bad_args", QStringLiteral("%1 has no property \"%2\"; the spellings are in the set_keyframe schema")
                                       .arg(ref.id, prop));
        }
        deltas.insert(prop, it.value());
        if (!m_controller->clipKeyframes(ref.track, ref.clip, prop).isEmpty())
            changed.append(prop);
    }
    m_controller->offsetClipKeyframes(ref.track, ref.clip, deltas);
    return ok({{QStringLiteral("changed"), QJsonArray::fromStringList(changed)}});
}

QJsonObject McpDispatcher::opRemoveKeyframe(const RemoveKeyframeArgs &args)
{
    const PositionLinkGuard unlinked(m_controller, false);
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString prop = args.prop.trimmed();
    if (prop.isEmpty())
        return err("bad_args", QStringLiteral("prop required"));
    if (m_controller->clipKeyframes(ref.track, ref.clip, prop).isEmpty())
        return err("not_found", QStringLiteral("%1 has no keyframes on \"%2\"").arg(ref.id, prop));
    if (!m_controller->removeClipKeyframe(ref.track, ref.clip, prop, args.at))
        return err("not_found", QStringLiteral("%1 has no key within 1/120 s of %2 on \"%3\"")
                                    .arg(ref.id).arg(args.at).arg(prop));
    return ok({{QStringLiteral("prop"), prop}});
}

QJsonObject McpDispatcher::opSetKeyframeInterpolation(const SetKeyframeInterpolationArgs &args)
{
    const PositionLinkGuard unlinked(m_controller, false);
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString prop = args.prop.trimmed();
    if (prop.isEmpty())
        return err("bad_args", QStringLiteral("prop required"));
    if (m_controller->clipKeyframes(ref.track, ref.clip, prop).isEmpty())
        return err("not_found", QStringLiteral("%1 has no keyframes on \"%2\"").arg(ref.id, prop));
    const QString mode = toName(args.mode);
    if (args.mode == KeyframeInterpolation::smooth) {
        if (!m_controller->setKeyframeSmooth(ref.track, ref.clip, prop, args.at, false))
            return err("not_found", QStringLiteral("%1 has no key near %2 on \"%3\"").arg(ref.id).arg(args.at).arg(prop));
        return ok({{QStringLiteral("prop"), prop}, {QStringLiteral("at"), args.at}, {QStringLiteral("mode"), mode}});
    }
    m_controller->setKeyframeEasingAt(ref.track, ref.clip, prop, args.at, mode);
    return ok({{QStringLiteral("prop"), prop}, {QStringLiteral("at"), args.at}, {QStringLiteral("mode"), mode}});
}

QJsonObject McpDispatcher::opSetKeyframeTangents(const SetKeyframeTangentsArgs &args)
{
    const PositionLinkGuard linkGuard(m_controller, args.linked.value_or(false));
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString prop = args.prop.trimmed();
    if (prop.isEmpty())
        return err("bad_args", QStringLiteral("prop required"));
    if (m_controller->clipKeyframes(ref.track, ref.clip, prop).isEmpty())
        return err("not_found", QStringLiteral("%1 has no keyframes on \"%2\"").arg(ref.id, prop));
    m_controller->setKeyframeTangents(ref.track, ref.clip, prop, args.at, args.inDx.value_or(0), args.inDy.value_or(0),
                                      args.outDx.value_or(0), args.outDy.value_or(0), args.corner.value_or(false));
    return ok({{QStringLiteral("prop"), prop}, {QStringLiteral("at"), args.at}});
}

QJsonObject McpDispatcher::opListEasingPresets(const KeyframesNoArgs &) const
{
    QJsonArray presets;
    for (const drift::EasingPresetView &preset : m_controller->easingPresets()) {
        presets.append(QJsonObject{{QStringLiteral("id"), preset.id},
                                   {QStringLiteral("label"), preset.label},
                                   {QStringLiteral("family"), preset.family},
                                   {QStringLiteral("user"), preset.user},
                                   {QStringLiteral("spec"), drift::easingSpecFromView(preset.spec).toJson()}});
    }
    return ok({{QStringLiteral("presets"), presets}});
}

QJsonObject McpDispatcher::opSetKeyframeEasing(const SetKeyframeEasingArgs &args)
{
    const PositionLinkGuard unlinked(m_controller, false);
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString prop = args.prop.trimmed();
    const bool all = args.all.value_or(false);
    if (prop.isEmpty() || (!all && !args.at))
        return err("bad_args", QStringLiteral("prop and at required (or all:true)"));
    const QList<drift::KeyframePointView> keys = m_controller->clipKeyframes(ref.track, ref.clip, prop);
    if (keys.isEmpty())
        return err("not_found", QStringLiteral("%1 has no keyframes on \"%2\"").arg(ref.id, prop));

    const int shapes = int(args.preset.has_value()) + int(args.bezier.has_value()) + int(args.fn.has_value());
    if (args.smooth.value_or(false)) {
        if (shapes != 0)
            return err("bad_args", QStringLiteral("smooth cannot be combined with preset, bezier, or fn"));
        const double at = all ? keys.first().seconds : args.at.value_or(0);
        if (!m_controller->setKeyframeSmooth(ref.track, ref.clip, prop, at, all))
            return err("not_found", QStringLiteral("%1 has no key near %2 on \"%3\"").arg(ref.id).arg(at).arg(prop));
        return ok({{QStringLiteral("prop"), prop}, {QStringLiteral("smooth"), true}, {QStringLiteral("all"), all}});
    }
    if (shapes != 1)
        return err("bad_args", QStringLiteral("give exactly one of preset, bezier, fn, or smooth:true"));

    drift::EasingSpec spec;
    if (args.preset) {
        const QString id = args.preset->trimmed();
        if (const drift::EasingPreset *builtin = drift::findBuiltinEasingPreset(id)) {
            spec = builtin->spec;
        } else if (const std::optional<drift::UserEasingPreset> user = drift::EasingPresetStore::instance().find(id)) {
            spec = user->spec;
        } else {
            return err("bad_args", QStringLiteral("unknown easing preset \"%1\"; list_easing_presets lists the ids").arg(id));
        }
    } else if (args.bezier) {
        const std::vector<double> &points = *args.bezier;
        if (points.size() != 4)
            return err("bad_args", QStringLiteral("bezier needs four numbers: x1, y1, x2, y2"));
        const double x1 = points[0];
        const double x2 = points[2];
        if (x1 < 0.0 || x1 > 1.0 || x2 < 0.0 || x2 > 1.0)
            return err("bad_args", QStringLiteral("bezier x values must be in 0..1"));
        spec.kind = drift::EasingSpec::Kind::Bezier;
        spec.x1 = x1;
        spec.y1 = points[1];
        spec.x2 = x2;
        spec.y2 = points[3];
    } else {
        spec.kind = drift::EasingSpec::Kind::Function;
        switch (*args.fn) {
        case KeyframeEasingFn::elasticIn:
            spec.fn = drift::EasingFn::ElasticIn;
            break;
        case KeyframeEasingFn::elasticOut:
            spec.fn = drift::EasingFn::ElasticOut;
            break;
        case KeyframeEasingFn::elasticInOut:
            spec.fn = drift::EasingFn::ElasticInOut;
            break;
        case KeyframeEasingFn::bounceIn:
            spec.fn = drift::EasingFn::BounceIn;
            break;
        case KeyframeEasingFn::bounceOut:
            spec.fn = drift::EasingFn::BounceOut;
            break;
        case KeyframeEasingFn::bounceInOut:
            spec.fn = drift::EasingFn::BounceInOut;
            break;
        }
        spec.amplitude = args.amplitude.value_or(1.0);
        spec.period = args.period.value_or(0.3);
    }

    const drift::EasingSpecView specView = drift::easingSpecToView(spec);
    if (all) {
        m_controller->applyEasingToAllSegments(ref.track, ref.clip, prop, specView);
        // Every segment but the last key's got the curve, so there is no single `at` to report.
        // Reading one back would also misreport it: a segment between two equal values stores no
        // vertical tangent, so it reads as y1 0 however it was set.
        return ok({{QStringLiteral("prop"), prop},
                   {QStringLiteral("all"), true},
                   {QStringLiteral("segments"), int(keys.size()) - 1},
                   {QStringLiteral("presetId"), args.preset.value_or(QString()).trimmed()},
                   {QStringLiteral("spec"), spec.toJson()}});
    }

    const double shown = args.at.value_or(0);
    if (m_controller->keyframeSegmentEasing(ref.track, ref.clip, prop, shown).spec.kind.isEmpty())
        return err("not_found", QStringLiteral("%1 has no key near %2 on \"%3\"").arg(ref.id).arg(shown).arg(prop));
    m_controller->setKeyframeSegmentEasing(ref.track, ref.clip, prop, shown, specView);

    const drift::KeyframeSegmentEasing after = m_controller->keyframeSegmentEasing(ref.track, ref.clip, prop, shown);
    return ok({{QStringLiteral("prop"), prop},
               {QStringLiteral("at"), shown},
               {QStringLiteral("presetId"), after.presetId},
               {QStringLiteral("spec"), after.spec.kind.isEmpty() ? QJsonObject()
                                                                  : drift::easingSpecFromView(after.spec).toJson()}});
}

QJsonObject McpDispatcher::opSetKeyframeHold(const SetKeyframeHoldArgs &args)
{
    const PositionLinkGuard unlinked(m_controller, false);
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString prop = args.prop.trimmed();
    if (prop.isEmpty())
        return err("bad_args", QStringLiteral("prop required"));
    if (m_controller->clipKeyframes(ref.track, ref.clip, prop).isEmpty())
        return err("not_found", QStringLiteral("%1 has no keyframes on \"%2\"").arg(ref.id, prop));
    m_controller->setKeyframeHold(ref.track, ref.clip, prop, args.at, args.hold);
    return ok({{QStringLiteral("prop"), prop}});
}

QJsonObject McpDispatcher::opSetPropertyKeyframesEnabled(const SetPropertyKeyframesEnabledArgs &args)
{
    const PositionLinkGuard unlinked(m_controller, false);
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    const QString prop = args.prop.trimmed();
    if (prop.isEmpty())
        return err("bad_args", QStringLiteral("prop required"));
    m_controller->setClipPropertyKeyframesEnabled(ref.track, ref.clip, prop, args.enabled);
    return ok({{QStringLiteral("prop"), prop},
               {QStringLiteral("enabled"),
                m_controller->clipPropertyKeyframesEnabled(ref.track, ref.clip, prop)}});
}

QJsonObject McpDispatcher::opListSpeedCurve(const ListSpeedCurveArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (m_controller->speedCurve()->active())
        m_controller->speedCurve()->end();
    m_controller->speedCurve()->begin(ref.track, ref.clip, true);
    if (!m_controller->speedCurve()->active())
        return err("bad_args", QStringLiteral("Clip cannot use a speed curve"));
    const bool hasCurve = m_controller->clipAt(ref.track, ref.clip).hasSpeedCurve;
    const QJsonArray points = speedPointsToJson(m_controller->speedCurve()->points());
    const double retimed = m_controller->speedCurve()->retimedDuration();
    m_controller->speedCurve()->end();
    return ok({{QStringLiteral("hasCurve"), hasCurve},
               {QStringLiteral("points"), points},
               {QStringLiteral("retimedDuration"), retimed}});
}

QJsonObject McpDispatcher::opSetSpeedCurve(const SetSpeedCurveArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (args.points.size() < 2)
        return err("bad_args", QStringLiteral("points needs at least two entries"));
    if (m_controller->speedCurve()->active())
        m_controller->speedCurve()->end();
    m_controller->speedCurve()->begin(ref.track, ref.clip, true);
    if (!m_controller->speedCurve()->active())
        return err("bad_args", QStringLiteral("Clip cannot use a speed curve"));
    m_controller->speedCurve()->setPoints(speedPointsFromArgs(args.points));
    m_controller->speedCurve()->apply();
    const int track = m_controller->selectedTrack();
    const int clip = m_controller->selectedClip();
    const QString newId = m_controller->mcp()->clipId(track, clip);
    m_controller->speedCurve()->end();
    if (newId.isEmpty())
        return err("bad_args", QStringLiteral("Speed curve was not applied"));
    return ok({{QStringLiteral("id"), newId},
               {QStringLiteral("track"), track},
               {QStringLiteral("index"), clip},
               {QStringLiteral("retimedDuration"), m_controller->clipAt(track, clip).duration}});
}

QJsonObject McpDispatcher::opClearSpeedCurve(const ClearSpeedCurveArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    m_controller->clearClipSpeedCurve(ref.track, ref.clip);
    const ClipRef after = resolveClip(ClipRefArgs{.clip = ref.id, .track = {}, .index = {}});
    return ok(clipFeedback(after));
}

QJsonObject McpDispatcher::opGetUiPreferences(const UiNoArgs &) const
{
    return ok({
        {QStringLiteral("theme"),
         QJsonObject{{QStringLiteral("overridden"), m_controller->preferences()->darkModeOverridden()},
                     {QStringLiteral("dark"), m_controller->preferences()->darkModePreferred()}}},
        {QStringLiteral("autoKey"), m_controller->recordKeyframes()},
        {QStringLiteral("mediaGrid"), m_controller->mediaGridMode()},
        {QStringLiteral("reopenLastProject"), m_controller->preferences()->reopenLastProject()},
        {QStringLiteral("agentNotifications"), m_controller->preferences()->agentNotifications()},
        {QStringLiteral("proxySuggestion"), m_controller->preferences()->proxySuggestion()},
        {QStringLiteral("useProxies"), m_controller->playback()->useProxies()},
        {QStringLiteral("proxySize"), m_controller->playback()->proxySize()},
        {QStringLiteral("proxyLocation"), m_controller->preferences()->proxyLocation()},
        {QStringLiteral("proxyFolder"), m_controller->preferences()->proxyFolder()},
        {QStringLiteral("audioScrubbing"), m_controller->playback()->audioScrubbing()},
    });
}

QJsonObject McpDispatcher::opSetTheme(const SetThemeArgs &args)
{
    m_controller->preferences()->setDarkModePreference(args.dark);
    return ok({
        {QStringLiteral("overridden"), m_controller->preferences()->darkModeOverridden()},
        {QStringLiteral("dark"), m_controller->preferences()->darkModePreferred()},
    });
}

QJsonObject McpDispatcher::opListShortcuts(const ListShortcutsArgs &args) const
{
    const QString q = args.q.value_or(QString()).trimmed();
    QJsonArray actions;
    for (const drift::KeymapAction &action : m_controller->actions()) {
        if (!q.isEmpty() && !action.id.contains(q, Qt::CaseInsensitive) && !action.label.contains(q, Qt::CaseInsensitive)
            && !action.shortcuts.join(QLatin1Char(' ')).contains(q, Qt::CaseInsensitive))
            continue;
        actions.append(QJsonObject{
            {QStringLiteral("id"), action.id},
            {QStringLiteral("label"), action.label},
            {QStringLiteral("shortcut"), action.shortcut},
            {QStringLiteral("shortcuts"), QJsonArray::fromStringList(action.shortcuts)},
            {QStringLiteral("category"), action.category},
            {QStringLiteral("scope"), action.scope},
        });
    }
    QJsonArray presets;
    for (const drift::KeymapPreset &preset : m_controller->keymap()->presets())
        presets.append(drift::json::toObject(preset));
    return ok({{QStringLiteral("actions"), actions},
               {QStringLiteral("n"), actions.size()},
               {QStringLiteral("preset"), m_controller->keymap()->presetId()},
               {QStringLiteral("presets"), presets}});
}

QJsonObject McpDispatcher::opSetShortcut(const SetShortcutArgs &args)
{
    const QString action = args.action.trimmed();
    if (action.isEmpty())
        return err("bad_args", QStringLiteral("action required"));
    if (m_controller->keymap()->scopeOf(action).isEmpty())
        return err("bad_args", QStringLiteral("unknown action: %1").arg(action));
    QStringList keys;
    if (const auto *list = std::get_if<std::vector<QString>>(&args.keys))
        keys = QStringList(list->begin(), list->end());
    else
        keys << std::get<QString>(args.keys);
    keys.removeAll(QString());
    for (const QString &key : std::as_const(keys)) {
        if (drift::Keymap::normalizeChord(key).isEmpty())
            return err("bad_args", QStringLiteral("not a valid key sequence: %1").arg(key));
    }
    const QString conflict = m_controller->keymap()->setBindings(action, keys);
    if (!conflict.isEmpty())
        return err("conflict", conflict);
    return ok({{QStringLiteral("action"), action},
               {QStringLiteral("keys"), QJsonArray::fromStringList(m_controller->keymap()->bindings(action))}});
}

QJsonObject McpDispatcher::opResetShortcuts(const ResetShortcutsArgs &args)
{
    const QString preset = args.preset.value_or(QString()).trimmed();
    if (preset.isEmpty()) {
        m_controller->resetShortcuts();
    } else {
        if (!drift::keymap::findPreset(preset))
            return err("bad_args", QStringLiteral("unknown preset: %1").arg(preset));
        m_controller->keymap()->setPreset(preset, args.keep_overrides.value_or(false));
    }
    return ok({{QStringLiteral("reset"), true}, {QStringLiteral("preset"), m_controller->keymap()->presetId()}});
}

} // namespace drift::mcp

