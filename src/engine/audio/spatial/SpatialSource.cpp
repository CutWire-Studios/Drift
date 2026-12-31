#include "engine/audio/spatial/SpatialSource.h"

#include "engine/audio/spatial/SpatialDsp.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace drift {

namespace {

constexpr float kSpeedOfSound = 343.0f;
constexpr float kMinDistance = 0.2f;
constexpr float kMaxCoordinate = 1.0e5f;

// Within this radius the source is "in the head": directional cues fade towards the centre, where
// the direction flips.
constexpr float kHeadRadius = 0.2f;

// ISO 9613-1 at 20 degrees and 50 % humidity is about 0.15 dB per metre at 10 kHz.
constexpr float kAirDbPerMetre = 0.15f;
constexpr float kMaxAirDb = 24.0f;

// Extra gain near the head, up for the near ear and down for the far one, fully in at 25 cm.
constexpr float kNearFieldDb = 4.0f;

// Reflections later than this are separate echoes, not part of the room's character.
constexpr float kReflectionFadeSeconds = 0.06f;
constexpr float kMaxReflectionSeconds = 0.1f;
constexpr float kDullHz = 1500.0f;
// Two dozen reflections within a few milliseconds are all in step in the bass and would boom. The
// reverb has a low cut of its own.
constexpr double kLowCutHz = 150.0;
constexpr double kLowCutSeconds = 0.0043;
constexpr size_t kLowCutStride = 8;
constexpr size_t kDelayStep = 16;
constexpr float kSlowDelay = 1.0f / 16.0f; // frames per kDelayStep; the fade errs by -60 dB at 10 kHz
// A reflection that shifts further than this in one grid step has jumped, not moved.
constexpr float kReflectionJump = 16.0f;

// The reverb of a room is about equally loud everywhere, near its source a little louder. The send
// falls this fast against the direct sound, so distance is heard as the room taking over.
constexpr float kLateFalloff = 0.3f;

// Keeps denormals out of the lines, and a NaN out of the shared reverb.
float cleaned(float x)
{
    const float size = std::abs(x);
    return size > 1.0e-15f && size < 1.0e15f ? x : 0.0f;
}

float finiteClamp(float x, float low, float high, float fallback)
{
    return std::isfinite(x) ? std::clamp(x, low, high) : fallback;
}

float gainFromDb(float db)
{
    return std::pow(10.0f, db / 20.0f);
}

float smoothStep(float x)
{
    return x * x * (3.0f - 2.0f * x);
}

float distanceGain(float distance, const SpatialSource::Settings &s)
{
    const float d = std::clamp(distance, kMinDistance, s.maxDistance);
    // A steep law thins out the distance; it does not make close sources explode.
    return std::pow(d, d < 1.0f ? -std::min(s.rolloff, 1.0f) : -s.rolloff);
}

} // namespace

void SpatialSource::Line::allocate(size_t historyFrames)
{
    history = historyFrames;
    samples.assign(2 * historyFrames + 16 * size_t(kGrid), 0.0f);
    end = history;
}

void SpatialSource::Line::clear()
{
    std::fill(samples.begin(), samples.end(), 0.0f);
    end = history;
}

float *SpatialSource::Line::append(size_t frames)
{
    if (end + frames > samples.size()) {
        const auto newest = samples.begin() + static_cast<std::ptrdiff_t>(end);
        std::copy(newest - static_cast<std::ptrdiff_t>(history), newest, samples.begin());
        end = history;
    }
    float *start = samples.data() + end;
    end += frames;
    return start;
}

