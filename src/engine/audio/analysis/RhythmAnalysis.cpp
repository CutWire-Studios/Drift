#include "engine/audio/analysis/RhythmAnalysis.h"

#include "engine/audio/analysis/RealFft.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace drift {

namespace {

constexpr int kNFft = 1024;
constexpr int kHop = 256;
constexpr int kNBins = kNFft / 2 + 1;

// Flux is a difference against the previous frame, so a transient sitting at sample 0
// would produce none at all. Pad the front with a whole window of silence so the first
// real frame has something to differ from.
constexpr int kPadFrames = kNFft;
// Log flux jumps as soon as a transient enters the window, which is up to (kNFft - kHop) samples
// ahead of that window's nominal start. Reporting the window start would place every onset early
// by up to 35 ms.
constexpr int kDetectionLatency = kNFft - kHop;

// Mel front end. dB relative to the loudest bin of the whole signal with an 80 dB floor makes the
// envelope independent of playback level: a track mastered at -30 dBFS gives the same flux as the
// same track at 0 dBFS. Flux on raw magnitudes instead follows whichever bins are loudest (kick
// and bass) and, on quiet float audio where |X| << 1, has no log compression at all (#723).
constexpr int kMelBands = 64;
constexpr double kMelLowHz = 30.0;
constexpr double kMelHighHz = 11000.0;
constexpr double kFloorDb = 80.0;
constexpr double kDetrendSec = 1.0; // width of the moving average subtracted from the flux

// Harmony needs finer frequency resolution than onsets: 5.4 Hz bins at 22.05 kHz separate
// semitones down to ~100 Hz. Time resolution only has to resolve beats. Bins are summed as power,
// not magnitude, so sustained tones outweigh the broadband noise of hats and snares.
constexpr int kChromaFft = 4096;
constexpr int kChromaHop = 2048;
constexpr double kChromaLowHz = 55.0;
constexpr double kChromaHighHz = 2000.0;

// Peak picking.
constexpr double kMedianWindowSec = 0.15; // half-width of the adaptive threshold window
constexpr double kMedianScale = 1.6;      // threshold = median * scale + floor
constexpr double kThresholdFloor = 0.02;
constexpr double kRefractorySec = 0.05; // minimum gap between two onsets

// Tempo. Candidates are log-spaced 1% apart; a candidate period L scores the autocorrelation at
// L, 2L, 3L and 4L weighted 1, 1/2, 1/3, 1/4. Half and double tempo then both collect the
// multiples they share and the octave falls to the evidence the other one lacks, plus the prior.
constexpr double kMinBpm = 60.0;
constexpr double kMaxBpm = 200.0;
constexpr double kPreferredBpm = 120.0;
constexpr double kOctaveSigma = 0.9; // width of the log-normal tempo prior, in nats
constexpr double kTempoStep = 1.01;
constexpr int kCombHarmonics = 4;
// Local tempo: one comb per second over a 12 s window (long enough for 4 periods at 60 BPM),
// smoothed by Viterbi so a drifting live band is followed but octave flips cost too much.
constexpr double kTempoBlockSec = 1.0;
constexpr double kTempoWindowSec = 12.0;
constexpr double kTempoChangeCost = 30.0; // per squared log-tempo change between blocks
// Pulse clarity is the normalised comb score along the tempo path: 0.4 and up for a steady groove,
// below 0.08 for rain, speech or a pad.
constexpr double kMinPulseClarity = 0.1;
constexpr double kClearPulse = 0.4; // confidence 1 from here up

// Beat DP (Ellis 2007, "Beat Tracking by Dynamic Programming", after librosa.beat.beat_track).
// The local score is the envelope smoothed by a Gaussian of width period/32 normalised to unit
// sum, then scaled so a typical beat onset is about 1, which makes tightness independent of frame
// rate. librosa leaves the kernel unnormalised (sum = period * sqrt(2 pi) / 32: 1.8 at 43 fps and
// 110 BPM, 3.7 at 86 fps), so its default of 100 is worth about 55 here at 43 fps and only 27 at
// the 86 fps this analysis runs at. Swung and syncopated tracks need it stiffer than either, or the
// path hops onto off-beat kicks and the intervals alternate long/short (#723).
constexpr double kTightness = 120.0;

// A beat this weak relative to the median beat has nothing audible on it.
constexpr double kExtrapolatedRatio = 0.25;

// Meter: 3/4 must beat 4/4 clearly, because a wrong waltz grid is worse than a wrong 4/4 phase.
constexpr double kTripleMeterMargin = 1.25;

// Sections.
constexpr int kSectionKernelHalf = 16; // Foote kernel half width, in units (beats)
constexpr int kMinSectionBars = 4;
constexpr double kGridUnitSec = 0.5; // section unit when there are no beats
constexpr double kSameGroupSimilarity = 0.9;

// Drum bands, Hz.
constexpr double kKickLowHz = 30.0;
constexpr double kKickHighHz = 150.0;
constexpr double kSnareMidHighHz = 2000.0;
constexpr double kSnareHighHz = 8000.0;
constexpr double kHatLowHz = 5000.0;
constexpr double kHatHighHz = 11000.0;
constexpr double kHitMergeSec = 0.03;

// Drops.
constexpr double kDropJumpDb = 9.0;
constexpr int kDropMinGapBars = 8;

double hzToMel(double hz) { return 2595.0 * std::log10(1.0 + hz / 700.0); }
double melToHz(double mel) { return 700.0 * (std::pow(10.0, mel / 2595.0) - 1.0); }

std::vector<float> periodicHann(int n)
{
    std::vector<float> w(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
        w[static_cast<size_t>(i)] = static_cast<float>(0.5 * (1.0 - std::cos(2.0 * M_PI * i / n)));
    return w;
}

struct MelFilter
{
    int firstBin = 0;
    std::vector<float> weights;
    double centreHz = 0.0;
};

std::vector<MelFilter> melFilters(int sampleRate)
{
    const double high = std::min(kMelHighHz, sampleRate / 2.0);
    const double binHz = static_cast<double>(sampleRate) / kNFft;
    const double melLo = hzToMel(kMelLowHz);
    const double melHi = hzToMel(high);
    std::vector<MelFilter> filters(kMelBands);
    for (int m = 0; m < kMelBands; ++m) {
        const double lo = melToHz(melLo + (melHi - melLo) * m / (kMelBands + 1));
        const double mid = melToHz(melLo + (melHi - melLo) * (m + 1) / (kMelBands + 1));
        const double hi = melToHz(melLo + (melHi - melLo) * (m + 2) / (kMelBands + 1));
        MelFilter &f = filters[static_cast<size_t>(m)];
        f.centreHz = mid;
        const int first = static_cast<int>(std::ceil(lo / binHz));
        const int last = std::min(kNBins - 1, static_cast<int>(std::floor(hi / binHz)));
        f.firstBin = first;
        for (int k = first; k <= last; ++k) {
            const double hz = k * binHz;
            const double w = hz <= mid ? (hz - lo) / (mid - lo) : (hi - hz) / (hi - mid);
            f.weights.push_back(static_cast<float>(std::max(0.0, w)));
        }
        // The lowest bands are narrower than one FFT bin; give them the nearest bin rather than
        // nothing, or they would read as permanent silence.
        if (f.weights.empty() || *std::max_element(f.weights.begin(), f.weights.end()) <= 0.0f) {
            f.firstBin = std::clamp(static_cast<int>(std::lround(mid / binHz)), 0, kNBins - 1);
            f.weights.assign(1, 1.0f);
        }
    }
    return filters;
}

// Mel power spectrogram in dB relative to the signal's loudest band, floored kFloorDb below.
struct MelSpec
{
    int frames = 0;
    std::vector<float> db; // frames x kMelBands
    std::vector<double> centreHz;
    bool silent = true;

    const float *frame(int t) const { return db.data() + static_cast<size_t>(t) * kMelBands; }
};

MelSpec melSpectrogram(const std::vector<float> &padded, int sampleRate, RealFft &fft)
{
    MelSpec spec;
    const int frames = (static_cast<int>(padded.size()) - kNFft) / kHop + 1;
    if (frames <= 1)
        return spec;
    const std::vector<MelFilter> filters = melFilters(sampleRate);
    const std::vector<float> hann = periodicHann(kNFft);
    spec.frames = frames;
    spec.db.assign(static_cast<size_t>(frames) * kMelBands, 0.0f);
    for (const MelFilter &f : filters)
        spec.centreHz.push_back(f.centreHz);

    std::array<float, kNBins> power{};
    float peak = 0.0f;
    for (int t = 0; t < frames; ++t) {
        const float *src = padded.data() + static_cast<size_t>(t) * kHop;
        for (int i = 0; i < kNFft; ++i)
            fft.in()[i] = src[i] * hann[static_cast<size_t>(i)];
        fft.run();
        const float *out = fft.out();
        for (int k = 0; k < kNBins; ++k)
            power[static_cast<size_t>(k)] = out[2 * k] * out[2 * k] + out[2 * k + 1] * out[2 * k + 1];
        float *row = spec.db.data() + static_cast<size_t>(t) * kMelBands;
        for (int m = 0; m < kMelBands; ++m) {
            const MelFilter &f = filters[static_cast<size_t>(m)];
            float acc = 0.0f;
            for (size_t k = 0; k < f.weights.size(); ++k)
                acc += f.weights[k] * power[static_cast<size_t>(f.firstBin) + k];
            row[m] = acc;
            peak = std::max(peak, acc);
        }
    }
    if (peak <= 1e-20f)
        return spec;
    spec.silent = false;
    const float floor = peak * static_cast<float>(std::pow(10.0, -kFloorDb / 10.0));
    for (float &v : spec.db)
        v = 10.0f * std::log10(std::max(v, floor) / peak);
    return spec;
}

// Half-wave-rectified flux averaged over the bands whose centres lie in [loHz, hiHz).
std::vector<float> bandFlux(const MelSpec &spec, double loHz, double hiHz)
{
    std::vector<float> flux(static_cast<size_t>(spec.frames), 0.0f);
    int first = kMelBands;
    int last = -1;
    for (int m = 0; m < kMelBands; ++m) {
        const double hz = spec.centreHz[static_cast<size_t>(m)];
        if (hz >= loHz && hz < hiHz) {
            first = std::min(first, m);
            last = m;
        }
    }
    if (last < first)
        return flux;
    for (int t = 1; t < spec.frames; ++t) {
        const float *cur = spec.frame(t);
        const float *prev = spec.frame(t - 1);
        float acc = 0.0f;
        for (int m = first; m <= last; ++m)
            acc += std::max(0.0f, cur[m] - prev[m]);
        flux[static_cast<size_t>(t)] = acc / static_cast<float>(last - first + 1);
    }
    return flux;
}

// Rise of the summed level of the bands in [loHz, hiHz), in dB, counted only while that level is
// within kBandGateDb of the band's loud level. Per-band dB flux (bandFlux) is right for the beat
// envelope, but it is just as large for a snare's faint skirt in the kick band as for a kick, so
// telling drums apart needs the level of the whole band and a gate against leakage.
constexpr double kBandGateDb = 20.0;

std::vector<float> gatedBandFlux(const MelSpec &spec, double loHz, double hiHz)
{
    std::vector<float> flux(static_cast<size_t>(spec.frames), 0.0f);
    std::vector<double> level(static_cast<size_t>(spec.frames), -kFloorDb);
    bool any = false;
    for (int t = 0; t < spec.frames; ++t) {
        const float *row = spec.frame(t);
        double p = 0.0;
        for (int m = 0; m < kMelBands; ++m) {
            const double hz = spec.centreHz[static_cast<size_t>(m)];
            if (hz >= loHz && hz < hiHz) {
                p += std::pow(10.0, row[m] / 10.0);
                any = true;
            }
        }
        level[static_cast<size_t>(t)] = 10.0 * std::log10(std::max(p, std::pow(10.0, -kFloorDb / 10.0)));
    }
    if (!any)
        return flux;
    std::vector<double> sorted = level;
    const auto at = sorted.begin() + static_cast<std::ptrdiff_t>(0.95 * static_cast<double>(sorted.size() - 1));
    std::nth_element(sorted.begin(), at, sorted.end());
    const double gate = *at - kBandGateDb;
    for (size_t t = 1; t < level.size(); ++t) {
        if (level[t] > gate)
            flux[t] = static_cast<float>(std::max(0.0, level[t] - std::max(level[t - 1], gate)));
    }
    return flux;
}

// Centred moving average of `v` over `half` frames each side.
std::vector<float> movingAverage(const std::vector<float> &v, int half)
{
    const size_t n = v.size();
    std::vector<double> prefix(n + 1, 0.0);
    for (size_t i = 0; i < n; ++i)
        prefix[i + 1] = prefix[i] + v[i];
    std::vector<float> out(n);
    for (size_t i = 0; i < n; ++i) {
        const size_t lo = i > static_cast<size_t>(half) ? i - static_cast<size_t>(half) : 0;
        const size_t hi = std::min(n, i + static_cast<size_t>(half) + 1);
        out[i] = static_cast<float>((prefix[hi] - prefix[lo]) / static_cast<double>(hi - lo));
    }
    return out;
}

// Subtracting the local mean keeps a dense hi-hat passage from lifting the whole envelope, so
// beats stand out by contrast with their surroundings rather than by absolute flux.
void detrend(std::vector<float> &v, double fps)
{
    const std::vector<float> mean = movingAverage(v, std::max(1, static_cast<int>(kDetrendSec * fps / 2)));
    for (size_t i = 0; i < v.size(); ++i)
        v[i] = std::max(0.0f, v[i] - mean[i]);
}

// An envelope sampled at `fps`, frame 0 at `t0` seconds.
struct Envelope
{
    std::vector<float> v;
    double fps = 0.0;
    double t0 = 0.0;

    double seconds(double frame) const { return t0 + frame / fps; }
    int frameAt(double seconds) const
    {
        return std::clamp(static_cast<int>(std::lround((seconds - t0) * fps)), 0, static_cast<int>(v.size()) - 1);
    }
    float maxAround(double seconds, int radius) const
    {
        const int c = frameAt(seconds);
        float best = 0.0f;
        for (int i = std::max(0, c - radius); i <= std::min(static_cast<int>(v.size()) - 1, c + radius); ++i)
            best = std::max(best, v[static_cast<size_t>(i)]);
        return best;
    }
};

// Local maxima above a running-median threshold, with a refractory gap.
template<typename Out, typename Make>
void pickPeaks(const Envelope &env, Out &out, Make make)
{
    const std::vector<float> &raw = env.v;
    const size_t n = raw.size();
    if (n < 3)
        return;
    const float peakValue = *std::max_element(raw.begin(), raw.end());
    if (peakValue <= 1e-9f)
        return;
    const int half = std::max(1, static_cast<int>(kMedianWindowSec * env.fps));
    const int refractory = std::max(1, static_cast<int>(kRefractorySec * env.fps));

    std::vector<float> window;
    window.reserve(static_cast<size_t>(2 * half + 1));
    size_t lastPeak = 0;
    bool havePeak = false;
    const qsizetype first = out.size();
    float strongest = 0.0f;
    for (size_t t = 1; t + 1 < n; ++t) {
        if (raw[t] < raw[t - 1] || raw[t] < raw[t + 1] || raw[t] <= 0.0f)
            continue;
        if (havePeak && t - lastPeak < static_cast<size_t>(refractory))
            continue;
        const size_t lo = t > static_cast<size_t>(half) ? t - static_cast<size_t>(half) : 0;
        const size_t hi = std::min(n, t + static_cast<size_t>(half) + 1);
        window.assign(raw.begin() + static_cast<std::ptrdiff_t>(lo), raw.begin() + static_cast<std::ptrdiff_t>(hi));
        const auto mid = window.begin() + static_cast<std::ptrdiff_t>(window.size() / 2);
        std::nth_element(window.begin(), mid, window.end());
        const double threshold = (*mid / peakValue) * kMedianScale + kThresholdFloor;
        if (raw[t] / peakValue < threshold)
            continue;
        out.append(make(env.seconds(static_cast<double>(t)), raw[t]));
        strongest = std::max(strongest, raw[t]);
        lastPeak = t;
        havePeak = true;
    }
    for (qsizetype i = first; i < out.size(); ++i)
        out[i].strength /= strongest;
}

QList<RhythmOnset> onsetsOf(const Envelope &env)
{
    QList<RhythmOnset> out;
    pickPeaks(env, out, [](double s, float v) { return RhythmOnset{s, v}; });
    return out;
}

// Everything the DSP front end measures, per analysis frame.
struct Frontend
{
    MelSpec mel;
    Envelope onset;            // broadband detrended flux
    std::vector<float> lowFlux; // kick-band flux, for downbeats
    std::vector<float> loudDb;  // whole-spectrum level relative to the peak
    std::vector<float> lowDb;   // kick-band level relative to the peak
    std::vector<float> centroidHz;
};

Frontend runFrontend(const float *mono, int frameCount, int sampleRate, double startSeconds, RealFft &fft)
{
    Frontend fe;
    std::vector<float> padded(static_cast<size_t>(frameCount) + kPadFrames, 0.0f);
    std::copy(mono, mono + frameCount, padded.begin() + kPadFrames);
    fe.mel = melSpectrogram(padded, sampleRate, fft);
    fe.onset.fps = static_cast<double>(sampleRate) / kHop;
    fe.onset.t0 = startSeconds + static_cast<double>(kDetectionLatency - kPadFrames) / sampleRate;
    if (fe.mel.silent) {
        fe.onset.v.assign(static_cast<size_t>(fe.mel.frames), 0.0f);
        return fe;
    }
    fe.onset.v = bandFlux(fe.mel, 0.0, 1e9);
    detrend(fe.onset.v, fe.onset.fps);
    fe.lowFlux = gatedBandFlux(fe.mel, kKickLowHz, kKickHighHz);

    const size_t frames = static_cast<size_t>(fe.mel.frames);
    fe.loudDb.resize(frames);
    fe.lowDb.resize(frames);
    fe.centroidHz.resize(frames);
    const float floorPower = static_cast<float>(std::pow(10.0, -kFloorDb / 10.0));
    for (size_t t = 0; t < frames; ++t) {
        const float *row = fe.mel.frame(static_cast<int>(t));
        double total = 0.0;
        double low = 0.0;
        double weighted = 0.0;
        for (int m = 0; m < kMelBands; ++m) {
            const double p = std::pow(10.0, row[m] / 10.0);
            const double hz = fe.mel.centreHz[static_cast<size_t>(m)];
            total += p;
            weighted += p * hz;
            if (hz < kKickHighHz)
                low += p;
        }
        fe.loudDb[t] = static_cast<float>(10.0 * std::log10(std::max(total, static_cast<double>(floorPower))));
        fe.lowDb[t] = static_cast<float>(10.0 * std::log10(std::max(low, static_cast<double>(floorPower))));
        fe.centroidHz[t] = static_cast<float>(weighted / std::max(total, 1e-30));
    }
    return fe;
}

// --- tempo -----------------------------------------------------------------------------------

struct TempoGrid
{
    std::vector<double> periods; // frames, fastest first
    std::vector<double> prior;
    int maxLag = 0;
};

TempoGrid tempoGrid(double fps)
{
    TempoGrid g;
    for (double bpm = kMaxBpm; bpm >= kMinBpm; bpm /= kTempoStep) {
        g.periods.push_back(60.0 * fps / bpm);
        const double d = std::log(bpm / kPreferredBpm) / kOctaveSigma;
        g.prior.push_back(std::exp(-0.5 * d * d));
    }
    g.maxLag = static_cast<int>(std::ceil(g.periods.back() * kCombHarmonics)) + 1;
    return g;
}

// Autocorrelation of the mean-removed `v[lo, hi)` for lags 0..maxLag, divided by lag 0, through
// the power spectrum: that is real and even, so a second forward transform of it is the
// autocorrelation. `fft` must be at least (hi - lo) + maxLag long so the circular result is the
// linear one for the lags used. Returns false when the window is flat.
bool autocorrelation(const std::vector<float> &v, size_t lo, size_t hi, int maxLag, RealFft &fft,
                     std::vector<float> &power, std::vector<double> &ac)
{
    const size_t n = hi - lo;
    const size_t size = static_cast<size_t>(fft.size());
    ac.assign(static_cast<size_t>(maxLag) + 1, 0.0);
    if (n < 2)
        return false;
    double mean = 0.0;
    for (size_t i = lo; i < hi; ++i)
        mean += v[i];
    mean /= static_cast<double>(n);
    float *in = fft.in();
    for (size_t i = 0; i < n; ++i)
        in[i] = static_cast<float>(v[lo + i] - mean);
    std::fill(in + n, in + size, 0.0f);
    fft.run();
    const size_t half = size / 2;
    power.resize(half + 1);
    for (size_t k = 0; k <= half; ++k)
        power[k] = fft.out()[2 * k] * fft.out()[2 * k] + fft.out()[2 * k + 1] * fft.out()[2 * k + 1];
    for (size_t k = 0; k <= half; ++k)
        in[k] = power[k];
    for (size_t k = 1; k < half; ++k)
        in[size - k] = power[k];
    fft.run();
    const double zeroLag = fft.out()[0];
    if (zeroLag <= 1e-12)
        return false;
    for (size_t lag = 0; lag < ac.size() && lag < n; ++lag)
        ac[lag] = fft.out()[2 * lag] / zeroLag;
    return true;
}

int fftSizeFor(size_t samples)
{
    int size = 2;
    while (static_cast<size_t>(size) < samples)
        size *= 2;
    return size;
}

// Each multiple takes the best lag within a frame or one tempo step of it. Interpolating at the
// exact fractional lag instead aliases on machine-tight music, whose autocorrelation peaks are a
// single frame wide: a candidate whose multiples happen to land on whole frames would beat the
// true tempo whose multiples fall between them (125 BPM read as 83 at 86 fps).
double combScore(const std::vector<double> &ac, double period)
{
    double score = 0.0;
    for (int k = 1; k <= kCombHarmonics; ++k) {
        const double lag = period * k;
        const double reach = std::max(1.0, lag * (kTempoStep - 1.0));
        const size_t lo = static_cast<size_t>(std::max(1.0, std::floor(lag - reach)));
        const size_t hi = static_cast<size_t>(std::ceil(lag + reach));
        if (hi >= ac.size())
            break;
        score += *std::max_element(ac.begin() + static_cast<std::ptrdiff_t>(lo),
                                   ac.begin() + static_cast<std::ptrdiff_t>(hi) + 1) / k;
    }
    return score;
}

double combNorm()
{
    double s = 0.0;
    for (int k = 1; k <= kCombHarmonics; ++k)
        s += 1.0 / k;
    return s;
}

// Per-frame beat period (frames) from a Viterbi path through per-block comb scores. `clarity` is
// the activity-weighted mean comb score along that path: pulse clarity that a tempo ramp does not
// smear, unlike one taken from the whole signal's autocorrelation. Empty when there is nothing.
std::vector<float> localPeriods(const Envelope &env, double &clarity)
{
    clarity = 0.0;
    const size_t n = env.v.size();
    const TempoGrid grid = tempoGrid(env.fps);
    const size_t states = grid.periods.size();
    const size_t blockHop = std::max<size_t>(1, static_cast<size_t>(kTempoBlockSec * env.fps));
    const size_t window = std::min(n, static_cast<size_t>(kTempoWindowSec * env.fps));
    const size_t blocks = (n + blockHop - 1) / blockHop;
    RealFft fft(fftSizeFor(window + static_cast<size_t>(grid.maxLag) + 1));
    if (!fft.ok() || blocks == 0)
        return {};
    std::vector<float> power;
    std::vector<double> ac;
    std::vector<double> comb(blocks * states, 0.0);
    std::vector<double> activity(blocks, 0.0);
    std::vector<double> emission(blocks * states, 0.0);
    double emissionPeak = 0.0;
    for (size_t b = 0; b < blocks; ++b) {
        const size_t centre = b * blockHop + blockHop / 2;
        const size_t lo = std::min(n - window, centre > window / 2 ? centre - window / 2 : 0);
        const size_t hi = lo + window;
        if (!autocorrelation(env.v, lo, hi, grid.maxLag, fft, power, ac))
            continue;
        // A block's evidence counts in proportion to how much is going on in it, so a quiet
        // breakdown follows its neighbours instead of voting with noise.
        for (size_t i = lo; i < hi; ++i)
            activity[b] += env.v[i];
        activity[b] /= static_cast<double>(window);
        for (size_t s = 0; s < states; ++s) {
            comb[b * states + s] = combScore(ac, grid.periods[s]) / combNorm();
            const double e = std::max(0.0, comb[b * states + s]) * grid.prior[s] * activity[b];
            emission[b * states + s] = e;
            emissionPeak = std::max(emissionPeak, e);
        }
    }
    if (emissionPeak <= 0.0)
        return {};
    for (double &e : emission)
        e /= emissionPeak;

    const double logStep = std::log(kTempoStep);
    std::vector<double> transition(states);
    for (size_t d = 0; d < states; ++d)
        transition[d] = kTempoChangeCost * (static_cast<double>(d) * logStep) * (static_cast<double>(d) * logStep);
    std::vector<double> score(emission.begin(), emission.begin() + static_cast<std::ptrdiff_t>(states));
    std::vector<double> next(states);
    std::vector<int> back(blocks * states, 0);
    for (size_t b = 1; b < blocks; ++b) {
        for (size_t s = 0; s < states; ++s) {
            double best = -1e300;
            int arg = 0;
            for (size_t p = 0; p < states; ++p) {
                const double v = score[p] - transition[p > s ? p - s : s - p];
                if (v > best) {
                    best = v;
                    arg = static_cast<int>(p);
                }
            }
            next[s] = best + emission[b * states + s];
            back[b * states + s] = arg;
        }
        score.swap(next);
    }
    std::vector<int> path(blocks);
    path[blocks - 1] = static_cast<int>(std::max_element(score.begin(), score.end()) - score.begin());
    for (size_t b = blocks - 1; b > 0; --b)
        path[b - 1] = back[b * states + static_cast<size_t>(path[b])];

    double weight = 0.0;
    for (size_t b = 0; b < blocks; ++b) {
        clarity += activity[b] * comb[b * states + static_cast<size_t>(path[b])];
        weight += activity[b];
    }
    clarity = weight > 0.0 ? std::max(0.0, clarity / weight) : 0.0;

    std::vector<float> periods(n);
    for (size_t i = 0; i < n; ++i) {
        const double pos = (static_cast<double>(i) - static_cast<double>(blockHop) / 2) / static_cast<double>(blockHop);
        const size_t b0 = static_cast<size_t>(std::clamp(std::floor(pos), 0.0, static_cast<double>(blocks - 1)));
        const size_t b1 = std::min(blocks - 1, b0 + 1);
        const double frac = std::clamp(pos - static_cast<double>(b0), 0.0, 1.0);
        const double l0 = std::log(grid.periods[static_cast<size_t>(path[b0])]);
        const double l1 = std::log(grid.periods[static_cast<size_t>(path[b1])]);
        periods[i] = static_cast<float>(std::exp(l0 + (l1 - l0) * frac));
    }
    return periods;
}

double percentile(std::vector<double> v, double q)
{
    if (v.empty())
        return 0.0;
    const auto at = v.begin() + static_cast<std::ptrdiff_t>(std::clamp(q, 0.0, 1.0) * static_cast<double>(v.size() - 1));
    std::nth_element(v.begin(), at, v.end());
    return *at;
}

// Dynamic-programming beat tracker with a per-frame expected period. Every frame is scored by the
// local onset strength; the path maximises that minus a penalty for each inter-beat interval that
// strays from the expected period. Returns fractional beat frames (parabolic peak refinement) and
// fills `local` with the score it tracked on.
std::vector<double> trackBeats(const Envelope &env, const std::vector<float> &periods, std::vector<double> &local)
{
    const size_t n = env.v.size();
    std::vector<double> sortedPeriods(periods.begin(), periods.end());
    const double medianPeriod = percentile(sortedPeriods, 0.5);
    if (medianPeriod < 2.0 || static_cast<double>(n) < medianPeriod * 2)
        return {};

    const double sigma = std::max(0.5, medianPeriod / 32.0);
    const int radius = static_cast<int>(std::ceil(3.0 * sigma));
    std::vector<double> kernel(static_cast<size_t>(2 * radius + 1));
    for (int k = -radius; k <= radius; ++k)
        kernel[static_cast<size_t>(k + radius)] = std::exp(-0.5 * (k / sigma) * (k / sigma));
    const double kernelSum = std::accumulate(kernel.begin(), kernel.end(), 0.0);
    local.assign(n, 0.0);
    for (size_t i = 0; i < n; ++i) {
        double acc = 0.0;
        for (int k = -radius; k <= radius; ++k) {
            const qsizetype j = static_cast<qsizetype>(i) + k;
            if (j >= 0 && static_cast<size_t>(j) < n)
                acc += env.v[static_cast<size_t>(j)] * kernel[static_cast<size_t>(k + radius)];
        }
        local[i] = acc / kernelSum;
    }
    // Scale by the strength of a typical beat-sized peak rather than the standard deviation:
    // the standard deviation depends on how much of the envelope is silence between onsets,
    // which changes with frame rate and with how busy the arrangement is.
    std::vector<double> nonZero;
    nonZero.reserve(n);
    for (double v : local) {
        if (v > 0.0)
            nonZero.push_back(v);
    }
    const double scale = percentile(nonZero, 0.95);
    if (scale <= 1e-12)
        return {};
    for (double &v : local)
        v /= scale;

    std::vector<double> cum(local);
    std::vector<int> back(n, -1);
    for (size_t i = 0; i < n; ++i) {
        const double p = periods[i];
        const qsizetype lo = static_cast<qsizetype>(i) - static_cast<qsizetype>(std::lround(2.0 * p));
        const qsizetype hi = static_cast<qsizetype>(i) - static_cast<qsizetype>(std::lround(p / 2.0));
        double best = 0.0;
        int arg = -1;
        for (qsizetype j = std::max<qsizetype>(0, lo); j <= hi; ++j) {
            const double l = std::log(static_cast<double>(static_cast<qsizetype>(i) - j) / p);
            const double v = cum[static_cast<size_t>(j)] - kTightness * l * l;
            if (arg < 0 || v > best) {
                best = v;
                arg = static_cast<int>(j);
            }
        }
        if (arg >= 0 && best > 0.0) {
            cum[i] = local[i] + best;
            back[i] = arg;
        }
    }

    // The path ends at the best-scoring frame of the last two periods. librosa takes the last
    // cumulative-score peak above half the median instead, but cum keeps growing over trailing
    // silence, so that is nearly always the final frame, and backtracking from a frame that sits
    // on nothing can lock the closing bars onto the off-beat chain.
    const size_t window = std::min(n, static_cast<size_t>(std::lround(2.0 * periods[n - 1])));
    const qsizetype tail =
        static_cast<qsizetype>(std::max_element(cum.begin() + static_cast<std::ptrdiff_t>(n - window), cum.end()) - cum.begin());

    std::vector<int> frames;
    for (qsizetype i = tail; i >= 0; i = back[static_cast<size_t>(i)])
        frames.push_back(static_cast<int>(i));
    std::reverse(frames.begin(), frames.end());

    // Drop leading and trailing beats that sit on almost nothing.
    if (frames.size() >= 3) {
        double rms = 0.0;
        for (double v : local)
            rms += v * v;
        rms = std::sqrt(rms / static_cast<double>(n));
        const size_t m = frames.size();
        std::vector<double> smooth(m);
        for (size_t i = 0; i < m; ++i) {
            const double prev = i > 0 ? local[static_cast<size_t>(frames[i - 1])] : 0.0;
            const double next = i + 1 < m ? local[static_cast<size_t>(frames[i + 1])] : 0.0;
            smooth[i] = local[static_cast<size_t>(frames[i])] + 0.5 * (prev + next);
        }
        size_t first = 0;
        while (first < m && smooth[first] <= 0.5 * rms)
            ++first;
        size_t last = m;
        while (last > first && smooth[last - 1] <= 0.5 * rms)
            --last;
        frames = std::vector<int>(frames.begin() + static_cast<std::ptrdiff_t>(first),
                                  frames.begin() + static_cast<std::ptrdiff_t>(last));
    }

    std::vector<double> beats;
    beats.reserve(frames.size());
    for (int f : frames) {
        double at = f;
        const size_t i = static_cast<size_t>(f);
        if (i > 0 && i + 1 < n && local[i] >= local[i - 1] && local[i] >= local[i + 1]) {
            const double denom = local[i - 1] - 2.0 * local[i] + local[i + 1];
            if (denom < -1e-12)
                at += std::clamp(0.5 * (local[i - 1] - local[i + 1]) / denom, -0.5, 0.5);
        }
        beats.push_back(at);
    }
    return beats;
}

// --- per-beat features -----------------------------------------------------------------------

struct Chromagram
{
    std::vector<std::array<float, 12>> frames;
    double fps = 0.0;
    double t0 = 0.0; // time of frame 0's centre
};

Chromagram chromagram(const float *mono, int frameCount, int sampleRate, double startSeconds)
{
    Chromagram c;
    RealFft fft(kChromaFft);
    if (!fft.ok())
        return c;
    const int bins = kChromaFft / 2 + 1;
    std::vector<int> pitchClass(static_cast<size_t>(bins), -1);
    for (int k = 1; k < bins; ++k) {
        const double hz = static_cast<double>(k) * sampleRate / kChromaFft;
        if (hz >= kChromaLowHz && hz <= kChromaHighHz) {
            const int midi = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(hz / 440.0)));
            pitchClass[static_cast<size_t>(k)] = ((midi % 12) + 12) % 12;
        }
    }
    const std::vector<float> hann = periodicHann(kChromaFft);
    c.fps = static_cast<double>(sampleRate) / kChromaHop;
    c.t0 = startSeconds + static_cast<double>(kChromaFft / 2) / sampleRate;
    const int frames = frameCount >= kChromaFft ? (frameCount - kChromaFft) / kChromaHop + 1 : 0;
    c.frames.resize(static_cast<size_t>(frames));
    for (int t = 0; t < frames; ++t) {
        const float *src = mono + static_cast<size_t>(t) * kChromaHop;
        for (int i = 0; i < kChromaFft; ++i)
            fft.in()[i] = src[i] * hann[static_cast<size_t>(i)];
        fft.run();
        const float *out = fft.out();
        std::array<float, 12> &row = c.frames[static_cast<size_t>(t)];
        row.fill(0.0f);
        for (int k = 1; k < bins; ++k) {
            const int pc = pitchClass[static_cast<size_t>(k)];
            if (pc >= 0)
                row[static_cast<size_t>(pc)] += out[2 * k] * out[2 * k] + out[2 * k + 1] * out[2 * k + 1];
        }
    }
    return c;
}

