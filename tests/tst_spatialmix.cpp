#include "core/edit/TimelineOps.h"
#include "core/project/Project.h"
#include "engine/audio/AudioMixer.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/encode/export/Exporter.h"
#include "engine/packages/audio/AudioEffectCatalog.h"

#include <QDataStream>
#include <QElapsedTimer>
#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <limits>

using namespace drift;

namespace {

constexpr int kRate = 48000;
constexpr int kFileSeconds = 12;

TimeUs ms(int value) { return TimeUs{value} * 1000; }
int framesOf(TimeUs us, int rate = kRate) { return int(us * rate / kUsPerSecond); }
TimeUs usOf(qint64 frames, int rate = kRate) { return frames * kUsPerSecond / rate; }

Track audioTrack(const QList<Clip> &clips)
{
    Track track;
    track.type = TrackType::Audio;
    track.clips = clips;
    return track;
}

// The direct sound alone, unless a test asks for a room.
const SpatialAudioSettings kNoRoom{SpatialOutput::Binaural, SpatialRoomPreset::None};

Project projectOf(const QList<Track> &tracks, const SpatialAudioSettings &settings = kNoRoom, int rate = kRate)
{
    Project project;
    project.setSampleRate(rate);
    project.setSpatialAudio(settings);
    project.tracks().clear();
    for (const Track &track : tracks)
        project.tracks().append(track);
    project.ensureTrackIds();
    return project;
}

Project projectOf(const Clip &clip, const SpatialAudioSettings &settings = kNoRoom, int rate = kRate)
{
    return projectOf(QList<Track>{audioTrack({clip})}, settings, rate);
}

QVector<float> renderWith(AudioMixer &mixer, TimeUs startUs, int frames, int blockFrames, int rate = kRate)
{
    QVector<float> out(frames * 2);
    for (int done = 0; done < frames; done += blockFrames)
        mixer.mix(startUs + usOf(done, rate), qMin(blockFrames, frames - done), rate, out.data() + qsizetype(done) * 2);
    return out;
}

QVector<float> render(const Project &project, TimeUs startUs, TimeUs lengthUs, int blockFrames = 1024, int rate = kRate,
                      bool spatial = true)
{
    ClipReaderPool::instance().resetAudioStreams();
    AudioMixer mixer;
    mixer.setMasterClipEnabled(false);
    mixer.setSpatialEnabled(spatial);
    mixer.setProject(&project);
    return renderWith(mixer, startUs, framesOf(lengthUs, rate), blockFrames, rate);
}

// Per channel (0, 1) or both (-1).
double rms(const QVector<float> &audio, TimeUs fromUs, TimeUs toUs, int channel = -1, int rate = kRate)
{
    double sum = 0.0;
    qsizetype count = 0;
    for (qsizetype i = qsizetype(framesOf(fromUs, rate)) * 2; i < qMin<qsizetype>(audio.size(), qsizetype(framesOf(toUs, rate)) * 2); ++i) {
        if (channel >= 0 && i % 2 != channel)
            continue;
        sum += double(audio[i]) * audio[i];
        ++count;
    }
    return std::sqrt(sum / double(qMax<qsizetype>(1, count)));
}

double worstDifference(const QVector<float> &a, const QVector<float> &b, qsizetype from = 0)
{
    double worst = std::abs(double(a.size() - b.size()));
    for (qsizetype i = from; i < qMin(a.size(), b.size()); ++i)
        worst = qMax(worst, double(std::fabs(a[i] - b[i])));
    return worst;
}

double db(double ratio) { return 20.0 * std::log10(ratio); }

// By how many samples the left ear lags the right one.
int leftLag(const QVector<float> &audio, int fromFrame, int frames)
{
    double best = -1.0;
    int lag = 0;
    for (int d = -60; d <= 60; ++d) {
        double sum = 0.0;
        for (int i = fromFrame; i < fromFrame + frames; ++i)
            sum += double(audio[(i + d) * 2]) * audio[i * 2 + 1];
        if (sum > best) {
            best = sum;
            lag = d;
        }
    }
    return lag;
}

SpatialAudioSettings inRoom(SpatialRoomPreset room) { return {SpatialOutput::Binaural, room}; }

} // namespace

class TestSpatialMix : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void offIsBitIdentical();
    void clipAtTheRight();
    void panIsReplaced();
    void gainsStillApply();
    void muteSoloAndMeters();
    void speakers();
    void blockSizeDoesNotMatter_data();
    void blockSizeDoesNotMatter();
    void seekEqualsPlayback();
    void clipEndRingsOut();
    void effectTailIsPlaced();
    void keyframedAndOrbitMovement();
    void placementHelper();
    void splitKeepsTheMotion();
    void roomRingsAndStops();
    void nestedClips();
    void rangeExportEqualsWhole();
    void editsWhilePlaying();
    void defaultRoom();
    void chosenEars();
    void absurdValues();
    void speed();

private:
    // Noise in both channels for a second, half a second into the timeline. The file is silent from
    // there on: a block that starts between two microseconds may read one frame past a clip's end.
    Clip clip(const char *id = "a", int rate = kRate) const;
    Clip placed(double x, double y, double z, double width = 0.0) const;

    QTemporaryDir m_dir;
    QHash<int, QString> m_pulse; // noise for a second, then silence
    QString m_noise;
    QVector<qint16> m_samples; // of the 48 kHz files' first second, one channel
};

