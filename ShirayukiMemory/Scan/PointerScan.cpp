#include "Scan/PointerScan.hpp"
#include "Access/Memory.hpp"
#include "Process/Image.hpp"
#include "ShirayukiConfig.hpp"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <set>

namespace Shirayuki {

std::vector<uintptr_t> PointerScanner::findPointersTo(uintptr_t targetAddress, int64_t maxOffset) {
    std::vector<uintptr_t> results;
    auto regions = Memory::listRegions(VM_PROT_READ);

    uintptr_t rangeStart = (maxOffset > (int64_t)targetAddress) ? 0 : targetAddress - maxOffset;
    uintptr_t rangeEnd = targetAddress + maxOffset;

    for (const auto &region : regions) {
        // Code holds no pointers: dyld cannot relocate them in read-only pages. It is
        // a large part of all memory, and this runs once per pointer found.
        if (region.isExecutable() && !region.isWritable())
            continue;
        Memory::forEachChunk(region.start, region.size, 0, [&](const MemoryChunk &chunk) {
            for (size_t i = 0; i + sizeof(uintptr_t) <= chunk.size; i += sizeof(uintptr_t)) {
                uintptr_t value;
                memcpy(&value, chunk.data + i, sizeof(value));
                if (value >= rangeStart && value <= rangeEnd)
                    results.push_back(chunk.address + i);
            }
            return true;
        });

        if (results.size() >= kPointerScanMaxRawResults)
            break;
    }

    return results;
}

// A loaded image's segment. "Within 256 MB of an image" is not good enough here: the
// heap often lies that close, and a chain that starts there is gone after a relaunch.
struct ImageSpan {
    uintptr_t start;
    uintptr_t end;
    const ImageInfo *image;
};

// Every segment of `images`, sorted by address.
static std::vector<ImageSpan> imageSpans(const std::vector<ImageInfo> &images) {
    std::vector<ImageSpan> spans;
    for (const auto &image : images) {
        for (const auto &segment : Image::segments(image))
            spans.push_back({segment.start, segment.start + segment.size, &image});
    }
    std::sort(spans.begin(), spans.end(),
              [](const ImageSpan &a, const ImageSpan &b) { return a.start < b.start; });
    return spans;
}

static const ImageInfo *imageAt(const std::vector<ImageSpan> &spans, uintptr_t address) {
    auto after =
        std::upper_bound(spans.begin(), spans.end(), address,
                         [](uintptr_t value, const ImageSpan &span) { return value < span.start; });
    return after != spans.begin() && address < std::prev(after)->end ? std::prev(after)->image
                                                                     : nullptr;
}

// Recursive scan with image list cached outside
struct ScanContext {
    const PointerScanConfig &config;
    std::vector<PointerChain> &results;
    std::set<uintptr_t> visited;
    const std::vector<ImageSpan> &spans; // cached
};

static void scanRecursive(ScanContext &ctx, uintptr_t target, std::deque<int64_t> &currentOffsets,
                          uint32_t depth) {
    if (depth >= ctx.config.maxDepth)
        return;
    if (ctx.results.size() >= ctx.config.maxResults)
        return;

    if (ctx.config.progressCallback) {
        ctx.config.progressCallback(depth, ctx.config.maxDepth);
    }

    auto pointers = PointerScanner::findPointersTo(target, ctx.config.maxOffset);

    for (auto ptrAddr : pointers) {
        if (ctx.results.size() >= ctx.config.maxResults)
            return;
        if (ctx.visited.count(ptrAddr))
            continue;
        ctx.visited.insert(ptrAddr);

        uintptr_t ptrValue = 0;
        Memory::read(ptrAddr, &ptrValue, sizeof(ptrValue));
        int64_t offset = (int64_t)target - (int64_t)ptrValue;

        currentOffsets.push_front(offset);

        // Check if this pointer is in a known module
        if (const ImageInfo *image = imageAt(ctx.spans, ptrAddr))
            ctx.results.push_back({image->name, ptrAddr - image->base, currentOffsets});

        // Go deeper
        if (depth + 1 < ctx.config.maxDepth) {
            scanRecursive(ctx, ptrAddr, currentOffsets, depth + 1);
        }

        currentOffsets.pop_front();
        ctx.visited.erase(ptrAddr);
    }
}

std::vector<PointerChain> PointerScanner::scan(const PointerScanConfig &config) {
    std::vector<PointerChain> results;
    if (!config.targetAddress)
        return results;

    // Cache image list once
    const auto images = Image::listAll();
    const auto spans = imageSpans(images);

    ScanContext ctx{config, results, {}, spans};
    std::deque<int64_t> offsets;

    // Check if target itself is directly in a module
    if (const ImageInfo *image = imageAt(spans, config.targetAddress))
        results.push_back({image->name, config.targetAddress - image->base, {}});

    scanRecursive(ctx, config.targetAddress, offsets, 0);

    return results;
}

bool PointerScanner::validate(const PointerChain &chain, uintptr_t expectedTarget) {
    return chain.resolve() == expectedTarget;
}

} // namespace Shirayuki
