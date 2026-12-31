#include "engine/audio/analysis/EqAdvice.h"

#include "core/edit/TimelineOps.h"
#include "core/project/Project.h"
#include "engine/audio/AudioMixer.h"
#include "engine/audio/analysis/RealFft.h"
#include "engine/audio/dsp/ParametricEq.h"

#include <QHash>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace drift {

namespace {

constexpr int kWindow = 4096;
constexpr double kQuietDb = -60.0;
constexpr int kAnalysisRate = 48000;
constexpr int kPieces = 24;
constexpr int kPieceFrames = kAnalysisRate; // one second

constexpr std::size_t kMudBand = 2;     // Low Mid
constexpr std::size_t kClarityBand = 4; // High Mid
constexpr std::size_t kAirBand = 5;     // High
static_assert(kEqBands[kMudBand].shape == EqShape::Bell && kEqBands[kClarityBand].shape == EqShape::Bell
              && kEqBands[kAirBand].shape == EqShape::HighShelf);

// Straight line through the bands from 80 Hz to 10 kHz, leaving out [skipFrom, skipTo].
struct Trend
{
    double slope = 0.0; // dB per band
    double offset = 0.0;

    Trend(const std::vector<double> &db, double skipFrom, double skipTo)
    {
        double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (int i = 0; i < static_cast<int>(db.size()); ++i) {
            const double hz = LongTermSpectrum::bandHz(i);
            if (hz < 80.0 || hz > 10000.0 || (hz >= skipFrom && hz <= skipTo))
                continue;
            const double y = db[static_cast<std::size_t>(i)];
            n += 1;
            sx += i;
            sy += y;
            sxx += double(i) * i;
            sxy += i * y;
        }
        slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
        offset = (sy - slope * sx) / n;
    }
    double at(int band) const { return offset + slope * band; }
};

struct Spot
{
    int band = 0;
    double excess = 0.0;
};

// The band in [from, to] that rises (sign 1) or falls (-1) furthest from the trend. The pull towards
// `centre` keeps a voice's own fundamental, or the edge of the range, from winning by a hair.
Spot furthest(const std::vector<double> &db, double from, double to, double centre, int sign)
{
    const Trend trend(db, from, to);
    Spot best;
    double bestScore = -std::numeric_limits<double>::infinity();
    for (int i = 0; i < static_cast<int>(db.size()); ++i) {
        const double hz = LongTermSpectrum::bandHz(i);
        if (hz < from || hz > to)
            continue;
        const double excess = sign * (db[static_cast<std::size_t>(i)] - trend.at(i));
        const double score = excess - 3.0 * std::abs(std::log2(hz / centre));
        if (score > bestScore) {
            bestScore = score;
            best = {i, excess};
        }
    }
    return best;
}

// Values a person would dial in: 10 Hz or 100 Hz steps, half decibels.
double tidyHz(double hz)
{
    const double step = hz < 1000.0 ? 10.0 : 100.0;
    return std::round(hz / step) * step;
}

double tidyDb(double db)
{
    return std::round(db * 2.0) / 2.0;
}

} // namespace

double LongTermSpectrum::bandHz(int band)
{
    return kLowestHz * std::exp2(static_cast<double>(band) / kBandsPerOctave);
}

void LongTermSpectrumMeter::add(const float *mono, int frames, int sampleRate)
{
    if (m_sampleRate != sampleRate) {
        m_power.assign(kWindow / 2 + 1, 0.0);
        m_windows = 0;
        m_sampleRate = sampleRate;
    }
    RealFft fft(kWindow);
    if (!fft.ok())
        return;
    for (int start = 0; start + kWindow <= frames; start += kWindow / 2) {
        double energy = 0.0;
        for (int i = 0; i < kWindow; ++i) {
            const double x = mono[start + i];
            energy += x * x;
            const double hann = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / kWindow);
            fft.in()[i] = static_cast<float>(x * hann);
        }
        if (10.0 * std::log10(energy / kWindow + 1e-20) < kQuietDb)
            continue;
        fft.run();
        for (std::size_t bin = 0; bin < m_power.size(); ++bin) {
            const double re = fft.out()[2 * bin];
            const double im = fft.out()[2 * bin + 1];
            m_power[bin] += re * re + im * im;
        }
        ++m_windows;
    }
}

