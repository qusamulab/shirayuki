#include "Scan/GroupScan.hpp"
#include "Access/Memory.hpp"
#include "ShirayukiConfig.hpp"
#include <algorithm>
#include <cstring>
#include <sstream>

namespace Shirayuki {

bool GroupScanner::matchAt(uintptr_t base, const GroupPattern &pattern) {
    if (pattern.fields.empty())
        return false;

    for (auto &f : pattern.fields) {
        std::vector<uint8_t> buf(f.value.size());
        uintptr_t addr = static_cast<uintptr_t>(static_cast<int64_t>(base) + f.offset);
        if (Memory::read(addr, buf.data(), buf.size()) != Status::Success)
            return false;
        if (memcmp(buf.data(), f.value.data(), buf.size()) != 0)
            return false;
    }
    return true;
}

namespace {

bool parseOffset(const std::string &text, int64_t &out) {
    uint8_t bytes[kMaxValueSize];
    if (!ValueFormat::parse(text, ValueType::Int64, bytes))
        return false;
    memcpy(&out, bytes, sizeof(out));
    return out >= -kMaxGroupOffset && out <= kMaxGroupOffset;
}

// The field worth searching for first. Zero bytes are everywhere, and every false
// hit costs a check of the other fields, so take the one with the fewest.
const GroupField &anchorField(const GroupPattern &pattern) {
    auto solidBytes = [](const GroupField &field) {
        return field.value.size() - std::count(field.value.begin(), field.value.end(), 0);
    };
    return *std::max_element(
        pattern.fields.begin(), pattern.fields.end(),
        [&](const GroupField &a, const GroupField &b) { return solidBytes(a) < solidBytes(b); });
}

// matchAt against a copied chunk. Fields outside it are left for matchAt.
bool mayMatchInChunk(const MemoryChunk &chunk, int64_t baseIndex, const GroupPattern &pattern) {
    for (const auto &field : pattern.fields) {
        const int64_t at = baseIndex + field.offset;
        if (at < 0 ||
            at + static_cast<int64_t>(field.value.size()) > static_cast<int64_t>(chunk.size))
            continue;
        if (memcmp(chunk.data + at, field.value.data(), field.value.size()) != 0)
            return false;
    }
    return true;
}

} // namespace

bool GroupPattern::parse(const std::string &text, GroupPattern &out, std::string *error) {
    auto fail = [error](const std::string &message) {
        if (error)
            *error = message;
        return false;
    };

    GroupPattern pattern;
    int64_t next = 0;
    std::istringstream tokens(text);
    for (std::string token; tokens >> token;) {
        const size_t equals = token.find('=');
        if (equals == std::string::npos)
            return fail("Expected TYPE=VALUE: " + token);
        std::string tag = token.substr(0, equals);

        int64_t offset = 0;
        const size_t colon = tag.find(':');
        const bool placed = colon != std::string::npos;
        if (placed) {
            if (!parseOffset(tag.substr(0, colon), offset))
                return fail("Invalid offset: " + token);
            tag = tag.substr(colon + 1);
        }

        GroupField field;
        if (!ValueFormat::tryFromTag(tag, field.type))
            return fail("Unknown type: " + tag);
        uint8_t bytes[kMaxValueSize];
        const size_t width = ValueFormat::parse(token.substr(equals + 1), field.type, bytes);
        if (!width)
            return fail("Invalid value: " + token);
        field.value.assign(bytes, bytes + width);

        // Without an offset a field follows the previous one, on its own alignment.
        const int64_t alignment = static_cast<int64_t>(width);
        const int64_t misalignment = ((next % alignment) + alignment) % alignment;
        field.offset = placed ? offset : next + (misalignment ? alignment - misalignment : 0);
        if (field.offset > kMaxGroupOffset)
            return fail("Invalid offset: " + token);
        next = field.offset + alignment;
        pattern.fields.push_back(std::move(field));
    }
    if (pattern.fields.empty())
        return fail("Enter at least one TYPE=VALUE");
    out = std::move(pattern);
    return true;
}

std::vector<uintptr_t> GroupScanner::scan(const GroupPattern &pattern, size_t maxResults) {
    auto regions = Memory::listRegionsFiltered(RegionFilter::ReadWrite);
    regions.erase(
        std::remove_if(regions.begin(), regions.end(),
                       [](const RegionInfo &region) { return region.size > kMaxRegionSize; }),
        regions.end());
    return scan(pattern, regions, maxResults);
}

std::vector<uintptr_t> GroupScanner::scan(const GroupPattern &pattern,
                                          const std::vector<RegionInfo> &regions,
                                          size_t maxResults) {
    std::vector<uintptr_t> results;
    if (pattern.fields.empty() || !maxResults)
        return results;

    const GroupField &anchor = anchorField(pattern);
    const size_t anchorLen = anchor.value.size();
    if (!anchorLen)
        return results;

    for (const auto &region : regions) {
        if (results.size() >= maxResults)
            break;

        // Byte-by-byte anchor sweep. memcmp keeps the anchor check type-agnostic
        // so future anchor types (mixed integer/float/string) work without changes.
        Memory::forEachChunk(
            region.start, region.size, anchorLen - 1, [&](const MemoryChunk &chunk) {
                for (size_t i = 0; i < chunk.reportLimit && i + anchorLen <= chunk.size; i++) {
                    if (memcmp(chunk.data + i, anchor.value.data(), anchorLen) != 0)
                        continue;
                    // The struct base, which is `anchor.offset` before the match.
                    const int64_t baseIndex = static_cast<int64_t>(i) - anchor.offset;
                    if (!mayMatchInChunk(chunk, baseIndex, pattern))
                        continue;
                    const uintptr_t base =
                        static_cast<uintptr_t>(static_cast<int64_t>(chunk.address) + baseIndex);
                    if (matchAt(base, pattern))
                        results.push_back(base);
                    if (results.size() >= maxResults)
                        return false;
                }
                return true;
            });
    }

    return results;
}

} // namespace Shirayuki
