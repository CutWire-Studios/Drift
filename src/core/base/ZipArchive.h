#pragma once

#include "core/base/Expected.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QFile>
#include <QList>
#include <QSet>
#include <QString>

#include <functional>
#include <limits>

// ZIP reading and writing: stored and deflated entries, ZIP64, CRC-checked. Drift reads third-party
// archives with it (.mogrt, .lottie, add-ons) and keeps its own project files in it.

namespace drift::zip {

struct Entry
{
    QString path;
    quint16 method = 0; // 0 stored, 8 deflated
    quint32 crc = 0;    // of the uncompressed bytes
    quint64 compressedSize = 0;
    quint64 uncompressedSize = 0;
    quint64 localOffset = 0;
    bool isDir = false;
};

inline constexpr qint64 kNoLimit = std::numeric_limits<qint64>::max();

// Return false to stop.
using ProgressFn = std::function<bool(qint64 done, qint64 total)>;

// True when the bytes start with a local file header — the cheap "is this a zip" probe.
bool looksLikeZip(const QByteArray &head);

// A path that stays inside the directory it is unpacked to.
bool isSafePath(const QString &path);

// The central directory, minus entries whose path escapes the archive root and second entries of one
// path. `complete` is false when the directory ends early or holds fewer entries than it says.
[[nodiscard]] Expected<QList<Entry>> readEntries(QIODevice &file, bool *complete = nullptr);

// For a file whose central directory is missing or damaged: finds the entries by their local headers.
// Only headers Writer made are taken, so a ZIP embedded in the file does not add its own. An entry cut
// off by the end of the file is left out; damage inside one is found by the CRC on extraction.
QList<Entry> scanEntries(QIODevice &file);

// False when the data is missing, damaged, does not have the size and CRC the entry states, or is
// larger than `maxSize`. Never allocates or inflates past the stated size.
bool extractEntry(QIODevice &file, const Entry &entry, QByteArray &outData, qint64 maxSize = kNoLimit);
// The same in chunks. On failure `out` may hold part of the data.
[[nodiscard]] Expected<> extractEntryTo(QIODevice &file, const Entry &entry, QIODevice &out,
                                        const ProgressFn &progress = {}, qint64 maxSize = kNoLimit);

// Writes an archive to a seekable device from its current position 0. Sizes and CRCs are in the local
// headers (no data descriptors), so scanEntries can recover the entries; times are fixed, so equal
// input gives equal bytes. Paths that are unsafe or already added are refused.
class Writer
{
public:
    explicit Writer(QIODevice *device) : m_device(device) {}

    // Falls back to storing when deflate does not make the data smaller.
    [[nodiscard]] Expected<> addFile(const QString &path, const QByteArray &bytes, bool deflate = true);
    // Stores exactly `size` bytes read from `source`.
    [[nodiscard]] Expected<> addStream(const QString &path, QIODevice &source, qint64 size,
                                       const ProgressFn &progress = {});
    [[nodiscard]] Expected<> finish();

    const QList<Entry> &entries() const { return m_entries; }

private:
    Expected<Entry> begin(const QString &path);

    QIODevice *m_device;
    QList<Entry> m_entries;
    QSet<QString> m_paths;
};

// Header bytes, public for the ZIP64 tests: a real archive that needs them is over 4 GiB.
namespace detail {
QByteArray encodeLocalHeader(const Entry &entry);
QByteArray encodeCentralHeader(const Entry &entry);
QByteArray encodeEnd(quint64 count, quint64 directorySize, quint64 directoryOffset);
// Read one header at the start of `data`; `length` gets its full length. False when it is malformed.
bool decodeLocalHeader(QByteArrayView data, Entry *entry, qsizetype *length);
bool decodeCentralHeader(QByteArrayView data, Entry *entry, qsizetype *length);
} // namespace detail

} // namespace drift::zip
