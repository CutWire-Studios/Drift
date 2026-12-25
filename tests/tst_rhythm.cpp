#include <QtTest>

#include <QDir>
#include <QElapsedTimer>
#include <QFile>

#include "engine/audio/analysis/RhythmAnalysis.h"
#include "engine/ml/audio/BeatThis.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <random>
#include <tuple>
#include <vector>

using drift::RhythmAnalysis;
using drift::RhythmMap;

class RhythmTest : public QObject
{
    Q_OBJECT

private slots:
    void quietSwungLofiHasEvenBeats();
    void detectsClickTrackTempo();
    void resistsHalfTimeOnAlternatingBeats();
    void ignoresSilence();
    void beatsDoNotDependOnLevel();
    void tripletFeelKeepsTheBeatTempo();
    void followsTempoChange();
    void findsDownbeatsInFourFour();
    void detectsTripleMeter();
    void noSteadyBeatIsNotRhythmic_data();
    void noSteadyBeatIsNotRhythmic();
    void findsSectionChange();
    void findsDrop();
    void separatesDrumBands();
    void salienceFollowsMetre();
    void externalActivationDrivesTracker();
    void hitSourceDrivesHitsAndOnsets();
    void threeMinutesAnalyseQuickly();
    void beatThisFilterbankMatchesTorchaudio();
    void beatThisLogMelMatchesReference();
    void beatThisChunksMatchSplitPiece();
    void beatThisTracksGrooves();
};

namespace {

constexpr int kRate = 22050;
constexpr double kTwoPi = 6.283185307179586;

// Small drum-machine synth: enough spectral shape that kick, snare and hat land in different bands,
// as they do in real mixes.
struct Synth
{
    std::vector<float> pcm;
    std::mt19937 rng{2024};
    std::uniform_real_distribution<float> uni{-1.0f, 1.0f};

    explicit Synth(double seconds) : pcm(size_t(seconds * kRate), 0.0f) {}

    double seconds() const { return double(pcm.size()) / kRate; }

    void kick(double at, float gain)
    {
        const int start = int(at * kRate);
        double phase = 0.0;
        for (int i = 0; i < kRate * 3 / 10 && start + i < int(pcm.size()); ++i) {
            const double t = double(i) / kRate;
            phase += kTwoPi * (45.0 + 110.0 * std::exp(-t / 0.03)) / kRate;
            pcm[size_t(start + i)] += gain * float(std::sin(phase) * std::exp(-t / 0.12));
        }
    }

    void snare(double at, float gain)
    {
        const int start = int(at * kRate);
        for (int i = 0; i < kRate / 5 && start + i < int(pcm.size()); ++i) {
            const double t = double(i) / kRate;
            const double body = std::sin(kTwoPi * 190.0 * t) * std::exp(-t / 0.04);
            pcm[size_t(start + i)] += gain * float(0.6 * uni(rng) * std::exp(-t / 0.06) + 0.5 * body);
        }
    }

    void hat(double at, float gain)
    {
        const int start = int(at * kRate);
        float prev = 0.0f;
        for (int i = 0; i < kRate / 20 && start + i < int(pcm.size()); ++i) {
            const float n = uni(rng);
            pcm[size_t(start + i)] += gain * (n - prev) * 0.5f * float(std::exp(-double(i) / (kRate * 0.012)));
            prev = n;
        }
    }

    // Broadband noise burst, the classic click-track fixture.
    void click(double at, float gain)
    {
        const int start = int(at * kRate);
        for (int i = 0; i < kRate / 20 && start + i < int(pcm.size()); ++i)
            pcm[size_t(start + i)] += gain * uni(rng) * float(std::exp(-i / (kRate * 0.01)));
    }

    // Sustained tones with a soft attack: harmonic content that changes but carries no transient.
    void chord(double at, double length, const std::vector<double> &hz, float gain)
    {
        const int start = int(at * kRate);
        const int count = int(length * kRate);
        for (int i = 0; i < count && start + i < int(pcm.size()); ++i) {
            const double t = double(i) / kRate;
            const double env = std::min(1.0, t / 0.15) * std::min(1.0, (length - t) / 0.1);
            double v = 0.0;
            for (double f : hz)
                v += std::sin(kTwoPi * f * t);
            pcm[size_t(start + i)] += gain * float(env * v / double(hz.size()));
        }
    }

    void noise(float gain)
    {
        for (float &s : pcm)
            s += gain * uni(rng);
    }

