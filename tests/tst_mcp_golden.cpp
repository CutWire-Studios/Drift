#include <QtTest>

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <memory>

#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/mcp/McpController.h"
#include "app/mcp/tools/McpDispatcher.h"
#include "app/online/addons/AddonManager.h"
#include "app/online/assets/DriftAssetStore.h"
#include "app/online/assets/SfxLibrary.h"
#include "app/online/downloads/DownloadCenter.h"
#include "app/online/marketplace/CommunityInstaller.h"
#include "app/online/marketplace/MarketInstallRouter.h"
#include "app/online/marketplace/MarketplaceManifest.h"
#include "app/online/marketplace/StockInstaller.h"
#include "app/editor/ProjectFileController.h"
#include "core/project/Project.h"
#include "core/project/SaveFileJson.h"

// MCP replies pinned byte for byte. Each golden is the compact JSON of one reply (or one part of
// one) on a fixed project, in tests/data/mcp-golden/<name>.json. A change to a producer that
// alters a golden changes what agents see; when that is intended, delete the file and record it
// again with DRIFT_WRITE_GOLDENS=1 (which only writes files that are missing).

namespace {

const QString kGoldenDir = QStringLiteral(DRIFT_TEST_DATA_DIR "/mcp-golden");
const QString kTestData = QStringLiteral(DRIFT_TEST_DATA_DIR);

QByteArray compact(const QJsonValue &value)
{
    if (value.isArray())
        return QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact);
    return QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
}

QString dump(const QJsonObject &o)
{
    return QString::fromUtf8(compact(o));
}

// A reply made on a fresh project, with its generated ids numbered in order of appearance and the
// test data and temporary directories given fixed names.
QJsonValue scrubbed(const QJsonValue &value, const QString &tmp = {})
{
    QString json = QString::fromUtf8(compact(value));
    static const QRegularExpression uuid(
        QStringLiteral("[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}"));
    QHash<QString, QString> ids;
    for (auto match = uuid.globalMatch(json); match.hasNext();) {
        const QString id = match.next().captured();
        if (!ids.contains(id))
            ids.insert(id, QStringLiteral("id-%1").arg(ids.size() + 1));
    }
    for (auto it = ids.constBegin(); it != ids.constEnd(); ++it)
        json.replace(it.key(), it.value());
    static const QRegularExpression layerId(QStringLiteral("\"(l[0-9a-f]{6})\""));
    QHash<QString, QString> layers;
    for (auto match = layerId.globalMatch(json); match.hasNext();) {
        const QString id = match.next().captured(1);
        if (!layers.contains(id))
            layers.insert(id, QStringLiteral("layer-%1").arg(layers.size() + 1));
    }
    for (auto it = layers.constBegin(); it != layers.constEnd(); ++it)
        json.replace(QLatin1Char('"') + it.key() + QLatin1Char('"'), QLatin1Char('"') + it.value() + QLatin1Char('"'));
    if (!tmp.isEmpty())
        json.replace(tmp, QStringLiteral("/drift-golden/tmp"));
    json.replace(kTestData, QStringLiteral("/drift-golden/data"));
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    return doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
}

// The verbose inspect row of one clip.
QJsonObject verboseRow(drift::mcp::McpDispatcher &d, const QString &id)
{
    const QJsonObject reply = d.inspect({{QStringLiteral("clip"), id}, {QStringLiteral("verbose"), true}});
    return reply.value(QStringLiteral("tracks")).toArray().at(0).toObject().value(QStringLiteral("items")).toArray().at(0).toObject();
}

} // namespace

// The project every golden reads: a clip of most kinds, video effects, masks, keyframes, transitions,
// bookmarks and a second timeline. It is built through the same ops an agent would use, then saved,
// given readable ids in place of the generated UUIDs, stripped of machine paths and loaded back,
// so every run sees the same document. Clip ids are "clip-<name>"; adjustments pinned to a clip
// are "<clip id>-<kind>". Add new content at the end of a timeline or on a new track so existing
// goldens keep their track indexes.
class GoldenFixture
{
public:
    GoldenFixture() : state(&library), dispatcher(&state) {}

    // Empty on success, else what failed.
    QString build();

    QString clipId(const QString &name) const { return QStringLiteral("clip-") + name; }

    AssetLibrary library;
    AppController state;
    drift::mcp::McpDispatcher dispatcher;

private:
    QJsonObject call(const QString &op, const QJsonObject &args = {});
    void name(const QString &generatedId, const QString &readable) { m_names.insert(generatedId, readable); }
    QString addMediaClip(const QString &clipName, drift::ClipType type, drift::MediaKind kind, int track,
                         double at, double dur);
    void addFreeAdjustment(drift::AdjustmentKind kind, int track);
    QString normalizeAndReload();

    QTemporaryDir m_tmp;
    QHash<QString, QString> m_names;
    QString m_error;
};

QJsonObject GoldenFixture::call(const QString &op, const QJsonObject &args)
{
    const QJsonObject reply = dispatcher.applyOne(op, args);
    if (m_error.isEmpty() && !reply.value(QStringLiteral("ok")).toBool(true))
        m_error = op + QStringLiteral(": ") + dump(reply);
    if (m_error.isEmpty() && reply.contains(QStringLiteral("error")))
        m_error = op + QStringLiteral(": ") + dump(reply);
    return reply;
}

QString GoldenFixture::addMediaClip(const QString &clipName, drift::ClipType type, drift::MediaKind kind,
                                    int track, double at, double dur)
{
    drift::MediaAsset asset;
    asset.id = QStringLiteral("asset-") + clipName;
    asset.name = clipName;
    asset.kind = kind;
    asset.path = QStringLiteral("/drift-golden/media/") + clipName
                 + (kind == drift::MediaKind::Audio ? QStringLiteral(".wav")
                    : kind == drift::MediaKind::Image ? QStringLiteral(".png")
                                                      : QStringLiteral(".mp4"));
    asset.durationUs = drift::secondsToUs(kind == drift::MediaKind::Image ? 0.0 : 20.0);
    if (kind != drift::MediaKind::Audio) {
        asset.width = 1920;
        asset.height = 1080;
    }
    if (kind == drift::MediaKind::Video)
        asset.fps = 30.0;
    if (kind != drift::MediaKind::Image) {
        asset.sampleRate = 48000;
        asset.channels = 2;
    }
    state.project()->addAsset(asset);

    drift::Clip clip;
    clip.id = clipId(clipName);
    clip.name = clipName;
    clip.type = type;
    clip.assetId = asset.id;
    clip.path = asset.path;
    clip.timelineStart = drift::secondsToUs(at);
    clip.timelineDuration = drift::secondsToUs(dur);
    clip.srcOut = clip.timelineDuration;
    state.project()->tracks()[track].clips.append(clip);
    return clip.id;
}

// An adjustment on its own track (scope: everything below), not pinned to a clip.
void GoldenFixture::addFreeAdjustment(drift::AdjustmentKind kind, int track)
{
    drift::Track &lane = state.project()->tracks()[track];
    lane.type = drift::TrackType::Adjustment;
    lane.adjustmentScope = drift::AdjustmentScope::AllBelow;
    drift::Clip clip;
    clip.id = QStringLiteral("clip-adjustment-") + drift::adjustmentKindToString(kind);
    clip.name = clip.id;
    clip.type = drift::ClipType::Adjustment;
    clip.adjustmentKind = kind;
    clip.timelineDuration = drift::secondsToUs(6.0);
    clip.srcOut = clip.timelineDuration;
    lane.clips.append(clip);
}

