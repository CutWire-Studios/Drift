#include "engine/audio/analysis/AudioOnsets.h"

#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

extern "C" {
#include <libavutil/mem.h>
#include <libavutil/tx.h>
}

namespace {

constexpr int kNFft = 1024;
constexpr int kHop = 256;
constexpr int kNBins = kNFft / 2 + 1;

// Flux is a difference against the previous frame, so a transient sitting at sample 0
// would produce none at all. Pad the front with a whole window of silence so the first
// real frame has something to differ from.
constexpr int kPadFrames = kNFft;
// A transient first shows up in the earliest frame whose window overlaps it, which is
// up to (kNFft - kHop) samples ahead of that window's nominal start. Reporting the
// window start would therefore place every onset early by up to 35 ms.
constexpr int kDetectionLatency = kNFft - kHop;

// Peak picking.
constexpr double kMedianWindowSec = 0.15; // half-width of the adaptive threshold window
constexpr double kMedianScale = 1.6;      // threshold = median * scale + floor
constexpr double kThresholdFloor = 0.02;
constexpr double kRefractorySec = 0.05; // minimum gap between two onsets

// Tempo search.
constexpr double kMinBpm = 60.0;
constexpr double kMaxBpm = 200.0;
constexpr double kPreferredBpm = 120.0;
constexpr double kOctaveSigma = 0.9; // width of the log-normal tempo prior
// A sub-multiple lag has to keep this much of the winner's raw correlation to be preferred. Set
// below 1.0 because the faster tempo explains strictly more onsets: it is expected to score a
// little lower on an accented pattern, not higher.
constexpr double kOctaveAcceptance = 0.55;
// Two octaves scoring this close to each other means the answer is not really decided.
constexpr double kOctaveAmbiguous = 0.9;
constexpr double kMinTempoConfidence = 0.25;

// Analysis-frame index -> seconds within the unpadded input.
inline double frameToSeconds(double frame, int sampleRate)
{
    return (frame * kHop + kDetectionLatency - kPadFrames) / sampleRate;
}

struct TxScratch
{
    AVTXContext *tx = nullptr;
    av_tx_fn fn = nullptr;
    float *in = nullptr;
    void *out = nullptr;

    ~TxScratch()
    {
        if (tx)
            av_tx_uninit(&tx);
        av_free(in);
        av_free(out);
    }