    void normalizePeak(double dbfs)
    {
        float peak = 0.0f;
        for (float s : pcm)
            peak = std::max(peak, std::abs(s));
        const float scale = float(std::pow(10.0, dbfs / 20.0)) / std::max(peak, 1e-9f);
        for (float &s : pcm)
            s *= scale;
    }
};

const std::vector<std::vector<double>> kProgressionA = {
    {220.0, 261.6, 329.6}, {196.0, 246.9, 293.7}, {174.6, 220.0, 261.6}, {164.8, 207.7, 246.9}};
const std::vector<std::vector<double>> kProgressionB = {
    {293.7, 370.0, 440.0}, {329.6, 415.3, 493.9}, {277.2, 349.2, 415.3}, {311.1, 392.0, 466.2}};

// A straight 4/4 groove: kick on 1 and 3, snare on 2 and 4, eighth-note hats, a chord per bar.
void straightBar(Synth &s, double t0, double period, int bar, bool drums = true,
                 const std::vector<std::vector<double>> &chords = kProgressionA)
{
    s.chord(t0, 4 * period, chords[size_t(bar) % chords.size()], 0.2f);
    if (!drums)
        return;
    s.kick(t0, 1.0f);
    s.kick(t0 + 2 * period, 0.8f);
    s.snare(t0 + period, 0.6f);
    s.snare(t0 + 3 * period, 0.6f);
    for (int e = 0; e < 8; ++e)
        s.hat(t0 + e * period / 2, e % 2 ? 0.12f : 0.2f);
}

std::vector<double> straightGroove(Synth &s, double bpm, double from = 0.0)
{
    const double period = 60.0 / bpm;
    std::vector<double> truth;
    for (int bar = 0; from + (bar + 1) * 4 * period <= s.seconds(); ++bar) {
        const double t0 = from + bar * 4 * period;
        straightBar(s, t0, period, bar);
        for (int b = 0; b < 4; ++b)
            truth.push_back(t0 + b * period);
    }
    return truth;
}

// The #723 pattern: a swung boom-bap bar with kicks on 1 and on the swung "and" of 2 and 3,
// laid-back snares on 2 and 4, swung hats, a chord bed and humanised timing.
std::vector<double> lofiGroove(Synth &s, double bpm)
{
    const double period = 60.0 / bpm;
    const double swing = 2.0 / 3.0;
    std::vector<double> truth;
    std::normal_distribution<double> human(0.0, 0.006);
    for (int bar = 0; bar * 4 * period < s.seconds() - 4 * period; ++bar) {
        const double t0 = bar * 4 * period;
        s.chord(t0, 4 * period, kProgressionA[size_t(bar % 4)], 0.25f);
        for (int b = 0; b < 4; ++b)
            truth.push_back(t0 + b * period);
        s.kick(t0 + human(s.rng), 1.0f);
        s.kick(t0 + (1.0 + swing) * period + human(s.rng), 0.9f);
        s.kick(t0 + (2.0 + swing) * period + human(s.rng), 1.0f);
        s.snare(t0 + 1.0 * period + 0.015 + human(s.rng), 0.55f);
        s.snare(t0 + 3.0 * period + 0.015 + human(s.rng), 0.55f);
        for (int b = 0; b < 4; ++b) {
            s.hat(t0 + b * period + human(s.rng), 0.18f);
            s.hat(t0 + (b + swing) * period + human(s.rng), 0.28f);
        }
    }
    return truth;
}

RhythmMap analyze(const std::vector<float> &pcm, double startSeconds = 0.0)
{
    return RhythmAnalysis::analyze({.mono = pcm.data(), .frameCount = int(pcm.size()), .sampleRate = kRate,
                                    .startSeconds = startSeconds});
}

struct IntervalStats
{
    double median = 0.0;
    double cv = 0.0;    // stddev / mean
    double worst = 0.0; // largest |interval - median| / median
};

IntervalStats intervalStats(const QList<double> &beats)
{
    IntervalStats s;
    if (beats.size() < 3)
        return s;
    std::vector<double> d;
    for (qsizetype i = 1; i < beats.size(); ++i)
        d.push_back(beats[i] - beats[i - 1]);
    std::vector<double> sorted = d;
    std::sort(sorted.begin(), sorted.end());
    s.median = sorted[sorted.size() / 2];
    const double mean = std::accumulate(d.begin(), d.end(), 0.0) / double(d.size());
    double var = 0.0;
    for (double v : d) {
        var += (v - mean) * (v - mean);
        s.worst = std::max(s.worst, std::abs(v - s.median) / s.median);
    }
    s.cv = std::sqrt(var / double(d.size())) / mean;
    return s;
}

int matchedWithin(const std::vector<double> &truth, const QList<double> &found, double tolerance)
{
    int matched = 0;
    for (double t : truth) {
        for (double b : found) {
            if (std::abs(b - t) < tolerance) {
                ++matched;
                break;
            }
        }
    }
    return matched;
}

QList<double> downbeatTimes(const RhythmMap &m)
{
    QList<double> out;
    for (const drift::RhythmBeat &b : m.beats) {
        if (b.isDownbeat())
            out.append(b.seconds);
    }
    return out;
}

} // namespace

// Issue #723: a quiet lo-fi track at 108-110 BPM came back with beats alternating 0.57 s / 0.475 s.
// The pulse is steady, so the beats must be too.
void RhythmTest::quietSwungLofiHasEvenBeats()
{
    constexpr double kBpm = 109.0;
    Synth s(40.0);
    const std::vector<double> truth = lofiGroove(s, kBpm);
    s.noise(0.01f);
    s.normalizePeak(-30.0);

    const RhythmMap a = analyze(s.pcm);
    const QList<double> beats = a.beatTimes();
    const IntervalStats st = intervalStats(beats);
    const int matched = matchedWithin(truth, beats, 0.04);
    qInfo("bpm %.2f, confidence %.3f, %lld beats, interval median %.4f cv %.4f worst %.3f, %d/%zu within 40 ms",
          a.bpm, a.confidence, beats.size(), st.median, st.cv, st.worst, matched, truth.size());
    QVERIFY(a.rhythmic);
    QVERIFY2(std::abs(a.bpm - kBpm) < kBpm * 0.02, qPrintable(QStringLiteral("bpm %1").arg(a.bpm)));
    QVERIFY2(st.cv < 0.03, qPrintable(QStringLiteral("interval cv %1").arg(st.cv)));
    QVERIFY2(st.worst < 0.08, qPrintable(QStringLiteral("worst interval off by %1").arg(st.worst)));
    QVERIFY2(matched >= int(truth.size()) * 9 / 10,
             qPrintable(QStringLiteral("%1 of %2 beats within 40 ms").arg(matched).arg(truth.size())));
}

