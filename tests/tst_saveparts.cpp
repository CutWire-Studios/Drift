#include "core/CoreTestSupport.h"
#include "core/base/ZipArchive.h"
#include "core/project/Project.h"
#include "core/project/ProjectDiff.h"
#include "core/project/ProjectJson.h"
#include "core/project/SaveFileJson.h"
#include "core/project/folder/ProjectFolder.h"
#include "core/project/parts/Manifest.h"
#include "core/project/parts/PartValues.h"
#include "core/project/parts/SaveParts.h"
#include "engine/project/ProjectBundle.h"

#include <QBuffer>
#include <QDir>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QtTest>

#include <cmath>

using namespace drift;
using namespace drift::parts;

namespace {

const QString kData = QStringLiteral(DRIFT_TEST_DATA_DIR "/save-format/");
const QString kVideo = QStringLiteral("timeline/tracks/01-video-main/");

QJsonObject object(const QByteArray &json)
{
    return QJsonDocument::fromJson(json).object();
}

QByteArray toBytes(const QJsonObject &object)
{
    return projdir::canonicalJson(object);
}

// A value of the same kind that is not the default, or the value itself when it is a string: those are
// enums and names.
QJsonValue tweaked(const QJsonValue &value)
{
    if (value.isBool())
        return !value.toBool();
    if (value.isDouble()) {
        const double number = value.toDouble();
        return number == std::floor(number) ? QJsonValue(number + 1) : QJsonValue(number + 0.125);
    }
    if (value.isObject()) {
        QJsonObject out = value.toObject();
        for (const QString &key : out.keys())
            out.insert(key, tweaked(out.value(key)));
        return out;
    }
    return value;
}

const QHash<QString, QJsonValue> &richValues()
{
    static const QHash<QString, QJsonValue> values = [] {
        const QJsonObject in = object(R"({
            "opacity": {"keyframes": [{"timeUs": 0, "value": 0}, {"timeUs": 400000, "value": 0.8}]},
            "volume": {"keyframes": [{"timeUs": 0, "value": 0.5}]},
            "spatial": {"enabled": true, "x": {"keyframes": [{"timeUs": 0, "value": -2}, {"timeUs": 500000, "value": 2}]},
                        "y": {"keyframes": [], "value": 0.5}, "z": {"keyframes": [], "value": 3},
                        "width": {"keyframes": [], "value": 45}, "roomSend": {"keyframes": [], "value": 0.25},
                        "orbit": {"clockwise": false, "enabled": true, "phaseDegrees": 90, "secondsPerTurn": 4}},
            "blendMode": "multiply",
            "effects": [{"catalogId": "adjust.contrast", "parameters": {"contrast": 1.5}}],
            "audioEffects": [{"catalogId": "audio.gain", "parameters": {"gain": 2}}],
            "textContent": "Hello \"world\"\nline two",
            "textScript": "return text",
            "subtitleCues": [{"startUs": 0, "endUs": 500000, "text": "cue"}],
            "emoji": "1f600",
            "thumbnailPath": "/cache/thumb.png",
            "filmstripPath": "/cache/strip.png",
            "faceTrackPath": "/cache/face.bin",
            "depthPath": "/cache/depth.mp4",
            "fadeInCurve": "easeIn",
            "stabilizeMode": "bake"
        })");
        QHash<QString, QJsonValue> out;
        for (auto it = in.constBegin(); it != in.constEnd(); ++it)
            out.insert(it.key(), *it);
        return out;
    }();
    return values;
}

// A clip with every feature key at some other value than its default, as far as the reader takes it.
QJsonObject richClip(const QString &id, const QString &type, const QString &kind, int index)
{
    QJsonObject clip{{QStringLiteral("id"), id},
                     {QStringLiteral("type"), type},
                     {QStringLiteral("name"), QStringLiteral("Clip ") + id},
                     {QStringLiteral("timelineStartUs"), index * 1000000},
                     {QStringLiteral("timelineDurationUs"), 1000000},
                     {QStringLiteral("srcInUs"), 0},
                     {QStringLiteral("srcOutUs"), 1000000}};
    if (type == QLatin1String("adjustment"))
        clip.insert(QStringLiteral("adjustmentKind"), kind);
    const QJsonObject defaults = defaultClipJson(type, kind);
    for (const QString &key : defaults.keys()) {
        if (!featureOfKey(key))
            continue;
        QJsonObject more = clip;
        more.insert(key, richValues().value(key, tweaked(defaults.value(key))));
        if (readClipJson(more))
            clip = more;
        else
            clip.insert(key, defaults.value(key));
    }
    return clip;
}

QJsonObject track(const QString &id, const QString &type, const QString &name, const QJsonArray &clips)
{
    return {{QStringLiteral("id"), id}, {QStringLiteral("type"), type}, {QStringLiteral("name"), name},
            {QStringLiteral("clips"), clips}};
}