double cosine(const float *a, const float *b, int n)
{
    double ab = 0.0;
    double aa = 0.0;
    double bb = 0.0;
    for (int i = 0; i < n; ++i) {
        ab += static_cast<double>(a[i]) * b[i];
        aa += static_cast<double>(a[i]) * a[i];
        bb += static_cast<double>(b[i]) * b[i];
    }
    return aa > 1e-20 && bb > 1e-20 ? ab / std::sqrt(aa * bb) : 0.0;
}

// Features averaged over the units [bounds[k], bounds[k + 1]): chroma, 12 MFCCs and level, each
// group standardised and the whole vector L2-normalised so a dot product is a cosine similarity.
constexpr int kChromaDims = 12;
constexpr int kMfccDims = 12;
constexpr int kUnitDims = kChromaDims + kMfccDims + 1;

std::vector<float> unitFeatures(const std::vector<double> &bounds, const Frontend &fe, const Chromagram &chroma)
{
    const size_t units = bounds.size() - 1;
    std::vector<float> feat(units * kUnitDims, 0.0f);
    std::array<double, kMelBands> meanDb{};
    for (size_t u = 0; u < units; ++u) {
        float *row = feat.data() + u * kUnitDims;
        int lo = fe.onset.frameAt(bounds[u]);
        int hi = std::max(lo + 1, fe.onset.frameAt(bounds[u + 1]));
        meanDb.fill(0.0);
        double level = 0.0;
        for (int t = lo; t < hi; ++t) {
            const float *mel = fe.mel.frame(t);
            for (int m = 0; m < kMelBands; ++m)
                meanDb[static_cast<size_t>(m)] += mel[m];
            level += fe.loudDb[static_cast<size_t>(t)];
        }
        const double count = hi - lo;
        for (int k = 1; k <= kMfccDims; ++k) {
            double acc = 0.0;
            for (int m = 0; m < kMelBands; ++m)
                acc += meanDb[static_cast<size_t>(m)] / count * std::cos(M_PI * k * (m + 0.5) / kMelBands);
            row[kChromaDims + k - 1] = static_cast<float>(acc);
        }
        row[kUnitDims - 1] = static_cast<float>(level / count);

        if (!chroma.frames.empty()) {
            const auto chromaFrame = [&](double s) {
                return std::clamp(static_cast<int>(std::lround((s - chroma.t0) * chroma.fps)), 0,
                                  static_cast<int>(chroma.frames.size()) - 1);
            };
            lo = chromaFrame(bounds[u]);
            hi = std::max(lo + 1, chromaFrame(bounds[u + 1]));
            for (int t = lo; t < hi; ++t) {
                for (int p = 0; p < kChromaDims; ++p)
                    row[p] += chroma.frames[static_cast<size_t>(t)][static_cast<size_t>(p)];
            }
            double norm = 0.0;
            for (int p = 0; p < kChromaDims; ++p)
                norm += static_cast<double>(row[p]) * row[p];
            norm = std::sqrt(norm);
            for (int p = 0; p < kChromaDims; ++p)
                row[p] = norm > 1e-12 ? static_cast<float>(row[p] / norm) : 0.0f;
        }
    }
    // Standardise MFCCs and level across units; chroma is already unit length per row.
    for (int d = kChromaDims; d < kUnitDims; ++d) {
        double mean = 0.0;
        for (size_t u = 0; u < units; ++u)
            mean += feat[u * kUnitDims + static_cast<size_t>(d)];
        mean /= static_cast<double>(units);
        double var = 0.0;
        for (size_t u = 0; u < units; ++u) {
            const double v = feat[u * kUnitDims + static_cast<size_t>(d)] - mean;
            var += v * v;
        }
        const double sd = std::sqrt(var / static_cast<double>(units));
        // Twelve MFCCs would otherwise outvote the twelve chroma bins plus the level.
        const double weight = d == kUnitDims - 1 ? 1.0 : 1.0 / std::sqrt(static_cast<double>(kMfccDims));
        for (size_t u = 0; u < units; ++u) {
            float &v = feat[u * kUnitDims + static_cast<size_t>(d)];
            v = sd > 1e-9 ? static_cast<float>((v - mean) / sd * weight) : 0.0f;
        }
    }
    for (size_t u = 0; u < units; ++u) {
        float *row = feat.data() + u * kUnitDims;
        double norm = 0.0;
        for (int d = 0; d < kUnitDims; ++d)
            norm += static_cast<double>(row[d]) * row[d];
        norm = std::sqrt(norm);
        for (int d = 0; d < kUnitDims; ++d)
            row[d] = norm > 1e-12 ? static_cast<float>(row[d] / norm) : 0.0f;
    }
    return feat;
}