void TestSpatialMix::initTestCase()
{
    QVERIFY(m_dir.isValid());
    reloadAudioEffectCatalog({QStringLiteral(DRIFT_TEST_AUDIO_EFFECTS_DIR)});
    QVERIFY(audioEffectDefForId(QStringLiteral("space.echo")));
    const auto write = [this](const QString &name, int rate, int loudFrames) {
        const QString path = m_dir.filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            qFatal("cannot write %s", qPrintable(path));
        QDataStream out(&file);
        out.setByteOrder(QDataStream::LittleEndian);
        const quint32 frames = quint32(rate * kFileSeconds);
        out.writeRawData("RIFF", 4);
        out << quint32(36 + frames * 4);
        out.writeRawData("WAVEfmt ", 8);
        out << quint32(16) << quint16(1) << quint16(2) << quint32(rate) << quint32(rate * 4) << quint16(4) << quint16(16);
        out.writeRawData("data", 4);
        out << quint32(frames * 4);
        QRandomGenerator random(7);
        const bool keep = m_samples.isEmpty();
        for (quint32 i = 0; i < frames; ++i) {
            const qint16 sample = int(i) < loudFrames ? qint16(random.bounded(-6000, 6000)) : qint16(0);
            out << sample << sample;
            if (keep)
                m_samples.append(sample);
        }
        return path;
    };
    m_pulse[48000] = write(QStringLiteral("pulse48.wav"), 48000, 48000);
    m_pulse[44100] = write(QStringLiteral("pulse44.wav"), 44100, 44100);
    m_noise = write(QStringLiteral("noise.wav"), 48000, 48000 * kFileSeconds);
}

Clip TestSpatialMix::clip(const char *id, int rate) const
{
    Clip out;
    out.id = QLatin1String(id);
    out.type = ClipType::Audio;
    out.path = m_pulse.value(rate);
    out.timelineStart = ms(500);
    out.timelineDuration = ms(1000);
    out.srcIn = 0;
    out.srcOut = ms(1000);
    return out;
}

Clip TestSpatialMix::placed(double x, double y, double z, double width) const
{
    Clip out = clip();
    out.spatial.enabled = true;
    out.spatial.x.setStaticValue(x);
    out.spatial.y.setStaticValue(y);
    out.spatial.z.setStaticValue(z);
    out.spatial.width.setStaticValue(width);
    return out;
}

void TestSpatialMix::offIsBitIdentical()
{
    Clip a = clip();
    a.volume.setStaticValue(0.5);
    const QVector<float> plain = render(projectOf(a), 0, ms(2000));
    // What went in, at half the level: nothing of the 3D path touches it.
    QCOMPARE(plain.size(), 96000 * 2);
    for (int i = 0; i < plain.size() / 2; ++i) {
        const bool inside = i >= 24000 && i < 72000;
        const float expected = inside ? float(m_samples[i - 24000]) / 32768.0f * 0.5f : 0.0f;
        QCOMPARE(plain[i * 2], expected);
        QCOMPARE(plain[i * 2 + 1], expected);
    }

    QVERIFY(render(projectOf(a, {}), 0, ms(2000)) == plain);

    // Settings of a switched-off clip and of the project mean nothing, and neither does the clip's
    // switch in a mixer that is told not to place anything.
    a.pan = -0.4;
    const QVector<float> panned = render(projectOf(a), 0, ms(2000));
    a.spatial = placed(3, 1, -2).spatial;
    a.spatial.orbit.enabled = true;
    QVERIFY(render(projectOf(a, inRoom(SpatialRoomPreset::Hall)), 0, ms(2000), 1024, kRate, false) == panned);
    a.spatial.enabled = false;
    QVERIFY(render(projectOf(a, inRoom(SpatialRoomPreset::Hall)), 0, ms(2000)) == panned);
    QCOMPARE(AudioMixer::tailEndUs(projectOf(a, inRoom(SpatialRoomPreset::Hall)), ms(1500), kRate), ms(1500));
}

void TestSpatialMix::clipAtTheRight()
{
    const QVector<float> right = render(projectOf(placed(1, 0, 0)), 0, ms(2000));
    const double level = db(rms(right, ms(600), ms(1400), 1) / rms(right, ms(600), ms(1400), 0));
    QVERIFY2(level > 6.0, qPrintable(QString::number(level)));
    const int lag = leftLag(right, 40000, 8000);
    QVERIFY2(lag > 20 && lag < 45, qPrintable(QString::number(lag))); // 0.4 to 0.9 ms

    // The head is symmetric.
    const QVector<float> left = render(projectOf(placed(-1, 0, 0)), 0, ms(2000));
    for (int i = 0; i < left.size() / 2; ++i) {
        QCOMPARE(left[i * 2], right[i * 2 + 1]);
        QCOMPARE(left[i * 2 + 1], right[i * 2]);
    }

    // Straight ahead at a metre the level stays, twice as far it halves.
    const double dry = rms(render(projectOf(clip()), 0, ms(2000)), ms(600), ms(1400));
    const double near = rms(render(projectOf(placed(0, 0, 1)), 0, ms(2000)), ms(600), ms(1400));
    const double far = rms(render(projectOf(placed(0, 0, 2)), 0, ms(2000)), ms(600), ms(1400));
    QVERIFY2(std::abs(db(near / dry)) < 2.0, qPrintable(QString::number(db(near / dry))));
    QVERIFY2(std::abs(db(near / far) - 6.0) < 0.5, qPrintable(QString::number(db(near / far))));
}

