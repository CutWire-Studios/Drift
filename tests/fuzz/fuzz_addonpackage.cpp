#include "FuzzCommon.h"

#include "engine/addons/AddonPackage.h"

// Manifest and header parsing only. checkSignature() runs too, but a fuzzed package never carries a
// valid signature, so it exercises the framing up to the verification and rejects there.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzzEnsureApp();
    const QByteArray bytes(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    (void)drift::addon::parseFolderManifest(bytes);

    const QString path = fuzzWriteInput(data, size);
    for (auto container : {drift::addon::Container::Signed, drift::addon::Container::User}) {
        if (const auto info = drift::addon::readManifest(path, container)) {
            (void)drift::addon::checkCompatible(*info);
            (void)drift::addon::hasNativeCode(*info);
        }
    }
    (void)drift::addon::checkSignature(path);
    return 0;
}