void RhythmTest::detectsClickTrackTempo()
{
    constexpr double kPeriod = 0.5; // 120 BPM
    constexpr int kClicks = 20;
    Synth s(kPeriod * kClicks);
    for (int c = 0; c < kClicks; ++c)
        s.click(c * kPeriod, 1.0f);

    const RhythmMap a = analyze(s.pcm);
    QVERIFY2(std::abs(a.bpm - 120.0) < 2.0, qPrintable(QStringLiteral("bpm %1").arg(a.bpm)));
    QVERIFY2(a.confidence > 0.5, qPrintable(QStringLiteral("confidence %1").arg(a.confidence)));
    // Including the click at sample 0: flux only sees it because the analysis pads the front.
    QCOMPARE(a.onsets.size(), kClicks);
    for (int i = 0; i < a.onsets.size(); ++i) {
        QVERIFY2(std::abs(a.onsets[i].seconds - i * kPeriod) < 0.025,
                 qPrintable(QStringLiteral("onset %1 at %2").arg(i).arg(a.onsets[i].seconds)));
    }
    // The grid must line up with the clicks, not merely have the right spacing.
    QVERIFY(!a.beats.isEmpty());
    for (const drift::RhythmBeat &b : a.beats) {
        const double offset = std::fmod(b.seconds + kPeriod / 2, kPeriod) - kPeriod / 2;
        QVERIFY2(std::abs(offset) < 0.02, qPrintable(QStringLiteral("beat at %1").arg(b.seconds)));
    }
    // Times are absolute: the same PCM offset into the timeline shifts everything.
    const RhythmMap shifted = analyze(s.pcm, 7.5);
    QVERIFY(std::abs(shifted.onsets.first().seconds - 7.5) < 0.025);
    QVERIFY(std::abs(shifted.beats.first().seconds - a.beats.first().seconds - 7.5) < 1e-6);
}

// Real music alternates strong and weak beats, and the lag between two strong beats correlates
// better than the lag between adjacent ones, which used to make the detector report 60 BPM here.
void RhythmTest::resistsHalfTimeOnAlternatingBeats()
{
    constexpr double kPeriod = 0.5;
    constexpr int kClicks = 40;
    Synth s(kPeriod * kClicks);
    for (int c = 0; c < kClicks; ++c)
        s.click(c * kPeriod, c % 2 == 0 ? 1.0f : 0.2f);

    const RhythmMap a = analyze(s.pcm);
    QVERIFY2(std::abs(a.bpm - 120.0) < 3.0, qPrintable(QStringLiteral("bpm %1").arg(a.bpm)));
    std::vector<double> truth;
    for (int c = 0; c < kClicks; ++c)
        truth.push_back(c * kPeriod);
    QVERIFY(matchedWithin(truth, a.beatTimes(), 0.03) > kClicks * 3 / 4);
}

void RhythmTest::ignoresSilence()
{
    const std::vector<float> silence(kRate * 5, 0.0f);
    const RhythmMap a = analyze(silence);
    QVERIFY(a.onsets.isEmpty());
    QVERIFY(!a.rhythmic);
    QCOMPARE(a.bpm, 0.0);
    QVERIFY(a.beats.isEmpty());

    // Too short to say anything about tempo, even with content.
    std::vector<float> blip(kRate, 0.0f);
    for (int i = 0; i < kRate / 40; ++i)
        blip[size_t(i + 1000)] = 0.8f;
    const RhythmMap b = analyze(blip);
    QCOMPARE(b.bpm, 0.0);
    QVERIFY(!b.rhythmic);
}

// The envelope is measured against the signal's own peak, so the same music at -40 dBFS and at
// 0 dBFS must give the same grid.
void RhythmTest::beatsDoNotDependOnLevel()
{
    Synth s(30.0);
    lofiGroove(s, 96.0);
    s.noise(0.005f);
    s.normalizePeak(0.0);
    const RhythmMap loud = analyze(s.pcm);
    s.normalizePeak(-40.0);
    const RhythmMap quiet = analyze(s.pcm);
    QVERIFY(loud.rhythmic);
    QCOMPARE(quiet.beats.size(), loud.beats.size());
    for (qsizetype i = 0; i < loud.beats.size(); ++i)
        QVERIFY(std::abs(quiet.beats[i].seconds - loud.beats[i].seconds) < 0.002);
    QCOMPARE(quiet.onsets.size(), loud.onsets.size());
}

