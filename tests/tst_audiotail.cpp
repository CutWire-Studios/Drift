#include "core/edit/TimelineOps.h"
#include "core/project/Project.h"
#include "core/project/Transition.h"
#include "engine/audio/AudioMixer.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/encode/export/Exporter.h"
#include "engine/packages/audio/AudioEffectCatalog.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

using namespace drift;

namespace {

constexpr int kRate = 48000;

TimeUs ms(int value) { return TimeUs{value} * 1000; }
int framesOf(TimeUs us) { return int(us * kRate / kUsPerSecond); }
TimeUs usOf(qint64 frames) { return frames * kUsPerSecond / kRate; }

Effect effect(const char *id, const QMap<QString, QVariant> &parameters = {})
{
    Effect out;
    out.catalogId = QLatin1String(id);
    out.parameters = parameters;
    return out;
}

// Effects of the test's own, so that retuning the shipped ones does not move these numbers.
constexpr char kReverbPackage[] = R"({
    "id": "test.reverb", "displayName": "Reverb", "category": "space", "backend": "juce",
    "processor": "graph", "prerollMs": 4000,
    "parameters": [
        {"identifier": "size", "displayName": "Size", "type": "float", "minValue": 0, "maxValue": 1, "defaultValue": 0.5},
        {"identifier": "damping", "displayName": "Damping", "type": "float", "minValue": 0, "maxValue": 1, "defaultValue": 0.5},
        {"identifier": "mix", "displayName": "Mix", "type": "float", "minValue": 0, "maxValue": 1, "defaultValue": 0.3}
    ],
    "graph": {"version": 1, "chain": [{"id": "reverb", "type": "reverb", "knobs": {
        "size": {"param": "size"}, "damping": {"param": "damping"}, "mix": {"param": "mix"}}}]}
})";
constexpr char kEchoPackage[] = R"({
    "id": "test.echo", "displayName": "Echo", "category": "space", "backend": "juce",
    "processor": "echo", "prerollMs": 800,
    "parameters": [
        {"identifier": "delay", "displayName": "Delay", "type": "float", "minValue": 10, "maxValue": 900, "defaultValue": 60},
        {"identifier": "decay", "displayName": "Decay", "type": "float", "minValue": 0.1, "maxValue": 0.9, "defaultValue": 0.4}
    ]
})";

Effect reverb() { return effect("test.reverb"); }
Effect echo(int delayMs = 400)
{
    return effect("test.echo", {{QStringLiteral("delay"), delayMs}, {QStringLiteral("decay"), 0.5}});
}

Track audioTrack(const QList<Clip> &clips)
{
    Track track;
    track.type = TrackType::Audio;
    track.clips = clips;
    return track;
}

Project projectOf(const QList<Track> &tracks)
{
    Project project;
    project.setSampleRate(kRate);
    project.tracks().clear();
    for (const Track &track : tracks)
        project.tracks().append(track);
    project.ensureTrackIds();
    return project;
}

QVector<float> renderWith(AudioMixer &mixer, TimeUs startUs, int frames, int blockFrames)
{
    QVector<float> out(frames * 2);
    for (int done = 0; done < frames; done += blockFrames)
        mixer.mix(startUs + usOf(done), qMin(blockFrames, frames - done), kRate, out.data() + done * 2);
    return out;
}

QVector<float> render(const Project &project, TimeUs startUs, TimeUs lengthUs, int blockFrames = 1024)
{
    ClipReaderPool::instance().resetAudioStreams();
    AudioMixer mixer;
    mixer.setMasterClipEnabled(false);
    mixer.setProject(&project);
    return renderWith(mixer, startUs, framesOf(lengthUs), blockFrames);
}