void TestSpatialMix::panIsReplaced()
{
    Clip a = placed(0.5, 0, 1);
    const QVector<float> expected = render(projectOf(a), 0, ms(2000));
    a.pan = -1.0;
    Track track = audioTrack({a});
    track.pan = 1.0;
    QVERIFY(render(projectOf({track}), 0, ms(2000)) == expected);
}

void TestSpatialMix::gainsStillApply()
{
    Clip a = placed(1, 0, 1);
    const double full = rms(render(projectOf(a), 0, ms(2000)), ms(600), ms(1400));
    a.volume.setStaticValue(0.5);
    Track track = audioTrack({a});
    track.volume = 0.5;
    const QVector<float> quiet = render(projectOf({track}), 0, ms(2000));
    QVERIFY(std::abs(rms(quiet, ms(600), ms(1400)) / full - 0.25) < 1e-4);

    // A fade to nothing leaves nothing behind.
    a = placed(1, 0, 1);
    a.fadeOutUs = ms(300);
    const QVector<float> faded = render(projectOf(a), 0, ms(2000));
    QVERIFY(rms(faded, ms(1480), ms(1500)) < full * 0.05);
    QVERIFY(rms(faded, ms(1505), ms(2000)) < full * 1e-3);
}

void TestSpatialMix::muteSoloAndMeters()
{
    Track track = audioTrack({placed(1, 0, 0)});
    const SpatialAudioSettings hall = inRoom(SpatialRoomPreset::Hall);
    track.muted = true;
    QCOMPARE(rms(render(projectOf({track}, hall), 0, ms(3000)), 0, ms(3000)), 0.0);
    track.muted = false;
    Track solo = audioTrack({});
    solo.solo = true;
    QCOMPARE(rms(render(projectOf({track, solo}, hall), 0, ms(3000)), 0, ms(3000)), 0.0);

    const Project project = projectOf({track});
    ClipReaderPool::instance().resetAudioStreams();
    AudioMixer mixer;
    mixer.setProject(&project);
    renderWith(mixer, ms(600), 9600, 960);
    const auto levels = mixer.trackLevels(0);
    QVERIFY(levels.first > 0.0f);
    QVERIFY(levels.second > levels.first * 1.5f);

    // Unmuted in the middle, it is where it would have been.
    Project live = projectOf({track});
    const QVector<float> expected = render(live, 0, ms(1400), 960);
    ClipReaderPool::instance().resetAudioStreams();
    AudioMixer switched;
    switched.setMasterClipEnabled(false);
    switched.setProject(&live);
    live.tracks()[0].muted = true;
    renderWith(switched, 0, 48000, 960);
    live.tracks()[0].muted = false;
    const QVector<float> after = renderWith(switched, ms(1000), 9600, 960);
    QVERIFY(worstDifference(after, expected.mid(48000 * 2, 9600 * 2)) < 1e-6);
}

void TestSpatialMix::speakers()
{
    const SpatialAudioSettings settings{SpatialOutput::Speakers, SpatialRoomPreset::None};
    const QVector<float> right = render(projectOf(placed(1, 0, 0), settings), 0, ms(2000));
    QVERIFY(rms(right, ms(600), ms(1400), 0) < rms(right, ms(600), ms(1400), 1) * 1e-3);
    const QVector<float> middle = render(projectOf(placed(0, 0, 1), settings), 0, ms(2000));
    QVERIFY(std::abs(db(rms(middle, ms(600), ms(1400), 0) / rms(middle, ms(600), ms(1400), 1))) < 0.01);
    QVERIFY(middle != render(projectOf(placed(0, 0, 1)), 0, ms(2000)));
}

void TestSpatialMix::blockSizeDoesNotMatter_data()
{
    QTest::addColumn<int>("rate");
    QTest::addColumn<int>("room");
    QTest::newRow("48000") << 48000 << int(SpatialRoomPreset::None);
    QTest::newRow("48000 hall") << 48000 << int(SpatialRoomPreset::Hall);
    QTest::newRow("44100") << 44100 << int(SpatialRoomPreset::None);
    QTest::newRow("44100 studio") << 44100 << int(SpatialRoomPreset::Studio);
}

