#pragma once

#include "engine/repair/RepairTypes.h"

#include <QByteArray>

#include <atomic>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace drift::repair {

class RepairFile;

struct CarveOptions
{
    Codec codec = Codec::Unknown; // known from the index or a reference clip; Unknown probes both
    int lengthSize = 0;           // NAL length prefix size; 0 probes 4, 2, 1 and 3
    int maxMacroblocks = 0;       // frame size in 16x16 blocks when known, bounds slice addresses
    bool rangeComplete = true;    // the media box is entirely inside the file (not cut off)
};

struct CarveResult
{
    Codec codec = Codec::Unknown;
    int lengthSize = 0;
    std::vector<CarvedNal> nals;
    std::vector<AccessUnit> units;
    std::vector<std::pair<int64_t, int64_t>> gaps; // [offset, end) skipped between units
    int64_t truncatedAt = -1; // where readable video stops before the end of the range
    QByteArray inbandParams;  // Annex B VPS/SPS/PPS found in the stream
    QByteArray x264Options;   // the "options: ..." text of an x264 SEI, when present
};

// Probability lower bound (Wilson score, 95%) that a unit is a slice, given `hits` of `n`.
double wilsonLowerBound(int hits, int n);

// Walks the length-prefixed H.264 / H.265 units stored in [begin, end) -- normally the payload
// of an mdat whose index is gone. Skips over interleaved audio by resynchronising on the next
// run of valid units, groups units into pictures and marks the ones cut off by the end of the
// data. Returns codec Unknown when no plausible video stream is found.
CarveResult carveRange(RepairFile &file, int64_t begin, int64_t end, const CarveOptions &options,
                       const std::atomic<bool> *cancel = nullptr,
                       const std::function<void(double)> &progress = {});

} // namespace drift::repair
