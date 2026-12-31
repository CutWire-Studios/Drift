#include <QtTest>

#include <QFile>
#include <QTemporaryDir>

#include "core/interchange/VegasReader.h"
#include "core/project/Project.h"
#include "core/project/Track.h"
#include "core/project/clip/Clip.h"

namespace {

static const uint8_t kW64Riff[16] = {
    0x72, 0x69, 0x66, 0x66, 0x2e, 0x91, 0xcf, 0x11, 0xa5, 0xd6, 0x28, 0xdb, 0x04, 0xc1, 0x00, 0x00
};
static const uint8_t kW64Wave[16] = {
    0xef, 0x29, 0xc4, 0x46, 0x4a, 0x90, 0xd2, 0x11, 0x87, 0x22, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
};
static const uint8_t kW64List[16] = {
    0x6c, 0x69, 0x73, 0x74, 0x2f, 0x91, 0xcf, 0x11, 0xa5, 0xd6, 0x28, 0xdb, 0x04, 0xc1, 0x00, 0x00
};
static const uint8_t kTypeTimeline[16] = {
    0x47, 0x07, 0x6c, 0x4d, 0x16, 0x23, 0xd2, 0x11, 0x86, 0xb0, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
};
static const uint8_t kTypeTrack[16] = {
    0x48, 0x07, 0x6c, 0x4d, 0x16, 0x23, 0xd2, 0x11, 0x86, 0xb0, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
};
static const uint8_t kTypeEventContainer[16] = {
    0x49, 0x07, 0x6c, 0x4d, 0x16, 0x23, 0xd2, 0x11, 0x86, 0xb0, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
};
static const uint8_t kTypeEvent[16] = {
    0x4a, 0x07, 0x6c, 0x4d, 0x16, 0x23, 0xd2, 0x11, 0x86, 0xb0, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
};
static const uint8_t kChunkEventTime[16] = {
    0x6a, 0x20, 0x8d, 0x16, 0x21, 0x23, 0xd2, 0x11, 0x86, 0xb0, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
};
static const uint8_t kChunkSettings[16] = {
    0xb2, 0x8f, 0x2d, 0x5a, 0x23, 0x0f, 0x11, 0xd2, 0xaf, 0x86, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
};
static const uint8_t kTypeEventGroupList[16] = {
    0x18, 0x3e, 0xe7, 0xb8, 0x4c, 0x7f, 0x6b, 0x45, 0x93, 0xcd, 0x68, 0x66, 0xb9, 0x5e, 0x5f, 0x2b
};
static const uint8_t kChunkEventGroup[16] = {
    0x32, 0xe1, 0x01, 0xe9, 0x77, 0xc6, 0x04, 0x46, 0xac, 0x9d, 0xdb, 0x0b, 0x87, 0xb4, 0xee, 0xbd
};
static const uint8_t kTypeMarkerList[16] = {
    0xb5, 0x00, 0x09, 0x1f, 0x84, 0xdc, 0x43, 0x47, 0x81, 0xcb, 0x08, 0x77, 0x44, 0x40, 0x45, 0x98
};
static const uint8_t kTypeMediaPool[16] = {
    0x5b, 0x2d, 0x8f, 0xb2, 0x0f, 0x23, 0xd2, 0x11, 0x86, 0xaf, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
};
static const uint8_t kChunkEventTake[16] = {
    0x6d, 0x20, 0x8d, 0x16, 0x21, 0x23, 0xd2, 0x11, 0x86, 0xb0, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
};
static const uint8_t kGuidMarker[16] = {
    0x56, 0x62, 0xf7, 0xab, 0x2d, 0x39, 0xd2, 0x11, 0x86, 0xc7, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
};

void writeU32(QByteArray &b, quint32 v)
{
    b.append(reinterpret_cast<const char *>(&v), 4);
}

void writeU64(QByteArray &b, quint64 v)
{
    b.append(reinterpret_cast<const char *>(&v), 8);
}

void writeGuid(QByteArray &b, const uint8_t *g)
{
    b.append(reinterpret_cast<const char *>(g), 16);
}

QByteArray makeChunk(const uint8_t *guid, const QByteArray &payload)
{
    QByteArray chunk;
    writeGuid(chunk, guid);
    writeU64(chunk, 24 + payload.size());
    chunk.append(payload);
    return chunk;
}

QByteArray makeList(const uint8_t *typeGuid, const QByteArray &subChunks)
{
    QByteArray payload;
    writeGuid(payload, typeGuid);
    payload.append(subChunks);
    return makeChunk(kW64List, payload);
}

QByteArray makeEvent(quint64 startTicks, quint64 durTicks, quint32 mediaId = 0)
{
    QByteArray time;
    time.append(16, 0);
    writeU64(time, startTicks);
    writeU64(time, durTicks);
    QByteArray chunks = makeChunk(kChunkEventTime, time);
    if (mediaId != 0) {
        QByteArray take(36, 0);
        writeU32(take, mediaId);
        chunks.append(makeChunk(kChunkEventTake, take));
    }
    return makeList(kTypeEvent, chunks);
}

QByteArray makeMediaEntry(quint32 mediaId, const QString &path)
{
    QByteArray payload(60, 0);
    writeU32(payload, mediaId);
    payload.append(reinterpret_cast<const char *>(path.utf16()), path.size() * 2 + 2);
    payload.append(QByteArray((8 - payload.size() % 8) % 8, 0));
    return makeChunk(kChunkSettings, payload);
}

QByteArray makeProject(const QByteArray &extraChunks, const QByteArray &events)
{
    QByteArray body = makeChunk(kChunkSettings, QByteArray(48, 0));
    body.append(makeList(kTypeTimeline, makeList(kTypeTrack, makeList(kTypeEventContainer, events))));
    body.append(extraChunks);
    QByteArray data;
    writeGuid(data, kW64Riff);
    writeU64(data, 40 + body.size());
    writeGuid(data, kW64Wave);
    data.append(body);
    return data;
}

QByteArray readFixture()
{
    QFile file(QStringLiteral(DRIFT_TEST_DATA_DIR "/sample.veg"));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void patchU64(QByteArray &data, qsizetype offset, quint64 value)
{
    std::memcpy(data.data() + offset, &value, 8);
}

} // namespace

class TestInterchangeVegas : public QObject
{
    Q_OBJECT

private slots:
    void detectsVegasProject();
    void invalidDataFailsGracefully();
    void readsFixtureVegasProject();
    void detectsCrossfadesAndTransitions();
    void readsTimelineMarkers();
    void absurdChunkSizesFailCleanly();
    void absurdEventCountFailsCleanly();
    void truncatedProjectFailsCleanly();
    void absurdTickValuesAreClamped();
    void missingMediaKeepsStoredPath();
    void nestedProjectIsParsedOncePerImport();
    void selfReferencingProjectIsCounted();
    void roundsAbuttingEventTicksWithoutGaps();
    void parsesVideoTrackBlendModeAndOpacity();
    void parsesCreditRollWithRollUpScroll();
    void parsesEventFadeCurvesAndLevel();
    void parsesSubclipOffsetAndReverse();
    void mapsStarburstGlowToBloomGlow();
};

void TestInterchangeVegas::detectsVegasProject()
{
    QVERIFY(drift::vegas::isVegasProject(QStringLiteral(DRIFT_TEST_DATA_DIR "/sample.veg")));
    QVERIFY(!drift::vegas::isVegasProject(QStringLiteral("/nonexistent/file.txt")));
    QVERIFY(!drift::vegas::isVegasData(QByteArray("This is not a Wave64 RIFF file at all.")));
}

void TestInterchangeVegas::invalidDataFailsGracefully()
{
    const auto result = drift::vegas::readProjectData(QByteArray("random truncated junk"), QString());
    QVERIFY(!result.has_value());
    QVERIFY(!result.error().isEmpty());
}

void TestInterchangeVegas::readsFixtureVegasProject()
{
    const auto optProj = drift::vegas::readProject(QStringLiteral(DRIFT_TEST_DATA_DIR "/sample.veg"));
    QVERIFY2(optProj.has_value(), optProj ? "" : qPrintable(optProj.error()));

    const drift::Project &proj = *optProj;
    QCOMPARE(proj.tracks().size(), 5);
    QCOMPARE(proj.assets().size(), 19);
    QCOMPARE(proj.width(), 1920);
    QCOMPARE(proj.height(), 1080);
    QCOMPARE(proj.fps(), 24);

    bool foundVideoTrack = false;
    bool foundAudioTrack = false;
    int totalClips = 0;

    for (const drift::Track &track : proj.tracks()) {
        if (track.type == drift::TrackType::Video)
            foundVideoTrack = true;
        if (track.type == drift::TrackType::Audio)
            foundAudioTrack = true;

        totalClips += track.clips.size();
        for (const drift::Clip &clip : track.clips) {
            QVERIFY(!clip.id.isEmpty());
            QVERIFY(clip.timelineDuration > 0);
            QVERIFY(clip.srcOut >= clip.srcIn);
            QVERIFY(clip.opacity.isEmpty());
            QVERIFY(clip.volume.isEmpty());
            QCOMPARE(clip.blendMode, drift::BlendMode::Normal);
            // In sample.veg, video events use VEGAS's Smooth default (code 4) and audio events use
            // EqualPower (in=2, out=-2).
            const drift::FadeCurve expectedCurve =
                track.type == drift::TrackType::Audio ? drift::FadeCurve::EqualPower : drift::FadeCurve::Smooth;
            QCOMPARE(clip.fadeInCurve, expectedCurve);
            QCOMPARE(clip.fadeOutCurve, expectedCurve);
        }
    }

    QVERIFY(foundVideoTrack);
    QVERIFY(foundAudioTrack);
    QVERIFY(totalClips > 0);

    QCOMPARE(proj.tracks()[0].type, drift::TrackType::Video);
    QCOMPARE(proj.tracks()[0].clips.size(), 52);
    QCOMPARE(proj.tracks()[1].type, drift::TrackType::Audio);
    QCOMPARE(proj.tracks()[1].clips.size(), 20);

    const drift::Clip &first = proj.tracks()[0].clips[0];
    QCOMPARE(first.timelineStart, 0);
    QCOMPARE(first.timelineDuration, 26178096);
    QCOMPARE(first.srcIn, 63022323);
    QCOMPARE(first.srcOut, 89200419);
    QCOMPARE(proj.tracks()[0].clips[1].timelineStart, 26178096);
}

void TestInterchangeVegas::detectsCrossfadesAndTransitions()
{
    const QByteArray data = makeProject({}, makeEvent(0, 30000000) + makeEvent(20000000, 30000000));

    const auto optProj = drift::vegas::readProjectData(data, QString());
    QVERIFY2(optProj.has_value(), optProj ? "" : qPrintable(optProj.error()));
    const drift::Project &proj = *optProj;

    QCOMPARE(proj.tracks().size(), 1);
    QCOMPARE(proj.tracks()[0].clips.size(), 2);
    QCOMPARE(proj.tracks()[0].transitions.size(), 1);

    const auto &tr = proj.tracks()[0].transitions[0];
    QCOMPARE(tr.fromClipId, proj.tracks()[0].clips[0].id);
    QCOMPARE(tr.toClipId, proj.tracks()[0].clips[1].id);
    QCOMPARE(tr.kindId, QStringLiteral("crossfade"));
    QCOMPARE(tr.durationUs, 1000000);

    drift::TimeUs startUs = 0, endUs = 0;
    QVERIFY(drift::transitionWindow(proj.tracks()[0], tr, startUs, endUs));
    QCOMPARE(startUs, 2000000);
    QCOMPARE(endUs, 3000000);
}

void TestInterchangeVegas::readsTimelineMarkers()
{
    QByteArray marker;
    writeGuid(marker, kGuidMarker);
    writeU64(marker, 0);
    writeU32(marker, 28);
    writeU32(marker, 7);
    writeU64(marker, 50000000);
    writeU64(marker, 0);
    const QString name = QStringLiteral("Intro");
    writeU32(marker, quint32(name.size() * 2 + 2));
    marker.append(reinterpret_cast<const char *>(name.utf16()), name.size() * 2 + 2);
    marker.append(QByteArray(8 - marker.size() % 8, 0));

    const QByteArray data = makeProject(makeList(kTypeMarkerList, marker), makeEvent(0, 30000000));
    const auto optProj = drift::vegas::readProjectData(data, QString());
    QVERIFY2(optProj.has_value(), optProj ? "" : qPrintable(optProj.error()));
    QCOMPARE(optProj->bookmarks().size(), 1);
    QCOMPARE(optProj->bookmarks()[0].timeUs, 5000000);
    QCOMPARE(optProj->bookmarks()[0].label, name);
}

void TestInterchangeVegas::absurdChunkSizesFailCleanly()
{
    const quint64 absurd = 0xFFFFFFFFFFFFFFF8ULL;

    QByteArray header = makeProject({}, makeEvent(0, 10000000));
    patchU64(header, 56, absurd);
    QVERIFY(!drift::vegas::readProjectData(header).has_value());

    // Every chunk header in the fixture, one at a time, claims to be larger than the address space.
    const QByteArray fixture = readFixture();
    QVERIFY(!fixture.isEmpty());
    qsizetype pos = 40;
    int patched = 0;
    while (pos + 24 <= fixture.size()) {
        quint64 size = 0;
        std::memcpy(&size, fixture.constData() + pos + 16, 8);
        QByteArray copy = fixture;
        patchU64(copy, pos + 16, absurd);
        (void)drift::vegas::readProjectData(copy);
        ++patched;
        if (size < 24 || size > quint64(fixture.size() - pos))
            break;
        pos += (size + 7) & ~quint64(7);
    }
    QVERIFY(patched > 3);

    // Nested chunk headers too: walk every LIST chunk recursively and corrupt each unique
    // (guid, listType, depth) chunk size field, plus a coarse sweep across the rest of the file.
    QSet<QByteArray> seenKeys;
    QList<qsizetype> nestedSizeOffsets;
    const auto collectNested = [&](auto &&self, qsizetype start, qsizetype end, int depth) -> void {
        qsizetype cur = start;
        while (cur + 24 <= end) {
            quint64 sz = 0;
            std::memcpy(&sz, fixture.constData() + cur + 16, 8);
            const bool isList = std::memcmp(fixture.constData() + cur, kW64List, 16) == 0 && sz >= 40;
            QByteArray key(fixture.constData() + cur, 16);
            if (isList)
                key.append(fixture.constData() + cur + 24, 16);
            key.append(char(depth));
            if (!seenKeys.contains(key)) {
                seenKeys.insert(key);
                nestedSizeOffsets.append(cur + 16);
            }
            if (sz < 24 || sz > quint64(end - cur))
                break;
            if (isList)
                self(self, cur + 40, cur + qsizetype(sz), depth + 1);
            cur += qsizetype((sz + 7) & ~quint64(7));
        }
    };
    collectNested(collectNested, 40, fixture.size(), 0);
    QVERIFY(nestedSizeOffsets.size() > patched);

    QByteArray copy = fixture;
    for (qsizetype off : nestedSizeOffsets) {
        patchU64(copy, off, absurd);
        (void)drift::vegas::readProjectData(copy);
        std::memcpy(copy.data() + off, fixture.constData() + off, 8);
    }
    for (qsizetype off = 56; off + 8 <= fixture.size(); off += 4096) {
        patchU64(copy, off, absurd);
        (void)drift::vegas::readProjectData(copy);
        std::memcpy(copy.data() + off, fixture.constData() + off, 8);
    }
}

void TestInterchangeVegas::absurdEventCountFailsCleanly()
{
    QByteArray group;
    group.append(8, 0);
    writeU32(group, 0xFFFFFFFFu);
    writeU32(group, 0);
    const QByteArray groups = makeList(kTypeEventGroupList, makeChunk(kChunkEventGroup, group));

    const QByteArray data = makeProject(groups, makeEvent(0, 10000000));
    const auto optProj = drift::vegas::readProjectData(data, QString());
    QVERIFY2(optProj.has_value(), optProj ? "" : qPrintable(optProj.error()));
    QCOMPARE(optProj->tracks()[0].clips.size(), 1);
}

void TestInterchangeVegas::truncatedProjectFailsCleanly()
{
    const QByteArray fixture = readFixture();
    QVERIFY(!fixture.isEmpty());
    for (qsizetype len = 0; len < fixture.size(); len += 4099)
        (void)drift::vegas::readProjectData(fixture.left(len));
    for (qsizetype len = fixture.size() - 40; len < fixture.size(); ++len)
        (void)drift::vegas::readProjectData(fixture.left(len));
}

void TestInterchangeVegas::absurdTickValuesAreClamped()
{
    const QByteArray data = makeProject({}, makeEvent(0xFFFFFFFFFFFFFFFFULL, 0xFFFFFFFFFFFFFFF0ULL));
    const auto optProj = drift::vegas::readProjectData(data, QString());
    QVERIFY2(optProj.has_value(), optProj ? "" : qPrintable(optProj.error()));
    QCOMPARE(optProj->tracks()[0].clips.size(), 1);
    const drift::Clip &clip = optProj->tracks()[0].clips[0];
    QVERIFY(clip.timelineStart >= 0 && clip.timelineStart < Q_INT64_C(1) << 50);
    QVERIFY(clip.timelineDuration > 0 && clip.timelineDuration < Q_INT64_C(1) << 50);
    QVERIFY(clip.timelineEnd() > clip.timelineStart);
}

void TestInterchangeVegas::missingMediaKeepsStoredPath()
{
    const auto optProj = drift::vegas::readProject(QStringLiteral(DRIFT_TEST_DATA_DIR "/sample.veg"));
    QVERIFY2(optProj.has_value(), optProj ? "" : qPrintable(optProj.error()));
    for (const drift::MediaAsset &asset : optProj->assets()) {
        if (asset.kind == drift::MediaKind::Composite)
            continue;
        QVERIFY2(asset.path.contains(QLatin1Char('/')), qPrintable(asset.path));
        QVERIFY2(!asset.path.contains(QLatin1Char('\\')), qPrintable(asset.path));
    }
}

void TestInterchangeVegas::nestedProjectIsParsedOncePerImport()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto write = [&](const QString &name, const QByteArray &data) {
        QFile file(dir.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(data);
    };

    write(QStringLiteral("inner.veg"), makeProject({}, makeEvent(0, 20000000)));

    const QByteArray pool = makeList(kTypeMediaPool, makeMediaEntry(1, QStringLiteral("C:\\Footage\\inner.veg"))
                                                         + makeMediaEntry(2, QStringLiteral("D:\\Other\\inner.veg")));
    write(QStringLiteral("outer.veg"), makeProject(pool, makeEvent(0, 10000000, 1) + makeEvent(10000000, 10000000, 2)));

    drift::interchange::InterchangeReport report;
    const auto optProj = drift::vegas::readProject(dir.filePath(QStringLiteral("outer.veg")), &report);
    QVERIFY2(optProj.has_value(), optProj ? "" : qPrintable(optProj.error()));
    QCOMPARE(report.droppedCount(), 0);
    QCOMPARE(optProj->sequenceIds().size(), 1);
    const auto &clips = optProj->tracks()[0].clips;
    QCOMPARE(clips.size(), 2);
    QVERIFY(!clips[0].sequenceId.isEmpty());
    QCOMPARE(clips[0].sequenceId, clips[1].sequenceId);
    QCOMPARE(clips[0].sequenceId, optProj->sequenceIds().first());
}

void TestInterchangeVegas::selfReferencingProjectIsCounted()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QByteArray pool = makeList(kTypeMediaPool, makeMediaEntry(1, QStringLiteral("C:\\Footage\\self.veg")));
    QFile file(dir.filePath(QStringLiteral("self.veg")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(makeProject(pool, makeEvent(0, 10000000, 1)));
    file.close();

    drift::interchange::InterchangeReport report;
    const auto optProj = drift::vegas::readProject(file.fileName(), &report);
    QVERIFY2(optProj.has_value(), optProj ? "" : qPrintable(optProj.error()));
    QCOMPARE(report.droppedCount(), 1);
    QVERIFY(optProj->sequenceIds().isEmpty());
}

void TestInterchangeVegas::roundsAbuttingEventTicksWithoutGaps()
{
    // Two events whose boundaries fall at 10000006 ticks (1000000.6 us -> 1000001 us).
    const QByteArray events = makeEvent(0, 10000006) + makeEvent(10000006, 9999994);
    const auto proj = drift::vegas::readProjectData(makeProject(QByteArray(), events));
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    const auto &clips = proj->tracks().at(0).clips;
    QCOMPARE(clips.size(), 2);
    QCOMPARE(clips[0].timelineStart, drift::TimeUs(0));
    QCOMPARE(clips[0].timelineDuration, drift::TimeUs(1000001));
    QCOMPARE(clips[1].timelineStart, drift::TimeUs(1000001));
    QCOMPARE(clips[1].timelineDuration, drift::TimeUs(999999));
}

void TestInterchangeVegas::parsesVideoTrackBlendModeAndOpacity()
{
    static const uint8_t kListVideoTrackProps[16] = {
        0x28, 0x6c, 0xd4, 0x69, 0x0b, 0x7f, 0xd2, 0x11, 0x87, 0x17, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
    };
    static const uint8_t kChunkVideoTrackProps[16] = {
        0x29, 0x6c, 0xd4, 0x69, 0x0b, 0x7f, 0xd2, 0x11, 0x87, 0x17, 0x00, 0xc0, 0x4f, 0x8e, 0xdb, 0x8a
    };
    const auto makeTrackProject = [&](quint32 mode, float level) {
        QByteArray vprops(184, 0);
        std::memcpy(vprops.data() + 0x60, &mode, 4);
        std::memcpy(vprops.data() + 0x68, &level, 4);

        // Track header marking trackTypeCode = 2 (Video)
        QByteArray trackHdr(64, 0);
        const quint32 trackTypeVideo = 2;
        std::memcpy(trackHdr.data() + 32, &trackTypeVideo, 4);

        const QByteArray trackBody = makeChunk(kChunkSettings, trackHdr)
                                     + makeList(kTypeEventContainer, makeEvent(0, 10000000))
                                     + makeList(kListVideoTrackProps, makeChunk(kChunkVideoTrackProps, vprops));
        QByteArray body = makeChunk(kChunkSettings, QByteArray(48, 0));
        body.append(makeList(kTypeTimeline, makeList(kTypeTrack, trackBody)));
        QByteArray data;
        writeGuid(data, kW64Riff);
        writeU64(data, 40 + body.size());
        writeGuid(data, kW64Wave);
        data.append(body);
        return data;
    };

    {
        const auto proj = drift::vegas::readProjectData(makeTrackProject(6 /* Overlay */, 0.5f));
        QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
        const auto &clip = proj->tracks().at(0).clips.at(0);
        QCOMPARE(clip.blendMode, drift::BlendMode::Overlay);
        QVERIFY(qAbs(clip.opacity.evaluateAt(0) - 0.5) < 0.001);
    }
    {
        const auto proj = drift::vegas::readProjectData(makeTrackProject(3 /* Screen */, 1.0f));
        QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
        const auto &clip = proj->tracks().at(0).clips.at(0);
        QCOMPARE(clip.blendMode, drift::BlendMode::Screen);
        QVERIFY(clip.opacity.isEmpty());
    }
    {
        drift::interchange::InterchangeReport report;
        const auto proj = drift::vegas::readProjectData(makeTrackProject(1 /* Custom */, 1.0f), QString(), &report);
        QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
        const auto &clip = proj->tracks().at(0).clips.at(0);
        QCOMPARE(clip.blendMode, drift::BlendMode::Normal);
        const bool foundCompositeDegraded = std::any_of(
            report.issues.cbegin(), report.issues.cend(), [](const drift::interchange::InterchangeIssue &issue) {
                return issue.severity == drift::interchange::InterchangeIssue::Severity::Degraded
                       && issue.category == QLatin1String("composite");
            });
        QVERIFY(foundCompositeDegraded);
    }
}

void TestInterchangeVegas::parsesCreditRollWithRollUpScroll()
{
    auto appendUtf16 = [](QByteArray &b, const QString &s) {
        b.append(reinterpret_cast<const char *>(s.utf16()), s.size() * 2);
    };
    QByteArray payload(60, 0);
    writeU32(payload, 1);
    appendUtf16(payload, QStringLiteral("creditroll\0Scrolling\0"));
    const QString text = QStringLiteral("DIRECTOR\tAlice\r\nCAMERA\tBob\r\n");
    writeU32(payload, static_cast<quint32>(text.size() * 2));
    writeU32(payload, 2);
    appendUtf16(payload, text);
    payload.append(QByteArray((8 - payload.size() % 8) % 8, 0));

    const QByteArray pool = makeList(kTypeMediaPool, makeChunk(kChunkSettings, payload));
    const auto proj = drift::vegas::readProjectData(makeProject(pool, makeEvent(0, 50000000, 1)));
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    const auto &clip = proj->tracks().at(0).clips.at(0);
    QCOMPARE(clip.type, drift::ClipType::Text);
    QVERIFY(clip.textContent.contains(QStringLiteral("DIRECTOR")));
    QVERIFY(clip.textContent.contains(QStringLiteral("Bob")));
    QCOMPARE(clip.textStyle.scroll, drift::TextScroll::RollUp);
    QCOMPARE(clip.textStyle.scrollEnterOffscreen, true);
    QCOMPARE(clip.textStyle.scrollExitOffscreen, true);
}

void TestInterchangeVegas::parsesEventFadeCurvesAndLevel()
{
    QByteArray time(184, 0);
    const quint64 start = 0;
    const quint64 dur = 10000000;
    const quint64 fadeIn = 2000000;
    const quint64 fadeOut = 3000000;
    const qint32 inCurve = 1;  // Linear
    const qint32 outCurve = -2; // EqualPower
    const float lvl = 0.25f;
    std::memcpy(time.data() + 16, &start, 8);
    std::memcpy(time.data() + 24, &dur, 8);
    std::memcpy(time.data() + 108, &lvl, 4);
    std::memcpy(time.data() + 116, &inCurve, 4);
    std::memcpy(time.data() + 120, &outCurve, 4);
    std::memcpy(time.data() + 136, &fadeIn, 8);
    std::memcpy(time.data() + 144, &fadeOut, 8);

    const QByteArray ev = makeList(kTypeEvent, makeChunk(kChunkEventTime, time));
    const auto proj = drift::vegas::readProjectData(makeProject(QByteArray(), ev));
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    const auto &clip = proj->tracks().at(0).clips.at(0);
    QCOMPARE(clip.fadeInCurve, drift::FadeCurve::Linear);
    QCOMPARE(clip.fadeOutCurve, drift::FadeCurve::EqualPower);
    QVERIFY(qAbs(clip.volume.evaluateAt(0) - 0.25) < 0.001);
}

void TestInterchangeVegas::parsesSubclipOffsetAndReverse()
{
    const QString path = QStringLiteral("META:\\SubClip\\clip.mov[20000000][10000000][1]");
    const QByteArray pool = makeList(kTypeMediaPool, makeMediaEntry(1, path));
    const auto proj = drift::vegas::readProjectData(makeProject(pool, makeEvent(0, 10000000, 1)));
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    const auto &clip = proj->tracks().at(0).clips.at(0);
    QCOMPARE(clip.srcIn, drift::TimeUs(2000000));
    QCOMPARE(clip.reverse, true);
}

void TestInterchangeVegas::mapsStarburstGlowToBloomGlow()
{
    auto appendUtf16 = [](QByteArray &b, const QString &s) {
        b.append(reinterpret_cast<const char *>(s.utf16()), s.size() * 2);
    };
    QByteArray payload(60, 0);
    writeU32(payload, 1);
    appendUtf16(payload, QStringLiteral("C:\\Footage\\a.mov\0{Svfx:com.sonycreativesoftware:starburstvelvetmatter}\0"));
    appendUtf16(payload, QStringLiteral("Strength"));
    payload.append(2, 0);
    const double strength = 0.8;
    payload.append(reinterpret_cast<const char *>(&strength), 8);
    payload.append(QByteArray((8 - payload.size() % 8) % 8, 0));

    const QByteArray pool = makeList(kTypeMediaPool, makeChunk(kChunkSettings, payload));
    drift::interchange::InterchangeReport report;
    const auto proj = drift::vegas::readProjectData(makeProject(pool, makeEvent(0, 10000000, 1)), QString(), &report);
    QVERIFY2(proj.has_value(), proj ? "" : qPrintable(proj.error()));
    const auto &effects = proj->tracks().at(0).clips.at(0).effects;
    QCOMPARE(effects.size(), 1);
    QCOMPARE(effects.at(0).catalogId, QStringLiteral("bloom_glow"));
    QCOMPARE(effects.at(0).name, QStringLiteral("Starburst"));
    QVERIFY(qAbs(effects.at(0).parameters.value(QStringLiteral("intensity")).toDouble() - 1.2) < 0.01);
}

QTEST_MAIN(TestInterchangeVegas)
#include "tst_interchange_vegas.moc"
