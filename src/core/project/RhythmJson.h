#pragma once

#include "core/base/Json.h"
#include "core/project/RhythmMap.h"

#include <cstdint>
#include <optional>
#include <vector>

// The saved shape of a SourceRhythm. Columns rather than an object per beat, times rounded to a
// millisecond and 0..1 values to a thousandth, so a song stays a few tens of KB in the project.
namespace drift::json::wire {

struct RhythmSectionJson
{
    int64_t s = 0; // start, ms
    int64_t e = 0; // end, ms
    int g = 0;     // group
    int k = 0;     // RhythmSectionKind
    int v = 0;     // energy, per mille
};

struct RhythmCorrectionsJson
{
    std::optional<std::vector<int64_t>> add; // ms
    std::optional<int> bpb;
    std::optional<int> downbeat;
    std::optional<double> offset;
    std::optional<std::vector<int64_t>> remove; // ms
    std::optional<double> scale;
};

struct SourceRhythmJson
{
    int bpb = 4;
    std::vector<int> bar;
    std::vector<int> bc;       // beat confidence, per mille
    std::vector<int> bi;       // beat in bar
    std::vector<int> bs;       // beat salience, per mille
    std::vector<int64_t> bt;   // beat times, ms
    std::optional<std::vector<int>> bx; // indexes of extrapolated beats
    int conf = 0;              // per mille
    std::optional<RhythmCorrectionsJson> corrections;
    int64_t dur = 0; // ms
    std::vector<int64_t> drops; // ms
    std::vector<int> energy;    // per mille at RhythmMap::kEnergyRate
    std::vector<int> hb;        // hit band
    std::vector<int> hs;        // hit strength, per mille
    std::vector<int64_t> ht;    // hit times, ms
    double bpm = 0.0;
    int64_t mtime = 0;
    std::vector<int> os;     // onset strength, per mille
    std::vector<int64_t> ot; // onset times, ms
    QString path;
    bool rhythmic = false;
    std::vector<RhythmSectionJson> sections;
    int64_t size = 0;
    int src = 0; // RhythmSource
};

SourceRhythmJson rhythmToWire(const SourceRhythm &rhythm);
bool rhythmFromWire(SourceRhythm &rhythm, const SourceRhythmJson &in);

} // namespace drift::json::wire
