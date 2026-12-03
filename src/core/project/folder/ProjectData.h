#pragma once

#include "core/base/Expected.h"

#include <QByteArray>
#include <QJsonArray>
#include <QString>

namespace drift::projdir {

// The rows of a data file: CSV (first line = column names; quoted fields and "" escapes; cells that look
// like numbers become numbers) or a JSON array of objects. `name` picks the format by its suffix.
// Returns an array of objects; fails with why when it is not a valid file.
[[nodiscard]] Expected<QJsonArray> parseDataRows(const QString &name, const QByteArray &bytes);

} // namespace drift::projdir
