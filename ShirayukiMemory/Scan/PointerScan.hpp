#ifndef SHIRAYUKI_POINTER_SCAN_HPP
#define SHIRAYUKI_POINTER_SCAN_HPP

#include "Process/PointerChain.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace Shirayuki {

// Pointer scan configuration
struct PointerScanConfig {
    uintptr_t targetAddress = 0;
    uint32_t maxDepth = 4;
    int64_t maxOffset = 0x1000;
    size_t maxResults = 100;
    bool scanHeap = true;
    bool scanStack = false;

    // Progress callback: (currentDepth, maxDepth)
    std::function<void(uint32_t, uint32_t)> progressCallback;
};

namespace PointerScanner {
std::vector<PointerChain> scan(const PointerScanConfig &config);
std::vector<uintptr_t> findPointersTo(uintptr_t targetAddress, int64_t maxOffset = 0x1000);
bool validate(const PointerChain &chain, uintptr_t expectedTarget);
} // namespace PointerScanner

} // namespace Shirayuki

#endif // SHIRAYUKI_POINTER_SCAN_HPP
