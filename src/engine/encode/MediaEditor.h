#pragma once

#include "core/base/Expected.h"
#include "core/base/Time.h"

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QtNumeric>
#include <QString>
#include <QStringList>

#include <functional>

namespace drift {

// An option set on a filter after its chain is parsed and before the graph is configured, for a
// value the filtergraph syntax cannot carry: libavfilter's parser chokes on a path with spaces
// (the app data dir is "CutWire Drift") however it is escaped. vid.stab only opens its file once
// the graph is configured, so the path it sees is this one.
struct FilterOption
{
    QByteArray filter; // filter name, e.g. "vidstabdetect"
    QByteArray option;
    QString value;
};

// Container, codec and quality choices. Every default reproduces the output the editor made
// before these existed.
struct MediaOutputOptions
{
    // "" = flac for audio, mp4 for video. Video: mp4 | mov | mkv. Audio: m4a (AAC) | wav | flac.
    // A video source given an audio container is written as audio only.
    QString container;
    // Video only. "" or "h264", "hevc", "prores" (needs mov or mkv; "" container then means mov).
    // See availableVideoCodecs() for what this build can encode.
    QString videoCodec;
    int crf = -1;               // -1 = 18; ignored by prores
    int maxHeight = 0;          // 0 = keep; otherwise downscale to at most this, aspect kept, even sizes
    int audioBitrateKbps = 0;   // 0 = 192; AAC outputs only
    int wavBitDepth = 16;       // wav: 16 or 24
};

// Crop is in display space after rotation, each axis 0..1. A full-frame crop (0,0,1,1) leaves
// the picture uncropped. `outSeconds` < 0 means "through the end of the source".
struct MediaEditSpec
{
    QString inputPath;
    QString outputPath;
    QString kind; // "video" | "audio" | "image"
    double inSeconds = 0;
    double outSeconds = -1;
    double cropX = 0;
    double cropY = 0;
    double cropW = 1;
    double cropH = 1;
    // -1 = derive rotation from the source file's own display-matrix tag, as before. Set this to
    // a bin-preview rotation override (0/90/180/270) so the crop rectangle — drawn in the QML
    // preview against that corrected orientation — lands on the same pixels here.
    int rotationOverride = -1;
    // Video: land frames on the nearest standard rate (23.976 ... 60) to the source's average
    // instead of the average itself. Either way every output frame sits on a constant-rate grid,
    // duplicating or dropping source frames as their timestamps call for, so a variable-rate
    // source keeps its sync with the audio.
    bool conformFrameRate = false;
    // Video: an extra libavfilter chain run on the upright frames, before the crop.
    QString videoFilter;
    QList<FilterOption> videoFilterOptions;
    // Video: replaces each output frame after the filters, and may change its size — every frame
    // must come back the same size as the first. Forces 8-bit output. Returning an error stops the
    // edit with that message, or "Cancelled" when the error is empty.
    std::function<Expected<>(QImage &frame)> frameHook;
    // Video and audio: playback speed of the kept range, > 0. Video stays on its constant-rate
    // grid (frames repeat or drop); audio keeps its pitch through atempo, or follows the speed
    // through asetrate when keepPitch is off. The result lasts (out - in) / speed.
    double speed = 1;
    bool keepPitch = true;
    // Audio gain in dB, applied after the speed change.
    double gainDb = 0;
    // When set, the kept audio's integrated loudness is measured first and a fixed gain (clamped
    // to +-24 dB) takes it to this target, on top of gainDb.
    double normalizeLufs = qQNaN();
    // Extra libavfilter audio chain (stereo float), applied after speed and gain.
    QString audioFilter;
    // When non-empty the audio comes from this file instead of inputPath. It must already be
    // trimmed to the kept range: it is read from 0 for the length of that range.
    QString audioSourcePath;
    MediaOutputOptions output;
};

// Rewrites `inputPath` into `outputPath` with the requested trim and crop. Images become PNG,
// audio becomes FLAC, video becomes constant-frame-rate H.264 MP4 (AAC audio kept when the source
// has it), 10-bit when the source is, with the source's colour tags. Video is CRF 18 with
// B-frames and a keyframe about every second.
//
// onProgress is called with 0..1 and returns false to cancel. Cancel and failure leave no
// finished file behind — a `.part` is removed.
[[nodiscard]] Expected<> editMedia(const MediaEditSpec &spec,
                                   const std::function<bool(double)> &onProgress);

// Decodes the video frames of `inputPath` in [inUs, outUs), upright, through the libavfilter chain
// `filter` and discards what comes out. outUs < 0 means "through the end". Frames reach the filter
// exactly as editVideo hands them to `videoFilter` for the same trim, so a two-pass filter
// (vidstabdetect, then vidstabtransform) sees the same frames in both passes.
[[nodiscard]] Expected<> analyzeVideo(const QString &inputPath, TimeUs inUs, TimeUs outUs,
                                       const QString &filter, const QList<FilterOption> &filterOptions,
                                       const std::function<bool(double)> &onProgress);

// Which of "h264", "hevc", "prores" the linked FFmpeg can encode.
QStringList availableVideoCodecs();

// Stream-copies [inUs, outUs) of `input` into `output` (container from its extension) with every
// video, audio and subtitle stream, timestamps rebased to 0. Without re-encoding the cut can only
// start on a keyframe, so it starts at the one at or before inUs; `actualInUs` receives where.
// outUs < 0 means "through the end".
[[nodiscard]] Expected<> remuxRange(const QString &input, const QString &output, TimeUs inUs, TimeUs outUs,
                                    TimeUs *actualInUs, const std::function<bool(double)> &onProgress);

// The start of the keyframe at or before `t` in the first video stream (the first audio stream when
// there is no video) -- where remuxRange would begin. `t` itself when the file cannot be read.
TimeUs keyframeAtOrBefore(const QString &path, TimeUs t);

// Whether this build's libavfilter has the named filter (vid.stab's are an optional library).
bool hasVideoFilter(const char *name);

// <AppDataLocation>/stabilization, created on demand: vid.stab's motion analysis, cached per
// source range, and the stabilized renders of projects from before those were bin assets.
QString stabilizationCacheDir();

// Project-owned media, same directory freeze frames use, so a save bundles the result
// and a cache sweep cannot delete it. Extension follows kind (png / flac / mp4).
QString newEditedMediaPath(const QString &projectId, const QString &kind);

} // namespace drift
