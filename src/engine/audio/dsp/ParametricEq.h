#pragma once

#include <array>
#include <cstddef>

namespace drift {

// A stereo parametric equaliser with a fixed set of bands, and the maths of its response. The
// curve editor draws eqResponseDb(), which evaluates the very filters ParametricEq runs, so the
// curve cannot drift away from the sound. Free of Qt and JUCE.

enum class EqShape { HighPass, LowShelf, Bell, HighShelf, LowPass };

// One band and the pedal knobs (and manifest parameters) that hold it. Low, Mid and High keep the
// frequencies and widths of the three-band EQ this replaced, whose parameters had the same names.
struct EqBandSpec
{
    EqShape shape;
    const char *freqKey;
    const char *gainKey; // null for the two cuts
    const char *qKey;
    const char *freqLabel;
    const char *gainLabel;
    const char *qLabel;
    double minFreq;
    double maxFreq;
    double defaultFreq;
    double minQ;
    double maxQ;
    double defaultQ;
};

inline constexpr double kEqGainRangeDb = 18.0;
inline constexpr double kEqMinHz = 20.0;
inline constexpr double kEqMaxHz = 20000.0;
inline constexpr const char *kEqOutputKey = "output";

inline constexpr std::size_t kEqBandCount = 7;
// The cuts are off at the end of their range: 20 Hz for the low one, 20 kHz for the high one.
inline constexpr std::array<EqBandSpec, kEqBandCount> kEqBands{{
    {EqShape::HighPass, "lowcut_freq", nullptr, "lowcut_q", "Low Cut", nullptr, "Low Cut Resonance", 20, 2000, 20, 0.5, 4, 0.707},
    {EqShape::LowShelf, "low_freq", "low", "low_q", "Low Frequency", "Low", "Low Slope", 20, 2000, 110, 0.4, 1.5, 0.707},
    {EqShape::Bell, "lowmid_freq", "lowmid", "lowmid_q", "Low Mid Frequency", "Low Mid", "Low Mid Focus", 20, 20000, 300, 0.3, 10, 1},
    {EqShape::Bell, "mid_freq", "mid", "mid_q", "Mid Frequency", "Mid", "Mid Focus", 20, 20000, 1000, 0.3, 10, 1.2},
    {EqShape::Bell, "highmid_freq", "highmid", "highmid_q", "High Mid Frequency", "High Mid", "High Mid Focus", 20, 20000, 3500, 0.3, 10, 1},
    {EqShape::HighShelf, "high_freq", "high", "high_q", "High Frequency", "High", "High Slope", 500, 20000, 8000, 0.4, 1.5, 0.707},
    {EqShape::LowPass, "highcut_freq", nullptr, "highcut_q", "High Cut", nullptr, "High Cut Resonance", 500, 20000, 20000, 0.5, 4, 0.707},
}};

struct EqBandSettings
{
    double freq = 1000.0;
    double gainDb = 0.0;
    double q = 1.0;
};

struct EqSettings
{
    std::array<EqBandSettings, kEqBandCount> bands;
    double outputDb = 0.0;

    EqSettings()
    {
        for (std::size_t i = 0; i < kEqBandCount; ++i)
            bands[i] = {kEqBands[i].defaultFreq, 0.0, kEqBands[i].defaultQ};
    }
};

// A second-order filter as a state-variable one: H(s) = (hp s^2 + bp s + lp) / (s^2 + k s + 1) with
// s = j tan(pi f / rate) / g. {g, k, 1, k, 1} passes everything through.
struct EqFilter
{
    double g = 0.1;
    double k = 1.0;
    double hp = 1.0;
    double bp = 1.0;
    double lp = 1.0;

    bool isIdentity() const { return hp == 1.0 && bp == k && lp == 1.0; }
    double magnitude(double hz, double sampleRate) const;
};

EqFilter designEqBand(EqShape shape, const EqBandSettings &settings, double sampleRate);

// The whole equaliser at one frequency, output gain included.
double eqResponseDb(const EqSettings &settings, double hz, double sampleRate);

// Settings are targets: the filters glide there, so a drag or automation makes no steps. Bands that
// do nothing are skipped, and with all of them flat the signal passes through bit for bit.
class ParametricEq
{
public:
    ParametricEq();

    void setFrequency(std::size_t band, double hz);
    void setGainDb(std::size_t band, double db);
    void setQ(std::size_t band, double q);
    void setOutputDb(double db);

    void prepare(double sampleRate);
    // Clears the filters and jumps to the current targets.
    void reset();
    // In place. `right` may be null for mono.
    void process(float *left, float *right, int frames);

private:
    // Linear from where it is to the target, over kGlideSeconds.
    struct Glide
    {
        double value = 0.0;
        double target = 0.0;
        double step = 0.0;
        int left = 0;

        void aim(double to, int steps);
        void advance();
        void snap();
    };
    struct Band
    {
        Glide freq; // log2 Hz
        Glide gain; // dB
        Glide q;    // log2
        EqFilter now;
        EqFilter next;
        EqFilter step; // towards `next` per sample, while gliding
        double state[4] = {};
        bool gliding = false;
    };

    EqFilter design(std::size_t band) const;
    void beginSlice();
    static void run(Band &band, float *left, float *right, int frames);

    std::array<Band, kEqBandCount> m_bands;
    Glide m_output;
    double m_gain = 1.0;
    double m_gainStep = 0.0;
    double m_sampleRate = 48000.0;
    int m_glideSlices = 1;
    int m_sliceLeft = 0;
};

} // namespace drift
