#include "engine/audio/dsp/SpaceReverb.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace drift {

namespace {

// Delay times at full size. Smaller sizes scale them all down to kMinScale.
constexpr double kMinScale = 0.3;
constexpr double kLineMs[8] = {53.3, 60.1, 67.9, 76.3, 86.9, 97.7, 110.3, 124.9};

// One delay per channel and step, each somewhere inside its own eighth of the step's range, so
// echoes spread evenly without lining up.
constexpr double kDiffuserMs[4][8] = {
    {0.61, 2.19, 3.02, 5.17, 5.83, 7.94, 8.67, 10.71},
    {1.43, 3.31, 6.37, 7.79, 11.23, 12.61, 15.97, 17.41},
    {2.27, 7.13, 8.89, 15.31, 17.93, 23.57, 25.31, 31.79},
    {5.21, 8.59, 19.37, 22.73, 33.61, 37.19, 47.87, 52.13}};
constexpr float kDiffuserSign[4][8] = {{1, -1, 1, 1, -1, 1, 1, -1},
                                       {1, 1, -1, 1, 1, -1, -1, 1},
                                       {-1, 1, 1, 1, -1, -1, 1, 1},
                                       {1, -1, -1, 1, 1, 1, -1, 1}};

// Orthogonal output taps. After the diffuser's Hadamard mix they pick up disjoint sets of
// channels, which is what keeps left and right decorrelated.
constexpr float kLeftTap[8] = {1, 1, 1, 1, 1, 1, -1, -1};
constexpr float kRightTap[8] = {1, -1, 1, -1, 1, -1, -1, 1};
constexpr float kTapGain = 0.70710678f; // eight taps of an eighth of the energy each, back to unity

constexpr double kWobbleHz[8] = {0.13, 0.19, 0.27, 0.34, 0.43, 0.52, 0.61, 0.71};
constexpr double kWobblePhase[8] = {0.0, 0.37, 0.71, 0.13, 0.52, 0.89, 0.24, 0.63};
constexpr double kMaxWobbleMs = 1.2;

constexpr double kMaxPreDelayMs = 200.0;

// Cuts decaying state off long before it turns denormal, so silence ends as exact zeros.
float flushed(float x)
{
    return std::abs(x) < 1.0e-15f ? 0.0f : x;
}

double sizeScale(double size)
{
    return kMinScale * std::pow(1.0 / kMinScale, size);
}

void hadamard(std::array<float, 8> &x)
{
    constexpr float norm = 0.35355339f;
    for (size_t stride = 4; stride > 0; stride /= 2) {
        for (size_t block = 0; block < 8; block += 2 * stride) {
            for (size_t i = block; i < block + stride; ++i) {
                const float a = x[i];
                const float b = x[i + stride];
                x[i] = a + b;
                x[i + stride] = a - b;
            }
        }
    }
    for (float &v : x)
        v *= norm;
}

float onePole(double hz, double sampleRate)
{
    return static_cast<float>(1.0 - std::exp(-2.0 * std::numbers::pi * std::min(hz, sampleRate * 0.45) / sampleRate));
}

} // namespace

void SpaceReverb::Ring::allocate(double maxDelay)
{
    const uint32_t size = std::bit_ceil(static_cast<uint32_t>(maxDelay) + 8u);
    frames.assign(size, Frame{});
    mask = size - 1;
}

void SpaceReverb::prepare(double sampleRate)
{
    m_sampleRate = sampleRate;
    const double perMs = sampleRate / 1000.0;
    for (size_t step = 0; step < kSteps; ++step)
        m_diffusers[step].allocate(kDiffuserMs[step][kLines - 1] * perMs);
    m_network.allocate((kLineMs[kLines - 1] + kMaxWobbleMs) * perMs);
    const uint32_t preDelaySize = std::bit_ceil(static_cast<uint32_t>(kMaxPreDelayMs * perMs) + 4u);
    m_preDelay.assign(preDelaySize, {});
    m_preDelayMask = preDelaySize - 1;

    const auto coeff = [&](double seconds) { return 1.0 - std::exp(-kTick / (seconds * sampleRate)); };
    m_glideCoeff.fill(coeff(0.02));
    // Moving a delay bends the pitch of what is in it, so these take their time.
    m_glideCoeff[Size] = coeff(0.2);
    m_glideCoeff[PreDelay] = coeff(0.1);
    reset();
}