QString GoldenFixture::build()
{
    if (!m_tmp.isValid())
        return QStringLiteral("no temporary directory");

    // Media clips, free adjustments and the vector clip are written directly (no file to probe, and
    // no Skia needed); everything else goes through ops. Only what every build has goes in, so the
    // goldens are the same everywhere. Left out: procedural (no package ships with the build), pdf
    // (its row reports whether the PDFium addon is installed and a thumbnail path in the user's
    // cache) and audio effects (their rows carry the package's absolute thumbnail path).
    drift::Project &project = *state.project();
    project.tracks().clear();
    for (int i = 0; i < 8; ++i)
        project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    project.tracks()[6].type = drift::TrackType::Audio;
    addFreeAdjustment(drift::AdjustmentKind::VideoEffects, 0);
    addFreeAdjustment(drift::AdjustmentKind::AudioEffects, 1);
    addFreeAdjustment(drift::AdjustmentKind::Mask, 2);
    {
        drift::Clip vector;
        vector.id = clipId(QStringLiteral("vector"));
        vector.name = QStringLiteral("vector");
        vector.type = drift::ClipType::Vector;
        vector.vector.kind = drift::VectorKind::Svg;
        vector.vector.path = QStringLiteral("/drift-golden/media/vector.svg");
        vector.vector.width = 400;
        vector.vector.height = 300;
        vector.timelineStart = drift::secondsToUs(3.0);
        vector.timelineDuration = drift::secondsToUs(5.0);
        vector.srcOut = vector.timelineDuration;
        vector.frameW = 400;
        vector.frameH = 300;
        project.tracks()[3].clips.append(vector);
    }
    const QString video = addMediaClip(QStringLiteral("video"), drift::ClipType::Video, drift::MediaKind::Video, 4, 0.0, 5.0);
    addMediaClip(QStringLiteral("video-next"), drift::ClipType::Video, drift::MediaKind::Video, 4, 5.0, 5.0);
    addMediaClip(QStringLiteral("image"), drift::ClipType::Image, drift::MediaKind::Image, 5, 0.0, 4.0);
    addMediaClip(QStringLiteral("audio"), drift::ClipType::Audio, drift::MediaKind::Audio, 6, 0.0, 8.0);
    addMediaClip(QStringLiteral("composite-a"), drift::ClipType::Image, drift::MediaKind::Image, 7, 0.0, 3.0);
    addMediaClip(QStringLiteral("composite-b"), drift::ClipType::Image, drift::MediaKind::Image, 7, 3.0, 3.0);
    project.ensureTrackIds();

    // Video: an effect, a mask and transform keyframes; a transition to the next clip.
    call(QStringLiteral("add_effect"), {{QStringLiteral("clip"), video}, {QStringLiteral("effect"), QStringLiteral("adjust.brightness")}});
    call(QStringLiteral("set_effect_param"), {{QStringLiteral("clip"), video}, {QStringLiteral("index"), 0},
                                              {QStringLiteral("key"), QStringLiteral("brightness")}, {QStringLiteral("value"), 0.2}});
    call(QStringLiteral("set_mask"), {{QStringLiteral("clip"), video},
                                      {QStringLiteral("mask"), QJsonObject{{QStringLiteral("shape"), QStringLiteral("ellipse")},
                                                                           {QStringLiteral("w"), 0.5},
                                                                           {QStringLiteral("h"), 0.4},
                                                                           {QStringLiteral("feather"), 12.0}}}});
    call(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), video}, {QStringLiteral("prop"), QStringLiteral("positionX")},
                                          {QStringLiteral("at"), 0.0}, {QStringLiteral("value"), 600.0}});
    call(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), video}, {QStringLiteral("prop"), QStringLiteral("positionX")},
                                          {QStringLiteral("at"), 2.0}, {QStringLiteral("value"), 1300.0}});
    call(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), video}, {QStringLiteral("prop"), QStringLiteral("opacity")},
                                          {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 0.5}});
    const QJsonObject transition = call(QStringLiteral("add_transition"), {{QStringLiteral("clip"), video},
                                                                           {QStringLiteral("kind"), QStringLiteral("crossfade")},
                                                                           {QStringLiteral("duration"), 1.0}});
    name(transition.value(QStringLiteral("id")).toString(), QStringLiteral("transition-video"));

    // Text with style, an extra layer and an animation.
    const QJsonObject text = call(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("Golden Title")}, {QStringLiteral("at"), 1.0}});
    const QString textId = text.value(QStringLiteral("id")).toString();
    name(textId, clipId(QStringLiteral("text")));
    call(QStringLiteral("set_text"), {{QStringLiteral("clip"), textId},
                                      {QStringLiteral("style"), QJsonObject{{QStringLiteral("pixelSize"), 96},
                                                                            {QStringLiteral("italic"), true}}}});
    call(QStringLiteral("add_text_layer"), {{QStringLiteral("clip"), textId}, {QStringLiteral("kind"), QStringLiteral("shadow")}});
    const QJsonArray textAnimations = call(QStringLiteral("list_text_animations")).value(QStringLiteral("presets")).toArray();
    if (textAnimations.isEmpty())
        return QStringLiteral("no builtin text animation presets");
    call(QStringLiteral("set_text_animation"), {{QStringLiteral("clip"), textId}, {QStringLiteral("which"), QStringLiteral("in")},
                                                {QStringLiteral("preset"), textAnimations.at(0).toObject().value(QStringLiteral("id")).toString()}});

    // Subtitle with cues.
    const QString subtitleId = call(QStringLiteral("add_subtitle_clip"), {{QStringLiteral("at"), 0.0}}).value(QStringLiteral("id")).toString();
    name(subtitleId, clipId(QStringLiteral("subtitle")));
    call(QStringLiteral("set_subtitle_cues"),
         {{QStringLiteral("clip"), subtitleId},
          {QStringLiteral("cues"), QJsonArray{QJsonObject{{QStringLiteral("start"), 0.5}, {QStringLiteral("end"), 2.0}, {QStringLiteral("text"), QStringLiteral("First line")}},
                                              QJsonObject{{QStringLiteral("start"), 2.5}, {QStringLiteral("end"), 4.0}, {QStringLiteral("text"), QStringLiteral("Second line")}}}}});

    // Shape with an extra layer.
    const QJsonArray shapes = call(QStringLiteral("list_shapes")).value(QStringLiteral("shapes")).toArray();
    if (shapes.isEmpty())
        return QStringLiteral("no builtin shapes");
    const QString shapeId = call(QStringLiteral("add_shape"), {{QStringLiteral("shape"), shapes.at(0).toObject().value(QStringLiteral("id")).toString()},
                                                               {QStringLiteral("at"), 2.0}})
                                .value(QStringLiteral("id")).toString();
    name(shapeId, clipId(QStringLiteral("shape")));
    call(QStringLiteral("add_shape_layer"), {{QStringLiteral("clip"), shapeId}, {QStringLiteral("kind"), QStringLiteral("glow")}});

    // A .glb loads with the built-in glTF reader; no addon involved (tst_mcp relies on the same).
    const QJsonObject model = call(QStringLiteral("add_model3d"), {{QStringLiteral("path"), kTestData + QStringLiteral("/cube.glb")},
                                                                   {QStringLiteral("at"), 4.0}});
    name(model.value(QStringLiteral("id")).toString(), clipId(QStringLiteral("model3d")));

    const QString generatorId = call(QStringLiteral("add_generator"), {{QStringLiteral("id"), QStringLiteral("gen.solid")},
                                                                      {QStringLiteral("at"), 7.0},
                                                                      {QStringLiteral("seed"), 7}})
                                    .value(QStringLiteral("id")).toString();
    name(generatorId, clipId(QStringLiteral("generator")));

    // The free mask adjustment gets its shape; then a transform layer and a camera.
    call(QStringLiteral("set_mask"), {{QStringLiteral("clip"), QStringLiteral("clip-adjustment-mask")},
                                      {QStringLiteral("mask"), QJsonObject{{QStringLiteral("shape"), QStringLiteral("rectangle")},
                                                                           {QStringLiteral("roundness"), 0.25}}}});
    const QJsonObject transform = call(QStringLiteral("make_transform_layer"), {{QStringLiteral("clips"), QJsonArray{clipId(QStringLiteral("image"))}},
                                                                               {QStringLiteral("name"), QStringLiteral("Group")}});
    name(transform.value(QStringLiteral("clip")).toString(), QStringLiteral("clip-adjustment-transform"));
    const QJsonObject camera = call(QStringLiteral("add_camera"), {{QStringLiteral("name"), QStringLiteral("Camera")}});
    name(camera.value(QStringLiteral("clip")).toString(), QStringLiteral("clip-adjustment-camera"));

    // Composite from two clips, and a second, empty timeline.
    call(QStringLiteral("select_clips"), {{QStringLiteral("clips"), QJsonArray{clipId(QStringLiteral("composite-a")), clipId(QStringLiteral("composite-b"))}}});
    const QJsonObject composite = call(QStringLiteral("make_composite"));
    name(composite.value(QStringLiteral("clip")).toString(), clipId(QStringLiteral("composite")));
    name(composite.value(QStringLiteral("sequence")).toString(), QStringLiteral("sequence-composite"));
    name(composite.value(QStringLiteral("asset")).toString(), QStringLiteral("asset-composite"));
    const QJsonObject second = call(QStringLiteral("new_timeline"), {{QStringLiteral("name"), QStringLiteral("Second")}, {QStringLiteral("open"), false}});
    name(second.value(QStringLiteral("sequence")).toString(), QStringLiteral("sequence-second"));
    name(second.value(QStringLiteral("asset")).toString(), QStringLiteral("asset-second"));

    call(QStringLiteral("add_bookmark"), {{QStringLiteral("at"), 1.5}, {QStringLiteral("label"), QStringLiteral("Intro")}});
    call(QStringLiteral("add_bookmark"), {{QStringLiteral("at"), 6.25}, {QStringLiteral("label"), QStringLiteral("Cut")}});

    if (!m_error.isEmpty())
        return m_error;
    return normalizeAndReload();
}

// Saves the project with readable ids and without machine paths, and opens that file.
QString GoldenFixture::normalizeAndReload()
{
    const QList<drift::Track> &tracks = state.project()->tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        name(tracks.at(t).id, QStringLiteral("track-%1").arg(t));
        for (const drift::Clip &clip : tracks.at(t).clips) {
            if (clip.type != drift::ClipType::Adjustment || m_names.contains(clip.id))
                continue;
            const QString kind = drift::adjustmentKindToString(clip.adjustmentKind);
            name(clip.id, clip.linkedClipId.isEmpty() ? QStringLiteral("clip-adjustment-") + kind
                                                      : m_names.value(clip.linkedClipId, clip.linkedClipId) + QLatin1Char('-') + kind);
        }
    }

    QString json = QString::fromUtf8(QJsonDocument(state.project()->toJson()).toJson(QJsonDocument::Compact));
    for (auto it = m_names.constBegin(); it != m_names.constEnd(); ++it)
        if (!it.key().isEmpty())
            json.replace(it.key(), it.value());
    // Whatever generated id is left (inner clips of the composite, layers, sequence tracks) is
    // numbered in the order it appears in the saved document.
    static const QRegularExpression uuid(
        QStringLiteral("[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}"));
    QHash<QString, QString> rest;
    for (auto match = uuid.globalMatch(json); match.hasNext();) {
        const QString id = match.next().captured();
        if (!rest.contains(id))
            rest.insert(id, QStringLiteral("id-%1").arg(rest.size() + 1));
    }
    for (auto it = rest.constBegin(); it != rest.constEnd(); ++it)
        json.replace(it.key(), it.value());
    // Shading layers get a random "l" + 6 hex digit id (TextShading.cpp) when a layer is added.
    static const QRegularExpression layerId(QStringLiteral("\"(l[0-9a-f]{6})\""));
    QHash<QString, QString> layers;
    for (auto match = layerId.globalMatch(json); match.hasNext();) {
        const QString id = match.next().captured(1);
        if (!layers.contains(id))
            layers.insert(id, QStringLiteral("layer-%1").arg(layers.size() + 1));
    }
    for (auto it = layers.constBegin(); it != layers.constEnd(); ++it)
        json.replace(QLatin1Char('"') + it.key() + QLatin1Char('"'), QLatin1Char('"') + it.value() + QLatin1Char('"'));
    json.replace(m_tmp.path(), QStringLiteral("/drift-golden/tmp"));
    json.replace(kTestData, QStringLiteral("/drift-golden/data"));

    const QString path = m_tmp.filePath(QStringLiteral("golden.drift"));
    auto normalized = drift::readProjectFile(json.toUtf8());
    if (!normalized)
        return normalized.error();
    *state.project() = std::move(normalized->project);
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    if (!state.projectFile()->lastSaveOk())
        return state.projectFile()->lastSaveError();
    const QJsonObject loaded = dispatcher.applyOne(QStringLiteral("load_project"), {{QStringLiteral("path"), path}});
    if (!loaded.value(QStringLiteral("ok")).toBool())
        return QStringLiteral("load_project: ") + dump(loaded);
    return {};
}

class McpGoldenTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void clipDetail_data();
    void clipDetail();
    void tracks();
    void effectStack();
    void effectParamRows();
    void effectCatalog();
    void transitions();
    void bookmarks();
    void useAsMask_data();
    void useAsMask();
    void keyframes();
    void easingPresets();
    void speedCurve();
    void fadeCurve();
    void effectTemplates();
    void userEffectPresets();
    void textCatalogs();
    void textAnimations();
    void textStyleDetail();
    void userTextPresets();
    void textScriptStatus();
    void titleTemplates();
    void shapeCatalog();
    void stickerCatalog();
    void emojiCatalog();
    void generatorCatalog();
    void proceduralCatalog();
    void sceneGraph();
    void inspectVector();
    void inspectModel3d();
    void shapeStyleDetail();
    void vectorClips();
    void model3dClips();
    void pdfClips();
    void maskDetail();
    void projectSettings();
    void shortcuts();
    void history();
    void mediaBin();
    void marketDownloads();
    void marketDownloadResults();
    void marketStatus();
    void addonDetailsUnknown();
    void duckUnder();
    void audioRankAddonMissing();
    void cameraState();
    void exportPresets();
    void exportOptions();
    void timelineOps();
    void captions();

private:
    void expectGolden(const QString &name, const QJsonValue &value);
    QJsonObject clipRow(const QString &id, bool verbose);

    std::unique_ptr<GoldenFixture> m_fixture;
};

void McpGoldenTest::expectGolden(const QString &name, const QJsonValue &value)
{
    // Measured text follows the fonts of the machine; tst_mcp checks it.
    static const QRegularExpression measured(QStringLiteral(",\"textBounds\":\\{[^}]*\\}"));
    const QByteArray actual = QString::fromUtf8(compact(value)).remove(measured).toUtf8();
    const QString path = kGoldenDir + QLatin1Char('/') + name + QStringLiteral(".json");
    QFile file(path);
    if (!file.exists() && qEnvironmentVariableIntValue("DRIFT_WRITE_GOLDENS") == 1) {
        QVERIFY(QDir().mkpath(kGoldenDir));
        QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
        file.write(actual);
        file.close();
        qInfo("wrote %s", qPrintable(path));
        return;
    }
    QVERIFY2(file.open(QIODevice::ReadOnly),
             qPrintable(QStringLiteral("missing golden %1 (record it with DRIFT_WRITE_GOLDENS=1)").arg(path)));
    const QByteArray expected = file.readAll();
    QVERIFY2(actual == expected,
             qPrintable(QStringLiteral("%1 differs\n  golden: %2\n  actual: %3")
                            .arg(name, QString::fromUtf8(expected), QString::fromUtf8(actual))));
}

