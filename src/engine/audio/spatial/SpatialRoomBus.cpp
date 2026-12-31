#include "engine/audio/spatial/SpatialRoomBus.h"

#include "engine/audio/spatial/SpatialDsp.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace drift {

namespace {

// The diffusers and the first trip round the network come before the decay does.
constexpr double kBuildUpSeconds = 0.25;

// Where the reverb's eight lines arrive from, as SpatialSends::directions(): the six to the sides, and
// up in front and behind.
constexpr std::array<size_t, 8> kLateDirections{1, 7, 2, 6, 3, 5, 8, 10};

} // namespace

const std::array<Vec3, SpatialSends::kDirections> &SpatialSends::directions()
{
    static const std::array<Vec3, kDirections> all = [] {
        std::array<Vec3, kDirections> d;
        for (size_t i = 0; i < 8; ++i)
            d[i] = toCartesian({float(i) * 45.0f, 0.0f, 1.0f});
        for (size_t i = 0; i < 4; ++i)
            d[8 + i] = toCartesian({float(i) * 90.0f, 45.0f, 1.0f});
        d[12] = {0.0f, 1.0f, 0.0f};
        for (size_t i = 0; i < 3; ++i)
            d[13 + i] = toCartesian({float(i) * 120.0f, -50.0f, 1.0f});
        return d;
    }();
    return all;
}

const SphereMesh &SpatialSends::mesh()
{
    static const SphereMesh mesh = [] {
        SphereMesh m;
        m.build(directions(), SphereMesh::triangulate(directions()));
        return m;
    }();
    return mesh;
}

void SpatialRoomBus::prepare(double sampleRate)
{
    m_sampleRate = sampleRate;
    const size_t centre = static_cast<size_t>(HrtfSet::centreDelay(sampleRate));
    m_taps = roundUp8(static_cast<size_t>(HrtfSet::taps(sampleRate)) + kInterpolationTaps);
    m_history = 2 * centre + m_taps;
    m_capacity = 0;
    m_sends.assign(kChannels * m_history, 0.0f);
    for (Bank &bank : m_banks)
        bank.taps.assign(SpatialSends::kDirections * 2 * m_taps, 0.0f);
    m_head.assign(static_cast<size_t>(HrtfSet::taps(sampleRate)), 0.0f);
    m_wanted = {SpatialOutput::Speakers, nullptr};
    fill(m_banks[m_bank], m_wanted);
    SpatialSends::mesh(); // built now, not by the first source that plays
    setRoom(m_room);
    m_reverb.prepare(sampleRate);
    reset();
}

void SpatialRoomBus::setRoom(const SpatialRoom &room)
{
    m_room = room;
    SpaceReverb::Parameters p;
    p.decaySeconds = room.decaySeconds;
    p.distance = 0.85f; // the sources render their own early reflections
    p.tone = room.tone;
    p.size = room.reverbSize;
    p.preDelayMs = room.preDelayMs;
    p.lowCutHz = room.lowCutHz;
    p.movement = 0.1f;
    m_reverb.setParameters(p);
}

void SpatialRoomBus::setOutput(SpatialOutput output, std::shared_ptr<const HrtfSet> hrtf)
{
    if (output == SpatialOutput::Speakers || (hrtf && hrtf->sampleRate() != m_sampleRate))
        hrtf.reset();
    m_wanted = {hrtf ? SpatialOutput::Binaural : SpatialOutput::Speakers, std::move(hrtf)};
}

void SpatialRoomBus::fill(Bank &bank, const Ears &ears)
{
    bank.ears = ears;
    std::fill(bank.taps.begin(), bank.taps.end(), 0.0f);
    const size_t centre = static_cast<size_t>(HrtfSet::centreDelay(m_sampleRate));
    const size_t lead = static_cast<size_t>(HrtfSet::leadFrames(m_sampleRate));
    for (size_t d = 0; d < SpatialSends::kDirections; ++d) {
        const Vec3 &direction = SpatialSends::directions()[d];
        for (size_t e = 0; e < 2; ++e) {
            float *taps = &bank.taps[(d * 2 + e) * m_taps];
            size_t &start = bank.delay[d * 2 + e];
            if (!ears.hrtf) {
                start = centre;
                taps[lead] = panGains(direction.x)[e];
                applyPole(taps, m_taps, dullingPole(kRearDullDb * std::max(0.0f, -direction.z), m_sampleRate));
                continue;
            }
            const double offset =
                double(ears.hrtf->interpolate(direction, e == 0 ? HrtfSet::Ear::Left : HrtfSet::Ear::Right, m_head.data()));
            const double delay = double(centre) + offset * m_sampleRate;
            const size_t whole = static_cast<size_t>(delay);
            const std::array<double, kInterpolationTaps> shift = fractionalDelay(delay - double(whole));
            start = whole - (kInterpolationTaps / 2 - 1);
            for (size_t k = 0; k < shift.size(); ++k) {
                for (size_t i = 0; i < m_head.size(); ++i)
                    taps[k + i] += static_cast<float>(shift[k]) * m_head[i];
            }
        }
    }
}