void TestSpatialMix::blockSizeDoesNotMatter()
{
    QFETCH(int, rate);
    QFETCH(int, room);
    Clip a = clip("a", rate);
    a.spatial = placed(1, 0.5, 1, 40).spatial;
    a.spatial.x.setKeyframe(0, -2.0);
    a.spatial.x.setKeyframe(ms(900), 2.0);
    a.spatial.roomSend.setKeyframe(0, 0.0);
    a.spatial.roomSend.setKeyframe(ms(1000), 2.0);
    a.spatial.orbit = {.enabled = true, .secondsPerTurn = 0.7};
    const Project project = projectOf(a, inRoom(SpatialRoomPreset(room)), rate);
    const QVector<float> reference = render(project, 0, ms(2500), 1024, rate);
    QVERIFY(rms(reference, ms(600), ms(1400), -1, rate) > 0.01);
    for (const int block : {441, 777, 1001, 4099}) {
        const double worst = worstDifference(reference, render(project, 0, ms(2500), block, rate));
        QVERIFY2(worst < 1e-6, qPrintable(QStringLiteral("blocks of %1: %2").arg(block).arg(worst)));
    }

    // A start off the sample grid must not lose or repeat a sample at a block edge either, which
    // would restart the source: the same stretch in one block and in many.
    const TimeUs odd = ms(700) + (rate == 48000 ? 10 : 11);
    const QVector<float> whole = render(project, odd, ms(500), framesOf(ms(500), rate), rate);
    const QVector<float> cut = render(project, odd, ms(500), 333, rate);
    QVERIFY2(worstDifference(whole, cut) < 1e-6, qPrintable(QString::number(worstDifference(whole, cut))));
}

void TestSpatialMix::seekEqualsPlayback()
{
    Clip a = placed(1, 0, 1, 30);
    a.spatial.orbit = {.enabled = true, .secondsPerTurn = 1.0};
    {
        const Project project = projectOf(a);
        const QVector<float> played = render(project, 0, ms(2000));
        // Just inside the clip, in the middle, across its end and into its last echo.
        for (const int at : {503, 540, 1000, 1490, 1501, 1700}) {
            const double worst = worstDifference(render(project, ms(at), ms(250)), played.mid(framesOf(ms(at)) * 2, framesOf(ms(250)) * 2));
            QVERIFY2(worst < 1e-6, qPrintable(QStringLiteral("%1 ms: %2").arg(at).arg(worst)));
        }
    }

    // With an effect in front it is as close as the effect's own preroll gets it without 3D sound.
    Effect echo;
    echo.catalogId = QStringLiteral("space.echo");
    a.audioEffects = {echo};
    const auto errorOf = [&](bool spatial) {
        a.spatial.enabled = spatial;
        const Project project = projectOf(a);
        const QVector<float> sought = render(project, ms(1200), ms(600));
        QVector<float> played = render(project, 0, ms(3000)).mid(framesOf(ms(1200)) * 2, sought.size());
        const double level = rms(played, 0, ms(600));
        for (int i = 0; i < played.size(); ++i)
            played[i] -= sought[i];
        return rms(played, 0, ms(600)) / level;
    };
    const double plain = errorOf(false);
    const double placed = errorOf(true);
    QVERIFY2(placed < plain * 1.25 + 1e-3, qPrintable(QStringLiteral("%1, without 3D sound %2").arg(placed).arg(plain)));
}

void TestSpatialMix::clipEndRingsOut()
{
    // Cut where the file goes silent, or running on into the silence: no difference.
    for (const SpatialRoomPreset room : {SpatialRoomPreset::None, SpatialRoomPreset::LivingRoom}) {
        Clip cut = placed(2, 0, -1, 30);
        Clip on = cut;
        on.srcOut = on.timelineDuration = ms(3000);
        const QVector<float> expected = render(projectOf(on, inRoom(room)), 0, ms(3500));
        for (const int block : {256, 1024, 5000}) {
            const double worst = worstDifference(render(projectOf(cut, inRoom(room)), 0, ms(3500), block), expected);
            QVERIFY2(worst < 1e-6, qPrintable(QStringLiteral("blocks of %1: %2").arg(block).arg(worst)));
        }
        QVERIFY(rms(expected, ms(1500), ms(1502)) > 1e-4);
    }
}

void TestSpatialMix::effectTailIsPlaced()
{
    Clip a = placed(1, 0, 0);
    Effect echo;
    echo.catalogId = QStringLiteral("space.echo");
    a.audioEffects = {echo};
    const QVector<float> audio = render(projectOf(a), 0, ms(3000));
    const double right = rms(audio, ms(1650), ms(2000), 1);
    QVERIFY2(right > 1e-4, qPrintable(QString::number(right)));
    QVERIFY(right > rms(audio, ms(1650), ms(2000), 0) * 2.0);
}

void TestSpatialMix::keyframedAndOrbitMovement()
{
    // From the left to the right.
    Clip a = placed(0, 0, 0.2);
    a.spatial.x.setKeyframe(0, -1.0);
    a.spatial.x.setKeyframe(ms(1000), 1.0);
    const QVector<float> moved = render(projectOf(a), 0, ms(2000));
    QVERIFY(rms(moved, ms(510), ms(600), 0) > rms(moved, ms(510), ms(600), 1) * 1.5);
    QVERIFY(rms(moved, ms(1400), ms(1490), 1) > rms(moved, ms(1400), ms(1490), 0) * 1.5);

    // A turn a second, clockwise: the right ear first, the left one half a turn later.
    a = placed(0, 0, 1);
    a.spatial.orbit = {.enabled = true, .secondsPerTurn = 1.0};
    const auto lateral = [&](int at) {
        const QVector<float> audio = render(projectOf(a), 0, ms(2000));
        return db(rms(audio, ms(at - 40), ms(at + 40), 1) / rms(audio, ms(at - 40), ms(at + 40), 0));
    };
    QVERIFY(lateral(750) > 6.0);
    QVERIFY(lateral(1250) < -6.0);
    a.spatial.orbit.clockwise = false;
    QVERIFY(lateral(750) < -6.0);
}

