#pragma once

#include "core/base/Expected.h"

#include <QByteArray>
#include <QString>

namespace drift {

class Project;

namespace interchange {

QByteArray exportToFcpxml(const Project &project);
QByteArray exportToEdl(const Project &project);
QByteArray exportToOtio(const Project &project);
QByteArray exportToVegasMarkersTsv(const Project &project);

// Exports the project to `.fcpxml`, `.edl`, `.otio`, or `.txt` (VEGAS Marker/Region TSV).
// When `format` is empty, the format is inferred from `filePath`'s suffix.
[[nodiscard]] Expected<> exportProjectInterchange(const Project &project, const QString &filePath,
                                                  const QString &format = QString());

} // namespace interchange
} // namespace drift
