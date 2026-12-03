#pragma once

#include "core/base/Expected.h"
#include "core/interchange/InterchangeReport.h"
#include "core/project/Project.h"

#include <optional>
#include <QByteArray>
#include <QString>

namespace drift::prproj {

// Returns true if the file looks like a Premiere Pro project (.prproj) or Final Cut Pro XML (.xml).
bool isPremiereProject(const QString &filePath);

// Returns true if the buffer starts with GZIP magic bytes or Premiere / FCP XML root elements.
bool isPremiereData(const QByteArray &data);

// Reads a Premiere Pro project (.prproj or .xml) from disk and imports it as a drift::Project.
[[nodiscard]] Expected<Project> readProject(const QString &filePath, drift::interchange::InterchangeReport *report = nullptr);

// Reads raw project data (either gzipped or uncompressed XML) and converts it to a drift::Project.
// sourceDir is used to attempt relative media resolution if original absolute paths do not exist.
[[nodiscard]] Expected<Project> readProjectData(const QByteArray &data, const QString &sourceDir = QString(),
                                      drift::interchange::InterchangeReport *report = nullptr);

} // namespace drift::prproj