Project buildRichProject()
{
    QJsonArray tracks;
    QJsonArray video;
    int index = 0;
    for (const char *type : {"video", "image", "vector", "model3d", "pdf", "composite", "procedural", "generator"}) {
        QJsonObject clip = richClip(QStringLiteral("c-") + QLatin1String(type), QLatin1String(type), {}, index++);
        if (clip.value(QStringLiteral("type")) == QLatin1String("composite"))
            clip.insert(QStringLiteral("sequenceId"), QStringLiteral("seq-1"));
        if (index <= 2)
            clip.insert(QStringLiteral("assetId"), QStringLiteral("asset-a"));
        video.append(clip);
    }
    // And one that only has what it needs.
    video.append(QJsonObject{{QStringLiteral("id"), QStringLiteral("c-plain")}, {QStringLiteral("type"), QStringLiteral("video")},
                             {QStringLiteral("timelineStartUs"), 9000000}, {QStringLiteral("timelineDurationUs"), 1000000}});
    tracks.append(track(QStringLiteral("t-video"), QStringLiteral("video"), QStringLiteral("Main"), video));
    for (const char *type : {"audio", "text", "subtitle", "shape"}) {
        const QString name = QLatin1String(type);
        tracks.append(track(QStringLiteral("t-") + name, name, {},
                            {richClip(QStringLiteral("c-") + name, name, {}, 0)}));
    }
    index = 0;
    for (const char *kind : {"videoEffects", "audioEffects", "mask", "transform", "camera", "light", "environment"}) {
        const QString name = QLatin1String(kind);
        QJsonObject t = track(QStringLiteral("t-") + name, QStringLiteral("adjustment"), name,
                              {richClip(QStringLiteral("c-") + name, QStringLiteral("adjustment"), name, 0)});
        t.insert(QStringLiteral("adjustmentScope"),
                 name == QLatin1String("transform") ? QStringLiteral("range")
                 : name == QLatin1String("camera")  ? QStringLiteral("camera")
                 : name == QLatin1String("light") || name == QLatin1String("environment") ? QStringLiteral("light")
                                                                                              : QStringLiteral("allBelow"));
        tracks.append(t);
    }
    const QJsonObject doc{
        {QStringLiteral("version"), Project::kCurrentVersion},
        {QStringLiteral("id"), QStringLiteral("11111111-2222-3333-4444-555555555555")},
        {QStringLiteral("projectName"), QStringLiteral("Rich")},
        {QStringLiteral("author"), QStringLiteral("A")},
        {QStringLiteral("description"), QStringLiteral("D")},
        {QStringLiteral("createdAt"), QStringLiteral("2026-01-02T03:04:05.000Z")},
        {QStringLiteral("modifiedAt"), QStringLiteral("2026-01-02T03:04:06.000Z")},
        {QStringLiteral("fps"), 25},
        {QStringLiteral("spatialAudio"), QJsonObject{{QStringLiteral("ears"), QStringLiteral("custom-0123456789abcdef")},
                                                     {QStringLiteral("output"), QStringLiteral("speakers")},
                                                     {QStringLiteral("room"), QStringLiteral("livingRoom")}}},
        {QStringLiteral("workAreaInUs"), 100},
        {QStringLiteral("workAreaOutUs"), 5000000},
        {QStringLiteral("teleprompterScript"), QStringLiteral("say it")},
        {QStringLiteral("openSequenceTabs"), QJsonArray{QStringLiteral("seq-1")}},
        {QStringLiteral("beatSourceClipId"), QStringLiteral("c-audio")},
        {QStringLiteral("binFolders"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("f1")},
                                                              {QStringLiteral("name"), QStringLiteral("Folder")},
                                                              {QStringLiteral("parentId"), QString()}}}},
        {QStringLiteral("bookmarks"), QJsonArray{QJsonObject{{QStringLiteral("label"), QStringLiteral("hit")},
                                                             {QStringLiteral("timeUs"), 3000000}}}},
        {QStringLiteral("assets"),
         QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("asset-a")}, {QStringLiteral("name"), QStringLiteral("Intro")},
                                {QStringLiteral("kind"), QStringLiteral("video")}, {QStringLiteral("path"), QStringLiteral("/m/a.mp4")},
                                {QStringLiteral("durationUs"), 10000000}, {QStringLiteral("folderId"), QStringLiteral("f1")}},
                    QJsonObject{{QStringLiteral("id"), QStringLiteral("asset-b")}, {QStringLiteral("name"), QStringLiteral("Song")},
                                {QStringLiteral("kind"), QStringLiteral("audio")}, {QStringLiteral("path"), QStringLiteral("/m/b.wav")}}}},
        {QStringLiteral("sequences"),
         QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("seq-1")},
                                {QStringLiteral("tracks"),
                                 QJsonArray{track(QStringLiteral("s-video"), QStringLiteral("video"), {},
                                                  {richClip(QStringLiteral("s-clip"), QStringLiteral("video"), {}, 0)})}}}}},
        {QStringLiteral("tracks"), tracks},
    };
    auto project = Project::fromJson(doc);
    if (!project)
        qFatal("rich project: %s", qPrintable(project.error()));
    project->setTranscript(QStringLiteral("asset-a"), sampleTranscript());
    SourceRhythm rhythm;
    rhythm.source.path = QStringLiteral("/m/b.wav");
    rhythm.source.size = 10;
    rhythm.detected.durationSeconds = 4;
    rhythm.detected.bpm = 120;
    rhythm.detected.rhythmic = true;
    rhythm.detected.beats = {{.seconds = 0.5, .salience = 1.0f, .confidence = 0.5f, .bar = 0, .beatInBar = 0}};
    project->rhythm().append(rhythm);
    return *project;
}

// Finding out which keys each clip type takes is slow, and nearly every test wants one.
Project richProject()
{
    static const Project project = buildRichProject();
    return project;
}

drift::SaveParts richSave(const Project &project)
{
    drift::SaveParts save;
    save.session = readSessionJson(object(R"({"playheadUs": 1500000, "snapEnabled": false, "loopWorkArea": true})")).value();
    save.session->guides = readGuidesJson(object(R"({"enabled": true, "active": ["thirds"], "sets": []})")).value();
    save.recovery = json::wire::RecoveryMeta{QStringLiteral("/p/a.drift"), QStringLiteral("Rich"),
                                             QStringLiteral("2026-01-02T03:04:06.000Z"), std::nullopt};
    json::wire::HistoryDoc history;
    Project before = project;
    for (int i = 0; i < 4; ++i) {
        history.states.push_back(before.toDoc(false));
        before.tracks()[0].clips[0].name = QStringLiteral("state %1").arg(i);
    }
    for (int i = 0; i < 3; ++i)
        history.steps.push_back({i + 1, i, QStringLiteral("Step %1").arg(i)});
    history.index = 2;
    save.history = history;
    return save;
}

QJsonObject docOf(const Project &project)
{
    return project.toJson(true);
}

// Our table with `name` at `version`.
PartTable tableWith(const QString &name, int version, int minReader, const QList<Migration> &migrations)
{
    PartTable table = partTable();
    for (PartType &type : table) {
        if (type.name == name) {
            type.version = version;
            type.minReader = minReader;
            type.migrations = migrations;
        }
    }
    return table;
}

QByteArray withHeader(const QByteArray &bytes, int version, int minReader = 0, const QJsonObject &more = {})
{
    QJsonObject part = object(bytes);
    part.insert(QStringLiteral("$version"), version);
    if (minReader)
        part.insert(QStringLiteral("$minReader"), minReader);
    for (auto it = more.constBegin(); it != more.constEnd(); ++it)
        part.insert(it.key(), *it);
    return toBytes(part);
}

QByteArray zipOf(const QList<QPair<QString, QByteArray>> &files, bool deflate = true)
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    zip::Writer writer(&buffer);
    for (const auto &[path, bytes] : files) {
        if (const auto added = writer.addFile(path, bytes, deflate); !added)
            qFatal("%s", qPrintable(added.error()));
    }
    if (const auto done = writer.finish(); !done)
        qFatal("%s", qPrintable(done.error()));
    return buffer.data();
}

QList<QPair<QString, QByteArray>> zipSample()
{
    QByteArray noise(5000, Qt::Uninitialized);
    QRandomGenerator random(7);
    for (char &c : noise)
        c = char(random.bounded(256));
    return {{QStringLiteral("manifest.json"), QByteArray("{\"format\": 1}")},
            {QStringLiteral("timeline/tracks/01-video/track.json"), QByteArray("abc ").repeated(3000)},
            {QStringLiteral("media/n\u00f6ise.bin"), noise},
            {QStringLiteral("empty.txt"), QByteArray()}};
}

} // namespace

class TestSaveParts : public QObject
{
    Q_OBJECT

private slots:
    void zipRoundTrip();
    void zipRefusesBadPaths();
    void zip64Headers();
    void zipSalvagesWithoutCentralDirectory();
    void zipNeverReturnsWrongBytes();
    void everyClipKeyHasOneHome();
    void richProjectReachesEveryFeature();
    void roundTripsRichProject();
    void outputIsDeterministic();
    void prunesDefaultFeatures();
    void olderVersionIsMigrated();
    void audioVersionTwo();
    void projectVersionTwo();
    void sameVersionIsReadStrictly();
    void newerPartsAreToleratedSkippedOrRefused();
    void unknownClipTypeBecomesAPlaceholder();
    void damageCostsOnlyThePart_data();
    void damageCostsOnlyThePart();
    void damagedEntryCostsOneClipOneFeature();
    void noReadableTrackFails();
    void mirrorRepairs();
    void preservedPartsSurviveEditsElsewhere();
    void preservedPartsFollowTheirClips();
    void damagedHistoryIsDropped();
    void manifestRoundTrip();
    void readsFrozenParts();
    void readsLegacySample();
    void randomDamageNeverCrashes();
};