void TestSpatialMix::placementHelper()
{
    Clip a = clip();
    SpatialPlacement p = clipSpatialPlacementAt(a, ms(900));
    QCOMPARE(p.position, (Vec3{0.0f, 0.0f, 1.0f}));
    QCOMPARE(p.widthDegrees, 30.0f);
    QCOMPARE(p.roomSend, 1.0f);

    const auto close = [](const Vec3 &a, const Vec3 &b) {
        return std::abs(a.x - b.x) < 1e-5f && std::abs(a.y - b.y) < 1e-5f && std::abs(a.z - b.z) < 1e-5f;
    };
    a.spatial.y.setKeyframe(0, 0.0);
    a.spatial.y.setKeyframe(ms(1000), 2.0);
    a.spatial.z.setStaticValue(3.0);
    a.spatial.orbit = {.enabled = true, .secondsPerTurn = 2.0};
    QVERIFY(close(clipSpatialPlacementAt(a, ms(500)).position, {0, 0, 3}));
    QVERIFY(close(clipSpatialPlacementAt(a, ms(1000)).position, {3, 1, 0}));
    QVERIFY(close(clipSpatialPlacementAt(a, ms(1500)).position, {0, 2, -3}));
    // On past the end and before the start.
    QVERIFY(close(clipSpatialPlacementAt(a, ms(2000)).position, {-3, 2, 0}));
    QVERIFY(close(clipSpatialPlacementAt(a, 0).position, {-3, 0, 0}));
    a.spatial.orbit.clockwise = false;
    QVERIFY(close(clipSpatialPlacementAt(a, ms(1000)).position, {-3, 1, 0}));
    a.spatial.orbit.phaseDegrees = 90.0;
    QVERIFY(close(clipSpatialPlacementAt(a, ms(500)).position, {-3, 0, 0}));

    // Direction and distance there and back.
    const SphericalPosition s = toSpherical({-1.0f, 1.0f, 0.0f});
    QVERIFY(std::abs(s.azimuthDegrees + 90.0f) < 1e-4f && std::abs(s.elevationDegrees - 45.0f) < 1e-4f);
    QVERIFY(close(toCartesian(s), {-1, 1, 0}));

    QCOMPARE(spatialRoomPresetFromString(QStringLiteral("livingRoom")), SpatialRoomPreset::LivingRoom);
    QCOMPARE(spatialRoomPresetToString(SpatialRoomPreset::Cathedral), QStringLiteral("cathedral"));
    QCOMPARE(spatialOutputToString(SpatialOutput::Binaural), QStringLiteral("headphones"));
    QCOMPARE(findSpatialParam(QStringLiteral("width"))->maximum, 180.0);
    QVERIFY(!findSpatialParam(QStringLiteral("pan")));
}

void TestSpatialMix::splitKeepsTheMotion()
{
    Clip whole = placed(0, 0, 1, 20);
    whole.spatial.x.setKeyframe(0, -2.0);
    whole.spatial.x.setKeyframe(ms(1000), 2.0);
    whole.spatial.orbit = {.enabled = true, .secondsPerTurn = 0.6, .clockwise = false, .phaseDegrees = 300.0};
    Clip head = whole;
    Clip tail;
    QVERIFY(splitClipAtOffset(head, tail, ms(400)));
    tail.id = QStringLiteral("b");
    for (int t = 900; t <= 1500; t += 25) {
        const SpatialPlacement a = clipSpatialPlacementAt(whole, ms(t));
        const SpatialPlacement b = clipSpatialPlacementAt(tail, ms(t));
        QVERIFY(length({a.position.x - b.position.x, a.position.y - b.position.y, a.position.z - b.position.z}) < 1e-5f);
    }
    const QVector<float> expected = render(projectOf(whole), 0, ms(2000));
    const QVector<float> split = render(projectOf(QList<Track>{audioTrack({head, tail})}), 0, ms(2000));
    // At the cut both halves sound for a moment, the head ringing out and the tail starting.
    QVERIFY2(worstDifference(expected, split) < 2e-4, qPrintable(QString::number(worstDifference(expected, split))));

    // The same when keys are moved along with a clip's start.
    Clip shifted = whole;
    shifted.timelineStart += ms(300);
    shiftClipKeyframes(shifted, -ms(300));
    const Vec3 a = clipSpatialPlacementAt(whole, ms(1500)).position;
    const Vec3 b = clipSpatialPlacementAt(shifted, ms(1500)).position;
    QVERIFY(length({a.x - b.x, a.y - b.y, a.z - b.z}) < 1e-5f);
    QCOMPARE(clipKeyTimes(whole), (QList<TimeUs>{0, ms(1000)}));
}

