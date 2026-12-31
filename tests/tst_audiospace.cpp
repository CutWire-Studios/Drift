#include "engine/audio/dsp/SpaceReverb.h"
#include "engine/audio/dsp/graph/DriftGraphApi.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

using drift::SpaceReverb;

namespace {

struct Stereo
{
    std::vector<float> left;
    std::vector<float> right;

    explicit Stereo(size_t frames = 0)
        : left(frames), right(frames)
    {
    }
    size_t size() const { return left.size(); }
};

struct GraphDeleter
{
    void operator()(DriftGraph *graph) const { dg_destroy(graph); }
};
using Graph = std::unique_ptr<DriftGraph, GraphDeleter>;

Graph pedal(const char *type, const QJsonObject &knobs, int rate = 48000)
{
    const QJsonObject manifest{
        {"processor", "graph"},
        {"graph", QJsonObject{{"chain", QJsonArray{QJsonObject{{"id", "p"}, {"type", type}, {"knobs", knobs}}}}}}};
    Graph graph(dg_create(QJsonDocument(manifest).toJson().constData(), rate));
    if (!graph)
        qWarning("%s", dg_last_error());
    return graph;
}

Stereo run(DriftGraph *graph, const Stereo &in, size_t blockSize = 1024)
{
    Stereo out(in.size());
    float *io = dg_io(graph);
    for (size_t at = 0; at < in.size(); at += blockSize) {
        const size_t count = std::min(blockSize, in.size() - at);
        for (size_t i = 0; i < count; ++i) {
            io[i * 2] = in.left[at + i];
            io[i * 2 + 1] = in.right[at + i];
        }
        dg_process(graph, int(count));
        for (size_t i = 0; i < count; ++i) {
            out.left[at + i] = io[i * 2];
            out.right[at + i] = io[i * 2 + 1];
        }
    }
    return out;
}

Stereo run(SpaceReverb &reverb, const Stereo &in, size_t blockSize = 1024)
{
    Stereo out(in.size());
    for (size_t at = 0; at < in.size(); at += blockSize) {
        const size_t count = std::min(blockSize, in.size() - at);
        reverb.process(&in.left[at], &in.right[at], &out.left[at], &out.right[at], int(count));
    }
    return out;
}

// std::mt19937 is specified bit for bit; the standard distributions are not.
Stereo noise(size_t frames, size_t loud, float level = 0.5f)
{
    std::mt19937 random(1234);
    const auto next = [&] { return level * (float(random() >> 8) / 8388608.0f - 1.0f); };
    Stereo out(frames);
    for (size_t i = 0; i < std::min(loud, frames); ++i) {
        out.left[i] = next();
        out.right[i] = next();
    }
    return out;
}

Stereo impulse(size_t frames, float level = 1.0f)
{
    Stereo out(frames);
    out.left[0] = out.right[0] = level;
    return out;
}

float peak(const Stereo &s, size_t from, size_t to)
{
    float top = 0.0f;
    for (size_t i = from; i < std::min(to, s.size()); ++i)
        top = std::max({top, std::abs(s.left[i]), std::abs(s.right[i])});
    return top;
}

double rms(const Stereo &s, size_t from, size_t to)
{
    double sum = 0.0;
    for (size_t i = from; i < to; ++i)
        sum += double(s.left[i]) * s.left[i] + double(s.right[i]) * s.right[i];
    return std::sqrt(sum / double(2 * (to - from)));
}

bool finite(const Stereo &s)
{
    const auto ok = [](float v) { return std::isfinite(v); };
    return std::all_of(s.left.begin(), s.left.end(), ok) && std::all_of(s.right.begin(), s.right.end(), ok);
}

// Two passes of a band-pass one octave wide around `hz`.
void bandPass(std::vector<float> &x, double hz, double rate)
{
    const double w = 2.0 * std::numbers::pi * hz / rate;
    const double alpha = std::sin(w) / (2.0 * std::numbers::sqrt2);
    const double a0 = 1.0 + alpha;
    const double b = alpha / a0;
    const double a1 = -2.0 * std::cos(w) / a0;
    const double a2 = (1.0 - alpha) / a0;
    for (int pass = 0; pass < 2; ++pass) {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (float &v : x) {
            const double y = b * (v - x2) - a1 * y1 - a2 * y2;
            x2 = x1;
            x1 = v;
            y2 = y1;
            y1 = y;
            v = float(y);
        }
    }
}

// RT60 from the slope of the backward-integrated energy decay between -5 and -35 dB (ISO 3382 T30).
double measureRt60(const Stereo &response, double hz, double rate)
{
    std::vector<float> channels[2] = {response.left, response.right};
    std::vector<double> energy(response.size());
    for (auto &channel : channels) {
        bandPass(channel, hz, rate);
        for (size_t i = 0; i < channel.size(); ++i)
            energy[i] += double(channel[i]) * channel[i];
    }
    for (size_t i = energy.size() - 1; i > 0; --i)
        energy[i - 1] += energy[i];

    double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (size_t i = 0; i < energy.size() && energy[i] > 0.0; ++i) {
        const double db = 10.0 * std::log10(energy[i] / energy[0]);
        if (db > -5.0)
            continue;
        if (db < -35.0)
            break;
        const double t = double(i) / rate;
        n += 1;
        sx += t;
        sy += db;
        sxx += t * t;
        sxy += t * db;
    }
    return -60.0 / ((n * sxy - sx * sy) / (n * sxx - sx * sx));
}

SpaceReverb::Parameters extremeRoom()
{
    return {.decaySeconds = 10, .distance = 1, .tone = 1, .size = 1, .preDelayMs = 200, .lowCutHz = 20, .width = 1, .movement = 1, .freeze = false};
}

const QJsonObject kExtremeDelay{{"time", 37}, {"feedback", 0.95}, {"tone", 20000}, {"mix", 1}, {"pingpong", true},
                                {"lowcut", 20}, {"wear", 1}, {"blur", 1}, {"duck", 0}};
const QJsonObject kFullDelay{{"time", 120}, {"feedback", 0.6}, {"lowcut", 200}, {"wear", 0.6}, {"blur", 0.5}, {"duck", 0.5}};
const QJsonObject kFullSpace{{"mix", 0.4}, {"duck", 0.5}, {"movement", 0.7}};

} // namespace

