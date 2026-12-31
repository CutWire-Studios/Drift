#include "core/project/Project.h"
#include "engine/audio/AudioMixer.h"
#include "engine/audio/AudioSpectrumTap.h"
#include "engine/audio/analysis/EqAdvice.h"
#include "engine/audio/dsp/ParametricEq.h"
#include "engine/audio/dsp/graph/DriftGraphApi.h"

#include <QDataStream>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

using namespace drift;

namespace {

void apply(ParametricEq &eq, const EqSettings &settings)
{
    for (std::size_t i = 0; i < kEqBandCount; ++i) {
        eq.setFrequency(i, settings.bands[i].freq);
        eq.setGainDb(i, settings.bands[i].gainDb);
        eq.setQ(i, settings.bands[i].q);
    }
    eq.setOutputDb(settings.outputDb);
}

double dbAt(const std::vector<float> &response, double hz, double rate)
{
    double re = 0.0;
    double im = 0.0;
    const double w = 2.0 * std::numbers::pi * hz / rate;
    for (std::size_t i = 0; i < response.size(); ++i) {
        re += double(response[i]) * std::cos(w * double(i));
        im -= double(response[i]) * std::sin(w * double(i));
    }
    return 20.0 * std::log10(std::hypot(re, im) + 1e-12);
}

std::vector<float> noise(std::size_t frames, float level = 0.25f, unsigned seed = 7)
{
    std::mt19937 random(seed);
    std::vector<float> out(frames);
    for (float &v : out)
        v = level * (float(random() >> 8) / 8388608.0f - 1.0f);
    return out;
}

QJsonObject shippedManifest()
{
    QFile file(QStringLiteral(DRIFT_TEST_AUDIO_EFFECTS_DIR "/utility_eq/audio-effect.json"));
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

struct GraphDeleter
{
    void operator()(DriftGraph *graph) const { dg_destroy(graph); }
};
using Graph = std::unique_ptr<DriftGraph, GraphDeleter>;

std::vector<float> run(DriftGraph *graph, const std::vector<float> &in)
{
    std::vector<float> out(in.size());
    float *io = dg_io(graph);
    for (std::size_t at = 0; at < in.size(); at += 1024) {
        const std::size_t count = std::min<std::size_t>(1024, in.size() - at);
        for (std::size_t i = 0; i < count; ++i)
            io[i * 2] = io[i * 2 + 1] = in[at + i];
        dg_process(graph, int(count));
        for (std::size_t i = 0; i < count; ++i)
            out[at + i] = io[i * 2];
    }
    return out;
}

EqSettings busy()
{
    EqSettings s;
    s.bands[0] = {60.0, 0.0, 1.5};
    s.bands[1] = {150.0, 6.0, 0.707};
    s.bands[2] = {300.0, -9.0, 2.0};
    s.bands[3] = {1200.0, 12.0, 5.0};
    s.bands[4] = {6000.0, -18.0, 0.5};
    s.bands[5] = {9000.0, 10.0, 0.6};
    s.bands[6] = {15000.0, 0.0, 0.707};
    s.outputDb = -3.0;
    return s;
}

} // namespace

class EqualizerTest : public QObject
{
    Q_OBJECT

private slots:
    void drawnCurveIsWhatTheFilterDoes_data();
    void drawnCurveIsWhatTheFilterDoes();
    void flatIsBitTransparent();
    void blockSizeDoesNotMatter();
    void changesMakeNoClicks();
    void staysStableAtExtremes();
    void shippedManifestCoversEveryBand();
    void oldProjectsSoundAlike();
    void tapReadsWhatIsHeardNow();
    void mixerFeedsTheTap();
    void adviceFollowsTheClip();
    void cost();
};

void EqualizerTest::drawnCurveIsWhatTheFilterDoes_data()
{
    QTest::addColumn<double>("rate");
    for (const double rate : {44100.0, 48000.0, 96000.0})
        QTest::addRow("%d", int(rate)) << rate;
}

void EqualizerTest::drawnCurveIsWhatTheFilterDoes()
{
    QFETCH(double, rate);
    QList<EqSettings> cases{busy()};
    for (std::size_t band = 0; band < kEqBandCount; ++band) {
        const EqBandSpec &spec = kEqBands[band];
        for (const double hz : {40.0, 700.0, 3000.0, 16000.0}) {
            for (const double gain : {-18.0, 18.0}) {
                EqSettings s;
                s.bands[band] = {std::clamp(hz, spec.minFreq, spec.maxFreq), spec.gainKey ? gain : 0.0, spec.defaultQ};
                cases.append(s);
            }
        }
    }
    double worst = 0.0;
    for (const EqSettings &settings : cases) {
        ParametricEq eq;
        apply(eq, settings);
        eq.prepare(rate);
        eq.reset();
        std::vector<float> left(1 << 15);
        left[0] = 1.0f;
        std::vector<float> right = left;
        for (std::size_t at = 0; at < left.size(); at += 512)
            eq.process(&left[at], &right[at], 512);
        QCOMPARE(left, right);
        for (const double hz : {25.0, 60.0, 150.0, 300.0, 1000.0, 1200.0, 3500.0, 8000.0, 12000.0, 18000.0, 20000.0}) {
            const double drawn = eqResponseDb(settings, hz, rate);
            if (drawn > -60.0)
                worst = std::max(worst, std::abs(dbAt(left, hz, rate) - drawn));
        }
    }
    qInfo("largest difference between curve and filter at %.0f Hz: %.5f dB", rate, worst);
    QVERIFY2(worst < 0.2, qPrintable(QString::number(worst)));
}

void EqualizerTest::flatIsBitTransparent()
{
    const Graph graph(dg_create(QJsonDocument(shippedManifest()).toJson().constData(), 48000));
    QVERIFY2(graph, dg_last_error());
    const std::vector<float> in = noise(20000);
    QCOMPARE(run(graph.get(), in), in);
    for (const double hz : {20.0, 1000.0, 20000.0})
        QCOMPARE(eqResponseDb(EqSettings(), hz, 48000.0), 0.0);
}

void EqualizerTest::blockSizeDoesNotMatter()
{
    const std::vector<float> in = noise(24000);
    const auto render = [&in](int block) {
        ParametricEq eq;
        eq.prepare(48000.0);
        eq.reset();
        std::vector<float> left = in;
        std::vector<float> right = in;
        const int change = 6000; // where the glide starts, and a boundary for every size
        for (int at = 0; at < int(in.size());) {
            if (at == change)
                apply(eq, busy());
            const int end = at < change ? change : int(in.size());
            const int count = std::min(block, end - at);
            eq.process(&left[std::size_t(at)], &right[std::size_t(at)], count);
            at += count;
        }
        return left;
    };
    const std::vector<float> whole = render(24000);
    for (const int block : {1, 37, 480, 1024})
        QCOMPARE(render(block), whole);
}

// The harshest change there is: a tone's own band from the bottom to the top. A click, or steps in
// a glide, spread up the spectrum; the tone and its swell stay low.
void EqualizerTest::changesMakeNoClicks()
{
    const auto splatter = [](bool jump) {
        ParametricEq eq;
        eq.setGainDb(3, -18.0);
        eq.setFrequency(3, 100.0);
        eq.prepare(48000.0);
        eq.reset();
        std::vector<float> x(48000);
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] = 0.1f * float(std::cos(2.0 * std::numbers::pi * 100.0 * double(i) / 48000.0));
        for (std::size_t at = 0; at < x.size(); at += 480) {
            if (at == 24000) {
                eq.setGainDb(3, 18.0);
                eq.setFrequency(0, 60.0);
                eq.setOutputDb(6.0);
                if (jump)
                    eq.reset();
            }
            eq.process(&x[at], nullptr, 480);
        }
        std::vector<float> window(8192);
        for (std::size_t i = 0; i < window.size(); ++i) {
            window[i] = x[24480 - 4096 + i]
                        * float(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * double(i) / double(window.size())));
        }
        double top = -300.0;
        for (double hz = 2000.0; hz < 20000.0; hz += 50.0)
            top = std::max(top, dbAt(window, hz, 48000.0));
        return top - dbAt(window, 100.0, 48000.0);
    };
    const double glided = splatter(false);
    const double jumped = splatter(true);
    qInfo("loudest above 2 kHz next to a 100 Hz tone: gliding %.1f dB, jumping %.1f dB", glided, jumped);
    QVERIFY2(glided < -70.0, qPrintable(QString::number(glided)));
    QVERIFY(jumped > glided + 15.0);
}

