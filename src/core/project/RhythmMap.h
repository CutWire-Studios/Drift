#pragma once

#include "core/project/Transcript.h"

#include <QList>
#include <QtGlobal>

#include <optional>
#include <span>

namespace drift {

// Which tracker produced the beat grid. Everything else in the map (hits, sections, energy) is
// always the DSP analysis.
enum class RhythmSource : quint8 { Dsp, BeatThis };

struct RhythmOnset
{
    double seconds = 0.0;
    float strength = 0.0f; // 0..1, relative to the strongest onset in the range
};

enum class RhythmHitBand : quint8 { Kick, Snare, Hat };

struct RhythmHit
{
    double seconds = 0.0;
    float strength = 0.0f; // 0..1, relative to the strongest hit of the same band
    RhythmHitBand band = RhythmHitBand::Kick;
};

struct RhythmBeat
{
    double seconds = 0.0;
    // How strongly a cut or accent on this beat is felt: metric position x audible accent x
    // musical context, 0..1.
    float salience = 0.0f;
    float confidence = 0.0f; // 0..1, how much audible onset supports this beat
    int bar = -1;            // index of the bar this beat is in; -1 for pickup beats before bar 0
    qint8 beatInBar = 0;     // 0 is the downbeat
    // Nothing audible marks this beat: the tracker carried the grid across it.
    bool extrapolated = false;

    bool isDownbeat() const { return bar >= 0 && beatInBar == 0; }
};

enum class RhythmSectionKind : quint8 { Intro, Verse, Chorus, Break, Drop, Outro };

struct RhythmSection
{
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    float energy = 0.0f; // mean of RhythmMap::energy over the section, 0..1
    int group = 0;       // sections that sound alike share a group, numbered in order of appearance
    RhythmSectionKind kind = RhythmSectionKind::Verse;
};

// Everything the editor knows about the rhythm of one stretch of audio. All times are absolute
// seconds in whatever timebase the analysis was given (startSeconds is where the audio began).
struct RhythmMap
{
    static constexpr double kEnergyRate = 10.0; // energy samples per second

    RhythmSource source = RhythmSource::Dsp;
    double startSeconds = 0.0;
    double durationSeconds = 0.0;

    // False for ambient, rubato or speech: there is no pulse worth snapping to, so beats is empty
    // and bpm is 0. Onsets, hits, energy and sections are still filled in.
    bool rhythmic = false;
    double bpm = 0.0;        // median tempo of the tracked beats
    double confidence = 0.0; // 0..1 pulse clarity
    int beatsPerBar = 4;

    QList<RhythmBeat> beats;
    QList<RhythmOnset> onsets;
    QList<RhythmHit> hits; // all bands, sorted by time
    QList<RhythmSection> sections;
    QList<double> drops;
    QList<float> energy; // 0..1 at kEnergyRate, sample i at startSeconds + i / kEnergyRate

    QList<double> beatTimes() const
    {
        QList<double> times;
        times.reserve(beats.size());
        for (const RhythmBeat &b : beats)
            times.append(b.seconds);
        return times;
    }

    // Index into beats of the first downbeat, 0 when there is none.
    int firstDownbeat() const
    {
        for (qsizetype i = 0; i < beats.size(); ++i) {
            if (beats[i].isDownbeat())
                return static_cast<int>(i);
        }
        return 0;
    }
};

struct Clip;

// What the user changed on top of a detected grid. Times are seconds in the source file, on the
// grid as it looks after the tempo scale and offset are applied.
struct RhythmCorrections
{
    double offsetSeconds = 0.0;
    double tempoScale = 1.0; // 0.5 keeps every other beat, 2 adds one between each pair
    int downbeatShift = 0;   // moves the downbeat by this many beats
    int beatsPerBar = 0;     // 0 keeps the detected meter
    QList<double> added;
    QList<double> removed;

    bool isEmpty() const
    {
        return offsetSeconds == 0.0 && tempoScale == 1.0 && downbeatShift == 0 && beatsPerBar == 0 && added.isEmpty()
               && removed.isEmpty();
    }
    bool operator==(const RhythmCorrections &) const = default;
};

// A change to RhythmCorrections, as the editor and MCP express it. shift, downbeatShift, add and
// remove are relative to the grid as it is; tempoScale and beatsPerBar replace the stored value.
// Times are timeline seconds or source seconds, whichever the caller says.
struct RhythmCorrectionEdit
{
    double shift = 0.0;
    std::optional<double> tempoScale; // 0.5, 1 or 2
    int downbeatShift = 0;
    std::optional<int> beatsPerBar; // 0 = as detected
    QList<double> add;
    QList<double> remove;
    bool reset = false; // drop every earlier correction first
};

// The rhythm of one media file, analysed from the file's start (times are source seconds), with the
// user's corrections kept apart so a re-analysis never throws them away.
struct SourceRhythm
{
    SourceFingerprint source;
    RhythmMap detected;
    RhythmCorrections corrections;
};

// The detected map with the corrections applied. Beat positions (bar, beat in bar) and salience
// are recomputed when anything was corrected, so the grid stays consistent.
RhythmMap effectiveRhythm(const SourceRhythm &rhythm);

// Index of the beat a correction at `seconds` refers to: the nearest one within a quarter of the
// beat interval (at most 150 ms). -1 when there is none.
qsizetype rhythmBeatNear(const RhythmMap &map, double seconds);

// Maps a source-time map onto the timeline through the clips that play it: each clip's in-point,
// speed (or ramp), reverse and position. Only what falls inside a clip survives. Times in the
// result are timeline seconds; bpm is measured from the mapped beats, so a sped-up clip reads
// faster. A looping clip contributes its first pass only.
RhythmMap rhythmOnTimeline(const RhythmMap &source, std::span<const Clip *const> clips);

} // namespace drift
