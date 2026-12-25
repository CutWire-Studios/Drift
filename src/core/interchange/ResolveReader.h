#pragma once

#include "core/base/Expected.h"
#include "core/interchange/InterchangeReport.h"
#include "core/project/Project.h"

#include <optional>
#include <QByteArray>
#include <QString>

namespace drift::resolve {

// Returns true if filePath is a DaVinci Resolve Project (.drp) or Final Cut Pro X XML (.fcpxml).
bool isResolveProject(const QString &filePath);

// Returns true if data is a DRP zip archive or starts with <fcpxml.
bool isResolveData(const QByteArray &data);

// Reads a DaVinci Resolve Project (.drp) archive or FCPXML (.fcpxml) from disk and imports it as a drift::Project.
[[nodiscard]] Expected<Project> readProject(const QString &filePath, drift::interchange::InterchangeReport *report = nullptr);

// Reads raw XML data (FCPXML or Resolve timeline XML) and converts it to a drift::Project.
[[nodiscard]] Expected<Project> readProjectData(const QByteArray &data, const QString &sourceDir = QString(),
                                      drift::interchange::InterchangeReport *report = nullptr);

// Reads an extracted or archived DaVinci Resolve .drp package.
[[nodiscard]] Expected<Project> readDrpArchive(const QString &drpFilePath, drift::interchange::InterchangeReport *report = nullptr);

// Reads FCPXML (<fcpxml>) data.
[[nodiscard]] Expected<Project> readFcpxmlData(const QByteArray &data, const QString &sourceDir = QString(),
                                      drift::interchange::InterchangeReport *report = nullptr);

} // namespace drift::resolve
