#pragma once

#include <QList>
#include <QtGlobal>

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

} // namespace drift
