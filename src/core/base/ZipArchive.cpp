#include "core/base/ZipArchive.h"

#include <QBuffer>
#include <QObject>

#include <zlib.h>

#include <cstring>

namespace drift::zip {
namespace {

constexpr quint32 kLocalMagic = 0x04034b50;
constexpr quint32 kCentralMagic = 0x02014b50;
constexpr quint32 kEndMagic = 0x06054b50;
constexpr quint32 kEnd64Magic = 0x06064b50;
constexpr quint32 kEnd64LocatorMagic = 0x07064b50;
constexpr quint32 kMax32 = 0xffffffff;
constexpr quint16 kMax16 = 0xffff;
constexpr quint16 kZip64ExtraId = 0x0001;
constexpr qsizetype kLocalSize = 30;
constexpr qsizetype kCentralSize = 46;
constexpr qsizetype kEndSize = 22;
constexpr qsizetype kChunk = 256 * 1024;

// What every header Writer makes carries: UTF-8 names, 1980-01-01 00:00.
constexpr quint16 kWriterFlags = 0x0800;
constexpr quint16 kWriterTime = 0;
constexpr quint16 kWriterDate = 0x0021;

quint16 readU16(const char *p)
{
    const auto *b = reinterpret_cast<const uchar *>(p);
    return static_cast<quint16>(b[0] | (b[1] << 8));
}

quint32 readU32(const char *p)
{
    return quint32(readU16(p)) | (quint32(readU16(p + 2)) << 16);
}

quint64 readU64(const char *p)
{
    return quint64(readU32(p)) | (quint64(readU32(p + 4)) << 32);
}

void put16(QByteArray &out, quint16 v)
{
    out.append(char(v & 0xff));
    out.append(char(v >> 8));
}

void put32(QByteArray &out, quint32 v)
{
    put16(out, quint16(v & kMax16));
    put16(out, quint16(v >> 16));
}

void put64(QByteArray &out, quint64 v)
{
    put32(out, quint32(v & kMax32));
    put32(out, quint32(v >> 32));
}

quint32 clamp32(quint64 v)
{
    return v >= kMax32 ? kMax32 : quint32(v);
}

quint32 crcOf(quint32 crc, const char *data, qsizetype size)
{
    // crc32 takes a 32-bit length.
    while (size > 0) {
        const uInt n = uInt(qMin<qsizetype>(size, 1 << 30));
        crc = quint32(crc32(crc, reinterpret_cast<const Bytef *>(data), n));
        data += n;
        size -= n;
    }
    return crc;
}

bool wantsDir(const QString &path)
{
    return path.endsWith(QLatin1Char('/')) || path.endsWith(QLatin1Char('\\'));
}

// The ZIP64 extra holds, in this order, only the fields whose 32-bit slot is all ones.
bool readZip64Extra(QByteArrayView extra, bool withOffset, Entry *entry)
{
    const bool needRaw = entry->uncompressedSize == kMax32;
    const bool needStored = entry->compressedSize == kMax32;
    const bool needOffset = withOffset && entry->localOffset == kMax32;
    if (!needRaw && !needStored && !needOffset)
        return true;
    while (extra.size() >= 4) {
        const quint16 id = readU16(extra.data());
        const qsizetype size = readU16(extra.data() + 2);
        extra = extra.sliced(4);
        if (size > extra.size())
            return false;
        if (id == kZip64ExtraId) {
            QByteArrayView body = extra.first(size);
            const auto take = [&body](bool need, quint64 *out) {
                if (!need)
                    return true;
                if (body.size() < 8)
                    return false;
                *out = readU64(body.data());
                body = body.sliced(8);
                return true;
            };
            return take(needRaw, &entry->uncompressedSize) && take(needStored, &entry->compressedSize)
                && take(needOffset, &entry->localOffset);
        }
        extra = extra.sliced(size);
    }
    // Without the extra the value really is 2^32 - 1.
    return true;
}

struct EndRecord
{
    quint64 count = 0;
    quint64 offset = 0;
    qint64 position = 0; // of the first end record: the directory has to lie before it
};

bool readAt(QIODevice &file, qint64 position, qsizetype size, QByteArray *out)
{
    if (position < 0 || position > file.size() || !file.seek(position))
        return false;
    *out = file.read(size);
    return out->size() == size;
}

bool findEnd(QIODevice &file, EndRecord *end)
{
    const qint64 fileSize = file.size();
    if (fileSize < kEndSize)
        return false;
    const qint64 scanLength = qMin(fileSize, qint64(kMax16) + kEndSize);
    QByteArray tail;
    if (!readAt(file, fileSize - scanLength, scanLength, &tail))
        return false;
    for (qsizetype i = tail.size() - kEndSize; i >= 0; --i) {
        const char *p = tail.constData() + i;
        if (readU32(p) != kEndMagic)
            continue;
        end->position = fileSize - scanLength + i;
        end->count = readU16(p + 10);
        end->offset = readU32(p + 16);
        if (end->count != kMax16 && end->offset != kMax32 && readU32(p + 12) != kMax32)
            return true;
        // Any all-ones field sends the reader to the ZIP64 record, through the locator just before.
        QByteArray locator;
        QByteArray record;
        if (!readAt(file, end->position - 20, 20, &locator) || readU32(locator.constData()) != kEnd64LocatorMagic)
            return true;
        const quint64 recordAt = readU64(locator.constData() + 8);
        if (recordAt > quint64(fileSize) || !readAt(file, qint64(recordAt), 56, &record)
            || readU32(record.constData()) != kEnd64Magic)
            return false;
        end->count = readU64(record.constData() + 32);
        end->offset = readU64(record.constData() + 48);
        end->position = qint64(recordAt);
        return true;
    }
    return false;
}

QString damaged(const Entry &entry)
{
    return QObject::tr("%1 is damaged in the archive").arg(entry.path);
}

} // namespace

namespace detail {

QByteArray encodeLocalHeader(const Entry &entry)
{
    const QByteArray name = entry.path.toUtf8();
    // Both sizes or neither: the format wants a local ZIP64 extra to hold the two of them.
    const bool zip64 = entry.uncompressedSize >= kMax32 || entry.compressedSize >= kMax32;
    QByteArray out;
    put32(out, kLocalMagic);
    put16(out, zip64 ? 45 : 20);
    put16(out, kWriterFlags);
    put16(out, entry.method);
    put16(out, kWriterTime);
    put16(out, kWriterDate);
    put32(out, entry.crc);
    put32(out, zip64 ? kMax32 : quint32(entry.compressedSize));
    put32(out, zip64 ? kMax32 : quint32(entry.uncompressedSize));
    put16(out, quint16(name.size()));
    put16(out, zip64 ? 20 : 0);
    out.append(name);
    if (zip64) {
        put16(out, kZip64ExtraId);
        put16(out, 16);
        put64(out, entry.uncompressedSize);
        put64(out, entry.compressedSize);
    }
    return out;
}

QByteArray encodeCentralHeader(const Entry &entry)
{
    const QByteArray name = entry.path.toUtf8();
    QByteArray extra;
    for (const quint64 value : {entry.uncompressedSize, entry.compressedSize, entry.localOffset}) {
        if (value >= kMax32)
            put64(extra, value);
    }
    QByteArray out;
    put32(out, kCentralMagic);
    put16(out, extra.isEmpty() ? 20 : 45);
    put16(out, extra.isEmpty() ? 20 : 45);
    put16(out, kWriterFlags);
    put16(out, entry.method);
    put16(out, kWriterTime);
    put16(out, kWriterDate);
    put32(out, entry.crc);
    put32(out, clamp32(entry.compressedSize));
    put32(out, clamp32(entry.uncompressedSize));
    put16(out, quint16(name.size()));
    put16(out, quint16(extra.isEmpty() ? 0 : extra.size() + 4));
    put16(out, 0); // comment
    put16(out, 0); // disk
    put16(out, 0); // internal attributes
    put32(out, 0); // external attributes
    put32(out, clamp32(entry.localOffset));
    out.append(name);
    if (!extra.isEmpty()) {
        put16(out, kZip64ExtraId);
        put16(out, quint16(extra.size()));
        out.append(extra);
    }
    return out;
}

QByteArray encodeEnd(quint64 count, quint64 directorySize, quint64 directoryOffset)
{
    QByteArray out;
    if (count >= kMax16 || directorySize >= kMax32 || directoryOffset >= kMax32) {
        put32(out, kEnd64Magic);
        put64(out, 44); // length of the rest of this record
        put16(out, 45);
        put16(out, 45);
        put32(out, 0);
        put32(out, 0);
        put64(out, count);
        put64(out, count);
        put64(out, directorySize);
        put64(out, directoryOffset);
        put32(out, kEnd64LocatorMagic);
        put32(out, 0);
        put64(out, directoryOffset + directorySize);
        put32(out, 1);
    }
    put32(out, kEndMagic);
    put16(out, 0);
    put16(out, 0);
    put16(out, count >= kMax16 ? kMax16 : quint16(count));
    put16(out, count >= kMax16 ? kMax16 : quint16(count));
    put32(out, clamp32(directorySize));
    put32(out, clamp32(directoryOffset));
    put16(out, 0);
    return out;
}

bool decodeLocalHeader(QByteArrayView data, Entry *entry, qsizetype *length)
{
    if (data.size() < kLocalSize || readU32(data.data()) != kLocalMagic)
        return false;
    const char *p = data.data();
    entry->method = readU16(p + 8);
    entry->crc = readU32(p + 14);
    entry->compressedSize = readU32(p + 18);
    entry->uncompressedSize = readU32(p + 22);
    const qsizetype nameLength = readU16(p + 26);
    const qsizetype extraLength = readU16(p + 28);
    *length = kLocalSize + nameLength + extraLength;
    if (data.size() < *length)
        return false;
    entry->path = QString::fromUtf8(data.sliced(kLocalSize, nameLength));
    entry->isDir = wantsDir(entry->path);
    return readZip64Extra(data.sliced(kLocalSize + nameLength, extraLength), false, entry);
}

bool decodeCentralHeader(QByteArrayView data, Entry *entry, qsizetype *length)
{
    if (data.size() < kCentralSize || readU32(data.data()) != kCentralMagic)
        return false;
    const char *p = data.data();
    entry->method = readU16(p + 10);
    entry->crc = readU32(p + 16);
    entry->compressedSize = readU32(p + 20);
    entry->uncompressedSize = readU32(p + 24);
    entry->localOffset = readU32(p + 42);
    const qsizetype nameLength = readU16(p + 28);
    const qsizetype extraLength = readU16(p + 30);
    *length = kCentralSize + nameLength + extraLength + readU16(p + 32);
    if (data.size() < kCentralSize + nameLength + extraLength)
        return false;
    entry->path = QString::fromUtf8(data.sliced(kCentralSize, nameLength));
    entry->isDir = wantsDir(entry->path);
    return readZip64Extra(data.sliced(kCentralSize + nameLength, extraLength), true, entry);
}

} // namespace detail

bool looksLikeZip(const QByteArray &head)
{
    return head.size() >= 4 && readU32(head.constData()) == kLocalMagic;
}

bool isSafePath(const QString &path)
{
    if (path.isEmpty() || path.contains(QLatin1Char(':')) || path.contains(QChar(0)))
        return false;
    QString slashed = path;
    slashed.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (slashed.startsWith(QLatin1Char('/')))
        return false;
    return !slashed.split(QLatin1Char('/')).contains(QLatin1String(".."));
}

Expected<QList<Entry>> readEntries(QIODevice &file, bool *complete)
{
    if (complete)
        *complete = false;
    EndRecord end;
    // The central directory sits before the end record; QFile::seek() past the end succeeds.
    if (!findEnd(file, &end) || end.offset > quint64(end.position) || !file.seek(qint64(end.offset)))
        return std::unexpected(QObject::tr("Not a valid ZIP archive"));

    QList<Entry> entries;
    QSet<QString> seen;
    quint64 read = 0;
    for (; read < end.count; ++read) {
        const qint64 start = file.pos();
        QByteArray header = file.read(kCentralSize);
        if (header.size() < kCentralSize)
            break;
        header += file.read(readU16(header.constData() + 28) + readU16(header.constData() + 30));
        Entry entry;
        qsizetype length = 0;
        if (!detail::decodeCentralHeader(header, &entry, &length))
            break;
        if (!file.seek(start + length))
            break;
        if (isSafePath(entry.path) && !seen.contains(entry.path)) {
            seen.insert(entry.path);
            entries.append(entry);
        }
    }
    if (complete)
        *complete = read == end.count;
    return entries;
}

QList<Entry> scanEntries(QIODevice &file)
{
    QList<Entry> entries;
    QSet<QString> seen;
    const qint64 size = file.size();
    const QByteArray magic("PK\x03\x04", 4);
    qint64 position = 0;
    while (position + kLocalSize <= size) {
        QByteArray window;
        if (!file.seek(position))
            break;
        window = file.read(kChunk);
        const qsizetype at = window.indexOf(magic);
        if (at < 0) {
            if (window.size() < kChunk)
                break;
            position += window.size() - (magic.size() - 1);
            continue;
        }
        position += at;

        // A header may run past the window: name and extra are up to 64 KiB each.
        QByteArray header;
        if (!file.seek(position))
            break;
        header = file.read(kLocalSize + 2 * qsizetype(kMax16));
        Entry entry;
        qsizetype length = 0;
        const bool ours = header.size() >= kLocalSize && readU16(header.constData() + 6) == kWriterFlags
            && readU16(header.constData() + 10) == kWriterTime && readU16(header.constData() + 12) == kWriterDate;
        if (!ours || !detail::decodeLocalHeader(header, &entry, &length) || !isSafePath(entry.path)
            || entry.compressedSize > quint64(size - position - length)) {
            position += magic.size();
            continue;
        }
        entry.localOffset = quint64(position);
        if (!seen.contains(entry.path)) {
            seen.insert(entry.path);
            entries.append(entry);
        }
        // Skip the data only when another record follows it; a damaged size must not hide the rest.
        const qint64 next = position + length + qint64(entry.compressedSize);
        QByteArray following;
        const bool plausible = next == size || (readAt(file, next, 2, &following) && following == "PK");
        position = plausible ? next : position + magic.size();
    }
    return entries;
}

Expected<> extractEntryTo(QIODevice &file, const Entry &entry, QIODevice &out, const ProgressFn &progress,
                          qint64 maxSize)
{
    if (entry.isDir)
        return {};
    if (entry.uncompressedSize > quint64(maxSize))
        return std::unexpected(QObject::tr("%1 is too large").arg(entry.path));

    const qint64 fileSize = file.size();
    QByteArray header;
    if (entry.localOffset > quint64(fileSize) || !readAt(file, qint64(entry.localOffset), kLocalSize, &header)
        || readU32(header.constData()) != kLocalMagic)
        return std::unexpected(damaged(entry));
    const qint64 dataAt = qint64(entry.localOffset) + kLocalSize + readU16(header.constData() + 26)
        + readU16(header.constData() + 28);
    // The size comes from the archive; check it against the file before reading.
    if (dataAt > fileSize || entry.compressedSize > quint64(fileSize - dataAt) || !file.seek(dataAt))
        return std::unexpected(damaged(entry));
    if (entry.method != 0 && entry.method != 8)
        return std::unexpected(QObject::tr("%1 uses an unsupported compression method").arg(entry.path));

    const qint64 total = qint64(entry.uncompressedSize);
    qint64 left = qint64(entry.compressedSize);
    qint64 done = 0;
    quint32 crc = 0;
    const auto deliver = [&](const char *data, qsizetype size) -> Expected<> {
        // Checked before writing, so a stream that inflates past its stated size stops here.
        if (size > total - done)
            return std::unexpected(damaged(entry));
        if (out.write(data, size) != size)
            return std::unexpected(QObject::tr("Couldn't write %1: %2").arg(entry.path, out.errorString()));
        crc = crcOf(crc, data, size);
        done += size;
        if (progress && !progress(done, total))
            return std::unexpected(QObject::tr("Cancelled"));
        return {};
    };

    if (entry.method == 0) {
        while (left > 0) {
            const QByteArray chunk = file.read(qMin<qint64>(left, kChunk));
            if (chunk.isEmpty())
                return std::unexpected(damaged(entry));
            left -= chunk.size();
            if (const auto r = deliver(chunk.constData(), chunk.size()); !r)
                return r;
        }
    } else {
        z_stream stream;
        std::memset(&stream, 0, sizeof(stream));
        // -MAX_WBITS tells zlib to decode raw deflate without zlib/gzip headers.
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
            return std::unexpected(damaged(entry));
        struct End
        {
            z_stream *stream;
            ~End() { inflateEnd(stream); }
        } guard{&stream};
        QByteArray buffer(qMin<qint64>(kChunk, total + 1), Qt::Uninitialized);
        QByteArray chunk;
        int status = Z_OK;
        while (status == Z_OK) {
            if (stream.avail_in == 0 && left > 0) {
                chunk = file.read(qMin<qint64>(left, kChunk));
                if (chunk.isEmpty())
                    return std::unexpected(damaged(entry));
                left -= chunk.size();
                stream.next_in = reinterpret_cast<Bytef *>(chunk.data());
                stream.avail_in = uInt(chunk.size());
            }
            stream.next_out = reinterpret_cast<Bytef *>(buffer.data());
            stream.avail_out = uInt(buffer.size());
            // Out of input before the end of the stream: Z_BUF_ERROR, which ends the loop.
            status = inflate(&stream, Z_NO_FLUSH);
            if (status != Z_OK && status != Z_STREAM_END)
                break;
            if (const auto r = deliver(buffer.constData(), buffer.size() - qsizetype(stream.avail_out)); !r)
                return r;
        }
        if (status != Z_STREAM_END)
            return std::unexpected(damaged(entry));
    }
    if (done != total || crc != entry.crc)
        return std::unexpected(damaged(entry));
    return {};
}

bool extractEntry(QIODevice &file, const Entry &entry, QByteArray &outData, qint64 maxSize)
{
    if (entry.isDir)
        return true;
    QByteArray data;
    // Deflate expands at most 1032:1, so a larger claim is a lie and must not size the buffer.
    const quint64 bound = entry.compressedSize > quint64(kNoLimit) / 1032 ? quint64(kNoLimit)
                                                                          : entry.compressedSize * 1032;
    if (entry.compressedSize <= quint64(file.size()) && entry.uncompressedSize <= quint64(maxSize))
        data.reserve(qsizetype(qMin(entry.uncompressedSize, bound)));
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    if (!extractEntryTo(file, entry, buffer, {}, maxSize))
        return false;
    buffer.close();
    outData = data;
    return true;
}

Expected<Entry> Writer::begin(const QString &path)
{
    if (!isSafePath(path) || path.contains(QLatin1Char('\\')) || path.endsWith(QLatin1Char('/'))
        || path.toUtf8().size() > kMax16)
        return std::unexpected(QObject::tr("Unsafe file name in archive: %1").arg(path));
    if (m_paths.contains(path))
        return std::unexpected(QObject::tr("%1 is in the archive twice").arg(path));
    m_paths.insert(path);
    Entry entry;
    entry.path = path;
    entry.localOffset = quint64(m_device->pos());
    return entry;
}

Expected<> Writer::addFile(const QString &path, const QByteArray &bytes, bool deflate)
{
    auto entry = begin(path);
    if (!entry)
        return std::unexpected(entry.error());
    QByteArray stored = bytes;
    // One deflate call takes a 32-bit length; nothing that large is JSON.
    if (deflate && !bytes.isEmpty() && bytes.size() < (1 << 30)) {
        z_stream stream;
        std::memset(&stream, 0, sizeof(stream));
        if (deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK) {
            QByteArray packed(qsizetype(deflateBound(&stream, uLong(bytes.size()))), Qt::Uninitialized);
            stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(bytes.constData()));
            stream.avail_in = uInt(bytes.size());
            stream.next_out = reinterpret_cast<Bytef *>(packed.data());
            stream.avail_out = uInt(packed.size());
            const int status = ::deflate(&stream, Z_FINISH);
            packed.truncate(packed.size() - qsizetype(stream.avail_out));
            deflateEnd(&stream);
            if (status == Z_STREAM_END && packed.size() < bytes.size()) {
                stored = packed;
                entry->method = 8;
            }
        }
    }
    entry->crc = crcOf(0, bytes.constData(), bytes.size());
    entry->uncompressedSize = quint64(bytes.size());
    entry->compressedSize = quint64(stored.size());
    const QByteArray header = detail::encodeLocalHeader(*entry);
    if (m_device->write(header) != header.size() || m_device->write(stored) != stored.size())
        return std::unexpected(QObject::tr("Couldn't write %1: %2").arg(path, m_device->errorString()));
    m_entries.append(*entry);
    return {};
}