void SpatialSource::prepare(double sampleRate, std::shared_ptr<const HrtfSet> hrtf)
{
    m_sampleRate = sampleRate;
    m_hrtf = hrtf && hrtf->sampleRate() == sampleRate ? std::move(hrtf) : nullptr;
    m_lead = static_cast<size_t>(HrtfSet::leadFrames(sampleRate));
    m_headTaps = static_cast<size_t>(HrtfSet::taps(sampleRate));
    m_pannerTaps = roundUp8(m_lead + static_cast<size_t>(std::ceil(64.0 * std::max(1.0, sampleRate / 48000.0))));
    m_maxTaps = std::max(m_pannerTaps, roundUp8(m_headTaps));
    m_baseDelay = HrtfSet::centreDelay(sampleRate);
    const size_t directDelay = 2 * static_cast<size_t>(m_baseDelay) + kInterpolationTaps + 1;
    const size_t reflectionDelay = 2 + static_cast<size_t>(std::ceil(double(kMaxReflectionSeconds) * sampleRate));

    // Row p delays by p / kPhases of a frame. Stored last tap first, so that it runs forward over the
    // samples.
    m_interpolator.resize((kPhases + 1) * kInterpolationTaps);
    for (size_t p = 0; p <= kPhases; ++p) {
        const std::array<double, kInterpolationTaps> row = fractionalDelay(double(p) / double(kPhases));
        for (size_t k = 0; k < kInterpolationTaps; ++k)
            m_interpolator[p * kInterpolationTaps + k] = static_cast<float>(row[kInterpolationTaps - 1 - k]);
    }

    const double pole = std::exp(-2.0 * std::numbers::pi * std::min(double(kDullHz), 0.4 * sampleRate) / sampleRate);
    m_dullTaps.assign(roundUp8(static_cast<size_t>(std::ceil(32.0 * std::max(1.0, sampleRate / 48000.0)))), 0.0f);
    const double full = 1.0 - std::pow(pole, double(m_dullTaps.size()));
    for (size_t k = 0; k < m_dullTaps.size(); ++k)
        m_dullTaps[k] = static_cast<float>((1.0 - pole) * std::pow(pole, double(k)) / full);

    // A one-pole low-pass in steps of kLowCutStride frames, which leaves the low cut when taken out.
    m_lowTaps.assign(static_cast<size_t>(std::ceil(kLowCutSeconds * sampleRate / double(kLowCutStride))), 0.0f);
    const double lowPole = std::exp(-2.0 * std::numbers::pi * kLowCutHz * double(kLowCutStride) / sampleRate);
    const double lowFull = (1.0 - std::pow(lowPole, double(m_lowTaps.size()))) / (1.0 - lowPole);
    for (size_t k = 0; k < m_lowTaps.size(); ++k)
        m_lowTaps[k] = static_cast<float>(std::pow(lowPole, double(k)) / lowFull / double(kLowCutStride));
    const size_t lowDelay = m_lowTaps.size() * kLowCutStride;

    for (Line &line : m_input)
        line.allocate(directDelay);
    for (auto &channel : m_arrived) {
        for (Line &line : channel)
            line.allocate(m_maxTaps);
    }
    m_mono.allocate(kLowCutStride);
    m_steps.allocate(lowDelay);
    m_bright.allocate(reflectionDelay + m_dullTaps.size());
    m_dull.allocate(reflectionDelay);
    m_mixed.assign(m_maxTaps + size_t(kGrid), 0.0f);
    for (Controls &controls : m_controls) {
        for (auto &channel : controls.ears) {
            for (EarFilter &ear : channel)
                ear.taps.assign(m_maxTaps, 0.0f);
        }
    }
    m_primeFrames = static_cast<int>(std::max(directDelay + m_maxTaps, reflectionDelay + m_dullTaps.size() + lowDelay));
    m_primed = false;
}

void SpatialSource::setHrtf(std::shared_ptr<const HrtfSet> hrtf)
{
    if (hrtf && hrtf->sampleRate() != m_sampleRate)
        hrtf.reset();
    if (hrtf == m_hrtf)
        return;
    m_hrtf = std::move(hrtf);
    m_settingsChanged = true;
}

void SpatialSource::setSettings(const Settings &settings)
{
    Settings s = settings;
    s.rolloff = finiteClamp(s.rolloff, 0.0f, 2.0f, 1.0f);
    s.maxDistance = finiteClamp(s.maxDistance, 1.0f, kMaxCoordinate, 100.0f);
    s.airAbsorption = finiteClamp(s.airAbsorption, 0.0f, 10.0f, 1.0f);
    s.roomSend = finiteClamp(s.roomSend, 0.0f, 2.0f, 1.0f);
    if (s == m_settings)
        return;
    m_settings = s;
    m_settingsChanged = true;
}

void SpatialSource::reset()
{
    for (Line &line : m_input)
        line.clear();
    for (auto &channel : m_arrived) {
        for (Line &line : channel)
            line.clear();
    }
    for (Line *line : {&m_mono, &m_steps, &m_bright, &m_dull})
        line->clear();
    m_primed = false;
}

