#include "engine/repair/RepairScan.h"

#include "engine/repair/CarvedDecoder.h"
#include "engine/repair/DecodeScan.h"
#include "engine/repair/IsoBmffWalker.h"
#include "engine/repair/NalCarver.h"
#include "engine/repair/ParameterSets.h"
#include "engine/repair/RepairFile.h"

#include <QCoreApplication>
#include <QLocale>

#include <algorithm>

namespace drift::repair {

namespace {

QString tr(const char *text, int n = -1)
{
    return QCoreApplication::translate("MediaRepair", text, nullptr, n);
}

QString sizeText(int64_t bytes)
{
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

Codec codecOfSampleEntry(uint32_t entry)
{
    if (entry == fourcc("avc1") || entry == fourcc("avc3"))
        return Codec::H264;
    if (entry == fourcc("hvc1") || entry == fourcc("hev1"))
        return Codec::Hevc;
    return Codec::Unknown;
}

bool cancelled(const std::atomic<bool> *cancel)
{
    return cancel && cancel->load(std::memory_order_relaxed);
}

bool isVideo(SpanKind k)
{
    return k == SpanKind::VideoKey || k == SpanKind::VideoP || k == SpanKind::VideoB;
}

// Spans for a container Drift has no walker for, from the packet positions the demuxer reported.
std::vector<Span> spansFromPackets(const std::vector<PacketHealth> &packets, int64_t fileSize)
{
    std::vector<Span> spans;
    spans.reserve(packets.size());
    int gop = -1;
    int frame = 0;
    for (const PacketHealth &p : packets) {
        Span s;
        s.offset = p.pos;
        s.size = p.size;
        s.ptsUs = p.ptsUs;
        s.health = p.health;
        if (p.video) {
            if (p.key)
                ++gop;
            s.kind = p.key ? SpanKind::VideoKey : SpanKind::VideoP;
            s.gop = gop;
            s.frame = frame++;
        } else {
            s.kind = p.audio ? SpanKind::Audio : SpanKind::OtherMedia;
        }
        spans.push_back(s);
    }
    return normalizeSpans(std::move(spans), fileSize);
}

} // namespace

int spanAt(const std::vector<Span> &spans, int64_t offset)
{
    auto it = std::upper_bound(spans.begin(), spans.end(), offset,
                               [](int64_t o, const Span &s) { return o < s.offset; });
    if (it == spans.begin())
        return -1;
    --it;
    return offset < it->end() ? int(it - spans.begin()) : -1;
}

std::shared_ptr<const FileReport> scanFile(const QString &path, const ScanOptions &options,
                                           const std::atomic<bool> *cancel, const ScanCallbacks &callbacks)
{
    auto report = std::make_shared<FileReport>();
    FileReport &r = *report;
    r.path = path;
    auto phase = [&](double f, const QString &label) {
        if (callbacks.progress)
            callbacks.progress(std::clamp(f, 0.0, 1.0), label);
    };
    auto publish = [&] {
        if (callbacks.partial)
            callbacks.partial(std::make_shared<const FileReport>(r));
    };

    RepairFile file(path);
    if (!file.isOpen()) {
        r.verdict = Verdict::Unrecoverable;
        r.findings << tr("The file could not be read.");
        return report;
    }
    r.fileSize = file.size();

    // 1. Container structure.
    phase(0, tr("Reading the file structure"));
    const IndexWalk walk = walkIsoBmff(file, cancel);
    if (cancelled(cancel))
        return report;
    r.container = walk.isoBmff ? walk.container : QStringLiteral("other");
    r.fragmented = walk.fragmented;
    r.mdatOffset = walk.mdatOffset;
    r.mdatDeclaredEnd = walk.mdatDeclaredEnd;
    r.missingSamples = walk.missingSamples;
    const TrackIndex *videoTrack = nullptr;
    for (const TrackIndex &t : walk.tracks) {
        if (t.handler == fourcc("vide") && t.samples > 0) {
            videoTrack = &t;
            break;
        }
    }
    r.hasIndex = walk.hasMoov && std::any_of(walk.tracks.begin(), walk.tracks.end(),
                                             [](const TrackIndex &t) { return t.samples > 0; });
    if (videoTrack) {
        r.codec = codecOfSampleEntry(videoTrack->sampleEntry);
        r.width = videoTrack->width;
        r.height = videoTrack->height;
        r.durationUs = videoTrack->durationUs;
    }
    r.indexSpans = walk.spans;
    if (walk.isoBmff) {
        if (walk.mdatDeclaredEnd > r.fileSize) {
            r.truncatedAt = r.fileSize;
            r.findings << tr("The file is cut off: %1 of media data the file expects is missing.")
                              .arg(sizeText(walk.mdatDeclaredEnd - r.fileSize));
        }
        if (walk.brokenAt >= 0) {
            r.truncatedAt = r.truncatedAt < 0 ? walk.brokenAt : std::min(r.truncatedAt, walk.brokenAt);
            r.findings << tr("The file's structure stops making sense at %1.").arg(sizeText(walk.brokenAt));
        }
        if (!walk.hasMoov && walk.mdatOffset >= 0 && !walk.fragmented)
            r.findings << tr("The file's index (moov) is missing, usually because the recording was "
                             "interrupted, so players and editors can't open it.");
        if (walk.moovCutOff)
            r.findings << tr("The file's index (moov) is cut off.");
        if (walk.missingSamples > 0) {
            if (r.truncatedAt < 0)
                r.truncatedAt = r.fileSize;
            r.findings << tr("%n frame(s) or audio block(s) listed in the index lie past the end of the file.",
                             walk.missingSamples);
        }
    }
    publish();

    // 2. Decode everything a demuxer can still open.
    phase(0.02, tr("Checking every frame"));
    const DecodeScanResult scan = decodeScan(path, cancel, [&](double f) {
        phase(0.02 + 0.6 * f, tr("Checking every frame"));
    });
    if (cancelled(cancel))
        return report;
    r.opens = scan.opened;
    if (scan.opened) {
        if (r.codec == Codec::Unknown)
            r.codec = scan.codec;
        r.codecName = scan.codecName;
        if (scan.width > 0) {
            r.width = scan.width;
            r.height = scan.height;
        }
        r.rotation = scan.rotation;
        r.fps = scan.fps;
        if (scan.durationUs > 0)
            r.durationUs = scan.durationUs;
        r.demuxErrors = scan.demuxErrors;
        r.timestampGaps = scan.timestampGaps;

        const bool indexHasMedia = std::any_of(r.indexSpans.begin(), r.indexSpans.end(), [](const Span &s) {
            return isVideo(s.kind) || s.kind == SpanKind::Audio;
        });
        if (indexHasMedia) {
            for (const PacketHealth &p : scan.packets) {
                const int i = spanAt(r.indexSpans, p.pos);
                if (i >= 0 && r.indexSpans[size_t(i)].offset == p.pos)
                    r.indexSpans[size_t(i)].health = p.health;
            }
            // Samples the index promises but the file no longer holds.
            for (Span &s : r.indexSpans) {
                if (s.flags & SpanFlag::PastEof)
                    s.health = SpanHealth::Error;
            }
        } else {
            r.indexSpans = spansFromPackets(scan.packets, r.fileSize);
        }
        for (const Span &s : r.indexSpans) {
            if (!isVideo(s.kind))
                continue;
            ++r.videoFrames;
            if (s.kind == SpanKind::VideoKey)
                ++r.keyframes;
            switch (s.health) {
            case SpanHealth::Ok: ++r.decodedOk; break;
            case SpanHealth::Concealed: ++r.concealed; break;
            case SpanHealth::Error: ++r.errors; break;
            case SpanHealth::Unknown: break;
            }
        }
        if (r.errors > 0)
            r.findings << tr("%n frame(s) could not be decoded.", r.errors);
        if (r.concealed > 0)
            r.findings << tr("%n frame(s) decoded with errors hidden by concealment; expect blocky or smeared "
                             "areas.", r.concealed);
        if (r.demuxErrors > 0)
            r.findings << tr("The container could not be read in %n place(s).", r.demuxErrors);
        if (r.timestampGaps > 0)
            r.findings << tr("%n jump(s) in the video timestamps, where frames are missing.", r.timestampGaps);
    }
    publish();

    // 3. Carve the raw video when the index can't describe it.
    const bool carve = walk.isoBmff && walk.mdatOffset >= 0 && (!scan.opened || r.videoFrames == 0);
    if (carve) {
        ReferenceClip ref;
        if (!options.referencePath.isEmpty()) {
            ref = readReferenceClip(options.referencePath);
            if (!ref.error.isEmpty())
                r.findings << ref.error;
        }
        int indexLengthSize = 0;
        QByteArray indexParams;
        if (videoTrack && !videoTrack->codecConfig.isEmpty() && r.codec != Codec::Unknown)
            indexParams = annexBFromCodecConfig(r.codec, videoTrack->codecConfig, &indexLengthSize);

        CarveOptions co;
        co.codec = r.codec != Codec::Unknown ? r.codec : ref.codec;
        co.lengthSize = indexLengthSize;
        // A camera writes the same length size in every clip. Knowing it (and the codec) spares
        // the carver its guess, which interleaved audio can fool.
        if (co.lengthSize == 0 && ref.codec == co.codec)
            co.lengthSize = ref.lengthSize;
        const int w = r.width > 0 ? r.width : ref.width;
        const int h = r.height > 0 ? r.height : ref.height;
        if (w > 0 && h > 0)
            co.maxMacroblocks = ((w + 15) / 16) * ((h + 15) / 16);
        const int64_t begin = walk.mdatOffset + walk.mdatHeaderSize;
        const int64_t end = std::min(walk.mdatDeclaredEnd, r.fileSize);
        co.rangeComplete = walk.mdatDeclaredEnd <= r.fileSize;

        phase(0.62, tr("Recovering frames from the raw data"));
        CarveResult carved = carveRange(file, begin, end, co, cancel, [&](double f) {
            phase(0.62 + 0.13 * f, tr("Recovering frames from the raw data"));
        });
        if (cancelled(cancel))
            return report;

        if (carved.codec == Codec::Unknown || carved.units.empty()) {
            r.findings << tr("No H.264 or H.265 video could be found in the file's media data.");
        } else {
            r.carved = true;
            r.codec = carved.codec;
            r.codecName = carved.codec == Codec::Hevc ? QStringLiteral("hevc") : QStringLiteral("h264");
            r.nalLengthSize = carved.lengthSize;

            // Parameter sets, most trustworthy first.
            QSize decodedSize;
            double decodedFps = 0;
            auto tryParams = [&](const QByteArray &params, const QString &source) {
                if (params.isEmpty() || !r.paramSource.isEmpty())
                    return;
                if (parameterSetsDecode(file, carved, params, &decodedSize, &decodedFps)) {
                    r.annexBParams = params;
                    r.paramSource = source;
                }
            };
            tryParams(indexParams, QStringLiteral("index"));
            tryParams(carved.inbandParams, QStringLiteral("inband"));
            if (ref.codec == carved.codec)
                tryParams(ref.annexBParams, QStringLiteral("reference"));
            if (r.paramSource.isEmpty() && carved.codec == Codec::H264 && options.allowGuess) {
                phase(0.75, tr("Working out the camera's codec settings"));
                const GuessResult guess = guessH264ParameterSets(file, carved, options.guessSize, cancel, [&](double f) {
                    phase(0.75 + 0.1 * f, tr("Working out the camera's codec settings"));
                });
                if (cancelled(cancel))
                    return report;
                tryParams(guess.annexBParams, QStringLiteral("guess"));
            }
            if (!decodedSize.isEmpty()) {
                r.width = decodedSize.width();
                r.height = decodedSize.height();
                // The first pass had to allow any frame size, which lets more bytes of audio pass
                // for video while resyncing. Now that the size is known, carve again tighter.
                if (co.maxMacroblocks == 0) {
                    co.codec = carved.codec;
                    co.lengthSize = carved.lengthSize;
                    co.maxMacroblocks = ((r.width + 15) / 16) * ((r.height + 15) / 16);
                    phase(0.84, tr("Recovering frames from the raw data"));
                    CarveResult tighter = carveRange(file, begin, end, co, cancel);
                    if (cancelled(cancel))
                        return report;
                    if (tighter.units.size() >= carved.units.size()) {
                        tighter.inbandParams = carved.inbandParams;
                        carved = std::move(tighter);
                    }
                }
            }
            if (carved.truncatedAt >= 0)
                r.truncatedAt = r.truncatedAt < 0 ? carved.truncatedAt : std::min(r.truncatedAt, carved.truncatedAt);
            r.fps = ref.fps > 0 ? ref.fps : decodedFps;
            if (ref.codec == carved.codec)
                r.rotation = ref.rotation;

            // Decode every recovered picture once to know which came out clean.
            std::vector<SpanHealth> health(carved.units.size(), SpanHealth::Unknown);
            if (!r.paramSource.isEmpty()) {
                phase(0.85, tr("Checking the recovered frames"));
                CarvedDecoder decoder(file, carved.codec, carved.lengthSize, r.annexBParams);
                if (decoder.open()) {
                    const int total = int(carved.units.size());
                    decoder.decodeRange(carved.nals, carved.units, 0, total - 1,
                                        [&](int unit, const AVFrame *, bool damaged) {
                                            if (unit >= 0 && unit < total) {
                                                health[size_t(unit)] = damaged ? SpanHealth::Concealed : SpanHealth::Ok;
                                                if ((unit & 63) == 0)
                                                    phase(0.85 + 0.15 * unit / total, tr("Checking the recovered frames"));
                                            }
                                            return true;
                                        },
                                        cancel);
                    if (cancelled(cancel))
                        return report;
                }
            } else {
                r.needsReference = true;
                r.findings << tr("Drift could not work out how this camera encoded its video. Pick a healthy "
                                 "clip recorded with the same camera and settings as a reference.");
            }

            std::vector<Span> spans;
            for (const Span &s : walk.spans) {
                if (s.kind == SpanKind::Box)
                    spans.push_back(s);
            }
            for (size_t i = 0; i < carved.units.size(); ++i) {
                const AccessUnit &a = carved.units[i];
                Span s;
                s.offset = a.offset;
                s.size = a.end - a.offset;
                s.kind = a.key ? SpanKind::CarvedKey : SpanKind::CarvedFrame;
                s.gop = a.gop;
                s.frame = int(i);
                if (!a.complete)
                    s.flags |= SpanFlag::Partial;
                if (r.fps > 0)
                    s.ptsUs = int64_t(double(i) * 1e6 / r.fps);
                s.health = health[i];
                if (!r.paramSource.isEmpty() && s.health == SpanHealth::Unknown)
                    s.health = SpanHealth::Error; // the decoder gave nothing back for it
                spans.push_back(s);
                if (a.key)
                    ++r.carvedKeys;
                if (a.complete)
                    ++r.carvedComplete;
                else
                    ++r.carvedPartial;
                if (s.health == SpanHealth::Ok)
                    ++r.decodedOk;
                else if (s.health == SpanHealth::Concealed)
                    ++r.concealed;
                else if (s.health == SpanHealth::Error)
                    ++r.errors;
            }
            for (const auto &[from, to] : carved.gaps) {
                Span s;
                s.offset = from;
                s.size = to - from;
                s.kind = SpanKind::Gap;
                spans.push_back(s);
            }
            if (carved.truncatedAt >= 0) {
                // Everything from the last picture that ends cleanly to the end of the media data.
                int64_t from = carved.truncatedAt;
                if (!carved.units.empty() && !carved.units.back().complete)
                    from = carved.units.back().end;
                if (end > from) {
                    Span s;
                    s.offset = from;
                    s.size = end - from;
                    s.kind = SpanKind::Truncated;
                    spans.push_back(s);
                }
            }
            r.recoveredSpans = normalizeSpans(std::move(spans), r.fileSize);
            r.videoFrames = int(carved.units.size());
            r.keyframes = r.carvedKeys;
            if (r.fps > 0)
                r.durationUs = int64_t(double(r.videoFrames) * 1e6 / r.fps);
            r.nals = std::move(carved.nals);
            r.units = std::move(carved.units);

            r.findings << tr("Recovered %n frame(s) from the raw video data", r.videoFrames)
                              + QStringLiteral(" (") + tr("%n keyframe(s)", r.carvedKeys) + QStringLiteral(").");
            if (r.carvedPartial > 0)
                r.findings << tr("%n frame(s) are incomplete and will show damage.", r.carvedPartial);
            if (r.paramSource == QLatin1String("reference"))
                r.findings << tr("The codec settings were taken from the reference clip.");
            else if (r.paramSource == QLatin1String("guess"))
                r.findings << tr("The codec settings were guessed; if pictures look wrong, pick a reference clip "
                                 "from the same camera.");
        }
    } else if (!scan.opened) {
        r.findings << (walk.isoBmff ? tr("The file could not be opened and holds no media data to recover.")
                                    : tr("Drift can't open this file. Frames can only be recovered from MP4 and "
                                         "MOV files."));
    }

    // 4. Verdict.
    const bool clean = r.opens && r.videoFrames > 0 && r.errors == 0 && r.concealed == 0 && r.demuxErrors == 0
                       && r.missingSamples == 0 && r.truncatedAt < 0 && r.timestampGaps == 0 && !r.carved;
    const bool audioOnlyClean = r.opens && r.videoFrames == 0 && !r.carved && r.demuxErrors == 0 && r.truncatedAt < 0;
    if (clean || audioOnlyClean) {
        r.verdict = Verdict::Healthy;
        r.findings.prepend(tr("No problems found."));
    } else if ((r.opens && r.videoFrames > 0) || r.decodedOk + r.concealed > 0
               || (r.carved && r.needsReference && r.carvedKeys > 0)) {
        // A carve that only lacks the codec settings is still recoverable with a reference clip.
        r.verdict = Verdict::Damaged;
    } else if (r.opens && !r.carved) {
        r.verdict = Verdict::Damaged;
    } else {
        r.verdict = Verdict::Unrecoverable;
    }
    phase(1.0, tr("Done"));
    return report;
}

} // namespace drift::repair
