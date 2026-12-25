#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <climits>
#include <cstdint>
#include <vector>

// Plain data shared by the media repair scanner (engine/repair) and its controller. Nothing here
// owns FFmpeg state, so a finished FileReport can be handed between threads as a const value.
namespace drift::repair {

enum class Codec : uint8_t { Unknown, H264, Hevc };

// What a byte range of the file holds. Index* kinds come from the container's sample tables,
// Carved* from walking the raw video units when the index is gone.
enum class SpanKind : uint8_t {
    Box,         // container structure (ftyp, moov, moof, free, the mdat header, ...)
    VideoKey,    // keyframe sample
    VideoP,      // forward-predicted sample
    VideoB,      // reordered (bidirectional) sample
    Audio,
    OtherMedia,  // subtitle, timecode or metadata sample
    CarvedKey,   // keyframe recovered from the raw stream
    CarvedFrame, // other frame recovered from the raw stream
    Gap,         // bytes skipped between recovered frames (usually interleaved audio)
    Truncated,   // where the readable data stops: cut off or unreadable to the end
    Unmapped,    // bytes nothing points at
};

enum class SpanHealth : uint8_t { Unknown, Ok, Concealed, Error };

enum class Verdict : uint8_t { Pending, Healthy, Damaged, Unrecoverable };

namespace SpanFlag {
constexpr uint8_t Partial = 0x1; // the frame's data is cut short
constexpr uint8_t PastEof = 0x2; // the index points past the end of the file
} // namespace SpanFlag

struct Span
{
    int64_t offset = 0;
    int64_t size = 0;
    int64_t ptsUs = INT64_MIN; // INT64_MIN: unknown
    int32_t gop = -1;          // keyframe group, counted from 0
    int32_t frame = -1;        // video frame (index sample or carved unit) in decode order
    uint32_t fourcc = 0;       // Box spans: the box type
    SpanKind kind = SpanKind::Unmapped;
    SpanHealth health = SpanHealth::Unknown;
    uint8_t flags = 0;
    uint8_t track = 0;

    int64_t end() const { return offset + size; }
};

// One NAL unit found by the carver. `offset` is the start of its length prefix.
struct CarvedNal
{
    int64_t offset = 0;
    uint32_t size = 0;      // payload bytes as declared by the length prefix
    uint32_t available = 0; // payload bytes actually present (less than size when cut off)
    uint8_t type = 0;
    bool complete = true;
};

// One picture's worth of NAL units, in decode order.
struct AccessUnit
{
    uint32_t firstNal = 0;
    uint32_t nalCount = 0;
    int64_t offset = 0; // first byte of the first NAL's length prefix
    int64_t end = 0;    // one past the last byte of the last NAL
    int32_t gop = -1;   // -1: before the first keyframe, cannot be decoded
    bool key = false;   // IDR (or IRAP for HEVC) that decoding can start from
    bool intra = false; // every slice is intra
    bool complete = true;
};

struct FileReport
{
    QString path;
    int64_t fileSize = 0;
    Verdict verdict = Verdict::Pending;

    QString container; // "mp4", "mov", "fmp4", "other" or "" before the walk
    bool opens = false;
    bool hasIndex = false; // MP4/MOV sample tables (moov, or moof fragments) were found
    bool fragmented = false;
    int64_t mdatOffset = -1;
    int64_t mdatDeclaredEnd = -1;
    int64_t truncatedAt = -1; // first byte of missing or unreadable data, -1 when none

    Codec codec = Codec::Unknown;
    QString codecName;
    int width = 0;
    int height = 0;
    int rotation = 0;
    double fps = 0;
    int64_t durationUs = 0;

    // Index / decode scan
    int videoFrames = 0;
    int keyframes = 0;
    int decodedOk = 0;
    int concealed = 0;
    int errors = 0;
    int demuxErrors = 0;
    int timestampGaps = 0;
    int missingSamples = 0; // indexed samples that lie past the end of the file

    // Carving
    bool carved = false;
    int nalLengthSize = 0;
    int carvedComplete = 0;
    int carvedPartial = 0;
    int carvedKeys = 0;
    QString paramSource; // "index", "inband", "reference", "guess" or "" when none was found
    bool needsReference = false; // carved video can't be decoded without a reference clip
    QByteArray annexBParams; // SPS/PPS (and VPS) with start codes, for decoding carved units

    QStringList findings; // translated, user-facing sentences

    std::vector<Span> indexSpans;     // sorted by offset, tile the file exactly
    std::vector<Span> recoveredSpans; // same, for the carved layout (empty when not carved)
    std::vector<CarvedNal> nals;
    std::vector<AccessUnit> units;
};

const char *spanKindName(SpanKind kind);
const char *spanHealthName(SpanHealth health);
const char *verdictName(Verdict verdict);

} // namespace drift::repair