void TestSaveParts::zipRoundTrip()
{
    const auto files = zipSample();
    for (const bool deflate : {true, false}) {
        QByteArray bytes = zipOf(files, deflate);
        QCOMPARE(zipOf(files, deflate), bytes);
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::ReadOnly);
        bool complete = false;
        const auto entries = zip::readEntries(buffer, &complete);
        QVERIFY(entries.has_value());
        QVERIFY(complete);
        QCOMPARE(entries->size(), files.size());
        for (int i = 0; i < files.size(); ++i) {
            QCOMPARE(entries->at(i).path, files.at(i).first);
            QByteArray out;
            QVERIFY(zip::extractEntry(buffer, entries->at(i), out));
            QCOMPARE(out, files.at(i).second);
            QBuffer sink;
            sink.open(QIODevice::WriteOnly);
            QVERIFY(zip::extractEntryTo(buffer, entries->at(i), sink).has_value());
            QCOMPARE(sink.data(), files.at(i).second);
            if (out.size() > 1)
                QVERIFY(!zip::extractEntry(buffer, entries->at(i), out, 1));
        }
    }

    QByteArray source(200000, 'x');
    QBuffer from(&source);
    from.open(QIODevice::ReadOnly);
    QBuffer to;
    to.open(QIODevice::ReadWrite);
    zip::Writer writer(&to);
    QVERIFY(writer.addStream(QStringLiteral("media/x"), from, source.size()).has_value());
    from.seek(0);
    QVERIFY(!writer.addStream(QStringLiteral("media/short"), from, source.size() + 1).has_value());
}

void TestSaveParts::zipRefusesBadPaths()
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    zip::Writer writer(&buffer);
    for (const char *path : {"../a", "a/../../b", "/etc/x", "C:/x", "a\\..\\b", ""}) {
        QVERIFY2(!zip::isSafePath(QLatin1String(path)), path);
        QVERIFY2(!writer.addFile(QLatin1String(path), "x").has_value(), path);
    }
    QVERIFY(writer.addFile(QStringLiteral("a..b/c"), "x").has_value());
    QVERIFY(!writer.addFile(QStringLiteral("a..b/c"), "y").has_value());
}

void TestSaveParts::zip64Headers()
{
    zip::Entry entry;
    entry.path = QStringLiteral("media/big.mov");
    entry.crc = 0x12345678;
    entry.compressedSize = entry.uncompressedSize = 5'000'000'000ull;
    entry.localOffset = 9'000'000'000ull;

    QByteArray local = zip::detail::encodeLocalHeader(entry);
    zip::Entry back;
    qsizetype length = 0;
    QVERIFY(zip::detail::decodeLocalHeader(local, &back, &length));
    QCOMPARE(length, local.size());
    QCOMPARE(back.path, entry.path);
    QCOMPARE(back.crc, entry.crc);
    QCOMPARE(back.uncompressedSize, entry.uncompressedSize);
    QCOMPARE(back.compressedSize, entry.compressedSize);

    // Each field alone too: the extra block holds only those that do not fit.
    for (int mask = 0; mask < 8; ++mask) {
        zip::Entry some = entry;
        if (mask & 1)
            some.uncompressedSize = 10;
        if (mask & 2)
            some.compressedSize = 9;
        if (mask & 4)
            some.localOffset = 8;
        const QByteArray central = zip::detail::encodeCentralHeader(some);
        back = {};
        QVERIFY(zip::detail::decodeCentralHeader(central, &back, &length));
        QCOMPARE(length, central.size());
        QCOMPARE(back.uncompressedSize, some.uncompressedSize);
        QCOMPARE(back.compressedSize, some.compressedSize);
        QCOMPARE(back.localOffset, some.localOffset);
        for (qsizetype cut = 0; cut < central.size(); ++cut)
            QVERIFY(!zip::detail::decodeCentralHeader(QByteArrayView(central).first(cut), &back, &length));
    }

    QVERIFY(!zip::detail::encodeEnd(10, 1000, 2000).contains("PK\x06\x06"));
    QVERIFY(zip::detail::encodeEnd(70000, 1000, 2000).contains("PK\x06\x06"));
    QVERIFY(zip::detail::encodeEnd(10, 1000, 5'000'000'000ull).contains("PK\x06\x07"));

    // The end record of a ZIP64 archive is really used: more entries than the old one can count.
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    zip::Writer writer(&buffer);
    for (int i = 0; i < 66000; ++i)
        QVERIFY(writer.addFile(QString::number(i), QByteArray(), false).has_value());
    QVERIFY(writer.finish().has_value());
    bool complete = false;
    const auto entries = zip::readEntries(buffer, &complete);
    QVERIFY(entries.has_value());
    QVERIFY(complete);
    QCOMPARE(entries->size(), 66000);
}

void TestSaveParts::zipSalvagesWithoutCentralDirectory()
{
    // An archive inside must not add entries of its own.
    auto files = zipSample();
    files.insert(2, {QStringLiteral("media/inner.zip"), zipOf({{QStringLiteral("hidden.txt"), "hidden"}})});
    const QByteArray whole = zipOf(files);
    QByteArray cut = whole.left(whole.indexOf("PK\x01\x02", whole.lastIndexOf("PK\x03\x04")));
    QBuffer buffer(&cut);
    buffer.open(QIODevice::ReadOnly);
    bool complete = true;
    const auto listed = zip::readEntries(buffer, &complete);
    QVERIFY(!listed.has_value() || !complete);
    const QList<zip::Entry> found = zip::scanEntries(buffer);
    QStringList paths;
    for (const zip::Entry &entry : found) {
        paths.append(entry.path);
        QByteArray out;
        QVERIFY(zip::extractEntry(buffer, entry, out));
        for (const auto &[path, bytes] : files) {
            if (path == entry.path)
                QCOMPARE(out, bytes);
        }
    }
    QVERIFY(!paths.contains(QStringLiteral("hidden.txt")));
    for (const auto &[path, bytes] : files)
        QVERIFY2(paths.contains(path), qPrintable(path));
}

void TestSaveParts::zipNeverReturnsWrongBytes()
{
    const auto files = zipSample();
    const QByteArray whole = zipOf(files);
    QHash<QString, QByteArray> truth;
    for (const auto &[path, bytes] : files)
        truth.insert(path, bytes);
    const auto check = [&](QByteArray damaged) {
        QBuffer buffer(&damaged);
        buffer.open(QIODevice::ReadOnly);
        const auto listed = zip::readEntries(buffer);
        for (const QList<zip::Entry> &entries : {listed.value_or(QList<zip::Entry>()), zip::scanEntries(buffer)}) {
            for (const zip::Entry &entry : entries) {
                QByteArray out;
                if (zip::extractEntry(buffer, entry, out) && truth.contains(entry.path) && out != truth.value(entry.path))
                    return false;
            }
        }
        return true;
    };
    for (qsizetype size = 0; size < whole.size(); size += size < 400 || size > whole.size() - 400 ? 1 : 37)
        QVERIFY2(check(whole.left(size)), qPrintable(QStringLiteral("cut at %1").arg(size)));
    QRandomGenerator random(20260102);
    for (int i = 0; i < 4000; ++i) {
        QByteArray damaged = whole;
        // Half of them in the directory, which is a small part of the file.
        const qsizetype from = i % 2 ? 0 : whole.size() - 500;
        const qsizetype at = from + random.bounded(int(whole.size() - from));
        damaged[at] = char(damaged.at(at) ^ (1 << random.bounded(8)));
        QVERIFY2(check(damaged), qPrintable(QStringLiteral("bit flip at %1").arg(at)));
    }
}

void TestSaveParts::everyClipKeyHasOneHome()
{
    QStringList known;
    for (const std::string_view key : glz::reflect<Clip>::keys)
        known.append(QString::fromUtf8(key.data(), qsizetype(key.size())));
    QStringList problems;
    for (const QString &key : std::as_const(known)) {
        // Only in memory: a placeholder is written as the clip it stands for.
        if (key == QLatin1String("unsupported"))
            continue;
        int homes = clipCoreKeys().count(key);
        for (const ClipFeature &feature : clipFeatures())
            homes += feature.keys.count(key);
        if (homes != 1)
            problems.append(QStringLiteral("%1 is in %2 places").arg(key).arg(homes));
    }
    QStringList listed = clipCoreKeys();
    for (const ClipFeature &feature : clipFeatures())
        listed += feature.keys;
    for (const QString &key : std::as_const(listed)) {
        if (!known.contains(key))
            problems.append(key + QStringLiteral(" is not a clip key"));
    }
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))
                                            + QStringLiteral(" (see clipFeatures() in core/project/parts/PartTypes.cpp)")));
}