void EqualizerTest::staysStableAtExtremes()
{
    for (const double rate : {8000.0, 44100.0, 48000.0, 96000.0}) {
        ParametricEq eq;
        eq.prepare(rate);
        eq.reset();
        std::mt19937 random(3);
        const auto pick = [&random](double from, double to) {
            const unsigned kind = random() % 4;
            return kind == 0 ? from : kind == 1 ? to : from + (to - from) * double(random() % 1000) / 999.0;
        };
        std::vector<float> left = noise(std::size_t(rate) * 4);
        std::vector<float> right = noise(left.size(), 0.25f, 9);
        float peak = 0.0f;
        for (std::size_t at = 0; at + 64 <= left.size(); at += 64) {
            const std::size_t band = random() % kEqBandCount;
            eq.setFrequency(band, pick(kEqBands[band].minFreq, kEqBands[band].maxFreq));
            // Not all of them up at once: seven stacked boosts are loud, not unstable.
            eq.setGainDb(band, band == 3 ? pick(-kEqGainRangeDb, kEqGainRangeDb) : pick(-kEqGainRangeDb, 0.0));
            eq.setQ(band, pick(kEqBands[band].minQ, kEqBands[band].maxQ));
            eq.process(&left[at], &right[at], 64);
            for (std::size_t i = at; i < at + 64; ++i) {
                QVERIFY(std::isfinite(left[i]) && std::isfinite(right[i]));
                peak = std::max({peak, std::abs(left[i]), std::abs(right[i])});
            }
        }
        QVERIFY2(peak < 100.0f, qPrintable(QStringLiteral("%1 at %2 Hz").arg(peak).arg(rate)));
        std::vector<float> silence(std::size_t(rate) * 3);
        eq.process(silence.data(), nullptr, int(silence.size()));
        QVERIFY(std::abs(silence.back()) < 1e-4f);
    }
}