// RMS of a stretch of a render that began at zero.
double rms(const QVector<float> &audio, TimeUs fromUs, TimeUs toUs)
{
    const int from = framesOf(fromUs) * 2;
    const int to = qMin(int(audio.size()), framesOf(toUs) * 2);
    double sum = 0.0;
    for (int i = from; i < to; ++i)
        sum += double(audio[i]) * audio[i];
    return std::sqrt(sum / qMax(1, to - from));
}

double rmsDifference(const QVector<float> &a, const QVector<float> &b, TimeUs fromUs, TimeUs toUs)
{
    QVector<float> difference(a.size());
    for (int i = 0; i < a.size(); ++i)
        difference[i] = a[i] - b[i];
    return rms(difference, fromUs, toUs);
}

double worstDifference(const QVector<float> &a, const QVector<float> &b)
{
    double worst = 0.0;
    for (int i = 0; i < a.size(); ++i)
        worst = qMax(worst, double(std::fabs(a[i] - b[i])));
    return worst;
}

} // namespace

class TestAudioTail : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void tailRingsAndDecays();
    void ringOffStopsAtTheEnd();
    void effectsWithoutMemoryAreUntouched();
    void fadeOutLeavesNoTail();
    void declickRampKeepsTheTail();
    void transitionDecidesTheTail();
    void splitSoundsLikeTheUnsplitClip();
    void blockSizeDoesNotMatter();
    void seekIntoTheTail();
    void windowEndsSmoothly();
    void bypassSkipsOnlyTheClipsOwnEffects();
    void laneAdjustmentsRing();
    void retimedReversedLoopedAndCompositeClips();
    void silentClipsHaveNoTail();
    void overlappingTailsAdd();
    void editsDuringTheTail();
    void exportWaitsForTheTail();

private:
    // Noise from `srcInUs`, one second long, from half a second on the timeline.
    Clip clip(const char *id = "a") const;

    QTemporaryDir m_dir;
    QString m_path;
};

void TestAudioTail::initTestCase()
{
    QVERIFY(m_dir.isValid());
    for (const auto &[name, manifest] : {std::pair{"reverb", kReverbPackage}, std::pair{"echo", kEchoPackage}}) {
        const QString package = m_dir.filePath(QStringLiteral("effects/") + QLatin1String(name));
        QVERIFY(QDir().mkpath(package));
        QFile file(package + QStringLiteral("/audio-effect.json"));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(manifest) > 0);
    }
    reloadAudioEffectCatalog({m_dir.filePath(QStringLiteral("effects")), QStringLiteral(DRIFT_TEST_AUDIO_EFFECTS_DIR)});
    for (const char *id : {"test.reverb", "test.echo", "space.reverb", "space.echo"})
        QVERIFY2(audioEffectDefForId(QLatin1String(id)), id);

    m_path = m_dir.filePath(QStringLiteral("noise.wav"));
    QFile file(m_path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    constexpr quint32 kFrames = kRate * 4;
    out.writeRawData("RIFF", 4);
    out << quint32(36 + kFrames * 4);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(2) << quint32(kRate) << quint32(kRate * 4) << quint16(4) << quint16(16);
    out.writeRawData("data", 4);
    out << quint32(kFrames * 4);
    QRandomGenerator random(7);
    for (quint32 i = 0; i < kFrames; ++i) {
        const qint16 sample = qint16(random.bounded(-6000, 6000));
        out << sample << sample;
    }
}

Clip TestAudioTail::clip(const char *id) const
{
    Clip out;
    out.id = QLatin1String(id);
    out.type = ClipType::Audio;
    out.path = m_path;
    out.timelineStart = ms(500);
    out.timelineDuration = ms(1000);
    out.srcIn = ms(1000);
    out.srcOut = ms(2000);
    return out;
}

