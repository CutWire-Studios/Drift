#pragma once

// Bounds what libmysofa does with a hostile file. Its sources are compiled unchanged with this header
// included first, which sends their memory, reads and decompression through SofaLimits.cpp.
//
// libmysofa trusts the file in ways that matter here: sizes that ask for gigabytes, records that
// point back at themselves, nesting as deep as the file is long, and memory it forgets on errors.

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus

#include <cstdint>

namespace drift {

// While one is alive, libmysofa may work on this thread; without one its allocations fail. Everything
// it allocated goes when the scope does, so mysofa_free() is not needed.
class SofaLimits
{
public:
    explicit SofaLimits(size_t fileBytes);
    ~SofaLimits();
    SofaLimits(const SofaLimits &) = delete;
    SofaLimits &operator=(const SofaLimits &) = delete;

    // A limit was hit, so whatever libmysofa returned is not to be trusted.
    bool exceeded() const { return m_exceeded; }

    struct Block
    {
        Block *previous;
        Block *next;
        size_t size;
        size_t padding; // keeps what follows aligned to 16 bytes
    };
    void *allocate(size_t size);
    void *reallocate(void *memory, size_t size);
    void release(void *memory);
    bool work(uint64_t units);
    bool inflate(uint64_t bytes);

private:
    bool fail();

    size_t m_memoryLeft;
    uint64_t m_inflateLeft;
    uint64_t m_workLeft;
    size_t m_allocationsLeft;
    uintptr_t m_stackBase;
    Block *m_blocks = nullptr;
    bool m_exceeded = false;
};

} // namespace drift

#else

void *drift_sofa_malloc(size_t size);
void *drift_sofa_calloc(size_t count, size_t size);
void *drift_sofa_realloc(void *memory, size_t size);
void drift_sofa_free(void *memory);

#define malloc drift_sofa_malloc
#define calloc drift_sofa_calloc
#define realloc drift_sofa_realloc
#define free drift_sofa_free

#ifdef DRIFT_SOFA_HDF
// The HDF5 half reads through the limits. Its list of heap objects is freed by recursion; the scope
// does it instead.
#define mysofa_read drift_sofa_read
#define mysofa_seek drift_sofa_seek
#define mysofa_getc drift_sofa_getc
#define readValue drift_sofa_readValue
#define gcolFree drift_sofa_unused_gcolFree
#endif

#endif