void TestSpatialMix::roomRingsAndStops()
{
    const Project hall = projectOf(placed(1, 0, 2), inRoom(SpatialRoomPreset::Hall));
    const QVector<float> audio = render(hall, 0, ms(8000));
    const double early = rms(audio, ms(1700), ms(1900));
    const double later = rms(audio, ms(2700), ms(2900));
    QVERIFY2(early > 1e-3 && later > 0.0 && later < early * 0.3, qPrintable(QStringLiteral("%1 then %2").arg(early).arg(later)));
    QCOMPARE(rms(audio, ms(6500), ms(8000)), 0.0);
    // The export asks how long that is.
    const TimeUs end = AudioMixer::tailEndUs(hall, ms(1500), kRate);
    QVERIFY2(end > ms(2500) && end < ms(5000), qPrintable(QString::number(end)));

    // Room send: none of it, and twice of it.
    Clip a = placed(1, 0, 2);
    a.spatial.roomSend.setStaticValue(0.0);
    QVERIFY(render(projectOf(a, inRoom(SpatialRoomPreset::Hall)), 0, ms(3000)) == render(projectOf(a), 0, ms(3000)));
    a.spatial.roomSend.setStaticValue(2.0);
    const double doubled = rms(render(projectOf(a, inRoom(SpatialRoomPreset::Hall)), 0, ms(3000)), ms(1700), ms(1900));
    QVERIFY(std::abs(doubled / early - 2.0) < 0.01);

    // Switched off while it rings, it dies away and then costs nothing.
    Project live = hall;
    ClipReaderPool::instance().resetAudioStreams();
    AudioMixer mixer;
    mixer.setMasterClipEnabled(false);
    mixer.setProject(&live);
    renderWith(mixer, 0, 76800, 1024);
    live.setSpatialAudio(kNoRoom);
    const QVector<float> after = renderWith(mixer, usOf(76800), 96000, 1024);
    QVERIFY(rms(after, 0, ms(50)) > 1e-4);
    QCOMPARE(rms(after, ms(1500), ms(2000)), 0.0);
}

void TestSpatialMix::nestedClips()
{
    const auto composite = [this](const Clip &inner, const ClipSpatial &outer, SpatialRoomPreset room) {
        Project project;
        Clip nested = inner;
        nested.timelineStart = 0;
        const QString sequence = project.addSequence({audioTrack({nested})});
        project.setSampleRate(kRate);
        project.setSpatialAudio(inRoom(room));
        Clip holder = clip("holder");
        holder.type = ClipType::Composite;
        holder.path.clear();
        holder.sequenceId = sequence;
        holder.srcIn = 0;
        holder.srcOut = ms(1000);
        holder.spatial = outer;
        Track track = audioTrack({holder});
        track.type = TrackType::Video;
        project.tracks().clear();
        project.tracks().append(track);
        project.ensureTrackIds();
        return project;
    };
    const Clip atLeft = placed(-1, 0, 0);
    const ClipSpatial atRight = placed(1, 0, 0).spatial;
    const QVector<float> direct = render(projectOf(placed(1, 0, 0), inRoom(SpatialRoomPreset::Hall)), 0, ms(3000));

    // The outer clip is placed: what is inside is dry, so it sounds like the bare clip out there, in
    // one room and not two.
    const QVector<float> outer = render(composite(atLeft, atRight, SpatialRoomPreset::Hall), 0, ms(3000));
    QVERIFY2(worstDifference(outer, direct) < 1e-5, qPrintable(QString::number(worstDifference(outer, direct))));

    // It is not: the inner clip is placed where it says.
    const QVector<float> inner = render(composite(atLeft, {}, SpatialRoomPreset::Hall), 0, ms(3000));
    const QVector<float> left = render(projectOf(atLeft, inRoom(SpatialRoomPreset::Hall)), 0, ms(3000));
    QVERIFY2(worstDifference(inner.mid(0, 71000 * 2), left.mid(0, 71000 * 2)) < 1e-5,
             qPrintable(QString::number(worstDifference(inner.mid(0, 71000 * 2), left.mid(0, 71000 * 2)))));
}

