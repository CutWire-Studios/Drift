#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>

#include <cstdint>

namespace drift::repair {

// Random-access reads over a possibly huge, possibly damaged file. Keeps one sliding window so
// the carver's many small header reads near each other cost one disk read, without mapping the
// whole file (a 50 GB recording does not fit a 32-bit address space, and mmap of a file on a
// removable card faults hard when the card goes away).
class RepairFile
{
public:
    explicit RepairFile(const QString &path);

    bool isOpen() const { return m_file.isOpen(); }
    int64_t size() const { return m_size; }

    // Up to `n` bytes from `offset`; shorter at the end of the file, empty past it.
    QByteArray read(int64_t offset, int64_t n);
    // A pointer to `n` bytes at `offset`, valid until the next call, or null when fewer than `n`
    // bytes remain. `n` must not exceed the window size.
    const uint8_t *peek(int64_t offset, int n);

    uint32_t be32(int64_t offset);

    static constexpr int kWindow = 4 << 20;

private:
    QFile m_file;
    int64_t m_size = 0;
    QByteArray m_window;
    int64_t m_windowStart = -1;
};

} // namespace drift::repair