void SpatialSource::computeChannel(Controls &controls, size_t channel, const Vec3 &position) const
{
    const float distance = length(position);
    // An exact centre has no direction; any will do, because nothing of it is left at the centre.
    const Vec3 direction = distance > 1.0e-6f
                               ? Vec3{position.x / distance, position.y / distance, position.z / distance}
                               : Vec3{0.0f, 0.0f, 1.0f};
    const float outside = smoothStep(std::min(distance / kHeadRadius, 1.0f));
    const float lateral = direction.x * outside;
    const float gain = 0.5f * distanceGain(distance, m_settings);
    const float airDb = std::min(kMaxAirDb, kAirDbPerMetre * m_settings.airAbsorption
                                                * std::max(0.0f, std::min(distance, m_settings.maxDistance) - 1.0f));

    std::array<EarFilter, 2> &ears = controls.ears[channel];
    if (m_hrtf && m_settings.output == SpatialOutput::Binaural) {
        const float close = std::clamp((1.0f / std::max(distance, 1.0e-3f) - 1.0f) / 3.0f, 0.0f, 1.0f);
        const float pole = dullingPole(airDb, m_sampleRate);
        const float *flat = m_hrtf->flatFilter();
        const size_t taps = m_headTaps;
        for (size_t e = 0; e < 2; ++e) {
            EarFilter &ear = ears[e];
            const float offset =
                m_hrtf->interpolate(direction, e == 0 ? HrtfSet::Ear::Left : HrtfSet::Ear::Right, ear.taps.data());
            ear.delay = static_cast<float>(m_baseDelay) + offset * outside * static_cast<float>(m_sampleRate);
            const float side = e == 0 ? -lateral : lateral;
            const float g = gain * gainFromDb(kNearFieldDb * close * side);
            for (size_t i = 0; i < taps; ++i)
                ear.taps[i] = g * (flat[i] + outside * (ear.taps[i] - flat[i]));
            applyPole(ear.taps.data(), taps, pole);
            std::fill(ear.taps.begin() + static_cast<std::ptrdiff_t>(taps), ear.taps.end(), 0.0f);
        }
        controls.taps = roundUp8(taps);
        return;
    }

    const float behind = std::max(0.0f, -direction.z) * outside;
    const float pole = dullingPole(airDb + kRearDullDb * behind, m_sampleRate);
    const std::array<float, 2> pan = panGains(lateral);
    for (size_t e = 0; e < 2; ++e) {
        EarFilter &ear = ears[e];
        ear.delay = static_cast<float>(m_baseDelay);
        std::fill(ear.taps.begin(), ear.taps.end(), 0.0f);
        ear.taps[m_lead] = gain * pan[e];
        applyPole(ear.taps.data(), m_pannerTaps, pole);
    }
    controls.taps = m_pannerTaps;
}