std::array<double, SpaceReverb::GlideCount> SpaceReverb::glideTargets() const
{
    const Parameters &p = m_parameters;
    std::array<double, GlideCount> t{};
    t[LogDecay] = std::log(std::clamp<double>(p.decaySeconds, 0.2, 10.0));
    t[Distance] = std::clamp<double>(p.distance, 0.0, 1.0);
    t[Tone] = std::clamp<double>(p.tone, -1.0, 1.0);
    t[Size] = std::clamp<double>(p.size, 0.0, 1.0);
    t[PreDelay] = std::clamp<double>(p.preDelayMs, 0.0, kMaxPreDelayMs);
    t[LogLowCut] = std::log(std::clamp<double>(p.lowCutHz, 20.0, 1000.0));
    t[Width] = std::clamp<double>(p.width, 0.0, 1.0);
    t[Movement] = std::clamp<double>(p.movement, 0.0, 1.0);
    t[Freeze] = p.freeze ? 1.0 : 0.0;
    return t;
}

// Turns the glided parameters into m_target and the filter coefficients.
void SpaceReverb::computeControls(bool sizeMoving, bool preDelayMoving)
{
    const float freeze = static_cast<float>(m_glide[Freeze]);
    const double tone = m_glide[Tone];
    const double decay = std::exp(m_glide[LogDecay]);
    // Above the damping corner the tail decays this much faster than Decay.
    const double highDecay = decay * (tone < 0.0 ? 0.45 * std::pow(0.1 / 0.45, -tone) : 0.45 * std::pow(1.0 / 0.45, tone));

    const double scale = sizeScale(m_glide[Size]);
    m_target[SizeScale] = static_cast<float>(scale);
    double meanSeconds = 0.0;
    for (size_t i = 0; i < kLines; ++i) {
        double delay = kLineMs[i] * scale * m_sampleRate / 1000.0;
        // A whole number of frames needs no interpolation, so a settled line loses no treble and a
        // frozen one loses nothing at all.
        if (!sizeMoving)
            delay = std::round(delay);
        const double seconds = delay / m_sampleRate;
        meanSeconds += seconds / kLines;
        const float gain = static_cast<float>(std::pow(10.0, -3.0 * seconds / decay));
        const float highGain = static_cast<float>(std::pow(10.0, -3.0 * seconds / highDecay));
        m_target[LineDelay + i] = static_cast<float>(delay);
        m_target[LineGain + i] = gain + (1.0f - gain) * freeze;
        m_target[LineHighGain + i] = highGain + (1.0f - highGain) * freeze;
    }
    for (size_t step = 0; step < kSteps; ++step) {
        for (size_t i = 0; i < kLines; ++i) {
            const double delay = kDiffuserMs[step][i] * m_sampleRate / 1000.0;
            m_diffuserDelay[step][i] = static_cast<float>(delay);
            m_diffuserFrames[step][i] = static_cast<uint32_t>(std::lround(delay * scale));
        }
    }

    m_target[InputGain] = 1.0f - freeze;
    // A pass keeps gain^2 of the energy, so the passes add up to 1 / (1 - gain^2). Taking that out
    // on the way in leaves a tail that is already ringing alone when Decay moves.
    m_target[LateInput] = static_cast<float>(std::sqrt(1.0 - std::pow(10.0, -6.0 * meanSeconds / decay)));
    // The tail never leaves entirely: Decay has to stay audible right up close.
    const float angle = static_cast<float>(std::numbers::pi * 0.5 * (0.15 + 0.85 * m_glide[Distance]));
    m_target[EarlyLevel] = std::cos(angle) * kTapGain;
    m_target[LateLevel] = std::sin(angle) * kTapGain;
    m_target[SideLevel] = static_cast<float>(m_glide[Width]);
    const double preDelay = m_glide[PreDelay] * m_sampleRate / 1000.0;
    m_target[PreDelayFrames] = static_cast<float>(preDelayMoving ? preDelay : std::round(preDelay));

    m_dampCoeff = onePole(5000.0 * std::pow(2.25, tone), m_sampleRate);
    m_toneCoeff = onePole(tone < 0.0 ? 9000.0 * std::pow(9000.0 / 2500.0, tone) : 9000.0 * std::pow(20000.0 / 9000.0, tone),
                          m_sampleRate);

    const double hz = std::min(std::exp(m_glide[LogLowCut]), m_sampleRate * 0.45);
    const double g = std::tan(std::numbers::pi * hz / m_sampleRate);
    const double a1 = 1.0 / (1.0 + g * (g + std::numbers::sqrt2));
    m_cutA1 = static_cast<float>(a1);
    m_cutA2 = static_cast<float>(g * a1);
    m_cutA3 = static_cast<float>(g * g * a1);
}

