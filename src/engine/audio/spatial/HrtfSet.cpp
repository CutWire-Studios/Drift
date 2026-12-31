#include "engine/audio/spatial/HrtfSet.h"

#include "engine/audio/spatial/SpatialDsp.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
#include <utility>

namespace drift {

namespace {

constexpr uint32_t kMagic = 0x54524844u; // "DHRT"
constexpr uint32_t kVersion = 2;
constexpr size_t kHeaderBytes = 24;

class Reader
{
public:
    explicit Reader(std::span<const std::byte> bytes)
        : m_bytes(bytes)
    {
    }
    uint16_t u16()
    {
        const uint32_t low = std::to_integer<uint32_t>(m_bytes[m_at]);
        const uint32_t high = std::to_integer<uint32_t>(m_bytes[m_at + 1]);
        m_at += 2;
        return static_cast<uint16_t>(low | (high << 8));
    }
    uint32_t u32()
    {
        const uint32_t low = u16();
        return low | (static_cast<uint32_t>(u16()) << 16);
    }
    float f32() { return std::bit_cast<float>(u32()); }

private:
    std::span<const std::byte> m_bytes;
    size_t m_at = 0;
};

class Writer
{
public:
    void u16(uint16_t x)
    {
        bytes.push_back(static_cast<std::byte>(x & 0xff));
        bytes.push_back(static_cast<std::byte>(x >> 8));
    }
    void u32(uint32_t x)
    {
        u16(static_cast<uint16_t>(x & 0xffff));
        u16(static_cast<uint16_t>(x >> 16));
    }
    void f32(float x) { u32(std::bit_cast<uint32_t>(x)); }

    std::vector<std::byte> bytes;
};

double besselI0(double x)
{
    double sum = 1.0;
    double term = 1.0;
    for (int k = 1; k < 32; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }
    return sum;
}

double sinc(double x)
{
    return std::abs(x) < 1.0e-9 ? 1.0 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
}

constexpr int kResampleHalf = 16; // sinc lobes each side

// How the 48 kHz filters map to another rate.
struct Resampling
{
    double ratio;
    double cutoff; // below the source rate the kernel stretches to stay under the new Nyquist
    double half;   // in source samples
    size_t lead;
    size_t taps;