class AudioSpaceTest : public QObject
{
    Q_OBJECT

private slots:
    void dryIsUnityAtZeroMix_data();
    void dryIsUnityAtZeroMix();
    void spaceMixKeepsDryUntilHalf();
    void delayDefaultsAreUnchanged();
    void echoRepeats();
    void blurKeepsEnergyAndTiming();
    void duckLowersWet();
    void rt60MatchesDecay_data();
    void rt60MatchesDecay();
    void wetLevelFollowsInput();
    void stereoIsDecorrelated();
    void blockSizeDoesNotMatter();
    void extremesStayBounded();
    void resetClearsState();
    void silenceEndsAsZeros();
    void freezeSustains();
    void sizeChangeDoesNotClick();
    void shippedManifests_data();
    void shippedManifests();
    void cost();
};

void AudioSpaceTest::dryIsUnityAtZeroMix_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::newRow("reverb") << QByteArray("reverb");
    QTest::newRow("space") << QByteArray("space");
    QTest::newRow("delay") << QByteArray("delay");
}

void AudioSpaceTest::dryIsUnityAtZeroMix()
{
    QFETCH(QByteArray, type);
    const Graph graph = pedal(type.constData(), {{"mix", 0}});
    QVERIFY(graph);
    const Stereo in = noise(24000, 24000);
    const Stereo out = run(graph.get(), in);
    for (size_t i = 0; i < in.size(); ++i) {
        QVERIFY(std::abs(out.left[i] - in.left[i]) < 1e-5f);
        QVERIFY(std::abs(out.right[i] - in.right[i]) < 1e-5f);
    }
}

void AudioSpaceTest::spaceMixKeepsDryUntilHalf()
{
    // 200 ms of pre-delay leaves the first instants dry only.
    for (const auto &[mix, dry] : {std::pair{0.22, 1.0f}, {0.5, 1.0f}, {0.75, 0.5f}, {1.0, 0.0f}}) {
        const Graph graph = pedal("space", {{"mix", mix}, {"predelay", 200}});
        QVERIFY(graph);
        const Stereo out = run(graph.get(), impulse(1000));
        QVERIFY(std::abs(out.left[0] - dry) < 1e-5f);
    }
}

