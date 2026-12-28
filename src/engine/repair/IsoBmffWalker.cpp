#include "engine/repair/IsoBmffWalker.h"

#include "engine/repair/RepairFile.h"

#include <QHash>

#include <algorithm>
#include <climits>
#include <functional>

namespace drift::repair {

namespace {

// moov and moof are read whole; a real one is a few MB even for hours of footage.
constexpr int64_t kMaxIndexBox = 512LL << 20;
// Upper bound on samples taken from one table, so a corrupt count can't allocate gigabytes.
constexpr uint32_t kMaxSamples = 50'000'000;
// Decode times start each run at most here, so one run of kMaxSamples 32-bit durations (under 2^58)
// and a composition offset cannot overflow.
constexpr int64_t kMaxDecodeTime = INT64_MAX / 2;

uint32_t rd32(const uint8_t *p)
{
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

uint64_t rd64(const uint8_t *p)
{
    return (uint64_t(rd32(p)) << 32) | rd32(p + 4);
}

uint16_t rd16(const uint8_t *p)
{
    return uint16_t((p[0] << 8) | p[1]);
}

bool printableType(uint32_t t)
{
    for (int i = 0; i < 4; ++i) {
        const uint8_t c = uint8_t(t >> (24 - 8 * i));
        if (c < 0x20 || c > 0x7e)
            return false;
    }
    return true;
}

bool knownTopLevel(uint32_t t)
{
    static const uint32_t kTypes[] = {fourcc("ftyp"), fourcc("moov"), fourcc("mdat"), fourcc("free"),
                                      fourcc("skip"), fourcc("wide"), fourcc("pnot"), fourcc("uuid"),
                                      fourcc("styp"), fourcc("sidx"), fourcc("moof"), fourcc("mfra"),
                                      fourcc("meta"), fourcc("prfl")};
    return std::find(std::begin(kTypes), std::end(kTypes), t) != std::end(kTypes);
}

// A view of a box's payload inside a buffer that has already been bounds-checked.
struct BoxView
{
    uint32_t type = 0;
    const uint8_t *data = nullptr;
    size_t size = 0;
};

// Calls `fn` for every child box in [p, p+n). Stops at the first malformed header.
void forEachChild(const uint8_t *p, size_t n, const std::function<void(const BoxView &)> &fn)
{
    size_t at = 0;
    while (at + 8 <= n) {
        uint64_t size = rd32(p + at);
        const uint32_t type = rd32(p + at + 4);
        size_t header = 8;
        if (size == 1) {
            if (at + 16 > n)
                return;
            size = rd64(p + at + 8);
            header = 16;
        } else if (size == 0) {
            size = n - at;
        }
        if (size < header || size > n - at)
            return;
        fn(BoxView{type, p + at + header, size_t(size - header)});
        at += size_t(size);
    }
}

BoxView findChild(const uint8_t *p, size_t n, uint32_t type)
{
    BoxView found;
    forEachChild(p, n, [&](const BoxView &b) {
        if (!found.data && b.type == type)
            found = b;
    });
    return found;
}

struct SampleTables
{
    std::vector<uint32_t> sizes;
    // A constant stsz size is not expanded into `sizes`: its count costs no bytes in the file.
    uint32_t fixedSize = 0;
    uint32_t sampleCount = 0;
    std::vector<uint64_t> chunkOffsets;
    struct ChunkRun { uint32_t firstChunk, samplesPerChunk; };
    std::vector<ChunkRun> chunkRuns;
    struct DeltaRun { uint32_t count; int64_t delta; };
    std::vector<DeltaRun> timeToSample;
    std::vector<DeltaRun> compositionOffsets;
    std::vector<uint32_t> syncSamples; // 1-based
    bool hasSyncTable = false;
};

void parseSampleTables(const BoxView &stbl, SampleTables &t, TrackIndex &track)
{
    forEachChild(stbl.data, stbl.size, [&](const BoxView &b) {
        const uint8_t *p = b.data;
        const size_t n = b.size;
        if (b.type == fourcc("stsd") && n >= 16) {
            const size_t entrySize = rd32(p + 8);
            track.sampleEntry = rd32(p + 12);
            if (entrySize < 8 || entrySize > n - 8)
                return;
            const uint8_t *e = p + 16;
            const size_t en = entrySize - 8;
            if (track.handler == fourcc("vide") && en >= 78) {
                track.width = rd16(e + 24);
                track.height = rd16(e + 26);
                forEachChild(e + 78, en - 78, [&](const BoxView &c) {
                    if (c.type == fourcc("avcC") || c.type == fourcc("hvcC"))
                        track.codecConfig = QByteArray(reinterpret_cast<const char *>(c.data), qsizetype(c.size));
                });
            }
        } else if (b.type == fourcc("stsz") && n >= 12) {
            const uint32_t fixed = rd32(p + 4);
            const uint32_t count = std::min<uint32_t>(rd32(p + 8), kMaxSamples);
            t.fixedSize = fixed;
            t.sizes.clear();
            if (fixed != 0) {
                t.sampleCount = count;
            } else {
                const size_t avail = std::min<size_t>(count, (n - 12) / 4);
                t.sizes.resize(avail);
                for (size_t i = 0; i < avail; ++i)
                    t.sizes[i] = rd32(p + 12 + 4 * i);
                t.sampleCount = uint32_t(avail);
            }
        } else if (b.type == fourcc("stz2") && n >= 12) {
            const int field = p[7];
            const uint32_t count = std::min<uint32_t>(rd32(p + 8), kMaxSamples);
            if (field != 4 && field != 8 && field != 16)
                return;
            const size_t avail = std::min<size_t>(count, ((n - 12) * 8) / size_t(field));
            t.fixedSize = 0;
            t.sampleCount = uint32_t(avail);
            t.sizes.resize(avail);
            for (size_t i = 0; i < avail; ++i) {
                if (field == 16)
                    t.sizes[i] = rd16(p + 12 + 2 * i);
                else if (field == 8)
                    t.sizes[i] = p[12 + i];
                else
                    t.sizes[i] = (i % 2 == 0) ? (p[12 + i / 2] >> 4) : (p[12 + i / 2] & 0xf);
            }
        } else if (b.type == fourcc("stco") && n >= 8) {
            const size_t count = std::min<size_t>(rd32(p + 4), (n - 8) / 4);
            t.chunkOffsets.resize(count);
            for (size_t i = 0; i < count; ++i)
                t.chunkOffsets[i] = rd32(p + 8 + 4 * i);
        } else if (b.type == fourcc("co64") && n >= 8) {
            const size_t count = std::min<size_t>(rd32(p + 4), (n - 8) / 8);
            t.chunkOffsets.resize(count);
            for (size_t i = 0; i < count; ++i)
                t.chunkOffsets[i] = rd64(p + 8 + 8 * i);
        } else if (b.type == fourcc("stsc") && n >= 8) {
            const size_t count = std::min<size_t>(rd32(p + 4), (n - 8) / 12);
            t.chunkRuns.resize(count);
            for (size_t i = 0; i < count; ++i)
                t.chunkRuns[i] = {rd32(p + 8 + 12 * i), rd32(p + 12 + 12 * i)};
        } else if (b.type == fourcc("stts") && n >= 8) {
            const size_t count = std::min<size_t>(rd32(p + 4), (n - 8) / 8);
            t.timeToSample.resize(count);
            for (size_t i = 0; i < count; ++i)
                t.timeToSample[i] = {rd32(p + 8 + 8 * i), int64_t(rd32(p + 12 + 8 * i))};
        } else if (b.type == fourcc("ctts") && n >= 8) {
            const bool signedOffsets = p[0] == 1;
            const size_t count = std::min<size_t>(rd32(p + 4), (n - 8) / 8);
            t.compositionOffsets.resize(count);
            for (size_t i = 0; i < count; ++i) {
                const uint32_t raw = rd32(p + 12 + 8 * i);
                t.compositionOffsets[i] = {rd32(p + 8 + 8 * i),
                                           signedOffsets ? int64_t(int32_t(raw)) : int64_t(raw)};
            }
        } else if (b.type == fourcc("stss") && n >= 8) {
            t.hasSyncTable = true;
            const size_t count = std::min<size_t>(rd32(p + 4), (n - 8) / 4);
            t.syncSamples.resize(count);
            for (size_t i = 0; i < count; ++i)
                t.syncSamples[i] = rd32(p + 8 + 4 * i);
        }
    });
}

// Low 64 bits of a * b. `hi` receives the high 64. MSVC has no __int128, and this product
// (a media timestamp times 1e6) does not fit in 64 bits, while a double drops bits past 2^53.
constexpr uint64_t mul64(uint64_t a, uint64_t b, uint64_t &hi)
{
    const uint64_t a0 = a & 0xffffffffu;
    const uint64_t a1 = a >> 32;
    const uint64_t b0 = b & 0xffffffffu;
    const uint64_t b1 = b >> 32;
    const uint64_t p00 = a0 * b0;
    const uint64_t p01 = a0 * b1;
    const uint64_t p10 = a1 * b0;
    const uint64_t p11 = a1 * b1;
    const uint64_t mid = (p00 >> 32) + (p01 & 0xffffffffu) + (p10 & 0xffffffffu);
    hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    return (p00 & 0xffffffffu) | (mid << 32);
}

// Low 64 bits of (hi:lo) / div. The high half of the quotient is discarded, matching a
// narrowing cast of a 128-bit result.
constexpr uint64_t div128by32(uint64_t hi, uint64_t lo, uint32_t div)
{
    uint64_t rem = hi % div;
    const uint64_t upper = (rem << 32) | (lo >> 32);
    const uint64_t qHi = upper / div;
    rem = upper % div;
    const uint64_t lower = (rem << 32) | (lo & 0xffffffffu);
    return (qHi << 32) | (lower / div);
}

constexpr int64_t toUs(int64_t ticks, uint32_t timescale)
{
    if (timescale == 0)
        return INT64_MIN;
    const bool neg = ticks < 0;
    const uint64_t mag = neg ? (ticks == INT64_MIN ? (uint64_t(1) << 63) : uint64_t(-ticks))
                             : uint64_t(ticks);
    uint64_t hi = 0;
    const uint64_t lo = mul64(mag, 1'000'000, hi);
    const uint64_t q = div128by32(hi, lo, timescale);
    if (!neg)
        return int64_t(q);
    // Magnitude 2^63 is INT64_MIN; negating that cast is undefined.
    if (q == (uint64_t(1) << 63))
        return INT64_MIN;
    return -int64_t(q);
}

static_assert(toUs(0, 90000) == 0);
static_assert(toUs(90000, 90000) == 1'000'000);
static_assert(toUs(1, 3) == 333333);
static_assert(toUs(-5, 3) == -1'666'666);
static_assert(toUs(1, 0) == INT64_MIN);
// 2^50 * 1e6 overflows uint64, so this checks the high half of the product.
static_assert(toUs(int64_t(1) << 50, 1000) == 1125899906842624000LL);
static_assert(toUs(-(int64_t(1) << 50), 1000) == -1125899906842624000LL);

// Per-track running state shared by the moov sample tables and every moof fragment.
struct TrackState
{
    TrackIndex info;
    int ordinal = 0;
    int frame = 0;
    int gop = -1;
    int64_t maxPts = INT64_MIN;
    uint32_t trexDuration = 0, trexSize = 0, trexFlags = 0;
};

// Counts claimed by the file can be far larger than the file, so they saturate.
void addCount(int &v, int64_t n)
{
    v = int(std::min<int64_t>(v + n, INT_MAX));
}

// Every box and every sample takes at least one byte and they do not share them, so a file never
// yields more spans than it has bytes. Corrupt tables that point many samples at the same data
// would otherwise grow without regard to the size of the file.
bool spansFull(const std::vector<Span> &spans, int64_t fileSize)
{
    return int64_t(spans.size()) >= fileSize;
}

void addSample(TrackState &tr, std::vector<Span> &spans, int64_t offset, int64_t size, int64_t pts,
               bool sync, int64_t fileSize, int &missing)
{
    if (size <= 0)
        return;
    const bool video = tr.info.handler == fourcc("vide");
    if (offset >= fileSize || spansFull(spans, fileSize)) {
        addCount(missing, 1);
        if (video)
            addCount(tr.frame, 1);
        return;
    }
    Span s;
    s.offset = offset;
    s.size = size;
    s.track = uint8_t(std::min(tr.ordinal, 255));
    s.ptsUs = toUs(pts, tr.info.timescale);
    if (video) {
        if (sync) {
            ++tr.gop;
            s.kind = SpanKind::VideoKey;
        } else {
            // A frame shown before one decoded earlier was reordered: a B-frame.
            s.kind = (tr.maxPts != INT64_MIN && pts < tr.maxPts) ? SpanKind::VideoB : SpanKind::VideoP;
        }
        tr.maxPts = std::max(tr.maxPts, pts);
        s.gop = tr.gop;
        s.frame = tr.frame;
        addCount(tr.frame, 1);
    } else if (tr.info.handler == fourcc("soun")) {
        s.kind = SpanKind::Audio;
    } else {
        s.kind = SpanKind::OtherMedia;
    }
    if (offset + size > fileSize)
        s.flags |= SpanFlag::PastEof | SpanFlag::Partial;
    spans.push_back(s);
}

void expandMoovTrack(TrackState &tr, const SampleTables &t, std::vector<Span> &spans, int64_t fileSize,
                     int &missing, const std::atomic<bool> *cancel)
{
    const size_t sampleCount = t.sampleCount;
    tr.info.samples = int(sampleCount);
    size_t sample = 0;
    size_t sttsRun = 0, sttsLeft = t.timeToSample.empty() ? 0 : t.timeToSample[0].count;
    size_t cttsRun = 0, cttsLeft = t.compositionOffsets.empty() ? 0 : t.compositionOffsets[0].count;
    size_t syncAt = 0;
    size_t chunkRun = 0;
    uint32_t perChunk = 0;
    int64_t dts = 0;

    // Steps a run-length table over `count` samples and returns the sum of their values.
    auto skipRuns = [](const std::vector<SampleTables::DeltaRun> &runs, size_t &run, size_t &left,
                       size_t count) {
        int64_t sum = 0;
        while (count > 0) {
            while (left == 0 && run + 1 < runs.size())
                left = runs[++run].count;
            if (left == 0)
                break;
            const size_t step = std::min(left, count);
            sum += runs[run].delta * int64_t(step);
            left -= step;
            count -= step;
        }
        return sum;
    };

    for (size_t chunk = 0; chunk < t.chunkOffsets.size() && sample < sampleCount; ++chunk) {
        if (cancel && cancel->load(std::memory_order_relaxed))
            return;
        // The run that covers this (1-based) chunk number.
        while (chunkRun < t.chunkRuns.size() && t.chunkRuns[chunkRun].firstChunk <= chunk + 1)
            perChunk = t.chunkRuns[chunkRun++].samplesPerChunk;
        if (perChunk == 0)
            break;
        int64_t offset = int64_t(std::min(t.chunkOffsets[chunk], uint64_t(fileSize)));
        for (uint32_t i = 0; i < perChunk && sample < sampleCount; ++i, ++sample) {
            if (offset >= fileSize || spansFull(spans, fileSize)) {
                // None of the rest of the chunk can be mapped, so count it in one go.
                const size_t left = std::min<size_t>(perChunk - i, sampleCount - sample);
                size_t present = left;
                if (t.fixedSize == 0) {
                    const auto from = t.sizes.begin() + std::ptrdiff_t(sample);
                    present -= size_t(std::count(from, from + std::ptrdiff_t(left), 0u));
                }
                addCount(missing, int64_t(present));
                if (tr.info.handler == fourcc("vide"))
                    addCount(tr.frame, int64_t(present));
                dts += skipRuns(t.timeToSample, sttsRun, sttsLeft, left);
                skipRuns(t.compositionOffsets, cttsRun, cttsLeft, left);
                sample += left;
                break;
            }
            const uint32_t size = t.fixedSize != 0 ? t.fixedSize : t.sizes[sample];
            int64_t delta = 0;
            while (sttsLeft == 0 && sttsRun + 1 < t.timeToSample.size())
                sttsLeft = t.timeToSample[++sttsRun].count;
            if (sttsLeft > 0) {
                delta = t.timeToSample[sttsRun].delta;
                --sttsLeft;
            }
            int64_t cto = 0;
            while (cttsLeft == 0 && cttsRun + 1 < t.compositionOffsets.size())
                cttsLeft = t.compositionOffsets[++cttsRun].count;
            if (cttsLeft > 0) {
                cto = t.compositionOffsets[cttsRun].delta;
                --cttsLeft;
            }
            bool sync = !t.hasSyncTable;
            while (syncAt < t.syncSamples.size() && t.syncSamples[syncAt] < sample + 1)
                ++syncAt;
            if (syncAt < t.syncSamples.size() && t.syncSamples[syncAt] == sample + 1)
                sync = true;
            addSample(tr, spans, offset, size, dts + cto, sync, fileSize, missing);
            offset += size;
            dts += delta;
        }
    }
    tr.info.durationUs = toUs(dts, tr.info.timescale);
}

void parseMoov(const QByteArray &moov, IndexWalk &walk, QHash<uint32_t, TrackState> &tracks,
               std::vector<Span> &spans, int64_t fileSize, const std::atomic<bool> *cancel)
{
    const auto *p = reinterpret_cast<const uint8_t *>(moov.constData());
    const size_t n = size_t(moov.size());
    int ordinal = 0;
    forEachChild(p, n, [&](const BoxView &b) {
        if (b.type == fourcc("mvex")) {
            walk.fragmented = true;
            forEachChild(b.data, b.size, [&](const BoxView &c) {
                if (c.type != fourcc("trex") || c.size < 24)
                    return;
                TrackState &tr = tracks[rd32(c.data + 4)];
                tr.trexDuration = rd32(c.data + 12);
                tr.trexSize = rd32(c.data + 16);
                tr.trexFlags = rd32(c.data + 20);
            });
            return;
        }
        if (b.type != fourcc("trak"))
            return;
        TrackIndex info;
        const BoxView tkhd = findChild(b.data, b.size, fourcc("tkhd"));
        if (tkhd.data && tkhd.size >= 24)
            info.id = rd32(tkhd.data + (tkhd.data[0] == 1 ? 20 : 12));
        const BoxView mdia = findChild(b.data, b.size, fourcc("mdia"));
        if (!mdia.data)
            return;
        const BoxView mdhd = findChild(mdia.data, mdia.size, fourcc("mdhd"));
        if (mdhd.data && mdhd.size >= 24)
            info.timescale = rd32(mdhd.data + (mdhd.data[0] == 1 ? 20 : 12));
        const BoxView hdlr = findChild(mdia.data, mdia.size, fourcc("hdlr"));
        if (hdlr.data && hdlr.size >= 12)
            info.handler = rd32(hdlr.data + 8);
        const BoxView minf = findChild(mdia.data, mdia.size, fourcc("minf"));
        const BoxView stbl = minf.data ? findChild(minf.data, minf.size, fourcc("stbl")) : BoxView{};
        if (!stbl.data)
            return;
        TrackState &tr = tracks[info.id];
        const TrackState old = tr;
        tr.info = info;
        tr.ordinal = ordinal++;
        tr.trexDuration = old.trexDuration;
        tr.trexSize = old.trexSize;
        tr.trexFlags = old.trexFlags;
        SampleTables tables;
        parseSampleTables(stbl, tables, tr.info);
        expandMoovTrack(tr, tables, spans, fileSize, walk.missingSamples, cancel);
    });
}

void parseMoof(const QByteArray &moof, int64_t moofOffset, QHash<uint32_t, TrackState> &tracks,
               std::vector<Span> &spans, int64_t fileSize, int &missing)
{
    const auto *p = reinterpret_cast<const uint8_t *>(moof.constData());
    forEachChild(p, size_t(moof.size()), [&](const BoxView &traf) {
        if (traf.type != fourcc("traf"))
            return;
        const BoxView tfhd = findChild(traf.data, traf.size, fourcc("tfhd"));
        if (!tfhd.data || tfhd.size < 8)
            return;
        const uint32_t flags = rd32(tfhd.data) & 0xffffff;
        const uint32_t trackId = rd32(tfhd.data + 4);
        auto it = tracks.find(trackId);
        if (it == tracks.end())
            return;
        TrackState &tr = it.value();
        size_t at = 8;
        auto field32 = [&](uint32_t bit, uint32_t fallback) {
            if (!(flags & bit))
                return fallback;
            if (at + 4 > tfhd.size)
                return fallback;
            const uint32_t v = rd32(tfhd.data + at);
            at += 4;
            return v;
        };
        int64_t base = moofOffset;
        if (flags & 0x1) {
            if (at + 8 <= tfhd.size)
                base = int64_t(std::min(rd64(tfhd.data + at), uint64_t(fileSize)));
            at += 8;
        }
        field32(0x2, 0); // sample description index
        const uint32_t defDuration = field32(0x8, tr.trexDuration);
        const uint32_t defSize = field32(0x10, tr.trexSize);
        const uint32_t defFlags = field32(0x20, tr.trexFlags);
        const bool haveDefaultFlags = (flags & 0x20) || tr.trexFlags != 0;

        int64_t dts = 0;
        const BoxView tfdt = findChild(traf.data, traf.size, fourcc("tfdt"));
        if (tfdt.data && tfdt.size >= 8)
            dts = tfdt.data[0] == 1 && tfdt.size >= 12 ? int64_t(std::min(rd64(tfdt.data + 4), uint64_t(kMaxDecodeTime))) : rd32(tfdt.data + 4);

        int64_t cursor = base;
        forEachChild(traf.data, traf.size, [&](const BoxView &trun) {
            if (trun.type != fourcc("trun") || trun.size < 8)
                return;
            const uint32_t tf = rd32(trun.data) & 0xffffff;
            const bool signedCto = trun.data[0] == 1;
            const uint32_t count = std::min<uint32_t>(rd32(trun.data + 4), kMaxSamples);
            dts = std::min(dts, kMaxDecodeTime);
            size_t q = 8;
            if (tf & 0x1) {
                if (q + 4 > trun.size)
                    return;
                cursor = base + int32_t(rd32(trun.data + q));
                q += 4;
            }
            uint32_t firstFlags = 0;
            const bool hasFirstFlags = tf & 0x4;
            if (hasFirstFlags) {
                if (q + 4 > trun.size)
                    return;
                firstFlags = rd32(trun.data + q);
                q += 4;
            }
            const size_t perSample = 4 * (((tf & 0x100) != 0) + ((tf & 0x200) != 0) + ((tf & 0x400) != 0)
                                          + ((tf & 0x800) != 0));
            for (uint32_t i = 0; i < count; ++i) {
                if (perSample && q + perSample > trun.size)
                    break;
                if (!perSample && (defSize == 0 || cursor >= fileSize || spansFull(spans, fileSize))) {
                    // The rest of the run cannot be mapped and is all alike, so count it in one
                    // go: with no per-sample fields the count is bounded by nothing in the file,
                    // and a corrupt one claims millions of samples per trun.
                    const int64_t left = count - i;
                    if (defSize > 0) {
                        addCount(missing, left);
                        if (tr.info.handler == fourcc("vide"))
                            addCount(tr.frame, left);
                    }
                    addCount(tr.info.samples, left);
                    dts += int64_t(defDuration) * left;
                    break;
                }
                const uint32_t duration = (tf & 0x100) ? rd32(trun.data + q) : defDuration;
                q += (tf & 0x100) ? 4 : 0;
                const uint32_t size = (tf & 0x200) ? rd32(trun.data + q) : defSize;
                q += (tf & 0x200) ? 4 : 0;
                uint32_t sflags = (tf & 0x400) ? rd32(trun.data + q) : defFlags;
                q += (tf & 0x400) ? 4 : 0;
                if (i == 0 && hasFirstFlags)
                    sflags = firstFlags;
                int64_t cto = 0;
                if (tf & 0x800) {
                    const uint32_t raw = rd32(trun.data + q);
                    cto = signedCto ? int64_t(int32_t(raw)) : int64_t(raw);
                    q += 4;
                }
                bool sync;
                if ((tf & 0x400) || (i == 0 && hasFirstFlags) || haveDefaultFlags)
                    sync = !(sflags & 0x10000); // sample_is_non_sync_sample
                else
                    sync = i == 0; // no flags anywhere: fragments start on a keyframe
                addSample(tr, spans, cursor, size, dts + cto, sync, fileSize, missing);
                addCount(tr.info.samples, 1);
                cursor += size;
                dts += duration;
            }
            tr.info.durationUs = std::max(tr.info.durationUs, toUs(dts, tr.info.timescale));
        });
    });
}

} // namespace

QString fourccText(uint32_t type)
{
    QString s;
    for (int i = 0; i < 4; ++i) {
        const char c = char(type >> (24 - 8 * i));
        s += (c >= 0x20 && c <= 0x7e) ? QChar::fromLatin1(c) : QLatin1Char('?');
    }
    return s;
}

std::vector<Span> normalizeSpans(std::vector<Span> spans, int64_t fileSize)
{
    std::stable_sort(spans.begin(), spans.end(),
                     [](const Span &a, const Span &b) { return a.offset < b.offset; });
    std::vector<Span> out;
    out.reserve(spans.size() * 2 + 2);
    int64_t cursor = 0;
    auto fill = [&](int64_t to) {
        if (to > cursor) {
            Span gap;
            gap.offset = cursor;
            gap.size = to - cursor;
            gap.kind = SpanKind::Unmapped;
            out.push_back(gap);
        }
    };
    for (Span s : spans) {
        if (s.offset >= fileSize)
            continue;
        if (s.end() > fileSize)
            s.size = fileSize - s.offset;
        if (s.end() <= cursor)
            continue;
        if (s.offset < cursor) {
            s.size = s.end() - cursor;
            s.offset = cursor;
        }
        fill(s.offset);
        out.push_back(s);
        cursor = s.end();
    }
    fill(fileSize);
    return out;
}

IndexWalk walkIsoBmff(RepairFile &file, const std::atomic<bool> *cancel)
{
    IndexWalk walk;
    const int64_t fileSize = file.size();
    std::vector<Span> spans;
    QHash<uint32_t, TrackState> tracks;
    QByteArray moov;
    std::vector<std::pair<int64_t, QByteArray>> moofs;

    int64_t at = 0;
    bool first = true;
    while (at + 8 <= fileSize) {
        if (cancel && cancel->load(std::memory_order_relaxed))
            return walk;
        const uint8_t *h = file.peek(at, static_cast<int>(std::min<int64_t>(16, fileSize - at)));
        if (!h)
            break;
        uint64_t size = rd32(h);
        const uint32_t type = rd32(h + 4);
        int64_t header = 8;
        if (size == 1) {
            if (at + 16 > fileSize) {
                walk.brokenAt = at;
                break;
            }
            size = rd64(h + 8);
            header = 16;
        } else if (size == 0) {
            size = uint64_t(fileSize - at);
        }
        if (!printableType(type) || size < uint64_t(header) || (first && !knownTopLevel(type))) {
            walk.brokenAt = at;
            break;
        }
        if (first) {
            walk.isoBmff = true;
            first = false;
        }
        const int64_t declaredEnd = size > uint64_t(INT64_MAX - at) ? INT64_MAX : at + int64_t(size);
        Span box;
        box.offset = at;
        box.fourcc = type;
        box.kind = SpanKind::Box;
        if (type == fourcc("ftyp") && size >= 12) {
            const uint32_t brand = file.be32(at + header);
            walk.container = brand == fourcc("qt  ") ? QStringLiteral("mov") : QStringLiteral("mp4");
        } else if (type == fourcc("mdat")) {
            if (walk.mdatOffset < 0) {
                walk.mdatOffset = at;
                walk.mdatHeaderSize = header;
                walk.mdatDeclaredEnd = declaredEnd;
            }
            box.size = header; // the payload is laid out by the samples
        } else if (type == fourcc("moov")) {
            if (declaredEnd > fileSize)
                walk.moovCutOff = true;
            else if (int64_t(size) - header <= kMaxIndexBox)
                moov = file.read(at + header, int64_t(size) - header);
        } else if (type == fourcc("moof")) {
            if (declaredEnd <= fileSize && int64_t(size) - header <= kMaxIndexBox)
                moofs.emplace_back(at, file.read(at + header, int64_t(size) - header));
        } else if ((type == fourcc("wide") || type == fourcc("free")) && walk.container.isEmpty()) {
            // QuickTime files from older cameras open on 'wide' with no ftyp at all.
            walk.container = QStringLiteral("mov");
        }
        if (type != fourcc("mdat"))
            box.size = std::min<int64_t>(int64_t(size), fileSize - at);
        spans.push_back(box);
        if (declaredEnd >= fileSize)
            break;
        at = declaredEnd;
    }
    if (!walk.isoBmff)
        return walk;
    if (walk.container.isEmpty())
        walk.container = QStringLiteral("mp4");

    if (!moov.isEmpty()) {
        walk.hasMoov = true;
        parseMoov(moov, walk, tracks, spans, fileSize, cancel);
    }
    if (!moofs.empty()) {
        walk.fragmented = true;
        walk.container = QStringLiteral("fmp4");
        for (const auto &[offset, payload] : moofs)
            parseMoof(payload, offset, tracks, spans, fileSize, walk.missingSamples);
    }
    for (auto it = tracks.cbegin(); it != tracks.cend(); ++it) {
        if (it->info.handler != 0)
            walk.tracks.push_back(it->info);
    }
    std::sort(walk.tracks.begin(), walk.tracks.end(),
              [](const TrackIndex &a, const TrackIndex &b) { return a.id < b.id; });
    walk.spans = normalizeSpans(std::move(spans), fileSize);
    return walk;
}

QByteArray annexBFromCodecConfig(Codec codec, const QByteArray &config, int *lengthSize)
{
    static const char kStart[] = {0, 0, 0, 1};
    const auto *p = reinterpret_cast<const uint8_t *>(config.constData());
    const size_t n = size_t(config.size());
    QByteArray out;
    auto take = [&](size_t &at) {
        if (at + 2 > n)
            return false;
        const size_t len = rd16(p + at);
        at += 2;
        if (at + len > n)
            return false;
        out.append(kStart, 4);
        out.append(reinterpret_cast<const char *>(p + at), qsizetype(len));
        at += len;
        return true;
    };
    if (codec == Codec::H264) {
        if (n < 7 || p[0] != 1)
            return {};
        if (lengthSize)
            *lengthSize = (p[4] & 3) + 1;
        size_t at = 5;
        const int sps = p[at++] & 0x1f;
        for (int i = 0; i < sps; ++i)
            if (!take(at))
                return out;
        if (at >= n)
            return out;
        const int pps = p[at++];
        for (int i = 0; i < pps; ++i)
            if (!take(at))
                return out;
        return out;
    }
    if (codec == Codec::Hevc) {
        if (n < 23)
            return {};
        if (lengthSize)
            *lengthSize = (p[21] & 3) + 1;
        size_t at = 22;
        const int arrays = p[at++];
        for (int a = 0; a < arrays; ++a) {
            if (at + 3 > n)
                return out;
            const int count = rd16(p + at + 1);
            at += 3;
            for (int i = 0; i < count; ++i)
                if (!take(at))
                    return out;
        }
        return out;
    }
    return {};
}

} // namespace drift::repair