// Foote novelty: a Gaussian-tapered checkerboard kernel slid along the diagonal of the cosine
// self-similarity matrix. Peaks where the material before a unit is unlike the material after it.
std::vector<double> footeNovelty(const std::vector<float> &feat, size_t units, int half)
{
    std::vector<double> sim(units * units);
    for (size_t a = 0; a < units; ++a) {
        for (size_t b = a; b < units; ++b) {
            double acc = 0.0;
            for (int d = 0; d < kUnitDims; ++d)
                acc += static_cast<double>(feat[a * kUnitDims + static_cast<size_t>(d)]) * feat[b * kUnitDims + static_cast<size_t>(d)];
            sim[a * units + b] = sim[b * units + a] = acc;
        }
    }
    const double taper = half / 2.0;
    std::vector<double> novelty(units, 0.0);
    for (size_t k = 0; k < units; ++k) {
        double acc = 0.0;
        double norm = 0.0;
        for (int a = -half; a < half; ++a) {
            const qsizetype i = static_cast<qsizetype>(k) + a;
            if (i < 0 || static_cast<size_t>(i) >= units)
                continue;
            for (int b = -half; b < half; ++b) {
                const qsizetype j = static_cast<qsizetype>(k) + b;
                if (j < 0 || static_cast<size_t>(j) >= units)
                    continue;
                const double w = std::exp(-((a + 0.5) * (a + 0.5) + (b + 0.5) * (b + 0.5)) / (2.0 * taper * taper));
                const double sign = (a < 0) == (b < 0) ? 1.0 : -1.0;
                acc += sign * w * sim[static_cast<size_t>(i) * units + static_cast<size_t>(j)];
                norm += w;
            }
        }
        novelty[k] = norm > 0.0 ? acc / norm : 0.0;
    }
    return novelty;
}