void TestAudioTail::tailRingsAndDecays()
{
    Clip a = clip();
    a.audioEffects = {reverb()};
    const QVector<float> audio = render(projectOf({audioTrack({a})}), 0, ms(12000));
    const double early = rms(audio, ms(1550), ms(1750));
    const double later = rms(audio, ms(2200), ms(2400));
    QVERIFY2(early > 1e-3, qPrintable(QString::number(early)));
    QVERIFY2(later > 0.0 && later < early * 0.7, qPrintable(QStringLiteral("%1 then %2").arg(early).arg(later)));
    QCOMPARE(rms(audio, ms(9600), ms(12000)), 0.0);

    for (const char *shipped : {"space.reverb", "space.echo"}) {
        a.audioEffects = {effect(shipped)};
        QVERIFY2(rms(render(projectOf({audioTrack({a})}), 0, ms(3000)), ms(1550), ms(2000)) > 1e-4, shipped);
    }

    // One echo of the clip, and nothing after it.
    a.audioEffects = {echo(400)};
    const QVector<float> echoed = render(projectOf({audioTrack({a})}), 0, ms(4000));
    QVERIFY(rms(echoed, ms(1550), ms(1850)) > 1e-2);
    QCOMPARE(rms(echoed, ms(1950), ms(4000)), 0.0);
}

void TestAudioTail::ringOffStopsAtTheEnd()
{
    Clip a = clip();
    a.audioEffects = {reverb()};
    const QVector<float> on = render(projectOf({audioTrack({a})}), 0, ms(3000));
    a.audioEffectsRing = false;
    const QVector<float> off = render(projectOf({audioTrack({a})}), 0, ms(3000));
    // Up to the end the setting changes nothing. After it, sound stops with the block it falls in.
    const int end = framesOf(ms(1500)) * 2;
    for (int i = 0; i < end - 64; ++i)
        QCOMPARE(on[i], off[i]);
    QCOMPARE(rms(off, ms(1500) + usOf(1024), ms(3000)), 0.0);
}

void TestAudioTail::effectsWithoutMemoryAreUntouched()
{
    QCOMPARE(audioEffectDefForId(QStringLiteral("space.tremolo"))->prerollMs, 0);
    for (const QList<Effect> &effects : {QList<Effect>{}, QList<Effect>{effect("space.tremolo")}}) {
        Clip a = clip();
        a.audioEffects = effects;
        a.audioFadeOutUs = ms(30);
        const QVector<float> on = render(projectOf({audioTrack({a})}), 0, ms(3000));
        a.audioEffectsRing = false;
        QVERIFY(on == render(projectOf({audioTrack({a})}), 0, ms(3000)));
        QVERIFY(rms(on, ms(600), ms(1400)) > 0.01);
        QCOMPARE(rms(on, ms(1501), ms(3000)), 0.0);
    }
}

void TestAudioTail::fadeOutLeavesNoTail()
{
    Clip a = clip();
    a.audioEffects = {reverb()};
    a.fadeOutUs = ms(300);
    QCOMPARE(rms(render(projectOf({audioTrack({a})}), 0, ms(3000)), ms(1500), ms(3000)), 0.0);
    // Nor on a seek past the end.
    QCOMPARE(rms(render(projectOf({audioTrack({a})}), ms(1600), ms(1000)), 0, ms(1000)), 0.0);

    // Volume keys that stop part way hold where they stopped.
    a.fadeOutUs = 0;
    const double full = rms(render(projectOf({audioTrack({a})}), 0, ms(3000)), ms(1550), ms(1800));
    a.volume.setKeyframe(ms(0), 1.0);
    a.volume.setKeyframe(ms(1000), 0.25);
    const double quarter = rms(render(projectOf({audioTrack({a})}), 0, ms(3000)), ms(1550), ms(1800));
    QVERIFY2(std::abs(quarter / full - 0.25) < 0.01, qPrintable(QString::number(quarter / full)));
}

