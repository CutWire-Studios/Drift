#pragma once

#include "core/base/Expected.h"
#include "core/base/Time.h"

#include <QString>

#include <functional>

namespace drift {

// Decodes [inUs, outUs) of `input` at StemSeparator::sampleRate(), separates it into a vocal
// and an accompaniment stem in one pass, and writes whichever outputs were asked for as
// 16-bit FLAC at that rate. The speed and reverse of a clip are not applied: the render stays
// in the source's own time base.
//
// Any of the three output paths may be empty to skip that file. `originalFlac` receives the
// untouched decoded window, for an A/B preview.
//
// onProgress is called with 0..1 and returns false to cancel; the phases are decode
// 0.05-0.25, separation 0.25-0.95, write 0.95-1. Blocking: run it off the GUI thread.
// Failure and cancel leave no finished output file behind.
[[nodiscard]] Expected<> separateStemRange(const QString &input, TimeUs inUs, TimeUs outUs,
                                           const QString &vocalsFlac,
                                           const QString &accompanimentFlac,
                                           const std::function<bool(double)> &onProgress,
                                           const QString &originalFlac = QString());

} // namespace drift