void TestSpatialMix::rangeExportEqualsWhole()
{
    Clip a = placed(0, 0, 2, 30);
    a.path = m_noise;
    a.timelineStart = 0;
    a.timelineDuration = ms(5000);
    a.srcIn = 0;
    a.srcOut = ms(5000);
    a.spatial.orbit = {.enabled = true, .secondsPerTurn = 3.0};
    int files = 0;
    const auto exported = [&](const Project &project, TimeUs from, TimeUs to) {
        ExportSettings settings;
        settings.audioOnly = true;
        settings.audioCodecId = QStringLiteral("flac");
        settings.startUs = from;
        settings.endUs = to;
        const QString path = m_dir.filePath(QStringLiteral("out%1.flac").arg(files++));
        const auto done = Exporter::run(project, settings, path, [](double) { return true; });
        if (!done)
            qFatal("%s", qPrintable(done.error()));
        Clip all;
        all.id = path;
        all.type = ClipType::Audio;
        all.path = path;
        all.timelineDuration = all.srcOut = ms(12000);
        return render(projectOf(all), 0, ms(12000));
    };
    {
        const Project project = projectOf(a);
        const QVector<float> whole = exported(project, 0, 0);
        const QVector<float> range = exported(project, ms(3000), ms(4000));
        const double worst = worstDifference(range.mid(0, 48000 * 2), whole.mid(144000 * 2, 48000 * 2));
        QVERIFY2(worst < 1e-4, qPrintable(QString::number(worst))); // the file's own rounding
        QVERIFY(rms(range, 0, ms(1000)) > 0.01);
    }
    // A room's tail is the same in level: its slow movement starts with the render. The noise stops
    // where the range starts, so what is left is the room alone.
    a.timelineDuration = a.srcOut = ms(3000);
    Clip silence = clip("silence");
    silence.timelineStart = ms(5000);
    silence.srcIn = ms(2000);
    silence.srcOut = ms(3000);
    const Project project = projectOf(QList<Track>{audioTrack({a}), audioTrack({silence})}, inRoom(SpatialRoomPreset::Cathedral));
    const QVector<float> whole = exported(project, 0, 0);
    const QVector<float> range = exported(project, ms(3100), ms(5000));
    for (int at = 100; at < 1800; at += 300) {
        const double ratio = db(rms(range, ms(at), ms(at + 300)) / rms(whole, ms(3100 + at), ms(3400 + at)));
        QVERIFY2(std::abs(ratio) < 1.0, qPrintable(QStringLiteral("%1 ms: %2 dB").arg(at).arg(ratio)));
    }
    // And a whole project's file goes on past its last clip until the room is quiet.
    const QVector<float> rings = exported(projectOf(a, inRoom(SpatialRoomPreset::Cathedral)), 0, 0);
    QVERIFY2(rms(rings, ms(3500), ms(3700)) > 1e-4, qPrintable(QString::number(rms(rings, ms(3500), ms(3700)))));
}

void TestSpatialMix::editsWhilePlaying()
{
    Clip a = placed(-1, 0, 0);
    ClipReaderPool::instance().resetAudioStreams();
    AudioMixer mixer;
    mixer.setMasterClipEnabled(false);
    mixer.setSnapshot(std::make_shared<Project>(projectOf(a)), 1);
    renderWith(mixer, 0, 48000, 1024);
    // Moved in one edit: it glides over within a grid step, without a gap.
    a.spatial = placed(1, 0, 0).spatial;
    const Project moved = projectOf(a);
    mixer.setSnapshot(std::make_shared<Project>(moved), 2);
    const TimeUs at = usOf(1024 * 47);
    const QVector<float> after = renderWith(mixer, at, 9600, 960);
    QVERIFY(worstDifference(after, render(moved, at, ms(200), 960), 8000) < 1e-6);

    // Switched on in the middle of the clip: as if it had been on all along.
    a.spatial.enabled = false;
    mixer.setSnapshot(std::make_shared<Project>(projectOf(a)), 3);
    renderWith(mixer, at + ms(200), 9600, 960);
    mixer.setSnapshot(std::make_shared<Project>(moved), 4);
    const QVector<float> on = renderWith(mixer, at + ms(400), 2400, 960);
    QVERIFY(rms(on, 0, ms(2), 1) > 0.02);
}

void TestSpatialMix::defaultRoom()
{
    // A new project's 3D sound has a room around it, and distance changes how much of it one hears.
    QCOMPARE(SpatialAudioSettings{}, (SpatialAudioSettings{SpatialOutput::Binaural, SpatialRoomPreset::LivingRoom,
                                                           QStringLiteral("standard")}));
    const auto roomOf = [&](double distance) {
        const Clip a = placed(0, 0, distance);
        const QVector<float> dry = render(projectOf(a), 0, ms(3000));
        QVector<float> room = render(projectOf(a, {}), 0, ms(3000));
        for (int i = 0; i < room.size(); ++i)
            room[i] -= dry[i];
        return db(rms(room, 0, ms(3000)) / rms(dry, 0, ms(3000)));
    };
    const double near = roomOf(1.0);
    const double normal = roomOf(1.8);
    const double far = roomOf(4.0);
    qInfo("white noise, room to direct: %.1f dB at 1 m, %.1f at 1.8 m, %.1f at 4 m", near, normal, far);
    QVERIFY(normal - near > 2.0 && far - normal > 2.0);
}

