#pragma once

#include "engine/repair/RepairTypes.h"

#include <QString>

#include <atomic>
#include <functional>
#include <vector>

namespace drift::repair {

struct PacketHealth
{
    int64_t pos = -1;
    int64_t size = 0;
    int64_t ptsUs = INT64_MIN;
    bool video = false;
    bool audio = false;
    bool key = false;
    SpanHealth health = SpanHealth::Unknown;
};

struct DecodeScanResult
{
    bool opened = false;
    Codec codec = Codec::Unknown;
    QString codecName;
    int width = 0;
    int height = 0;
    int rotation = 0;
    double fps = 0;
    int64_t durationUs = 0;
    int demuxErrors = 0;
    int timestampGaps = 0;
    std::vector<PacketHealth> packets; // every packet with a known file position, in read order
};

// Demuxes the whole file and decodes its first video stream in software with libavcodec's
// error detection on, recording for every packet whether its picture came out clean, concealed
// or broken. Audio packets are only demuxed. Blocking; polls `cancel`.
DecodeScanResult decodeScan(const QString &path, const std::atomic<bool> *cancel = nullptr,
                            const std::function<void(double)> &progress = {});

} // namespace drift::repair
