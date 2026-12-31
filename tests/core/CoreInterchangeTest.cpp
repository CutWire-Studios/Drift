#include <QtTest>

#include "core/project/Project.h"
#include "core/interchange/KdenliveReader.h"
#include "core/interchange/ResolveReader.h"
#include "core/interchange/EdlReader.h"
#include "core/interchange/OtioReader.h"
#include "core/interchange/InterchangeFormats.h"
#include "core/interchange/InterchangeReport.h"
#include "core/interchange/premiere/MogrtReader.h"
#include "core/base/ZipArchive.h"
#include "core/interchange/TimelineExporter.h"
#include "core/project/Transcript.h"
#include "core/edit/TimelineOps.h"
#include "core/edit/commands/ProjectCommands.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/text/animation/TextAnimator.h"
#include "core/project/sources/Model3dSource.h"
#include "core/project/sources/VectorSource.h"
#include "../TestZip.h"
#include "core/project/Transition.h"
#include "CoreTest.h"

#include <QColor>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QXmlStreamReader>
#include <QTemporaryDir>

void CoreTest::mogrtAnalyzeReadsWithoutWritingFiles()
{
    using drift::interchange::InterchangeIssue;
    using drift::mogrt::MogrtTemplate;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QByteArray definition =
        "{\"name\":\"Lower Third\",\"width\":1280,\"height\":720,\"fps\":25,\"duration\":3,"
        "\"properties\":[{\"id\":\"t\",\"name\":\"Title\",\"type\":\"text\",\"value\":\"Hello\"},"
        "{\"id\":\"s\",\"name\":\"Scale\",\"type\":\"slider\",\"value\":50}]}";
    const QString mogrt = dir.filePath("lower.mogrt");
    QVERIFY(writeStoredZip(mogrt, {
        {QStringLiteral("definition.json"), definition},
        {QStringLiteral("media/bg.png"), QByteArray("png-bytes")},
    }));

    auto listing = [&dir] {
        QStringList files;
        QDirIterator it(dir.path(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext())
            files.append(it.next());
        files.sort();
        return files;
    };
    const QStringList before = listing();

    MogrtTemplate tmpl;
    drift::interchange::InterchangeReport report;
    const auto analyzed = drift::mogrt::analyzeTemplate(mogrt, &tmpl, &report);
    QVERIFY2(analyzed.has_value(), analyzed ? "" : qPrintable(analyzed.error()));
    QCOMPARE(listing(), before);

    QCOMPARE(tmpl.title, QStringLiteral("Lower Third"));
    QCOMPARE(tmpl.width, 1280);
    QCOMPARE(tmpl.height, 720);
    QCOMPARE(tmpl.fps, 25);
    QCOMPARE(tmpl.durationUs, drift::secondsToUs(3.0));
    QCOMPARE(tmpl.properties.size(), 2);
    QVERIFY(tmpl.assetPaths.isEmpty());
    QVERIFY(tmpl.extractDir.isEmpty());

    auto hasIssue = [&report](InterchangeIssue::Severity severity, const QString &category) {
        for (const InterchangeIssue &issue : report.issues) {
            if (issue.severity == severity && issue.category == category)
                return true;
        }
        return false;
    };
    QVERIFY(hasIssue(InterchangeIssue::Severity::Dropped, QStringLiteral("effect")));
    QVERIFY(hasIssue(InterchangeIssue::Severity::Degraded, QStringLiteral("text")));
    QVERIFY(!hasIssue(InterchangeIssue::Severity::Error, QStringLiteral("format")));

    QFile junk(dir.filePath("junk.mogrt"));
    QVERIFY(junk.open(QIODevice::WriteOnly));
    junk.write("not a zip");
    junk.close();
    const auto junkAnalyzed = drift::mogrt::analyzeTemplate(junk.fileName(), &tmpl, &report);
    QVERIFY(!junkAnalyzed.has_value());
    QVERIFY(!junkAnalyzed.error().isEmpty());
}

namespace {

QByteArray fuzzRegression(const char *name)
{
    QFile f(QStringLiteral(DRIFT_TEST_DATA_DIR "/fuzz-regressions/") + QLatin1String(name));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
} // namespace

void CoreTest::kdenliveIgnoresOutOfRangeTimes()
{
    // Fuzzer find: in="00:00:999...902.000" made parseMltTime return INT64_MIN and out - in overflow.
    const QByteArray data = fuzzRegression("kdenlive-huge-in-point.mlt");
    QVERIFY(!data.isEmpty());
    const auto proj = drift::kdenlive::readProjectData(data, QString(), nullptr);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));

    // The bad in-point counts as unparseable (0), so the entry spans in=0..out=5.96 s plus a frame.
    bool found = false;
    for (const drift::Track &track : proj->tracks()) {
        for (const drift::Clip &clip : track.clips) {
            QVERIFY(clip.srcIn >= 0);
            QVERIFY(clip.timelineDuration > 0);
            if (track.name == QStringLiteral("V1") && clip.timelineStart == 0) {
                QCOMPARE(clip.srcIn, drift::TimeUs(0));
                QCOMPARE(clip.timelineDuration, drift::TimeUs(6000000));
                found = true;
            }
        }
    }
    QVERIFY(found);
}

