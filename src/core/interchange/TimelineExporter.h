#pragma once

#include "core/base/Expected.h"
#include "core/base/Time.h"

#include <QByteArray>
#include <QColor>
#include <QList>
#include <QString>

namespace drift {

class Project;

namespace interchange {

struct ChapterSpan
{
    int index = 0; // 1-based
    TimeUs startUs = 0;
    TimeUs endUs = 0;
    QString title;
    QColor color;
};

QList<ChapterSpan> chapterSpans(const Project &project, TimeUs rangeStartUs = 0, TimeUs rangeEndUs = -1);
QString formatYouTubeTimestamp(TimeUs us);
QString sanitizeChapterFilename(int index, int totalCount, const QString &title);

QByteArray exportToFcpxml(const Project &project);
QByteArray exportToEdl(const Project &project);
QByteArray exportToOtio(const Project &project);
QByteArray exportToVegasMarkersTsv(const Project &project);
QByteArray exportToChaptersTxt(const Project &project);
QByteArray exportToChaptersCsv(const Project &project);
QByteArray exportToChaptersJson(const Project &project);

// Exports the project to `.fcpxml`, `.edl`, `.otio`, `.txt` (VEGAS Marker/Region TSV or
// `chapters_txt`), `.csv` (`chapters_csv`), or `.json` (`chapters_json`).
// When `format` is empty, the format is inferred from `filePath`'s suffix.
[[nodiscard]] Expected<> exportProjectInterchange(const Project &project, const QString &filePath,
                                                  const QString &format = QString());

} // namespace interchange
} // namespace drift
