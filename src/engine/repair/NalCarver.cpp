#include "engine/repair/NalCarver.h"

#include "engine/repair/RepairFile.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace drift::repair {

namespace {

// Largest legal picture (H.264 level 6.2: 139264 macroblocks), used when the size is unknown.
constexpr int kMaxMacroblocksAnyLevel = 139264;
// No unit is larger than this many bytes per macroblock (raw PCM macroblocks are 384 bytes;
// allow slack for the slice header and many slices).
constexpr int64_t kBytesPerMacroblock = 3072;
// When resyncing, a candidate unit must also look like one compressed picture at most.
constexpr int64_t kResyncBytesPerMacroblock = 400;
constexpr int kResyncLookahead = 4;
constexpr int64_t kFirstGapLimit = 1 << 20;
constexpr int64_t kMinGapLimit = 256 << 10;
constexpr int64_t kMaxGapLimit = 4 << 20;
constexpr int64_t kProbeWindow = 1 << 20;
constexpr int64_t kProbeGap = 256 << 10;
constexpr int kHeaderBytes = 32;

// Exp-Golomb reader over the first bytes of a NAL payload, emulation prevention removed.
class BitReader
{
public:
    BitReader(const uint8_t *p, int n)
    {
        int zeros = 0;
        for (int i = 0; i < n && m_size < int(sizeof m_buf); ++i) {
            if (zeros >= 2 && p[i] == 3) {
                zeros = 0;
                continue;
            }
            zeros = p[i] == 0 ? zeros + 1 : 0;
            m_buf[m_size++] = p[i];
        }
    }
    bool bit(uint32_t &v)
    {
        if (m_pos >= m_size * 8)
            return false;
        v = (m_buf[m_pos >> 3] >> (7 - (m_pos & 7))) & 1;
        ++m_pos;
        return true;
    }
    bool ue(uint32_t &v)
    {
        int leading = 0;
        uint32_t b = 0;
        while (true) {
            if (!bit(b))
                return false;
            if (b)
                break;
            if (++leading > 31)
                return false;
        }
        uint32_t rest = 0;
        for (int i = 0; i < leading; ++i) {
            if (!bit(b))
                return false;
            rest = (rest << 1) | b;
        }
        v = (1u << leading) - 1 + rest;
        return true;
    }

private:
    uint8_t m_buf[kHeaderBytes] = {};
    int m_size = 0;
    int m_pos = 0;
};

struct UnitInfo
{
    bool ok = false;
    uint8_t type = 0;
    bool vcl = false;
    bool firstInPicture = false;
    bool intra = false;
    bool key = false;
    bool paramSet = false;
    bool startsAccessUnit = false; // AUD, parameter set or prefix SEI: opens a new picture
    int ppsId = -1;
};

UnitInfo inspectH264(const uint8_t *p, int avail, int maxMacroblocks)
{
    UnitInfo u;
    if (avail < 2 || (p[0] & 0x80))
        return u;
    const int refIdc = (p[0] >> 5) & 3;
    u.type = p[0] & 0x1f;
    switch (u.type) {
    case 1:
    case 5: {
        if (u.type == 5 && refIdc == 0)
            return u;
        if (avail < 3)
            return u;
        BitReader br(p + 1, avail - 1);
        uint32_t firstMb = 0, sliceType = 0, ppsId = 0;
        if (!br.ue(firstMb) || !br.ue(sliceType) || !br.ue(ppsId))
            return u;
        if (int64_t(firstMb) >= maxMacroblocks || sliceType > 9 || ppsId > 255)
            return u;
        const uint32_t base = sliceType % 5;
        u.intra = base == 2 || base == 4;
        if (u.type == 5 && !u.intra)
            return u;
        u.vcl = true;
        u.firstInPicture = firstMb == 0;
        u.key = u.type == 5;
        u.ppsId = int(ppsId);
        break;
    }
    case 7:
    case 8:
        if (refIdc == 0)
            return u;
        if (u.type == 7) {
            static const uint8_t kProfiles[] = {66, 77, 88, 100, 110, 122, 244, 44, 83, 86, 118, 128, 138, 139, 134, 135};
            if (avail < 4 || std::find(std::begin(kProfiles), std::end(kProfiles), p[1]) == std::end(kProfiles))
                return u;
        }
        u.paramSet = true;
        u.startsAccessUnit = true;
        break;
    case 6:
    case 9:
        if (refIdc != 0)
            return u;
        u.startsAccessUnit = true;
        break;
    case 12:
        if (refIdc != 0)
            return u;
        break;
    default:
        return u;
    }
    u.ok = true;
    return u;
}

UnitInfo inspectHevc(const uint8_t *p, int avail)
{
    UnitInfo u;
    if (avail < 3 || (p[0] & 0x80))
        return u;
    u.type = (p[0] >> 1) & 0x3f;
    const int layer = ((p[0] & 1) << 5) | (p[1] >> 3);
    const int tidPlusOne = p[1] & 7;
    if (layer != 0 || tidPlusOne == 0)
        return u;
    if (u.type <= 9 || (u.type >= 16 && u.type <= 21)) {
        BitReader br(p + 2, avail - 2);
        uint32_t first = 0, skip = 0, ppsId = 0;
        if (!br.bit(first))
            return u;
        if (u.type >= 16 && !br.bit(skip)) // no_output_of_prior_pics_flag
            return u;
        if (!br.ue(ppsId) || ppsId > 63)
            return u;
        u.vcl = true;
        u.firstInPicture = first;
        u.key = u.type >= 16;
        u.ppsId = int(ppsId);
        u.intra = u.key;
    } else if (u.type >= 32 && u.type <= 34) {
        u.paramSet = true;
        u.startsAccessUnit = true;
    } else if (u.type == 35 || u.type == 39) {
        u.startsAccessUnit = true;
    } else if (u.type != 40) {
        return u;
    }
    u.ok = true;
    return u;
}

class Walker
{
public:
    Walker(RepairFile &file, int64_t end, Codec codec, int lengthSize, int maxMacroblocks)
        : m_file(file), m_end(end), m_codec(codec), m_lengthSize(lengthSize),
          m_maxMacroblocks(maxMacroblocks > 0 ? maxMacroblocks : kMaxMacroblocksAnyLevel)
    {
    }