void EqualizerTest::shippedManifestCoversEveryBand()
{
    const QJsonObject manifest = shippedManifest();
    QCOMPARE(manifest.value("editor").toString(), QStringLiteral("equalizer"));
    QHash<QString, QJsonObject> params;
    for (const QJsonValue &value : manifest.value("parameters").toArray())
        params.insert(value.toObject().value("identifier").toString(), value.toObject());
    const auto check = [&params](const char *key, double min, double max, double def) {
        const QJsonObject p = params.take(QLatin1String(key));
        QCOMPARE(p.value("minValue").toDouble(), min);
        QCOMPARE(p.value("maxValue").toDouble(), max);
        QCOMPARE(p.value("defaultValue").toDouble(), def);
    };
    for (const EqBandSpec &spec : kEqBands) {
        check(spec.freqKey, spec.minFreq, spec.maxFreq, spec.defaultFreq);
        check(spec.qKey, spec.minQ, spec.maxQ, spec.defaultQ);
        if (spec.gainKey)
            check(spec.gainKey, -kEqGainRangeDb, kEqGainRangeDb, 0.0);
    }
    check(kEqOutputKey, -kEqGainRangeDb, kEqGainRangeDb, 0.0);
    QVERIFY(params.isEmpty());
}

// An old project holds low, mid and high for the three-band EQ this replaced.
void EqualizerTest::oldProjectsSoundAlike()
{
    const QJsonObject old{{"low", 9.0}, {"mid", -8.0}, {"high", 6.0}};
    const QJsonObject before{
        {"processor", "graph"},
        {"graph", QJsonObject{{"chain", QJsonArray{QJsonObject{{"id", "p"}, {"type", "classic.eq3"}, {"knobs", old}}}}}}};
    const Graph was(dg_create(QJsonDocument(before).toJson().constData(), 48000));
    QVERIFY2(was, dg_last_error());
    const Graph is(dg_create(QJsonDocument(shippedManifest()).toJson().constData(), 48000));
    QVERIFY2(is, dg_last_error());
    for (auto it = old.begin(); it != old.end(); ++it)
        dg_set_param(is.get(), dg_param_index(is.get(), it.key().toUtf8().constData()), float(it.value().toDouble()));
    dg_reset(is.get(), 0.0);
    dg_reset(was.get(), 0.0);
    std::vector<float> impulse(1 << 15);
    impulse[0] = 1.0f;
    const std::vector<float> a = run(was.get(), impulse);
    const std::vector<float> b = run(is.get(), impulse);
    double worst = 0.0;
    for (const double hz : {30.0, 80.0, 110.0, 300.0, 700.0, 1000.0, 2000.0, 5000.0, 8000.0, 12000.0})
        worst = std::max(worst, std::abs(dbAt(a, hz, 48000.0) - dbAt(b, hz, 48000.0)));
    qInfo("largest change to an old project's EQ, 30 Hz to 12 kHz: %.2f dB", worst);
    QVERIFY2(worst < 1.0, qPrintable(QString::number(worst)));
}