    bool init()
    {
        in = static_cast<float *>(av_malloc(sizeof(float) * kNFft));
        out = av_malloc(sizeof(float) * 2 * (kNBins + 1));
        if (!in || !out)
            return false;
        float scale = 1.0f;
        return av_tx_init(&tx, &fn, AV_TX_FLOAT_RDFT, 0, kNFft, &scale, 0) >= 0;
    }
};

// Half-wave-rectified log-magnitude spectral flux, one value per STFT frame.
std::vector<float> onsetEnvelope(const float *mono, int frameCount, TxScratch &tx)
{
    const int frames = (frameCount - kNFft) / kHop + 1;
    if (frames <= 1)
        return {};

    std::vector<float> hann(kNFft);
    for (std::size_t n = 0; n < static_cast<std::size_t>(kNFft); ++n)
        hann[n] = static_cast<float>(0.5 * (1.0 - std::cos(2.0 * M_PI * static_cast<double>(n) / kNFft))); // periodic Hann

    std::vector<float> prevMag(kNBins, 0.0f);
    std::vector<float> mag(kNBins, 0.0f);
    std::vector<float> odf(static_cast<std::size_t>(frames), 0.0f);
    auto *cout = static_cast<float *>(tx.out); // interleaved re,im

    for (std::size_t t = 0; t < static_cast<std::size_t>(frames); ++t) {
        const std::size_t start = t * static_cast<std::size_t>(kHop);
        for (std::size_t i = 0; i < static_cast<std::size_t>(kNFft); ++i)
            tx.in[i] = mono[start + i] * hann[i];
        tx.fn(tx.tx, cout, tx.in, sizeof(float));

        float flux = 0.0f;
        for (std::size_t k = 0; k < static_cast<std::size_t>(kNBins); ++k) {
            const float re = cout[2 * k];
            const float im = cout[2 * k + 1];
            mag[k] = std::log1p(std::sqrt(re * re + im * im));
            if (t > 0)
                flux += std::max(0.0f, mag[k] - prevMag[k]);
        }
        odf[t] = flux;
        prevMag.swap(mag);
    }

    const float peak = *std::max_element(odf.begin(), odf.end());
    if (peak > 1e-9f) {
        for (float &v : odf)
            v /= peak;
    }
    return odf;
}

// Local maxima above a running-median threshold, with a refractory gap.
QList<AudioOnset> pickPeaks(const std::vector<float> &odf, int sampleRate, double startSeconds)
{
    QList<AudioOnset> out;
    const double framesPerSec = static_cast<double>(sampleRate) / kHop;
    const std::size_t n = odf.size();
    const int half = std::max(1, static_cast<int>(kMedianWindowSec * framesPerSec));
    const int refractory = std::max(1, static_cast<int>(kRefractorySec * framesPerSec));

    std::vector<float> window;
    window.reserve(static_cast<std::size_t>(2 * half + 1));
    std::size_t lastPeak = 0;
    bool havePeak = false;
    float strongest = 0.0f;

    for (std::size_t t = 1; t + 1 < n; ++t) {
        if (odf[t] < odf[t - 1] || odf[t] < odf[t + 1])
            continue;
        if (havePeak && t - lastPeak < static_cast<std::size_t>(refractory))
            continue;

        const std::size_t lo = t > static_cast<std::size_t>(half) ? t - static_cast<std::size_t>(half) : 0;
        const std::size_t hi = std::min(n, t + static_cast<std::size_t>(half) + 1);
        window.assign(odf.begin() + static_cast<std::ptrdiff_t>(lo), odf.begin() + static_cast<std::ptrdiff_t>(hi));
        const auto mid = window.begin() + window.size() / 2;
        std::nth_element(window.begin(), mid, window.end());
        const double threshold = *mid * kMedianScale + kThresholdFloor;
        if (odf[t] < threshold)
            continue;

        out.append({startSeconds + frameToSeconds(static_cast<double>(t), sampleRate), odf[t]});
        strongest = std::max(strongest, odf[t]);
        lastPeak = t;
        havePeak = true;
    }

    if (strongest > 1e-9f) {
        for (AudioOnset &o : out)
            o.strength /= strongest;
    }
    return out;
}

// Autocorrelation over the beat-period range, weighted by a log-normal prior around
// kPreferredBpm so a half/double-tempo lag does not win on raw correlation alone.
// Returns the best lag in frames, or 0 when nothing stands out.
int estimatePeriod(const std::vector<float> &odf, double framesPerSec, double &confidence)
{
    confidence = 0.0;
    const std::size_t n = odf.size();
    const int minLag = std::max(1, static_cast<int>(framesPerSec * 60.0 / kMaxBpm));
    const int maxLag = std::min(static_cast<int>(n / 2), static_cast<int>(framesPerSec * 60.0 / kMinBpm));
    if (maxLag <= minLag)
        return 0;

    double mean = 0.0;
    for (float v : odf)
        mean += v;
    mean /= static_cast<double>(n);

    std::vector<double> centered(n);
    for (std::size_t i = 0; i < n; ++i)
        centered[i] = odf[i] - mean;

    double best = 0.0;
    double sum = 0.0;
    int bestLag = 0;
    std::vector<double> raw(static_cast<size_t>(maxLag) + 1, 0.0);
    for (int lag = minLag; lag <= maxLag; ++lag) {
        double acc = 0.0;
        const std::size_t lagSize = static_cast<std::size_t>(lag);
        for (std::size_t i = lagSize; i < n; ++i)
            acc += centered[i] * centered[i - lagSize];
        // Biased estimator: divide by the whole length, not by the number of overlapping samples.
        // The unbiased form divides by a shrinking count, which inflates long lags exactly where
        // the half-time candidate sits — and at the end of the search range there is nothing left
        // to out-score it.
        acc /= static_cast<double>(n);
        raw[static_cast<size_t>(lag)] = acc;

        const double bpm = 60.0 * framesPerSec / lag;
        const double d = std::log(bpm / kPreferredBpm) / kOctaveSigma;
        const double weighted = acc * std::exp(-0.5 * d * d);

        sum += std::max(0.0, weighted);
        if (weighted > best) {
            best = weighted;
            bestLag = lag;
        }
    }

    const double meanCorrelation = sum / (maxLag - minLag + 1);
    if (bestLag == 0 || meanCorrelation <= 1e-12)
        return 0;

    // Octave correction. Music with alternating strong and weak beats correlates *better* at twice
    // the beat period than at the beat itself, so raw correlation alone reliably picks half time —
    // it reported 60 BPM on a 120 BPM track, with full confidence. A sub-multiple that still
    // carries most of the winner's correlation is the better answer, because it explains the same
    // peaks and more besides. The prior alone cannot do this: at half time it costs only ~26%.
    const int firstChoice = bestLag;
    for (int divisor : {2, 3}) {
        for (;;) {
            const int candidate = bestLag / divisor;
            if (bestLag % divisor != 0 || candidate < minLag)
                break;
            if (raw[static_cast<size_t>(candidate)] < kOctaveAcceptance * raw[static_cast<size_t>(bestLag)])
                break;
            bestLag = candidate;
        }
    }

    // How far the winner stands above the average lag — a ratio of 1.0 means "no better
    // than anything else", so shift and squash into 0..1.
    confidence = std::min(1.0, (best / meanCorrelation - 1.0) / 3.0);

    // When the correction had to overrule the raw winner, the two octaves were close enough to
    // argue about — say so in the confidence instead of reporting certainty about which one the
    // music is in. Where raw correlation and the prior already agreed, nothing was in doubt.
    if (bestLag != firstChoice && raw[static_cast<size_t>(bestLag)] > 1e-12) {
        const double ratio =
            raw[static_cast<size_t>(firstChoice)] / raw[static_cast<size_t>(bestLag)];
        if (ratio > kOctaveAmbiguous)
            confidence *= 0.5;
    }
    return bestLag;
}

// Dynamic-programming beat tracker (Ellis 2007, "Beat Tracking by Dynamic Programming"), after
// librosa.beat.beat_track (ISC licence). Every frame is scored by how strong the onset envelope
// is there; the path through the frames maximises that score minus a penalty for each
// inter-beat interval straying from the tempo's period. Unlike a fixed comb it follows a
// drummer who drifts, and it leaves stretches with no music without beats.
// Returns beat frame indices into `odf`.
std::vector<int> trackBeats(const std::vector<float> &odf, int period)
{
    constexpr double kTightness = 100.0;
    const std::size_t n = odf.size();
    if (period < 2 || n < static_cast<std::size_t>(period) * 2)
        return {};

    double mean = 0.0;
    for (float v : odf)
        mean += v;
    mean /= static_cast<double>(n);
    double var = 0.0;
    for (float v : odf)
        var += (v - mean) * (v - mean);
    const double sd = std::sqrt(var / static_cast<double>(n));
    if (sd < 1e-9)
        return {};

    std::vector<double> kernel(static_cast<size_t>(2 * period + 1));
    for (int k = -period; k <= period; ++k) {
        const double x = k * 32.0 / period;
        kernel[static_cast<size_t>(k + period)] = std::exp(-0.5 * x * x);
    }
    std::vector<double> local(n, 0.0);
    const std::size_t periodSize = static_cast<std::size_t>(period);
    for (std::size_t i = 0; i < n; ++i) {
        double acc = 0.0;
        const std::size_t lo = i > periodSize ? i - periodSize : 0;
        const std::size_t hi = std::min(n - 1, i + periodSize);
        for (std::size_t j = lo; j <= hi; ++j)
            acc += (odf[j] / sd) * kernel[i + periodSize - j];
        local[i] = acc;
    }
    const double localMax = *std::max_element(local.begin(), local.end());

    const int winLo = -2 * period;
    const int winHi = -static_cast<int>(std::lround(period / 2.0));
    std::vector<double> penalty;
    for (int w = winLo; w <= winHi; ++w) {
        const double l = std::log(static_cast<double>(-w) / period);
        penalty.push_back(-kTightness * l * l);
    }

    std::vector<double> cum(local);
    std::vector<int> back(n, -1);
    bool firstBeat = true;
    for (std::size_t i = 0; i < n; ++i) {
        double bestScore = -1e300;
        int bestW = winLo;
        for (int w = winLo; w <= winHi; ++w) {
            const qsizetype idx = static_cast<qsizetype>(i) + w;
            const double score =
                penalty[static_cast<size_t>(w - winLo)] + (idx >= 0 ? cum[static_cast<std::size_t>(idx)] : 0.0);
            if (score > bestScore) {
                bestScore = score;
                bestW = w;
            }
        }
        if (firstBeat && local[i] < 0.01 * localMax)
            continue;
        cum[i] = local[i] + bestScore;
        const qsizetype backIdx = static_cast<qsizetype>(i) + bestW;
        back[i] = backIdx >= 0 ? static_cast<int>(backIdx) : -1;
        firstBeat = false;
    }

    std::vector<double> peaks;
    std::vector<char> isPeak(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        const double l = i > 0 ? cum[i - 1] : cum[i];
        const double r = i + 1 < n ? cum[i + 1] : cum[i];
        if (cum[i] > l && cum[i] >= r) {
            isPeak[i] = 1;
            peaks.push_back(cum[i]);
        }
    }
    if (peaks.empty())
        return {};
    std::nth_element(peaks.begin(), peaks.begin() + peaks.size() / 2, peaks.end());
    const double med = peaks[peaks.size() / 2];
    qsizetype tail = -1;
    for (qsizetype i = static_cast<qsizetype>(n) - 1; i >= 0; --i) {
        if (isPeak[static_cast<std::size_t>(i)] && cum[static_cast<std::size_t>(i)] * 2.0 > med) {
            tail = i;
            break;
        }
    }
    if (tail < 0)
        return {};

    std::vector<int> beats;
    for (qsizetype i = tail; i >= 0; i = back[static_cast<std::size_t>(i)])
        beats.push_back(static_cast<int>(i));
    std::reverse(beats.begin(), beats.end());
    if (beats.size() < 3)
        return beats;

    // Drop leading and trailing beats that sit on almost nothing.
    double rms = 0.0;
    for (double v : local)
        rms += v * v;
    rms = std::sqrt(rms / static_cast<double>(n));
    const std::size_t m = beats.size();
    std::vector<double> smooth(m);
    for (std::size_t i = 0; i < m; ++i) {
        const double prev = i > 0 ? local[static_cast<std::size_t>(beats[i - 1])] : 0.0;
        const double next = i + 1 < m ? local[static_cast<std::size_t>(beats[i + 1])] : 0.0;
        smooth[i] = local[static_cast<std::size_t>(beats[i])] + 0.5 * (prev + next);
    }
    std::size_t first = 0;
    while (first < m && smooth[first] <= 0.5 * rms)
        ++first;
    std::size_t last = m;
    while (last > first && smooth[last - 1] <= 0.5 * rms)
        --last;
    return std::vector<int>(beats.begin() + static_cast<std::ptrdiff_t>(first),
                            beats.begin() + static_cast<std::ptrdiff_t>(last));
}

} // namespace