void TestAudioTail::declickRampKeepsTheTail()
{
    Clip a = clip();
    a.audioEffects = {reverb()};
    const double plain = rms(render(projectOf({audioTrack({a})}), 0, ms(3000)), ms(1550), ms(1800));
    a.audioFadeOutUs = ms(30);
    const QVector<float> audio = render(projectOf({audioTrack({a})}), 0, ms(3000));
    const double ramped = rms(audio, ms(1550), ms(1800));
    QVERIFY2(ramped > plain * 0.8, qPrintable(QStringLiteral("%1 vs %2").arg(ramped).arg(plain)));
    // The direct sound is gone by the end and the tail neither drops out nor jumps there.
    const double before = rms(audio, ms(1497), ms(1500));
    const double after = rms(audio, ms(1500), ms(1503));
    QVERIFY2(before > after * 0.5 && before < after * 2.0, qPrintable(QStringLiteral("%1 then %2").arg(before).arg(after)));
}

void TestAudioTail::transitionDecidesTheTail()
{
    Clip a = clip("a");
    a.audioEffects = {reverb()};
    Clip b = clip("b");
    b.timelineStart = a.timelineEnd();
    b.volume.setKeyframe(0, 0.0);
    Track track = audioTrack({a, b});
    const QVector<float> cut = render(projectOf({track}), 0, ms(3000));
    QVERIFY(rms(cut, ms(1700), ms(2000)) > 1e-3);

    // A crossfade takes A to nothing at the end of its window, and no tail follows. Without media
    // past the cut that is the cut itself, with it the window reaches on to 1.6 s.
    Transition fade;
    fade.id = QStringLiteral("t");
    fade.fromClipId = a.id;
    fade.toClipId = b.id;
    fade.durationUs = ms(200);
    track.transitions = {fade};
    QCOMPARE(rms(render(projectOf({track}), 0, ms(3000)), ms(1501), ms(3000)), 0.0);
    Project project = projectOf({track});
    MediaAsset asset;
    asset.id = QStringLiteral("noise");
    asset.path = m_path;
    asset.durationUs = ms(4000);
    project.tracks().first().clips.first().assetId = project.addAsset(asset);
    const QVector<float> faded = render(project, 0, ms(3000));
    QVERIFY(rms(faded, ms(1500), ms(1550)) > 1e-3);
    QCOMPARE(rms(faded, ms(1601), ms(3000)), 0.0);
}

void TestAudioTail::splitSoundsLikeTheUnsplitClip()
{
    for (const Effect &fx : {reverb(), echo(300)}) {
        Clip whole = clip();
        whole.audioEffects = {fx};
        Clip head = whole;
        Clip tail;
        QVERIFY(splitClipAtOffset(head, tail, ms(500)));
        tail.id = QStringLiteral("b");
        QCOMPARE(tail.timelineStart, ms(1000));

        const QVector<float> expected = render(projectOf({audioTrack({whole})}), 0, ms(4000));
        const QVector<float> split = render(projectOf({audioTrack({head, tail})}), 0, ms(4000));
        const double level = rms(expected, ms(1000), ms(1300));
        const double error = rmsDifference(expected, split, ms(1000), ms(1300));
        QVERIFY2(error < level * 0.01, qPrintable(QStringLiteral("%1: %2 of %3").arg(fx.catalogId).arg(error).arg(level)));

        head.audioEffectsRing = false;
        const QVector<float> chopped = render(projectOf({audioTrack({head, tail})}), 0, ms(4000));
        QVERIFY(rmsDifference(expected, chopped, ms(1030), ms(1300)) > error * 10);
    }
}

void TestAudioTail::blockSizeDoesNotMatter()
{
    for (const Effect &fx : {reverb(), echo(700)}) {
        Clip a = clip();
        a.audioEffects = {fx};
        a.audioFadeOutUs = ms(20);
        const Project project = projectOf({audioTrack({a})});
        const QVector<float> reference = render(project, 0, ms(11000), 1024);
        for (const int block : {480, 1600, 8192}) {
            const double worst = worstDifference(reference, render(project, 0, ms(11000), block));
            QVERIFY2(worst < 2e-3, qPrintable(QStringLiteral("%1 at %2: %3").arg(fx.catalogId).arg(block).arg(worst)));
        }
    }
}

