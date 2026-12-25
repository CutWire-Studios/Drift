#include "FuzzCommon.h"

#include "engine/color/CubeLut.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzzEnsureApp();
    const QByteArray bytes(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    const auto parsed = drift::parseCube(bytes);
    if (parsed && parsed->isValid() && parsed->size <= 17) {
        const drift::CubeLut &lut = *parsed;
        (void)drift::bakeTiledRgba8(lut);
        (void)drift::applyLut(lut, qRgb(12, 200, 90), 0.7f);
        (void)drift::resampledLut(lut, 9);
    }
    return 0;
}