AudioBeatAnalysis AudioOnsets::analyze(const float *mono, int frameCount, int sampleRate,
                                       double startSeconds)
{
    AudioBeatAnalysis result;
    if (!mono || sampleRate <= 0 || frameCount < kNFft + kHop)
        return result;

    TxScratch tx;
    if (!tx.init())
        return result;

    std::vector<float> padded(static_cast<size_t>(frameCount) + kPadFrames, 0.0f);
    std::copy(mono, mono + frameCount, padded.begin() + kPadFrames);

    const std::vector<float> odf = onsetEnvelope(padded.data(), static_cast<int>(padded.size()), tx);
    if (odf.empty())
        return result;

    const double framesPerSec = static_cast<double>(sampleRate) / kHop;
    result.onsets = pickPeaks(odf, sampleRate, startSeconds);

    const double durationSec = static_cast<double>(frameCount) / sampleRate;
    if (durationSec < AudioOnsets::kMinAnalysisSec)
        return result;

    double confidence = 0.0;
    const int lag = estimatePeriod(odf, framesPerSec, confidence);
    if (lag <= 0 || confidence < kMinTempoConfidence)
        return result;

    result.bpm = 60.0 * framesPerSec / lag;
    result.confidence = confidence;

    const std::vector<int> beatFrames = trackBeats(odf, lag);
    if (beatFrames.size() < 2) {
        result.bpm = 0.0;
        result.confidence = 0.0;
        return result;
    }
    for (int t : beatFrames) {
        const double at = startSeconds + frameToSeconds(t, sampleRate);
        if (at >= startSeconds)
            result.beats.append(at);
    }

    // The tracked beats average out the one-frame quantisation of the autocorrelation lag. Only
    // trusted when it agrees with the lag, otherwise a tracker that wandered would set the tempo.
    if (result.beats.size() >= 8) {
        const double interval =
            (result.beats.last() - result.beats.first()) / static_cast<double>(result.beats.size() - 1);
        const double refined = 60.0 / interval;
        if (std::abs(refined - result.bpm) < 0.05 * result.bpm)
            result.bpm = refined;
    }

    // Bar lines: of the beatsPerBar candidate offsets, take the one whose beats
    // carry the most onset strength.
    const double barTolerance = 2.0 / framesPerSec;
    double bestBarScore = -1.0;
    for (int offset = 0; offset < result.beatsPerBar; ++offset) {
        double acc = 0.0;
        for (int b = offset; b < result.beats.size(); b += result.beatsPerBar) {
            for (const AudioOnset &o : result.onsets) {
                if (std::abs(o.seconds - result.beats[b]) < barTolerance)
                    acc += o.strength;
            }
        }
        if (acc > bestBarScore) {
            bestBarScore = acc;
            result.firstDownbeat = offset;
        }
    }

    return result;
}
