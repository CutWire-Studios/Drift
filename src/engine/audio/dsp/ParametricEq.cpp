#include "engine/audio/dsp/ParametricEq.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace drift {

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kGlideSeconds = 0.02;
// Filters are redesigned this often while something moves, and ramped in between.
constexpr int kSlice = 16;
// A gain this small is flat; the step to it is far below hearing.
constexpr double kFlatDb = 0.005;
// Octaves next to the end of a cut's range over which it fades in from off.
constexpr double kCutFadeOctaves = 0.25;

// a and b of H(z) = (b0 + b1 z^-1 + b2 z^-2) / (1 + a1 z^-1 + a2 z^-2)
struct Biquad
{
    double b0, b1, b2, a1, a2;
};

// The same filter upside down: a cut from a boost. Every design here is minimum phase.
Biquad inverted(const Biquad &f)
{
    return {1.0 / f.b0, f.a1 / f.b0, f.a2 / f.b0, f.b1 / f.b0, f.b2 / f.b0};
}

EqFilter toStateVariable(const Biquad &f)
{
    const double sum = 1.0 + f.a1 + f.a2;
    const double alternating = 1.0 - f.a1 + f.a2;
    const double d = 4.0 / alternating;
    const double g = std::sqrt(sum / alternating);
    return {g, (1.0 - f.a2) * d / (2.0 * g), d * (f.b0 - f.b1 + f.b2) / 4.0, d * (f.b0 - f.b2) / (2.0 * g),
            (f.b0 + f.b1 + f.b2) / sum};
}

// |(hp s^2 + bp s + lp) / (s^2 + k s + 1)|^2 at s = jx
double analogPower(double hp, double bp, double lp, double k, double x)
{
    const double x2 = x * x;
    const double re = lp - hp * x2;
    const double im = bp * x;
    const double dre = 1.0 - x2;
    const double dim = k * x;
    return (re * re + im * im) / (dre * dre + dim * dim);
}

// A digital filter that follows the analog one all the way up, where the bilinear transform would
// squeeze everything above about 5 kHz against Nyquist. The poles are the analog ones mapped by
// exp(sT); the zeros are chosen so the magnitude agrees at DC, at Nyquist and at `matchHz`. After
// M. Vicanek, "Matched Second Order Digital Filters" (2016).
Biquad matched(double hp, double bp, double lp, double k, double poleHz, double matchHz, double sampleRate)
{
    const double w = 2.0 * kPi * poleHz / sampleRate;
    const double damping = 0.5 * k;
    const double decay = std::exp(-damping * w);
    const double a1 = -2.0 * decay
                      * (damping <= 1.0 ? std::cos(std::sqrt(1.0 - damping * damping) * w)
                                        : std::cosh(std::sqrt(damping * damping - 1.0) * w));
    const double a2 = decay * decay;

    const double dc = 1.0 + a1 + a2;
    const double nyquist = 1.0 - a1 + a2;
    const double p0 = std::pow(std::cos(kPi * matchHz / sampleRate), 2.0);
    const double p1 = 1.0 - p0;
    const double p2 = 4.0 * p0 * p1;
    const double A0 = dc * dc;
    const double A1 = nyquist * nyquist;
    const double B0 = A0 * lp * lp;
    const double B1 = A1 * analogPower(hp, bp, lp, k, 0.5 * sampleRate / poleHz);
    const double power = analogPower(hp, bp, lp, k, matchHz / poleHz) * (A0 * p0 + A1 * p1 - 4.0 * a2 * p2);
    const double B2 = (power - B0 * p0 - B1 * p1) / p2;

    const double root0 = std::sqrt(B0);
    const double root1 = std::sqrt(B1);
    const double half = 0.5 * (root0 + root1);
    const double b0 = 0.5 * (half + std::sqrt(std::max(0.0, half * half + B2)));
    return {b0, 0.5 * (root0 - root1), -B2 / (4.0 * b0), a1, a2};
}

} // namespace

double EqFilter::magnitude(double hz, double sampleRate) const
{
    return std::sqrt(analogPower(hp, bp, lp, k, std::tan(kPi * std::min(hz, 0.4999 * sampleRate) / sampleRate) / g));
}

