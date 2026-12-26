#include "Scan/PointerScan.hpp"
#include "Access/Memory.hpp"
#include "Process/Image.hpp"
#include "ShirayukiConfig.hpp"
#include <cstring>
#include <set>
#include <sstream>

namespace Shirayuki {

uintptr_t PointerChain::resolve() const {
    ImageInfo img = Image::find(moduleName);
    if (!img.isValid())
        return 0;

    uintptr_t current = img.base + moduleOffset;

    for (auto off : offsets) {
        uintptr_t ptr = 0;
        if (Memory::read(current, &ptr, sizeof(ptr)) != Status::Success)
            return 0;
        if (ptr == 0)
            return 0;
        current = ptr + off;
    }

    return current;
}

std::string PointerChain::toString() const {
    std::ostringstream ss;
    // Extract short module name
    size_t lastSlash = moduleName.rfind('/');
    std::string shortName =
        (lastSlash != std::string::npos) ? moduleName.substr(lastSlash + 1) : moduleName;

    ss << shortName << "+0x" << std::hex << moduleOffset;
    for (auto off : offsets) {
        ss << " -> [";
        if (off >= 0)
            ss << "+0x" << std::hex << off;
        else
            ss << "-0x" << std::hex << (-off);
        ss << "]";
    }
    return ss.str();
}

std::vector<uintptr_t> PointerScanner::findPointersTo(uintptr_t targetAddress, int64_t maxOffset) {
    std::vector<uintptr_t> results;
    auto regions = Memory::listRegions(VM_PROT_READ);

    uintptr_t rangeStart = (maxOffset > (int64_t)targetAddress) ? 0 : targetAddress - maxOffset;
    uintptr_t rangeEnd = targetAddress + maxOffset;

    for (const auto &region : regions) {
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

// Recursive scan with image list cached outside
struct ScanContext {
    const PointerScanConfig &config;
    std::vector<PointerChain> &results;
    std::set<uintptr_t> visited;
    const std::vector<ImageInfo> &images; // cached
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
        for (auto &img : ctx.images) {
            if (img.mayContain(ptrAddr)) {
                ctx.results.push_back({img.name, ptrAddr - img.base, currentOffsets});
                break;
            }
        }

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
    auto images = Image::listAll();

    ScanContext ctx{config, results, {}, images};
    std::deque<int64_t> offsets;

    // Check if target itself is directly in a module
    for (auto &img : images) {
        if (img.mayContain(config.targetAddress))
            results.push_back({img.name, config.targetAddress - img.base, {}});
    }

    scanRecursive(ctx, config.targetAddress, offsets, 0);

    return results;
}

bool PointerScanner::validate(const PointerChain &chain, uintptr_t expectedTarget) {
    return chain.resolve() == expectedTarget;
}

} // namespace Shirayuki