// Triplet hats put strong autocorrelation at 1/3 and 2/3 of the beat. The comb must still pick
// the beat, not 3/2 or 2/3 of it.
void RhythmTest::tripletFeelKeepsTheBeatTempo()
{
    constexpr double kBpm = 100.0;
    const double period = 60.0 / kBpm;
    Synth s(30.0);
    std::vector<double> truth;
    for (int bar = 0; (bar + 1) * 4 * period <= s.seconds(); ++bar) {
        const double t0 = bar * 4 * period;
        s.chord(t0, 4 * period, kProgressionA[size_t(bar % 4)], 0.2f);
        s.kick(t0, 1.0f);
        s.kick(t0 + 2 * period, 0.8f);
        s.snare(t0 + period, 0.6f);
        s.snare(t0 + 3 * period, 0.6f);
        for (int t = 0; t < 12; ++t)
            s.hat(t0 + t * period / 3.0, t % 3 == 0 ? 0.25f : 0.18f);
        for (int b = 0; b < 4; ++b)
            truth.push_back(t0 + b * period);
    }
    const RhythmMap a = analyze(s.pcm);
    QVERIFY2(std::abs(a.bpm - kBpm) < 2.0, qPrintable(QStringLiteral("bpm %1").arg(a.bpm)));
    QVERIFY(matchedWithin(truth, a.beatTimes(), 0.04) >= int(truth.size()) * 9 / 10);
}

// A band that speeds up from 100 to 120 BPM over a minute.
void RhythmTest::followsTempoChange()
{
    Synth s(60.0);
    std::vector<double> truth;
    double t = 0.0;
    int beat = 0;
    while (t < s.seconds() - 1.0) {
        const double bpm = 100.0 + 20.0 * t / s.seconds();
        const double period = 60.0 / bpm;
        truth.push_back(t);
        if (beat % 2 == 0)
            s.kick(t, 1.0f);
        else
            s.snare(t, 0.6f);
        s.hat(t, 0.2f);
        s.hat(t + period / 2, 0.12f);
        t += period;
        ++beat;
    }
    const RhythmMap a = analyze(s.pcm);
    const int matched = matchedWithin(truth, a.beatTimes(), 0.04);
    qInfo("tempo ramp: %d/%zu beats within 40 ms, bpm %.1f, confidence %.3f", matched, truth.size(), a.bpm, a.confidence);
    QVERIFY2(matched >= int(truth.size()) * 9 / 10,
             qPrintable(QStringLiteral("%1 of %2 beats").arg(matched).arg(truth.size())));
}

void RhythmTest::findsDownbeatsInFourFour()
{
    Synth s(40.0);
    // Start half a bar in, so the first detected beat is not the downbeat.
    const double period = 60.0 / 112.0;
    const std::vector<double> truth = straightGroove(s, 112.0, 2 * period);
    // Two pickup beats.
    s.snare(0.0, 0.5f);
    s.snare(period, 0.5f);
    const RhythmMap a = analyze(s.pcm);
    QCOMPARE(a.beatsPerBar, 4);
    std::vector<double> bars;
    for (size_t i = 0; i < truth.size(); i += 4)
        bars.push_back(truth[i]);
    const QList<double> downbeats = downbeatTimes(a);
    const int matched = matchedWithin(bars, downbeats, 0.04);
    QVERIFY2(matched >= int(bars.size()) * 9 / 10, qPrintable(QStringLiteral("%1 of %2 downbeats").arg(matched).arg(bars.size())));
    QVERIFY(downbeats.size() <= qsizetype(bars.size()) + 1);
}

// Waltz: kick on 1, snares on 2 and 3, a new chord every bar.
void RhythmTest::detectsTripleMeter()
{
    constexpr double kBpm = 140.0;
    const double period = 60.0 / kBpm;
    Synth s(40.0);
    std::vector<double> bars;
    for (int bar = 0; (bar + 1) * 3 * period <= s.seconds(); ++bar) {
        const double t0 = bar * 3 * period;
        bars.push_back(t0);
        s.chord(t0, 3 * period, kProgressionA[size_t(bar % 4)], 0.25f);
        s.kick(t0, 1.0f);
        s.snare(t0 + period, 0.4f);
        s.snare(t0 + 2 * period, 0.4f);
        for (int b = 0; b < 3; ++b)
            s.hat(t0 + b * period, 0.15f);
    }
    const RhythmMap a = analyze(s.pcm);
    QVERIFY2(std::abs(a.bpm - kBpm) < 3.0, qPrintable(QStringLiteral("bpm %1").arg(a.bpm)));
    QCOMPARE(a.beatsPerBar, 3);
    const int matched = matchedWithin(bars, downbeatTimes(a), 0.04);
    QVERIFY2(matched >= int(bars.size()) * 8 / 10, qPrintable(QStringLiteral("%1 of %2 downbeats").arg(matched).arg(bars.size())));
}

void RhythmTest::noSteadyBeatIsNotRhythmic_data()
{
    QTest::addColumn<int>("kind");
    QTest::newRow("random hits") << 0;
    QTest::newRow("pad and noise") << 1;
    QTest::newRow("speech-like bursts") << 2;
}

void RhythmTest::noSteadyBeatIsNotRhythmic()
{
    QFETCH(int, kind);
    Synth s(30.0);
    std::exponential_distribution<double> gap(kind == 2 ? 4.0 : 2.5);
    if (kind == 1) {
        for (int i = 0; i < 6; ++i)
            s.chord(i * 5.0, 5.5, kProgressionA[size_t(i % 4)], 0.3f);
        s.noise(0.05f);
    } else {
        for (double t = 0.1; t < s.seconds() - 0.5; t += 0.08 + gap(s.rng)) {
            if (kind == 0) {
                s.click(t, 0.5f + 0.5f * std::abs(s.uni(s.rng)));
            } else {
                // A syllable: a short voiced tone with a pitch that wanders.
                const double hz = 120.0 + 60.0 * std::abs(s.uni(s.rng));
                s.chord(t, 0.08 + 0.15 * std::abs(s.uni(s.rng)), {hz, hz * 2, hz * 3}, 0.4f);
            }
        }
        s.noise(0.01f);
    }
    const RhythmMap a = analyze(s.pcm);
    qInfo("confidence %.3f, %lld beats", a.confidence, a.beats.size());
    QVERIFY(!a.rhythmic);
    QVERIFY(a.beats.isEmpty());
    QCOMPARE(a.bpm, 0.0);
    QVERIFY(!a.energy.isEmpty());
    if (kind == 0)
        QVERIFY(!a.onsets.isEmpty());
}