void McpGoldenTest::initTestCase()
{
    m_fixture = std::make_unique<GoldenFixture>();
    const QString error = m_fixture->build();
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

QJsonObject McpGoldenTest::clipRow(const QString &id, bool verbose)
{
    const QJsonObject reply = m_fixture->dispatcher.inspect({{QStringLiteral("clip"), id}, {QStringLiteral("verbose"), verbose}});
    return reply.value(QStringLiteral("tracks")).toArray().at(0).toObject().value(QStringLiteral("items")).toArray().at(0).toObject();
}

void McpGoldenTest::clipDetail_data()
{
    QTest::addColumn<QString>("kind");
    QTest::addColumn<QString>("clip");
    const auto row = [](const char *kind, const char *clip) {
        QTest::newRow(kind) << QString::fromLatin1(kind) << QString::fromLatin1(clip);
    };
    row("video", "clip-video");
    row("audio", "clip-audio");
    row("image", "clip-image");
    row("text", "clip-text");
    row("subtitle", "clip-subtitle");
    row("shape", "clip-shape");
    row("vector", "clip-vector");
    row("model3d", "clip-model3d");
    row("generator", "clip-generator");
    row("composite", "clip-composite");
    row("adjustment-video-effects", "clip-video-videoEffects");
    row("adjustment-mask", "clip-video-mask");
    row("adjustment-free-video-effects", "clip-adjustment-videoEffects");
    row("adjustment-free-audio-effects", "clip-adjustment-audioEffects");
    row("adjustment-free-mask", "clip-adjustment-mask");
    row("adjustment-transform", "clip-adjustment-transform");
    row("adjustment-camera", "clip-adjustment-camera");
}

void McpGoldenTest::clipDetail()
{
    QFETCH(QString, kind);
    QFETCH(QString, clip);
    const QJsonObject compactRow = clipRow(clip, false);
    QVERIFY2(compactRow.value(QStringLiteral("id")).toString() == clip, qPrintable(dump(compactRow)));
    expectGolden(QStringLiteral("clip_detail_") + kind, compactRow);
    expectGolden(QStringLiteral("clip_detail_") + kind + QStringLiteral("_verbose"), clipRow(clip, true));
}

void McpGoldenTest::tracks()
{
    expectGolden(QStringLiteral("tracks"), m_fixture->dispatcher.inspect({}).value(QStringLiteral("tracks")));
    expectGolden(QStringLiteral("tracks_clips"),
                 m_fixture->dispatcher.inspect({{QStringLiteral("clips"), true}}).value(QStringLiteral("tracks")));
}

// What inspect reports as a clip's effect stack, and the host adjustment that carries it.
void McpGoldenTest::effectStack()
{
    const QJsonObject row = clipRow(QStringLiteral("clip-video"), true);
    expectGolden(QStringLiteral("effect_stack_video"),
                 QJsonObject{{QStringLiteral("effects"), row.value(QStringLiteral("effects"))},
                             {QStringLiteral("audioEffects"), row.value(QStringLiteral("audioEffects"))}});
    const QJsonObject host = clipRow(QStringLiteral("clip-video-videoEffects"), true);
    expectGolden(QStringLiteral("effect_stack_host"),
                 QJsonObject{{QStringLiteral("effects"), host.value(QStringLiteral("effects"))},
                             {QStringLiteral("audioEffects"), host.value(QStringLiteral("audioEffects"))}});
}

// Effect rows with a parameter of every kind the inspector switches on (vec2 wheel, curve, look,
// enum, hue, colour with alpha and swatches, clip, file, a keyed float) and an audio effect row.
// Built on a fixture of its own so the shared project stays as the other goldens expect it.
void McpGoldenTest::effectParamRows()
{
    GoldenFixture fixture;
    const QString error = fixture.build();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    drift::mcp::McpDispatcher &d = fixture.dispatcher;
    const QString clip = fixture.clipId(QStringLiteral("video-next"));
    const auto apply = [&d](const QString &op, const QJsonObject &args) {
        const QJsonObject reply = d.applyOne(op, args);
        QVERIFY2(reply.value(QStringLiteral("ok")).toBool(true) && !reply.contains(QStringLiteral("error")),
                 qPrintable(op + QStringLiteral(": ") + dump(reply)));
    };
    for (const char *effect : {"color.grade", "key.chroma", "builtin.effects.privacy_blur", "stylize.outline",
                               "depth.occlude", "face_props"})
        apply(QStringLiteral("add_effect"), {{QStringLiteral("clip"), clip}, {QStringLiteral("effect"), QString::fromLatin1(effect)}});
    apply(QStringLiteral("set_effect_string_param"), {{QStringLiteral("clip"), clip}, {QStringLiteral("index"), 5},
                                                      {QStringLiteral("key"), QStringLiteral("model")},
                                                      {QStringLiteral("value"), QStringLiteral("/drift-golden/media/prop.glb")}});
    apply(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("fx.0.exposure")},
                                           {QStringLiteral("at"), 5.5}, {QStringLiteral("value"), 1.0}});
    apply(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("fx.0.exposure")},
                                           {QStringLiteral("at"), 6.0}, {QStringLiteral("value"), -1.0}});
    apply(QStringLiteral("add_audio_effect"), {{QStringLiteral("clip"), fixture.clipId(QStringLiteral("audio"))},
                                               {QStringLiteral("effect"), QStringLiteral("space.autopan")}});

    const auto row = [&d](const QString &id) {
        const QJsonObject reply = d.inspect({{QStringLiteral("clip"), id}, {QStringLiteral("verbose"), true}});
        return reply.value(QStringLiteral("tracks")).toArray().at(0).toObject().value(QStringLiteral("items")).toArray().at(0).toObject();
    };
    expectGolden(QStringLiteral("effect_param_rows"), row(clip).value(QStringLiteral("effects")));
    // The audio row's thumbnail is the package's absolute path on this machine.
    QJsonArray audio = row(fixture.clipId(QStringLiteral("audio"))).value(QStringLiteral("audioEffects")).toArray();
    for (qsizetype i = 0; i < audio.size(); ++i) {
        QJsonObject effect = audio.at(i).toObject();
        QVERIFY(effect.contains(QStringLiteral("thumbnailPath")));
        effect.remove(QStringLiteral("thumbnailPath"));
        audio[i] = effect;
    }
    expectGolden(QStringLiteral("audio_effect_param_rows"), audio);
}

void McpGoldenTest::effectCatalog()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("list_effects"), d.applyOne(QStringLiteral("list_effects"), {}));
    expectGolden(QStringLiteral("list_effects_id"),
                 d.applyOne(QStringLiteral("list_effects"), {{QStringLiteral("id"), QStringLiteral("adjust.brightness")}}));
    expectGolden(QStringLiteral("list_audio_effects"), d.applyOne(QStringLiteral("list_audio_effects"), {}));
}

void McpGoldenTest::transitions()
{
    QJsonArray rows;
    for (const QJsonValue &track : m_fixture->dispatcher.inspect({{QStringLiteral("detail"), true}}).value(QStringLiteral("tracks")).toArray())
        if (track.toObject().contains(QStringLiteral("transitions")))
            rows.append(QJsonObject{{QStringLiteral("i"), track.toObject().value(QStringLiteral("i"))},
                                    {QStringLiteral("transitions"), track.toObject().value(QStringLiteral("transitions"))}});
    QVERIFY(!rows.isEmpty());
    expectGolden(QStringLiteral("transitions"), rows);
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("list_transitions"), d.applyOne(QStringLiteral("list_transitions"), {}));
    expectGolden(QStringLiteral("list_transitions_id"),
                 d.applyOne(QStringLiteral("list_transitions"), {{QStringLiteral("id"), QStringLiteral("crossfade")}}));
}

void McpGoldenTest::bookmarks()
{
    expectGolden(QStringLiteral("bookmarks"),
                 m_fixture->dispatcher.inspect({{QStringLiteral("detail"), true}}).value(QStringLiteral("bookmarks")));
}

// use_as_mask reports the ids it creates; they are UUIDs, so each run gets different ones. Replace
// them in order of appearance so the golden is the reply's shape and its refusal or success.
void McpGoldenTest::useAsMask_data()
{
    QTest::addColumn<QString>("clip");
    QTest::newRow("image") << QStringLiteral("clip-image");
    QTest::newRow("audio") << QStringLiteral("clip-audio");
    QTest::newRow("composite") << QStringLiteral("clip-composite");
}

void McpGoldenTest::useAsMask()
{
    QFETCH(QString, clip);
    const QJsonObject reply = m_fixture->dispatcher.applyOne(QStringLiteral("use_as_mask"),
                                                             {{QStringLiteral("clips"), QJsonArray{clip}}});
    QString text = QString::fromUtf8(compact(reply));
    static const QRegularExpression uuid(
        QStringLiteral("[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}"));
    QHash<QString, QString> ids;
    for (auto match = uuid.globalMatch(text); match.hasNext();) {
        const QString id = match.next().captured();
        if (!ids.contains(id))
            ids.insert(id, QStringLiteral("id-%1").arg(ids.size() + 1));
    }
    for (auto it = ids.constBegin(); it != ids.constEnd(); ++it)
        text.replace(it.key(), it.value());
    expectGolden(QStringLiteral("use_as_mask_") + clip.mid(5), QJsonDocument::fromJson(text.toUtf8()).object());
}

void McpGoldenTest::keyframes()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    const QJsonObject clip{{QStringLiteral("clip"), QStringLiteral("clip-video")}};
    expectGolden(QStringLiteral("list_animated_properties"), d.applyOne(QStringLiteral("list_animated_properties"), clip));
    for (const char *prop : {"positionX", "opacity"}) {
        QJsonObject args = clip;
        args.insert(QStringLiteral("prop"), QString::fromLatin1(prop));
        expectGolden(QStringLiteral("list_keyframes_") + QString::fromLatin1(prop), d.applyOne(QStringLiteral("list_keyframes"), args));
    }
}

void McpGoldenTest::easingPresets()
{
    expectGolden(QStringLiteral("list_easing_presets"), m_fixture->dispatcher.applyOne(QStringLiteral("list_easing_presets"), {}));
}

void McpGoldenTest::speedCurve()
{
    expectGolden(QStringLiteral("list_speed_curve"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("list_speed_curve"), {{QStringLiteral("clip"), QStringLiteral("clip-video")}}));
}

void McpGoldenTest::fadeCurve()
{
    expectGolden(QStringLiteral("list_fade_curve"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("list_fade_curve"), {{QStringLiteral("clip"), QStringLiteral("clip-video")}}));
}

void McpGoldenTest::effectTemplates()
{
    expectGolden(QStringLiteral("list_effect_templates"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("list_effect_templates"), {}));
}

// Saves a preset from the video clip's stack, then pins the list with its generated id replaced.
void McpGoldenTest::userEffectPresets()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    const QJsonObject saved = d.applyOne(QStringLiteral("save_effect_preset"),
                                         {{QStringLiteral("clip"), QStringLiteral("clip-video")},
                                          {QStringLiteral("label"), QStringLiteral("Golden Look")}});
    const QString id = saved.value(QStringLiteral("id")).toString();
    QVERIFY2(!id.isEmpty(), qPrintable(dump(saved)));
    QString json = dump(d.applyOne(QStringLiteral("list_user_effect_presets"), {}));
    json.replace(id, QStringLiteral("preset-golden"));
    expectGolden(QStringLiteral("list_user_effect_presets"), QJsonDocument::fromJson(json.toUtf8()).object());
}

// Text catalogs: built-in looks, presets, gradients, paint effects and scripts. Font and whisper
// lists depend on what is installed on the machine, so they are not pinned here.
void McpGoldenTest::textCatalogs()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("list_text_looks"), d.applyOne(QStringLiteral("list_text_looks"), {}));
    expectGolden(QStringLiteral("list_text_presets"), d.applyOne(QStringLiteral("list_text_presets"), {}));
    expectGolden(QStringLiteral("list_gradient_presets"), d.applyOne(QStringLiteral("list_gradient_presets"), {}));
    expectGolden(QStringLiteral("list_text_effects"), d.applyOne(QStringLiteral("list_text_effects"), {}));
    expectGolden(QStringLiteral("list_text_scripts"), d.applyOne(QStringLiteral("list_text_scripts"), {}));
}

