#pragma once

#include "core/base/Expected.h"
#include "core/interchange/subtitles/SubtitleParse.h"
#include "core/project/SubtitleCue.h"

#include <QList>
#include <QString>

namespace drift {

// Parse SubRip (.srt) text into clip-local cues. Accepts HH:MM:SS,mmm or HH:MM:SS.mmm
// timestamps, UTF-8 (with or without BOM), and multi-line cue bodies. Invalid or empty
// input returns false and leaves *outCues untouched when provided.
[[nodiscard]] Expected<> parseSrt(const QString &content, QList<SubtitleCue> *outCues);
[[nodiscard]] Expected<> parseSrtFile(const QString &path, QList<SubtitleCue> *outCues);

// Lenient: keeps every valid blank-line separated block and records one error per invalid one.
SubtitleParseResult parseSrtDetailed(const QString &content);

// Serialize cues to SubRip text (UTF-8, comma milliseconds, blank line between cues).
QString writeSrt(const QList<SubtitleCue> &cues);
[[nodiscard]] Expected<> writeSrtFile(const QString &path, const QList<SubtitleCue> &cues);

} // namespace drift
