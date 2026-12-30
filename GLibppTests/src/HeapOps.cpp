// Nahrada globalniho operator new / delete pro cely testovaci exe. Pole
// new[] / delete[] i sized delete jdou ve vychozi implementaci sem.

#include "HeapOps.h"

#include <cstdint>
#include <cstdlib>
#include <new>

namespace
{
    thread_local bool tCountHeap = false;
    thread_local long tHeapOps = 0;
    thread_local size_t tHeapLimit = SIZE_MAX;
}

namespace GLibppTests
{
    HeapOpsScope::HeapOpsScope() noexcept
    {
        tHeapOps = 0;
        tCountHeap = true;
    }

    HeapOpsScope::~HeapOpsScope()
    {
        tCountHeap = false;
    }

    long HeapOpsScope::ops() const noexcept
    {
        return tHeapOps;
    }

    HeapLimitScope::HeapLimitScope(size_t maxBytes) noexcept
    {
        tHeapLimit = maxBytes;
    }

    HeapLimitScope::~HeapLimitScope()
    {
        tHeapLimit = SIZE_MAX;
    }
}

void* operator new(size_t n)
{
    if (tCountHeap)
    {
        ++tHeapOps;
    }
    if (n > tHeapLimit)
    {
        throw std::bad_alloc();
    }
    if (void* p = std::malloc(n ? n : 1))
    {
        return p;
    }
    throw std::bad_alloc();
}

void operator delete(void* p) noexcept
{
    if (p && tCountHeap)
    {
        ++tHeapOps;
    }
    std::free(p);
}