void McpGoldenTest::textAnimations()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("list_text_animations"), d.applyOne(QStringLiteral("list_text_animations"), {}));
    expectGolden(QStringLiteral("list_text_animations_in"),
                 d.applyOne(QStringLiteral("list_text_animations"), {{QStringLiteral("which"), QStringLiteral("in")}}));
}

// A text clip on its own project with what the fixture's text clip leaves at its defaults: every layer
// kind and paint kind, the optional stroke and sketch keys, scrolling, an accent, a caret, a custom
// slot, a look and style keyframes. Clip ids are random here, so they are replaced in order of
// appearance.
void McpGoldenTest::textStyleDetail()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher d(&state);
    const auto call = [&d](const QString &op, const QJsonObject &args) {
        const QJsonObject reply = d.applyOne(op, args);
        QVERIFY2(reply.value(QStringLiteral("ok")).toBool(true) && !reply.contains(QStringLiteral("error")),
                 qPrintable(op + QStringLiteral(": ") + dump(reply)));
    };
    const auto normalized = [](const QJsonObject &reply) {
        QString text = QString::fromUtf8(compact(reply));
        static const QRegularExpression uuid(
            QStringLiteral("[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}"));
        QHash<QString, QString> ids;
        for (auto match = uuid.globalMatch(text); match.hasNext();) {
            const QString id = match.next().captured();
            if (!ids.contains(id))
                ids.insert(id, QStringLiteral("id-%1").arg(ids.size() + 1));
        }
        for (auto it = ids.constBegin(); it != ids.constEnd(); ++it)
            text.replace(it.key(), it.value());
        return QJsonDocument::fromJson(text.toUtf8()).object();
    };
    const auto row = [&d](const QString &id, bool verbose) {
        return d.inspect({{QStringLiteral("clip"), id}, {QStringLiteral("verbose"), verbose}})
            .value(QStringLiteral("tracks")).toArray().at(0).toObject()
            .value(QStringLiteral("items")).toArray().at(0).toObject();
    };

    const QString styled = d.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("Styled words here")},
                                                                   {QStringLiteral("at"), 0.0}})
                               .value(QStringLiteral("id")).toString();
    QVERIFY(!styled.isEmpty());
    const QJsonArray layers{
        QJsonObject{{QStringLiteral("id"), QStringLiteral("ex")}, {QStringLiteral("kind"), QStringLiteral("extrude")},
                    {QStringLiteral("extrudeSteps"), 5}, {QStringLiteral("extrudeAngle"), 30.0}},
        QJsonObject{{QStringLiteral("id"), QStringLiteral("sh")}, {QStringLiteral("kind"), QStringLiteral("shadow")},
                    {QStringLiteral("offsetX"), 3.0}, {QStringLiteral("blur"), 6.0}, {QStringLiteral("opacity"), 0.5}},
        QJsonObject{{QStringLiteral("id"), QStringLiteral("gl")}, {QStringLiteral("kind"), QStringLiteral("glow")},
                    {QStringLiteral("paint"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("effect")},
                                                          {QStringLiteral("effect"), QJsonObject{
                                                               {QStringLiteral("id"), QStringLiteral("shine")},
                                                               {QStringLiteral("params"), QJsonObject{
                                                                    {QStringLiteral("speed"), QJsonObject{{QStringLiteral("type"), QStringLiteral("scalar")},
                                                                                                          {QStringLiteral("value"), 1.5}}},
                                                                    {QStringLiteral("colorA"), QJsonObject{{QStringLiteral("type"), QStringLiteral("color")},
                                                                                                           {QStringLiteral("value"), QStringLiteral("#ff00ff00")}}}}}}}}}},
        QJsonObject{{QStringLiteral("id"), QStringLiteral("st")}, {QStringLiteral("kind"), QStringLiteral("stroke")},
                    {QStringLiteral("width"), 4.0}, {QStringLiteral("cap"), QStringLiteral("butt")}, {QStringLiteral("miterLimit"), 8.0},
                    {QStringLiteral("dash"), QStringLiteral("dash")}, {QStringLiteral("dashOffset"), 0.25},
                    {QStringLiteral("sketchLength"), 4.0}, {QStringLiteral("sketchDeviation"), 1.0}, {QStringLiteral("sketchSeed"), 3},
                    {QStringLiteral("sketchBoilFrames"), 2}, {QStringLiteral("trimStart"), 0.1}, {QStringLiteral("trimEnd"), 0.9}},
        QJsonObject{{QStringLiteral("id"), QStringLiteral("tx")}, {QStringLiteral("kind"), QStringLiteral("fill")},
                    {QStringLiteral("scope"), QStringLiteral("accent")},
                    {QStringLiteral("paint"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("texture")},
                                                          {QStringLiteral("texture"), QJsonObject{{QStringLiteral("path"), QStringLiteral("/drift-golden/tex.png")},
                                                                                                  {QStringLiteral("scale"), 2.0},
                                                                                                  {QStringLiteral("offset"), QJsonArray{0.25, 0.5}},
                                                                                                  {QStringLiteral("tile"), false}}}}}},
        QJsonObject{{QStringLiteral("id"), QStringLiteral("fill")}, {QStringLiteral("kind"), QStringLiteral("fill")},
                    {QStringLiteral("knockout"), true},
                    {QStringLiteral("paint"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("gradient")},
                                                          {QStringLiteral("gradient"), QJsonObject{
                                                               {QStringLiteral("kind"), QStringLiteral("radial")},
                                                               {QStringLiteral("angle"), 45.0},
                                                               {QStringLiteral("center"), QJsonArray{0.25, 0.75}},
                                                               {QStringLiteral("repeat"), true},
                                                               {QStringLiteral("space"), QStringLiteral("word")},
                                                               {QStringLiteral("stops"), QJsonArray{
                                                                    QJsonObject{{QStringLiteral("pos"), 0.0}, {QStringLiteral("color"), QStringLiteral("#ffff0000")}},
                                                                    QJsonObject{{QStringLiteral("pos"), 1.0}, {QStringLiteral("color"), QStringLiteral("#ff0000ff")}}}}}}}}}};
    call(QStringLiteral("set_text"),
         {{QStringLiteral("clip"), styled},
          {QStringLiteral("style"), QJsonObject{
               {QStringLiteral("layers"), layers},
               {QStringLiteral("scroll"), QStringLiteral("rollUp")},
               {QStringLiteral("scrollExitOffscreen"), false},
               {QStringLiteral("boxEnabled"), true},
               {QStringLiteral("underlineEnabled"), true},
               {QStringLiteral("wordHighlight"), QJsonObject{{QStringLiteral("enabled"), true}, {QStringLiteral("radius"), 2.0}}},
               {QStringLiteral("accent"), QJsonObject{{QStringLiteral("rule"), QStringLiteral("everyNth")}, {QStringLiteral("n"), 3},
                                                      {QStringLiteral("colorEnabled"), true},
                                                      {QStringLiteral("highlight"), QJsonObject{{QStringLiteral("enabled"), true}}}}},
               {QStringLiteral("animation"), QJsonObject{
                    {QStringLiteral("caret"), QJsonObject{{QStringLiteral("enabled"), true}, {QStringLiteral("holdAfter"), -1.0},
                                                          {QStringLiteral("color"), QStringLiteral("#ffffffff")}}},
                    {QStringLiteral("anchorGrouping"), QStringLiteral("word")},
                    {QStringLiteral("anchorAlignment"), QJsonArray{0.5, -0.5}}}}}}});
    const QJsonArray presets = d.applyOne(QStringLiteral("list_text_animations"), {{QStringLiteral("which"), QStringLiteral("in")}})
                                   .value(QStringLiteral("presets")).toArray();
    QVERIFY(!presets.isEmpty());
    call(QStringLiteral("set_text_animation"), {{QStringLiteral("clip"), styled}, {QStringLiteral("which"), QStringLiteral("in")},
                                                {QStringLiteral("preset"), presets.at(0).toObject().value(QStringLiteral("id")).toString()},
                                                {QStringLiteral("delay"), 0.2}, {QStringLiteral("duration"), 0.8}});
    call(QStringLiteral("set_text_animation"), {{QStringLiteral("clip"), styled}, {QStringLiteral("which"), QStringLiteral("out")},
                                                {QStringLiteral("animators"), QJsonArray{QJsonObject{}}}});
    for (const double at : {0.0, 2.0})
        call(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), styled}, {QStringLiteral("prop"), QStringLiteral("text.letterSpacing")},
                                              {QStringLiteral("at"), at}, {QStringLiteral("value"), at * 4.0}});
    call(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), styled}, {QStringLiteral("prop"), QStringLiteral("text.layer.sh.blur")},
                                          {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 12.0}});
    expectGolden(QStringLiteral("text_style_detail"), normalized(row(styled, false)));
    expectGolden(QStringLiteral("text_style_detail_verbose"), normalized(row(styled, true)));

    const QJsonArray looks = d.applyOne(QStringLiteral("list_text_looks"), {}).value(QStringLiteral("looks")).toArray();
    QVERIFY(!looks.isEmpty());
    const QJsonObject look = looks.at(0).toObject();
    QJsonObject params;
    for (const QJsonValue &param : look.value(QStringLiteral("params")).toArray())
        params.insert(param.toObject().value(QStringLiteral("id")).toString(), param.toObject().value(QStringLiteral("default")));
    const QString looked = d.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("Look")}, {QStringLiteral("at"), 10.0}})
                               .value(QStringLiteral("id")).toString();
    QVERIFY(!looked.isEmpty());
    call(QStringLiteral("apply_text_look"), {{QStringLiteral("clip"), looked}, {QStringLiteral("look"), look.value(QStringLiteral("id")).toString()},
                                             {QStringLiteral("params"), params}});
    expectGolden(QStringLiteral("text_style_look"), normalized(row(looked, false)));
    expectGolden(QStringLiteral("text_style_look_verbose"), normalized(row(looked, true)));
}

// Saves the fixture's text style as a user preset and pins the list, the generated id replaced.
void McpGoldenTest::userTextPresets()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    const QJsonObject saved = d.applyOne(QStringLiteral("save_text_preset"),
                                         {{QStringLiteral("clip"), QStringLiteral("clip-text")},
                                          {QStringLiteral("label"), QStringLiteral("Golden Style")}});
    const QString id = saved.value(QStringLiteral("id")).toString();
    QVERIFY2(!id.isEmpty(), qPrintable(dump(saved)));
    QString json = dump(d.applyOne(QStringLiteral("list_user_text_presets"), {}));
    json.replace(id, QStringLiteral("text-preset-golden"));
    expectGolden(QStringLiteral("list_user_text_presets"), QJsonDocument::fromJson(json.toUtf8()).object());
    QVERIFY(d.applyOne(QStringLiteral("delete_user_text_preset"), {{QStringLiteral("preset"), id}})
                .value(QStringLiteral("ok")).toBool());
}

// set_text_script replies with the script's status: its text at the clip start, and the error of a
// script that does not run.
void McpGoldenTest::textScriptStatus()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher d(&state);
    const QString id = d.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("t")}, {QStringLiteral("at"), 0.0}})
                           .value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());
    expectGolden(QStringLiteral("set_text_script_ok"),
                 d.applyOne(QStringLiteral("set_text_script"), {{QStringLiteral("clip"), id}, {QStringLiteral("script"), QStringLiteral("return \"a\" + \"b\"")}}));
    // The inspect row carries the script only on a text clip that has one.
    expectGolden(QStringLiteral("clip_detail_text_script_verbose"), scrubbed(verboseRow(d, id)));
    expectGolden(QStringLiteral("set_text_script_error"),
                 d.applyOne(QStringLiteral("set_text_script"), {{QStringLiteral("clip"), id}, {QStringLiteral("script"), QStringLiteral("return nope.x")}}));
}