// The knobs added to the delay must leave an existing graph as it was.
void AudioSpaceTest::delayDefaultsAreUnchanged()
{
    const Graph graph = pedal("delay", {{"time", 100}, {"feedback", 0.5}, {"tone", 4000}, {"mix", 0.5}});
    QVERIFY(graph);
    const Stereo in = noise(48000, 9600);
    const Stereo out = run(graph.get(), in);

    const float coeff = float(1.0 - std::exp(-2.0 * std::numbers::pi * 4000.0 / 48000.0));
    std::vector<float> line(in.size());
    float tone = 0.0f;
    for (size_t i = 0; i < in.size(); ++i) {
        tone += coeff * ((i >= 4800 ? line[i - 4800] : 0.0f) - tone);
        line[i] = in.left[i] + tone * 0.5f;
        QVERIFY(std::abs(out.left[i] - (in.left[i] + tone * 0.5f)) < 1e-5f);
    }
}

void AudioSpaceTest::echoRepeats()
{
    const Graph graph = pedal("delay", {{"time", 250}, {"feedback", 0.5}, {"tone", 20000}, {"mix", 0.5}});
    QVERIFY(graph);
    const Stereo out = run(graph.get(), impulse(48000 * 2));
    float previous = 1.0f;
    for (size_t repeat = 1; repeat <= 6; ++repeat) {
        const size_t at = repeat * 12000;
        const float level = peak(out, at - 5, at + 6);
        QVERIFY2(level < previous && level > previous * 0.4f, qPrintable(QStringLiteral("repeat %1: %2").arg(repeat).arg(level)));
        QVERIFY(peak(out, at + 200, at + 11900) < level * 0.01f);
        previous = level;
    }
}

void AudioSpaceTest::blurKeepsEnergyAndTiming()
{
    const auto firstRepeat = [](double blur) {
        const Graph graph = pedal("delay", {{"time", 400}, {"feedback", 0}, {"mix", 1}, {"blur", blur}});
        Stereo out = run(graph.get(), impulse(48000));
        out.left[0] = out.right[0] = 0.0f;
        double energy = 0.0;
        double moment = 0.0;
        for (size_t i = 0; i < out.size(); ++i) {
            const double e = double(out.left[i]) * out.left[i];
            energy += e;
            moment += e * double(i);
        }
        return std::pair{energy, moment / energy / 48.0};
    };
    const auto [sharpEnergy, sharpMs] = firstRepeat(0);
    const auto [blurEnergy, blurMs] = firstRepeat(1);
    QVERIFY2(std::abs(blurEnergy / sharpEnergy - 1.0) < 0.05, qPrintable(QString::number(blurEnergy / sharpEnergy)));
    QVERIFY2(std::abs(blurMs - sharpMs) < 3.0, qPrintable(QStringLiteral("%1 vs %2 ms").arg(blurMs).arg(sharpMs)));
}

void AudioSpaceTest::duckLowersWet()
{
    for (const char *type : {"delay", "space"}) {
        const auto wetLevel = [&](double duck) {
            const Stereo in = noise(48000, 48000, 0.3f);
            const Graph graph = pedal(type, {{"mix", 0.4}, {"duck", duck}});
            Stereo out = run(graph.get(), in);
            for (size_t i = 0; i < in.size(); ++i) {
                out.left[i] -= in.left[i];
                out.right[i] -= in.right[i];
            }
            return rms(out, 24000, 48000);
        };
        const double open = wetLevel(0);
        const double ducked = wetLevel(1);
        QVERIFY(open > 0.01);
        QVERIFY2(ducked < open * 0.3, qPrintable(QStringLiteral("%1: %2 vs %3").arg(type).arg(ducked).arg(open)));
    }
}

void AudioSpaceTest::rt60MatchesDecay_data()
{
    QTest::addColumn<int>("rate");
    QTest::addColumn<double>("decay");
    QTest::addColumn<double>("size");
    for (int rate : {44100, 48000}) {
        for (const auto &[decay, size] : {std::pair{0.5, 0.2}, {1.4, 0.45}, {3.0, 0.7}, {8.0, 1.0}})
            QTest::addRow("%d Hz, %.1f s", rate, decay) << rate << decay << size;
    }
}