float meanOver(const QList<float> &curve, double from, double to, double startSeconds)
{
    const qsizetype lo = std::clamp<qsizetype>(static_cast<qsizetype>((from - startSeconds) * RhythmMap::kEnergyRate), 0, curve.size());
    const qsizetype hi = std::clamp<qsizetype>(static_cast<qsizetype>(std::ceil((to - startSeconds) * RhythmMap::kEnergyRate)), lo, curve.size());
    if (hi <= lo)
        return 0.0f;
    double acc = 0.0;
    for (qsizetype i = lo; i < hi; ++i)
        acc += curve[i];
    return static_cast<float>(acc / static_cast<double>(hi - lo));
}

// Maps v to 0..1 between its lo and hi percentiles.
void percentileNormalise(std::vector<double> &v, double lo, double hi)
{
    const double a = percentile(v, lo);
    const double b = percentile(v, hi);
    for (double &x : v)
        x = b - a > 1e-12 ? std::clamp((x - a) / (b - a), 0.0, 1.0) : 0.0;
}

QList<float> energyCurve(const Frontend &fe, double startSeconds, double durationSeconds)
{
    const size_t samples = static_cast<size_t>(std::ceil(durationSeconds * RhythmMap::kEnergyRate));
    QList<float> out;
    if (samples == 0 || fe.loudDb.empty())
        return out;
    std::vector<double> loud(samples), bright(samples), busy(samples);
    for (size_t s = 0; s < samples; ++s) {
        const double from = startSeconds + static_cast<double>(s) / RhythmMap::kEnergyRate;
        const int lo = fe.onset.frameAt(from);
        const int hi = std::max(lo + 1, fe.onset.frameAt(from + 1.0 / RhythmMap::kEnergyRate));
        double l = 0.0, c = 0.0;
        for (int t = lo; t < hi; ++t) {
            l += fe.loudDb[static_cast<size_t>(t)];
            c += fe.centroidHz[static_cast<size_t>(t)];
        }
        loud[s] = l / (hi - lo);
        bright[s] = std::log(std::max(1.0, c / (hi - lo)));
        // Onset density over the surrounding second.
        const int dlo = fe.onset.frameAt(from - 0.5);
        const int dhi = std::max(dlo + 1, fe.onset.frameAt(from + 0.5));
        double d = 0.0;
        for (int t = dlo; t < dhi; ++t)
            d += fe.onset.v[static_cast<size_t>(t)];
        busy[s] = d / (dhi - dlo);
    }
    percentileNormalise(loud, 0.05, 0.95);
    percentileNormalise(bright, 0.05, 0.95);
    percentileNormalise(busy, 0.05, 0.95);
    std::vector<float> mix(samples);
    for (size_t s = 0; s < samples; ++s)
        mix[s] = static_cast<float>(0.6 * loud[s] + 0.2 * bright[s] + 0.2 * busy[s]);
    const std::vector<float> smooth = movingAverage(mix, static_cast<int>(RhythmMap::kEnergyRate / 2));
    std::vector<double> norm(smooth.begin(), smooth.end());
    percentileNormalise(norm, 0.02, 0.98);
    out.reserve(static_cast<qsizetype>(samples));
    for (double v : norm)
        out.append(static_cast<float>(v));
    return out;
}

