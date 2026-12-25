#include "FuzzCommon.h"

#include "engine/repair/NalCarver.h"
#include "engine/repair/RepairFile.h"

// The first byte picks the carve options, so both the probing path (nothing known) and the path
// with a known codec and length size (from the index or a reference clip) are explored. The rest
// is the media data.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1)
        return 0;
    fuzzEnsureApp();
    using namespace drift::repair;
    const uint8_t pick = data[0];
    CarveOptions options;
    options.codec = (pick & 3) == 1 ? Codec::H264 : (pick & 3) == 2 ? Codec::Hevc : Codec::Unknown;
    options.lengthSize = ((pick >> 2) & 7) % 5; // 0 probes; avcC / hvcC only declare 1 to 4
    options.maxMacroblocks = (pick & 0x20) ? 40 * 23 : 0;
    options.rangeComplete = (pick & 0x40) != 0;
    RepairFile file(fuzzWriteInput(data + 1, size - 1));
    if (!file.isOpen())
        return 0;
    (void)carveRange(file, 0, file.size(), options);
    return 0;
}
