#include "FuzzCommon.h"

#include "core/interchange/VegasReader.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzzEnsureApp();
    const QByteArray bytes(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    drift::interchange::InterchangeReport report;
    (void)drift::vegas::isVegasData(bytes);
    (void)drift::vegas::readProjectData(bytes, QString(), &report);
    return 0;
}
