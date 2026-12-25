#include "FuzzCommon.h"

#include "core/interchange/KdenliveReader.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzzEnsureApp();
    const QByteArray bytes(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    drift::interchange::InterchangeReport report;
    (void)drift::kdenlive::isKdenliveData(bytes);
    (void)drift::kdenlive::readProjectData(bytes, QString(), &report);
    return 0;
}