QList<RhythmHit> drumHits(const MelSpec &mel, const Envelope &timing)
{
    QList<RhythmHit> kicks, snares, hats;
    if (mel.silent)
        return {};
    Envelope env = timing;
    const std::vector<float> low = gatedBandFlux(mel, kKickLowHz, kKickHighHz);
    const std::vector<float> mid = gatedBandFlux(mel, kKickHighHz, kSnareMidHighHz);
    const std::vector<float> high = gatedBandFlux(mel, kSnareMidHighHz, kSnareHighHz);

    // A snare's noise reaches into the kick band, but there it rises far less than in the low mids.
    // Discounting the low-mid rise drops those while a kick under a snare still shows.
    env.v.resize(low.size());
    for (size_t i = 0; i < low.size(); ++i)
        env.v[i] = std::max(0.0f, low[i] - 0.5f * mid[i]);
    pickPeaks(env, kicks, [](double s, float v) { return RhythmHit{s, v, RhythmHitBand::Kick}; });

    // A snare is a body in the low mids and a noise burst above it at the same moment; requiring
    // both keeps a lone kick (no burst) out. Hats reach the low mids too but rise far less there
    // than in their own band, hence the discount. A kick's body sweeps down through the low mids,
    // and with hats on every eighth note it nearly always lands with one, which looked exactly like
    // a snare; so the whole kick-band rise is discounted, at the cost of missing a snare played
    // together with a kick.
    const std::vector<float> top = gatedBandFlux(mel, kHatLowHz, kHatHighHz);
    for (size_t i = 0; i < mid.size(); ++i)
        env.v[i] = std::sqrt(std::max(0.0f, mid[i] - std::max(low[i], 0.5f * top[i])) * high[i]);
    pickPeaks(env, snares, [](double s, float v) { return RhythmHit{s, v, RhythmHitBand::Snare}; });

    env.v = top;
    pickPeaks(env, hats, [](double s, float v) { return RhythmHit{s, v, RhythmHitBand::Hat}; });
    // A snare's noise reaches the hat band too.
    hats.removeIf([&](const RhythmHit &h) {
        return std::any_of(snares.cbegin(), snares.cend(),
                           [&](const RhythmHit &s) { return std::abs(s.seconds - h.seconds) < kHitMergeSec; });
    });

    QList<RhythmHit> all = kicks + snares + hats;
    std::sort(all.begin(), all.end(), [](const RhythmHit &a, const RhythmHit &b) { return a.seconds < b.seconds; });
    return all;
}