// Two contrasting halves: chords A with a light groove, then a different key with the full kit.
void RhythmTest::findsSectionChange()
{
    constexpr double kBpm = 120.0;
    const double period = 60.0 / kBpm;
    Synth s(64.0);
    const double change = 16 * 4 * period; // 32 s
    for (int bar = 0; (bar + 1) * 4 * period <= s.seconds(); ++bar) {
        const double t0 = bar * 4 * period;
        if (t0 < change) {
            s.chord(t0, 4 * period, kProgressionA[size_t(bar % 4)], 0.3f);
            s.kick(t0, 0.6f);
            for (int b = 0; b < 4; ++b)
                s.hat(t0 + b * period, 0.15f);
        } else {
            straightBar(s, t0, period, bar, true, kProgressionB);
        }
    }
    const RhythmMap a = analyze(s.pcm);
    QVERIFY(a.rhythmic);
    QVERIFY(a.sections.size() >= 2);
    const auto it = std::min_element(a.sections.cbegin() + 1, a.sections.cend(),
                                     [&](const auto &x, const auto &y) {
                                         return std::abs(x.startSeconds - change) < std::abs(y.startSeconds - change);
                                     });
    qInfo("%lld sections, nearest boundary %.2f s (expected %.2f)", a.sections.size(), it->startSeconds, change);
    QVERIFY2(std::abs(it->startSeconds - change) < 4 * period + 0.05,
             qPrintable(QStringLiteral("boundary at %1").arg(it->startSeconds)));
    QVERIFY(a.sections.first().group != it->group);
    // Boundaries land on downbeats.
    for (qsizetype i = 1; i < a.sections.size(); ++i) {
        const double at = a.sections[i].startSeconds;
        QVERIFY(std::any_of(a.beats.cbegin(), a.beats.cend(),
                            [&](const drift::RhythmBeat &b) { return b.isDownbeat() && std::abs(b.seconds - at) < 1e-6; }));
    }
    // The fuller second half carries more energy.
    QVERIFY(it->energy > a.sections.first().energy);
}

// Eight bars of hats and chords (the build), then kick and bass arrive on a downbeat.
void RhythmTest::findsDrop()
{
    constexpr double kBpm = 125.0;
    const double period = 60.0 / kBpm;
    Synth s(48.0);
    const double drop = 12 * 4 * period;
    for (int bar = 0; (bar + 1) * 4 * period <= s.seconds(); ++bar) {
        const double t0 = bar * 4 * period;
        const bool full = t0 >= drop - 1e-6;
        s.chord(t0, 4 * period, kProgressionA[size_t(bar % 4)], 0.2f);
        for (int e = 0; e < 8; ++e)
            s.hat(t0 + e * period / 2, 0.2f);
        s.snare(t0 + period, 0.4f);
        s.snare(t0 + 3 * period, 0.4f);
        if (full) {
            for (int b = 0; b < 4; ++b)
                s.kick(t0 + b * period, 1.0f);
            s.chord(t0, 4 * period, {55.0, 110.0}, 0.5f);
        }
    }
    const RhythmMap a = analyze(s.pcm);
    QVERIFY(a.rhythmic);
    qInfo("drops: %lld, first %.2f (expected %.2f)", a.drops.size(), a.drops.isEmpty() ? -1.0 : a.drops.first(), drop);
    QCOMPARE(a.drops.size(), 1);
    QVERIFY(std::abs(a.drops.first() - drop) < 0.05);
    const auto sec = std::find_if(a.sections.cbegin(), a.sections.cend(),
                                  [&](const drift::RhythmSection &x) { return std::abs(x.startSeconds - a.drops.first()) < 0.05; });
    QVERIFY(sec != a.sections.cend());
    QCOMPARE(sec->kind, drift::RhythmSectionKind::Drop);
}