    int64_t unitLength(int64_t at) const
    {
        const uint8_t *p = m_file.peek(at, m_lengthSize);
        if (!p)
            return -1;
        int64_t len = 0;
        for (int i = 0; i < m_lengthSize; ++i)
            len = (len << 8) | p[i];
        return len;
    }

    // Inspects the unit whose length prefix is at `at`. `cutOff` is set when it runs past m_end.
    UnitInfo inspect(int64_t at, int64_t maxLength, int64_t &len, bool &cutOff) const
    {
        UnitInfo none;
        if (at + m_lengthSize >= m_end)
            return none;
        len = unitLength(at);
        const int64_t minLength = m_codec == Codec::Hevc ? 3 : 2;
        if (len < minLength || len > maxLength)
            return none;
        const int64_t payload = at + m_lengthSize;
        const int avail = int(std::min<int64_t>({len, kHeaderBytes, m_end - payload}));
        const uint8_t *p = m_file.peek(payload, avail);
        if (!p)
            return none;
        UnitInfo u = m_codec == Codec::Hevc ? inspectHevc(p, avail) : inspectH264(p, avail, m_maxMacroblocks);
        if (u.ok && u.vcl && len < 4)
            u.ok = false;
        // Access unit delimiters are one byte of payload; parameter sets are small.
        const bool aud = m_codec == Codec::Hevc ? u.type == 35 : u.type == 9;
        if (u.ok && aud && len != (m_codec == Codec::Hevc ? 3 : 2))
            u.ok = false;
        if (u.ok && u.paramSet && len > 1024)
            u.ok = false;
        cutOff = payload + len > m_end;
        return u;
    }

    int64_t maxUnit() const { return int64_t(m_maxMacroblocks) * kBytesPerMacroblock + 4096; }
    int64_t maxResyncUnit() const { return int64_t(m_maxMacroblocks) * kResyncBytesPerMacroblock + 4096; }