void CoreTest::otioIgnoresOutOfRangeFrameRate()
{
    // Fuzzer find: a global_start_time rate of 3.1e102 reached qRound(), which overflowed int.
    using drift::interchange::InterchangeIssue;
    const QByteArray data = fuzzRegression("otio-huge-rate.otio");
    QVERIFY(!data.isEmpty());
    drift::interchange::InterchangeReport report;
    const auto proj = drift::otio::readProjectData(data, QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QCOMPARE(proj->fps(), 24);
    bool assumed = false;
    for (const InterchangeIssue &issue : report.issues)
        assumed = assumed || (issue.severity == InterchangeIssue::Severity::Degraded && issue.category == QStringLiteral("format")
                              && issue.message.contains(QStringLiteral("24 fps")));
    QVERIFY(assumed);
}

void CoreTest::zipRejectsEntryLargerThanFile()
{
    // Fuzzer find: a 115-byte zip whose entry claims ~4 GiB compressed; read() allocated it up front.
    const QByteArray bytes = QByteArray::fromHex(
        "504b0304140000000000e7a2835d0bf9435606fdfffff9ffbffffa000000632e74787473746f726564504b0102"
        "1403140000000000e7a2835d0bf943ffffffffffffff2500050000000000000000000000800100000000632e74"
        "7874504b050600000000010001003300410029000000300000");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile file(dir.filePath(QStringLiteral("oversized.zip")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();

    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto entries = drift::zip::readEntries(file);
    QVERIFY(entries.has_value());
    QCOMPARE(entries->size(), 1);
    QVERIFY(qint64(entries->first().compressedSize) > file.size());
    QByteArray out;
    QVERIFY(!drift::zip::extractEntry(file, entries->first(), out));
}

void CoreTest::zipTruncatedDeflateTerminates()
{
    // Fuzzer find: a .mogrt whose deflated definition.json ends early; inflate kept returning
    // Z_BUF_ERROR and decompressRawDeflate looped forever.
    const QByteArray bytes = QByteArray::fromHex(
        "504b0304140000000800e7a2835d731b4c50520000005a0000000f000000646566696e6974696f6e2e6a736f6e"
        "ab564a4e2c282ecd49f54bcc4d55b2522a4e4d4d51d2512ace2f2d4a4ef5cc4bcbf7c94f4eccc9ac028a5a282e"
        "cd49f54bcc4d55b2522a4e4d4d51d2512ace2f2d4a4ef5cc4bcbf7c94f4eccc9ac028a5a552ba5e6c58706831879"
        "f5cc4bcbf7c94f4eccc9ac028a5a552ba5e6c5870683187910d5c120d5b5b53a4ac93899a97925cef9792545f939"
        "c54a56d1b1b500b1d107336df4e17200504b01021403140000000800e7a2835d731b4c50520000005a0000000f00"
        "00000000000000000000800100000000646566696e6974699191d1958c9091b84b01021403140000000800e7a283"
        "5d91a9246a1d000000260000000c000000000000000000000080017f0000006d616e69666573742e786d6c504b05"
        "0600005b000200020077000000c60000000000");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("truncated.mogrt"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();

    // Reaching the checks at all is the regression test; the reader stays lenient about the bad entry.
    const auto tmpl = drift::mogrt::readTemplate(path, dir.filePath(QStringLiteral("out")));
    QVERIFY2(tmpl.has_value(), tmpl ? "" : qPrintable(tmpl.error()));
    QCOMPARE(tmpl->title, QStringLiteral("truncated"));
}

void CoreTest::kdenliveIgnoresOutOfRangeFrameRate()
{
    // 1e300 / 1e-300 is inf, which qRound() cannot represent.
    const QByteArray mlt = R"(<mlt LC_NUMERIC="C">
  <profile width="1920" height="1080" frame_rate_num="1e300" frame_rate_den="1e-300"/>
  <chain id="chain0" out="49"><property name="resource">/tmp/a.mp4</property></chain>
  <playlist id="playlist0"><property name="shotcut:video">1</property><entry producer="chain0" in="0" out="49"/></playlist>
  <tractor id="tractor0"><track producer="playlist0"/></tractor>
</mlt>)";
    const auto proj = drift::kdenlive::readProjectData(mlt, QString(), nullptr);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QCOMPARE(proj->fps(), 30);
}

void CoreTest::kdenliveIgnoresOutOfRangeWarpSpeed()
{
    // A timewarp speed of 1e300 made llround(duration * speed) overflow.
    const QByteArray mlt = R"(<mlt LC_NUMERIC="C">
  <profile width="1920" height="1080" frame_rate_num="25" frame_rate_den="1"/>
  <producer id="producer0" out="49">
    <property name="resource">1e300:/tmp/a.mp4</property>
    <property name="mlt_service">timewarp</property>
    <property name="warp_speed">1e300</property>
  </producer>
  <playlist id="playlist0"><property name="shotcut:video">1</property><entry producer="producer0" in="0" out="49"/></playlist>
  <tractor id="tractor0"><track producer="playlist0"/></tractor>
</mlt>)";
    const auto proj = drift::kdenlive::readProjectData(mlt, QString(), nullptr);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QCOMPARE(proj->tracks().size(), 1);
    QCOMPARE(proj->tracks()[0].clips.size(), 1);
    const drift::Clip &clip = proj->tracks()[0].clips[0];
    QCOMPARE(clip.speed, 1.0);
    QCOMPARE(clip.srcIn, drift::TimeUs(0));
    QCOMPARE(clip.srcOut, clip.timelineDuration);
    QCOMPARE(clip.timelineDuration, drift::TimeUs(2000000));
}

void CoreTest::otioIgnoresOutOfRangeTimes()
{
    // Each duration (~9.2e18 us) fits in TimeUs, but the timeline position after two of them
    // overflowed and the next clip started at a negative time.
    const QByteArray json = R"({
      "OTIO_SCHEMA": "Timeline.1", "name": "t",
      "global_start_time": {"OTIO_SCHEMA": "RationalTime.1", "rate": 24, "value": 0},
      "tracks": {"OTIO_SCHEMA": "Stack.1", "children": [
        {"OTIO_SCHEMA": "Track.1", "kind": "Video", "children": [
          {"OTIO_SCHEMA": "Clip.1", "name": "huge1",
           "source_range": {"start_time": {"value": 0, "rate": 24}, "duration": {"value": 2.2e14, "rate": 24}},
           "media_reference": {"OTIO_SCHEMA": "ExternalReference.1", "target_url": "/tmp/a.mp4"}},
          {"OTIO_SCHEMA": "Clip.1", "name": "huge2",
           "source_range": {"start_time": {"value": 0, "rate": 24}, "duration": {"value": 2.2e14, "rate": 24}},
           "media_reference": {"OTIO_SCHEMA": "ExternalReference.1", "target_url": "/tmp/a.mp4"}},
          {"OTIO_SCHEMA": "Clip.1", "name": "ok",
           "source_range": {"start_time": {"value": 0, "rate": 24}, "duration": {"value": 24, "rate": 24}},
           "media_reference": {"OTIO_SCHEMA": "ExternalReference.1", "target_url": "/tmp/a.mp4"}}
        ]}
      ]}
    })";
    const auto proj = drift::otio::readProjectData(json, QString(), nullptr);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    bool sawOk = false;
    for (const drift::Track &track : proj->tracks()) {
        for (const drift::Clip &clip : track.clips) {
            QVERIFY(clip.timelineStart >= 0);
            QVERIFY(clip.timelineDuration >= 0);
            if (clip.name == QStringLiteral("ok")) {
                QCOMPARE(clip.timelineDuration, drift::TimeUs(1000000));
                sawOk = true;
            }
        }
    }
    QVERIFY(sawOk);
}

void CoreTest::edlIgnoresOutOfRangeFrameRate()
{
    // "* FPS: 1e300" reached qRound(), which cannot represent it.
    const QByteArray edl =
        "TITLE: t\n"
        "FCM: NON-DROP FRAME\n"
        "* FPS: 1e300\n"
        "001  AX  V  C        00:00:00:00 00:00:05:00 00:00:00:00 00:00:05:00\n"
        "* FROM CLIP NAME: First\n";
    const auto proj = drift::edl::readProjectData(edl, QString(), nullptr);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QCOMPARE(proj->fps(), 24);
}