    explicit Resampling(double sampleRate)
        : ratio(sampleRate / HrtfSet::kSourceRate)
        , cutoff(std::min(1.0, ratio))
        , half(kResampleHalf / cutoff)
        , lead(ratio == 1.0 ? 0 : static_cast<size_t>(std::ceil(half * ratio)))
        , taps(ratio == 1.0 ? HrtfSet::kSourceTaps
                            : (static_cast<size_t>(std::ceil(double(HrtfSet::kSourceTaps) * ratio)) + lead + 7) / 8 * 8)
    {
    }
};

} // namespace

int HrtfSet::taps(double sampleRate)
{
    return static_cast<int>(Resampling(sampleRate).taps);
}

int HrtfSet::leadFrames(double sampleRate)
{
    return static_cast<int>(Resampling(sampleRate).lead);
}

int HrtfSet::centreDelay(double sampleRate)
{
    return static_cast<int>(std::ceil(double(kMaxArrivalOffset) * sampleRate)) + int(kInterpolationTaps / 2);
}

std::shared_ptr<const HrtfSet> HrtfSet::load(std::span<const std::byte> bytes, double sampleRate,
                                             std::string *error)
{
    std::string ignored;
    std::string &reason = error ? *error : ignored;
    if (!(sampleRate >= 4000.0 && sampleRate <= 768000.0)) {
        reason = "unsupported sample rate";
        return nullptr;
    }
    if (bytes.size() < kHeaderBytes) {
        reason = "not an HRTF asset";
        return nullptr;
    }
    Reader in(bytes);
    if (in.u32() != kMagic) {
        reason = "not an HRTF asset";
        return nullptr;
    }
    if (in.u32() != kVersion) {
        reason = "unknown HRTF asset version";
        return nullptr;
    }
    const uint32_t rate = in.u32();
    const size_t taps = in.u32();
    const size_t directions = in.u32();
    const size_t triangles = in.u32();
    if (rate != kSourceRate || taps != kSourceTaps || directions < 4 || directions > 16384
        || triangles != 2 * directions - 4
        || bytes.size() != kHeaderBytes + directions * 28 + triangles * 6 + directions * taps * 4) {
        reason = "damaged HRTF asset";
        return nullptr;
    }

    std::vector<Vec3> vectors(directions);
    bool valid = true;
    for (Vec3 &v : vectors) {
        v.x = in.f32();
        v.y = in.f32();
        v.z = in.f32();
        valid = valid && std::abs(length(v) - 1.0f) < 1.0e-3f;
    }
    std::shared_ptr<HrtfSet> set(new HrtfSet);
    for (OneEar &ear : set->m_ears) {
        ear.offsets.resize(directions);
        for (float &offset : ear.offsets) {
            offset = in.f32();
            valid = valid && std::abs(offset) <= kMaxArrivalOffset;
        }
    }
    std::array<std::vector<float>, 2> scales;
    for (std::vector<float> &ear : scales) {
        ear.resize(directions);
        for (float &scale : ear) {
            scale = in.f32();
            valid = valid && scale > 0.0f && scale < 1.0f;
        }
    }
    std::vector<SphereMesh::Corners> corners(triangles);
    for (SphereMesh::Corners &triangle : corners) {
        for (uint16_t &corner : triangle) {
            corner = in.u16();
            valid = valid && corner < directions;
        }
    }
    if (!valid) {
        reason = "damaged HRTF asset";
        return nullptr;
    }
    if (!set->m_mesh.build(vectors, corners)) {
        reason = "damaged HRTF triangulation";
        return nullptr;
    }

    const Resampling map(sampleRate);
    const bool sameRate = map.ratio == 1.0;
    set->m_sampleRate = sampleRate;
    set->m_taps = map.taps;

    // One row of source weights per output tap.
    std::vector<float> kernel;
    if (!sameRate) {
        kernel.resize(map.taps * taps);
        constexpr double kBeta = 7.0;
        for (size_t n = 0; n < map.taps; ++n) {
            const double t = (double(n) - double(map.lead)) / map.ratio;
            for (size_t k = 0; k < taps; ++k) {
                const double x = (t - double(k)) / map.half;
                if (std::abs(x) < 1.0) {
                    const double window = besselI0(kBeta * std::sqrt(1.0 - x * x)) / besselI0(kBeta);
                    kernel[n * taps + k] =
                        static_cast<float>(sinc(map.cutoff * (t - double(k))) * map.cutoff * window / map.ratio);
                }
            }
        }
    }
    const auto resample = [&](const std::array<float, kSourceTaps> &source, float *out) {
        if (sameRate) {
            std::copy(source.begin(), source.end(), out);
            return;
        }
        for (size_t n = 0; n < map.taps; ++n) {
            float sum = 0.0f;
            for (size_t k = 0; k < taps; ++k)
                sum += kernel[n * taps + k] * source[k];
            out[n] = sum;
        }
    };

    std::array<float, kSourceTaps> source{};
    for (size_t e = 0; e < 2; ++e) {
        std::vector<float> &filters = set->m_ears[e].filters;
        filters.resize(directions * map.taps);
        for (size_t d = 0; d < directions; ++d) {
            for (float &tap : source)
                tap = static_cast<float>(static_cast<int16_t>(in.u16())) * scales[e][d];
            resample(source, &filters[d * map.taps]);
        }
    }
    source.fill(0.0f);
    source[0] = 1.0f;
    set->m_flat.resize(map.taps);
    resample(source, set->m_flat.data());
    return set;
}

std::vector<std::byte> HrtfSet::write(const HrtfData &data)
{
    const size_t directions = data.directions.size();
    const std::vector<SphereMesh::Corners> triangles = SphereMesh::triangulate(data.directions);
    if (triangles.empty())
        return {};
    Writer out;
    out.u32(kMagic);
    out.u32(kVersion);
    out.u32(kSourceRate);
    out.u32(static_cast<uint32_t>(kSourceTaps));
    out.u32(static_cast<uint32_t>(directions));
    out.u32(static_cast<uint32_t>(triangles.size()));
    for (const Vec3 &v : data.directions) {
        out.f32(v.x);
        out.f32(v.y);
        out.f32(v.z);
    }
    for (const std::vector<float> &offsets : data.offsets) {
        for (const float offset : offsets)
            out.f32(offset);
    }
    std::array<std::vector<float>, 2> scales;
    for (size_t e = 0; e < 2; ++e) {
        for (size_t d = 0; d < directions; ++d) {
            float peak = 1.0e-6f;
            for (size_t k = 0; k < kSourceTaps; ++k)
                peak = std::max(peak, std::abs(data.filters[e][d * kSourceTaps + k]));
            scales[e].push_back(peak / 32767.0f);
            out.f32(scales[e].back());
        }
    }
    for (const SphereMesh::Corners &triangle : triangles) {
        for (const uint16_t corner : triangle)
            out.u16(corner);
    }
    for (size_t e = 0; e < 2; ++e) {
        for (size_t i = 0; i < directions * kSourceTaps; ++i) {
            const long value = std::lround(data.filters[e][i] / scales[e][i / kSourceTaps]);
            out.u16(static_cast<uint16_t>(static_cast<int16_t>(std::clamp(value, -32767L, 32767L))));
        }
    }
    return std::move(out.bytes);
}

float HrtfSet::interpolate(const Vec3 &direction, Ear ear, float *filter) const
{
    const SphereMesh::Point point = m_mesh.locate(direction);
    const OneEar &side = m_ears[ear == Ear::Left ? 0 : 1];
    const std::array<float, 3> &w = point.weight;
    const SphereMesh::Corners &corner = point.corner;
    const float *a = &side.filters[corner[0] * m_taps];
    const float *b = &side.filters[corner[1] * m_taps];
    const float *c = &side.filters[corner[2] * m_taps];
    for (size_t i = 0; i < m_taps; ++i)
        filter[i] = w[0] * a[i] + w[1] * b[i] + w[2] * c[i];
    return w[0] * side.offsets[corner[0]] + w[1] * side.offsets[corner[1]] + w[2] * side.offsets[corner[2]];
}

} // namespace drift