void RhythmTest::separatesDrumBands()
{
    constexpr double kBpm = 100.0;
    const double period = 60.0 / kBpm;
    Synth s(20.0);
    std::vector<double> kicks, snares, hats;
    for (int bar = 0; (bar + 1) * 4 * period <= s.seconds(); ++bar) {
        const double t0 = bar * 4 * period;
        kicks.push_back(t0);
        kicks.push_back(t0 + 2.5 * period);
        snares.push_back(t0 + period);
        snares.push_back(t0 + 3 * period);
        for (int b = 0; b < 4; ++b)
            hats.push_back(t0 + b * period + period / 2);
    }
    for (double t : kicks)
        s.kick(t, 1.0f);
    for (double t : snares)
        s.snare(t, 0.6f);
    for (double t : hats)
        s.hat(t, 0.2f);
    s.normalizePeak(-6.0);
    const RhythmMap a = analyze(s.pcm);
    for (auto [band, truth, name] : {std::tuple{drift::RhythmHitBand::Kick, &kicks, "kick"},
                                     std::tuple{drift::RhythmHitBand::Snare, &snares, "snare"},
                                     std::tuple{drift::RhythmHitBand::Hat, &hats, "hat"}}) {
        QList<double> found;
        for (const drift::RhythmHit &h : a.hits) {
            if (h.band == band)
                found.append(h.seconds);
        }
        const int recall = matchedWithin(*truth, found, 0.03);
        std::vector<double> foundVec(found.cbegin(), found.cend());
        QList<double> truthList(truth->cbegin(), truth->cend());
        const int precision = matchedWithin(foundVec, truthList, 0.03);
        qInfo("%s: recall %d/%zu, precision %d/%lld", name, recall, truth->size(), precision, found.size());
        QVERIFY2(recall >= int(truth->size()) * 8 / 10, name);
        QVERIFY2(precision >= int(found.size()) * 8 / 10, name);
    }
}

void RhythmTest::salienceFollowsMetre()
{
    Synth s(40.0);
    straightGroove(s, 120.0);
    const RhythmMap a = analyze(s.pcm);
    QVERIFY(a.rhythmic);
    double down = 0.0, back = 0.0;
    int nDown = 0, nBack = 0;
    for (const drift::RhythmBeat &b : a.beats) {
        QVERIFY(b.salience >= 0.0f && b.salience <= 1.0f);
        if (b.isDownbeat()) {
            down += b.salience;
            ++nDown;
        } else if (b.beatInBar == 1 || b.beatInBar == 3) {
            back += b.salience;
            ++nBack;
        }
    }
    QVERIFY(nDown > 0 && nBack > 0);
    QVERIFY2(down / nDown > 1.5 * back / nBack, qPrintable(QStringLiteral("%1 vs %2").arg(down / nDown).arg(back / nBack)));
}

// Phase 3 feeds a Beat This! activation through the same tracker. Here the audio has no pulse at
// all, so every beat must come from the activation.
void RhythmTest::externalActivationDrivesTracker()
{
    constexpr double kFps = 50.0;
    constexpr double kBpm = 128.0;
    const double period = 60.0 / kBpm;
    Synth s(30.0);
    s.chord(0.0, 30.0, {220.0, 277.2, 329.6}, 0.3f);
    s.noise(0.02f);
    const int frames = int(30.0 * kFps);
    std::vector<float> beat(size_t(frames), 0.02f), downbeat(size_t(frames), 0.01f);
    std::vector<double> truth, bars;
    // Bar 0 starts on the second beat so the phase is not trivially index 0.
    for (int i = 0; i * period < 29.5; ++i) {
        const double t = i * period;
        truth.push_back(t);
        const bool isDown = (i - 1) % 4 == 0 && i >= 1;
        if (isDown)
            bars.push_back(t);
        for (int f = std::max(0, int(t * kFps) - 3); f < std::min(frames, int(t * kFps) + 4); ++f) {
            const double d = (f / kFps - t) * kFps;
            beat[size_t(f)] = std::max(beat[size_t(f)], float(std::exp(-0.5 * d * d)));
            if (isDown)
                downbeat[size_t(f)] = std::max(downbeat[size_t(f)], float(std::exp(-0.5 * d * d)));
        }
    }
    const RhythmMap a = RhythmAnalysis::analyze({.mono = s.pcm.data(),
                                                 .frameCount = int(s.pcm.size()),
                                                 .sampleRate = kRate,
                                                 .startSeconds = 0.0,
                                                 .beatActivation = beat.data(),
                                                 .downbeatActivation = downbeat.data(),
                                                 .activationFrames = frames,
                                                 .activationRate = kFps});
    QCOMPARE(a.source, drift::RhythmSource::BeatThis);
    QVERIFY(a.rhythmic);
    QVERIFY2(std::abs(a.bpm - kBpm) < 1.0, qPrintable(QStringLiteral("bpm %1").arg(a.bpm)));
    QVERIFY(matchedWithin(truth, a.beatTimes(), 0.01) >= int(truth.size()) - 2);
    QVERIFY(matchedWithin(bars, downbeatTimes(a), 0.01) >= int(bars.size()) - 1);
}

// A drum stem passed as the hit source supplies onsets and hits; the mix here is chords only.
void RhythmTest::hitSourceDrivesHitsAndOnsets()
{
    Synth mix(20.0);
    Synth drums(20.0);
    const std::vector<double> truth = straightGroove(drums, 110.0);
    for (int bar = 0; bar < 9; ++bar)
        mix.chord(bar * 4 * 60.0 / 110.0, 4 * 60.0 / 110.0, kProgressionA[size_t(bar % 4)], 0.3f);
    for (size_t i = 0; i < mix.pcm.size(); ++i)
        mix.pcm[i] += drums.pcm[i];
    const RhythmMap a = RhythmAnalysis::analyze({.mono = mix.pcm.data(),
                                                 .frameCount = int(mix.pcm.size()),
                                                 .sampleRate = kRate,
                                                 .startSeconds = 0.0,
                                                 .hitSource = drums.pcm.data()});
    QVERIFY(!a.hits.isEmpty());
    QList<double> onsetTimes;
    for (const drift::RhythmOnset &o : a.onsets)
        onsetTimes.append(o.seconds);
    QVERIFY(matchedWithin(truth, onsetTimes, 0.03) >= int(truth.size()) * 9 / 10);
}

