#include "SofaLimits.h"

extern "C" {
#include "hdf/reader.h"
}

#include <zlib.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#ifdef _MSC_VER
#include <intrin.h>
#endif

namespace drift {

namespace {

thread_local SofaLimits *t_limits = nullptr;

// Real files need a few hundred allocations, a few kilobytes of stack and about one unit per eight
// bytes of the file.
constexpr size_t kAllocations = 50'000;
constexpr uintptr_t kStackBytes = 128 * 1024;
constexpr uint64_t kWork = 200'000'000;
constexpr size_t kMinMemory = size_t(64) << 20;
constexpr size_t kMaxMemory = size_t(1) << 30;

// Not the address of a local: AddressSanitizer moves those off the stack.
uintptr_t stackPosition()
{
#ifdef _MSC_VER
    return reinterpret_cast<uintptr_t>(_AddressOfReturnAddress());
#else
    return reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
#endif
}

} // namespace

SofaLimits::SofaLimits(size_t fileBytes)
    : m_memoryLeft(std::min(kMaxMemory, kMinMemory + 16 * std::min(fileBytes, kMaxMemory / 16)))
    , m_inflateLeft(m_memoryLeft)
    , m_workLeft(kWork)
    , m_allocationsLeft(kAllocations)
    , m_stackBase(stackPosition())
{
    t_limits = this;
}

SofaLimits::~SofaLimits()
{
    t_limits = nullptr;
    while (m_blocks) {
        Block *next = m_blocks->next;
        std::free(m_blocks);
        m_blocks = next;
    }
}

bool SofaLimits::fail()
{
    m_exceeded = true;
    errno = ENOMEM; // libmysofa returns it as its error
    return false;
}

void *SofaLimits::allocate(size_t size)
{
    if (m_exceeded || size > m_memoryLeft || m_allocationsLeft == 0) {
        fail();
        return nullptr;
    }
    auto *block = static_cast<Block *>(std::calloc(1, sizeof(Block) + size));
    if (!block) {
        fail();
        return nullptr;
    }
    block->size = size;
    block->next = m_blocks;
    if (m_blocks)
        m_blocks->previous = block;
    m_blocks = block;
    m_memoryLeft -= size;
    --m_allocationsLeft;
    return block + 1;
}

void SofaLimits::release(void *memory)
{
    if (!memory)
        return;
    Block *block = static_cast<Block *>(memory) - 1;
    (block->previous ? block->previous->next : m_blocks) = block->next;
    if (block->next)
        block->next->previous = block->previous;
    m_memoryLeft += block->size;
    std::free(block);
}

void *SofaLimits::reallocate(void *memory, size_t size)
{
    if (memory) {
        // libmysofa cuts a variable to half its size this way; there is no need to move it.
        Block *block = static_cast<Block *>(memory) - 1;
        if (size <= block->size)
            return memory;
    }
    void *moved = allocate(size);
    if (moved && memory) {
        std::memcpy(moved, memory, (static_cast<Block *>(memory) - 1)->size);
        release(memory);
    }
    return moved;
}

bool SofaLimits::work(uint64_t units)
{
    const uintptr_t position = stackPosition();
    const uintptr_t depth = position < m_stackBase ? m_stackBase - position : position - m_stackBase;
    if (m_exceeded || units > m_workLeft || depth > kStackBytes)
        return fail();
    m_workLeft -= units;
    return true;
}

bool SofaLimits::inflate(uint64_t bytes)
{
    if (m_exceeded || bytes > m_inflateLeft)
        return fail();
    m_inflateLeft -= bytes;
    return true;
}

} // namespace drift

using drift::t_limits;

extern "C" {

void *drift_sofa_malloc(size_t size)
{
    return t_limits ? t_limits->allocate(size) : nullptr;
}

void *drift_sofa_calloc(size_t count, size_t size)
{
    return t_limits && (size == 0 || count <= SIZE_MAX / size) ? t_limits->allocate(count * size) : nullptr;
}

void *drift_sofa_realloc(void *memory, size_t size)
{
    return t_limits ? t_limits->reallocate(memory, size) : nullptr;
}

void drift_sofa_free(void *memory)
{
    if (t_limits)
        t_limits->release(memory);
}

int drift_sofa_read(struct READER *reader, void *buffer, size_t bytes)
{
    return t_limits && t_limits->work(1 + bytes / 8) ? mysofa_read(reader, buffer, bytes) : 0;
}

int drift_sofa_seek(struct READER *reader, long offset, int whence)
{
    return t_limits && t_limits->work(1) ? mysofa_seek(reader, offset, whence) : -1;
}

int drift_sofa_getc(struct READER *reader)
{
    return t_limits && t_limits->work(1) ? mysofa_getc(reader) : -1;
}

uint64_t drift_sofa_readValue(struct READER *reader, int size)
{
    return t_limits && t_limits->work(1) ? readValue(reader, size) : UINT64_MAX;
}

void gcolFree(struct GCOL *)
{
}

// In place of hdf/gunzip.c, to count what comes out: small chunks can be read over and over.
int gunzip(int inputBytes, char *input, int *outputBytes, char *output)
{
    if (inputBytes < 0 || *outputBytes < 0 || !t_limits || !t_limits->inflate(static_cast<uint64_t>(*outputBytes)))
        return MYSOFA_NO_MEMORY;
    z_stream stream{};
    stream.next_in = reinterpret_cast<Bytef *>(input);
    stream.avail_in = static_cast<uInt>(inputBytes);
    stream.next_out = reinterpret_cast<Bytef *>(output);
    stream.avail_out = static_cast<uInt>(*outputBytes);
    if (inflateInit(&stream) != Z_OK)
        return MYSOFA_NO_MEMORY;
    const int result = inflate(&stream, Z_SYNC_FLUSH);
    *outputBytes = static_cast<int>(stream.total_out);
    inflateEnd(&stream);
    return result == Z_OK || result == Z_STREAM_END ? MYSOFA_OK : MYSOFA_INVALID_FORMAT;
}

} // extern "C"