    // How many valid units chain from `at` (stops at `limit`); `slices` counts the VCL ones.
    int chain(int64_t at, int limit, int *slices = nullptr) const
    {
        int n = 0;
        while (n < limit) {
            int64_t len = 0;
            bool cutOff = false;
            const UnitInfo u = inspect(at, maxUnit(), len, cutOff);
            if (!u.ok)
                break;
            ++n;
            if (slices && u.vcl)
                ++*slices;
            if (cutOff)
                break;
            at += m_lengthSize + len;
            if (at == m_end)
                break;
        }
        return n;
    }

    // Where the video continues after unreadable bytes at `from`: the first offset that starts a
    // picture and chains kResyncLookahead valid units. Containers often put an audio chunk after
    // every picture, so a full chain may never come; then the earliest "strong" candidate (a
    // picture start that uses the stream's PPS) wins, unless a full chain turns up inside the
    // bytes that candidate claims -- which would make it a false match in audio data.
    int64_t resync(int64_t from, int64_t limit, const std::atomic<bool> *cancel) const
    {
        int64_t stop = std::min(m_end, from + limit);
        int64_t weak = -1;
        int64_t cutCandidate = -1;
        for (int64_t at = from; at < stop; ++at) {
            if ((at & 0xffff) == 0 && cancel && cancel->load(std::memory_order_relaxed))
                return -1;
            int64_t len = 0;
            bool cutOff = false;
            const UnitInfo u = inspect(at, maxResyncUnit(), len, cutOff);
            if (!u.ok || !(u.startsAccessUnit || (u.vcl && u.firstInPicture)))
                continue;
            if (cutOff) {
                // Runs past the end of the data: the real last picture of a cut-off recording,
                // or noise with a large length. Only taken when nothing better turns up.
                if (cutCandidate < 0)
                    cutCandidate = at;
                continue;
            }
            const int64_t next = at + m_lengthSize + len;
            if (next == m_end || chain(at, kResyncLookahead) == kResyncLookahead)
                return at;
            // A picture start that uses the stream's PPS, or a parameter set / SEI / AUD that is
            // followed straight away by another unit, as they always are.
            const bool strong = u.vcl ? len >= 8 && (m_ppsId < 0 || u.ppsId == m_ppsId)
                                      : chain(at, 2) == 2;
            if (weak < 0 && strong) {
                weak = at;
                // From here on, only look for a better match inside this candidate's own bytes.
                stop = std::min(m_end, next);
            }
        }
        return weak >= 0 ? weak : cutCandidate;
    }

