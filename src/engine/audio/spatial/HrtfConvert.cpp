#include "engine/audio/spatial/HrtfConvert.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <numeric>

namespace drift {

namespace {

constexpr size_t kFft = 8192;
constexpr size_t kBins = kFft / 2 + 1;
constexpr double kRate = HrtfSet::kSourceRate;
constexpr size_t kMaxDirections = 512;
constexpr size_t kFadeTaps = 16;
constexpr double kDegree = std::numbers::pi / 180.0;
// A gap wider than this leaves nothing to interpolate from. Below the listener it is normal: the
// stand and the floor are in the way.
constexpr double kMaxGap = 35.0 * kDegree;
constexpr float kMustCoverAbove = -0.3f; // sine of the elevation

using Complex = std::complex<double>;
using Spectrum = std::vector<Complex>;       // kFft
using Magnitude = std::vector<double>;       // natural log, kBins

double dot(const Vec3 &a, const Vec3 &b)
{
    return double(a.x) * b.x + double(a.y) * b.y + double(a.z) * b.z;
}

double angleBetween(const Vec3 &a, const Vec3 &b)
{
    return std::acos(std::clamp(dot(a, b), -1.0, 1.0));
}

void fft(Spectrum &x, bool inverse)
{
    static const Spectrum turns = [] {
        Spectrum t(kFft / 2);
        for (size_t i = 0; i < t.size(); ++i)
            t[i] = std::polar(1.0, -2.0 * std::numbers::pi * double(i) / double(kFft));
        return t;
    }();
    for (size_t i = 1, j = 0; i < kFft; ++i) {
        size_t bit = kFft / 2;
        for (; j & bit; bit /= 2)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(x[i], x[j]);
    }
    for (size_t size = 2; size <= kFft; size *= 2) {
        const size_t step = kFft / size;
        for (size_t start = 0; start < kFft; start += size) {
            for (size_t k = 0; k < size / 2; ++k) {
                const Complex turn = inverse ? std::conj(turns[k * step]) : turns[k * step];
                Complex &a = x[start + k];
                Complex &b = x[start + k + size / 2];
                // Written out: std::complex multiplication checks for infinities.
                const Complex c(b.real() * turn.real() - b.imag() * turn.imag(),
                                b.real() * turn.imag() + b.imag() * turn.real());
                b = a - c;
                a += c;
            }
        }
    }
    if (inverse) {
        for (Complex &v : x)
            v /= double(kFft);
    }
}

Spectrum spectrumOf(const float *x, size_t count)
{
    Spectrum s(kFft);
    for (size_t i = 0; i < std::min(count, kFft); ++i)
        s[i] = double(x[i]);
    fft(s, false);
    return s;
}

Magnitude logMagnitude(const Spectrum &s)
{
    double top = 0.0;
    for (size_t k = 0; k < kBins; ++k)
        top = std::max(top, std::abs(s[k]));
    Magnitude m(kBins);
    for (size_t k = 0; k < kBins; ++k)
        m[k] = std::log(std::max(std::abs(s[k]), std::max(top * 1.0e-5, 1.0e-30)));
    return m;
}

// The spectrum of the causal filter with this magnitude and the least delay, through the cepstrum.
Spectrum minimumPhase(const Magnitude &magnitude)
{
    Spectrum s(kFft);
    for (size_t k = 0; k < kFft; ++k)
        s[k] = magnitude[k < kBins ? k : kFft - k];
    fft(s, true);
    for (size_t i = 1; i < kFft / 2; ++i)
        s[i] = 2.0 * s[i].real();
    std::fill(s.begin() + kFft / 2 + 1, s.end(), Complex{});
    fft(s, false);
    for (Complex &v : s)
        v = std::exp(v);
    return s;
}

// Frames by which `heard` trails `reference`, from the peak of their cross-correlation below 3 kHz.
double lag(const Spectrum &heard, const Spectrum &reference, double sampleRate)
{
    const double binHz = sampleRate / double(kFft);
    std::vector<Complex> cross;
    for (size_t k = 0; k < kBins; ++k) {
        const double weight = std::exp(-std::pow(double(k) * binHz / 3000.0, 4.0));
        if (weight < 1.0e-8)
            break;
        cross.push_back(heard[k] * std::conj(reference[k]) * weight);
    }
    Spectrum whole(kFft);
    for (size_t k = 0; k < cross.size(); ++k) {
        whole[k] = cross[k];
        if (k > 0 && k < kFft / 2)
            whole[kFft - k] = std::conj(cross[k]);
    }
    fft(whole, true);
    const auto peak = std::max_element(whole.begin(), whole.end(),
                                       [](const Complex &a, const Complex &b) { return a.real() < b.real(); });
    double centre = double(peak - whole.begin());
    if (centre > double(kFft) / 2.0)
        centre -= double(kFft);

    // Then between the frames, sixteen steps to each.
    constexpr int kSteps = 16;
    const auto at = [&](double t) {
        const double angle = 2.0 * std::numbers::pi * t / double(kFft);
        const Complex turn = std::polar(1.0, angle);
        Complex phase = 1.0;
        double sum = 0.0;
        for (const Complex &c : cross) {
            sum += c.real() * phase.real() - c.imag() * phase.imag();
            phase = {phase.real() * turn.real() - phase.imag() * turn.imag(),
                     phase.real() * turn.imag() + phase.imag() * turn.real()};
        }
        return sum;
    };
    std::array<double, 2 * kSteps + 1> fine{};
    for (int i = -kSteps; i <= kSteps; ++i)
        fine[size_t(i + kSteps)] = at(centre + double(i) / kSteps);
    const size_t top = std::clamp<size_t>(size_t(std::max_element(fine.begin(), fine.end()) - fine.begin()), 1, 2 * kSteps - 1);
    const double bend = fine[top - 1] - 2.0 * fine[top] + fine[top + 1];
    const double shift = bend < 0.0 ? 0.5 * (fine[top - 1] - fine[top + 1]) / bend : 0.0;
    return centre + (double(top) - kSteps + std::clamp(shift, -0.5, 0.5)) / kSteps;
}

// Points spread evenly over the sphere.
std::vector<Vec3> evenDirections(size_t count)
{
    std::vector<Vec3> out(count);
    for (size_t i = 0; i < count; ++i) {
        const double y = 1.0 - (2.0 * double(i) + 1.0) / double(count);
        const double flat = std::sqrt(1.0 - y * y);
        const double turn = double(i) * std::numbers::pi * (3.0 - std::sqrt(5.0));
        out[i] = {float(flat * std::cos(turn)), float(y), float(flat * std::sin(turn))};
    }
    return out;
}

// The measurements at the distance most of them have.
std::vector<size_t> oneDistance(const std::vector<Vec3> &positions)
{
    std::vector<float> distances;
    for (const Vec3 &p : positions)
        distances.push_back(length(p));
    std::vector<float> sorted = distances;
    std::sort(sorted.begin(), sorted.end());
    constexpr float kTolerance = 1.05f;
    float best = 0.0f;
    size_t most = 0;
    for (size_t from = 0, to = 0; from < sorted.size(); ++from) {
        while (to < sorted.size() && sorted[to] <= sorted[from] * kTolerance)
            ++to;
        if (to - from >= most && sorted[from] > 0.0f) {
            most = to - from;
            best = sorted[from];
        }
    }
    std::vector<size_t> chosen;
    for (size_t i = 0; i < positions.size(); ++i) {
        if (best > 0.0f && distances[i] >= best && distances[i] <= best * kTolerance)
            chosen.push_back(i);
    }
    return chosen;
}

// Straight ahead, behind, to the sides and above first, where a set has them; then always the one
// furthest from all chosen so far.
std::vector<size_t> spread(const std::vector<Vec3> &directions, const std::vector<size_t> &from)
{
    std::vector<size_t> chosen;
    std::vector<double> nearest(from.size(), -2.0); // cosine to the closest chosen one
    const double tooClose = std::cos(1.0 * kDegree);
    const auto choose = [&](size_t i) {
        chosen.push_back(from[i]);
        for (size_t k = 0; k < from.size(); ++k)
            nearest[k] = std::max(nearest[k], dot(directions[from[k]], directions[from[i]]));
    };
    for (const Vec3 &wanted : {Vec3{0, 0, 1}, Vec3{0, 0, -1}, Vec3{1, 0, 0}, Vec3{-1, 0, 0}, Vec3{0, 1, 0}}) {
        size_t best = 0;
        for (size_t k = 1; k < from.size(); ++k) {
            if (dot(directions[from[k]], wanted) > dot(directions[from[best]], wanted))
                best = k;
        }
        if (nearest[best] < tooClose && dot(directions[from[best]], wanted) > std::cos(3.0 * kDegree))
            choose(best);
    }
    if (chosen.empty())
        choose(0);
    while (chosen.size() < std::min(kMaxDirections, from.size())) {
        const size_t next = size_t(std::min_element(nearest.begin(), nearest.end()) - nearest.begin());
        if (nearest[next] > tooClose)
            break;
        choose(next);
    }
    return chosen;
}

// How loud pink noise is through a filter, as power against the noise alone: ITU-R BS.1770, whose
// two weighting filters are defined at 48 kHz.
double pinkLoudness(const Spectrum &s)
{
    double sum = 0.0;
    double weights = 0.0;
    for (size_t k = 1; k < kBins; ++k) {
        const double hz = double(k) * kRate / double(kFft);
        if (hz < 20.0)
            continue;
        const Complex z = std::polar(1.0, -2.0 * std::numbers::pi * double(k) / double(kFft));
        const Complex head = (1.53512485958697 - 2.69169618940638 * z + 1.19839281085285 * z * z)
                             / (1.0 - 1.69065929318241 * z + 0.73248077421585 * z * z);
        const Complex bass = (1.0 - 2.0 * z + z * z) / (1.0 - 1.99004745483398 * z + 0.99007225036621 * z * z);
        const double weight = std::norm(head * bass) / hz;
        sum += weight * std::norm(s[k]);
        weights += weight;
    }
    return sum / weights;
}

} // namespace

std::expected<HrtfData, HrirProblem> convertHrirs(const HrirMeasurement &in)
{
    std::vector<Vec3> all;
    all.reserve(in.positions.size());
    for (const Vec3 &p : in.positions) {
        const float r = std::max(length(p), 1.0e-9f);
        all.push_back({p.x / r, p.y / r, p.z / r});
    }
    const std::vector<size_t> chosen = in.positions.empty() ? std::vector<size_t>{} : spread(all, oneDistance(in.positions));
    if (chosen.size() < 24)
        return std::unexpected(HrirProblem::TooFewDirections);
    const size_t count = chosen.size();
    HrtfData out;
    for (const size_t i : chosen)
        out.directions.push_back(all[i]);

    // How much of the sphere each direction stands for, and whether any of it is left out.
    std::vector<double> share(count, 0.0);
    for (const Vec3 &d : evenDirections(4096)) {
        size_t best = 0;
        for (size_t i = 1; i < count; ++i) {
            if (dot(out.directions[i], d) > dot(out.directions[best], d))
                best = i;
        }
        if (angleBetween(out.directions[best], d) <= kMaxGap)
            share[best] += 1.0;
        else if (d.y > kMustCoverAbove)
            return std::unexpected(HrirProblem::Gaps);
    }

    // Magnitudes at 48 kHz, and arrival times at the file's own rate.
    std::array<std::vector<Magnitude>, 2> magnitudes;
    std::vector<double> lateLeft(count); // seconds by which the left ear hears it after the right one
    const double fileBinHz = in.sampleRate / double(kFft);
    const double topHz = 0.92 * in.sampleRate / 2.0; // above it there is only the converters' filter
    for (size_t d = 0; d < count; ++d) {
        std::array<double, 2> arrival{};
        for (size_t e = 0; e < 2; ++e) {
            const float *response = &in.responses[(chosen[d] * 2 + e) * in.taps];
            const float loudest = std::abs(*std::max_element(
                response, response + in.taps, [](float a, float b) { return std::abs(a) < std::abs(b); }));
            if (!(loudest > 1.0e-7f))
                return std::unexpected(HrirProblem::Silent);
            const Spectrum heard = spectrumOf(response, in.taps);
            const Magnitude own = logMagnitude(heard);
            arrival[e] = lag(heard, minimumPhase(own), in.sampleRate) / in.sampleRate + in.delays[chosen[d]][e];

            Magnitude m(kBins);
            for (size_t k = 0; k < kBins; ++k) {
                // A head does not shade the bass, and what a short recording says about it is noise.
                const double hz = std::clamp(double(k) * kRate / double(kFft), 150.0, topHz);
                const double at = hz / fileBinHz;
                const size_t low = std::min(static_cast<size_t>(at), kBins - 2);
                m[k] = std::lerp(own[low], own[low + 1], at - double(low));
            }
            magnitudes[e].push_back(std::move(m));
        }
        lateLeft[d] = arrival[0] - arrival[1];
    }

    // What all directions have in common is the microphones, the loudspeaker and the ear canal, not
    // where a sound is. Many sets come without it; taking out what is left puts all on one footing.
    std::vector<double> diffuse(kBins, 0.0);
    for (size_t e = 0; e < 2; ++e) {
        for (size_t d = 0; d < count; ++d) {
            for (size_t k = 0; k < kBins; ++k)
                diffuse[k] += share[d] * std::exp(2.0 * magnitudes[e][d][k]);
        }
    }
    std::vector<double> sums(kBins + 1, 0.0);
    std::partial_sum(diffuse.begin(), diffuse.end(), sums.begin() + 1);
    Magnitude common(kBins);
    for (size_t k = 0; k < kBins; ++k) {
        const size_t low = static_cast<size_t>(double(k) / 1.12);
        const size_t high = std::min(static_cast<size_t>(double(k) * 1.12) + 1, kBins);
        common[k] = 0.5 * std::log((sums[high] - sums[low]) / double(high - low) + 1.0e-60);
    }
    const auto binOf = [](double hz) { return static_cast<size_t>(hz * double(kFft) / kRate); };
    const double middle = common[binOf(1000.0)];
    constexpr double kLimit = 2.76; // 24 dB, so that a dead loudspeaker band does not become noise
    const size_t last = binOf(std::min(16000.0, topHz));
    for (size_t k = 0; k < kBins; ++k)
        common[k] = std::clamp(common[std::min(k, last)], middle - kLimit, middle + kLimit);

    for (size_t e = 0; e < 2; ++e) {
        for (Magnitude &m : magnitudes[e]) {
            for (size_t k = 0; k < kBins; ++k)
                m[k] -= common[k];
        }
    }

    // One bad correlation peak would make a source jump as it passes.
    std::vector<double> repaired = lateLeft;
    for (size_t d = 0; d < count; ++d) {
        std::vector<size_t> others(count);
        std::iota(others.begin(), others.end(), size_t{0});
        std::partial_sort(others.begin(), others.begin() + 7, others.end(), [&](size_t a, size_t b) {
            return dot(out.directions[a], out.directions[d]) > dot(out.directions[b], out.directions[d]);
        });
        std::array<double, 6> around{}; // others[0] is d itself
        for (size_t i = 0; i < around.size(); ++i)
            around[i] = lateLeft[others[i + 1]];
        std::sort(around.begin(), around.end());
        const double expected = 0.5 * (around[2] + around[3]);
        if (std::abs(lateLeft[d] - expected) > 200.0e-6)
            repaired[d] = expected;
    }
    double right = 0.0;
    double left = 0.0;
    size_t rights = 0;
    size_t lefts = 0;
    for (size_t d = 0; d < count; ++d) {
        if (std::abs(out.directions[d].x) < 0.7f)
            continue;
        (out.directions[d].x > 0.0f ? right : left) += repaired[d];
        ++(out.directions[d].x > 0.0f ? rights : lefts);
    }
    right /= double(std::max<size_t>(rights, 1));
    left /= double(std::max<size_t>(lefts, 1));
    if (!(right > 200.0e-6 && right < 1100.0e-6 && left < -200.0e-6 && left > -1100.0e-6))
        return std::unexpected(HrirProblem::Timing);
    for (const double late : repaired) {
        const double offset = std::clamp(0.5 * late, -0.95 * HrtfSet::kMaxArrivalOffset, 0.95 * HrtfSet::kMaxArrivalOffset);
        out.offsets[0].push_back(float(offset));
        out.offsets[1].push_back(float(-offset));
    }

    // Below the lowest measurements a sound keeps their average, straight down included.
    const Vec3 down{0.0f, -1.0f, 0.0f};
    float lowest = 1.0f;
    double closest = std::numbers::pi;
    for (const Vec3 &d : out.directions) {
        lowest = std::min(lowest, d.y);
        closest = std::min(closest, angleBetween(d, down));
    }
    if (closest > 15.0 * kDegree) {
        for (size_t e = 0; e < 2; ++e) {
            Magnitude mean(kBins, 0.0);
            size_t ring = 0;
            for (size_t d = 0; d < count; ++d) {
                if (out.directions[d].y > lowest + 0.1f)
                    continue;
                ++ring;
                for (size_t k = 0; k < kBins; ++k)
                    mean[k] += magnitudes[e][d][k];
            }
            for (double &x : mean)
                x /= double(ring);
            magnitudes[e].push_back(std::move(mean));
            out.offsets[e].push_back(0.0f);
        }
        out.directions.push_back(down);
    }

    for (size_t e = 0; e < 2; ++e) {
        for (const Magnitude &m : magnitudes[e]) {
            Spectrum s = minimumPhase(m);
            fft(s, true);
            for (size_t k = 0; k < HrtfSet::kSourceTaps; ++k) {
                const double into = double(k + kFadeTaps) - double(HrtfSet::kSourceTaps) + 0.5;
                const double fade = into > 0.0 ? 0.5 + 0.5 * std::cos(std::numbers::pi * into / double(kFadeTaps)) : 1.0;
                out.filters[e].push_back(float(s[k].real() * fade));
            }
        }
    }

    // As loud straight ahead as without a head, over both ears.
    SphereMesh mesh;
    if (!mesh.build(out.directions, SphereMesh::triangulate(out.directions)))
        return std::unexpected(HrirProblem::Gaps);
    const SphereMesh::Point front = mesh.locate({0.0f, 0.0f, 1.0f});
    double power = 0.0;
    for (size_t e = 0; e < 2; ++e) {
        std::array<float, HrtfSet::kSourceTaps> filter{};
        for (size_t c = 0; c < 3; ++c) {
            for (size_t k = 0; k < filter.size(); ++k)
                filter[k] += front.weight[c] * out.filters[e][front.corner[c] * filter.size() + k];
        }
        power += 0.5 * pinkLoudness(spectrumOf(filter.data(), filter.size()));
    }
    const float gain = float(1.0 / std::sqrt(power));
    float top = 0.0f;
    for (std::vector<float> &ear : out.filters) {
        for (float &tap : ear) {
            tap *= gain;
            top = std::max(top, std::abs(tap));
        }
    }
    if (!std::isfinite(gain) || !std::isfinite(top) || top > 100.0f)
        return std::unexpected(HrirProblem::Silent);
    return out;
}

} // namespace drift