void EqualizerTest::tapReadsWhatIsHeardNow()
{
    AudioSpectrumTap tap;
    QVERIFY(!tap.wants(QStringLiteral("a")));
    std::vector<float> mono(100);
    int rate = 0;
    QVERIFY(!tap.read(kUsPerSecond, 100, mono.data(), &rate));

    tap.setTarget(QStringLiteral("a"));
    QVERIFY(tap.wants(QStringLiteral("a")));
    QVERIFY(!tap.wants(QStringLiteral("b")));
    // One second from 10 s on, mixed ahead of the playhead; each sample holds its own index.
    std::vector<float> block(960);
    for (int at = 0; at < 48000; at += 480) {
        for (int i = 0; i < 480; ++i)
            block[std::size_t(i) * 2] = block[std::size_t(i) * 2 + 1] = float(at + i);
        tap.write(block.data(), 480, 10 * kUsPerSecond + TimeUs(at) * kUsPerSecond / 48000, 48000);
    }
    QVERIFY(tap.read(10 * kUsPerSecond + 500000, 100, mono.data(), &rate));
    QCOMPARE(rate, 48000);
    QCOMPARE(mono.front(), 23900.0f);
    QCOMPARE(mono.back(), 23999.0f);
    QVERIFY(!tap.read(12 * kUsPerSecond, 100, mono.data(), &rate)); // not mixed yet
    QVERIFY(!tap.read(9 * kUsPerSecond, 100, mono.data(), &rate));  // before it

    // A seek back starts a new stretch.
    tap.write(block.data(), 480, 2 * kUsPerSecond, 48000);
    QVERIFY(tap.read(2 * kUsPerSecond + 10000, 100, mono.data(), &rate));
    QCOMPARE(mono.back(), 47999.0f);
    QVERIFY(!tap.read(10 * kUsPerSecond + 500000, 100, mono.data(), &rate));

    tap.setTarget({});
    QVERIFY(!tap.wants(QStringLiteral("a")));
}

// The tap hears the followed clip after its effects and before its volume, and no other clip.
void EqualizerTest::mixerFeedsTheTap()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("noise.wav"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QDataStream out(&file);
        out.setByteOrder(QDataStream::LittleEndian);
        const std::vector<float> sound = noise(48000);
        const quint32 bytes = quint32(sound.size()) * 2;
        out.writeRawData("RIFF", 4);
        out << quint32(36 + bytes);
        out.writeRawData("WAVEfmt ", 8);
        out << quint32(16) << quint16(1) << quint16(1) << quint32(48000) << quint32(96000) << quint16(2) << quint16(16);
        out.writeRawData("data", 4);
        out << bytes;
        for (const float v : sound)
            out << qint16(v * 32767.0f);
    }
    Project project;
    project.tracks().clear();
    for (const char *id : {"followed", "other"}) {
        Track track;
        track.id = QStringLiteral("track-") + QLatin1String(id);
        track.type = TrackType::Audio;
        Clip clip;
        clip.id = QLatin1String(id);
        clip.type = ClipType::Audio;
        clip.path = path;
        clip.timelineDuration = clip.srcOut = kUsPerSecond;
        track.clips.append(clip);
        project.tracks().append(track);
    }
    // Half as loud in the mix; the other clip is out of it.
    project.tracks()[0].clips[0].volume.setStaticValue(0.5);
    project.tracks()[1].clips[0].volume.setStaticValue(0.0);

    AudioMixer mixer;
    mixer.setProject(&project);
    std::vector<float> mixed(48000);
    std::vector<float> heard(4096);
    int rate = 0;
    mixer.mix(0, 24000, 48000, mixed.data());
    QVERIFY(!mixer.spectrumTap().read(kUsPerSecond / 4, 4096, heard.data(), &rate));

    mixer.spectrumTap().setTarget(QStringLiteral("followed"));
    for (int at = 0; at < 24000; at += 480)
        mixer.mix(TimeUs(at) * kUsPerSecond / 48000, 480, 48000, &mixed[std::size_t(at) * 2]);
    QVERIFY(mixer.spectrumTap().read(kUsPerSecond / 4, 4096, heard.data(), &rate));
    QCOMPARE(rate, 48000);
    double loudest = 0.0;
    for (std::size_t i = 0; i < heard.size(); ++i) {
        const std::size_t at = 12000 - heard.size() + i;
        QVERIFY(std::abs(0.5f * heard[i] - mixed[at * 2]) < 0.01f);
        loudest = std::max(loudest, std::abs(double(heard[i])));
    }
    QVERIFY(loudest > 0.1);
}