void TestSaveParts::richProjectReachesEveryFeature()
{
    QSet<QString> written;
    const PartSet files = writeParts(richProject(), richSave(richProject()));
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        const QJsonObject part = object(*it);
        const QString type = part.value(QStringLiteral("$type")).toString();
        QCOMPARE(partHeader(partTable(), it.key(), part).state,
                 it.key().startsWith(QLatin1String("history/objects/")) ? PartHeader::State::Unknown : PartHeader::State::Sound);
        written.insert(type);
        const ClipFeature *feature = findClipFeature(type);
        if (!feature)
            continue;
        // Written with all its keys, but for those only some types have.
        for (const QJsonValue &entry : part.value(QStringLiteral("clips")).toObject()) {
            for (const QString &key : feature->keys)
                QVERIFY2(entry.toObject().contains(key) || clipTypeKeys().contains(key), qPrintable(it.key() + QLatin1Char(' ') + key));
        }
    }
    for (const PartType &type : partTable())
        QVERIFY2(written.contains(type.name), qPrintable(type.name));
}

void TestSaveParts::roundTripsRichProject()
{
    const Project project = richProject();
    const drift::SaveParts save = richSave(project);
    const auto loaded = readParts(writeParts(project, save));
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    QVERIFY2(loaded->report.isEmpty(), qPrintable((loaded->report.lost + loaded->report.newer).join(QLatin1Char(' '))));
    QVERIFY(loaded->preserved.isEmpty());
    QCOMPARE(docOf(loaded->project), docOf(project));
    QVERIFY(loaded->session.has_value());
    QCOMPARE(sessionJson(*loaded->session), sessionJson(*save.session));
    QVERIFY(loaded->recovery.has_value());
    QCOMPARE(recoveryJson(*loaded->recovery), recoveryJson(*save.recovery));
    QVERIFY(loaded->history.has_value());
    QCOMPARE(loaded->history->index, 2);
    QCOMPARE(loaded->history->steps.size(), 3);
    QCOMPARE(loaded->history->steps.at(1).text, QStringLiteral("Step 1"));
    QCOMPARE(loaded->history->states.size(), 4);
    for (int i = 0; i < 4; ++i)
        QCOMPARE(loaded->history->states.at(i).toJson(false),
                 Project::fromDoc(save.history->states.at(size_t(i)), Project::kCurrentVersion)->toJson(false));

    // The folder form of the same code.
    WriteOptions folder;
    folder.forFolder = true;
    const PartSet files = writeParts(project, save, folder);
    QVERIFY(!files.contains(QStringLiteral("session.json")));
    QVERIFY(!files.contains(QStringLiteral("history/steps.json")));
    const auto joined = projdir::joinProject(files);
    QVERIFY2(joined.ok, joined.problems.isEmpty() ? "" : qPrintable(joined.problems.first().message));
    QCOMPARE(docOf(Project::fromJson(joined.doc).value()), docOf(project));
}

void TestSaveParts::outputIsDeterministic()
{
    const Project project = richProject();
    const PartSet files = writeParts(project, richSave(project));
    QCOMPARE(writeParts(project, richSave(project)), files);
    const auto loaded = readParts(files);
    QVERIFY(loaded.has_value());
    PartSet again = writeParts(loaded->project, richSave(project));
    QCOMPARE(again, files);
    // Nearly equal undo states share what they have in common.
    int objects = 0;
    for (const QString &path : files.keys())
        objects += path.startsWith(QLatin1String("history/objects/"));
    const int perState = int(files.size()) - objects;
    QVERIFY2(objects < perState + 8, qPrintable(QString::number(objects)));
}

void TestSaveParts::prunesDefaultFeatures()
{
    const PartSet files = writeParts(richProject(), {});
    int seen = 0;
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        if (!it.key().startsWith(kVideo) || it.key().endsWith(QLatin1String("track.json")))
            continue;
        ++seen;
        QVERIFY(!object(*it).value(QStringLiteral("clips")).toObject().contains(QStringLiteral("c-plain")));
    }
    QVERIFY(seen > 5);

    // A new clip of each type has no features.
    for (const char *type : {"video", "audio", "image", "text", "subtitle", "shape"}) {
        Project project;
        project.tracks().clear();
        Track t = namedTrack(TrackType::Video, QStringLiteral("t"));
        Clip clip;
        clip.id = QStringLiteral("c");
        clip.type = clipTypeFromString(QLatin1String(type));
        clip.timelineDuration = secondsToUs(1);
        t.clips.append(clip);
        project.tracks().append(t);
        for (const QString &path : writeParts(project, {}).keys())
            QVERIFY2(!path.startsWith(QLatin1String("timeline/")) || path.endsWith(QLatin1String("/track.json")), qPrintable(path));
    }
}

void TestSaveParts::olderVersionIsMigrated()
{
    // As if effects were at version 3 and called their list "chain" in 1 and "stack" in 2.
    const auto rename = [](const QString &from, const QString &to) {
        return [from, to](QJsonObject &part) {
            QJsonObject clips = part.value(QStringLiteral("clips")).toObject();
            for (const QString &id : clips.keys()) {
                QJsonObject clip = clips.value(id).toObject();
                clip.insert(to, clip.take(from));
                clips.insert(id, clip);
            }
            part.insert(QStringLiteral("clips"), clips);
        };
    };
    const PartTable table = tableWith(QStringLiteral("effects"), 3, 3,
                                      {rename(QStringLiteral("chain"), QStringLiteral("stack")),
                                       rename(QStringLiteral("stack"), QStringLiteral("effects"))});
    const Project project = richProject();
    const PartSet now = writeParts(project, {}, {.table = &table});
    const QString path = kVideo + QStringLiteral("effects.json");
    QCOMPARE(object(now.value(path)).value(QStringLiteral("$version")).toInt(), 3);
    for (const int version : {1, 2}) {
        PartSet old = now;
        QJsonObject part = object(old.value(path));
        rename(QStringLiteral("effects"), version == 1 ? QStringLiteral("chain") : QStringLiteral("stack"))(part);
        part.insert(QStringLiteral("$version"), version);
        old.insert(path, toBytes(part));
        const auto loaded = readParts(old, {.table = &table});
        QVERIFY(loaded.has_value());
        QVERIFY2(loaded->report.isEmpty(), qPrintable(loaded->report.lost.join(QLatin1Char(' '))));
        QCOMPARE(docOf(loaded->project), docOf(project));
    }
}