LongTermSpectrum LongTermSpectrumMeter::result() const
{
    LongTermSpectrum out;
    if (m_windows == 0)
        return out;
    const double hzPerBin = static_cast<double>(m_sampleRate) / kWindow;
    const double half = std::exp2(0.5 / LongTermSpectrum::kBandsPerOctave);
    for (int band = 0; band < LongTermSpectrum::kBands; ++band) {
        const double hz = LongTermSpectrum::bandHz(band);
        const int last = static_cast<int>(m_power.size()) - 1;
        const int from = std::clamp(static_cast<int>(std::ceil(hz / half / hzPerBin)), 1, last);
        // At the bottom a band is narrower than a bin and reads the nearest one.
        const int to = std::clamp(static_cast<int>(std::floor(hz * half / hzPerBin)), from, last);
        double sum = 0.0;
        for (int bin = from; bin <= to; ++bin)
            sum += m_power[static_cast<std::size_t>(bin)];
        // Mean density times bandwidth, so the width of the bins does not show.
        const double power = sum / (to - from + 1) * hz / m_windows;
        out.bandDb.push_back(10.0 * std::log10(power + 1e-20));
    }
    return out;
}

LongTermSpectrum measureClipSpectrum(Project &project, const QString &clipId, TimeUs startUs, TimeUs durationUs)
{
    if (!clipId.isEmpty())
        muteAllButClip(project, clipId);
    for (Track &track : project.tracks()) {
        for (Clip &clip : track.clips) {
            clip.audioEffects.clear();
            if (clipId.isEmpty() || clip.id != clipId)
                continue;
            clip.volume = {};
            clip.volume.setStaticValue(1.0);
            clip.audioFadeInUs = clip.audioFadeOutUs = 0;
            clip.enabled = true;
            track.volume = 1.0;
            track.muted = track.hidden = false;
        }
    }

    AudioMixer mixer;
    mixer.setProject(&project);
    mixer.setMasterClipEnabled(false);
    mixer.setSpatialEnabled(false);
    // Decode cursors of its own, so playback can carry on meanwhile.
    mixer.setNesting(qHash(QStringLiteral("eq-advice")), 0);

    const int64_t total = durationUs * kAnalysisRate / kUsPerSecond;
    const bool sampled = total > int64_t{kPieces} * kPieceFrames;
    const int pieces = sampled ? kPieces : static_cast<int>((total + kPieceFrames - 1) / kPieceFrames);
    LongTermSpectrumMeter meter;
    std::vector<float> stereo(static_cast<std::size_t>(kPieceFrames) * 2);
    std::vector<float> mono(kPieceFrames);
    for (int piece = 0; piece < pieces; ++piece) {
        const int64_t at = sampled ? (total - kPieceFrames) * piece / (pieces - 1) : int64_t{piece} * kPieceFrames;
        const int frames = static_cast<int>(std::min<int64_t>(kPieceFrames, total - at));
        mixer.mix(startUs + at * kUsPerSecond / kAnalysisRate, frames, kAnalysisRate, stereo.data());
        for (int i = 0; i < frames; ++i)
            mono[static_cast<std::size_t>(i)] = 0.5f * (stereo[static_cast<std::size_t>(i) * 2] + stereo[static_cast<std::size_t>(i) * 2 + 1]);
        meter.add(mono.data(), frames, kAnalysisRate);
    }
    return meter.result();
}

QList<EqMove> adviseEq(EqHelp help, const LongTermSpectrum &spectrum)
{
    if (help == EqHelp::ReduceMud) {
        if (spectrum.isEmpty())
            return {{kMudBand, 300.0, -3.0, 1.0}};
        const Spot thick = furthest(spectrum.bandDb, 150.0, 500.0, 280.0, 1);
        return {{kMudBand, tidyHz(LongTermSpectrum::bandHz(thick.band)),
                 -tidyDb(std::clamp(1.5 + 0.3 * thick.excess, 1.5, 4.0)), 1.0}};
    }

    if (spectrum.isEmpty())
        return {{kClarityBand, 3200.0, 2.5, 0.8}, {kAirBand, 10000.0, 1.0, 0.707}};
    const Spot weak = furthest(spectrum.bandDb, 2000.0, 5000.0, 3200.0, -1);
    QList<EqMove> moves{{kClarityBand, tidyHz(LongTermSpectrum::bandHz(weak.band)),
                         tidyDb(std::clamp(1.5 + 0.2 * weak.excess, 1.5, 4.0)), 0.8}};
    // Above what a phone call or a low bit rate leaves there is only noise to raise.
    double loudest = -std::numeric_limits<double>::infinity();
    double air = loudest;
    for (int i = 0; i < LongTermSpectrum::kBands; ++i) {
        const double hz = LongTermSpectrum::bandHz(i);
        const double db = spectrum.bandDb[static_cast<std::size_t>(i)];
        loudest = std::max(loudest, db);
        if (hz >= 9000.0 && hz <= 14000.0)
            air = std::max(air, db);
    }
    if (air > loudest - 60.0)
        moves.append({kAirBand, 10000.0, 1.5, 0.707});
    return moves;
}

} // namespace drift