SpatialSends SpatialRoomBus::begin(int frames)
{
    const size_t count = static_cast<size_t>(frames);
    if (count > m_capacity) {
        std::vector<float> larger(kChannels * (m_history + count));
        const size_t stride = m_history + m_capacity;
        for (size_t c = 0; c < kChannels; ++c)
            std::copy_n(&m_sends[c * stride], m_history, &larger[c * (m_history + count)]);
        m_sends = std::move(larger);
        m_capacity = count;
    }
    const SpatialSends sends{m_sends.data() + m_history, m_history + m_capacity};
    for (size_t c = 0; c < kChannels; ++c)
        std::fill_n(sends.data + c * sends.stride, count, 0.0f);
    return sends;
}

void SpatialRoomBus::addEar(const Bank &bank, size_t ear, size_t frame, size_t frames, float *out) const
{
    const size_t stride = m_history + m_capacity;
    for (size_t d = 0; d < SpatialSends::kDirections; ++d) {
        const size_t filter = d * 2 + ear;
        convolve(&m_sends[d * stride + m_history + frame - bank.delay[filter]], &bank.taps[filter * m_taps], m_taps, out,
                 frames);
    }
}

void SpatialRoomBus::process(float *output, int frames)
{
    const size_t count = static_cast<size_t>(frames);
    const SpatialSends sends{m_sends.data() + m_history, m_history + m_capacity};

    size_t first = 0;
    if (!m_ringing) {
        // The reverb's slow movement runs from here. Starting it with the first sound, not with the
        // block that holds it, makes the block size irrelevant.
        const float *late = sends.late();
        first = static_cast<size_t>(std::find_if(late, late + count, [](float x) { return x != 0.0f; }) - late);
        if (first < count) {
            m_reverb.reset();
            m_ringing = true;
        }
    }
    if (m_ringing) {
        std::array<float *, kLateDirections.size()> lines{};
        for (size_t i = 0; i < lines.size(); ++i)
            lines[i] = sends.early(kLateDirections[i]) + first;
        const float *late = sends.late() + first;
        m_reverb.addLines(late, late, lines, static_cast<int>(count - first));
    }

    if (m_fadeLeft == 0 && m_wanted != m_banks[m_bank].ears) {
        fill(m_banks[1 - m_bank], m_wanted);
        if (m_fresh)
            m_bank = 1 - m_bank;
        else
            m_fadeLeft = kFadeFrames;
    }
    m_fresh = false;
    for (size_t at = 0; at < count;) {
        const size_t part = std::min({kChunk, count - at, m_fadeLeft ? m_fadeLeft : kChunk});
        for (size_t e = 0; e < 2; ++e) {
            std::array<float, kChunk> now{};
            addEar(m_banks[m_bank], e, at, part, now.data());
            if (m_fadeLeft) {
                std::array<float, kChunk> next{};
                addEar(m_banks[1 - m_bank], e, at, part, next.data());
                for (size_t n = 0; n < part; ++n) {
                    const float t = 1.0f - static_cast<float>(m_fadeLeft - n) / float(kFadeFrames);
                    now[n] += t * (next[n] - now[n]);
                }
            }
            for (size_t n = 0; n < part; ++n)
                output[2 * (at + n) + e] += now[n];
        }
        if (m_fadeLeft) {
            m_fadeLeft -= part;
            if (m_fadeLeft == 0)
                m_bank = 1 - m_bank;
        }
        at += part;
    }

    for (size_t c = 0; c < kChannels; ++c) {
        float *channel = &m_sends[c * sends.stride];
        std::copy(channel + count, channel + count + m_history, channel);
    }
}

void SpatialRoomBus::reset()
{
    std::fill(m_sends.begin(), m_sends.end(), 0.0f);
    if (m_fadeLeft)
        m_bank = 1 - m_bank;
    m_fadeLeft = 0;
    m_fresh = true;
    m_ringing = false;
}

int SpatialRoomBus::primeFrames() const
{
    return static_cast<int>(m_history)
           + static_cast<int>(std::ceil((m_room.preDelayMs / 1000.0 + kBuildUpSeconds + m_room.decaySeconds) * m_sampleRate));
}

int SpatialRoomBus::tailFrames() const
{
    return static_cast<int>(m_history)
           + static_cast<int>(std::ceil((m_room.preDelayMs / 1000.0 + kBuildUpSeconds + 1.5 * m_room.decaySeconds) * m_sampleRate));
}

} // namespace drift