void EqualizerTest::adviceFollowsTheClip()
{
    // White noise, shaped by the equaliser itself.
    const auto shaped = [](const EqSettings &settings) {
        std::vector<float> x = noise(48000 * 6);
        ParametricEq eq;
        apply(eq, settings);
        eq.prepare(48000.0);
        eq.reset();
        eq.process(x.data(), nullptr, int(x.size()));
        LongTermSpectrumMeter meter;
        meter.add(x.data(), int(x.size()), 48000);
        return meter.result();
    };
    const auto near = [](double hz, double want) { return std::abs(std::log2(hz / want)) < 0.34; };

    for (const double hz : {200.0, 400.0}) {
        EqSettings muddy;
        muddy.bands[2] = {hz, 12.0, 2.0};
        const QList<EqMove> moves = adviseEq(EqHelp::ReduceMud, shaped(muddy));
        QCOMPARE(moves.size(), 1);
        QCOMPARE(kEqBands[moves[0].band].gainKey, "lowmid");
        QVERIFY2(near(moves[0].freq, hz), qPrintable(QString::number(moves[0].freq)));
        QVERIFY(moves[0].gainDb <= -2.5 && moves[0].gainDb >= -4.0);
    }
    for (const double hz : {2400.0, 4300.0}) {
        EqSettings dull;
        dull.bands[4] = {hz, -12.0, 2.0};
        const QList<EqMove> moves = adviseEq(EqHelp::AddClarity, shaped(dull));
        QCOMPARE(moves.size(), 2);
        QCOMPARE(kEqBands[moves[0].band].gainKey, "highmid");
        QVERIFY2(near(moves[0].freq, hz), qPrintable(QString::number(moves[0].freq)));
        QVERIFY(moves[0].gainDb >= 2.0 && moves[0].gainDb <= 4.0);
        QVERIFY(moves[1].gainDb > 0.0 && moves[1].gainDb <= 4.0);
    }

    // Even sound needs less, and stays in range.
    const LongTermSpectrum even = shaped(EqSettings());
    const EqMove mud = adviseEq(EqHelp::ReduceMud, even).first();
    QVERIFY(mud.freq >= 150.0 && mud.freq <= 500.0 && mud.gainDb >= -2.5);
    const EqMove clear = adviseEq(EqHelp::AddClarity, even).first();
    QVERIFY(clear.freq >= 2000.0 && clear.freq <= 5000.0 && clear.gainDb <= 2.5);

    // Nothing up there to raise.
    LongTermSpectrum phone = even;
    for (int i = 0; i < LongTermSpectrum::kBands; ++i) {
        if (LongTermSpectrum::bandHz(i) > 7000.0)
            phone.bandDb[std::size_t(i)] -= 90.0;
    }
    QCOMPARE(adviseEq(EqHelp::AddClarity, phone).size(), 1);

    // Silence says nothing, so the fixed values are used.
    LongTermSpectrumMeter meter;
    const std::vector<float> silence(48000);
    meter.add(silence.data(), 48000, 48000);
    QVERIFY(meter.result().isEmpty());
    QCOMPARE(adviseEq(EqHelp::ReduceMud, {}).first().freq, 300.0);
    QCOMPARE(adviseEq(EqHelp::AddClarity, {}).first().freq, 3200.0);
}

void EqualizerTest::cost()
{
    const auto measure = [](const EqSettings &settings, bool moving) {
        ParametricEq eq;
        apply(eq, settings);
        eq.prepare(48000.0);
        eq.reset();
        const std::vector<float> in = noise(480);
        std::vector<float> left(480), right(480);
        timespec from{}, to{};
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &from);
        for (int block = 0; block < 6000; ++block) { // a minute of sound
            left = right = in;
            if (moving)
                eq.setGainDb(3, block % 2 ? 6.0 : -6.0);
            eq.process(left.data(), right.data(), 480);
        }
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &to);
        return (double(to.tv_sec - from.tv_sec) + double(to.tv_nsec - from.tv_nsec) * 1e-9) / 60.0 * 100.0;
    };
    qInfo("CPU of one core at 48 kHz stereo: flat %.4f %%, all bands %.4f %%, all bands and one gliding %.4f %%",
          measure(EqSettings(), false), measure(busy(), false), measure(busy(), true));
}

QTEST_GUILESS_MAIN(EqualizerTest)
#include "tst_equalizer.moc"