void CoreTest::resolveIgnoresOutOfRangeFrameRates()
{
    using drift::interchange::InterchangeIssue;
    // FCPXML: a 1 µs frameDuration means 1,000,000 fps.
    const QByteArray xml = R"(<?xml version="1.0"?>
<fcpxml version="1.10">
  <resources><format id="r1" frameDuration="1/1000000s" width="1920" height="1080"/></resources>
  <library><event name="e"><project name="p"><sequence format="r1"><spine/></sequence></project></event></library>
</fcpxml>)";
    const auto fcpxml = drift::resolve::readFcpxmlData(xml, QString(), nullptr);
    QVERIFY2(fcpxml.has_value(), fcpxml ? "" : qPrintable(fcpxml.error()));
    QCOMPARE(fcpxml->fps(), 24);

    // DRP: TimelineFrameRate 1e300 reached qRound(), which cannot represent it.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString drp = dir.filePath(QStringLiteral("p.drp"));
    QVERIFY(writeStoredZip(drp, {{QStringLiteral("project.xml"),
                                  QByteArray("<Project><TimelineFrameRate>1e300</TimelineFrameRate></Project>")}}));
    drift::interchange::InterchangeReport report;
    const auto proj = drift::resolve::readDrpArchive(drp, &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QCOMPARE(proj->fps(), 24);
    bool assumed = false;
    for (const InterchangeIssue &issue : report.issues)
        assumed = assumed || (issue.category == QStringLiteral("format") && issue.message.contains(QStringLiteral("24 fps")));
    QVERIFY(assumed);
}

void CoreTest::mogrtClampsOutOfRangeFrameRate()
{
    // static_cast<int>(1e300) ran before the clamp.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString mogrt = dir.filePath(QStringLiteral("fast.mogrt"));
    QVERIFY(writeStoredZip(mogrt, {{QStringLiteral("definition.json"),
                                    QByteArray("{\"name\":\"Fast\",\"fps\":1e300,\"duration\":3}")}}));
    drift::mogrt::MogrtTemplate tmpl;
    const auto analyzed = drift::mogrt::analyzeTemplate(mogrt, &tmpl, nullptr);
    QVERIFY2(analyzed.has_value(), analyzed ? "" : qPrintable(analyzed.error()));
    QCOMPARE(tmpl.fps, 120);
}

void CoreTest::zipRejectsCentralDirectoryPastEnd()
{
    // QFile::seek() past the end succeeds, so a bogus central directory offset read as an empty archive.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("bad-cd.zip"));
    QVERIFY(writeStoredZip(path, {{QStringLiteral("a.txt"), QByteArray("hello")}}));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadWrite));
    // The end record is the last 22 bytes (no comment); its central directory offset is at +16.
    QVERIFY(file.seek(file.size() - 22 + 16));
    QCOMPARE(file.write(QByteArray::fromHex("00000010")), qint64(4));
    file.close();

    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto entries = drift::zip::readEntries(file);
    QVERIFY(!entries.has_value());
    QVERIFY(!entries.error().isEmpty());
}

namespace {

// Fixtures reference media/talk.mp4 and media/music.wav; the readers only check they exist.
bool makeInterchangeMedia(const QTemporaryDir &dir)
{
    if (!QDir(dir.path()).mkpath(QStringLiteral("media")))
        return false;
    for (const char *name : {"media/talk.mp4", "media/music.wav"}) {
        QFile f(dir.filePath(QLatin1String(name)));
        if (!f.open(QIODevice::WriteOnly))
            return false;
    }
    return true;
}
QByteArray interchangeFixture(const QString &name, const QString &root)
{
    QFile f(QStringLiteral(DRIFT_TEST_DATA_DIR "/interchange/") + name);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll().replace("@ROOT@", root.toUtf8());
}
} // namespace

void CoreTest::shotcutImportMapsTracksSpeedAndRoot()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(makeInterchangeMedia(dir));
    const QString root = QFileInfo(dir.path()).canonicalFilePath();

    drift::interchange::InterchangeReport report;
    const auto proj = drift::kdenlive::readProjectData(interchangeFixture(QStringLiteral("shotcut.mlt"), root),
                                                       QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));

    // The brightness filter and the colour clip; compositing transitions are structural.
    QCOMPARE(report.droppedCount(), 2);
    QCOMPARE(proj->fps(), 25);

    // Background track dropped; MLT's bottom-to-top order flipped, audio last.
    const QList<drift::Track> &tracks = proj->tracks();
    QCOMPARE(tracks.size(), 3);
    QCOMPARE(tracks[0].name, QStringLiteral("V2"));
    QCOMPARE(tracks[1].name, QStringLiteral("V1"));
    QCOMPARE(tracks[2].name, QStringLiteral("A1"));
    QCOMPARE(tracks[2].type, drift::TrackType::Audio);
    QVERIFY(!tracks[2].muted);

    const QList<drift::Clip> &v1 = tracks[1].clips;
    QCOMPARE(v1.size(), 2);
    QCOMPARE(v1[0].type, drift::ClipType::Video);
    QCOMPARE(v1[0].timelineStart, drift::TimeUs(0));
    QCOMPARE(v1[0].srcIn, drift::TimeUs(2000000));
    QCOMPARE(v1[0].timelineDuration, drift::TimeUs(4000000));
    QCOMPARE(v1[0].path, root + QStringLiteral("/media/talk.mp4"));

    // 1 s blank + 1 s skipped colour clip keep the timewarp clip at 6 s.
    QCOMPARE(v1[1].timelineStart, drift::TimeUs(6000000));
    QCOMPARE(v1[1].timelineDuration, drift::TimeUs(2000000));
    QCOMPARE(v1[1].speed, 2.0);
    QCOMPARE(v1[1].srcIn, drift::TimeUs(2000000));
    QCOMPARE(v1[1].srcOut, drift::TimeUs(6000000));
    QCOMPARE(v1[1].path, root + QStringLiteral("/media/talk.mp4"));

    QCOMPARE(tracks[2].clips.size(), 1);
    QCOMPARE(tracks[2].clips[0].type, drift::ClipType::Audio);

    // Three chains/producers of talk.mp4 share one bin asset.
    QCOMPARE(proj->assets().size(), 2);
    QCOMPARE(v1[0].assetId, v1[1].assetId);
    QCOMPARE(v1[0].assetId, tracks[0].clips[0].assetId);
}

