#pragma once
#include <stddef.h>

// Preserve RAM for Wi-Fi/TCP after the ring and producer task are allocated.

namespace audioreserve {
static constexpr size_t kHeapMargin = 80 * 1024;
static constexpr size_t kProducerStackBytes = 6144;
static constexpr size_t kAllocationOverhead = 1024;

// Only the minimum internal audio queue may use this lower Wi-Fi allowance.
static constexpr size_t kMinimumHeapMargin = 64 * 1024;
static constexpr size_t kMinimumRingBytes = 16 * 1024;

// queue still holds 128 ms of 48 kHz mono PCM and leaves the full 64 KiB margin.

// An external audio ring still needs internal Wi-Fi memory and a producer stack.
inline bool externalHeadroom(size_t freeHeap, size_t largestBlock, size_t heapMargin = kHeapMargin) {
    return freeHeap >= heapMargin + kProducerStackBytes + kAllocationOverhead &&
           largestBlock >= kProducerStackBytes + kAllocationOverhead;
}

inline size_t minimumCapacity(size_t requested, size_t chunkBytes, size_t ringFloor = kMinimumRingBytes) {
    size_t minimum = chunkBytes * 4;
    if (minimum < ringFloor) minimum = ringFloor;
    if (minimum > requested) minimum = requested;
    return minimum;
}

inline size_t fit(size_t requested, size_t chunkBytes, size_t freeHeap, size_t largestBlock,
                  size_t heapMargin = kHeapMargin, size_t ringFloor = kMinimumRingBytes) {
    const size_t minimum = minimumCapacity(requested, chunkBytes, ringFloor);
    for (;;) {
        if (freeHeap >= requested + heapMargin + kProducerStackBytes + kAllocationOverhead &&
            largestBlock >= requested + kAllocationOverhead) return requested;
        if (requested == minimum) return 0;
        requested -= requested - minimum > 4096 ? 4096 : requested - minimum;
    }
}
} // namespace audioreserve