void RhythmTest::threeMinutesAnalyseQuickly()
{
    Synth s(180.0);
    lofiGroove(s, 104.0);
    s.noise(0.01f);
    QElapsedTimer timer;
    timer.start();
    const RhythmMap a = analyze(s.pcm);
    const qint64 ms = timer.elapsed();
    qInfo("3-minute analysis: %lld ms, %lld beats, %lld hits, %lld sections", ms, a.beats.size(), a.hits.size(),
          a.sections.size());
    QVERIFY(a.rhythmic);
    // Generous: Debug builds run the DSP loops unoptimised.
    QVERIFY2(ms < 15000, qPrintable(QStringLiteral("%1 ms").arg(ms)));
}

// Entries of torchaudio's MelScale.fb for Beat This! (melscale_fbanks(513, 30, 11000, 128, 22050,
// norm=None, mel_scale="slaney")), read from the mel-filterbank.bin the ONNX export ships, which is
// that tensor written verbatim. The band edges are the bins where each band is non-zero.
void RhythmTest::beatThisFilterbankMatchesTorchaudio()
{
    using drift::BeatThis;
    const std::vector<float> &fb = BeatThis::melFilterbank();
    QCOMPARE(fb.size(), size_t(513 * BeatThis::kMels));
    struct Entry
    {
        int mel, first, last, bin;
        float weight;
    };
    const Entry entries[] = {{0, 2, 3, 3, 0.64548779f},
                             {10, 14, 15, 15, 0.52965623f},
                             {40, 49, 51, 50, 0.77539235f},
                             {90, 183, 192, 188, 0.94684732f},
                             {127, 485, 510, 498, 0.96669310f}};
    for (const Entry &e : entries) {
        const auto at = [&](int bin) { return fb[size_t(bin) * BeatThis::kMels + size_t(e.mel)]; };
        QVERIFY2(std::abs(at(e.bin) - e.weight) < 2e-5f, qPrintable(QStringLiteral("mel %1: %2").arg(e.mel).arg(at(e.bin))));
        QCOMPARE(at(e.first - 1), 0.0f);
        QVERIFY(at(e.first) > 0.0f);
        QVERIFY(at(e.last) > 0.0f);
        QCOMPARE(at(e.last + 1), 0.0f);
    }

    // The whole tensor, when the model is installed for the integration test.
    const QString dir = qEnvironmentVariable("DRIFT_BEAT_THIS_MODEL_DIR");
    QFile shipped(QDir(dir).filePath(QStringLiteral("mel-filterbank.bin")));
    if (dir.isEmpty() || !shipped.open(QIODevice::ReadOnly))
        return;
    const QByteArray raw = shipped.readAll();
    QCOMPARE(raw.size(), qsizetype(fb.size() * sizeof(float)));
    const auto *ref = reinterpret_cast<const float *>(raw.constData());
    float worst = 0.0f;
    for (size_t i = 0; i < fb.size(); ++i)
        worst = std::max(worst, std::abs(fb[i] - ref[i]));
    qInfo("filterbank vs mel-filterbank.bin: max abs difference %g", double(worst));
    QVERIFY(worst < 2e-5f);
}

// Values from an independent implementation of LogMelSpect (a direct DFT in double precision with
// torch's reflect padding and the shipped filterbank): frames 0 and 50 exercise the reflected
// edges, and 22173 samples make 22173 // 441 + 1 = 51 frames.
void RhythmTest::beatThisLogMelMatchesReference()
{
    using drift::BeatThis;
    constexpr int kLength = kRate + 123;
    std::vector<float> pcm(static_cast<size_t>(kLength));
    for (int n = 0; n < kLength; ++n) {
        const double t = double(n) / kRate;
        const double env = 0.2 + 0.8 * n / kLength;
        pcm[size_t(n)] = float(env * (0.5 * std::sin(kTwoPi * 440.0 * t) + 0.25 * std::sin(kTwoPi * 3000.0 * t)
                                      + 0.05 * std::sin(kTwoPi * 7000.5 * t)));
    }
    const std::vector<float> mel = BeatThis::logMel(pcm.data(), kLength);
    QCOMPARE(BeatThis::frameCount(kLength), 51);
    QCOMPARE(mel.size(), size_t(51 * BeatThis::kMels));

    const int bands[] = {0, 10, 40, 80, 127};
    const std::pair<int, std::array<double, 5>> rows[] = {
        {0, {4.156279, 4.810672, 2.103736, 5.473179, 2.960987}},
        {1, {1.354727, 1.887254, 0.299174, 2.847144, 0.618038}},
        {25, {0.077671, 1.671829, 0.037521, 3.481208, 0.000098}},
        {50, {5.511991, 6.176575, 3.495254, 6.750434, 3.719255}},
    };
    for (const auto &[frame, expected] : rows) {
        for (size_t i = 0; i < 5; ++i) {
            const float got = mel[size_t(frame) * BeatThis::kMels + size_t(bands[i])];
            QVERIFY2(std::abs(got - expected[i]) < 1e-3,
                     qPrintable(QStringLiteral("frame %1 band %2: %3, want %4").arg(frame).arg(bands[i]).arg(got).arg(expected[i])));
        }
    }
    // Reflect padding needs more than half a window of signal.
    QVERIFY(BeatThis::logMel(pcm.data(), 512).empty());
}

