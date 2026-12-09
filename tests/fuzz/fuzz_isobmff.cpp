#include "FuzzCommon.h"

#include "engine/repair/IsoBmffWalker.h"
#include "engine/repair/RepairFile.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzzEnsureApp();
    using namespace drift::repair;
    RepairFile file(fuzzWriteInput(data, size));
    if (!file.isOpen())
        return 0;
    const IndexWalk walk = walkIsoBmff(file);
    // The avcC / hvcC record comes straight from the file too.
    for (const TrackIndex &t : walk.tracks) {
        int lengthSize = 0;
        (void)annexBFromCodecConfig(Codec::H264, t.codecConfig, &lengthSize);
        (void)annexBFromCodecConfig(Codec::Hevc, t.codecConfig, &lengthSize);
    }
    return 0;
}