void McpGoldenTest::titleTemplates()
{
    expectGolden(QStringLiteral("list_title_templates"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("list_title_templates"), {}));
}

void McpGoldenTest::shapeCatalog()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("list_shapes"), d.applyOne(QStringLiteral("list_shapes"), {}));
    expectGolden(QStringLiteral("list_shapes_q"), d.applyOne(QStringLiteral("list_shapes"), {{QStringLiteral("q"), QStringLiteral("arrow")}}));
}

void McpGoldenTest::stickerCatalog()
{
    expectGolden(QStringLiteral("list_stickers"), m_fixture->dispatcher.applyOne(QStringLiteral("list_stickers"), {}));
}

void McpGoldenTest::emojiCatalog()
{
    expectGolden(QStringLiteral("list_emoji"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("list_emoji"), {{QStringLiteral("q"), QStringLiteral("smile")}}));
}

void McpGoldenTest::generatorCatalog()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("list_generators"), d.applyOne(QStringLiteral("list_generators"), {}));
    expectGolden(QStringLiteral("list_generators_id"),
                 d.applyOne(QStringLiteral("list_generators"), {{QStringLiteral("id"), QStringLiteral("gen.solid")}}));
}

// No procedural package ships with the test build (see GoldenFixture::build), so this pins the empty list.
void McpGoldenTest::proceduralCatalog()
{
    expectGolden(QStringLiteral("list_procedurals"), m_fixture->dispatcher.applyOne(QStringLiteral("list_procedurals"), {}));
}

void McpGoldenTest::sceneGraph()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("list_scene_nodes"), d.applyOne(QStringLiteral("list_scene_nodes"), {}));
    expectGolden(QStringLiteral("list_scene_nodes_type"),
                 d.applyOne(QStringLiteral("list_scene_nodes"), {{QStringLiteral("type"), QStringLiteral("light_directional")}}));

    // In a project of its own: a new package would leave the fixture's unsaved.
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher own(&state);
    QJsonObject made = own.applyOne(QStringLiteral("scene_graph_update"),
                                    {{QStringLiteral("create"), QJsonObject{{QStringLiteral("slug"), QStringLiteral("golden")},
                                                                            {QStringLiteral("name"), QStringLiteral("Golden")},
                                                                            {QStringLiteral("start"), QStringLiteral("default")}}},
                                     {QStringLiteral("ops"), QJsonArray{QJsonObject{{QStringLiteral("op"), QStringLiteral("expose")},
                                                                                    {QStringLiteral("input"), QStringLiteral("spin.translate.x")},
                                                                                    {QStringLiteral("key"), QStringLiteral("side")},
                                                                                    {QStringLiteral("label"), QStringLiteral("Side")}}}}});
    QJsonObject stats = made.value(QStringLiteral("stats")).toObject();
    QVERIFY2(stats.contains(QStringLiteral("elapsedMs")), dump(made).toUtf8().constData());
    stats.remove(QStringLiteral("elapsedMs"));
    made.insert(QStringLiteral("stats"), stats);
    expectGolden(QStringLiteral("scene_graph_update"), made);
    expectGolden(QStringLiteral("scene_graph_get"),
                 own.applyOne(QStringLiteral("scene_graph_get"), {{QStringLiteral("id"), QStringLiteral("user.golden")}}));
    expectGolden(QStringLiteral("scene_to_script"),
                 own.applyOne(QStringLiteral("scene_to_script"), {{QStringLiteral("id"), QStringLiteral("user.golden")}}));
}

void McpGoldenTest::inspectVector()
{
    expectGolden(QStringLiteral("inspect_vector_svg"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("inspect_vector"),
                                                {{QStringLiteral("path"), kTestData + QStringLiteral("/vector/still.svg")}}));
}

void McpGoldenTest::inspectModel3d()
{
    expectGolden(QStringLiteral("inspect_model3d_glb"),
                 scrubbed(m_fixture->dispatcher.applyOne(QStringLiteral("inspect_model3d"),
                                                         {{QStringLiteral("path"), kTestData + QStringLiteral("/cube.glb")}})));
}

// A clip's shapeStyle as the clip row carries it: a built-in shape with a keyed knob and a path
// shape with its contours and SVG path.
void McpGoldenTest::shapeStyleDetail()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher d(&state);
    const QString rect = d.applyOne(QStringLiteral("add_shape"), {{QStringLiteral("shape"), QStringLiteral("rounded-rectangle")}, {QStringLiteral("at"), 0.0}})
                             .value(QStringLiteral("id")).toString();
    QVERIFY(!rect.isEmpty());
    d.applyOne(QStringLiteral("set_shape_style"), {{QStringLiteral("clip"), rect},
                                                   {QStringLiteral("style"), QJsonObject{{QStringLiteral("cornerRadius"), 12.0}}}});
    d.applyOne(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), rect}, {QStringLiteral("prop"), QStringLiteral("shape.cornerRadius")},
                                                {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 30.0}});
    expectGolden(QStringLiteral("shape_style_rect_keyed"), scrubbed(verboseRow(d, rect).value(QStringLiteral("shapeStyle"))));

    const QString path = d.applyOne(QStringLiteral("add_shape"), {{QStringLiteral("shape"), QStringLiteral("rectangle")}, {QStringLiteral("at"), 8.0}})
                             .value(QStringLiteral("id")).toString();
    QVERIFY(!path.isEmpty());
    expectGolden(QStringLiteral("set_shape_style_path"),
                 scrubbed(d.applyOne(QStringLiteral("set_shape_style"),
                                     {{QStringLiteral("clip"), path},
                                      {QStringLiteral("style"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("path")},
                                                                            {QStringLiteral("path"), QStringLiteral("M 0 0 L 1 0 C 1 0.5 0.5 1 0 1 Z")},
                                                                            {QStringLiteral("fillRule"), QStringLiteral("evenodd")}}}})));
    expectGolden(QStringLiteral("shape_style_path"), scrubbed(verboseRow(d, path).value(QStringLiteral("shapeStyle"))));
}

// The vector clip replies: placing, inspecting, swapping the document and its slots, and the
// clip's vector section with a slot override.
void McpGoldenTest::vectorClips()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher d(&state);
    const QString svg = kTestData + QStringLiteral("/vector/styled.svg");
    const QString lottie = kTestData + QStringLiteral("/vector/slide.json");
    expectGolden(QStringLiteral("inspect_lottie_svg_path"),
                 scrubbed(d.applyOne(QStringLiteral("inspect_lottie"), {{QStringLiteral("path"), svg}})));
    expectGolden(QStringLiteral("inspect_lottie_json_path"),
                 scrubbed(d.applyOne(QStringLiteral("inspect_lottie"), {{QStringLiteral("path"), lottie}})));
    expectGolden(QStringLiteral("inspect_lottie_bad"),
                 d.applyOne(QStringLiteral("inspect_lottie"), {{QStringLiteral("json"), QStringLiteral("{\"hello\":1}")}}));

    const QJsonObject added = d.applyOne(QStringLiteral("add_svg"), {{QStringLiteral("svg"), svg}, {QStringLiteral("at"), 0.0},
                                                                     {QStringLiteral("fit"), QStringLiteral("fill")},
                                                                     {QStringLiteral("slots"), QJsonObject{{QStringLiteral("svg.fill"), QStringLiteral("#ff0000")},
                                                                                                           {QStringLiteral("nope"), 1}}}});
    expectGolden(QStringLiteral("add_svg"), scrubbed(added));
    const QString svgId = added.value(QStringLiteral("id")).toString();
    expectGolden(QStringLiteral("inspect_lottie_clip"),
                 scrubbed(d.applyOne(QStringLiteral("inspect_lottie"), {{QStringLiteral("clip"), svgId}})));
    expectGolden(QStringLiteral("list_lottie_slots_svg"),
                 scrubbed(d.applyOne(QStringLiteral("list_lottie_slots"), {{QStringLiteral("clip"), svgId}})));
    d.applyOne(QStringLiteral("set_lottie_options"), {{QStringLiteral("clip"), svgId}, {QStringLiteral("loop"), QStringLiteral("pingpong")},
                                                      {QStringLiteral("offset"), 0.5}});
    d.applyOne(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), svgId}, {QStringLiteral("prop"), QStringLiteral("vector.svg.opacity")},
                                                {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 0.5}});
    expectGolden(QStringLiteral("vector_source_svg"), scrubbed(verboseRow(d, svgId).value(QStringLiteral("vector"))));

    const QJsonObject lottieAdded = d.applyOne(QStringLiteral("add_lottie"), {{QStringLiteral("json"), lottie}, {QStringLiteral("at"), 0.0},
                                                                              {QStringLiteral("slots"), QJsonObject{{QStringLiteral("accent"), QStringLiteral("#00ff00")}}}});
    expectGolden(QStringLiteral("add_lottie"), scrubbed(lottieAdded));
    const QString lottieId = lottieAdded.value(QStringLiteral("id")).toString();
    expectGolden(QStringLiteral("list_lottie_slots_lottie"),
                 scrubbed(d.applyOne(QStringLiteral("list_lottie_slots"), {{QStringLiteral("clip"), lottieId}})));
    expectGolden(QStringLiteral("set_lottie_source"),
                 scrubbed(d.applyOne(QStringLiteral("set_lottie_source"), {{QStringLiteral("clip"), lottieId}, {QStringLiteral("path"), lottie}})));
    expectGolden(QStringLiteral("vector_source_lottie"), scrubbed(verboseRow(d, lottieId).value(QStringLiteral("vector"))));
}

// The model clip replies, and the inspector report of a clip with a light on and a keyed static.
void McpGoldenTest::model3dClips()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher d(&state);
    const QString cube = kTestData + QStringLiteral("/cube.glb");
    const QJsonObject added = d.applyOne(QStringLiteral("add_model3d"), {{QStringLiteral("path"), cube}, {QStringLiteral("at"), 0.0},
                                                                         {QStringLiteral("loop"), QStringLiteral("hold")},
                                                                         {QStringLiteral("ambient"), 0.5}});
    expectGolden(QStringLiteral("add_model3d"), scrubbed(added));
    const QString id = added.value(QStringLiteral("id")).toString();
    d.applyOne(QStringLiteral("set_model3d_options"), {{QStringLiteral("clip"), id}, {QStringLiteral("light2_enabled"), true},
                                                       {QStringLiteral("light2_color"), QStringLiteral("#ff8000")}});
    d.applyOne(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("model3d.light2_intensity")},
                                                {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 2.0}});
    expectGolden(QStringLiteral("inspect_model3d_clip"),
                 scrubbed(d.applyOne(QStringLiteral("inspect_model3d"), {{QStringLiteral("clip"), id}})));
    expectGolden(QStringLiteral("set_model3d_source"),
                 scrubbed(d.applyOne(QStringLiteral("set_model3d_source"), {{QStringLiteral("clip"), id}, {QStringLiteral("path"), cube}})));
    expectGolden(QStringLiteral("model3d_source_keyed"), scrubbed(verboseRow(d, id).value(QStringLiteral("model3d"))));
}