void CoreTest::kdenliveImportExpandsNestedTractors()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(makeInterchangeMedia(dir));
    const QString root = QFileInfo(dir.path()).canonicalFilePath();

    drift::interchange::InterchangeReport report;
    const auto proj = drift::kdenlive::readProjectData(interchangeFixture(QStringLiteral("kdenlive23.kdenlive"), root),
                                                       QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));

    // Only the fade; Kdenlive's internal_added track filters and mixes are not user effects.
    QCOMPARE(report.droppedCount(), 1);

    // project tractor -> sequence -> three track tractors; their empty mix playlists are dropped.
    const QList<drift::Track> &tracks = proj->tracks();
    QCOMPARE(tracks.size(), 3);
    QCOMPARE(tracks[0].type, drift::TrackType::Video);
    QVERIFY(tracks[0].hidden);
    QVERIFY(tracks[0].clips.isEmpty());

    QCOMPARE(tracks[1].type, drift::TrackType::Video);
    QCOMPARE(tracks[1].clips.size(), 1);
    const drift::Clip &video = tracks[1].clips[0];
    QCOMPARE(video.type, drift::ClipType::Video);
    // The sound is the audio track's entry, so the picture must not play it again.
    QVERIFY(video.suppressEmbeddedAudio);
    QCOMPARE(video.srcIn, drift::TimeUs(1000000));
    QCOMPARE(video.timelineDuration, drift::TimeUs(3000333));
    QCOMPARE(video.path, root + QStringLiteral("/media/talk.mp4"));

    QCOMPARE(tracks[2].type, drift::TrackType::Audio);
    QCOMPARE(tracks[2].clips.size(), 1);
    QCOMPARE(tracks[2].clips[0].type, drift::ClipType::Audio);
    QCOMPARE(tracks[2].clips[0].assetId, video.assetId);
    QCOMPARE(proj->assets().size(), 1);
}

void CoreTest::otioImportMapsTracksAndTimeWarp()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(makeInterchangeMedia(dir));
    const QString otioPath = dir.filePath(QStringLiteral("cut.otio"));
    QVERIFY(QFile::copy(QStringLiteral(DRIFT_TEST_DATA_DIR "/interchange/cut.otio"), otioPath));

    drift::interchange::InterchangeReport report;
    const auto proj = drift::otio::readProject(otioPath, &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));

    // The transition and the clip with a MissingReference.
    QCOMPARE(report.droppedCount(), 2);
    QCOMPARE(proj->fps(), 30);

    const QList<drift::Track> &tracks = proj->tracks();
    QCOMPARE(tracks.size(), 2);
    QCOMPARE(tracks[0].type, drift::TrackType::Video);
    QCOMPARE(tracks[1].type, drift::TrackType::Audio);

    QCOMPARE(tracks[0].clips.size(), 1);
    const drift::Clip &video = tracks[0].clips[0];
    QCOMPARE(video.type, drift::ClipType::Video);
    QCOMPARE(video.timelineStart, drift::TimeUs(1000000));
    QCOMPARE(video.timelineDuration, drift::TimeUs(3000000));
    QCOMPARE(video.srcIn, drift::TimeUs(2000000));
    QCOMPARE(video.srcOut, drift::TimeUs(8000000));
    QCOMPARE(video.speed, 2.0);
    // Relative target_url resolves against the .otio's folder, keeping its subdirectory.
    QCOMPARE(video.path, QDir::cleanPath(dir.filePath(QStringLiteral("media/talk.mp4"))));

    QCOMPARE(tracks[1].clips.size(), 1);
    QCOMPARE(tracks[1].clips[0].type, drift::ClipType::Audio);
    QCOMPARE(tracks[1].clips[0].assetId, video.assetId);
    QCOMPARE(proj->assets().size(), 1);
    QCOMPARE(proj->assets().cbegin().value().kind, drift::MediaKind::Video);
}

void CoreTest::interchangeReportAggregates()
{
    using drift::interchange::InterchangeIssue;
    drift::interchange::InterchangeReport r;
    r.add(InterchangeIssue::Severity::Dropped, QStringLiteral("effect"), QStringLiteral("m"), QStringLiteral("a"), 5);
    r.add(InterchangeIssue::Severity::Dropped, QStringLiteral("effect"), QStringLiteral("m"), QStringLiteral("a"), 9);
    r.add(InterchangeIssue::Severity::Dropped, QStringLiteral("effect"), QStringLiteral("m"), QStringLiteral("b"));
    r.add(InterchangeIssue::Severity::Degraded, QStringLiteral("effect"), QStringLiteral("m"), QStringLiteral("a"));
    QCOMPARE(r.issues.size(), 3);
    QCOMPARE(r.issues[0].count, 2);
    QCOMPARE(r.issues[0].at, drift::TimeUs(5));
    QCOMPARE(r.droppedCount(), 3);

    drift::Project p;
    drift::MediaAsset asset;
    asset.id = QStringLiteral("x");
    asset.path = QStringLiteral("/definitely/not/here.mp4");
    p.assets().insert(asset.id, asset);
    drift::interchange::fillSummary(p, r);
    QCOMPARE(r.assets, 1);
    QCOMPARE(r.missingAssets, 1);
    QCOMPARE(r.sequences, 1);
}

void CoreTest::otioReportCategorisesDrops()
{
    const QByteArray json = R"({
      "OTIO_SCHEMA": "Timeline.1", "name": "t",
      "tracks": {"OTIO_SCHEMA": "Stack.1", "children": [
        {"OTIO_SCHEMA": "Track.1", "kind": "Video", "children": [
          {"OTIO_SCHEMA": "Clip.1", "name": "c",
           "source_range": {"start_time": {"value": 0, "rate": 24}, "duration": {"value": 24, "rate": 24}},
           "effects": [{"OTIO_SCHEMA": "Effect.1", "name": "Blur"}],
           "media_reference": {"OTIO_SCHEMA": "ExternalReference.1", "target_url": "/tmp/x.mp4"}},
          {"OTIO_SCHEMA": "Transition.1", "name": "Dissolve"}
        ]}
      ]}
    })";
    drift::interchange::InterchangeReport report;
    const auto proj = drift::otio::readProjectData(json, QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QStringList categories;
    for (const auto &issue : report.issues)
        categories << issue.category;
    QVERIFY(categories.contains(QStringLiteral("transition")));
    QVERIFY(categories.contains(QStringLiteral("effect")));
    QCOMPARE(report.droppedCount(), 2);
}

void CoreTest::detectImportFormatByExtensionAndContent()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto make = [&](const QString &name, const QByteArray &content) {
        const QString path = dir.filePath(name);
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            QTest::qFail("cannot create fixture file", __FILE__, __LINE__);
        f.write(content);
        f.close();
        return path;
    };
    using drift::interchange::detectImportFormat;
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.veg"), "x")), QStringLiteral("veg"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.prproj"), "x")), QStringLiteral("prproj"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.xml"), "x")), QStringLiteral("prproj"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.drp"), "x")), QStringLiteral("resolve"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.fcpxml"), "x")), QStringLiteral("resolve"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.kdenlive"), "x")), QStringLiteral("kdenlive"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.mlt"), "x")), QStringLiteral("kdenlive"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.mogrt"), "x")), QStringLiteral("mogrt"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.edl"), "x")), QStringLiteral("edl"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.otio"), "x")), QStringLiteral("otio"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("noext1"), "{\"OTIO_SCHEMA\": \"Timeline.1\"}")), QStringLiteral("otio"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("noext2"), "<mlt LC_NUMERIC=\"C\"></mlt>")), QStringLiteral("kdenlive"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("noext3"), "TITLE: x\nFCM: NON-DROP FRAME\n")), QStringLiteral("edl"));
    QCOMPARE(detectImportFormat(make(QStringLiteral("a.txt"), "hello")), QString());
}