void SpaceReverb::computeWobble()
{
    const double depth = m_glide[Movement] * (1.0 - m_glide[Freeze]) * kMaxWobbleMs * m_sampleRate / 1000.0;
    for (size_t i = 0; i < kLines; ++i) {
        m_target[LineWobble + i] =
            depth > 0.0 ? static_cast<float>(depth * std::sin(2.0 * std::numbers::pi * m_phase[i])) : 0.0f;
    }
}

void SpaceReverb::tick()
{
    m_now = m_target;
    const std::array<double, GlideCount> goal = glideTargets();
    bool moving = false;
    bool sizeMoving = false;
    bool preDelayMoving = false;
    for (size_t i = 0; i < GlideCount; ++i) {
        const double distance = goal[i] - m_glide[i];
        if (distance == 0.0)
            continue;
        moving = true;
        if (std::abs(distance) < 1.0e-4) {
            m_glide[i] = goal[i];
            continue;
        }
        m_glide[i] += distance * m_glideCoeff[i];
        sizeMoving = sizeMoving || i == Size;
        preDelayMoving = preDelayMoving || i == PreDelay;
    }
    const float scaleBefore = m_now[SizeScale];
    if (moving)
        computeControls(sizeMoving, preDelayMoving);
    m_diffuserMoving = m_target[SizeScale] != scaleBefore;

    for (size_t i = 0; i < kLines; ++i) {
        m_phase[i] += kWobbleHz[i] * kTick / m_sampleRate;
        m_phase[i] -= std::floor(m_phase[i]);
    }
    computeWobble();

    m_ramping = false;
    for (size_t i = 0; i < ControlCount; ++i) {
        m_step[i] = (m_target[i] - m_now[i]) / static_cast<float>(kTick);
        m_ramping = m_ramping || m_step[i] != 0.0f;
    }
}

void SpaceReverb::reset()
{
    m_glide = glideTargets();
    std::copy(std::begin(kWobblePhase), std::end(kWobblePhase), m_phase.begin());
    computeControls(false, false);
    computeWobble();
    m_now = m_target;
    m_step.fill(0.0f);
    m_ramping = false;
    m_diffuserMoving = false;
    m_tickFrame = 0;

    for (Ring &ring : m_diffusers)
        std::fill(ring.frames.begin(), ring.frames.end(), Frame{});
    std::fill(m_network.frames.begin(), m_network.frames.end(), Frame{});
    std::fill(m_preDelay.begin(), m_preDelay.end(), std::array<float, 2>{});
    m_position = 0;
    m_dampState.fill(0.0f);
    for (size_t channel = 0; channel < 2; ++channel)
        m_cutState1[channel] = m_cutState2[channel] = m_toneState[channel] = 0.0f;
    m_lineTone.fill(0.0f);
}