// Bar phase and meter. Each candidate (meter, phase) is scored by how much the beats it calls
// downbeats differ from the rest in kick-band onset, harmonic change and accent; an ML downbeat
// activation, when given, outweighs all three. Accent counts least: the backbeat snare on 2 and 4
// is often the loudest hit in the bar.
void assignMeter(RhythmMap &map, const std::vector<double> &kick, const std::vector<double> &harmony,
                 const std::vector<double> &accent, const std::vector<double> &downbeatActivation)
{
    const size_t n = static_cast<size_t>(map.beats.size());
    const auto standardised = [n](const std::vector<double> &v) {
        std::vector<double> z(v);
        if (v.empty())
            return z;
        const double mean = std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(n);
        double var = 0.0;
        for (double x : v)
            var += (x - mean) * (x - mean);
        const double sd = std::sqrt(var / static_cast<double>(n));
        for (double &x : z)
            x = sd > 1e-9 ? (x - mean) / sd : 0.0;
        return z;
    };
    const std::vector<double> zk = standardised(kick), zh = standardised(harmony), za = standardised(accent),
                              zd = standardised(downbeatActivation);
    std::vector<double> combined(n);
    for (size_t i = 0; i < n; ++i)
        combined[i] = zk[i] + zh[i] + 0.25 * za[i] + (zd.empty() ? 0.0 : 4.0 * zd[i]);

    double best[5] = {};
    int bestPhase[5] = {};
    for (int meter : {3, 4}) {
        best[meter] = -1e300;
        if (n < static_cast<size_t>(2 * meter))
            continue;
        for (int p = 0; p < meter; ++p) {
            double on = 0.0, off = 0.0;
            int onCount = 0, offCount = 0;
            for (size_t i = 0; i < n; ++i) {
                if ((static_cast<int>(i) - p) % meter == 0) {
                    on += combined[i];
                    ++onCount;
                } else {
                    off += combined[i];
                    ++offCount;
                }
            }
            const double contrast = on / std::max(1, onCount) - off / std::max(1, offCount);
            if (contrast > best[meter]) {
                best[meter] = contrast;
                bestPhase[meter] = p;
            }
        }
    }
    const bool triple = best[3] > 0.0 && best[3] > kTripleMeterMargin * std::max(0.0, best[4]);
    map.beatsPerBar = triple ? 3 : 4;
    const int phase = bestPhase[map.beatsPerBar];
    for (size_t i = 0; i < n; ++i) {
        const int rel = static_cast<int>(i) - phase;
        RhythmBeat &b = map.beats[static_cast<qsizetype>(i)];
        b.beatInBar = static_cast<qint8>(((rel % map.beatsPerBar) + map.beatsPerBar) % map.beatsPerBar);
        b.bar = rel >= 0 ? rel / map.beatsPerBar : -1;
    }
}

} // namespace