void AudioSpaceTest::rt60MatchesDecay()
{
    QFETCH(int, rate);
    QFETCH(double, decay);
    QFETCH(double, size);
    SpaceReverb reverb;
    reverb.setParameters({.decaySeconds = float(decay), .size = float(size)});
    reverb.prepare(rate);
    const Stereo response = run(reverb, impulse(size_t(rate * decay * 1.5)));
    const double at500 = measureRt60(response, 500, rate);
    qInfo("%d Hz, decay %.1f s: %.3f s at 500 Hz, %.3f s at 1 kHz, %.3f s at 4 kHz", rate, decay, at500,
          measureRt60(response, 1000, rate), measureRt60(response, 4000, rate));
    QVERIFY(std::abs(at500 / decay - 1.0) < 0.15);
}

void AudioSpaceTest::wetLevelFollowsInput()
{
    for (float decay : {0.4f, 1.4f, 6.0f}) {
        SpaceReverb reverb;
        reverb.setParameters({.decaySeconds = decay, .tone = 1.0f, .lowCutHz = 20.0f});
        reverb.prepare(48000);
        const Stereo in = noise(48000 * 10, 48000 * 10);
        const double ratio = 20.0 * std::log10(rms(run(reverb, in), 48000 * 7, 48000 * 10) / rms(in, 48000 * 7, 48000 * 10));
        qInfo("decay %.1f s: wet %.2f dB against the input", double(decay), ratio);
        QVERIFY(std::abs(ratio) < 2.0);
    }
}

void AudioSpaceTest::stereoIsDecorrelated()
{
    for (float distance : {0.0f, 1.0f}) {
        SpaceReverb reverb;
        reverb.setParameters({.distance = distance});
        reverb.prepare(48000);
        Stereo in = noise(48000 * 4, 48000 * 4);
        in.right = in.left;
        const Stereo out = run(reverb, in);
        double lr = 0, ll = 0, rr = 0;
        for (size_t i = 48000; i < out.size(); ++i) {
            lr += double(out.left[i]) * out.right[i];
            ll += double(out.left[i]) * out.left[i];
            rr += double(out.right[i]) * out.right[i];
        }
        const double correlation = lr / std::sqrt(ll * rr);
        qInfo("distance %.0f: correlation %.3f, balance %.2f dB", double(distance), correlation, 10.0 * std::log10(ll / rr));
        QVERIFY(std::abs(correlation) < 0.2);
        QVERIFY(std::abs(10.0 * std::log10(ll / rr)) < 1.0);

        reverb.setParameters({.distance = distance, .width = 0.0f});
        reverb.reset();
        const Stereo mono = run(reverb, in);
        QVERIFY(mono.left == mono.right);
    }
}

void AudioSpaceTest::blockSizeDoesNotMatter()
{
    const Stereo in = noise(48000 * 2, 48000);
    for (const auto &[type, knobs] : {std::pair{"space", kFullSpace}, {"delay", kFullDelay}}) {
        const Stereo reference = run(pedal(type, knobs).get(), in, 1024);
        for (size_t blockSize : {64, 441}) {
            const Stereo out = run(pedal(type, knobs).get(), in, blockSize);
            QVERIFY(out.left == reference.left);
            QVERIFY(out.right == reference.right);
        }
    }

    // The core on its own, as a shared bus drives it.
    SpaceReverb reverb;
    reverb.prepare(48000);
    const Stereo reference = run(reverb, in, 1024);
    for (size_t blockSize : {1, 64, 441}) {
        reverb.reset();
        QVERIFY(run(reverb, in, blockSize).left == reference.left);
    }
}