void CoreTest::edlReportFlagsTransitionsAndSpeed()
{
    const QByteArray edl =
        "TITLE: t\n"
        "FCM: NON-DROP FRAME\n"
        "001  AX  V  C        00:00:00:00 00:00:05:00 00:00:00:00 00:00:05:00\n"
        "* FROM CLIP NAME: First\n"
        "002  AX  V  D    030 00:00:00:00 00:00:05:00 00:00:05:00 00:00:10:00\n"
        "* FROM CLIP NAME: Second\n"
        "M2   AX  060.0  00:00:00:00\n";
    drift::interchange::InterchangeReport report;
    const auto proj = drift::edl::readProjectData(edl, QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    bool transition = false;
    bool speed = false;
    for (const auto &issue : report.issues) {
        if (issue.category == QLatin1String("transition") && issue.itemName == QLatin1String("Second"))
            transition = true;
        if (issue.category == QLatin1String("speed"))
            speed = true;
    }
    QVERIFY(transition);
    QVERIFY(speed);
}

void CoreTest::timelineExportsLeaveOutPanoramas()
{
    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("a");
    clip.type = drift::ClipType::Video;
    clip.path = QStringLiteral("/media/a.mp4");
    clip.timelineDuration = clip.srcOut = drift::secondsToUs(2.0);
    drift::Track track;
    track.id = QStringLiteral("t");
    track.type = drift::TrackType::Video;
    track.clips = {clip};
    project.tracks() = {track};
    const int lights = drift::insertLightTrack(project.tracks());
    drift::Clip sky = drift::makeEnvironmentClip(0, drift::secondsToUs(2.0));
    sky.light.rig = drift::EnvironmentRig::File;
    sky.path = QStringLiteral("/media/sky.hdr");
    project.tracks()[lights].clips.append(sky);
    // It is no footage, and no other editor could place it.
    for (const QByteArray &out : {drift::interchange::exportToFcpxml(project), drift::interchange::exportToEdl(project),
                                  drift::interchange::exportToOtio(project)}) {
        QVERIFY(out.contains("a.mp4"));
        QVERIFY2(!out.contains("sky.hdr"), out.constData());
    }
}

void CoreTest::fcpxmlReportFlagsTransitionsAndMarkers()
{
    const QByteArray xml = R"(<?xml version="1.0"?>
<fcpxml version="1.10">
  <resources>
    <format id="r1" frameDuration="100/2400s" width="1920" height="1080"/>
    <asset id="r2" name="a" src="file:///tmp/a.mp4" duration="10/1s"/>
  </resources>
  <library><event name="e"><project name="p"><sequence format="r1"><spine>
    <asset-clip ref="r2" name="Clip A" offset="0/1s" start="0/1s" duration="5/1s">
      <marker start="1/1s" duration="1/24s" value="M"/>
      <filter-video ref="r3" name="Blur"/>
    </asset-clip>
    <transition name="Cross Dissolve" offset="4/1s" duration="1/1s"/>
    <asset-clip ref="r2" name="Clip B" offset="5/1s" start="0/1s" duration="5/1s"/>
  </spine></sequence></project></event></library>
</fcpxml>)";
    drift::interchange::InterchangeReport report;
    const auto proj = drift::resolve::readFcpxmlData(xml, QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    QStringList categories;
    for (const auto &issue : report.issues)
        categories.append(issue.category);
    QVERIFY(categories.contains(QStringLiteral("transition")));
    QVERIFY(categories.contains(QStringLiteral("marker")));
    QVERIFY(categories.contains(QStringLiteral("effect")));
}

void CoreTest::analyzeExportReportsEdlLosses()
{
    drift::Project p;
    drift::Clip fast;
    fast.id = QStringLiteral("c1");
    fast.name = QStringLiteral("Fast");
    fast.path = QStringLiteral("/tmp/fast.mp4");
    fast.timelineDuration = drift::secondsToUs(2.0);
    fast.srcOut = drift::secondsToUs(4.0);
    fast.speed = 2.0;
    p.tracks()[0].clips.append(fast);

    drift::Clip off;
    off.id = QStringLiteral("c2");
    off.name = QStringLiteral("Off");
    off.path = QStringLiteral("/tmp/off.mp4");
    off.timelineStart = drift::secondsToUs(2.0);
    off.timelineDuration = drift::secondsToUs(2.0);
    off.srcOut = drift::secondsToUs(2.0);
    off.enabled = false;
    p.tracks()[0].clips.append(off);

    const auto report = drift::interchange::analyzeExport(p, QStringLiteral("edl"));
    bool speed = false;
    bool disabled = false;
    for (const auto &issue : report.issues) {
        QCOMPARE(issue.severity, drift::interchange::InterchangeIssue::Severity::Dropped);
        if (issue.category == QLatin1String("speed") && issue.itemName == QLatin1String("Fast"))
            speed = true;
        if (issue.category == QLatin1String("disabled") && issue.itemName == QLatin1String("Off"))
            disabled = true;
    }
    QVERIFY(speed);
    QVERIFY(disabled);
    QCOMPARE(report.clips, 2);

    const auto otio = drift::interchange::analyzeExport(p, QStringLiteral("otio"));
    for (const auto &issue : otio.issues)
        QVERIFY(issue.category != QLatin1String("disabled"));
}

void CoreTest::analyzeExportTsvDropsClips()
{
    drift::Project p;
    for (int i = 0; i < 3; ++i) {
        drift::Clip c;
        c.id = QStringLiteral("c%1").arg(i);
        c.timelineStart = drift::secondsToUs(i);
        c.timelineDuration = drift::secondsToUs(1.0);
        p.tracks()[0].clips.append(c);
    }
    const auto report = drift::interchange::analyzeExport(p, QStringLiteral("tsv"));
    QCOMPARE(report.issues.size(), 1);
    QCOMPARE(report.issues.first().category, QStringLiteral("clips"));
    QCOMPARE(report.issues.first().count, 3);
}

void CoreTest::timelineExporterRoundTripsFcpxmlEdlOtioAndTsv()
{
    drift::Project p;
    p.setName(QStringLiteral("Interchange Export Sequence"));
    p.setFps(24);
    p.setResolution(1920, 1080);
    if (p.tracks().isEmpty())
        p.tracks().append(drift::Track{.id = QStringLiteral("v1"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    p.tracks().append(drift::Track{.id = QStringLiteral("a1"), .type = drift::TrackType::Audio, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip vClip;
    vClip.id = QStringLiteral("v1");
    vClip.name = QStringLiteral("Shot A");
    vClip.path = QStringLiteral("/tmp/shot_a.mov");
    vClip.type = drift::ClipType::Video;
    vClip.timelineStart = 0;
    vClip.timelineDuration = drift::secondsToUs(3.0);
    vClip.srcIn = drift::secondsToUs(1.0);
    vClip.srcOut = drift::secondsToUs(4.0);
    p.tracks()[0].clips.append(vClip);

    drift::Clip aClip;
    aClip.id = QStringLiteral("a1");
    aClip.name = QStringLiteral("Dialogue");
    aClip.path = QStringLiteral("/tmp/dialogue.wav");
    aClip.type = drift::ClipType::Audio;
    aClip.timelineStart = drift::secondsToUs(0.5);
    aClip.timelineDuration = drift::secondsToUs(2.0);
    aClip.srcIn = 0;
    aClip.srcOut = drift::secondsToUs(2.0);
    p.tracks()[1].clips.append(aClip);

    drift::Bookmark bm;
    bm.timeUs = drift::secondsToUs(1.0);
    bm.label = QStringLiteral("Beat 1");
    p.bookmarks().append(bm);

    // 1. FCPXML round-trip via ResolveReader.
    const QByteArray fcpxml = drift::interchange::exportToFcpxml(p);
    QVERIFY(!fcpxml.isEmpty());
    QVERIFY(fcpxml.contains("<marker "));
    const auto parsedFcpxml = drift::resolve::readFcpxmlData(fcpxml, QString());
    QVERIFY2(parsedFcpxml.has_value(), parsedFcpxml ? "" : qPrintable(parsedFcpxml.error()));
    QVERIFY(!parsedFcpxml->tracks().isEmpty());
    QVERIFY(!parsedFcpxml->tracks().at(0).clips.isEmpty());

    {
        QXmlStreamReader xr(fcpxml);
        QList<QString> stack;
        bool audioNested = false;
        bool markerNested = false;
        while (!xr.atEnd()) {
            xr.readNext();
            if (xr.isEndElement()) {
                stack.removeLast();
                continue;
            }
            if (!xr.isStartElement())
                continue;
            const QString name = xr.name().toString();
            QVERIFY(name != QLatin1String("title"));
            if (!stack.isEmpty() && stack.last() == QLatin1String("spine"))
                QVERIFY2(name == QLatin1String("asset-clip") || name == QLatin1String("gap"), qPrintable(name));
            const bool parentInSpine = stack.size() >= 2 && stack.at(stack.size() - 2) == QLatin1String("spine");
            if (name == QLatin1String("asset-clip") && xr.attributes().hasAttribute(QStringLiteral("lane"))
                && parentInSpine) {
                QVERIFY(xr.attributes().value(QStringLiteral("lane")).toInt() < 0);
                QCOMPARE(xr.attributes().value(QStringLiteral("offset")).toString(), QStringLiteral("3600/2400s"));
                audioNested = true;
            }
            if (name == QLatin1String("marker") && parentInSpine)
                markerNested = true;
            stack.append(name);
        }
        QVERIFY2(!xr.hasError(), qPrintable(xr.errorString()));
        QVERIFY(audioNested);
        QVERIFY(markerNested);
    }

    // 2. CMX 3600 EDL round-trip via EdlReader.
    const QByteArray edl = drift::interchange::exportToEdl(p);
    QVERIFY(!edl.isEmpty());
    const auto parsedEdl = drift::edl::readProjectData(edl, QString());
    QVERIFY2(parsedEdl.has_value(), parsedEdl ? "" : qPrintable(parsedEdl.error()));
    QVERIFY(!parsedEdl->tracks().isEmpty());
    QVERIFY(!parsedEdl->tracks().at(0).clips.isEmpty());

    // 3. OpenTimelineIO JSON round-trip via OtioReader.
    const QByteArray otio = drift::interchange::exportToOtio(p);
    QVERIFY(!otio.isEmpty());
    const auto parsedOtio = drift::otio::readProjectData(otio, QString());
    QVERIFY2(parsedOtio.has_value(), parsedOtio ? "" : qPrintable(parsedOtio.error()));
    QCOMPARE(parsedOtio->tracks().size(), 2);
    QCOMPARE(parsedOtio->tracks().at(0).clips.size(), 1);
    QCOMPARE(parsedOtio->tracks().at(1).clips.size(), 1);

    // 4. Markers/Regions TSV.
    const QByteArray tsv = drift::interchange::exportToVegasMarkersTsv(p);
    QVERIFY(!tsv.isEmpty());
    const QString tsvStr = QString::fromUtf8(tsv);
    QVERIFY(tsvStr.contains(QStringLiteral("Beat 1")));

    // 5. File writer helper.
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString outOtio = tmpDir.filePath(QStringLiteral("timeline.otio"));
    const auto exported = drift::interchange::exportProjectInterchange(p, outOtio);
    QVERIFY2(exported.has_value(), exported ? "" : qPrintable(exported.error()));
    QVERIFY(QFileInfo::exists(outOtio));
}

void CoreTest::fcpxmlAndOtioExportGainOpacitySpeedAndTitles()
{
    drift::Project p;
    p.setName(QStringLiteral("Parity Export"));
    p.setResolution(1920, 1080);
    p.setFps(24);
    if (p.tracks().isEmpty())
        p.tracks().append(drift::Track{.id = QStringLiteral("v1"), .type = drift::TrackType::Video, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip video;
    video.id = QStringLiteral("v1");
    video.name = QStringLiteral("Fast Rev");
    video.type = drift::ClipType::Video;
    video.path = QStringLiteral("/tmp/media/fast.mp4");
    video.timelineStart = 0;
    video.timelineDuration = drift::secondsToUs(2.0);
    video.srcIn = drift::secondsToUs(1.0);
    video.srcOut = drift::secondsToUs(5.0);
    video.speed = 2.0;
    video.reverse = true;
    video.opacity.setKeyframe(0, 0.5);
    video.volume.setKeyframe(0, 0.5);
    video.scaleX.setKeyframe(0, 1.25);
    video.scaleY.setKeyframe(0, 1.25);
    video.rotation.setKeyframe(0, 15.0);
    video.positionX.setKeyframe(0, 1060.0);
    video.positionY.setKeyframe(0, 640.0);

    drift::Clip title;
    title.id = QStringLiteral("t1");
    title.name = QStringLiteral("Opening Title");
    title.type = drift::ClipType::Text;
    title.textContent = QStringLiteral("Hello World");
    title.textStyle.fontFamily = QStringLiteral("Roboto");
    title.textStyle.pixelSize = 72;
    title.opacity.setKeyframe(0, 0.75);
    title.timelineStart = drift::secondsToUs(2.0);
    title.timelineDuration = drift::secondsToUs(3.0);

    p.tracks()[0].clips = {video, title};
    p.tracks()[0].volume = 0.8;
    p.tracks()[0].pan = -0.25;

    // 1. analyzeExport should not flag text, constant speed/reverse, or single-key static values for fcpxml/otio.
    for (const QString &fmt : {QStringLiteral("fcpxml"), QStringLiteral("otio")}) {
        const auto report = drift::interchange::analyzeExport(p, fmt);
        for (const auto &issue : report.issues) {
            QVERIFY2(issue.category != QLatin1String("text"), qPrintable(fmt));
            QVERIFY2(issue.category != QLatin1String("speed"), qPrintable(fmt));
            QVERIFY2(issue.category != QLatin1String("keyframes"), qPrintable(fmt));
        }
    }

    // 2. FCPXML emits title resource, title text, timeMap, transform, blend, and volume.
    const QByteArray fcpxml = drift::interchange::exportToFcpxml(p);
    QVERIFY(fcpxml.contains("<effect id=\"r_title\""));
    QVERIFY(fcpxml.contains("<title "));
    QVERIFY(fcpxml.contains("Hello World"));
    QVERIFY(fcpxml.contains("<timeMap>"));
    QVERIFY(fcpxml.contains("<adjust-transform "));
    // Drift y-down 640 on a 1080 canvas (halfH=540) maps to FCPXML y-up -100.
    QVERIFY(fcpxml.contains("position=\"100.00 -100.00\""));
    QVERIFY(fcpxml.contains("<adjust-blend amount=\"0.5000\""));
    QVERIFY(fcpxml.contains("<adjust-volume amount=\"-6.02dB\""));
    // In <title>, adjust-* elements must precede <text> per the FCPXML DTD.
    const qsizetype titlePos = fcpxml.indexOf("<title ");
    QVERIFY(titlePos >= 0);
    const qsizetype titleBlendPos = fcpxml.indexOf("<adjust-blend amount=\"0.7500\"", titlePos);
    const qsizetype titleTextPos = fcpxml.indexOf("<text>", titlePos);
    QVERIFY(titleBlendPos > titlePos && titleTextPos > titleBlendPos);
    QXmlStreamReader xr(fcpxml);
    while (!xr.atEnd())
        xr.readNext();
    QVERIFY2(!xr.hasError(), qPrintable(xr.errorString()));

    // 3. OTIO emits LinearTimeWarp.1, GeneratorReference.1, clip/track metadata, and round-trips speed+reverse.
    const QByteArray otio = drift::interchange::exportToOtio(p);
    const QJsonObject root = QJsonDocument::fromJson(otio).object();
    const QJsonObject track0 = root.value(QStringLiteral("tracks")).toObject()
                                   .value(QStringLiteral("children")).toArray().at(0).toObject();
    const QJsonObject trackMeta = track0.value(QStringLiteral("metadata")).toObject()
                                      .value(QStringLiteral("drift")).toObject();
    QCOMPARE(trackMeta.value(QStringLiteral("volume")).toDouble(), 0.8);
    QCOMPARE(trackMeta.value(QStringLiteral("pan")).toDouble(), -0.25);

    const QJsonArray children = track0.value(QStringLiteral("children")).toArray();
    QCOMPARE(children.size(), 2);
    const QJsonObject c0 = children.at(0).toObject();
    const QJsonObject c0Meta = c0.value(QStringLiteral("metadata")).toObject()
                                   .value(QStringLiteral("drift")).toObject();
    QCOMPARE(c0Meta.value(QStringLiteral("opacity")).toDouble(), 0.5);
    QCOMPARE(c0Meta.value(QStringLiteral("gain")).toDouble(), 0.5);
    const QJsonObject c1Ref = children.at(1).toObject().value(QStringLiteral("media_reference")).toObject();
    QCOMPARE(c1Ref.value(QStringLiteral("OTIO_SCHEMA")).toString(), QStringLiteral("GeneratorReference.1"));
    QCOMPARE(c1Ref.value(QStringLiteral("parameters")).toObject().value(QStringLiteral("text")).toString(),
             QStringLiteral("Hello World"));

    drift::interchange::InterchangeReport otioReport;
    const auto parsedOtio = drift::otio::readProjectData(otio, QString(), &otioReport);
    QVERIFY2(parsedOtio.has_value(), parsedOtio ? "" : qPrintable(parsedOtio.error()));
    for (const auto &issue : otioReport.issues) {
        QVERIFY2(issue.category != QLatin1String("generator"), qPrintable(issue.message));
    }
    const auto &otioClips = parsedOtio->tracks().at(0).clips;
    QCOMPARE(otioClips.size(), 2);
    const drift::Clip &rtVideo = otioClips.at(0);
    QCOMPARE(rtVideo.speed, 2.0);
    QCOMPARE(rtVideo.reverse, true);
    QCOMPARE(rtVideo.opacity.evaluateAt(0), 0.5);
    QCOMPARE(rtVideo.volume.evaluateAt(0), 0.5);
    QCOMPARE(rtVideo.scaleX.evaluateAt(0), 1.25);
    QCOMPARE(rtVideo.scaleY.evaluateAt(0), 1.25);
    QCOMPARE(rtVideo.rotation.evaluateAt(0), 15.0);
    QCOMPARE(rtVideo.positionX.evaluateAt(0), 1060.0);
    QCOMPARE(rtVideo.positionY.evaluateAt(0), 640.0);
    const drift::Clip &rtTitle = otioClips.at(1);
    QCOMPARE(rtTitle.type, drift::ClipType::Text);
    QCOMPARE(rtTitle.textContent, QStringLiteral("Hello World"));
    QCOMPARE(rtTitle.textStyle.fontFamily, QStringLiteral("Roboto"));
    QCOMPARE(rtTitle.textStyle.pixelSize, 72);
    QCOMPARE(rtTitle.opacity.evaluateAt(0), 0.75);
}

void CoreTest::chapterSpansSortingClampingDedupAndFallback()
{
    drift::Project p;
    drift::Clip c;
    c.id = QStringLiteral("c1");
    c.timelineStart = 0;
    c.timelineDuration = drift::secondsToUs(100.0);
    p.tracks()[0].clips.append(c);

    // Empty bookmarks -> empty spans.
    QVERIFY(drift::interchange::chapterSpans(p).isEmpty());

    // Unsorted bookmarks, duplicate timestamp, untitled fallback, and color.
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(40.0), QStringLiteral("   "), QColor()});
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(10.0), QStringLiteral(" First "), QColor(QStringLiteral("#336699"))});
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(10.0), QStringLiteral("Duplicate"), QColor()});
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(100.0), QStringLiteral("AtEnd"), QColor()});
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(0.0), QStringLiteral("Intro"), QColor()});

    const auto spans = drift::interchange::chapterSpans(p);
    QCOMPARE(spans.size(), 3);

    QCOMPARE(spans[0].index, 1);
    QCOMPARE(spans[0].startUs, drift::secondsToUs(0.0));
    QCOMPARE(spans[0].endUs, drift::secondsToUs(10.0));
    QCOMPARE(spans[0].title, QStringLiteral("Intro"));
    QVERIFY(!spans[0].color.isValid());

    QCOMPARE(spans[1].index, 2);
    QCOMPARE(spans[1].startUs, drift::secondsToUs(10.0));
    QCOMPARE(spans[1].endUs, drift::secondsToUs(40.0));
    QCOMPARE(spans[1].title, QStringLiteral("First"));
    QCOMPARE(spans[1].color, QColor(QStringLiteral("#336699")));

    QCOMPARE(spans[2].index, 3);
    QCOMPARE(spans[2].startUs, drift::secondsToUs(40.0));
    QCOMPARE(spans[2].endUs, drift::secondsToUs(100.0));
    QCOMPARE(spans[2].title, QStringLiteral("Chapter 3"));

    // Range clamping excludes bookmarks outside [rangeStartUs, rangeEndUs) and caps final endUs.
    const auto ranged = drift::interchange::chapterSpans(p, drift::secondsToUs(5.0), drift::secondsToUs(50.0));
    QCOMPARE(ranged.size(), 2);
    QCOMPARE(ranged[0].index, 1);
    QCOMPARE(ranged[0].startUs, drift::secondsToUs(10.0));
    QCOMPARE(ranged[0].endUs, drift::secondsToUs(40.0));
    QCOMPARE(ranged[1].index, 2);
    QCOMPARE(ranged[1].startUs, drift::secondsToUs(40.0));
    QCOMPARE(ranged[1].endUs, drift::secondsToUs(50.0));
    QCOMPARE(ranged[1].title, QStringLiteral("Chapter 2"));

    QVERIFY(drift::interchange::chapterSpans(p, drift::secondsToUs(50.0), drift::secondsToUs(50.0)).isEmpty());
}