void SpatialSource::computeRoom(Controls &controls, const Vec3 &position, float roomSend) const
{
    const SpatialRoom &room = m_settings.room;
    const float distance = length(position);
    const float direct = distanceGain(distance, m_settings);
    controls.send = 0.5f * room.lateLevel * roomSend * std::pow(std::min(direct, 1.0f), kLateFalloff);

    controls.reflections.fill({});
    const float level = room.earlyLevel * roomSend;
    if (level <= 0.0f)
        return;

    // The listener stands a little off centre, ears 1.2 m up in a normal room, so that opposite
    // walls do not answer at the same instant.
    const Vec3 half{std::max(room.size.x, 1.0f) * 0.5f, std::max(room.size.y, 1.0f) * 0.5f,
                    std::max(room.size.z, 1.0f) * 0.5f};
    const Vec3 low{-half.x * 0.96f, -std::min(half.y, 1.2f), -half.z * 0.84f};
    const Vec3 high{low.x + 2.0f * half.x, low.y + 2.0f * half.y, low.z + 2.0f * half.z};
    constexpr float kMargin = 0.1f;
    // A source beyond the walls reflects from where the walls stop it.
    const Vec3 p{std::clamp(position.x, low.x + kMargin, high.x - kMargin),
                 std::clamp(position.y, low.y + kMargin, high.y - kMargin),
                 std::clamp(position.z, low.z + kMargin, high.z - kMargin)};
    const float inRoom = length(p);
    const float beyond = direct / distanceGain(inRoom, m_settings);
    const float rate = static_cast<float>(m_sampleRate);

    size_t count = 0;
    const auto add = [&](const Vec3 &image, float reflectivity, float bright) {
        Reflection &r = controls.reflections[count++];
        const float path = length(image);
        const float late = std::max(0.0f, path - inRoom) / kSpeedOfSound;
        const float fade =
            std::clamp((kMaxReflectionSeconds - late) / (kMaxReflectionSeconds - kReflectionFadeSeconds), 0.0f, 1.0f);
        const float gain = 0.5f * level * reflectivity * distanceGain(path, m_settings) * beyond * fade;
        r.bright = gain * bright;
        r.dull = gain * (1.0f - bright);
        r.delay = std::min(late, kMaxReflectionSeconds) * rate;
        const float far = std::max(path, 1.0e-3f);
        const SphereMesh::Point point = SpatialSends::mesh().locate({image.x / far, image.y / far, image.z / far});
        const std::array<float, 3> &w = point.weight;
        const float power = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
        r.direction = point.corner;
        r.share = {w[0] / power, w[1] / power, w[2] / power};
    };

    // Each axis on its own: the coordinate seen in the low wall, in the high one, and in both.
    struct Axis
    {
        float at;
        std::array<float, 4> image;
        std::array<float, 4> reflectivity;
    };
    const auto axis = [&room](float at, float low, float high, SpatialRoom::Wall lowWall, SpatialRoom::Wall highWall) {
        const float a = room.reflectivity[lowWall];
        const float b = room.reflectivity[highWall];
        const float size = high - low;
        return Axis{at, {2.0f * low - at, 2.0f * high - at, at - 2.0f * size, at + 2.0f * size}, {a, b, a * b, a * b}};
    };
    const std::array<Axis, 3> axes{axis(p.x, low.x, high.x, SpatialRoom::Left, SpatialRoom::Right),
                                   axis(p.y, low.y, high.y, SpatialRoom::Floor, SpatialRoom::Ceiling),
                                   axis(p.z, low.z, high.z, SpatialRoom::Back, SpatialRoom::Front)};
    const auto moved = [&p](size_t i, float value) {
        Vec3 image = p;
        (i == 0 ? image.x : i == 1 ? image.y : image.z) = value;
        return image;
    };
    const float once = 1.0f - std::clamp(room.damping, 0.0f, 1.0f);
    for (size_t i = 0; i < 3; ++i) {
        for (size_t k = 0; k < 4; ++k)
            add(moved(i, axes[i].image[k]), axes[i].reflectivity[k], k < 2 ? once : once * once);
    }
    for (size_t i = 0; i < 3; ++i) {
        const size_t j = (i + 1) % 3;
        for (size_t k = 0; k < 4; ++k) {
            Vec3 image = moved(i, axes[i].image[k / 2]);
            const float other = axes[j].image[k % 2];
            (j == 0 ? image.x : j == 1 ? image.y : image.z) = other;
            add(image, axes[i].reflectivity[k / 2] * axes[j].reflectivity[k % 2], once * once);
        }
    }
}

void SpatialSource::computeControls(Controls &controls, const SpatialPlacement &placement) const
{
    controls.placement = placement;
    const Vec3 position{finiteClamp(placement.position.x, -kMaxCoordinate, kMaxCoordinate, 0.0f),
                        finiteClamp(placement.position.y, -kMaxCoordinate, kMaxCoordinate, 0.0f),
                        finiteClamp(placement.position.z, -kMaxCoordinate, kMaxCoordinate, 0.0f)};
    const float width = finiteClamp(placement.widthDegrees, 0.0f, 180.0f, 0.0f);
    controls.placement.widthDegrees = width;
    controls.placement.roomSend = finiteClamp(placement.roomSend, 0.0f, 2.0f, 1.0f);
    if (width == 0.0f) {
        computeChannel(controls, 0, position);
        for (size_t e = 0; e < 2; ++e) {
            std::copy(controls.ears[0][e].taps.begin(), controls.ears[0][e].taps.end(), controls.ears[1][e].taps.begin());
            controls.ears[1][e].delay = controls.ears[0][e].delay;
        }
    } else {
        const float angle = width * std::numbers::pi_v<float> / 360.0f;
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        computeChannel(controls, 0, {position.x * c - position.z * s, position.y, position.z * c + position.x * s});
        computeChannel(controls, 1, {position.x * c + position.z * s, position.y, position.z * c - position.x * s});
    }
    computeRoom(controls, position, m_settings.roomSend * controls.placement.roomSend);
}