Expected<> Writer::addStream(const QString &path, QIODevice &source, qint64 size, const ProgressFn &progress)
{
    auto entry = begin(path);
    if (!entry)
        return std::unexpected(entry.error());
    entry->uncompressedSize = entry->compressedSize = quint64(size);
    const QByteArray header = detail::encodeLocalHeader(*entry);
    const auto failed = [&] {
        return std::unexpected(QObject::tr("Couldn't write %1: %2").arg(path, m_device->errorString()));
    };
    if (m_device->write(header) != header.size())
        return failed();
    qint64 done = 0;
    while (done < size) {
        const QByteArray chunk = source.read(qMin<qint64>(size - done, kChunk));
        if (chunk.isEmpty())
            return std::unexpected(QObject::tr("Couldn't read all of %1").arg(path));
        if (m_device->write(chunk) != chunk.size())
            return failed();
        entry->crc = crcOf(entry->crc, chunk.constData(), chunk.size());
        done += chunk.size();
        if (progress && !progress(done, size))
            return std::unexpected(QObject::tr("Cancelled"));
    }
    // The CRC is known only now; the header has the same length with it.
    const qint64 end = m_device->pos();
    if (!m_device->seek(qint64(entry->localOffset)) || m_device->write(detail::encodeLocalHeader(*entry)) != header.size()
        || !m_device->seek(end))
        return failed();
    m_entries.append(*entry);
    return {};
}

Expected<> Writer::finish()
{
    const qint64 start = m_device->pos();
    QByteArray directory;
    for (const Entry &entry : std::as_const(m_entries))
        directory += detail::encodeCentralHeader(entry);
    directory += detail::encodeEnd(quint64(m_entries.size()), quint64(directory.size()), quint64(start));
    if (m_device->write(directory) != directory.size())
        return std::unexpected(QObject::tr("Couldn't write the archive: %1").arg(m_device->errorString()));
    return {};
}

} // namespace drift::zip