void TestSpatialMix::chosenEars()
{
    const Clip a = placed(1, 0.3, 1, 30);
    const auto with = [&](const char *ears, SpatialRoomPreset room = SpatialRoomPreset::None) {
        return projectOf(a, {SpatialOutput::Binaural, room, QString::fromLatin1(ears)});
    };
    const QVector<float> standard = render(with("standard"), 0, ms(2000));
    const QVector<float> three = render(with("ears3"), 0, ms(2000));
    QVERIFY(worstDifference(standard, three) > 0.01);
    QVERIFY(std::abs(db(rms(three, ms(600), ms(1400)) / rms(standard, ms(600), ms(1400)))) < 3.0);

    // Ears from another computer: the standard ones play, and the project keeps its choice.
    Project missing = with("custom-0123456789abcdef");
    QVERIFY(render(missing, 0, ms(2000)) == standard);
    const auto parsed = Project::fromJson(missing.toJson());
    QVERIFY(parsed.has_value());
    QCOMPARE(parsed->spatialAudio().ears, QStringLiteral("custom-0123456789abcdef"));

    // Speakers have no ears.
    Project speakers = with("ears3");
    speakers.setSpatialAudio({SpatialOutput::Speakers, SpatialRoomPreset::LivingRoom, QStringLiteral("ears3")});
    const QVector<float> three3 = render(speakers, 0, ms(2000));
    speakers.setSpatialAudio({SpatialOutput::Speakers, SpatialRoomPreset::LivingRoom, QStringLiteral("ears4")});
    QVERIFY(render(speakers, 0, ms(2000)) == three3);

    // Changed while it plays, it is the new ones after a grid step, and never silent or loud between.
    for (const SpatialRoomPreset room : {SpatialRoomPreset::None, SpatialRoomPreset::LivingRoom}) {
        ClipReaderPool::instance().resetAudioStreams();
        AudioMixer mixer;
        mixer.setMasterClipEnabled(false);
        mixer.setSnapshot(std::make_shared<Project>(with("standard", room)), 1);
        const int before = 1024 * 40;
        renderWith(mixer, 0, before, 1024);
        mixer.setSnapshot(std::make_shared<Project>(with("ears3", room)), 2);
        const QVector<float> after = renderWith(mixer, usOf(before), 1024 * 20, 1024);
        const QVector<float> whole = render(with("ears3", room), 0, ms(2000));
        const QVector<float> expected = whole.mid(before * 2, after.size());
        const double level = rms(expected, 0, ms(20));
        QVERIFY(std::abs(db(rms(after, 0, ms(20)) / level)) < 2.0);
        // The room fades over in 1024 frames, and its bus remembers a few milliseconds more.
        const double worst = worstDifference(after, expected, 1024 * 3 * 2);
        QVERIFY2(worst < 1e-6, qPrintable(QStringLiteral("%1: %2").arg(spatialRoomPresetToString(room)).arg(worst)));
    }
}

void TestSpatialMix::absurdValues()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    for (const double value : {nan, inf, -inf, 1e300, -1e300, 0.0}) {
        Clip a = placed(value, value, value, value);
        a.spatial.roomSend.setStaticValue(value);
        a.spatial.orbit = {.enabled = true, .secondsPerTurn = value, .phaseDegrees = value};
        Clip head = a;
        Clip tail;
        QVERIFY(splitClipAtOffset(head, tail, ms(500)));
        tail.id = QStringLiteral("b");
        const Project project = projectOf(QList<Track>{audioTrack({head, tail})}, inRoom(SpatialRoomPreset::Hall));
        const QVector<float> audio = render(project, 0, ms(2000));
        for (const float sample : audio)
            QVERIFY(std::isfinite(sample) && std::fabs(sample) < 10.0f);
    }
}

void TestSpatialMix::speed()
{
    const auto measure = [this](bool spatial, SpatialRoomPreset room) {
        QList<Track> tracks;
        for (int i = 0; i < 8; ++i) {
            Clip a = placed(1 + i * 0.3, 0.2 * i, 1, 30);
            a.id = QString::number(i);
            a.path = m_noise;
            a.timelineStart = 0;
            a.timelineDuration = a.srcOut = ms(10000);
            a.volume.setStaticValue(0.2);
            a.spatial.enabled = spatial;
            a.spatial.orbit = {.enabled = true, .secondsPerTurn = 2.0 + i};
            tracks.append(audioTrack({a}));
        }
        const Project project = projectOf(tracks, inRoom(room));
        ClipReaderPool::instance().resetAudioStreams();
        AudioMixer mixer;
        mixer.setProject(&project);
        QVector<float> block(1024 * 2);
        QElapsedTimer timer;
        timer.start();
        mixer.mix(ms(1000), 1024, kRate, block.data());
        const double first = double(timer.nsecsElapsed()) / 1e6;
        timer.restart();
        constexpr int kBlocks = 300;
        double worst = 0.0;
        for (int i = 1; i <= kBlocks; ++i) {
            QElapsedTimer one;
            one.start();
            mixer.mix(ms(1000) + usOf(i * 1024), 1024, kRate, block.data());
            worst = qMax(worst, double(one.nsecsElapsed()) / 1e6);
        }
        const double share = double(timer.nsecsElapsed()) / 1e9 / (kBlocks * 1024.0 / kRate);
        qInfo().noquote() << (spatial ? "placed" : "panned") << spatialRoomPresetToString(room)
                          << QStringLiteral("%1 % of real time, first block after a seek %2 ms, worst %3 ms of %4")
                                 .arg(share * 100.0, 0, 'f', 1).arg(first, 0, 'f', 2).arg(worst, 0, 'f', 2).arg(1024e3 / kRate, 0, 'f', 1);
        return share;
    };
    measure(false, SpatialRoomPreset::None);
    measure(true, SpatialRoomPreset::None);
    measure(true, SpatialRoomPreset::LivingRoom);
    QVERIFY(measure(true, SpatialRoomPreset::Hall) < 1.0);
}

QTEST_GUILESS_MAIN(TestSpatialMix)
#include "tst_spatialmix.moc"
