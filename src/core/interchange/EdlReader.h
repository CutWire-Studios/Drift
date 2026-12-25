#pragma once

#include "core/base/Expected.h"
#include "core/interchange/InterchangeReport.h"
#include "core/project/Project.h"

#include <optional>
#include <QByteArray>
#include <QString>

namespace drift::edl {

// Returns true if filePath ends in .edl or is a CMX 3600 EDL file.
bool isEdlTimeline(const QString &filePath);

// Returns true if the buffer looks like a CMX 3600 EDL (contains TITLE:, FCM:, or EDL event rows).
bool isEdlData(const QByteArray &data);

// Reads an EDL (.edl) file from disk and imports it as a drift::Project.
[[nodiscard]] Expected<Project> readProject(const QString &filePath, drift::interchange::InterchangeReport *report = nullptr);

// Reads raw EDL text data and converts it to a drift::Project.
// sourceDir is used to resolve relative media references.
[[nodiscard]] Expected<Project> readProjectData(const QByteArray &data, const QString &sourceDir = QString(),
                                      drift::interchange::InterchangeReport *report = nullptr);

} // namespace drift::edl