// A one-page PDF placed from the bin (no PDFium needed to place it; test mode keeps the addon out).
void McpGoldenTest::pdfClips()
{
    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher d(&state);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("one.pdf"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("%PDF-1.4\n1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\n"
               "2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj\n"
               "3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]>>endobj\n"
               "trailer<</Root 1 0 R/Size 4>>\n%%EOF\n");
    file.close();
    QVERIFY(d.applyOne(QStringLiteral("import_media"), {{QStringLiteral("paths"), QJsonArray{path}}}).value(QStringLiteral("ok")).toBool());
    const QString asset = d.applyOne(QStringLiteral("list_assets"), {}).value(QStringLiteral("assets")).toArray().at(0).toObject()
                              .value(QStringLiteral("id")).toString();
    const QString id = d.applyOne(QStringLiteral("place_clip"), {{QStringLiteral("asset"), asset}, {QStringLiteral("at"), 0.0}})
                           .value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());
    d.applyOne(QStringLiteral("set_pdf_options"), {{QStringLiteral("clip"), id}, {QStringLiteral("layout"), QStringLiteral("grid")},
                                                   {QStringLiteral("gridColumns"), 3}, {QStringLiteral("gap"), 20.0}});
    d.applyOne(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), id}, {QStringLiteral("prop"), QStringLiteral("pdf.scrollY")},
                                                {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 4.0}});
    expectGolden(QStringLiteral("inspect_pdf_path"),
                 scrubbed(d.applyOne(QStringLiteral("inspect_pdf"), {{QStringLiteral("path"), path}}), dir.path()));
    expectGolden(QStringLiteral("inspect_pdf_clip"),
                 scrubbed(d.applyOne(QStringLiteral("inspect_pdf"), {{QStringLiteral("clip"), id}}), dir.path()));
    expectGolden(QStringLiteral("pdf_source"), scrubbed(verboseRow(d, id).value(QStringLiteral("pdf")), dir.path()));
    // The compact row: no thumbnail path, and only the pdf section of the kind sections.
    expectGolden(QStringLiteral("clip_detail_pdf"),
                 scrubbed(d.inspect({{QStringLiteral("clip"), id}}).value(QStringLiteral("tracks")).toArray().at(0).toObject()
                              .value(QStringLiteral("items")).toArray().at(0).toObject(), dir.path()));
}

// A freeform mask with a keyed feather, on a fixture of its own so these edits stay out of the
// goldens above. The vertices arrive as {x, y, inX, ...} objects, the shape the inspector sends.
void McpGoldenTest::maskDetail()
{
    GoldenFixture fixture;
    const QString error = fixture.build();
    QVERIFY2(error.isEmpty(), qPrintable(error));

    drift::mcp::McpDispatcher &d = fixture.dispatcher;
    const QString clip = QStringLiteral("clip-adjustment-mask");
    QJsonArray points;
    const double corners[][2] = {{0.2, 0.2}, {0.8, 0.2}, {0.8, 0.8}, {0.2, 0.8}};
    for (const auto &corner : corners) {
        points.append(QJsonObject{{QStringLiteral("x"), corner[0]}, {QStringLiteral("y"), corner[1]},
                                  {QStringLiteral("inX"), 0.0}, {QStringLiteral("inY"), 0.0},
                                  {QStringLiteral("outX"), 0.0}, {QStringLiteral("outY"), 0.0},
                                  {QStringLiteral("mode"), QStringLiteral("corner")}});
    }
    d.applyOne(QStringLiteral("set_mask"),
               {{QStringLiteral("clip"), clip},
                {QStringLiteral("mask"), QJsonObject{{QStringLiteral("shape"), QStringLiteral("freeform")},
                                                     {QStringLiteral("points"), points}}}});
    d.applyOne(QStringLiteral("set_keyframe"), {{QStringLiteral("clip"), clip}, {QStringLiteral("prop"), QStringLiteral("mask.feather")},
                                                {QStringLiteral("at"), 1.0}, {QStringLiteral("value"), 4.0}});

    const QJsonObject reply = d.inspect({{QStringLiteral("clip"), clip}, {QStringLiteral("verbose"), true}});
    const QJsonObject row = reply.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                                .value(QStringLiteral("items")).toArray().at(0).toObject();
    expectGolden(QStringLiteral("mask_freeform_verbose"), row.value(QStringLiteral("mask")));
}

void McpGoldenTest::projectSettings()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("set_background"),
                 d.applyOne(QStringLiteral("set_background"), {{QStringLiteral("kind"), QStringLiteral("color")},
                                                               {QStringLiteral("color"), QStringLiteral("#102030")},
                                                               {QStringLiteral("blurStrength"), 4}}));
    expectGolden(QStringLiteral("set_metadata"),
                 d.applyOne(QStringLiteral("set_metadata"), {{QStringLiteral("title"), QStringLiteral("Golden")},
                                                             {QStringLiteral("author"), QStringLiteral("Tester")},
                                                             {QStringLiteral("description"), QStringLiteral("Pinned")}}));
}

void McpGoldenTest::shortcuts()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("list_shortcuts"), d.applyOne(QStringLiteral("list_shortcuts"), {}));
    expectGolden(QStringLiteral("list_shortcuts_q"),
                 d.applyOne(QStringLiteral("list_shortcuts"), {{QStringLiteral("q"), QStringLiteral("undo")}}));
}

void McpGoldenTest::history()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("history_stats"), d.applyOne(QStringLiteral("history_stats"), {}));
    expectGolden(QStringLiteral("list_snapshots"), d.applyOne(QStringLiteral("list_snapshots"), {}));
}

// The bin and project-health replies: the fixture's clips point at media that isn't on disk, so
// the missing-media and health lists are not empty.
void McpGoldenTest::mediaBin()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("list_folders"), d.applyOne(QStringLiteral("list_folders"), {}));
    expectGolden(QStringLiteral("list_assets"), scrubbed(d.applyOne(QStringLiteral("list_assets"), {})));
    expectGolden(QStringLiteral("list_missing_media"), d.applyOne(QStringLiteral("list_missing_media"), {}));
    expectGolden(QStringLiteral("validate_project"), d.applyOne(QStringLiteral("validate_project"), {}));
    expectGolden(QStringLiteral("validate_project_limit1"),
                 d.applyOne(QStringLiteral("validate_project"), {{QStringLiteral("limit"), 1}}));
    expectGolden(QStringLiteral("remove_unused_assets_dry_run"),
                 d.applyOne(QStringLiteral("remove_unused_assets"), {{QStringLiteral("dry_run"), true}}));
    expectGolden(QStringLiteral("relink_media_dry_run"),
                 d.applyOne(QStringLiteral("relink_media"),
                            {{QStringLiteral("from"), QStringLiteral("/drift-golden/media")},
                             {QStringLiteral("to"), QStringLiteral("/drift-golden/moved")},
                             {QStringLiteral("dry_run"), true}}));
    expectGolden(QStringLiteral("relink_media_bad_args"),
                 d.applyOne(QStringLiteral("relink_media"),
                            {{QStringLiteral("from"), QStringLiteral("relative/media")},
                             {QStringLiteral("to"), QStringLiteral("/drift-golden/moved")}}));
}

// The market ops need the marketplace services wired, which the fixture does not do. The jobs are
// pushed in by hand, so the reply depends on nothing but the DownloadCenter.
void McpGoldenTest::marketDownloads()
{
    QTemporaryDir cache;
    StockInstaller stock;
    stock.setAssetLibrary(&m_fixture->library);
    DriftAssetStore assets;
    SfxLibrary sfx;
    CommunityInstaller community;
    MarketplaceManifest manifest(nullptr, nullptr, cache.path());
    MarketInstallRouter router(&stock, &assets, &sfx, &community, DownloadCenter::instance());
    m_fixture->state.setMarketplace({&manifest, &router, DownloadCenter::instance(), &stock});

    DownloadCenter *center = DownloadCenter::instance();
    DownloadCenter::Job addon;
    addon.id = QStringLiteral("addon:demo");
    addon.kind = QStringLiteral("addon");
    addon.title = QStringLiteral("Demo addon");
    addon.status = QStringLiteral("downloading");
    addon.progress = 0.4;
    addon.cancellable = true;
    center->upsert(addon);
    DownloadCenter::Job update;
    update.id = QStringLiteral("update");
    update.kind = QStringLiteral("update");
    update.title = QStringLiteral("Drift update");
    update.status = QStringLiteral("failed");
    update.error = QStringLiteral("boom");
    update.retryable = true;
    center->upsert(update);

    expectGolden(QStringLiteral("market_downloads"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("market_downloads"), {}));
    expectGolden(QStringLiteral("market_downloads_update"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("market_downloads"), {{QStringLiteral("kind"), QStringLiteral("update")}}));
    m_fixture->state.setMarketplace({});
    center->clearFinished();
}

// Finished jobs carry the keys each producer puts in its result: a stock file (path, assetId,
// destinationDir), a community install (kind, itemId, id) and an addon (addonId). A stock job
// without an asset leaves assetId out.
void McpGoldenTest::marketDownloadResults()
{
    QTemporaryDir cache;
    StockInstaller stock;
    stock.setAssetLibrary(&m_fixture->library);
    DriftAssetStore assets;
    SfxLibrary sfx;
    CommunityInstaller community;
    MarketplaceManifest manifest(nullptr, nullptr, cache.path());
    MarketInstallRouter router(&stock, &assets, &sfx, &community, DownloadCenter::instance());
    m_fixture->state.setMarketplace({&manifest, &router, DownloadCenter::instance(), &stock});

    DownloadCenter *center = DownloadCenter::instance();
    const auto push = [center](const QString &id, const QString &kind, const DownloadResult &result) {
        DownloadCenter::Job job;
        job.id = id;
        job.kind = kind;
        job.title = id;
        job.status = QStringLiteral("done");
        job.progress = 1;
        job.result = result;
        center->upsert(job);
    };
    push(QStringLiteral("stock:full"), QStringLiteral("stock"),
         {.path = QStringLiteral("/tmp/a.mp4"), .assetId = QStringLiteral("asset-1"),
          .destinationDir = QStringLiteral("/tmp"), .kind = {}, .itemId = {}, .id = {}, .addonId = {},
          .hasDestinationDir = true});
    push(QStringLiteral("stock:bare"), QStringLiteral("stock"),
         {.path = {}, .assetId = {}, .destinationDir = {}, .kind = {}, .itemId = {}, .id = {}, .addonId = {},
          .hasDestinationDir = true});
    push(QStringLiteral("community:look"), QStringLiteral("community"),
         {.path = {}, .assetId = {}, .destinationDir = {}, .kind = QStringLiteral("look"),
          .itemId = QStringLiteral("item-1"), .id = QStringLiteral("look-1"), .addonId = {}});
    push(QStringLiteral("addon:demo"), QStringLiteral("addon"),
         {.path = {}, .assetId = {}, .destinationDir = {}, .kind = {}, .itemId = {}, .id = {},
          .addonId = QStringLiteral("demo")});
    push(QStringLiteral("sfx:none"), QStringLiteral("sfx"), {});

    // DownloadCenter keeps jobs in a QHash, so the reply order changes between runs.
    QJsonObject reply = m_fixture->dispatcher.applyOne(QStringLiteral("market_downloads"), {});
    QList<QJsonValue> jobs;
    for (const QJsonValue &job : reply.value(QStringLiteral("jobs")).toArray())
        jobs.append(job);
    std::ranges::sort(jobs, {}, [](const QJsonValue &job) { return job[QStringLiteral("id")].toString(); });
    QJsonArray sorted;
    for (const QJsonValue &job : jobs)
        sorted.append(job);
    reply.insert(QStringLiteral("jobs"), sorted);
    expectGolden(QStringLiteral("market_download_results"), reply);
    m_fixture->state.setMarketplace({});
    center->clearFinished();
}