void SpatialSource::advanceGrid(int64_t gridStart, const SpatialMotion &motion)
{
    if (!m_primed) {
        m_from = m_to = 0;
        computeControls(m_controls[0], motion.at(gridStart));
        m_settingsChanged = false;
        m_primed = true;
    }
    m_from = m_to;
    SpatialPlacement next = motion.at(gridStart + kGrid);
    next.widthDegrees = finiteClamp(next.widthDegrees, 0.0f, 180.0f, 0.0f);
    next.roomSend = finiteClamp(next.roomSend, 0.0f, 2.0f, 1.0f);
    if (!m_settingsChanged && next == m_controls[m_from].placement)
        return;
    m_settingsChanged = false;
    m_to = 1 - m_from;
    computeControls(m_controls[m_to], next);
}

void SpatialSource::process(const float *input, int frames, int64_t startSample, const SpatialMotion &motion,
                            float *output, const SpatialSends *sends)
{
    if (m_primed && startSample != m_nextSample)
        reset();
    int64_t sample = startSample;
    int at = 0;
    while (at < frames) {
        const int64_t offset = ((sample % kGrid) + kGrid) % kGrid;
        if (offset == 0 || !m_primed)
            advanceGrid(sample - offset, motion);
        const int count = std::min(frames - at, kGrid - static_cast<int>(offset));
        processChunk(input + 2 * at, static_cast<size_t>(count), static_cast<size_t>(offset), output + 2 * at);
        if (sends)
            addRoom(static_cast<size_t>(count), static_cast<size_t>(offset), sends->from(at));
        at += count;
        sample += count;
    }
    m_nextSample = sample;
}

void SpatialSource::processChunk(const float *input, size_t frames, size_t offset, float *output)
{
    float *left = m_input[0].append(frames);
    float *right = m_input[1].append(frames);
    float *mono = m_mono.append(frames);
    for (size_t n = 0; n < frames; ++n) {
        left[n] = cleaned(input[2 * n]);
        right[n] = cleaned(input[2 * n + 1]);
        mono[n] = left[n] + right[n]; // halved by the gains
    }
    constexpr std::array<float, kLowCutStride> kStep{1, 1, 1, 1, 1, 1, 1, 1};
    float *steps = m_steps.append(frames);
    std::fill(steps, steps + frames, 0.0f);
    convolve(mono, kStep.data(), kStep.size(), steps, frames);
    float *bright = m_bright.append(frames);
    std::array<float, kGrid> low{};
    for (size_t k = 0; k < m_lowTaps.size(); ++k) {
        const float *earlier = steps - k * kLowCutStride;
        const float tap = m_lowTaps[k];
        for (size_t n = 0; n < frames; ++n)
            low[n] += tap * earlier[n];
    }
    for (size_t n = 0; n < frames; ++n)
        bright[n] = mono[n] - low[n];
    float *dull = m_dull.append(frames);
    std::fill(dull, dull + frames, 0.0f);
    convolve(bright, m_dullTaps.data(), m_dullTaps.size(), dull, frames);

    Chunk ears{};
    addDirect(frames, offset, ears);
    for (size_t n = 0; n < frames; ++n) {
        output[2 * n] += ears[0][n];
        output[2 * n + 1] += ears[1][n];
    }
}