void CoreTest::chapterExportersTxtCsvAndJson()
{
    QCOMPARE(drift::interchange::formatYouTubeTimestamp(-1000), QStringLiteral("0:00"));
    QCOMPARE(drift::interchange::formatYouTubeTimestamp(0), QStringLiteral("0:00"));
    QCOMPARE(drift::interchange::formatYouTubeTimestamp(drift::secondsToUs(65.0)), QStringLiteral("1:05"));
    QCOMPARE(drift::interchange::formatYouTubeTimestamp(drift::secondsToUs(754.0)), QStringLiteral("12:34"));
    QCOMPARE(drift::interchange::formatYouTubeTimestamp(drift::secondsToUs(3725.0)), QStringLiteral("1:02:05"));

    drift::Project p;
    p.setName(QStringLiteral("Episode 1"));
    p.setFps(30);
    drift::Clip c;
    c.id = QStringLiteral("c1");
    c.timelineStart = 0;
    c.timelineDuration = drift::secondsToUs(120.0);
    p.tracks()[0].clips.append(c);

    p.bookmarks().append(drift::Bookmark{0, QStringLiteral("Intro"), QColor(QStringLiteral("#112233"))});
    p.bookmarks().append(drift::Bookmark{drift::secondsToUs(83.0), QStringLiteral("Main, \"Quoted\""), QColor()});

    const QByteArray txt = drift::interchange::exportToChaptersTxt(p);
    QCOMPARE(QString::fromUtf8(txt), QStringLiteral("0:00 Intro\n1:23 Main, \"Quoted\"\n"));

    const QByteArray csv = drift::interchange::exportToChaptersCsv(p);
    const QStringList csvLines = QString::fromUtf8(csv).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QCOMPARE(csvLines.size(), 3);
    QCOMPARE(csvLines[0], QStringLiteral("index,start_seconds,end_seconds,duration_seconds,start_timecode,end_timecode,title"));
    QCOMPARE(csvLines[1], QStringLiteral("1,0.000,83.000,83.000,00:00:00:00,00:01:23:00,Intro"));
    QCOMPARE(csvLines[2], QStringLiteral("2,83.000,120.000,37.000,00:01:23:00,00:02:00:00,\"Main, \"\"Quoted\"\"\""));

    const QByteArray json = drift::interchange::exportToChaptersJson(p);
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    QVERIFY(doc.isObject());
    const QJsonObject root = doc.object();
    QCOMPARE(root.value(QStringLiteral("project")).toString(), QStringLiteral("Episode 1"));
    QCOMPARE(root.value(QStringLiteral("durationSeconds")).toDouble(), 120.0);
    const QJsonArray chapters = root.value(QStringLiteral("chapters")).toArray();
    QCOMPARE(chapters.size(), 2);
    const QJsonObject ch0 = chapters.at(0).toObject();
    QCOMPARE(ch0.value(QStringLiteral("index")).toInt(), 1);
    QCOMPARE(ch0.value(QStringLiteral("startSeconds")).toDouble(), 0.0);
    QCOMPARE(ch0.value(QStringLiteral("endSeconds")).toDouble(), 83.0);
    QCOMPARE(ch0.value(QStringLiteral("durationSeconds")).toDouble(), 83.0);
    QCOMPARE(ch0.value(QStringLiteral("title")).toString(), QStringLiteral("Intro"));
    QCOMPARE(ch0.value(QStringLiteral("color")).toString(), QStringLiteral("#112233"));
    const QJsonObject ch1 = chapters.at(1).toObject();
    QCOMPARE(ch1.value(QStringLiteral("title")).toString(), QStringLiteral("Main, \"Quoted\""));
    QVERIFY(!ch1.contains(QStringLiteral("color")));

    // analyzeExport treats chapter formats like marker-only exports.
    for (const QString &fmt : {QStringLiteral("chapters_txt"), QStringLiteral("chapters_csv"), QStringLiteral("chapters_json")}) {
        const auto report = drift::interchange::analyzeExport(p, fmt);
        QCOMPARE(report.issues.size(), 1);
        QCOMPARE(report.issues.first().category, QStringLiteral("clips"));
    }

    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    QVERIFY(drift::interchange::exportProjectInterchange(
        p, tmpDir.filePath(QStringLiteral("chapters.txt")), QStringLiteral("chapters_txt")).has_value());
    QVERIFY(drift::interchange::exportProjectInterchange(
        p, tmpDir.filePath(QStringLiteral("chapters.csv"))).has_value());
    QVERIFY(drift::interchange::exportProjectInterchange(
        p, tmpDir.filePath(QStringLiteral("chapters.json"))).has_value());
}

void CoreTest::sanitizeChapterFilenameCases()
{
    QCOMPARE(drift::interchange::sanitizeChapterFilename(1, 5, QStringLiteral("Intro")),
             QStringLiteral("01 - Intro"));
    QCOMPARE(drift::interchange::sanitizeChapterFilename(3, 100, QStringLiteral("Part: 3 / A*B?\"<|>\\")),
             QStringLiteral("003 - Part_ 3 _ A_B______"));
    QCOMPARE(drift::interchange::sanitizeChapterFilename(2, 10, QStringLiteral("  Hello   World  ")),
             QStringLiteral("02 - Hello World"));
    QCOMPARE(drift::interchange::sanitizeChapterFilename(4, 10, QStringLiteral("   ")),
             QStringLiteral("04 - Chapter"));
    QCOMPARE(drift::interchange::sanitizeChapterFilename(1, 9, QStringLiteral("A\x01\x1f""B")),
             QStringLiteral("01 - A__B"));
}