void TestAudioTail::seekIntoTheTail()
{
    for (const Effect &fx : {reverb(), echo(700)}) {
        Clip a = clip();
        a.audioEffects = {fx};
        const Project project = projectOf({audioTrack({a})});
        const QVector<float> played = render(project, 0, ms(3000));
        const QVector<float> sought = render(project, ms(1700), ms(1300));
        const QVector<float> expected = played.mid(framesOf(ms(1700)) * 2);
        const double level = rms(expected, 0, ms(300));
        const double error = rmsDifference(expected, sought, 0, ms(300));
        QVERIFY2(level > 1e-3 && error < level * 0.05,
                 qPrintable(QStringLiteral("%1: %2 of %3").arg(fx.catalogId).arg(error).arg(level)));
    }
}

void TestAudioTail::windowEndsSmoothly()
{
    // Louder than the early stop for as long as it is allowed to ring.
    Clip a = clip();
    a.audioEffects = {effect("test.reverb", {{QStringLiteral("size"), 1.0}, {QStringLiteral("damping"), 0.0}, {QStringLiteral("mix"), 1.0}})};
    const QVector<float> audio = render(projectOf({audioTrack({a})}), 0, ms(11000));
    float last = 0.0f;
    int lastFrame = 0;
    for (int i = 0; i < audio.size() / 2; ++i) {
        if (audio[i * 2] != 0.0f) {
            last = audio[i * 2];
            lastFrame = i;
        }
    }
    QVERIFY(usOf(lastFrame) <= ms(9500));
    QVERIFY2(std::fabs(last) < 2e-4f, qPrintable(QString::number(last)));
}

void TestAudioTail::bypassSkipsOnlyTheClipsOwnEffects()
{
    Clip a = clip();
    const QVector<float> dry = render(projectOf({audioTrack({a})}), 0, ms(3000));
    a.audioEffects = {reverb()};
    QVERIFY(dry != render(projectOf({audioTrack({a})}), 0, ms(3000)));
    a.audioEffectsBypassed = true;
    QVERIFY(dry == render(projectOf({audioTrack({a})}), 0, ms(3000)));

    Project project = projectOf({audioTrack({a})});
    Track lane;
    lane.type = TrackType::Adjustment;
    lane.adjustmentScope = AdjustmentScope::ParentTrack;
    lane.parentTrackId = project.tracks().first().id;
    Clip adjustment;
    adjustment.id = QStringLiteral("lane");
    adjustment.type = ClipType::Adjustment;
    adjustment.adjustmentKind = AdjustmentKind::AudioEffects;
    adjustment.timelineStart = a.timelineStart;
    adjustment.timelineDuration = a.timelineDuration;
    adjustment.audioEffects = {echo()};
    lane.clips = {adjustment};
    project.tracks().append(lane);
    project.ensureTrackIds();
    const QVector<float> laned = render(project, 0, ms(3000));
    QVERIFY(dry != laned);

    // The lane's effect alone: as if the clip had none of its own.
    project.tracks().first().clips.first().audioEffects.clear();
    QVERIFY(laned == render(project, 0, ms(3000)));

    // The editor keeps a clip's own chain on an adjustment linked to it, which bypass must cover.
    project.tracks().last().clips.first().linkedClipId = a.id;
    QVERIFY(dry == render(project, 0, ms(3000)));
    project.tracks().first().clips.first().audioEffectsBypassed = false;
    QVERIFY(laned == render(project, 0, ms(3000)));
}