    RepairFile &m_file;
    int64_t m_end;
    Codec m_codec;
    int m_lengthSize;
    int m_maxMacroblocks;
    int m_ppsId = -1; // PPS the stream's slices use, once seen
};

struct Candidate
{
    Codec codec = Codec::Unknown;
    int lengthSize = 0;
    int64_t start = -1;
    int units = 0;
    double score = 0;
};

Candidate probe(RepairFile &file, int64_t begin, int64_t end, const CarveOptions &options,
                const std::atomic<bool> *cancel)
{
    std::vector<Codec> codecs;
    if (options.codec != Codec::Unknown)
        codecs.push_back(options.codec);
    else
        codecs = {Codec::H264, Codec::Hevc};
    std::vector<int> sizes;
    if (options.lengthSize > 0)
        sizes.push_back(options.lengthSize);
    else
        sizes = {4, 2, 1, 3};

    Candidate best;
    for (Codec codec : codecs) {
        for (int ls : sizes) {
            Walker w(file, end, codec, ls, options.maxMacroblocks);
            // The media box often opens on audio, so look for where video starts.
            const int64_t start = w.chain(begin, kResyncLookahead) >= kResyncLookahead
                                      ? begin
                                      : w.resync(begin, kProbeWindow, cancel);
            if (start < 0)
                continue;
            if (codecs.size() == 1 && sizes.size() == 1)
                return {codec, ls, start, 0, 0}; // nothing to choose between
            // A walk over a fixed amount of data that resyncs like the real one (containers that
            // put an audio chunk after every picture never show two video units back to back).
            // A wrong length size or codec still "covers" most bytes -- noise reads as units of
            // random length with tiny gaps between them -- so coverage alone can't tell them
            // apart. What noise can't fake is consistency: every slice of a real stream names the
            // same PPS, while random bytes spread their PPS ids out.
            const int64_t budget = std::min(kProbeWindow, end - start);
            int64_t sliceBytes = 0;
            int units = 0;
            std::array<int, 64> ppsVotes{};
            int slices = 0;
            int zeroBefore = 0;
            int64_t at = start;
            while (at < start + budget) {
                int64_t len = 0;
                bool cutOff = false;
                const UnitInfo u = w.inspect(at, w.maxUnit(), len, cutOff);
                if (u.ok) {
                    ++units;
                    const uint8_t *before = at > begin ? file.peek(at - 1, 1) : nullptr;
                    if (before && *before == 0)
                        ++zeroBefore;
                    // A unit that runs past the data is unconfirmed: noise with a huge length
                    // would otherwise claim the whole window.
                    if (cutOff)
                        break;
                    if (u.vcl) {
                        sliceBytes += ls + len;
                        ++slices;
                        if (u.ppsId < int(ppsVotes.size()))
                            ++ppsVotes[size_t(u.ppsId)];
                    }
                    at += ls + len;
                    continue;
                }
                const int64_t next = w.resync(at + 1, kProbeGap, cancel);
                if (next < 0)
                    break;
                at = next;
            }
            if (units < 2)
                continue;
            const int samePps = *std::max_element(ppsVotes.begin(), ppsVotes.end());
            const double share = double(std::min(sliceBytes, budget)) / double(budget);
            // A length size that is too short reads the low bytes of the true prefix, so it walks
            // the real units too, but each one then sits right after the prefix's zero high byte.
            const double shifted = double(zeroBefore) / units;
            Candidate c{codec, ls, start, units, share * wilsonLowerBound(samePps, slices) * (1.0 - shifted)};
            // HEVC must beat H.264 outright: its header check is the looser of the two.
            const bool better = best.start < 0 || c.score > best.score
                                || (c.score == best.score && c.start < best.start);
            if (better)
                best = c;
        }
    }
    return best;
}

QByteArray readX264Options(RepairFile &file, int64_t payload, int64_t len)
{
    const QByteArray sei = file.read(payload, std::min<int64_t>(len, 8192));
    const qsizetype at = sei.indexOf("options: ");
    if (at < 0 || !sei.contains("x264"))
        return {};
    qsizetype stop = sei.indexOf('\0', at);
    if (stop < 0)
        stop = sei.size();
    return sei.mid(at + 9, stop - at - 9);
}

} // namespace

double wilsonLowerBound(int hits, int n)
{
    if (n <= 0)
        return 0;
    constexpr double z = 1.96;
    const double p = double(hits) / n;
    const double denom = 1 + z * z / n;
    const double centre = p + z * z / (2.0 * n);
    const double margin = z * std::sqrt(p * (1 - p) / n + z * z / (4.0 * n * n));
    return (centre - margin) / denom;
}

