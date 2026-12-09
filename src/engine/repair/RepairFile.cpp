#include "engine/repair/RepairFile.h"

#include "engine/repair/RepairTypes.h"

#include <algorithm>

namespace drift::repair {

RepairFile::RepairFile(const QString &path)
    : m_file(path)
{
    if (m_file.open(QIODevice::ReadOnly))
        m_size = m_file.size();
}

QByteArray RepairFile::read(int64_t offset, int64_t n)
{
    if (offset < 0 || offset >= m_size || n <= 0)
        return {};
    n = std::min(n, m_size - offset);
    if (m_windowStart >= 0 && offset >= m_windowStart
        && offset + n <= m_windowStart + m_window.size())
        return m_window.mid(offset - m_windowStart, n);
    if (!m_file.seek(offset))
        return {};
    return m_file.read(n);
}

const uint8_t *RepairFile::peek(int64_t offset, int n)
{
    if (offset < 0 || n <= 0 || n > kWindow || offset + n > m_size)
        return nullptr;
    if (m_windowStart < 0 || offset < m_windowStart || offset + n > m_windowStart + m_window.size()) {
        // Start the window a little before the request: the carver's resync steps back over
        // the bytes it just looked at.
        const int64_t start = std::max<int64_t>(0, offset - 4096);
        if (!m_file.seek(start))
            return nullptr;
        m_window = m_file.read(std::min<int64_t>(kWindow, m_size - start));
        m_windowStart = start;
        if (offset + n > m_windowStart + m_window.size())
            return nullptr;
    }
    return reinterpret_cast<const uint8_t *>(m_window.constData()) + (offset - m_windowStart);
}

uint32_t RepairFile::be32(int64_t offset)
{
    const uint8_t *p = peek(offset, 4);
    if (!p)
        return 0;
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

const char *spanKindName(SpanKind kind)
{
    switch (kind) {
    case SpanKind::Box: return "box";
    case SpanKind::VideoKey: return "keyframe";
    case SpanKind::VideoP: return "p_frame";
    case SpanKind::VideoB: return "b_frame";
    case SpanKind::Audio: return "audio";
    case SpanKind::OtherMedia: return "other_media";
    case SpanKind::CarvedKey: return "recovered_keyframe";
    case SpanKind::CarvedFrame: return "recovered_frame";
    case SpanKind::Gap: return "gap";
    case SpanKind::Truncated: return "truncated";
    case SpanKind::Unmapped: return "unmapped";
    }
    return "unmapped";
}

const char *spanHealthName(SpanHealth health)
{
    switch (health) {
    case SpanHealth::Unknown: return "unknown";
    case SpanHealth::Ok: return "ok";
    case SpanHealth::Concealed: return "concealed";
    case SpanHealth::Error: return "error";
    }
    return "unknown";
}

const char *verdictName(Verdict verdict)
{
    switch (verdict) {
    case Verdict::Pending: return "pending";
    case Verdict::Healthy: return "healthy";
    case Verdict::Damaged: return "damaged";
    case Verdict::Unrecoverable: return "unrecoverable";
    }
    return "pending";
}

} // namespace drift::repair