// Reads x back by a delay that hardly changes over kDelayStep frames: the interpolation filters at both
// ends of such a step are close enough to fade from one to the other.
void SpatialSource::delaySlowly(const float *x, size_t frames, size_t offset, float delay, float step, float *y) const
{
    constexpr size_t kCentre = kInterpolationTaps / 2 - 1;
    using Weights = std::array<float, kInterpolationTaps + 1>;
    const auto weightsAt = [this](float ahead) {
        // The end of a step may lie just past the frame its start is in.
        const size_t shift = ahead >= 1.0f ? 1 : 0;
        const float phase = (ahead - static_cast<float>(shift)) * float(kPhases);
        const size_t row = std::min(static_cast<size_t>(phase), kPhases - 1);
        const float blend = phase - static_cast<float>(row);
        const float *a = &m_interpolator[row * kInterpolationTaps];
        const float *b = a + kInterpolationTaps;
        Weights w{};
        float *last = w.data() + shift + kInterpolationTaps - 1;
        for (size_t k = 0; k < kInterpolationTaps; ++k)
            *(last - k) = a[k] + blend * (b[k] - a[k]);
        return w;
    };
    std::fill(y, y + frames, 0.0f);
    if (step == 0.0f) {
        const size_t whole = static_cast<size_t>(delay);
        convolve(x - whole + kCentre, weightsAt(delay - static_cast<float>(whole)).data(), kInterpolationTaps, y, frames);
        return;
    }
    for (size_t n = 0; n < frames;) {
        const size_t part = (offset + n) / kDelayStep;
        const size_t in = (offset + n) % kDelayStep;
        const size_t count = std::min(kDelayStep - in, frames - n);
        const float start = delay + step * static_cast<float>(part * kDelayStep);
        const float end = delay + step * static_cast<float>((part + 1) * kDelayStep);
        const size_t whole = static_cast<size_t>(std::min(start, end));
        const Weights from = weightsAt(start - static_cast<float>(whole));
        Weights change = weightsAt(end - static_cast<float>(whole));
        for (size_t k = 0; k < change.size(); ++k)
            change[k] -= from[k];
        const float *q = x + n - whole + kCentre;
        std::array<float, kDelayStep> changed{};
        convolve(q, from.data(), from.size(), y + n, count);
        convolve(q, change.data(), change.size(), changed.data(), count);
        for (size_t i = 0; i < count; ++i)
            y[n + i] += changed[i] * (static_cast<float>(in + i) * (1.0f / float(kDelayStep)));
        n += count;
    }
}

void SpatialSource::addDirect(size_t frames, size_t offset, Chunk &out)
{
    const Controls &from = m_controls[m_from];
    const Controls &to = m_controls[m_to];
    const bool moving = m_from != m_to;
    const size_t taps = std::max(from.taps, to.taps);
    const bool onePoint = from.placement.widthDegrees == 0.0f && to.placement.widthDegrees == 0.0f;

    for (size_t e = 0; e < 2; ++e) {
        std::array<const float *, 2> arrived{};
        for (size_t channel = 0; channel < 2; ++channel) {
            const Line &input = m_input[channel];
            const float *x = input.samples.data() + (input.end - frames);
            float *y = m_arrived[channel][e].append(frames);
            arrived[channel] = y;
            const float delay = from.ears[channel][e].delay;
            const float step = (to.ears[channel][e].delay - delay) / float(kGrid);
            if (std::abs(step) * float(kDelayStep) <= kSlowDelay) {
                delaySlowly(x, frames, offset, delay, step, y);
                continue;
            }
            const float *table = m_interpolator.data();
            constexpr size_t kCentre = kInterpolationTaps / 2 - 1;
            for (size_t n = 0; n < frames; ++n) {
                const float d = delay + step * static_cast<float>(offset + n);
                const size_t whole = static_cast<size_t>(d);
                const float phase = (d - static_cast<float>(whole)) * float(kPhases);
                const size_t row = std::min(static_cast<size_t>(phase), kPhases - 1);
                const float blend = phase - static_cast<float>(row);
                const float *a = table + row * kInterpolationTaps;
                const float *b = a + kInterpolationTaps;
                const float *q = x + n - whole + kCentre - (kInterpolationTaps - 1);
                float sum[4] = {};
                for (size_t k = 0; k < kInterpolationTaps; k += 4) {
                    for (size_t lane = 0; lane < 4; ++lane)
                        sum[lane] += (a[k + lane] + blend * (b[k + lane] - a[k + lane])) * q[k + lane];
                }
                y[n] = (sum[0] + sum[1]) + (sum[2] + sum[3]);
            }
        }

        std::array<float, kGrid> now{};
        std::array<float, kGrid> next{};
        const auto filter = [&](const float *x, size_t channel) {
            convolve(x, from.ears[channel][e].taps.data(), taps, now.data(), frames);
            if (moving)
                convolve(x, to.ears[channel][e].taps.data(), taps, next.data(), frames);
        };
        if (onePoint) {
            // Both channels take the same path, so one filter does for their sum.
            const size_t count = taps + frames;
            for (size_t i = 0; i < count; ++i)
                m_mixed[i] = *(arrived[0] - taps + i) + *(arrived[1] - taps + i);
            filter(m_mixed.data() + taps, 0);
        } else {
            filter(arrived[0], 0);
            filter(arrived[1], 1);
        }
        for (size_t n = 0; n < frames; ++n) {
            const float t = static_cast<float>(offset + n) * (1.0f / float(kGrid));
            out[e][n] += moving ? now[n] + t * (next[n] - now[n]) : now[n];
        }
    }
}