// The manifest comes from the cache dir and the service URL points nowhere, so market_status
// reads only the pruned manifest: features, source summaries, one full source and the layout.
void McpGoldenTest::marketStatus()
{
    qputenv("DRIFT_MARKET_API_URL", "http://127.0.0.1:9/api/v1");
    QTemporaryDir cache;
    const QJsonObject quota{{QStringLiteral("limit"), 50}, {QStringLiteral("window"), QStringLiteral("hour")}};
    const QJsonObject provider{
        {QStringLiteral("id"), QStringLiteral("pexels")},
        {QStringLiteral("label"), QStringLiteral("Pexels")},
        {QStringLiteral("capabilities"), QJsonArray{QStringLiteral("search"), QStringLiteral("resolve")}},
        {QStringLiteral("filters"),
         QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("orientation")},
                                {QStringLiteral("label"), QStringLiteral("Orientation")},
                                {QStringLiteral("kind"), QStringLiteral("enum")},
                                {QStringLiteral("options"),
                                 QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("landscape")},
                                                        {QStringLiteral("label"), QStringLiteral("Landscape")}}}}}}},
        {QStringLiteral("quota"), quota}};
    const QJsonObject sources{
        {QStringLiteral("stock.video"),
         QJsonObject{{QStringLiteral("kind"), QStringLiteral("stock")},
                     {QStringLiteral("label"), QStringLiteral("Video")},
                     {QStringLiteral("mediaKind"), QStringLiteral("video")},
                     {QStringLiteral("searchable"), true},
                     {QStringLiteral("canResolve"), true},
                     {QStringLiteral("providers"), QJsonArray{provider}},
                     {QStringLiteral("sorts"), QJsonArray{QStringLiteral("popular"), QStringLiteral("newest")}}}},
        {QStringLiteral("sfx"),
         QJsonObject{{QStringLiteral("kind"), QStringLiteral("sfx")},
                     {QStringLiteral("label"), QStringLiteral("Sound effects")},
                     {QStringLiteral("mediaKind"), QStringLiteral("audio")},
                     {QStringLiteral("categories"),
                      QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("impacts")},
                                             {QStringLiteral("label"), QStringLiteral("Impacts")},
                                             {QStringLiteral("children"),
                                              QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("impacts/wood")},
                                                                     {QStringLiteral("label"), QStringLiteral("Wood")}}}}}}}}}};
    const QJsonArray homeSections{
        QJsonObject{{QStringLiteral("id"), QStringLiteral("hero")},
                    {QStringLiteral("type"), QStringLiteral("hero")},
                    {QStringLiteral("title"), QStringLiteral("Welcome")},
                    {QStringLiteral("action"), QJsonObject{{QStringLiteral("type"), QStringLiteral("open-page")},
                                                           {QStringLiteral("page"), QStringLiteral("sounds")}}}},
        QJsonObject{{QStringLiteral("id"), QStringLiteral("clips")},
                    {QStringLiteral("type"), QStringLiteral("shelf")},
                    {QStringLiteral("title"), QStringLiteral("Clips")},
                    {QStringLiteral("limit"), 8},
                    {QStringLiteral("source"), QJsonObject{{QStringLiteral("id"), QStringLiteral("stock.video")},
                                                           {QStringLiteral("sort"), QStringLiteral("popular")},
                                                           {QStringLiteral("filters"),
                                                            QJsonObject{{QStringLiteral("orientation"), QStringLiteral("landscape")}}}}},
                    {QStringLiteral("seeAll"), QJsonObject{{QStringLiteral("page"), QStringLiteral("sounds")}}}},
        QJsonObject{{QStringLiteral("id"), QStringLiteral("dl")}, {QStringLiteral("type"), QStringLiteral("downloads")}}};
    const QJsonArray soundSections{
        QJsonObject{{QStringLiteral("id"), QStringLiteral("browser")},
                    {QStringLiteral("type"), QStringLiteral("sfx-browser")},
                    {QStringLiteral("source"), QJsonObject{{QStringLiteral("id"), QStringLiteral("sfx")}}}}};
    const QJsonObject manifestJson{
        {QStringLiteral("schema"), 1},
        {QStringLiteral("features"), QJsonObject{{QStringLiteral("previews"), true},
                                                  {QStringLiteral("maxResults"), 48},
                                                  {QStringLiteral("banner"), QStringLiteral("hello")}}},
        {QStringLiteral("sources"), sources},
        {QStringLiteral("pages"),
         QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("home")},
                                {QStringLiteral("title"), QStringLiteral("Home")},
                                {QStringLiteral("icon"), QStringLiteral("home")},
                                {QStringLiteral("sections"), homeSections}},
                    QJsonObject{{QStringLiteral("id"), QStringLiteral("sounds")},
                                {QStringLiteral("title"), QStringLiteral("Sounds")},
                                {QStringLiteral("sections"), soundSections}}}}};
    QFile file(QDir(cache.path()).filePath(QStringLiteral("manifest.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(manifestJson).toJson(QJsonDocument::Compact));
    file.close();

    StockInstaller stock;
    stock.setAssetLibrary(&m_fixture->library);
    DriftAssetStore assets;
    SfxLibrary sfx;
    CommunityInstaller community;
    MarketplaceManifest manifest(nullptr, nullptr, cache.path());
    MarketInstallRouter router(&stock, &assets, &sfx, &community, DownloadCenter::instance());
    m_fixture->state.setMarketplace({&manifest, &router, DownloadCenter::instance(), &stock});

    expectGolden(QStringLiteral("market_status"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("market_status"), {}));
    expectGolden(QStringLiteral("market_status_layout"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("market_status"), {{QStringLiteral("layout"), true}}));
    expectGolden(QStringLiteral("market_status_source"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("market_status"), {{QStringLiteral("source"), QStringLiteral("stock.video")}}));
    m_fixture->state.setMarketplace({});
    qunsetenv("DRIFT_MARKET_API_URL");
}

// The catalog is empty without a store index, so an unknown id is refused the same way every time.
void McpGoldenTest::addonDetailsUnknown()
{
    AddonManager manager;
    m_fixture->state.setAddonManager(&manager);
    expectGolden(QStringLiteral("addon_details_unknown"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("addon_details"), {{QStringLiteral("id"), QStringLiteral("no.such.addon")}}));
    m_fixture->state.setAddonManager(nullptr);
}

// The fixture's media paths are not decodable, so this builds its own two clips with ffmpeg, the
// way tst_mcp does, and skips where ffmpeg is missing. method "energy" forces level detection, so
// the result does not depend on whether the Silero VAD addon is installed.
void McpGoldenTest::duckUnder()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate the duck clips");
    const auto run = [&ffmpeg](const QStringList &args) {
        QProcess proc;
        proc.start(ffmpeg, QStringList{QStringLiteral("-y")} + args);
        return proc.waitForFinished(60000) && proc.exitCode() == 0;
    };
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString voice = dir.filePath(QStringLiteral("voice.wav"));
    QVERIFY(run({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                 QStringLiteral("sine=frequency=440:sample_rate=48000:duration=2"),
                 QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                 QStringLiteral("anullsrc=r=48000:cl=mono:d=2"),
                 QStringLiteral("-filter_complex"),
                 QStringLiteral("[0:a]volume=8[loud];[loud][1:a]concat=n=2:v=0:a=1[out]"),
                 QStringLiteral("-map"), QStringLiteral("[out]"), QStringLiteral("-c:a"),
                 QStringLiteral("pcm_s16le"), voice}));
    const QString bed = dir.filePath(QStringLiteral("bed.wav"));
    QVERIFY(run({QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                 QStringLiteral("sine=frequency=220:sample_rate=48000:duration=12"),
                 QStringLiteral("-c:a"), QStringLiteral("pcm_s16le"), bed}));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher dispatcher(&state);
    const auto place = [&dispatcher](const QString &path, const QJsonObject &extra) {
        const QJsonObject imported = dispatcher.applyOne(QStringLiteral("import_media"),
                                                         {{QStringLiteral("paths"), QJsonArray{path}}});
        if (!imported.value(QStringLiteral("ok")).toBool())
            return QString();
        QJsonObject args = extra;
        args.insert(QStringLiteral("asset"), imported.value(QStringLiteral("assets")).toArray().at(0).toObject()
                                                 .value(QStringLiteral("id")).toString());
        return dispatcher.applyOne(QStringLiteral("place_clip"), args).value(QStringLiteral("id")).toString();
    };
    const QString music = place(bed, {{QStringLiteral("at"), 0.0}});
    QVERIFY(!music.isEmpty());
    const QString speech = place(voice, {{QStringLiteral("at"), 2.0}, {QStringLiteral("new_track"), true}});
    QVERIFY(!speech.isEmpty());

    const QJsonObject reply = dispatcher.applyOne(
        QStringLiteral("duck_under"),
        {{QStringLiteral("clip"), music}, {QStringLiteral("over_clips"), QJsonArray{speech}},
         {QStringLiteral("amount"), 0.3}, {QStringLiteral("attack"), 0.12},
         {QStringLiteral("method"), QStringLiteral("energy")}});
    QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(dump(reply)));
    expectGolden(QStringLiteral("duck_under"), reply);

    const QJsonObject keys = dispatcher.applyOne(
        QStringLiteral("list_keyframes"),
        {{QStringLiteral("clip"), music}, {QStringLiteral("prop"), QStringLiteral("volume")}});
    expectGolden(QStringLiteral("duck_under_volume_keys"), keys.value(QStringLiteral("keys")));
}

// audio_rank is what searchAssetsBySound stores as assetSoundResult. The addon is not installed in
// the test profile, so the reply is the addon_missing error.
void McpGoldenTest::audioRankAddonMissing()
{
    expectGolden(QStringLiteral("audio_rank_addon_missing"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("audio_rank"), {{QStringLiteral("term"), QStringLiteral("dog")}}));
}

// get_camera_state on the fixture's camera: by clip, by time (the camera track), and where no camera covers.
void McpGoldenTest::cameraState()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("camera_state_clip"),
                 d.applyOne(QStringLiteral("get_camera_state"), {{QStringLiteral("clip"), QStringLiteral("clip-adjustment-camera")},
                                                                 {QStringLiteral("at"), 1.0}}));
    expectGolden(QStringLiteral("camera_state_time"),
                 d.applyOne(QStringLiteral("get_camera_state"), {{QStringLiteral("at"), 1.0}}));
    expectGolden(QStringLiteral("camera_state_inactive"),
                 d.applyOne(QStringLiteral("get_camera_state"), {{QStringLiteral("at"), 30.0}}));
}

// Scale presets are a fixed catalog, so their reply does not depend on the machine or the project.
void McpGoldenTest::exportPresets()
{
    expectGolden(QStringLiteral("list_export_presets"),
                 m_fixture->dispatcher.applyOne(QStringLiteral("list_export_presets"), {}));
}

// Only the scale and frame-rate lists: the codec lists in the same reply depend on the encoders
// this build has, so they cannot be pinned.
void McpGoldenTest::exportOptions()
{
    const QJsonObject reply = m_fixture->dispatcher.applyOne(QStringLiteral("list_export_options"), {});
    expectGolden(QStringLiteral("list_export_options_scales"), reply.value(QStringLiteral("scales")));
    expectGolden(QStringLiteral("list_export_options_fps"), reply.value(QStringLiteral("fps")));
}

