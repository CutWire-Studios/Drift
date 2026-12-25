#include "FuzzCommon.h"

#include "core/base/ZipArchive.h"
#include "core/interchange/ZipEntries.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzzEnsureApp();
    const QString path = fuzzWriteInput(data, size);
    {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) {
            const QList<drift::zip::Entry> entries = drift::zip::readEntries(file).value_or(QList<drift::zip::Entry>());
            for (const drift::zip::Entry &entry : entries) {
                // Declared sizes are attacker-controlled; skip ones that would only test the allocator.
                if (entry.uncompressedSize > (16u << 20))
                    continue;
                QByteArray out;
                (void)drift::zip::extractEntry(file, entry, out);
            }
        }
    }
    (void)drift::interchange::zipEntryNames(path);
    (void)drift::interchange::readZipEntries(path, [](const QString &) { return true; });
    return 0;
}
