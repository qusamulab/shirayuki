#include "Scan/Scanner.hpp"
#include "Access/Hex.hpp"
#include "Access/Memory.hpp"
#include "ShirayukiConfig.hpp"
#include "Values/Bytes.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <regex>
#include <sstream>
#include <unordered_map>

namespace Shirayuki {

namespace {

// --- Pattern parsing ---

struct PatternData {
    std::vector<uint8_t> bytes;
    std::vector<bool> mask;
    size_t firstSolidByte = 0;
};

bool parseIdaPattern(const std::string &pattern, PatternData &out) {
    std::istringstream ss(pattern);
    std::string token;
    bool foundSolid = false;

    while (ss >> token) {
        const bool solid = !Hex::isWildcard(token);
        uint8_t byte = 0;
        if (solid && !Hex::parseByte(token, byte))
            return false;
        if (solid && !foundSolid) {
            out.firstSolidByte = out.bytes.size();
            foundSolid = true;
        }
        out.bytes.push_back(byte);
        out.mask.push_back(solid);
    }
    return !out.bytes.empty();
}

// --- Walking a range ---

// Call `onSlot(bytes, address)` for every `stride`-aligned slot of `width` bytes
// in [start, start+len), until it returns false. Alignment is relative to
// `start`, not to whichever chunk happens to contain the slot.
template <typename F>
void forEachSlot(uintptr_t start, size_t len, size_t width, size_t stride, F &&onSlot) {
    if (!width || !stride || len < width)
        return;
    Memory::forEachChunk(start, len, width - 1, [&](const MemoryChunk &chunk) {
        if (chunk.size < width)
            return true;
        const size_t misalignment = (chunk.address - start) % stride;
        const size_t first = misalignment ? stride - misalignment : 0;
        const size_t end = std::min(chunk.reportLimit, chunk.size - width + 1);
        for (size_t i = first; i < end; i += stride) {
            if (!onSlot(chunk.data + i, chunk.address + i))
                return false;
        }
        return true;
    });
}

std::vector<uintptr_t> findBytes(uintptr_t start, size_t len, const void *needle, size_t width,
                                 size_t stride) {
    std::vector<uintptr_t> results;
    forEachSlot(start, len, width, stride,
                [&, needle, width](const uint8_t *bytes, uintptr_t address) {
                    if (memcmp(bytes, needle, width) == 0)
                        results.push_back(address);
                    return true;
                });
    return results;
}

// Call `onMatch(address)` for every match of `pattern`, until it returns false.
//
// Not built on forEachSlot: the anchor is tested at every byte of memory, and
// the tight loop is measurably faster than going through a per-slot callback.
template <typename F>
void forEachMatch(uintptr_t start, size_t len, const PatternData &pattern, F &&onMatch) {
    const size_t width = pattern.bytes.size();
    const size_t anchorOffset = pattern.firstSolidByte;
    // An all-wildcard pattern has a zero anchor, which it still requires.
    const uint8_t anchor = pattern.bytes[anchorOffset];

    auto matchesAt = [&](const uint8_t *bytes) {
        for (size_t i = 0; i < width; i++) {
            if (pattern.mask[i] && bytes[i] != pattern.bytes[i])
                return false;
        }
        return true;
    };

    Memory::forEachChunk(start, len, width - 1, [&](const MemoryChunk &chunk) {
        if (chunk.size < width)
            return true;
        const uint8_t *anchors = chunk.data + anchorOffset;
        const size_t end = std::min(chunk.reportLimit, chunk.size - width + 1);
        for (size_t i = 0; i < end; i++) {
            if (anchors[i] == anchor && matchesAt(chunk.data + i) && !onMatch(chunk.address + i))
                return false;
        }
        return true;
    });
}

template <typename T>
std::vector<uintptr_t> findNear(uintptr_t start, size_t len, double value, double tolerance) {
    std::vector<uintptr_t> results;
    forEachSlot(start, len, sizeof(T), sizeof(T),
                [&results, value, tolerance](const uint8_t *bytes, uintptr_t address) {
                    T current;
                    memcpy(&current, bytes, sizeof(T));
                    if (std::fabs(static_cast<double>(current) - value) <= tolerance)
                        results.push_back(address);
                    return true;
                });
    return results;
}

// Compile `pattern`, reusing earlier compilations. Returns false if it is invalid.
bool compiledRegex(const std::string &pattern, std::regex &out) {
    static std::mutex s_mutex;
    static std::unordered_map<std::string, std::regex> s_cache;

    std::lock_guard<std::mutex> lock(s_mutex);
    auto it = s_cache.find(pattern);
    if (it != s_cache.end()) {
        out = it->second;
        return true;
    }
    try {
        out = std::regex(pattern, std::regex::ECMAScript | std::regex::optimize);
    } catch (...) {
        return false;
    }
    // Every keystroke in the search field compiles a new pattern, so an
    // unbounded cache grows for the life of the process.
    if (s_cache.size() >= kMaxRegexCacheEntries)
        s_cache.clear();
    s_cache[pattern] = out;
    return true;
}

} // namespace

std::vector<uintptr_t> Scanner::findPattern(uintptr_t start, size_t len,
                                            const std::string &pattern) {
    std::vector<uintptr_t> results;
    PatternData parsed;
    if (!parseIdaPattern(pattern, parsed))
        return results;

    forEachMatch(start, len, parsed, [&](uintptr_t address) {
        results.push_back(address);
        return true;
    });
    return results;
}

uintptr_t Scanner::findPatternFirst(uintptr_t start, size_t len, const std::string &pattern) {
    PatternData parsed;
    if (!parseIdaPattern(pattern, parsed))
        return 0;

    uintptr_t result = 0;
    forEachMatch(start, len, parsed, [&](uintptr_t address) {
        result = address;
        return false;
    });
    return result;
}

std::vector<uintptr_t> Scanner::findPatternInImage(const ImageInfo &img,
                                                   const std::string &pattern) {
    std::vector<uintptr_t> allResults;
    if (!img.isValid())
        return allResults;

    for (const auto &region : Memory::listRegions(VM_PROT_READ)) {
        if (img.mayContain(region.start)) {
            auto results = findPattern(region.start, region.size, pattern);
            allResults.insert(allResults.end(), results.begin(), results.end());
        }
    }

    return allResults;
}

std::vector<uintptr_t> Scanner::findValueBytes(uintptr_t start, size_t len, const uint8_t *needle,
                                               size_t width, size_t stride) {
    if (!needle || width > kMaxValueSize)
        return {};
    return findBytes(start, len, needle, width, stride ? stride : width);
}

std::vector<uintptr_t> Scanner::findString(uintptr_t start, size_t len, const std::string &str) {
    return findBytes(start, len, str.data(), str.size(), 1);
}

std::vector<uintptr_t> Scanner::findRegex(uintptr_t start, size_t len, const std::string &pattern) {
    std::vector<uintptr_t> results;
    std::regex re;
    if (pattern.empty() || !compiledRegex(pattern, re))
        return results;

    // Overlap by the longest string we are willing to reassemble across a chunk
    // boundary. A string longer than this may be tested twice as two fragments.
    static constexpr size_t kMaxStringLen = 4096;

    Memory::forEachChunk(start, len, kMaxStringLen, [&](const MemoryChunk &chunk) {
        const char *chars = reinterpret_cast<const char *>(chunk.data);
        size_t i = 0;
        // Only starts inside this chunk's own span: a string in the overlap is
        // seen again, whole, by the next chunk.
        while (i < chunk.reportLimit) {
            const size_t length = strnlen(chars + i, chunk.size - i);
            if (length && std::regex_search(chars + i, chars + i + length, re))
                results.push_back(chunk.address + i);
            i += length + 1;
        }
        return true;
    });

    return results;
}

// --- Narrowing ---

std::vector<Scanner::Candidate> Scanner::narrowResults(const std::vector<Candidate> &candidates,
                                                       ValueType type, CompareMode mode,
                                                       const void *compareValue) {
    std::vector<Candidate> filtered;
    const size_t size = valueTypeSize(type);
    const uint8_t *target = static_cast<const uint8_t *>(compareValue);

    for (const auto &candidate : candidates) {
        uint8_t current[kMaxValueSize] = {};
        if (Memory::read(candidate.address, current, size) != Status::Success)
            continue;

        // A snapshot too short for the type counts as missing rather than being
        // read past its end.
        const auto &snapshot = candidate.snapshotValue;
        const uint8_t *previous = snapshot.size() >= size ? snapshot.data() : nullptr;
        if (matchesCompareMode(mode, type, current, previous, target))
            filtered.push_back({candidate.address, copyBytes(current, size)});
    }

    return filtered;
}

// --- Unknown-initial-value seeding ---
// Snapshot every aligned slot of `type` inside [start, start+len). No comparison
// happens here — subsequent `narrowResults` calls do the filtering.

std::vector<Scanner::Candidate>
Scanner::seedUnknownCandidates(uintptr_t start, size_t len, ValueType type, size_t maxCandidates) {
    std::vector<Candidate> out;
    const size_t size = valueTypeSize(type);
    if (len < size || !maxCandidates)
        return out;

    out.reserve(std::min(maxCandidates, len / size));
    forEachSlot(start, len, size, size, [&](const uint8_t *bytes, uintptr_t address) {
        out.push_back({address, copyBytes(bytes, size)});
        return out.size() < maxCandidates;
    });
    return out;
}

// --- Fuzzy scan: value ± tolerance ---

std::vector<uintptr_t> Scanner::findValueFuzzy(uintptr_t start, size_t len, double value,
                                               double tolerance, ValueType type) {
    switch (type) {
        case ValueType::Float32:
            return findNear<float>(start, len, value, tolerance);
        case ValueType::Float64:
            return findNear<double>(start, len, value, tolerance);
        case ValueType::Int32:
            return findNear<int32_t>(start, len, value, tolerance);
        case ValueType::Int64:
            return findNear<int64_t>(start, len, value, tolerance);
        default:
            return {}; // documented as unsupported
    }
}

} // namespace Shirayuki
