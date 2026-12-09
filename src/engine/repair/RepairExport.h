#pragma once

#include "core/base/Expected.h"
#include "engine/repair/RepairTypes.h"

#include <QImage>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

namespace drift::repair {

struct FrameExportRequest
{
    int firstFrame = 0;  // video frame numbers (Span::frame), inclusive
    int lastFrame = -1;  // -1: through the last frame
    bool keysOnly = false;
    QString format = QStringLiteral("png"); // "png" or "jpg"
    QString directory;
    QString baseName;    // file names are <baseName>_<frame>.<format>
};

// Writes the chosen frames as still images. Works for files that open (decoded through their
// index) and for carved ones (decoded from the recovered units). Returns the written paths.
[[nodiscard]] Expected<QStringList> exportFrames(const FileReport &report, const FrameExportRequest &request,
                                                 const std::atomic<bool> *cancel = nullptr,
                                                 const std::function<void(double)> &progress = {});

// Decodes one frame for preview, scaled to fit maxEdge (0 keeps full size), rotation applied.
[[nodiscard]] Expected<QImage> decodeFrame(const FileReport &report, int frame, int maxEdge,
                                           const std::atomic<bool> *cancel = nullptr);

// Wraps the recovered video units into a new MP4 at `fps` (the report's own rate when <= 0,
// 30 if that is unknown too). Video only: interleaved audio has no recoverable boundaries.
[[nodiscard]] Expected<> rebuildClip(const FileReport &report, const QString &output, double fps,
                                     const std::atomic<bool> *cancel = nullptr,
                                     const std::function<void(double)> &progress = {});

// The longest run of clean video in a file that opens, from its first keyframe up to the first
// damaged or missing frame, in microseconds. Empty when nothing clean is left.
struct CleanRange
{
    int64_t inUs = 0;
    int64_t outUs = 0;
    bool isEmpty() const { return outUs <= inUs; }
};
CleanRange longestCleanRange(const FileReport &report);

// Stream-copies the clean range into `output` (no re-encode).
[[nodiscard]] Expected<> trimToCleanRange(const FileReport &report, const QString &output, CleanRange range,
                                          const std::function<bool(double)> &progress = {});

} // namespace drift::repair