void TestSaveParts::sameVersionIsReadStrictly()
{
    const Project project = richProject();
    PartSet files = writeParts(project, {});
    const QString path = QStringLiteral("markers.json");
    files.insert(path, withHeader(files.value(path), 1, 0, {{QStringLiteral("markers"), QStringLiteral("none")}}));
    const auto loaded = readParts(files);
    QVERIFY(loaded.has_value());
    // Not one marker, but nothing else is touched.
    QJsonObject expected = docOf(project);
    expected.insert(QStringLiteral("bookmarks"), QJsonArray());
    QCOMPARE(docOf(loaded->project), expected);
    QCOMPARE(loaded->report.lost, QStringList{path});
}

void TestSaveParts::newerPartsAreToleratedSkippedOrRefused()
{
    const Project project = richProject();
    const PartSet files = writeParts(project, richSave(project));
    const QJsonObject extra{{QStringLiteral("somethingNew"), QJsonObject{{QStringLiteral("a"), 1}}}};

    // $minReader at our version: read without what is new, for every type that is one file.
    for (const QString &path : {QStringLiteral("project.json"), QStringLiteral("bin.json"), QStringLiteral("markers.json"),
                                QStringLiteral("guides.json"), QStringLiteral("session.json"), QStringLiteral("rhythm.json"),
                                kVideo + QStringLiteral("track.json"), kVideo + QStringLiteral("text.json"),
                                QStringLiteral("assets/asset-a-intro.json"), QStringLiteral("transcripts/asset-a.json")}) {
        if (!files.contains(path))
            continue;
        PartSet newer = files;
        const int ours = object(files.value(path)).value(QStringLiteral("$version")).toInt();
        newer.insert(path, withHeader(files.value(path), ours + 1, ours, extra));
        const auto loaded = readParts(newer);
        QVERIFY2(loaded.has_value(), qPrintable(path));
        QVERIFY2(loaded->report.isEmpty(), qPrintable(path + QLatin1Char(' ') + (loaded->report.lost + loaded->report.newer).join(QLatin1Char(' '))));
        QCOMPARE(docOf(loaded->project), docOf(project));
        // Unedited, it is written back as it was.
        const PartSet saved = writeParts(loaded->project, richSave(project), {.preserved = &loaded->preserved});
        QVERIFY2(saved.value(path) == newer.value(path), qPrintable(path));
    }

    // Not readable by us: an optional part is skipped, an essential one refuses the project.
    PartSet newer = files;
    const QString effects = kVideo + QStringLiteral("effects.json");
    newer.insert(effects, withHeader(files.value(effects), 2, 0, extra));
    const auto skipped = readParts(newer);
    QVERIFY(skipped.has_value());
    QCOMPARE(skipped->report.newer, QStringList{effects});
    QVERIFY(skipped->report.lost.isEmpty());
    QVERIFY(skipped->project.tracks().at(0).clips.at(0).effects.isEmpty());
    for (const QString &path : {QStringLiteral("project.json"), kVideo + QStringLiteral("track.json"),
                                QStringLiteral("sequences/seq-1/sequence.json")}) {
        PartSet refused = files;
        QJsonObject part = object(files.value(path));
        part.remove(QStringLiteral("$minReader"));
        refused.insert(path, withHeader(toBytes(part), part.value(QStringLiteral("$version")).toInt() + 1));
        const auto loaded = readParts(refused);
        QVERIFY2(!loaded.has_value(), qPrintable(path));
        QVERIFY(loaded.error().contains(QLatin1String("newer version")));
    }

    // Unknown type and unknown path.
    newer = files;
    newer.insert(kVideo + QStringLiteral("glow.json"), QByteArray("{\"$type\": \"glow\", \"$version\": 1}"));
    newer.insert(QStringLiteral("extras/blob.bin"), QByteArray("\x00\x01", 2));
    const auto unknown = readParts(newer);
    QVERIFY(unknown.has_value());
    QCOMPARE(docOf(unknown->project), docOf(project));
    const PartSet saved = writeParts(unknown->project, {}, {.preserved = &unknown->preserved});
    QCOMPARE(saved.value(kVideo + QStringLiteral("glow.json")), newer.value(kVideo + QStringLiteral("glow.json")));
    QCOMPARE(saved.value(QStringLiteral("extras/blob.bin")), newer.value(QStringLiteral("extras/blob.bin")));
}

void TestSaveParts::unknownClipTypeBecomesAPlaceholder()
{
    PartSet files = writeParts(richProject(), {});
    const QString path = kVideo + QStringLiteral("track.json");
    QJsonObject part = object(files.value(path));
    QJsonArray clips = part.value(QStringLiteral("clips")).toArray();
    QJsonObject clip = clips.first().toObject();
    clip.insert(QStringLiteral("type"), QStringLiteral("hologram"));
    clip.insert(QStringLiteral("beam"), QJsonObject{{QStringLiteral("power"), 11}});
    clips.replace(0, clip);
    part.insert(QStringLiteral("clips"), clips);
    files.insert(path, toBytes(part));

    auto loaded = readParts(files);
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    QVERIFY(loaded->report.lost.isEmpty());
    QCOMPARE(loaded->report.newer, QStringList{path + QStringLiteral("#c-video")});
    Project &project = loaded->project;
    const Clip held = project.tracks().at(0).clips.at(0);
    QVERIFY(!held.enabled);
    QCOMPARE(held.generatedBy, QStringLiteral("unsupported:hologram")); // what locks it
    QVERIFY(!held.unsupported.isEmpty());

    // Saved as it was, through the in-memory document (undo, autosave) too.
    const auto same = [&](const Project &from) { return writeParts(from, {}).value(path) == files.value(path); };
    QVERIFY(same(project));
    QVERIFY(same(Project::fromJson(project.toJson(true)).value()));
    QVERIFY(diffProjects(project, Project::fromJson(project.toJson(true)).value()).isEmpty());
    QCOMPARE(writeParts(project, {}), files);

    // Moving it moves the clip it stands for.
    const Project before = project;
    project.tracks()[0].clips[0].timelineStart = secondsToUs(20);
    QVERIFY(!diffProjects(before, project).isEmpty());
    const QJsonArray saved = object(writeParts(project, {}).value(path)).value(QStringLiteral("clips")).toArray();
    clip.insert(QStringLiteral("timelineStartUs"), 20000000);
    QCOMPARE(saved.first().toObject(), clip);
}

void TestSaveParts::damageCostsOnlyThePart_data()
{
    QTest::addColumn<QString>("path");
    QSet<QString> types;
    for (const QString &path : writeParts(richProject(), richSave(richProject()), {.includeHistory = false}).keys()) {
        if (types.contains(partTypeForPath(path)))
            continue;
        types.insert(partTypeForPath(path));
        QTest::newRow(qPrintable(path)) << path;
    }
}

