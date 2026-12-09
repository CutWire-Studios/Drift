#pragma once

#include "engine/repair/RepairTypes.h"

#include <QByteArray>
#include <QString>

#include <atomic>
#include <cstdint>
#include <vector>

namespace drift::repair {

class RepairFile;

constexpr uint32_t fourcc(const char (&s)[5])
{
    return (uint32_t(uint8_t(s[0])) << 24) | (uint32_t(uint8_t(s[1])) << 16)
           | (uint32_t(uint8_t(s[2])) << 8) | uint32_t(uint8_t(s[3]));
}

QString fourccText(uint32_t type);

struct TrackIndex
{
    uint32_t id = 0;
    uint32_t handler = 0;     // 'vide', 'soun', ...
    uint32_t sampleEntry = 0; // 'avc1', 'hvc1', 'mp4a', ...
    uint32_t timescale = 0;
    int width = 0;
    int height = 0;
    QByteArray codecConfig;   // avcC / hvcC payload
    int samples = 0;
    int64_t durationUs = 0;
};

struct IndexWalk
{
    bool isoBmff = false;
    QString container; // "mp4", "mov" or "fmp4"
    bool hasMoov = false;
    bool moovCutOff = false;
    bool fragmented = false;
    int64_t mdatOffset = -1;
    int64_t mdatHeaderSize = 0;
    int64_t mdatDeclaredEnd = -1;
    int64_t brokenAt = -1; // first byte where the box structure stops making sense
    int missingSamples = 0;
    std::vector<TrackIndex> tracks;
    std::vector<Span> spans; // normalized: sorted, non-overlapping, tiling the file
};

// Reads an MP4/MOV's top-level boxes, its sample tables (moov) and fragments (moof), and lays
// every sample out as a byte span. Never reads media payloads. Bounded by the file size: every
// count and offset is checked before it is used, since the input is exactly the kind of file
// whose headers can't be trusted.
IndexWalk walkIsoBmff(RepairFile &file, const std::atomic<bool> *cancel = nullptr);

// Sorts spans, trims overlaps, clips to the file and fills holes with Unmapped so the result
// tiles [0, fileSize) exactly.
std::vector<Span> normalizeSpans(std::vector<Span> spans, int64_t fileSize);

// Annex B (start-code prefixed) parameter sets from an avcC / hvcC record. `lengthSize`
// receives the NAL length prefix size the record declares.
QByteArray annexBFromCodecConfig(Codec codec, const QByteArray &config, int *lengthSize);

} // namespace drift::repair
