#include "engine/repair/QuickHealth.h"

#include "engine/repair/IsoBmffWalker.h"
#include "engine/repair/RepairFile.h"

#include <QCoreApplication>

#include <algorithm>

namespace drift::repair {

namespace {

constexpr int kMaxBoxes = 64;

bool printable(uint32_t t)
{
    for (int i = 0; i < 4; ++i) {
        const uint8_t c = uint8_t(t >> (24 - 8 * i));
        if (c < 0x20 || c > 0x7e)
            return false;
    }
    return true;
}

QString tr(const char *text)
{
    return QCoreApplication::translate("MediaRepair", text);
}

} // namespace

QuickHealth quickHealthCheck(const QString &path)
{
    QuickHealth result;
    RepairFile file(path);
    if (!file.isOpen() || file.size() < 8)
        return result;
    const int64_t fileSize = file.size();

    int64_t at = 0;
    bool cutOff = false;
    bool broken = false;
    for (int i = 0; i < kMaxBoxes && at + 8 <= fileSize; ++i) {
        uint64_t size = file.be32(at);
        const uint32_t type = file.be32(at + 4);
        int64_t header = 8;
        if (size == 1) {
            size = (uint64_t(file.be32(at + 8)) << 32) | file.be32(at + 12);
            header = 16;
        } else if (size == 0) {
            size = uint64_t(fileSize - at);
        }
        if (!printable(type) || size < uint64_t(header)) {
            broken = result.isoBmff;
            break;
        }
        if (i == 0) {
            // Only claim the file when it starts the way MP4/MOV files start.
            static const uint32_t kFirst[] = {fourcc("ftyp"), fourcc("moov"), fourcc("mdat"),
                                              fourcc("wide"), fourcc("free"), fourcc("skip"),
                                              fourcc("styp")};
            if (std::find(std::begin(kFirst), std::end(kFirst), type) == std::end(kFirst))
                return result;
            result.isoBmff = true;
        }
        if (type == fourcc("moov") || type == fourcc("moof"))
            result.hasIndex = true;
        if (type == fourcc("mdat"))
            result.hasMedia = true;
        if (size > uint64_t(fileSize - at)) {
            cutOff = true;
            break;
        }
        at += int64_t(size);
    }

    if (!result.isoBmff)
        return result;
    if (!result.hasIndex && result.hasMedia) {
        result.state = QuickHealth::State::Damaged;
        result.reason = tr("The file's index (moov) is missing, usually because the recording "
                           "was interrupted. Players and editors can't open it as it is.");
    } else if (cutOff) {
        result.state = QuickHealth::State::Damaged;
        result.reason = tr("The file is cut off before its end.");
    } else if (broken) {
        result.state = QuickHealth::State::Damaged;
        result.reason = tr("The file's structure is damaged after %1 MB.")
                            .arg(QString::number(double(at) / 1e6, 'f', 1));
    } else {
        result.state = QuickHealth::State::Ok;
    }
    return result;
}

} // namespace drift::repair