template <typename Output>
void SpaceReverb::run(const float *inLeft, const float *inRight, int frames, const Output &output)
{
    std::array<float, 2> *preDelay = m_preDelay.data();
    for (int n = 0; n < frames; ++n) {
        if (m_tickFrame == 0)
            tick();
        m_tickFrame = (m_tickFrame + 1) % kTick;
        const uint32_t position = m_position++;

        // Low cut, then pre-delay.
        std::array<float, 2> &written = preDelay[position & m_preDelayMask];
        const float input[2] = {inLeft[n] * m_now[InputGain], inRight[n] * m_now[InputGain]};
        for (size_t channel = 0; channel < 2; ++channel) {
            float &s1 = m_cutState1[channel];
            float &s2 = m_cutState2[channel];
            const float v3 = input[channel] - s2;
            const float band = m_cutA1 * s1 + m_cutA2 * v3;
            const float low = s2 + m_cutA2 * s1 + m_cutA3 * v3;
            s1 = flushed(2.0f * band - s1);
            s2 = flushed(2.0f * low - s2);
            written[channel] = flushed(input[channel] - std::numbers::sqrt2_v<float> * band - low);
        }
        const uint32_t preWhole = static_cast<uint32_t>(m_now[PreDelayFrames]);
        const float preFraction = m_now[PreDelayFrames] - static_cast<float>(preWhole);
        const std::array<float, 2> &pre0 = preDelay[(position - preWhole) & m_preDelayMask];
        const std::array<float, 2> &pre1 = preDelay[(position - preWhole - 1) & m_preDelayMask];
        const float left = 0.5f * (pre0[0] + preFraction * (pre1[0] - pre0[0]));
        const float right = 0.5f * (pre0[1] + preFraction * (pre1[1] - pre0[1]));

        // Diffusion: each step delays the channels by different amounts and mixes them, so eight
        // echoes become 8^4.
        Frame x = {left, right, left, right, left, right, left, right};
        Frame sparse{};
        for (size_t step = 0; step < kSteps; ++step) {
            Ring &ring = m_diffusers[step];
            ring.at(position) = x;
            if (m_diffuserMoving) {
                for (size_t i = 0; i < kLines; ++i) {
                    const float delay = m_diffuserDelay[step][i] * m_now[SizeScale];
                    const uint32_t whole = static_cast<uint32_t>(delay);
                    const float a = ring.at(position - whole)[i];
                    const float b = ring.at(position - whole - 1)[i];
                    x[i] = (a + (delay - static_cast<float>(whole)) * (b - a)) * kDiffuserSign[step][i];
                }
            } else {
                for (size_t i = 0; i < kLines; ++i)
                    x[i] = ring.at(position - m_diffuserFrames[step][i])[i] * kDiffuserSign[step][i];
            }
            hadamard(x);
            if (step == 1)
                sparse = x;
        }

        // Read the network. Third-order Lagrange interpolation never amplifies, so a wobbling line
        // cannot push the loop past its gain.
        Frame late;
        for (size_t i = 0; i < kLines; ++i) {
            const float delay = m_now[LineDelay + i] + m_now[LineWobble + i];
            const uint32_t whole = static_cast<uint32_t>(delay);
            const float d = delay - static_cast<float>(whole);
            const uint32_t at = position - whole;
            const float a = m_network.at(at + 1)[i];
            const float b = m_network.at(at)[i];
            const float c = m_network.at(at - 1)[i];
            const float e = m_network.at(at - 2)[i];
            late[i] = -d * (d - 1.0f) * (d - 2.0f) * (1.0f / 6.0f) * a + (d + 1.0f) * (d - 1.0f) * (d - 2.0f) * 0.5f * b
                      - (d + 1.0f) * d * (d - 2.0f) * 0.5f * c + (d + 1.0f) * d * (d - 1.0f) * (1.0f / 6.0f) * e;
        }

        // Decay and damping, then a Householder reflection spreads every line into all the others.
        Frame back;
        float sum = 0.0f;
        for (size_t i = 0; i < kLines; ++i) {
            m_dampState[i] = flushed(m_dampState[i] + m_dampCoeff * (late[i] - m_dampState[i]));
            const float high = m_now[LineHighGain + i];
            back[i] = high * late[i] + (m_now[LineGain + i] - high) * m_dampState[i];
            sum += back[i];
        }
        sum *= 2.0f / static_cast<float>(kLines);
        Frame &store = m_network.at(position);
        for (size_t i = 0; i < kLines; ++i)
            store[i] = flushed(back[i] - sum + x[i] * m_now[LateInput]);

        Frame taps;
        for (size_t i = 0; i < kLines; ++i) {
            const float early = 0.6f * sparse[i] + 0.8f * x[i];
            taps[i] = early * m_now[EarlyLevel] + late[i] * m_now[LateLevel];
        }
        output(n, taps);

        if (m_ramping) {
            for (size_t i = 0; i < ControlCount; ++i)
                m_now[i] += m_step[i];
        }
    }
}

void SpaceReverb::process(const float *inLeft, const float *inRight, float *outLeft, float *outRight, int frames)
{
    run(inLeft, inRight, frames, [&](int n, const Frame &taps) {
        float wet[2] = {};
        for (size_t i = 0; i < kLines; ++i) {
            wet[0] += taps[i] * kLeftTap[i];
            wet[1] += taps[i] * kRightTap[i];
        }
        for (size_t channel = 0; channel < 2; ++channel) {
            m_toneState[channel] = flushed(m_toneState[channel] + m_toneCoeff * (wet[channel] - m_toneState[channel]));
        }
        const float mid = 0.5f * (m_toneState[0] + m_toneState[1]);
        const float side = 0.5f * (m_toneState[0] - m_toneState[1]) * m_now[SideLevel];
        outLeft[n] = mid + side;
        outRight[n] = mid - side;
    });
}

void SpaceReverb::addLines(const float *inLeft, const float *inRight, const std::array<float *, 8> &outputs, int frames)
{
    run(inLeft, inRight, frames, [&](int n, const Frame &taps) {
        for (size_t i = 0; i < kLines; ++i) {
            m_lineTone[i] = flushed(m_lineTone[i] + m_toneCoeff * (taps[i] - m_lineTone[i]));
            outputs[i][n] += m_lineTone[i];
        }
    });
}

} // namespace drift
