#include "mem.h"

#include <stdexcept>

namespace fly {

alignas(4096) u8 mem[MemSize];
u32 (*missing)(u32 address, const Regs& r) = nullptr;

namespace {
Heap heap;
}
Heap& theHeap() { return heap; }

void* allocate(u32 bytes) {
    if (bytes > HeapEnd - HeapStart) throw std::runtime_error("flying mission: out of memory");
    u32 n = (bytes + 31) & ~15u;
    auto& l = heap.free[n];
    u32 a;
    if (l.empty()) {
        a = heap.top;
        heap.top += n;
        if (heap.top > HeapEnd) throw std::runtime_error("flying mission: out of memory");
    } else {
        a = l.back();
        l.pop_back();
    }
    heap.size[a] = n;
    return mem + a;
}

void* allocateClear(u32 bytes) {
    void* p = allocate(bytes);
    memset(p, 0, bytes);
    return p;
}

void release(void* p) {
    auto i = heap.size.find(addressOf(p));
    if (i == heap.size.end()) return;
    heap.free[i->second].push_back(i->first);
    heap.size.erase(i);
}

FLY_VAR(u32, randomState, 0xbc434);
i32 random() {
    randomState = randomState * 0x41c64e6d + 0x3039;
    return (randomState >> 16) & 0x7fff;
}
void seedRandom(u32 seed) { randomState = seed; }

}  // namespace fly
