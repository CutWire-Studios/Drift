#pragma once

#include "core/base/Expected.h"
#include "core/interchange/InterchangeReport.h"
#include "core/project/Project.h"

#include <optional>
#include <QByteArray>
#include <QString>

namespace drift::otio {

// Returns true if filePath ends in .otio or is an OpenTimelineIO file.
bool isOtioTimeline(const QString &filePath);

// Returns true if the buffer contains valid JSON with an OpenTimelineIO schema ("OTIO_SCHEMA").
bool isOtioData(const QByteArray &data);

// Reads an OpenTimelineIO (.otio) file from disk and imports it as a drift::Project.
// report, when given, receives everything that had no Drift equivalent.
[[nodiscard]] Expected<Project> readProject(const QString &filePath, drift::interchange::InterchangeReport *report = nullptr);

// Reads raw OTIO JSON data and converts it to a drift::Project.
// sourceDir is used to resolve relative media references.
[[nodiscard]] Expected<Project> readProjectData(const QByteArray &data, const QString &sourceDir = QString(),
                                      drift::interchange::InterchangeReport *report = nullptr);

} // namespace drift::otio