void TestSaveParts::damageCostsOnlyThePart()
{
    QFETCH(QString, path);
    const Project project = richProject();
    const drift::SaveParts save = richSave(project);
    const PartSet files = writeParts(project, save, {.includeHistory = false});
    const QByteArray sound = files.value(path);
    for (const QByteArray &damage : {QByteArray(), sound.left(sound.size() / 2), QByteArray("[]"), QByteArray(50, '\0')}) {
        PartSet damaged = files;
        damaged.insert(path, damage);
        const auto loaded = readParts(damaged);
        QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
        QCOMPARE(loaded->report.lost, QStringList{path});
        drift::SaveParts again;
        again.session = loaded->session;
        again.recovery = loaded->recovery;
        const QList<QByteArray> kept = writeParts(loaded->project, again).values();
        const QString type = partTypeForPath(path);
        const QString dir = trackDirOf(path);
        for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
            // What the part owns: a track its features, an asset its transcript and its place in the bin.
            const QString other = partTypeForPath(it.key());
            if (it.key() == path || (type == QLatin1String("track") && trackDirOf(it.key()) == dir)
                || (type == QLatin1String("asset") && (other == QLatin1String("bin") || other == QLatin1String("transcript"))))
                continue;
            QVERIFY2(kept.contains(*it), qPrintable(it.key()));
        }
    }
}

void TestSaveParts::damagedEntryCostsOneClipOneFeature()
{
    const Project project = richProject();
    const PartSet files = writeParts(project, {});
    const QString path = kVideo + QStringLiteral("transform.json");
    for (const QJsonObject &bad : {QJsonObject{{QStringLiteral("opacity"), QStringLiteral("high")}},
                                   QJsonObject{{QStringLiteral("notAKey"), 1}}}) {
        PartSet damaged = files;
        QJsonObject part = object(files.value(path));
        QJsonObject clips = part.value(QStringLiteral("clips")).toObject();
        clips.insert(QStringLiteral("c-image"), bad);
        part.insert(QStringLiteral("clips"), clips);
        damaged.insert(path, toBytes(part));
        const auto loaded = readParts(damaged);
        QVERIFY(loaded.has_value());
        QCOMPARE(loaded->report.lost, QStringList{path + QStringLiteral("#c-image")});
        const PartSet kept = writeParts(loaded->project, {});
        QJsonObject expected = object(files.value(path)).value(QStringLiteral("clips")).toObject();
        expected.remove(QStringLiteral("c-image"));
        QCOMPARE(object(kept.value(path)).value(QStringLiteral("clips")).toObject(), expected);
        for (auto it = files.constBegin(); it != files.constEnd(); ++it)
            QVERIFY2(it.key() == path || kept.value(it.key()) == *it, qPrintable(it.key()));
    }

    // A clip whose core is bad is gone, alone.
    PartSet damaged = files;
    const QString trackPath = kVideo + QStringLiteral("track.json");
    QJsonObject part = object(files.value(trackPath));
    QJsonArray clips = part.value(QStringLiteral("clips")).toArray();
    QJsonObject clip = clips.at(1).toObject();
    clip.insert(QStringLiteral("timelineStartUs"), QStringLiteral("late"));
    clips.replace(1, clip);
    part.insert(QStringLiteral("clips"), clips);
    damaged.insert(trackPath, toBytes(part));
    const auto loaded = readParts(damaged);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->report.lost, QStringList{trackPath + QStringLiteral("#c-image")});
    QCOMPARE(loaded->project.tracks().at(0).clips.size(), project.tracks().at(0).clips.size() - 1);
}

void TestSaveParts::noReadableTrackFails()
{
    const PartSet files = writeParts(richProject(), {});
    PartSet none = files;
    PartSet broken = files;
    QStringList damaged;
    for (const QString &path : files.keys()) {
        if (partTypeForPath(path) != QLatin1String("track"))
            continue;
        none.remove(path);
        broken.insert(path, "?");
        damaged.append(path);
    }
    QVERIFY(!readParts(broken).has_value());
    QVERIFY(!readParts(none, {.damaged = damaged}).has_value());
    QVERIFY(!readParts({}).has_value());
    // An empty timeline is not damage; it opens as a new project's.
    Project empty;
    empty.tracks().clear();
    const auto loaded = readParts(writeParts(empty, {}));
    QVERIFY(loaded.has_value());
    QVERIFY(loaded->report.isEmpty());
    QCOMPARE(loaded->project.tracks().size(), Project().tracks().size());
}

void TestSaveParts::mirrorRepairs()
{
    const Project project = richProject();
    const PartSet files = writeParts(project, richSave(project), {.includeHistory = false});
    PartSet damaged = files;
    const QString effects = kVideo + QStringLiteral("effects.json");
    const QString trackPath = kVideo + QStringLiteral("track.json");
    damaged.insert(QStringLiteral("project.json"), "x");
    damaged.insert(trackPath, files.value(trackPath).left(100));
    damaged.remove(effects); // failed its hash
    const auto loaded = readParts(damaged, {.mirror = files, .damaged = {effects}});
    QVERIFY(loaded.has_value());
    QCOMPARE(docOf(loaded->project), docOf(project));
    QVERIFY(loaded->report.lost.isEmpty());
    QCOMPARE(loaded->report.repaired, (QStringList{QStringLiteral("project.json"), effects, trackPath}));

    // Both project.json copies gone: name and id come from the manifest.
    PartSet mirror = files;
    mirror.remove(QStringLiteral("project.json"));
    damaged = files;
    damaged.remove(QStringLiteral("project.json"));
    const auto named = readParts(damaged, {.mirror = mirror, .damaged = {QStringLiteral("project.json")},
                                           .projectName = QStringLiteral("From manifest"), .projectId = project.id()});
    QVERIFY(named.has_value());
    QCOMPARE(named->report.lost, QStringList{QStringLiteral("project.json")});
    QCOMPARE(named->project.name(), QStringLiteral("From manifest"));
    QCOMPARE(named->project.id(), project.id());
    QCOMPARE(named->project.tracks().size(), project.tracks().size());
}

void TestSaveParts::preservedPartsSurviveEditsElsewhere()
{
    const Project original = richProject();
    PartSet files = writeParts(original, {});
    const QString masks = kVideo + QStringLiteral("masks.json");
    const QString markers = QStringLiteral("markers.json");
    const QString glow = kVideo + QStringLiteral("glow.json");
    const QString tolerant = kVideo + QStringLiteral("speed.json");
    files.insert(masks, withHeader(files.value(masks), 4));
    files.insert(markers, withHeader(files.value(markers), 4));
    files.insert(glow, QByteArray("{\"$type\":\"glow\",\"$version\":2,\"clips\":{\"c-video\":{\"x\":1}}}"));
    files.insert(tolerant, withHeader(files.value(tolerant), 2, 1, {{QStringLiteral("easing"), QStringLiteral("new")}}));

    // Several saves and loads, each with an edit in another part.
    PartSet disk = files;
    for (int i = 0; i < 3; ++i) {
        auto loaded = readParts(disk);
        QVERIFY(loaded.has_value());
        QVERIFY(loaded->report.lost.isEmpty());
        loaded->project.tracks()[0].clips[2].name = QStringLiteral("edit %1").arg(i);
        loaded->project.tracks()[0].name = QStringLiteral("Name %1").arg(i);
        disk = writeParts(loaded->project, {}, {.preserved = &loaded->preserved});
        const QString dir = QStringLiteral("timeline/tracks/01-video-name-%1/").arg(i);
        QCOMPARE(disk.value(dir + QStringLiteral("masks.json")), files.value(masks));
        QCOMPARE(disk.value(dir + QStringLiteral("glow.json")), files.value(glow));
        QCOMPARE(disk.value(dir + QStringLiteral("speed.json")), files.value(tolerant));
        QCOMPARE(disk.value(markers), files.value(markers));
    }

    // Editing what a part is about: ours replaces a part we could read, and goes beside one we could not.
    auto loaded = readParts(disk);
    QVERIFY(loaded.has_value());
    QVERIFY(loaded->project.bookmarks().isEmpty());
    Bookmark mine;
    mine.label = QStringLiteral("mine");
    loaded->project.bookmarks().append(mine);
    loaded->project.tracks()[0].clips[0].speed = 3.0;
    disk = writeParts(loaded->project, {}, {.preserved = &loaded->preserved});
    QCOMPARE(disk.value(markers), files.value(markers));
    QVERIFY(disk.contains(QStringLiteral("markers.v1.json")));
    QCOMPARE(object(disk.value(QStringLiteral("timeline/tracks/01-video-name-2/speed.json"))).value(QStringLiteral("$version")).toInt(), 1);
    loaded = readParts(disk);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->project.bookmarks().size(), 1);
    QCOMPARE(loaded->project.bookmarks().first().label, QStringLiteral("mine"));
    loaded->project.bookmarks()[0].label = QStringLiteral("again");
    const PartSet twice = writeParts(loaded->project, {}, {.preserved = &loaded->preserved});
    QCOMPARE(twice.value(markers), files.value(markers));
    QVERIFY(twice.value(QStringLiteral("markers.v1.json")).contains("again"));
}

