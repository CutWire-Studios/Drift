#include "FuzzCommon.h"

#include "core/interchange/EdlReader.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzzEnsureApp();
    const QByteArray bytes(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    drift::interchange::InterchangeReport report;
    (void)drift::edl::isEdlData(bytes);
    (void)drift::edl::readProjectData(bytes, QString(), &report);
    return 0;
}