QList<RhythmOnset> RhythmAnalysis::detectOnsets(const float *mono, int frameCount, int sampleRate,
                                                double startSeconds)
{
    if (!mono || sampleRate <= 0 || frameCount < kNFft + kHop)
        return {};
    RealFft fft(kNFft);
    if (!fft.ok())
        return {};
    return onsetsOf(runFrontend(mono, frameCount, sampleRate, startSeconds, fft).onset);
}

RhythmMap RhythmAnalysis::analyze(const RhythmInput &input)
{
    RhythmMap map;
    map.startSeconds = input.startSeconds;
    if (!input.mono || input.sampleRate <= 0 || input.frameCount < kNFft + kHop)
        return map;
    map.durationSeconds = static_cast<double>(input.frameCount) / input.sampleRate;

    RealFft fft(kNFft);
    if (!fft.ok())
        return map;
    const Frontend fe = runFrontend(input.mono, input.frameCount, input.sampleRate, input.startSeconds, fft);
    if (input.hitSource) {
        const Frontend hitFe = runFrontend(input.hitSource, input.frameCount, input.sampleRate, input.startSeconds, fft);
        map.onsets = onsetsOf(hitFe.onset);
        map.hits = drumHits(hitFe.mel, hitFe.onset);
    } else {
        map.onsets = onsetsOf(fe.onset);
        map.hits = drumHits(fe.mel, fe.onset);
    }
    if (fe.mel.silent)
        return map;
    map.energy = energyCurve(fe, map.startSeconds, map.durationSeconds);

    // --- beats ---
    Envelope beatEnv;
    std::vector<double> downbeatActivation;
    const bool external = input.beatActivation && input.activationFrames > 1 && input.activationRate > 0.0;
    if (external) {
        map.source = RhythmSource::BeatThis;
        beatEnv.v.assign(input.beatActivation, input.beatActivation + input.activationFrames);
        beatEnv.fps = input.activationRate;
        beatEnv.t0 = input.startSeconds;
    } else {
        beatEnv = fe.onset;
    }

    double clarity = 0.0;
    std::vector<double> beatFrames;
    std::vector<double> local;
    if (map.durationSeconds >= kMinAnalysisSec) {
        const std::vector<float> periods = localPeriods(beatEnv, clarity);
        if (!periods.empty() && clarity >= kMinPulseClarity)
            beatFrames = trackBeats(beatEnv, periods, local);
    }
    map.confidence = std::clamp((clarity - kMinPulseClarity) / (kClearPulse - kMinPulseClarity), 0.0, 1.0);
    map.rhythmic = beatFrames.size() >= 4;

    std::vector<double> strength;
    if (map.rhythmic) {
        Envelope localEnv;
        localEnv.fps = beatEnv.fps;
        localEnv.t0 = beatEnv.t0;
        localEnv.v.assign(local.begin(), local.end());
        for (double f : beatFrames) {
            RhythmBeat b;
            b.seconds = beatEnv.seconds(f);
            if (b.seconds < map.startSeconds)
                continue;
            map.beats.append(b);
            strength.push_back(localEnv.maxAround(b.seconds, 2));
        }
        std::vector<double> sorted = strength;
        const double median = std::max(1e-9, percentile(sorted, 0.5));
        // Beats with nothing audible on them were carried across by the DP's tempo penalty. Put
        // them evenly between their supported neighbours, so a break or a missing kick does not
        // leave the grid wherever the score happened to peak.
        std::vector<qsizetype> supported;
        for (qsizetype i = 0; i < map.beats.size(); ++i) {
            const double s = strength[static_cast<size_t>(i)];
            map.beats[i].confidence = static_cast<float>(std::clamp(s / median, 0.0, 1.0));
            map.beats[i].extrapolated = s < kExtrapolatedRatio * median;
            if (!map.beats[i].extrapolated)
                supported.push_back(i);
        }
        for (size_t k = 0; k + 1 < supported.size(); ++k) {
            const qsizetype a = supported[k], c = supported[k + 1];
            for (qsizetype i = a + 1; i < c; ++i) {
                const double frac = static_cast<double>(i - a) / static_cast<double>(c - a);
                map.beats[i].seconds = map.beats[a].seconds + frac * (map.beats[c].seconds - map.beats[a].seconds);
            }
        }

        std::vector<double> intervals;
        for (qsizetype i = 1; i < map.beats.size(); ++i)
            intervals.push_back(map.beats[i].seconds - map.beats[i - 1].seconds);
        const double medianInterval = percentile(intervals, 0.5);
        map.bpm = medianInterval > 0.0 ? 60.0 / medianInterval : 0.0;
        map.rhythmic = map.bpm > 0.0;
    }
    if (!map.rhythmic) {
        map.beats.clear();
        map.bpm = 0.0;
    }

    // --- meter ---
    // Beats are the units for meter and sections; without them, a fixed grid.
    const qsizetype beatCount = map.beats.size();
    std::vector<double> bounds;
    if (map.rhythmic) {
        for (const RhythmBeat &b : std::as_const(map.beats))
            bounds.push_back(b.seconds);
        bounds.push_back(std::min(map.startSeconds + map.durationSeconds, map.beats.last().seconds + 60.0 / map.bpm));
    } else {
        for (double t = map.startSeconds; t < map.startSeconds + map.durationSeconds; t += kGridUnitSec)
            bounds.push_back(t);
        bounds.push_back(map.startSeconds + map.durationSeconds);
    }
    const Chromagram chroma = chromagram(input.mono, input.frameCount, input.sampleRate, input.startSeconds);
    const std::vector<float> feat = unitFeatures(bounds, fe, chroma);
    if (map.rhythmic) {
        const Envelope kickEnv{fe.lowFlux, fe.onset.fps, fe.onset.t0};
        Envelope downbeatEnv{{}, beatEnv.fps, beatEnv.t0};
        if (external && input.downbeatActivation)
            downbeatEnv.v.assign(input.downbeatActivation, input.downbeatActivation + input.activationFrames);
        std::vector<double> kick, harmony, dba;
        for (qsizetype i = 0; i < beatCount; ++i) {
            const double at = map.beats[i].seconds;
            kick.push_back(kickEnv.maxAround(at, 2));
            harmony.push_back(i == 0 ? 0.0
                                     : 1.0 - cosine(feat.data() + static_cast<size_t>(i - 1) * kUnitDims,
                                                    feat.data() + static_cast<size_t>(i) * kUnitDims, kChromaDims));
            if (!downbeatEnv.v.empty())
                dba.push_back(downbeatEnv.maxAround(at, 1));
        }
        assignMeter(map, kick, harmony, strength, dba);
    }

    // --- sections ---
    const size_t units = bounds.size() - 1;
    const int unitsPerBar = map.rhythmic ? map.beatsPerBar : static_cast<int>(std::lround(2.0 / kGridUnitSec));
    const size_t minUnits = static_cast<size_t>(kMinSectionBars * unitsPerBar);
    std::vector<double> sectionStarts{map.startSeconds};
    if (units >= 2 * minUnits) {
        const int half = map.rhythmic ? kSectionKernelHalf : static_cast<int>(kSectionKernelHalf * 0.5 / kGridUnitSec);
        const std::vector<double> novelty = footeNovelty(feat, units, half);
        double mean = 0.0, var = 0.0;
        for (double v : novelty)
            mean += v;
        mean /= static_cast<double>(units);
        for (double v : novelty)
            var += (v - mean) * (v - mean);
        const double threshold = mean + 0.5 * std::sqrt(var / static_cast<double>(units));
        std::vector<size_t> picks;
        for (size_t k = minUnits; k + minUnits <= units; ++k) {
            if (novelty[k] <= threshold || novelty[k] <= 0.0)
                continue;
            bool isMax = true;
            for (size_t j = k > minUnits ? k - minUnits : 0; j < std::min(units, k + minUnits + 1); ++j) {
                if (j != k && (novelty[j] > novelty[k] || (novelty[j] == novelty[k] && j < k)))
                    isMax = false;
            }
            if (isMax)
                picks.push_back(k);
        }
        for (size_t k : picks) {
            if (map.rhythmic) {
                // Snap to the nearest downbeat.
                qsizetype snapped = static_cast<qsizetype>(k);
                for (qsizetype d = 0; d < map.beatsPerBar && snapped == static_cast<qsizetype>(k); ++d) {
                    for (const qsizetype cand : {snapped - d, snapped + d}) {
                        if (cand >= 0 && cand < beatCount && map.beats[cand].isDownbeat()) {
                            snapped = cand;
                            break;
                        }
                    }
                }
                sectionStarts.push_back(map.beats[snapped].seconds);
            } else {
                sectionStarts.push_back(bounds[k]);
            }
        }
    }

    // --- drops ---
    if (map.rhythmic) {
        const auto meanLow = [&](double from, double to) {
            const int lo = fe.onset.frameAt(from);
            const int hi = std::max(lo + 1, fe.onset.frameAt(to));
            double acc = 0.0;
            for (int t = lo; t < hi; ++t)
                acc += fe.lowDb[static_cast<size_t>(t)];
            return acc / (hi - lo);
        };
        std::vector<double> sortedLow(fe.lowDb.begin(), fe.lowDb.end());
        const double typicalLow = percentile(sortedLow, 0.5);
        const double barSec = map.beatsPerBar * 60.0 / map.bpm;
        std::vector<std::pair<double, double>> candidates; // time, jump
        for (const RhythmBeat &b : map.beats) {
            if (!b.isDownbeat() || b.seconds - barSec < map.startSeconds
                || b.seconds + 2 * barSec > map.startSeconds + map.durationSeconds)
                continue;
            // A drop is the low end arriving after a bar without it: the dip (or the build-up
            // that stands in for it) followed by a jump to a level that is loud for this track.
            const double before = meanLow(b.seconds - barSec, b.seconds);
            const double after = meanLow(b.seconds, b.seconds + 2 * barSec);
            if (after - before >= kDropJumpDb && after >= typicalLow - 3.0)
                candidates.emplace_back(b.seconds, after - before);
        }
        std::sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
        for (const auto &c : candidates) {
            const bool clear = std::none_of(map.drops.cbegin(), map.drops.cend(), [&](double d) {
                return std::abs(d - c.first) < kDropMinGapBars * barSec;
            });
            if (clear)
                map.drops.append(c.first);
        }
        std::sort(map.drops.begin(), map.drops.end());
        // Every drop is a section boundary, whether or not the timbre novelty saw one.
        for (double d : std::as_const(map.drops)) {
            const bool known = std::any_of(sectionStarts.begin(), sectionStarts.end(),
                                           [&](double s) { return std::abs(s - d) < barSec; });
            if (!known)
                sectionStarts.push_back(d);
        }
    }
    std::sort(sectionStarts.begin(), sectionStarts.end());

    // --- section labels ---
    const double end = map.startSeconds + map.durationSeconds;
    std::vector<std::vector<double>> groupCentroids;
    for (size_t s = 0; s < sectionStarts.size(); ++s) {
        RhythmSection sec;
        sec.startSeconds = sectionStarts[s];
        sec.endSeconds = s + 1 < sectionStarts.size() ? sectionStarts[s + 1] : end;
        sec.energy = meanOver(map.energy, sec.startSeconds, sec.endSeconds, map.startSeconds);
        std::vector<double> centroid(kUnitDims, 0.0);
        if (!feat.empty()) {
            for (size_t u = 0; u < units; ++u) {
                if (bounds[u] >= sec.startSeconds - 1e-6 && bounds[u] < sec.endSeconds - 1e-6) {
                    for (int d = 0; d < kUnitDims; ++d)
                        centroid[static_cast<size_t>(d)] += feat[u * kUnitDims + static_cast<size_t>(d)];
                }
            }
        }
        const double norm = std::sqrt(std::inner_product(centroid.begin(), centroid.end(), centroid.begin(), 0.0));
        for (double &v : centroid)
            v = norm > 1e-12 ? v / norm : 0.0;
        sec.group = -1;
        for (size_t g = 0; g < groupCentroids.size(); ++g) {
            if (std::inner_product(centroid.begin(), centroid.end(), groupCentroids[g].begin(), 0.0) >= kSameGroupSimilarity) {
                sec.group = static_cast<int>(g);
                break;
            }
        }
        if (sec.group < 0) {
            sec.group = static_cast<int>(groupCentroids.size());
            groupCentroids.push_back(centroid);
        }
        map.sections.append(sec);
    }
    if (!map.sections.isEmpty()) {
        std::vector<double> energies;
        for (const RhythmSection &s : std::as_const(map.sections))
            energies.push_back(s.energy);
        const double medianEnergy = percentile(energies, 0.5);
        std::vector<int> groupSize(groupCentroids.size(), 0);
        std::vector<double> groupEnergy(groupCentroids.size(), 0.0);
        for (const RhythmSection &s : std::as_const(map.sections)) {
            ++groupSize[static_cast<size_t>(s.group)];
            groupEnergy[static_cast<size_t>(s.group)] += s.energy;
        }
        // The loudest group that comes back is the chorus.
        int chorus = -1;
        for (size_t g = 0; g < groupSize.size(); ++g) {
            if (groupSize[g] >= 2
                && (chorus < 0 || groupEnergy[g] / groupSize[g] > groupEnergy[static_cast<size_t>(chorus)] / groupSize[static_cast<size_t>(chorus)]))
                chorus = static_cast<int>(g);
        }
        const qsizetype count = map.sections.size();
        for (qsizetype i = 0; i < count; ++i) {
            RhythmSection &s = map.sections[i];
            const bool quiet = s.energy < medianEnergy * 0.75;
            const bool atDrop = std::any_of(map.drops.cbegin(), map.drops.cend(),
                                            [&](double d) { return std::abs(d - s.startSeconds) < 0.05; });
            if (atDrop)
                s.kind = RhythmSectionKind::Drop;
            else if (count > 1 && i == 0 && quiet)
                s.kind = RhythmSectionKind::Intro;
            else if (count > 1 && i == count - 1 && quiet)
                s.kind = RhythmSectionKind::Outro;
            else if (quiet)
                s.kind = RhythmSectionKind::Break;
            else if (s.group == chorus)
                s.kind = RhythmSectionKind::Chorus;
            else
                s.kind = RhythmSectionKind::Verse;
        }
    }

    // --- salience ---
    if (map.rhythmic) {
        // Phrases are four bars; anchor them so as many section starts and drops as possible
        // begin one.
        std::array<int, 4> votes{};
        const auto barOf = [&](double t) {
            for (const RhythmBeat &b : std::as_const(map.beats)) {
                if (b.isDownbeat() && std::abs(b.seconds - t) < 30.0 / map.bpm)
                    return b.bar;
            }
            return -1;
        };
        for (const RhythmSection &s : std::as_const(map.sections)) {
            const int bar = barOf(s.startSeconds);
            if (bar >= 0)
                ++votes[static_cast<size_t>(bar % 4)];
        }
        for (double d : std::as_const(map.drops)) {
            const int bar = barOf(d);
            if (bar >= 0)
                ++votes[static_cast<size_t>(bar % 4)];
        }
        const int phraseAnchor = static_cast<int>(std::max_element(votes.begin(), votes.end()) - votes.begin());
        std::vector<double> sorted = strength;
        const double median = std::max(1e-9, percentile(sorted, 0.5));
        const double halfBeat = 30.0 / map.bpm;
        for (qsizetype i = 0; i < beatCount; ++i) {
            RhythmBeat &b = map.beats[i];
            double metric = 0.4;
            if (b.isDownbeat())
                metric = (b.bar - phraseAnchor) % 4 == 0 ? 1.0 : 0.8;
            else if (map.beatsPerBar == 4 && b.beatInBar == 2)
                metric = 0.55;
            const double accent = std::clamp(0.6 + 0.4 * strength[static_cast<size_t>(i)] / median, 0.6, 1.25);
            double context = 1.0;
            const bool boundary = std::any_of(map.sections.cbegin() + 1, map.sections.cend(), [&](const RhythmSection &s) {
                return std::abs(s.startSeconds - b.seconds) < halfBeat;
            }) || std::any_of(map.drops.cbegin(), map.drops.cend(), [&](double d) { return std::abs(d - b.seconds) < halfBeat; });
            if (boundary)
                context *= 1.5;
            if (b.extrapolated || b.confidence < 0.3f)
                context *= 0.5;
            b.salience = static_cast<float>(std::clamp(metric * accent * context, 0.0, 1.0));
        }
    }
    return map;
}

} // namespace drift