void TestSaveParts::preservedPartsFollowTheirClips()
{
    PartSet files = writeParts(richProject(), {});
    const QString glow = kVideo + QStringLiteral("glow.json");
    files.insert(glow, QByteArray("{\"$type\":\"glow\",\"$version\":2,\"clips\":{\"c-video\":{\"x\":1},\"c-image\":{\"x\":2},\"c-pdf\":{\"x\":3}}}"));
    auto loaded = readParts(files);
    QVERIFY(loaded.has_value());
    Project &project = loaded->project;
    // c-image goes away, c-pdf moves to the next track.
    const Clip pdf = project.tracks()[0].clips.takeAt(4);
    QCOMPARE(pdf.id, QStringLiteral("c-pdf"));
    project.tracks()[0].clips.removeAt(1);
    project.tracks()[1].clips.append(pdf);
    const PartSet saved = writeParts(project, {}, {.preserved = &loaded->preserved});
    QCOMPARE(object(saved.value(glow)).value(QStringLiteral("clips")).toObject().keys(), QStringList{QStringLiteral("c-video")});
    QCOMPARE(object(saved.value(glow)).value(QStringLiteral("$version")).toInt(), 2);
    QCOMPARE(object(saved.value(QStringLiteral("timeline/tracks/02-audio/glow.json"))).value(QStringLiteral("clips")).toObject().keys(),
             QStringList{QStringLiteral("c-pdf")});

    project.tracks().removeFirst();
    const PartSet without = writeParts(project, {}, {.preserved = &loaded->preserved});
    for (auto it = without.constBegin(); it != without.constEnd(); ++it)
        QVERIFY(!it->contains("\"c-video\"") || it.key() == QLatin1String("rhythm.json"));
}

void TestSaveParts::damagedHistoryIsDropped()
{
    const Project project = richProject();
    const PartSet files = writeParts(project, richSave(project));
    for (const QString &path : files.keys()) {
        if (!path.startsWith(QLatin1String("history/")))
            continue;
        PartSet damaged = files;
        if (path.size() % 2)
            damaged.remove(path);
        else
            damaged[path].insert(5, ' ');
        const auto loaded = readParts(damaged);
        QVERIFY(loaded.has_value());
        QVERIFY(loaded->report.isEmpty());
        QCOMPARE(docOf(loaded->project), docOf(project));
        if (path != QLatin1String("history/steps.json"))
            QVERIFY(!loaded->history.has_value());
    }
}

void TestSaveParts::manifestRoundTrip()
{
    Manifest manifest;
    manifest.app = QStringLiteral("Drift");
    manifest.appVersion = QStringLiteral("1.2.3");
    manifest.projectId = QStringLiteral("id");
    manifest.title = QStringLiteral("Title");
    manifest.createdAt = QDateTime::fromString(QStringLiteral("2026-01-02T03:04:05.006Z"), Qt::ISODateWithMs);
    manifest.media = {QJsonObject{{QStringLiteral("path"), QStringLiteral("media/a.mp4")}, {QStringLiteral("size"), qint64(5'000'000'000)}}};
    PartSet parts = writeParts(richProject(), {});
    manifest.parts = manifestFiles(parts);
    const QByteArray bytes = writeManifest(manifest);
    const auto read = readManifest(bytes);
    QVERIFY(read.has_value());
    QCOMPARE(writeManifest(*read), bytes);
    QCOMPARE(read->createdAt, manifest.createdAt);
    QCOMPARE(read->parts.size(), parts.size());

    QCOMPARE(removeDamaged(parts, read->parts), QStringList());
    parts[QStringLiteral("bin.json")][3] = '!';
    parts.remove(QStringLiteral("markers.json"));
    QCOMPARE(removeDamaged(parts, read->parts), (QStringList{QStringLiteral("bin.json"), QStringLiteral("markers.json")}));
    QVERIFY(!parts.contains(QStringLiteral("bin.json")));

    QJsonObject newer = object(bytes);
    newer.insert(QStringLiteral("more"), 1);
    QVERIFY(readManifest(toBytes(newer)).has_value());
    newer.insert(QStringLiteral("format"), 2);
    QVERIFY(readManifest(toBytes(newer)).error().contains(QLatin1String("newer version")));
    QVERIFY(!readManifest("{}").has_value());
    QVERIFY(!readManifest("nonsense").has_value());
}

namespace {

PartSet readDir(const QString &dir)
{
    PartSet files;
    QDirIterator it(dir, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile file(it.next());
        if (file.open(QIODevice::ReadOnly))
            files.insert(QDir(dir).relativeFilePath(file.fileName()), file.readAll());
    }
    return files;
}

} // namespace

// tests/data/save-format/v1 is what version 1 of every part looks like. When a type gets a new version, add
// a fixture for it; never change this one.
void TestSaveParts::readsFrozenParts()
{
    const QString dir = kData + QStringLiteral("v1");
    const QString expected = kData + QStringLiteral("v1.project.json");
    if (qEnvironmentVariableIsSet("DRIFT_WRITE_SAVE_FIXTURE") && !QFileInfo::exists(dir)) {
        const Project project = richProject();
        const PartSet files = writeParts(project, richSave(project));
        for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
            const QString path = dir + QLatin1Char('/') + it.key();
            QVERIFY(QDir().mkpath(QFileInfo(path).path()));
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(*it) == it->size());
        }
        QFile file(expected);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(toBytes(docOf(project))) > 0);
    }
    const PartSet files = readDir(dir);
    QVERIFY(files.contains(QStringLiteral("project.json")));
    const auto loaded = readParts(files);
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    QVERIFY2(loaded->report.isEmpty(), qPrintable(loaded->report.lost.join(QLatin1Char(' '))));
    QVERIFY(loaded->session.has_value());
    QVERIFY(loaded->history.has_value());
    QCOMPARE(loaded->history->states.size(), 4);
    QFile file(expected);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto same = Project::fromJson(object(file.readAll()));
    QVERIFY2(same.has_value(), same ? "" : qPrintable(same.error()));
    QCOMPARE(docOf(loaded->project), docOf(*same));

    // What this build writes for a type is what the fixture of that version holds. When this fails, a key
    // was added, removed or changed in meaning: bump the type's version in partTable(), with a migration
    // and a fixture of the new version (see the bump-project-format skill).
    const PartSet written = writeParts(loaded->project, richSave(loaded->project));
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        const QJsonObject fixture = object(*it);
        const PartType *type = findPartType(partTable(), fixture.value(QStringLiteral("$type")).toString());
        if (!type || type->version != fixture.value(QStringLiteral("$version")).toInt() || it.key().startsWith(QLatin1String("history/")))
            continue;
        QVERIFY2(written.value(it.key()) == *it,
                 qPrintable(QStringLiteral("%1 is written differently, but its type is still version %2").arg(it.key()).arg(type->version)));
    }
}