// Ops whose replies read the transition, bookmark and multicam producers, on a fixture of their
// own so their edits stay out of the goldens above. Multicam needs a second video clip on another
// track, so one is added beside the image.
void McpGoldenTest::timelineOps()
{
    GoldenFixture fixture;
    const QString error = fixture.build();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    drift::mcp::McpDispatcher &d = fixture.dispatcher;

    expectGolden(QStringLiteral("update_bookmark"), d.applyOne(QStringLiteral("update_bookmark"), {{QStringLiteral("index"), 1}}));
    expectGolden(QStringLiteral("add_transition_replace"),
                 d.applyOne(QStringLiteral("add_transition"), {{QStringLiteral("clip"), fixture.clipId(QStringLiteral("video"))},
                                                               {QStringLiteral("kind"), QStringLiteral("dip")},
                                                               {QStringLiteral("duration"), 0.75}}));
    expectGolden(QStringLiteral("add_transition_no_neighbour"),
                 d.applyOne(QStringLiteral("add_transition"), {{QStringLiteral("clip"), fixture.clipId(QStringLiteral("audio"))}}));

    drift::Clip angle;
    angle.id = fixture.clipId(QStringLiteral("angle"));
    angle.name = QStringLiteral("angle");
    angle.type = drift::ClipType::Video;
    angle.assetId = QStringLiteral("asset-video");
    angle.path = QStringLiteral("/drift-golden/media/video.mp4");
    angle.timelineStart = drift::secondsToUs(4.0);
    angle.timelineDuration = drift::secondsToUs(5.0);
    angle.srcOut = angle.timelineDuration;
    fixture.state.project()->tracks()[5].clips.append(angle);
    d.applyOne(QStringLiteral("select_clips"),
               {{QStringLiteral("clips"), QJsonArray{fixture.clipId(QStringLiteral("video")), angle.id}}});
    expectGolden(QStringLiteral("setup_multicam"), d.applyOne(QStringLiteral("setup_multicam"), {}));
    expectGolden(QStringLiteral("multicam_state"),
                 d.inspect({{QStringLiteral("detail"), true}}).value(QStringLiteral("multicam")));
}

// Caption style cells, per-word cues with a cue style, text word roles, and the roles, caption and
// solid3d groups of a text style, each on a clip of its own so the optional keys show.
void McpGoldenTest::captions()
{
    drift::mcp::McpDispatcher &d = m_fixture->dispatcher;
    expectGolden(QStringLiteral("list_caption_styles"), d.applyOne(QStringLiteral("list_caption_styles"), {}));
    expectGolden(QStringLiteral("list_caption_styles_karaoke"),
                 d.applyOne(QStringLiteral("list_caption_styles"), {{QStringLiteral("chip"), QStringLiteral("karaoke")}}));
    expectGolden(QStringLiteral("list_caption_styles_q"),
                 d.applyOne(QStringLiteral("list_caption_styles"), {{QStringLiteral("q"), QStringLiteral("pop")}}));
    expectGolden(QStringLiteral("list_caption_styles_mine"),
                 d.applyOne(QStringLiteral("list_caption_styles"), {{QStringLiteral("chip"), QStringLiteral("mine")}}));

    AssetLibrary library;
    AppController state(&library);
    drift::mcp::McpDispatcher p(&state);
    const auto row = [&p](const QString &id, bool verbose) {
        return p.inspect({{QStringLiteral("clip"), id}, {QStringLiteral("verbose"), verbose}})
            .value(QStringLiteral("tracks")).toArray().at(0).toObject()
            .value(QStringLiteral("items")).toArray().at(0).toObject();
    };

    const QString sub = p.applyOne(QStringLiteral("add_subtitle_clip"), {{QStringLiteral("at"), 0.0}})
                            .value(QStringLiteral("id")).toString();
    QVERIFY(!sub.isEmpty());
    const QJsonArray words{
        QJsonObject{{QStringLiteral("start"), 0.0}, {QStringLiteral("end"), 0.4}, {QStringLiteral("text"), QStringLiteral("Hello")}},
        QJsonObject{{QStringLiteral("start"), 0.5}, {QStringLiteral("end"), 1.0}, {QStringLiteral("text"), QStringLiteral("bright")},
                    {QStringLiteral("role"), 2}, {QStringLiteral("emoji"), QStringLiteral("x")}, {QStringLiteral("hidden"), true},
                    {QStringLiteral("locked"), true}, {QStringLiteral("confidence"), 0.75},
                    {QStringLiteral("style"), QJsonObject{{QStringLiteral("color"), QStringLiteral("#ff0000ff")},
                                                          {QStringLiteral("scale"), 1.5}, {QStringLiteral("bold"), true},
                                                          {QStringLiteral("italic"), true}}}},
        QJsonObject{{QStringLiteral("start"), 1.1}, {QStringLiteral("end"), 1.5}, {QStringLiteral("text"), QStringLiteral("world")},
                    {QStringLiteral("role"), 0},
                    {QStringLiteral("style"), QJsonObject{{QStringLiteral("color"), QStringLiteral("#ff112233")},
                                                          {QStringLiteral("scale"), 1.0}}}}};
    const QJsonObject override{{QStringLiteral("pixelSize"), 120},
                               {QStringLiteral("fontFamily"), QStringLiteral("Golden Sans")},
                               {QStringLiteral("nested"), QJsonObject{{QStringLiteral("a"), 1}, {QStringLiteral("b"), QJsonArray{1, 2}}}}};
    expectGolden(QStringLiteral("set_subtitle_cues_words"),
                 scrubbed(p.applyOne(QStringLiteral("set_subtitle_cues"),
                                     {{QStringLiteral("clip"), sub},
                                      {QStringLiteral("cues"),
                                       QJsonArray{QJsonObject{{QStringLiteral("start"), 0.5}, {QStringLiteral("end"), 2.0},
                                                              {QStringLiteral("text"), QStringLiteral("Hello bright world")},
                                                              {QStringLiteral("words"), words},
                                                              {QStringLiteral("styleId"), QStringLiteral("golden-style")},
                                                              {QStringLiteral("styleOverride"), override}},
                                                  QJsonObject{{QStringLiteral("start"), 2.5}, {QStringLiteral("end"), 4.0},
                                                              {QStringLiteral("text"), QStringLiteral("Plain")}}}}})));
    expectGolden(QStringLiteral("subtitle_cue_words_verbose"), scrubbed(row(sub, true)));
    expectGolden(QStringLiteral("subtitle_cue_words_detail"), scrubbed(row(sub, false)));
    // Cues sent without words, styleId or styleOverride keep the ones the cue at the same index had.
    p.applyOne(QStringLiteral("set_subtitle_cues"),
               {{QStringLiteral("clip"), sub},
                {QStringLiteral("cues"),
                 QJsonArray{QJsonObject{{QStringLiteral("start"), 0.5}, {QStringLiteral("end"), 2.0}, {QStringLiteral("text"), QStringLiteral("Hello bright world")}},
                            QJsonObject{{QStringLiteral("start"), 2.5}, {QStringLiteral("end"), 4.0}, {QStringLiteral("text"), QStringLiteral("Plain")}}}}});
    expectGolden(QStringLiteral("subtitle_cue_words_kept"), scrubbed(row(sub, true)));

    const QString styled = p.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("Roles here now")},
                                                                   {QStringLiteral("at"), 10.0}})
                               .value(QStringLiteral("id")).toString();
    QVERIFY(!styled.isEmpty());
    const QJsonArray roles{
        QJsonObject{{QStringLiteral("colorEnabled"), true}, {QStringLiteral("color"), QStringLiteral("#ffff0000")},
                    {QStringLiteral("scale"), 1.2}, {QStringLiteral("weight"), 800}, {QStringLiteral("italic"), true},
                    {QStringLiteral("fontFamily"), QStringLiteral("Golden Sans")}, {QStringLiteral("strokeEnabled"), true},
                    {QStringLiteral("strokeColor"), QStringLiteral("#ff000000")}, {QStringLiteral("strokeWidth"), 3.0},
                    {QStringLiteral("highlight"), QJsonObject{{QStringLiteral("enabled"), true}}},
                    {QStringLiteral("underline"), QJsonObject{{QStringLiteral("enabled"), true}, {QStringLiteral("sweep"), true}}},
                    {QStringLiteral("emphasisAnimation"), QStringLiteral("golden-anim")}},
        QJsonObject{{QStringLiteral("scale"), 0.9}, {QStringLiteral("italic"), false}}};
    const QJsonObject caption{{QStringLiteral("chunking"), QStringLiteral("page")}, {QStringLiteral("wordsPerLine"), 3},
                              {QStringLiteral("linesPerPage"), 3}, {QStringLiteral("maxChars"), 30},
                              {QStringLiteral("pauseBreakMs"), 1500}, {QStringLiteral("positionY"), 0.8},
                              {QStringLiteral("caseOverride"), QStringLiteral("upper")}, {QStringLiteral("hidePunctuation"), true},
                              {QStringLiteral("emoji"), QStringLiteral("above")}, {QStringLiteral("autoEmphasis"), true}};
    const QJsonObject solid{{QStringLiteral("enabled"), true}, {QStringLiteral("depth"), 0.5}, {QStringLiteral("bevelSize"), 0.05},
                            {QStringLiteral("bevelSegments"), 4}, {QStringLiteral("bevelProfile"), QStringLiteral("chamfer")},
                            {QStringLiteral("sideColor"), QStringLiteral("#ff112233")}, {QStringLiteral("bevelColor"), QStringLiteral("#ff445566")},
                            {QStringLiteral("metallic"), 0.5}, {QStringLiteral("roughness"), 0.3}, {QStringLiteral("lightYaw"), -20.0},
                            {QStringLiteral("lightPitch"), 10.0}, {QStringLiteral("lightIntensity"), 2.0}, {QStringLiteral("ambient"), 0.5}};
    const QJsonObject setReply = p.applyOne(
        QStringLiteral("set_text"),
        {{QStringLiteral("clip"), styled},
         {QStringLiteral("wordRoles"), QJsonObject{{QStringLiteral("0"), -1}, {QStringLiteral("1"), 3}, {QStringLiteral("2"), 2}}},
         {QStringLiteral("style"), QJsonObject{{QStringLiteral("roles"), roles}, {QStringLiteral("caption"), caption},
                                               {QStringLiteral("solid3d"), solid}}}});
    QVERIFY2(setReply.value(QStringLiteral("ok")).toBool(true), qPrintable(dump(setReply)));
    expectGolden(QStringLiteral("text_roles_caption_solid3d"), scrubbed(row(styled, false)));
    expectGolden(QStringLiteral("text_roles_caption_solid3d_verbose"), scrubbed(row(styled, true)));

    // Only some keys of the groups set: the solid with its two colours left unset.
    const QString plain = p.applyOne(QStringLiteral("add_text"), {{QStringLiteral("text"), QStringLiteral("Plain solid")},
                                                                  {QStringLiteral("at"), 20.0}})
                              .value(QStringLiteral("id")).toString();
    QVERIFY(!plain.isEmpty());
    p.applyOne(QStringLiteral("set_text"),
               {{QStringLiteral("clip"), plain},
                {QStringLiteral("style"), QJsonObject{{QStringLiteral("solid3d"), QJsonObject{{QStringLiteral("enabled"), true}}},
                                                      {QStringLiteral("caption"), QJsonObject{{QStringLiteral("maxChars"), 20}}}}}});
    expectGolden(QStringLiteral("text_solid3d_defaults_verbose"), scrubbed(row(plain, true)));
}

int main(int argc, char **argv)
{
    // Every store the editor reads (user effects, presets, addons, settings) starts empty, so the
    // catalogs and defaults the goldens see don't depend on what this machine has installed.
    QTemporaryDir home;
    for (const char *var : {"XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME"})
        qputenv(var, QDir(home.path()).filePath(QString::fromLatin1(var)).toUtf8());
    // QStandardPaths test mode ignores XDG and keeps its stores under $HOME/.qttest.
    qputenv("HOME", home.path().toUtf8());
    // Extra package roots a developer may have set: only the packages staged with the test count.
    for (const char *var : {"DRIFT_EFFECTS_DIR", "DRIFT_AUDIO_EFFECTS_DIR", "DRIFT_TRANSITIONS_DIR", "DRIFT_ANIMATIONS_DIR",
                            "DRIFT_PROCEDURALS_DIR", "DRIFT_STICKERS_DIR", "DRIFT_TEMPLATES_DIR", "DRIFT_FONTS_DIR",
                            "DRIFT_EMOJI_FONT_DIR"})
        qunsetenv(var);
    QStandardPaths::setTestModeEnabled(true);
    QGuiApplication app(argc, argv);
    McpGoldenTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_mcp_golden.moc"
