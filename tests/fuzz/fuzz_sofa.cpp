#include "FuzzCommon.h"

#include "engine/audio/spatial/SofaFile.h"

// The reading alone: the HDF5 parser and what is checked of its result. The conversion behind it takes
// seconds and works on checked numbers.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzzEnsureApp();
    (void)drift::readSofa(QByteArray(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size)));
    return 0;
}
