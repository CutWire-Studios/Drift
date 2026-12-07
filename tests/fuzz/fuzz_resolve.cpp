#include "FuzzCommon.h"

#include "core/interchange/ResolveReader.h"

// First byte picks the entry point: FCPXML text, Resolve project data, or a .drp archive (path only).
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzzEnsureApp();
    if (size == 0)
        return 0;
    const uint8_t mode = data[0] % 3;
    ++data;
    --size;
    drift::interchange::InterchangeReport report;
    if (mode == 2) {
        (void)drift::resolve::readDrpArchive(fuzzWriteInput(data, size), &report);
        return 0;
    }
    const QByteArray bytes(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    if (mode == 0)
        (void)drift::resolve::readFcpxmlData(bytes, QString(), &report);
    else
        (void)drift::resolve::readProjectData(bytes, QString(), &report);
    return 0;
}
