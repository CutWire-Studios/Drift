#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace drift {

// An algorithmic room: low cut, pre-delay, four diffusion steps, then an eight-line feedback delay
// network. Wet signal only and free of JUCE and Qt, so one instance can serve a clip effect and
// another a shared send bus; the caller owns the dry path and the mix.
//
// prepare() allocates. setParameters(), process() and reset() neither allocate nor lock, and all
// belong to the thread that processes. Output depends only on the input and parameter history since
// reset(), never on the block sizes: parameters are picked up on a fixed frame grid.
class SpaceReverb
{
public:
    struct Parameters
    {
        float decaySeconds = 1.4f; // 0.2 .. 10, RT60 of the mid band
        float distance = 0.35f;    // 0 .. 1, early reflections to late tail
        float tone = -0.15f;       // -1 dark .. 1 bright
        float size = 0.45f;        // 0 .. 1
        float preDelayMs = 20.0f;  // 0 .. 200
        float lowCutHz = 150.0f;   // 20 .. 1000
        float width = 1.0f;        // 0 mono .. 1
        float movement = 0.15f;    // 0 .. 1, slow modulation of the tail
        bool freeze = false;       // hold the current tail and ignore new input
    };

    void prepare(double sampleRate);

    // Values glide to a change; the first process() after reset() starts at them.
    void setParameters(const Parameters &parameters) { m_parameters = parameters; }

    // Pass the same pointer twice for mono input. Outputs may alias inputs. Steady noise comes out
    // about as loud as it went in, whatever the decay.
    void process(const float *inLeft, const float *inRight, float *outLeft, float *outRight, int frames);
    // The same room with its delay lines kept apart, for a caller that places them around the
    // listener: adds one of them to each output. They are unrelated to each other, and all eight
    // together about as loud as one side of process(). Width does not apply.
    void addLines(const float *inLeft, const float *inRight, const std::array<float *, 8> &outputs, int frames);

    void reset();

private:
    static constexpr int kLines = 8;
    static constexpr int kSteps = 4;
    static constexpr int kTick = 16; // frames between control updates

    using Frame = std::array<float, kLines>;

    // Power-of-two ring of eight-channel frames.
    struct Ring
    {
        std::vector<Frame> frames;
        uint32_t mask = 0;

        void allocate(double maxDelay);
        Frame &at(uint32_t position) { return frames.data()[position & mask]; }
    };

    // What the parameters glide through, in the units they glide best in.
    enum Glide { LogDecay, Distance, Tone, Size, PreDelay, LogLowCut, Width, Movement, Freeze, GlideCount };

    // Everything process() ramps per frame.
    enum Control {
        LineDelay = 0,
        LineGain = LineDelay + kLines,
        LineHighGain = LineGain + kLines,
        LineWobble = LineHighGain + kLines,
        InputGain = LineWobble + kLines,
        LateInput,
        EarlyLevel,
        LateLevel,
        SideLevel,
        PreDelayFrames,
        SizeScale,
        ControlCount = 40 // rounded up to whole vectors
    };

    std::array<double, GlideCount> glideTargets() const;
    void computeControls(bool sizeMoving, bool preDelayMoving);
    void computeWobble();
    void tick();
    // Runs the network; `output(frame, lines)` takes what the eight lines give at a frame.
    template <typename Output>
    void run(const float *inLeft, const float *inRight, int frames, const Output &output);

    Parameters m_parameters;
    double m_sampleRate = 48000.0;

    std::array<double, GlideCount> m_glide{}; // double: a slow glide would stall on float rounding
    std::array<double, GlideCount> m_glideCoeff{};
    std::array<float, ControlCount> m_now{};
    std::array<float, ControlCount> m_step{};
    std::array<float, ControlCount> m_target{};
    bool m_ramping = false;
    bool m_diffuserMoving = false;
    int m_tickFrame = 0;
    std::array<double, kLines> m_phase{};

    std::array<Ring, kSteps> m_diffusers;
    std::array<std::array<float, kLines>, kSteps> m_diffuserDelay{};     // at the current size
    std::array<std::array<uint32_t, kLines>, kSteps> m_diffuserFrames{}; // the same, settled
    Ring m_network;
    std::vector<std::array<float, 2>> m_preDelay;
    uint32_t m_preDelayMask = 0;
    uint32_t m_position = 0;

    // Low cut: a state variable high-pass.
    float m_cutA1 = 1.0f;
    float m_cutA2 = 0.0f;
    float m_cutA3 = 0.0f;
    float m_cutState1[2] = {};
    float m_cutState2[2] = {};

    float m_dampCoeff = 1.0f;
    Frame m_dampState{};
    float m_toneCoeff = 1.0f;
    float m_toneState[2] = {};
    Frame m_lineTone{};
};

} // namespace drift
