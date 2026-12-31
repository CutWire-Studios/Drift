#pragma once

#include "core/base/Time.h"

#include <QList>
#include <QString>

#include <vector>

namespace drift {

class Project;

// How loud a sound is on average in each sixth of an octave from 40 Hz up, in dB. Empty when there
// was nothing to measure.
struct LongTermSpectrum
{
    static constexpr double kLowestHz = 40.0;
    static constexpr int kBandsPerOctave = 6;
    static constexpr int kBands = 54; // to 20 kHz

    std::vector<double> bandDb;

    bool isEmpty() const { return bandDb.empty(); }
    static double bandHz(int band);
};

// Averages 4096-sample windows of mono sound, leaving the near-silent ones out.
class LongTermSpectrumMeter
{
public:
    void add(const float *mono, int frames, int sampleRate);
    LongTermSpectrum result() const;

private:
    std::vector<double> m_power;
    int m_windows = 0;
    int m_sampleRate = 0;
};

// The dry sound of a clip, or of the whole mix when `clipId` is empty, over [startUs, startUs +
// durationUs): no effects, fades or volume. Long stretches are sampled in evenly spread pieces.
// `project` is altered on the way. Blocks on decoding, so not for the GUI thread.
LongTermSpectrum measureClipSpectrum(Project &project, const QString &clipId, TimeUs startUs, TimeUs durationUs);

enum class EqHelp { ReduceMud, AddClarity };

// One equaliser band (an index into kEqBands) and where to put it.
struct EqMove
{
    std::size_t band = 0;
    double freq = 0.0;
    double gainDb = 0.0;
    double q = 1.0;
};

// What a helper would set. Mud is cut where the clip is thickest between 150 and 500 Hz; clarity is
// raised where it is weakest between 2 and 5 kHz, with a little air on top when the clip has any.
// "Thick" and "weak" are measured against the straight line that fits the clip's own spectrum. At
// most 4 dB. An empty spectrum gives fixed values.
QList<EqMove> adviseEq(EqHelp help, const LongTermSpectrum &spectrum);

} // namespace drift