void AudioSpaceTest::extremesStayBounded()
{
    constexpr size_t kFrames = 48000 * 30;
    const Stereo in = noise(kFrames, kFrames, 1.0f);

    SpaceReverb reverb;
    reverb.setParameters(extremeRoom());
    reverb.prepare(48000);
    const Stereo room = run(reverb, in);
    QVERIFY(finite(room));
    qInfo("space peak %.2f", double(peak(room, 0, kFrames)));
    QVERIFY(peak(room, 0, kFrames) < 10.0f);
    QVERIFY(rms(room, kFrames - 48000, kFrames) < 1.2 * rms(room, kFrames / 2, kFrames / 2 + 48000));

    // Parameters thrown from one end to the other every block.
    reverb.reset();
    Stereo swept(kFrames);
    for (size_t at = 0, block = 0; at < kFrames; at += 1000, ++block) {
        SpaceReverb::Parameters p = extremeRoom();
        if (block % 2)
            p = {.decaySeconds = 0.2f, .distance = 0, .tone = -1, .size = 0, .preDelayMs = 0, .lowCutHz = 1000, .width = 0, .movement = 0, .freeze = block % 3 == 0};
        reverb.setParameters(p);
        reverb.process(&in.left[at], &in.right[at], &swept.left[at], &swept.right[at], 1000);
    }
    QVERIFY(finite(swept));
    QVERIFY(peak(swept, 0, kFrames) < 20.0f);

    const Stereo echo = run(pedal("delay", kExtremeDelay).get(), in);
    QVERIFY(finite(echo));
    qInfo("delay peak %.2f", double(peak(echo, 0, kFrames)));
    // The dry signal plus a loop that sums to at most 1 / (1 - 0.95).
    QVERIFY(peak(echo, 0, kFrames) < 21.0f);

    // The same loop left alone has to die away.
    const Stereo tail = run(pedal("delay", kExtremeDelay).get(), noise(kFrames, 48000, 1.0f));
    QVERIFY(rms(tail, kFrames - 48000, kFrames) < 1e-4);
}

void AudioSpaceTest::resetClearsState()
{
    const Stereo in = noise(48000, 48000);
    for (const auto &[type, knobs] : {std::pair{"space", kFullSpace}, {"delay", kFullDelay}}) {
        const Graph graph = pedal(type, knobs);
        const Stereo first = run(graph.get(), in);
        dg_reset(graph.get(), 0);
        const Stereo silent = run(graph.get(), Stereo(48000));
        QCOMPARE(peak(silent, 0, silent.size()), 0.0f);
        dg_reset(graph.get(), 0);
        QVERIFY(run(graph.get(), in).left == first.left);
    }
}

void AudioSpaceTest::silenceEndsAsZeros()
{
    constexpr size_t kFrames = 48000 * 30;
    const Stereo in = noise(kFrames, 4800, 1.0f);
    for (const auto &[type, knobs] :
         {std::pair{"space", QJsonObject{{"decay", 1.4}, {"mix", 1}}}, {"delay", QJsonObject{{"time", 100}, {"lowcut", 150}, {"wear", 0.2}, {"blur", 0.3}}}}) {
        const Stereo out = run(pedal(type, knobs).get(), in);
        QVERIFY(peak(out, 0, 48000) > 0.01f);
        for (size_t i = 0; i < kFrames; ++i)
            QVERIFY(std::fpclassify(out.left[i]) != FP_SUBNORMAL && std::fpclassify(out.right[i]) != FP_SUBNORMAL);
        QCOMPARE(peak(out, kFrames - 48000, kFrames), 0.0f);
    }
}

void AudioSpaceTest::freezeSustains()
{
    SpaceReverb reverb;
    SpaceReverb::Parameters p{.decaySeconds = 1.0f, .movement = 0.5f};
    reverb.setParameters(p);
    reverb.prepare(48000);
    run(reverb, noise(48000, 48000));
    p.freeze = true;
    reverb.setParameters(p);

    // New input must not get in, so keep feeding some.
    const Stereo held = run(reverb, noise(48000 * 30, 48000 * 30));
    const double early = rms(held, 48000, 48000 * 3);
    const double late = rms(held, 48000 * 28, 48000 * 30);
    QVERIFY(early > 0.01);
    QVERIFY2(std::abs(20.0 * std::log10(late / early)) < 0.5, qPrintable(QStringLiteral("%1 then %2").arg(early).arg(late)));

    p.freeze = false;
    reverb.setParameters(p);
    const Stereo released = run(reverb, Stereo(48000 * 3));
    QVERIFY(rms(released, 48000 * 2, 48000 * 3) < early * 0.01);
}