CarveResult carveRange(RepairFile &file, int64_t begin, int64_t end, const CarveOptions &options,
                       const std::atomic<bool> *cancel, const std::function<void(double)> &progress)
{
    CarveResult result;
    end = std::min(end, file.size());
    if (begin < 0 || end - begin < 16)
        return result;

    const Candidate found = probe(file, begin, end, options, cancel);
    if (found.start < 0)
        return result;
    result.codec = found.codec;
    result.lengthSize = found.lengthSize;
    if (found.start > begin)
        result.gaps.emplace_back(begin, found.start);

    Walker w(file, end, found.codec, found.lengthSize, options.maxMacroblocks);
    std::vector<UnitInfo> infos;
    int64_t at = found.start;
    int64_t gapLimit = kFirstGapLimit;
    int64_t widestGap = 0;
    int64_t lastProgress = at;
    QByteArray vps, sps, pps;

    while (at < end) {
        if (cancel && cancel->load(std::memory_order_relaxed))
            return result;
        if (progress && at - lastProgress > (8 << 20)) {
            lastProgress = at;
            progress(double(at - begin) / double(end - begin));
        }
        int64_t len = 0;
        bool cutOff = false;
        const UnitInfo u = w.inspect(at, w.maxUnit(), len, cutOff);
        if (u.ok) {
            CarvedNal nal;
            nal.offset = at;
            nal.size = uint32_t(len);
            nal.available = uint32_t(std::min<int64_t>(len, end - at - found.lengthSize));
            nal.type = u.type;
            nal.complete = !cutOff;
            result.nals.push_back(nal);
            infos.push_back(u);
            if (u.vcl && w.m_ppsId < 0)
                w.m_ppsId = u.ppsId;
            const int64_t payload = at + found.lengthSize;
            if (u.paramSet && nal.complete && len < 4096) {
                QByteArray unit = file.read(payload, len);
                unit.prepend(QByteArray("\0\0\0\1", 4));
                QByteArray &slot = found.codec == Codec::Hevc
                                       ? (u.type == 32 ? vps : u.type == 33 ? sps : pps)
                                       : (u.type == 7 ? sps : pps);
                if (!slot.contains(unit))
                    slot += unit;
            } else if (found.codec == Codec::H264 && u.type == 6 && result.x264Options.isEmpty()) {
                result.x264Options = readX264Options(file, payload, len);
            }
            if (cutOff) {
                result.truncatedAt = at;
                break;
            }
            at = payload + len;
            continue;
        }

        const int64_t next = w.resync(at + 1, gapLimit, cancel);
        if (next < 0) {
            // A short tail inside a complete media box is just a final audio chunk.
            if (options.rangeComplete && end - at <= gapLimit) {
                result.gaps.emplace_back(at, end);
            } else {
                result.truncatedAt = at;
                // The unit before the break was only accepted because of its own header; nothing
                // after it confirms its length, so it may run into the damage.
                if (!result.nals.empty())
                    result.nals.back().complete = false;
            }
            break;
        }
        result.gaps.emplace_back(at, next);
        widestGap = std::max(widestGap, next - at);
        gapLimit = std::clamp(widestGap * 8, kMinGapLimit, kMaxGapLimit);
        at = next;
    }
    result.inbandParams = vps + sps + pps;

    // Group units into pictures.
    AccessUnit cur;
    bool curHasVcl = false;
    bool curIntra = true;
    auto flush = [&](uint32_t nextNal) {
        if (cur.nalCount > 0 && curHasVcl) {
            cur.intra = curIntra;
            result.units.push_back(cur);
        }
        cur = AccessUnit{};
        cur.firstNal = nextNal;
        curHasVcl = false;
        curIntra = true;
    };
    for (uint32_t i = 0; i < result.nals.size(); ++i) {
        const UnitInfo &u = infos[i];
        const CarvedNal &nal = result.nals[i];
        const bool opens = (u.vcl && u.firstInPicture) || u.startsAccessUnit;
        // Units between two pictures that are not separated by a gap belong to the next one.
        const bool gapBefore = i > 0 && result.nals[i - 1].offset + w.m_lengthSize + result.nals[i - 1].size != nal.offset;
        if (curHasVcl && (opens || gapBefore))
            flush(i);
        else if (!curHasVcl && gapBefore && cur.nalCount > 0)
            flush(i);
        if (cur.nalCount == 0) {
            cur.firstNal = i;
            cur.offset = nal.offset;
        }
        ++cur.nalCount;
        cur.end = nal.offset + found.lengthSize + nal.available;
        cur.complete = cur.complete && nal.complete;
        if (u.vcl) {
            curHasVcl = true;
            curIntra = curIntra && u.intra;
            cur.key = cur.key || u.key;
        }
    }
    flush(uint32_t(result.nals.size()));

    // Streams with no IDR at all (some cameras only send recovery-point I-pictures) can still be
    // decoded from any intra picture.
    const bool anyKey = std::any_of(result.units.begin(), result.units.end(), [](const AccessUnit &a) { return a.key; });
    int gop = -1;
    for (AccessUnit &a : result.units) {
        if (!anyKey)
            a.key = a.intra;
        if (a.key)
            ++gop;
        a.gop = gop;
    }
    if (progress)
        progress(1.0);
    return result;
}

} // namespace drift::repair