// np.arange(-6, frames - 6, 1488), the last start moved to frames - 1494 when the piece is longer
// than one window's kept span.
void RhythmTest::beatThisChunksMatchSplitPiece()
{
    using drift::BeatThis;
    QCOMPARE(BeatThis::chunkStarts(51), std::vector<int>({-6}));
    QCOMPARE(BeatThis::chunkStarts(1488), std::vector<int>({-6}));
    QCOMPARE(BeatThis::chunkStarts(1490), std::vector<int>({-6, -4}));
    QCOMPARE(BeatThis::chunkStarts(3000), std::vector<int>({-6, 1482, 1506}));
    QCOMPARE(BeatThis::chunkStarts(9000), std::vector<int>({-6, 1482, 2970, 4458, 5946, 7434, 7506}));
}

// The model end to end against the DSP tracker, on grooves with known beats. Needs the addon:
// DRIFT_BEAT_THIS_MODEL_DIR at a directory holding beat_this.onnx (and an ONNX Runtime the app can
// find, e.g. DRIFT_ONNXRUNTIME_DIR).
void RhythmTest::beatThisTracksGrooves()
{
    using drift::BeatThis;
    if (qEnvironmentVariableIsEmpty("DRIFT_BEAT_THIS_MODEL_DIR"))
        QSKIP("set DRIFT_BEAT_THIS_MODEL_DIR to run the Beat This! model");
    BeatThis &model = BeatThis::instance();
    QVERIFY2(model.available(), qPrintable(model.lastError()));

    struct Case
    {
        const char *name;
        Synth synth;
        std::vector<double> beats;
        std::vector<double> bars;
        double bpm;
    };
    std::vector<Case> cases;
    {
        // Longer than one 30 s window, so the seams between windows are crossed.
        Case c{"straight 120 bpm, 70 s", Synth(70.0), {}, {}, 120.0};
        c.beats = straightGroove(c.synth, c.bpm);
        cases.push_back(std::move(c));
    }
    {
        Case c{"quiet swung lo-fi 109 bpm", Synth(40.0), {}, {}, 109.0};
        c.beats = lofiGroove(c.synth, c.bpm);
        c.synth.noise(0.01f);
        c.synth.normalizePeak(-30.0);
        cases.push_back(std::move(c));
    }

    for (Case &c : cases) {
        for (size_t i = 0; i < c.beats.size(); i += 4)
            c.bars.push_back(c.beats[i]);
        const std::vector<float> &pcm = c.synth.pcm;
        QElapsedTimer timer;
        timer.start();
        const drift::BeatThisActivation act = model.activations(pcm.data(), qint64(pcm.size()));
        const qint64 ms = timer.elapsed();
        QVERIFY2(!act.beat.empty(), qPrintable(model.lastError()));
        QCOMPARE(int(act.beat.size()), BeatThis::frameCount(qint64(pcm.size())));

        const RhythmMap ml = RhythmAnalysis::analyze({.mono = pcm.data(),
                                                      .frameCount = int(pcm.size()),
                                                      .sampleRate = kRate,
                                                      .startSeconds = 0.0,
                                                      .beatActivation = act.beat.data(),
                                                      .downbeatActivation = act.downbeat.data(),
                                                      .activationFrames = int(act.beat.size()),
                                                      .activationRate = BeatThis::kFps});
        const RhythmMap dsp = analyze(pcm);
        // The usual beat-tracking F-measure, at the usual 70 ms tolerance.
        const auto fMeasure = [](const std::vector<double> &truth, const QList<double> &found) {
            if (found.isEmpty())
                return 0.0;
            const std::vector<double> foundVec(found.begin(), found.end());
            const QList<double> truthList(truth.begin(), truth.end());
            const double recall = double(matchedWithin(truth, found, 0.07)) / double(truth.size());
            const double precision = double(matchedWithin(foundVec, truthList, 0.07)) / double(found.size());
            return recall + precision > 0.0 ? 2.0 * recall * precision / (recall + precision) : 0.0;
        };
        const double mlBeats = fMeasure(c.beats, ml.beatTimes()), dspBeats = fMeasure(c.beats, dsp.beatTimes());
        const double mlBars = fMeasure(c.bars, downbeatTimes(ml)), dspBars = fMeasure(c.bars, downbeatTimes(dsp));
        qInfo("%s: beat F %.3f (dsp %.3f), downbeat F %.3f (dsp %.3f), bpm %.2f (dsp %.2f), model %lld ms", c.name,
              mlBeats, dspBeats, mlBars, dspBars, ml.bpm, dsp.bpm, ms);

        QCOMPARE(ml.source, drift::RhythmSource::BeatThis);
        QVERIFY(ml.rhythmic);
        QVERIFY2(std::abs(ml.bpm - c.bpm) < c.bpm * 0.02, qPrintable(QStringLiteral("%1: bpm %2").arg(c.name).arg(ml.bpm)));
        QVERIFY2(mlBeats >= 0.9, qPrintable(QStringLiteral("%1: beat F %2").arg(c.name).arg(mlBeats)));
        QVERIFY2(mlBars >= 0.8, qPrintable(QStringLiteral("%1: downbeat F %2").arg(c.name).arg(mlBars)));
    }
}

QTEST_GUILESS_MAIN(RhythmTest)
#include "tst_rhythm.moc"