void TestAudioTail::laneAdjustmentsRing()
{
    for (const int laneEnd : {1500, 2500}) {
        Clip a = clip();
        Project project = projectOf({audioTrack({a})});
        Track lane;
        lane.type = TrackType::Adjustment;
        lane.adjustmentScope = AdjustmentScope::ParentTrack;
        lane.parentTrackId = project.tracks().first().id;
        Clip adjustment;
        adjustment.id = QStringLiteral("lane");
        adjustment.type = ClipType::Adjustment;
        adjustment.adjustmentKind = AdjustmentKind::AudioEffects;
        adjustment.timelineStart = 0;
        adjustment.timelineDuration = ms(laneEnd);
        adjustment.audioEffects = {reverb()};
        lane.clips = {adjustment};
        project.tracks().append(lane);
        project.ensureTrackIds();

        // The same as carrying the effect itself.
        a.audioEffects = {reverb()};
        const QVector<float> expected = render(projectOf({audioTrack({a})}), 0, ms(4000));
        QVERIFY(rms(expected, ms(1550), ms(1800)) > 1e-3);
        const double worst = worstDifference(expected, render(project, 0, ms(4000)));
        QVERIFY2(worst < 1e-5, qPrintable(QString::number(worst)));
    }
}

void TestAudioTail::retimedReversedLoopedAndCompositeClips()
{
    QList<QPair<const char *, Project>> projects;
    Clip a = clip();
    a.audioEffects = {reverb()};
    {
        Clip fast = a;
        fast.speed = 2.0;
        fast.srcOut = ms(3000);
        projects.append({"retimed", projectOf({audioTrack({fast})})});
        Clip reversed = a;
        reversed.reverse = true;
        projects.append({"reversed", projectOf({audioTrack({reversed})})});
        Clip looped = a;
        looped.loop = true;
        looped.srcOut = ms(1300);
        projects.append({"looped", projectOf({audioTrack({looped})})});
    }
    {
        Clip inner = clip("inner");
        inner.timelineStart = 0;
        Project project;
        const QString sequence = project.addSequence({audioTrack({inner})});
        project.setSampleRate(kRate);
        Clip composite = a;
        composite.type = ClipType::Composite;
        composite.path.clear();
        composite.sequenceId = sequence;
        composite.srcIn = 0;
        composite.srcOut = ms(1000);
        Track track = audioTrack({composite});
        track.type = TrackType::Video;
        project.tracks().clear();
        project.tracks().append(track);
        project.ensureTrackIds();
        projects.append({"composite", project});
    }
    for (const auto &[name, project] : std::as_const(projects)) {
        const QVector<float> played = render(project, 0, ms(3000));
        const double level = rms(played, ms(1700), ms(2000));
        QVERIFY2(rms(played, ms(600), ms(1400)) > 0.01, name);
        QVERIFY2(level > 1e-3 && level < rms(played, ms(600), ms(1400)), name);
        // Seeking there re-reads the end of the clip through the same path.
        const double sought = rms(render(project, ms(1700), ms(300)), 0, ms(300));
        QVERIFY2(std::abs(sought / level - 1.0) < 0.15, qPrintable(QStringLiteral("%1: %2 vs %3").arg(QLatin1String(name)).arg(sought).arg(level)));
    }
}

void TestAudioTail::silentClipsHaveNoTail()
{
    Clip a = clip();
    a.audioEffects = {reverb()};
    a.enabled = false;
    QCOMPARE(rms(render(projectOf({audioTrack({a})}), 0, ms(3000)), 0, ms(3000)), 0.0);
    a.enabled = true;
    Track track = audioTrack({a});
    track.muted = true;
    QCOMPARE(rms(render(projectOf({track}), 0, ms(3000)), 0, ms(3000)), 0.0);
    track.muted = false;
    Track solo = audioTrack({});
    solo.solo = true;
    QCOMPARE(rms(render(projectOf({track, solo}), 0, ms(3000)), 0, ms(3000)), 0.0);
}