EqFilter designEqBand(EqShape shape, const EqBandSettings &settings, double sampleRate)
{
    const double hz = std::clamp(settings.freq, kEqMinHz, std::min(kEqMaxHz, 0.45 * sampleRate));
    const double q = std::max(0.1, settings.q);
    const double k = 1.0 / q;
    const double bilinear = std::tan(kPi * hz / sampleRate);

    if (shape == EqShape::HighPass || shape == EqShape::LowPass) {
        const bool high = shape == EqShape::HighPass;
        const double fromEnd = high ? std::log2(settings.freq / kEqMinHz) : std::log2(kEqMaxHz / settings.freq);
        const double amount = std::clamp(fromEnd / kCutFadeOctaves, 0.0, 1.0);
        if (amount < 1e-6)
            return {bilinear, k, 1.0, k, 1.0};
        // A low cut stays far below Nyquist, where the bilinear transform has nothing to squeeze.
        EqFilter cut = high ? EqFilter{bilinear, k, 1.0, 0.0, 0.0}
                            : toStateVariable(matched(0.0, 0.0, 1.0, k, hz, hz, sampleRate));
        cut.hp = 1.0 + amount * (cut.hp - 1.0);
        cut.bp = cut.k + amount * (cut.bp - cut.k);
        cut.lp = 1.0 + amount * (cut.lp - 1.0);
        return cut;
    }

    const double gainDb = std::clamp(settings.gainDb, -2.0 * kEqGainRangeDb, 2.0 * kEqGainRangeDb);
    const bool flat = std::abs(gainDb) < kFlatDb;
    const double a = std::pow(10.0, std::abs(gainDb) / 40.0);
    if (shape == EqShape::LowShelf) {
        const double signedA = gainDb < 0.0 ? 1.0 / a : a;
        const double g = bilinear / std::sqrt(signedA);
        return flat ? EqFilter{g, k, 1.0, k, 1.0} : EqFilter{g, k, 1.0, k * signedA, signedA * signedA};
    }
    if (shape == EqShape::Bell) {
        // Designed as a boost, whose poles are the narrow ones.
        const double narrow = k / a;
        const Biquad boost = matched(1.0, k * a, 1.0, narrow, hz, hz, sampleRate);
        EqFilter bell = toStateVariable(gainDb < 0.0 ? inverted(boost) : boost);
        return flat ? EqFilter{bell.g, bell.k, 1.0, bell.k, 1.0} : bell;
    }
    // Designed as a cut: its poles sit below the shelf's frequency, a boost's would be pushed past
    // Nyquist.
    const double cutA = 1.0 / a;
    const Biquad cut = matched(cutA * cutA, k * cutA, 1.0, k, hz * std::sqrt(cutA), hz, sampleRate);
    EqFilter shelf = toStateVariable(gainDb < 0.0 ? cut : inverted(cut));
    return flat ? EqFilter{shelf.g, shelf.k, 1.0, shelf.k, 1.0} : shelf;
}

double eqResponseDb(const EqSettings &settings, double hz, double sampleRate)
{
    double magnitude = 1.0;
    for (std::size_t i = 0; i < kEqBandCount; ++i)
        magnitude *= designEqBand(kEqBands[i].shape, settings.bands[i], sampleRate).magnitude(hz, sampleRate);
    return settings.outputDb + 20.0 * std::log10(std::max(magnitude, 1e-9));
}

void ParametricEq::Glide::aim(double to, int steps)
{
    if (to == target)
        return;
    target = to;
    left = steps;
    step = (target - value) / steps;
}

void ParametricEq::Glide::advance()
{
    if (left == 0)
        return;
    value = --left == 0 ? target : value + step;
}

void ParametricEq::Glide::snap()
{
    value = target;
    left = 0;
}

ParametricEq::ParametricEq()
{
    for (std::size_t i = 0; i < kEqBandCount; ++i) {
        setFrequency(i, kEqBands[i].defaultFreq);
        setQ(i, kEqBands[i].defaultQ);
    }
    reset();
}

void ParametricEq::setFrequency(std::size_t band, double hz)
{
    m_bands[band].freq.aim(std::log2(std::clamp(hz, kEqBands[band].minFreq, kEqBands[band].maxFreq)), m_glideSlices);
}

void ParametricEq::setGainDb(std::size_t band, double db)
{
    m_bands[band].gain.aim(std::clamp(db, -kEqGainRangeDb, kEqGainRangeDb), m_glideSlices);
}

void ParametricEq::setQ(std::size_t band, double q)
{
    m_bands[band].q.aim(std::log2(std::clamp(q, kEqBands[band].minQ, kEqBands[band].maxQ)), m_glideSlices);
}

void ParametricEq::setOutputDb(double db)
{
    m_output.aim(std::clamp(db, -kEqGainRangeDb, kEqGainRangeDb), m_glideSlices);
}

void ParametricEq::prepare(double sampleRate)
{
    m_sampleRate = sampleRate;
    m_glideSlices = std::max(1, static_cast<int>(std::lround(kGlideSeconds * sampleRate / kSlice)));
    reset();
}

void ParametricEq::reset()
{
    for (std::size_t i = 0; i < kEqBandCount; ++i) {
        Band &band = m_bands[i];
        band.freq.snap();
        band.gain.snap();
        band.q.snap();
        band.now = design(i);
        band.gliding = false;
        std::fill(std::begin(band.state), std::end(band.state), 0.0);
    }
    m_output.snap();
    m_gain = std::pow(10.0, m_output.value / 20.0);
    m_gainStep = 0.0;
    m_sliceLeft = 0;
}

EqFilter ParametricEq::design(std::size_t band) const
{
    const Band &b = m_bands[band];
    return designEqBand(kEqBands[band].shape, {std::exp2(b.freq.value), b.gain.value, std::exp2(b.q.value)}, m_sampleRate);
}