void SpatialSource::addRoom(size_t frames, size_t offset, const SpatialSends &sends) const
{
    const Controls &from = m_controls[m_from];
    const Controls &to = m_controls[m_to];
    const float *mono = m_mono.samples.data() + (m_mono.end - frames);
    const float *bright = m_bright.samples.data() + (m_bright.end - frames);
    const float *dull = m_dull.samples.data() + (m_dull.end - frames);
    const bool moving = m_from != m_to;

    // How far into the grid step each frame is.
    std::array<float, kGrid> ramp{};
    for (size_t n = 0; n < frames; ++n)
        ramp[n] = static_cast<float>(offset + n) * (1.0f / float(kGrid));

    float *late = sends.late();
    for (size_t n = 0; n < frames; ++n)
        late[n] += mono[n] * (from.send + (to.send - from.send) * ramp[n]);

    std::array<float, kGrid> wet{};
    // Frames start .. end, read `whole` frames back and `fraction` of a frame further, with gains.
    const auto read = [&](size_t start, size_t end, size_t whole, const auto &fraction, const auto &brightGain,
                          const auto &dullGain) {
        const float *p = bright - whole;
        const float *q = dull - whole;
        for (size_t n = start; n < end; ++n) {
            const float x = fraction(n);
            wet[n] = brightGain(n) * (p[n] + x * (*(p + n - 1) - p[n])) + dullGain(n) * (q[n] + x * (*(q + n - 1) - q[n]));
        }
    };
    const auto readFixed = [&](const Reflection &r) {
        const size_t whole = static_cast<size_t>(r.delay);
        const float fraction = r.delay - static_cast<float>(whole);
        read(0, frames, whole, [fraction](size_t) { return fraction; }, [&r](size_t) { return r.bright; },
             [&r](size_t) { return r.dull; });
    };
    const auto pan = [&](const Reflection &r, const auto &gain) {
        for (size_t c = 0; c < 3; ++c) {
            float *out = sends.early(r.direction[c]);
            const float share = r.share[c];
            for (size_t n = 0; n < frames; ++n)
                out[n] += wet[n] * (share * gain(n));
        }
    };
    const auto falling = [&ramp](size_t n) { return 1.0f - ramp[n]; };
    const auto rising = [&ramp](size_t n) { return ramp[n]; };
    const auto silent = [](const Reflection &r) { return r.bright == 0.0f && r.dull == 0.0f; };

    for (size_t i = 0; i < kReflections; ++i) {
        const Reflection &a = from.reflections[i];
        const Reflection &b = to.reflections[i];
        if (silent(a) && silent(b))
            continue;
        if (!moving) {
            readFixed(a);
            pan(a, [](size_t) { return 1.0f; });
            continue;
        }
        // A silent end has neither a delay nor a direction of its own.
        const Reflection &first = silent(a) ? b : a;
        const Reflection &last = silent(b) ? a : b;
        const float delay = first.delay;
        const float change = last.delay - delay;
        if (std::abs(change) > kReflectionJump) {
            readFixed(a);
            pan(a, falling);
            readFixed(b);
            pan(b, rising);
            continue;
        }
        const auto wholeAt = [&](size_t n) { return static_cast<size_t>(delay + change * ramp[n]); };
        // Stretches over which the delay stays between the same two frames can run in parallel.
        for (size_t start = 0; start < frames;) {
            const size_t whole = wholeAt(start);
            size_t end = frames;
            while (wholeAt(end - 1) != whole)
                end = start + (end - start + 1) / 2;
            const float base = static_cast<float>(whole);
            read(start, end, whole, [&](size_t n) { return delay + change * ramp[n] - base; },
                 [&](size_t n) { return a.bright + (b.bright - a.bright) * ramp[n]; },
                 [&](size_t n) { return a.dull + (b.dull - a.dull) * ramp[n]; });
            start = end;
        }
        if (first.direction != last.direction) {
            pan(first, falling);
            pan(last, rising);
            continue;
        }
        for (size_t c = 0; c < 3; ++c) {
            float *out = sends.early(first.direction[c]);
            const float share = first.share[c];
            const float step = last.share[c] - share;
            for (size_t n = 0; n < frames; ++n)
                out[n] += wet[n] * (share + step * ramp[n]);
        }
    }
}

} // namespace drift