// A click is energy far above a steady low tone. Dragging Size bends the pitch, which stays low.
void AudioSpaceTest::sizeChangeDoesNotClick()
{
    Stereo in(48000 * 3);
    for (size_t i = 0; i < in.size(); ++i)
        in.left[i] = in.right[i] = 0.5f * float(std::sin(2.0 * std::numbers::pi * 200.0 * double(i) / 48000.0));

    SpaceReverb reverb;
    reverb.setParameters({.tone = 1.0f, .size = 0.2f, .movement = 0.0f});
    reverb.prepare(48000);
    Stereo out(in.size());
    reverb.process(in.left.data(), in.right.data(), out.left.data(), out.right.data(), 48000);
    reverb.setParameters({.tone = 1.0f, .size = 1.0f, .movement = 0.0f});
    reverb.process(&in.left[48000], &in.right[48000], &out.left[48000], &out.right[48000], 96000);

    float step = 0.0f;
    for (size_t i = 48001; i < out.size(); ++i)
        step = std::max(step, std::abs(out.left[i] - out.left[i - 1]));
    const float steady = peak(out, 24000, 48000) * float(2.0 * std::numbers::pi * 200.0 / 48000.0);
    qInfo("largest step %.4f, steady tone %.4f", double(step), double(steady));
    QVERIFY(step < steady * 6.0f);
}

void AudioSpaceTest::shippedManifests_data()
{
    QTest::addColumn<int>("presetCount");
    QTest::newRow("space_reverb") << 8;
    QTest::newRow("space_echo") << 8;
    QTest::newRow("space_slapback") << 0;
}

void AudioSpaceTest::shippedManifests()
{
    QFETCH(int, presetCount);
    QFile file(QStringLiteral(DRIFT_TEST_AUDIO_EFFECTS_DIR "/%1/audio-effect.json").arg(QLatin1String(QTest::currentDataTag())));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray json = file.readAll();
    const Graph graph(dg_create(json.constData(), 48000));
    QVERIFY2(graph, dg_last_error());
    const Stereo plain = run(graph.get(), noise(48000, 24000));
    QVERIFY(finite(plain) && peak(plain, 24000, 48000) > 0.001f);

    const QJsonObject manifest = QJsonDocument::fromJson(json).object();
    const QJsonArray parameters = manifest.value("parameters").toArray();
    const QJsonArray presets = manifest.value("presets").toArray();
    QCOMPARE(presets.size(), presetCount);
    for (const QJsonValue &preset : presets) {
        const QJsonObject values = preset.toObject().value("values").toObject();
        QCOMPARE(values.size(), parameters.size());
        for (const QJsonValue &v : parameters) {
            const QJsonObject p = v.toObject();
            const QString id = p.value("identifier").toString();
            QVERIFY2(values.contains(id), qPrintable(id));
            QVERIFY2(values.value(id).isDouble(), qPrintable(id)); // the catalog reads numbers only, switches too
            const double value = values.value(id).toDouble();
            QVERIFY2(value >= p.value("minValue").toDouble(0.0) && value <= p.value("maxValue").toDouble(1.0), qPrintable(id));
            dg_set_param(graph.get(), dg_param_index(graph.get(), id.toUtf8().constData()), float(value));
        }
        dg_reset(graph.get(), 0);
        const Stereo out = run(graph.get(), noise(48000 * 4, 24000));
        QVERIFY(finite(out));
        QVERIFY(peak(out, 24000, out.size()) > 0.001f && peak(out, 0, out.size()) < 2.5f);
    }
}

// Printed for the record; timing is no pass criterion on a shared machine.
void AudioSpaceTest::cost()
{
    const Stereo in = noise(48000 * 10, 48000 * 10);
    for (const auto &[type, knobs] : {std::pair{"reverb", QJsonObject{}}, {"space", QJsonObject{}}, {"delay", QJsonObject{}}, {"delay", kFullDelay}}) {
        const Graph graph = pedal(type, knobs);
        QElapsedTimer timer;
        timer.start();
        run(graph.get(), in);
        qInfo("%s%s: %.2f%% of one core at 48 kHz", type, knobs.isEmpty() ? "" : " (all on)", double(timer.nsecsElapsed()) / 1e8);
    }
}

QTEST_APPLESS_MAIN(AudioSpaceTest)
#include "tst_audiospace.moc"