void ParametricEq::beginSlice()
{
    m_sliceLeft = kSlice;
    for (std::size_t i = 0; i < kEqBandCount; ++i) {
        Band &band = m_bands[i];
        if (band.gliding) {
            // Where the ramp was heading, without its rounding: a band back at flat is skipped again.
            band.now = band.next;
            band.gliding = false;
        }
        if (band.freq.left + band.gain.left + band.q.left == 0)
            continue;
        band.freq.advance();
        band.gain.advance();
        band.q.advance();
        band.next = design(i);
        const EqFilter &next = band.next;
        constexpr double scale = 1.0 / kSlice;
        band.step = {(next.g - band.now.g) * scale, (next.k - band.now.k) * scale, (next.hp - band.now.hp) * scale,
                     (next.bp - band.now.bp) * scale, (next.lp - band.now.lp) * scale};
        band.gliding = true;
    }
    if (m_gainStep != 0.0) {
        m_gain = std::pow(10.0, m_output.value / 20.0);
        m_gainStep = 0.0;
    }
    if (m_output.left > 0) {
        m_output.advance();
        m_gainStep = (std::pow(10.0, m_output.value / 20.0) - m_gain) / kSlice;
    }
}

// The trapezoidal state-variable filter of A. Simper ("Solving the continuous SVF equations using
// trapezoidal integration"), whose state stays valid while the coefficients move. Everything the
// loop touches is a local: through the members the compiler has to reload it for every sample.
void ParametricEq::run(Band &band, float *left, float *right, int frames)
{
    EqFilter f = band.now;
    double l1 = band.state[0], l2 = band.state[1], r1 = band.state[2], r2 = band.state[3];
    double a1 = 1.0 / (1.0 + f.g * (f.g + f.k));
    double a2 = f.g * a1;
    double a3 = f.g * a2;
    double m1 = f.bp - f.hp * f.k;
    double m2 = f.lp - f.hp;
    const bool gliding = band.gliding;
    const EqFilter step = band.step;
    if (!right)
        right = left;
    const bool stereo = right != left;

    for (int i = 0; i < frames; ++i) {
        if (gliding) {
            f.g += step.g;
            f.k += step.k;
            f.hp += step.hp;
            f.bp += step.bp;
            f.lp += step.lp;
            a1 = 1.0 / (1.0 + f.g * (f.g + f.k));
            a2 = f.g * a1;
            a3 = f.g * a2;
            m1 = f.bp - f.hp * f.k;
            m2 = f.lp - f.hp;
        }
        const double xl = left[i];
        const double xr = right[i];
        const double hl = xl - l2;
        const double hr = xr - r2;
        const double bl = a1 * l1 + a2 * hl;
        const double br = a1 * r1 + a2 * hr;
        const double ll = l2 + a2 * l1 + a3 * hl;
        const double lr = r2 + a2 * r1 + a3 * hr;
        l1 = 2.0 * bl - l1;
        r1 = 2.0 * br - r1;
        l2 = 2.0 * ll - l2;
        r2 = 2.0 * lr - r2;
        left[i] = static_cast<float>(f.hp * xl + m1 * bl + m2 * ll);
        if (stereo)
            right[i] = static_cast<float>(f.hp * xr + m1 * br + m2 * lr);
    }

    band.now = f;
    // Silence rings down to nothing instead of into denormals.
    const auto settled = [](double v) { return std::abs(v) < 1e-20 ? 0.0 : v; };
    band.state[0] = settled(l1);
    band.state[1] = settled(l2);
    band.state[2] = settled(r1);
    band.state[3] = settled(r2);
}

void ParametricEq::process(float *left, float *right, int frames)
{
    for (int offset = 0; offset < frames;) {
        if (m_sliceLeft == 0)
            beginSlice();
        // Settled, the slices no longer matter and the whole block runs at once.
        bool moving = m_gainStep != 0.0 || m_output.left > 0;
        for (const Band &band : m_bands)
            moving = moving || band.gliding || band.freq.left + band.gain.left + band.q.left > 0;
        const int count = moving ? std::min(frames - offset, m_sliceLeft) : frames - offset;
        float *l = left + offset;
        float *r = right ? right + offset : nullptr;

        for (Band &band : m_bands) {
            if (band.gliding || !band.now.isIdentity())
                run(band, l, r, count);
            else
                std::fill(std::begin(band.state), std::end(band.state), 0.0);
        }
        if (m_gain != 1.0 || m_gainStep != 0.0) {
            double gain = m_gain;
            const double step = m_gainStep;
            for (int i = 0; i < count; ++i) {
                gain += step;
                l[i] = static_cast<float>(l[i] * gain);
                if (r)
                    r[i] = static_cast<float>(r[i] * gain);
            }
            m_gain = gain;
        }

        // Slices keep counting from the last reset, so the block size never decides where one starts.
        m_sliceLeft = (m_sliceLeft - count % kSlice + kSlice) % kSlice;
        offset += count;
    }
}

} // namespace drift
