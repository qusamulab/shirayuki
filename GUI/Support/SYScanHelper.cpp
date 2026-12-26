#include "SYScanHelper.hpp"
#include "Access/Memory.hpp"
#include "Scan/Scanner.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace Shirayuki;

static std::vector<uintptr_t> scanRegionCpp(uintptr_t start, size_t len, const std::string &t,
                                            const std::string &v, size_t &outValSize) {
    if (t == "hex") {
        outValSize = 0;
        return Scanner::findPattern(start, len, v);
    }
    if (t == "regex") {
        outValSize = 0;
        return Scanner::findRegex(start, len, v);
    }
    if (t == "string") {
        outValSize = 0;
        return Scanner::findString(start, len, v);
    }

    // Numeric scans share the same byte matcher; ValueFormat owns type widths.
    ValueType vt = ValueFormat::fromTag(t);
    outValSize = valueTypeSize(vt);
    uint8_t buf[kMaxValueSize] = {};
    if (!ValueFormat::parse(v, vt, buf))
        return {};
    return Scanner::findValueBytes(start, len, buf, outValSize);
}

static uintptr_t *vectorToHeap(const std::vector<uintptr_t> &v, size_t *outCount) {
    if (v.empty()) {
        *outCount = 0;
        return nullptr;
    }
    uintptr_t *arr = (uintptr_t *)malloc(v.size() * sizeof(uintptr_t));
    if (!arr) {
        *outCount = 0;
        return nullptr;
    }
    memcpy(arr, v.data(), v.size() * sizeof(uintptr_t));
    *outCount = v.size();
    return arr;
}

uintptr_t *SYScanAll(const char *type, const char *input, size_t maxResults, size_t maxRegionSize,
                     size_t *outCount, size_t *outValSize) {
    *outCount = 0;
    *outValSize = kDefaultValueSize;

    std::string t(type ? type : "int32");
    std::string v(input ? input : "");

    std::vector<uintptr_t> allHits;
    for (const auto &region : Memory::listRegionsFiltered(RegionFilter::ReadWrite)) {
        if (allHits.size() >= maxResults)
            break;
        if (region.size > maxRegionSize)
            continue;

        const auto hits = scanRegionCpp(region.start, region.size, t, v, *outValSize);
        const size_t kept = std::min(hits.size(), maxResults - allHits.size());
        allHits.insert(allHits.end(), hits.begin(), hits.begin() + kept);
    }

    return vectorToHeap(allHits, outCount);
}

uintptr_t *SYScanRegion(uintptr_t start, size_t len, const char *type, const char *input,
                        size_t *outCount, size_t *outValSize) {
    std::string t(type ? type : "int32");
    std::string v(input ? input : "");
    return vectorToHeap(scanRegionCpp(start, len, t, v, *outValSize), outCount);
}

void SYScanFreeResults(uintptr_t *results) {
    free(results);
}

int SYMemRead(uintptr_t addr, unsigned char *buf, size_t valSize) {
    if (!valSize || valSize > kMaxValueSize)
        return 0;
    return Memory::read(addr, buf, valSize) == Status::Success ? 1 : 0;
}