void TestAudioTail::overlappingTailsAdd()
{
    Clip a = clip("a");
    a.audioEffects = {reverb()};
    Clip b = clip("b");
    b.timelineStart = ms(1700);
    b.audioEffects = {echo()};
    const QVector<float> first = render(projectOf({audioTrack({a})}), 0, ms(5000));
    const QVector<float> second = render(projectOf({audioTrack({b})}), 0, ms(5000));
    const QVector<float> both = render(projectOf({audioTrack({a, b})}), 0, ms(5000));
    QVector<float> sum(first.size());
    for (int i = 0; i < sum.size(); ++i)
        sum[i] = first[i] + second[i];
    QVERIFY(worstDifference(both, sum) < 1e-6);
}

void TestAudioTail::editsDuringTheTail()
{
    Clip a = clip();
    a.audioEffects = {reverb()};
    auto project = std::make_shared<Project>(projectOf({audioTrack({a})}));
    ClipReaderPool::instance().resetAudioStreams();
    AudioMixer mixer;
    mixer.setMasterClipEnabled(false);
    mixer.setSnapshot(project, 1);
    renderWith(mixer, 0, 1024 * 72, 1024); // to 1.536 s
    TimeUs at = usOf(1024 * 72);
    QVERIFY(rms(renderWith(mixer, at, 4096, 1024), 0, ms(80)) > 1e-3);

    // Trimmed further back, the tail goes on from the new end; with ringing off it stops.
    a.timelineDuration = ms(900);
    a.srcOut = ms(1900);
    mixer.setSnapshot(std::make_shared<Project>(projectOf({audioTrack({a})})), 2);
    at = usOf(1024 * 76);
    QVERIFY(rms(renderWith(mixer, at, 4096, 1024), 0, ms(80)) > 1e-3);
    a.audioEffectsRing = false;
    mixer.setSnapshot(std::make_shared<Project>(projectOf({audioTrack({a})})), 3);
    at = usOf(1024 * 80);
    QCOMPARE(rms(renderWith(mixer, at, 4096, 1024), 0, ms(80)), 0.0);
}

void TestAudioTail::exportWaitsForTheTail()
{
    Clip a = clip();
    int files = 0;
    const auto seconds = [this, &files](const Project &project, const ExportSettings &settings) {
        // A new name each time: the reader pool keeps files open by path.
        const QString path = m_dir.filePath(QStringLiteral("out%1.flac").arg(files++));
        double progress = 0.0;
        const auto done = Exporter::run(project, settings, path, [&progress](double value) {
            progress = value;
            return value <= 1.0;
        });
        if (!done) {
            qWarning().noquote() << done.error();
            return -1.0;
        }
        AudioMixer mixer;
        mixer.setMasterClipEnabled(false);
        Clip all;
        all.id = QStringLiteral("file");
        all.type = ClipType::Audio;
        all.path = path;
        all.timelineDuration = all.srcOut = ms(20000);
        const QVector<float> audio = render(projectOf({audioTrack({all})}), 0, ms(20000));
        for (qsizetype i = audio.size() - 1; i >= 0; --i) {
            if (audio[i] != 0.0f)
                return double(i / 2) / kRate;
        }
        return 0.0;
    };
    ExportSettings settings;
    settings.audioOnly = true;
    settings.audioCodecId = QStringLiteral("flac");
    QVERIFY(std::abs(seconds(projectOf({audioTrack({a})}), settings) - 1.5) < 0.001);

    a.audioEffects = {echo(400)};
    const Project project = projectOf({audioTrack({a})});
    const double whole = seconds(project, settings);
    QVERIFY2(std::abs(whole - 1.9) < 0.005, qPrintable(QString::number(whole)));
    QVERIFY(std::llabs(AudioMixer::tailEndUs(project, ms(1500), kRate) - ms(1900)) < 1000);
    QCOMPARE(renderedDurationUs(project, settings), ms(1500));

    // What the farm asks for as the sound of a video: the same range, spelled out.
    settings.endUs = ms(1500);
    QVERIFY(seconds(project, settings) < 1.501);
}

QTEST_GUILESS_MAIN(TestAudioTail)
#include "tst_audiotail.moc"
