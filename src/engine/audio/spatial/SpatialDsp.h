#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

// What SpatialSource and SpatialRoomBus both build their filters and mixes from.
namespace drift {

inline constexpr size_t kInterpolationTaps = 16; // of a fractional delay
inline constexpr float kRearDullDb = 4.0f;       // speakers cannot play "behind", so they play it duller

// Lanes frames of y[n] += sum of h[k] x[n - k]. The sums stay in registers until they are complete.
template <size_t Lanes>
[[gnu::always_inline]] inline void convolveFrames(const float *x, const float *h, size_t taps, float *y)
{
    float sum[Lanes] = {};
    for (size_t k = 0; k < taps; ++k) {
        const float *q = x - k;
        for (size_t lane = 0; lane < Lanes; ++lane)
            sum[lane] += h[k] * q[lane];
    }
    for (size_t lane = 0; lane < Lanes; ++lane)
        y[lane] += sum[lane];
}

[[gnu::always_inline]] inline void convolveInline(const float *x, const float *h, size_t taps, float *y, size_t frames)
{
    size_t n = 0;
    for (; n + 32 <= frames; n += 32)
        convolveFrames<32>(x + n, h, taps, y + n);
    for (; n + 16 <= frames; n += 16)
        convolveFrames<16>(x + n, h, taps, y + n);
    for (; n + 4 <= frames; n += 4)
        convolveFrames<4>(x + n, h, taps, y + n);
    for (; n < frames; ++n)
        convolveFrames<1>(x + n, h, taps, y + n);
}

// These filters are most of the cost of 3D sound, and x86 builds have to run without AVX. The same
// loops compiled twice give the same bits, because nothing here is allowed to fuse (-ffp-contract).
#if defined(__x86_64__) && defined(__GNUC__)
[[gnu::target("avx2")]] inline void convolveAvx2(const float *x, const float *h, size_t taps, float *y, size_t frames)
{
    convolveInline(x, h, taps, y, frames);
}
inline const bool kHasAvx2 = __builtin_cpu_supports("avx2");
#endif

// Adds x through the filter to y; reads the taps - 1 samples before x too. Every width adds a frame's
// products in the same order, so its value does not depend on the block it is in.
inline void convolve(const float *x, const float *h, size_t taps, float *y, size_t frames)
{
#if defined(__x86_64__) && defined(__GNUC__)
    if (kHasAvx2)
        return convolveAvx2(x, h, taps, y, frames);
#endif
    convolveInline(x, h, taps, y, frames);
}

inline size_t roundUp8(size_t n)
{
    return (n + 7) / 8 * 8;
}

// Windowed sinc that delays by kInterpolationTaps / 2 - 1 + fraction frames.
inline std::array<double, kInterpolationTaps> fractionalDelay(double fraction)
{
    std::array<double, kInterpolationTaps> taps{};
    double sum = 0.0;
    for (size_t k = 0; k < kInterpolationTaps; ++k) {
        const double x = double(k) - (double(kInterpolationTaps) / 2.0 - 1.0) - fraction;
        const double wx = std::numbers::pi * x;
        const double window = std::pow(std::cos(wx / double(kInterpolationTaps)), 2.0);
        taps[k] = (std::abs(x) < 1.0e-9 ? 1.0 : std::sin(wx) / wx) * window;
        sum += taps[k];
    }
    for (double &tap : taps)
        tap /= sum;
    return taps;
}

// Pole of the unity-gain one-pole low-pass that is `db` down at 10 kHz.
inline float dullingPole(float db, double sampleRate)
{
    constexpr double kReferenceHz = 10000.0;
    const double hz = std::min(kReferenceHz, 0.4 * sampleRate);
    const double g = std::pow(10.0, -double(db) * hz / kReferenceHz / 10.0);
    if (g > 0.99999)
        return 0.0f;
    const double b = 1.0 - g * std::cos(2.0 * std::numbers::pi * hz / sampleRate);
    const double pole = (b - std::sqrt(b * b - (1.0 - g) * (1.0 - g))) / (1.0 - g);
    return static_cast<float>(std::min(pole, 0.97));
}

// Filtering the filter instead of the signal keeps the whole chain finite.
inline void applyPole(float *taps, size_t count, float pole)
{
    if (pole == 0.0f)
        return;
    float state = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        state = (1.0f - pole) * taps[i] + pole * state;
        taps[i] = state;
    }
}

// Equal power for a left and a right speaker, scaled so that the centre keeps its level in each.
inline std::array<float, 2> panGains(float lateral)
{
    const float angle = (std::clamp(lateral, -1.0f, 1.0f) + 1.0f) * std::numbers::pi_v<float> / 4.0f;
    return {std::numbers::sqrt2_v<float> * std::cos(angle), std::numbers::sqrt2_v<float> * std::sin(angle)};
}

} // namespace drift
