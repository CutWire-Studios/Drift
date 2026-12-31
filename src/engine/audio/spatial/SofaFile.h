#pragma once

#include "core/base/Expected.h"
#include "engine/audio/spatial/HrtfConvert.h"

#include <QByteArray>

namespace drift {

// Reads head-related impulse responses out of a SOFA file (AES69, SimpleFreeFieldHRIR). The bytes come
// from anywhere, so nothing about them is taken for granted. Errors are translated and end up in
// front of the user. Takes a second or two for the largest sets.
[[nodiscard]] Expected<HrirMeasurement> readSofa(const QByteArray &bytes);

} // namespace drift
