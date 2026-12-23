// Nahrada globalniho operator new / delete pro cely testovaci exe. Pole
// new[] / delete[] i sized delete jdou ve vychozi implementaci sem.

#include "HeapOps.h"

#include <cstdlib>
#include <new>

namespace {
    thread_local bool tCountHeap = false;
    thread_local long tHeapOps = 0;
}

namespace GLibppTests {
    HeapOpsScope::HeapOpsScope() noexcept { tHeapOps = 0; tCountHeap = true; }
    HeapOpsScope::~HeapOpsScope() { tCountHeap = false; }
    long HeapOpsScope::ops() const noexcept { return tHeapOps; }
}

void* operator new(size_t n)
{
    if (tCountHeap) ++tHeapOps;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}

void operator delete(void* p) noexcept
{
    if (p && tCountHeap) ++tHeapOps;
    std::free(p);
}
