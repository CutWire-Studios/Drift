#pragma once

#include "core/project/RhythmMap.h"

#include <QList>

namespace drift {

struct RhythmInput
{
    // Mono PCM at `sampleRate`. Returned times are offset by `startSeconds` so they land in the
    // caller's timebase.
    const float *mono = nullptr;
    int frameCount = 0;
    int sampleRate = 0;
    double startSeconds = 0.0;

    // Optional audio for onsets and drum hits instead of `mono`, such as a separated drum stem.
    // Same rate and length as `mono`. Beats, sections and energy still come from the full mix.
    const float *hitSource = nullptr;

    // Optional per-frame beat probability (0..1) from an ML tracker, `activationFrames` long at
    // `activationRate` frames per second, frame 0 at `startSeconds`. When set it replaces the DSP
    // onset envelope for tempo and beat tracking, and the map's source becomes BeatThis.
    // `downbeatActivation` (same length, may be null) then decides bar phase.
    const float *beatActivation = nullptr;
    const float *downbeatActivation = nullptr;
    int activationFrames = 0;
    double activationRate = 0.0;
};

// Onset, tempo, beat, meter, section, energy, drum-hit and drop analysis of one piece of music,
// built on FFmpeg's av_tx so it costs no extra dependency. Runs a 3-minute track in well under a
// second; still keep it off the GUI thread.
class RhythmAnalysis
{
public:
    // Shorter than this and tempo is meaningless: analyze() returns a non-rhythmic map. Public so
    // callers can reject a range before paying for the mix rather than after.
    static constexpr double kMinAnalysisSec = 4.0;

    static RhythmMap analyze(const RhythmInput &input);

    // Just the onsets of analyze(), for callers that need transients and not a tempo.
    static QList<RhythmOnset> detectOnsets(const float *mono, int frameCount, int sampleRate,
                                           double startSeconds);
};

} // namespace drift