void TestSaveParts::audioVersionTwo()
{
    // Version 1 knew nothing of the tail, the bypass and 3D sound: they load at their defaults.
    const QString path = kVideo + QStringLiteral("audio.json");
    const auto old = readParts(readDir(kData + QStringLiteral("v1")));
    QVERIFY(old.has_value());
    QVERIFY(old->report.isEmpty());
    int seen = 0;
    old->project.forEachTrackList([&](const QList<Track> &tracks) {
        for (const Track &track : tracks) {
            for (const Clip &clip : track.clips) {
                ++seen;
                QVERIFY(clip.audioEffectsRing);
                QVERIFY(!clip.audioEffectsBypassed);
                QVERIFY(clip.spatial == ClipSpatial{});
            }
        }
    });
    QVERIFY(seen > 5);

    // What this build writes and reads for version 2. Never change the fixture.
    QFile file(kData + QStringLiteral("audio.v2.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray fixture = file.readAll();
    const PartSet files = writeParts(richProject(), {});
    QCOMPARE(files.value(path), fixture);
    const auto loaded = readParts(files);
    QVERIFY(loaded.has_value());
    const Clip &clip = loaded->project.tracks().first().clips.first();
    QVERIFY(!clip.audioEffectsRing);
    QVERIFY(clip.audioEffectsBypassed);
    QVERIFY(clip.spatial.enabled);
    QCOMPARE(clip.spatial.x.evaluateAt(250000), 0.0);
    QCOMPARE(clip.spatial.y.staticValue(), 0.5);
    QCOMPARE(clip.spatial.z.staticValue(), 3.0);
    QCOMPARE(clip.spatial.width.staticValue(), 45.0);
    QCOMPARE(clip.spatial.roomSend.staticValue(), 0.25);
    QVERIFY((clip.spatial.orbit == SpatialOrbitMotion{true, 4.0, false, 90.0}));
}

void TestSaveParts::projectVersionTwo()
{
    // Version 1 had no 3D sound settings.
    const auto old = readParts(readDir(kData + QStringLiteral("v1")));
    QVERIFY(old.has_value());
    QVERIFY(old->project.spatialAudio() == SpatialAudioSettings{});
    QCOMPARE(old->project.spatialAudio().output, SpatialOutput::Binaural);
    QCOMPARE(old->project.spatialAudio().room, SpatialRoomPreset::LivingRoom);
    QCOMPARE(old->project.spatialAudio().ears, QStringLiteral("standard"));

    // What this build writes and reads for version 2. Never change the fixture.
    QFile file(kData + QStringLiteral("project.v2.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const PartSet files = writeParts(richProject(), {});
    QCOMPARE(files.value(QStringLiteral("project.json")), file.readAll());
    const auto loaded = readParts(files);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->project.spatialAudio().output, SpatialOutput::Speakers);
    QCOMPARE(loaded->project.spatialAudio().room, SpatialRoomPreset::LivingRoom);
    // Ears this computer does not have stay in the project.
    QCOMPARE(loaded->project.spatialAudio().ears, QStringLiteral("custom-0123456789abcdef"));

    Project same = loaded->project;
    same.setSpatialAudio({});
    QCOMPARE(diffProjects(loaded->project, same).settings, QStringList{QStringLiteral("spatial_audio")});
}

void TestSaveParts::readsLegacySample()
{
    // A project of format 7, through the frozen importer and out again as parts.
    const auto info = bundle::readManifest(QStringLiteral(DRIFT_TEST_DATA_DIR "/text-reel.drift"));
    QVERIFY2(info.has_value(), qPrintable(info.error_or(QString())));
    const auto legacy = readProjectFile(info->document);
    QVERIFY2(legacy.has_value(), legacy ? "" : qPrintable(legacy.error()));
    QVERIFY(!legacy->project.tracks().isEmpty());
    const auto loaded = readParts(writeParts(legacy->project, {}));
    QVERIFY(loaded.has_value());
    QVERIFY(loaded->report.isEmpty());
    QCOMPARE(docOf(loaded->project), docOf(legacy->project));
}

void TestSaveParts::randomDamageNeverCrashes()
{
    const Project project = richProject();
    const PartSet files = writeParts(project, richSave(project));
    const QStringList paths = files.keys();
    const QList<ManifestFile> listed = manifestFiles(files);
    PartSet mirror = files;
    mirror.removeIf([](const auto &it) { return it.key().startsWith(QLatin1String("history/")); });
    QRandomGenerator random(5771);
    const auto damage = [&](QByteArray bytes) {
        switch (random.bounded(5)) {
        case 0: return QByteArray();
        case 1: return bytes.left(random.bounded(int(bytes.size())));
        case 2:
            for (int i = 0; i < 3; ++i)
                bytes[random.bounded(int(bytes.size()))] = char(random.bounded(256));
            return bytes;
        case 3: {
            // Still JSON, with one value of another kind.
            QJsonObject part = object(bytes);
            if (part.isEmpty())
                return bytes;
            const QStringList keys = part.keys();
            part.insert(keys.at(random.bounded(int(keys.size()))),
                        random.bounded(2) ? QJsonValue(QJsonArray{1, QStringLiteral("x")}) : QJsonValue(-1));
            return toBytes(part);
        }
        default:
            return files.value(paths.at(random.bounded(int(paths.size()))));
        }
    };
    for (int round = 0; round < 40; ++round) {
        PartSet damaged = files;
        for (int i = random.bounded(1, 6); i > 0; --i) {
            const QString path = paths.at(random.bounded(int(paths.size())));
            damaged.insert(path, damage(files.value(path)));
        }
        // Without hashes and mirror: some project or an error, and what loads can be saved and loaded again.
        if (const auto loaded = readParts(damaged)) {
            const auto again = readParts(writeParts(loaded->project, {}, {.preserved = &loaded->preserved}));
            QVERIFY(again.has_value() || loaded->project.tracks().isEmpty());
            if (again)
                QCOMPARE(docOf(again->project), docOf(loaded->project));
        }
        // The way a .drift is read: nothing is lost.
        const QStringList missing = removeDamaged(damaged, listed);
        const auto repaired = readParts(damaged, {.mirror = mirror, .damaged = missing});
        QVERIFY(repaired.has_value());
        QVERIFY(repaired->report.lost.isEmpty());
        QCOMPARE(docOf(repaired->project), docOf(project));
    }
}

QTEST_GUILESS_MAIN(TestSaveParts)
#include "tst_saveparts.moc"
