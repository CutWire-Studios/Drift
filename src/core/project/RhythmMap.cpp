#include "core/project/RhythmMap.h"

#include "core/base/Time.h"
#include "core/project/RhythmJson.h"
#include "core/project/clip/Clip.h"

#include <algorithm>
#include <cmath>

namespace drift {
namespace {

// A beat counts as the same one when a correction lands within this share of the beat interval.
constexpr double kMatchShare = 0.25;
constexpr double kMatchCapSec = 0.15;

double medianInterval(const QList<RhythmBeat> &beats)
{
    if (beats.size() < 2)
        return 0.0;
    std::vector<double> gaps;
    gaps.reserve(static_cast<size_t>(beats.size() - 1));
    for (qsizetype i = 1; i < beats.size(); ++i)
        gaps.push_back(beats[i].seconds - beats[i - 1].seconds);
    std::nth_element(gaps.begin(), gaps.begin() + static_cast<std::ptrdiff_t>(gaps.size() / 2), gaps.end());
    return gaps[gaps.size() / 2];
}

qsizetype nearestBeat(const QList<RhythmBeat> &beats, double seconds)
{
    if (beats.isEmpty())
        return -1;
    const auto next = std::lower_bound(beats.cbegin(), beats.cend(), seconds,
                                       [](const RhythmBeat &b, double t) { return b.seconds < t; });
    qsizetype best = next - beats.cbegin();
    if (best >= beats.size())
        best = beats.size() - 1;
    if (best > 0 && std::abs(beats[best - 1].seconds - seconds) < std::abs(beats[best].seconds - seconds))
        --best;
    return best;
}

double matchTolerance(double interval)
{
    return std::min(kMatchCapSec, interval > 0.0 ? interval * kMatchShare : kMatchCapSec);
}

int floorMod(int a, int b)
{
    const int m = a % b;
    return m < 0 ? m + b : m;
}

int floorDiv(int a, int b)
{
    return (a - floorMod(a, b)) / b;
}

} // namespace

RhythmMap effectiveRhythm(const SourceRhythm &rhythm)
{
    RhythmMap map = rhythm.detected;
    const RhythmCorrections &c = rhythm.corrections;
    if (c.isEmpty())
        return map;

    QList<RhythmBeat> beats = map.beats;
    const int detectedAnchor = map.firstDownbeat();
    double anchorSeconds = beats.isEmpty() ? 0.0 : beats[std::min<qsizetype>(detectedAnchor, beats.size() - 1)].seconds;

    if (c.tempoScale < 0.75 && beats.size() > 1) {
        QList<RhythmBeat> kept;
        for (qsizetype i = 0; i < beats.size(); ++i) {
            if (floorMod(static_cast<int>(i) - detectedAnchor, 2) == 0)
                kept.append(beats[i]);
        }
        beats = kept;
    } else if (c.tempoScale > 1.5 && beats.size() > 1) {
        QList<RhythmBeat> doubled;
        for (qsizetype i = 0; i < beats.size(); ++i) {
            doubled.append(beats[i]);
            if (i + 1 < beats.size()) {
                RhythmBeat mid = beats[i];
                mid.seconds = 0.5 * (beats[i].seconds + beats[i + 1].seconds);
                mid.confidence = 0.5f * std::min(beats[i].confidence, beats[i + 1].confidence);
                mid.extrapolated = false;
                doubled.append(mid);
            }
        }
        beats = doubled;
    }

    for (RhythmBeat &b : beats)
        b.seconds += c.offsetSeconds;
    anchorSeconds += c.offsetSeconds;

    const double interval = std::max(medianInterval(beats), 0.0);
    const double tolerance = matchTolerance(interval);
    for (double t : c.removed) {
        const qsizetype at = nearestBeat(beats, t);
        if (at >= 0 && std::abs(beats[at].seconds - t) <= tolerance)
            beats.removeAt(at);
    }
    for (double t : c.added) {
        const qsizetype at = nearestBeat(beats, t);
        if (at >= 0 && std::abs(beats[at].seconds - t) <= tolerance)
            continue;
        RhythmBeat b;
        b.seconds = t;
        b.confidence = 1.0f;
        const auto pos = std::lower_bound(beats.begin(), beats.end(), t,
                                          [](const RhythmBeat &x, double v) { return x.seconds < v; });
        beats.insert(pos, b);
    }

    map.beatsPerBar = c.beatsPerBar > 0 ? c.beatsPerBar : std::max(1, map.beatsPerBar);
    const int bpb = map.beatsPerBar;
    const qsizetype anchorBeat = nearestBeat(beats, anchorSeconds);
    const int anchor = static_cast<int>(std::max<qsizetype>(anchorBeat, 0)) + c.downbeatShift;
    const double halfBeat = interval * 0.5;
    for (qsizetype i = 0; i < beats.size(); ++i) {
        RhythmBeat &b = beats[i];
        const int rel = static_cast<int>(i) - anchor;
        b.beatInBar = static_cast<qint8>(floorMod(rel, bpb));
        b.bar = rel < 0 ? -1 : floorDiv(rel, bpb);

        double metric = 0.4;
        if (b.isDownbeat())
            metric = b.bar % 4 == 0 ? 1.0 : 0.8;
        else if (bpb == 4 && b.beatInBar == 2)
            metric = 0.55;
        const double accent = 0.6 + 0.4 * b.confidence;
        double context = 1.0;
        const auto closeTo = [&](double t) { return std::abs(t - b.seconds) < halfBeat; };
        if (std::any_of(map.drops.cbegin(), map.drops.cend(), closeTo)
            || std::any_of(map.sections.cbegin() + std::min<qsizetype>(1, map.sections.size()), map.sections.cend(),
                           [&](const RhythmSection &s) { return closeTo(s.startSeconds); })) {
            context *= 1.5;
        }
        if (b.extrapolated || b.confidence < 0.3f)
            context *= 0.5;
        b.salience = static_cast<float>(std::clamp(metric * accent * context, 0.0, 1.0));
    }

    map.beats = beats;
    map.rhythmic = beats.size() >= 2;
    map.bpm = interval > 0.0 ? 60.0 / interval : 0.0;
    return map;
}

qsizetype rhythmBeatNear(const RhythmMap &map, double seconds)
{
    const qsizetype at = nearestBeat(map.beats, seconds);
    if (at < 0 || std::abs(map.beats[at].seconds - seconds) > matchTolerance(medianInterval(map.beats)))
        return -1;
    return at;
}

RhythmMap rhythmOnTimeline(const RhythmMap &source, std::span<const Clip *const> clips)
{
    RhythmMap out;
    out.source = source.source;
    out.rhythmic = source.rhythmic;
    out.confidence = source.confidence;
    out.beatsPerBar = source.beatsPerBar;
    if (clips.empty())
        return out;

    TimeUs first = clips[0]->timelineStart;
    TimeUs last = clips[0]->timelineEnd();
    for (const Clip *clip : clips) {
        first = std::min(first, clip->timelineStart);
        last = std::max(last, clip->timelineEnd());
    }
    out.startSeconds = usToSeconds(first);
    out.durationSeconds = usToSeconds(last - first);

    // The timeline second a source second lands on in `clip`, or false when it is trimmed away.
    const auto place = [](const Clip &clip, double sourceSeconds, double *timelineSeconds) {
        const TimeUs us = secondsToUs(sourceSeconds);
        if (us < clip.srcIn || us > clip.srcOut)
            return false;
        const TimeUs at = clip.timelineStart + clip.sourceUsToClipLocalUs(us);
        if (at < clip.timelineStart || at >= clip.timelineEnd())
            return false;
        *timelineSeconds = usToSeconds(at);
        return true;
    };

    const int energySamples = static_cast<int>(std::ceil(out.durationSeconds * RhythmMap::kEnergyRate));
    out.energy = QList<float>(energySamples, 0.0f);

    for (const Clip *clip : clips) {
        double t = 0.0;
        for (const RhythmBeat &b : source.beats) {
            if (place(*clip, b.seconds, &t)) {
                RhythmBeat mapped = b;
                mapped.seconds = t;
                out.beats.append(mapped);
            }
        }
        for (const RhythmOnset &o : source.onsets) {
            if (place(*clip, o.seconds, &t))
                out.onsets.append({t, o.strength});
        }
        for (const RhythmHit &h : source.hits) {
            if (place(*clip, h.seconds, &t))
                out.hits.append({t, h.strength, h.band});
        }
        for (double d : source.drops) {
            if (place(*clip, d, &t))
                out.drops.append(t);
        }
        for (const RhythmSection &s : source.sections) {
            const TimeUs from = std::max(secondsToUs(s.startSeconds), clip->srcIn);
            const TimeUs to = std::min(secondsToUs(s.endSeconds), clip->srcOut);
            if (to <= from)
                continue;
            double start = 0.0;
            if (!place(*clip, usToSeconds(from), &start))
                continue;
            const double end = usToSeconds(clip->timelineStart + clip->sourceUsToClipLocalUs(to));
            RhythmSection mapped = s;
            mapped.startSeconds = start;
            mapped.endSeconds = std::max(end, start);
            out.sections.append(mapped);
        }
        for (int i = 0; i < energySamples; ++i) {
            const TimeUs at = first + static_cast<TimeUs>(std::llround(i * kUsPerSecond / RhythmMap::kEnergyRate));
            if (at < clip->timelineStart || at >= clip->timelineEnd())
                continue;
            const double src = usToSeconds(clip->timelineToSourceUs(at)) * RhythmMap::kEnergyRate;
            const qsizetype idx = static_cast<qsizetype>(std::llround(src));
            if (idx >= 0 && idx < source.energy.size())
                out.energy[i] = source.energy[idx];
        }
    }

    const auto byTime = [](const auto &a, const auto &b) { return a.seconds < b.seconds; };
    std::stable_sort(out.beats.begin(), out.beats.end(), byTime);
    std::stable_sort(out.onsets.begin(), out.onsets.end(), byTime);
    std::stable_sort(out.hits.begin(), out.hits.end(), byTime);
    std::stable_sort(out.sections.begin(), out.sections.end(),
                     [](const RhythmSection &a, const RhythmSection &b) { return a.startSeconds < b.startSeconds; });
    std::sort(out.drops.begin(), out.drops.end());

    // Two clips of one file can overlap, and then the same beat lands twice.
    constexpr double kDuplicateSec = 0.02;
    QList<RhythmBeat> unique;
    for (const RhythmBeat &b : std::as_const(out.beats)) {
        if (unique.isEmpty() || b.seconds - unique.last().seconds >= kDuplicateSec)
            unique.append(b);
    }
    out.beats = unique;

    const double interval = medianInterval(out.beats);
    out.bpm = interval > 0.0 ? 60.0 / interval : 0.0;
    return out;
}

namespace json::wire {
namespace {

int64_t ms(double seconds)
{
    return static_cast<int64_t>(std::llround(seconds * 1000.0));
}

int permille(double value)
{
    return static_cast<int>(std::llround(std::clamp(value, 0.0, 1.0) * 1000.0));
}

std::vector<int64_t> msColumn(const QList<double> &seconds)
{
    std::vector<int64_t> out;
    out.reserve(static_cast<size_t>(seconds.size()));
    for (double s : seconds)
        out.push_back(ms(s));
    return out;
}

QList<double> secondsColumn(const std::vector<int64_t> &values)
{
    QList<double> out;
    out.reserve(static_cast<qsizetype>(values.size()));
    for (int64_t v : values)
        out.append(static_cast<double>(v) / 1000.0);
    return out;
}

} // namespace

SourceRhythmJson rhythmToWire(const SourceRhythm &rhythm)
{
    const RhythmMap &map = rhythm.detected;
    SourceRhythmJson out;
    out.path = rhythm.source.path;
    out.size = rhythm.source.size;
    out.mtime = rhythm.source.mtimeMs;
    out.src = static_cast<int>(map.source);
    out.dur = ms(map.durationSeconds);
    out.rhythmic = map.rhythmic;
    out.bpm = std::round(map.bpm * 100.0) / 100.0;
    out.conf = permille(map.confidence);
    out.bpb = map.beatsPerBar;

    std::vector<int> extrapolated;
    for (qsizetype i = 0; i < map.beats.size(); ++i) {
        const RhythmBeat &b = map.beats[i];
        out.bt.push_back(ms(b.seconds));
        out.bs.push_back(permille(b.salience));
        out.bc.push_back(permille(b.confidence));
        out.bar.push_back(b.bar);
        out.bi.push_back(b.beatInBar);
        if (b.extrapolated)
            extrapolated.push_back(static_cast<int>(i));
    }
    if (!extrapolated.empty())
        out.bx = std::move(extrapolated);
    for (const RhythmOnset &o : map.onsets) {
        out.ot.push_back(ms(o.seconds));
        out.os.push_back(permille(o.strength));
    }
    for (const RhythmHit &h : map.hits) {
        out.ht.push_back(ms(h.seconds));
        out.hs.push_back(permille(h.strength));
        out.hb.push_back(static_cast<int>(h.band));
    }
    for (const RhythmSection &s : map.sections)
        out.sections.push_back({ms(s.startSeconds), ms(s.endSeconds), s.group, static_cast<int>(s.kind), permille(s.energy)});
    out.drops = msColumn(map.drops);
    for (float e : map.energy)
        out.energy.push_back(permille(e));

    const RhythmCorrections &c = rhythm.corrections;
    if (!c.isEmpty()) {
        RhythmCorrectionsJson wire;
        if (!c.added.isEmpty())
            wire.add = msColumn(c.added);
        if (!c.removed.isEmpty())
            wire.remove = msColumn(c.removed);
        if (c.beatsPerBar != 0)
            wire.bpb = c.beatsPerBar;
        if (c.downbeatShift != 0)
            wire.downbeat = c.downbeatShift;
        if (c.offsetSeconds != 0.0)
            wire.offset = std::round(c.offsetSeconds * 1000.0) / 1000.0;
        if (c.tempoScale != 1.0)
            wire.scale = c.tempoScale;
        out.corrections = std::move(wire);
    }
    return out;
}

bool rhythmFromWire(SourceRhythm &rhythm, const SourceRhythmJson &in)
{
    const size_t beats = in.bt.size();
    if (in.bs.size() != beats || in.bc.size() != beats || in.bar.size() != beats || in.bi.size() != beats
        || in.ot.size() != in.os.size() || in.ht.size() != in.hs.size() || in.ht.size() != in.hb.size()) {
        return false;
    }
    rhythm = SourceRhythm{};
    rhythm.source.path = in.path;
    rhythm.source.size = in.size;
    rhythm.source.mtimeMs = in.mtime;

    RhythmMap &map = rhythm.detected;
    map.source = in.src == static_cast<int>(RhythmSource::BeatThis) ? RhythmSource::BeatThis : RhythmSource::Dsp;
    map.durationSeconds = static_cast<double>(in.dur) / 1000.0;
    map.rhythmic = in.rhythmic;
    map.bpm = in.bpm;
    map.confidence = in.conf / 1000.0;
    map.beatsPerBar = std::max(1, in.bpb);
    for (size_t i = 0; i < beats; ++i) {
        RhythmBeat b;
        b.seconds = static_cast<double>(in.bt[i]) / 1000.0;
        b.salience = static_cast<float>(in.bs[i] / 1000.0);
        b.confidence = static_cast<float>(in.bc[i] / 1000.0);
        b.bar = in.bar[i];
        b.beatInBar = static_cast<qint8>(in.bi[i]);
        map.beats.append(b);
    }
    if (in.bx) {
        for (int i : *in.bx) {
            if (i >= 0 && i < map.beats.size())
                map.beats[i].extrapolated = true;
        }
    }
    for (size_t i = 0; i < in.ot.size(); ++i)
        map.onsets.append({static_cast<double>(in.ot[i]) / 1000.0, static_cast<float>(in.os[i] / 1000.0)});
    for (size_t i = 0; i < in.ht.size(); ++i) {
        const int band = std::clamp(in.hb[i], 0, static_cast<int>(RhythmHitBand::Hat));
        map.hits.append({static_cast<double>(in.ht[i]) / 1000.0, static_cast<float>(in.hs[i] / 1000.0),
                         static_cast<RhythmHitBand>(band)});
    }
    for (const RhythmSectionJson &s : in.sections) {
        RhythmSection section;
        section.startSeconds = static_cast<double>(s.s) / 1000.0;
        section.endSeconds = static_cast<double>(s.e) / 1000.0;
        section.group = s.g;
        section.kind = static_cast<RhythmSectionKind>(std::clamp(s.k, 0, static_cast<int>(RhythmSectionKind::Outro)));
        section.energy = static_cast<float>(s.v / 1000.0);
        map.sections.append(section);
    }
    map.drops = secondsColumn(in.drops);
    for (int e : in.energy)
        map.energy.append(static_cast<float>(e / 1000.0));

    if (in.corrections) {
        const RhythmCorrectionsJson &c = *in.corrections;
        RhythmCorrections &out = rhythm.corrections;
        if (c.add)
            out.added = secondsColumn(*c.add);
        if (c.remove)
            out.removed = secondsColumn(*c.remove);
        out.beatsPerBar = c.bpb.value_or(0);
        out.downbeatShift = c.downbeat.value_or(0);
        out.offsetSeconds = c.offset.value_or(0.0);
        out.tempoScale = c.scale.value_or(1.0);
    }
    return true;
}

} // namespace json::wire
} // namespace drift
