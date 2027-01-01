#ifndef SHIRAYUKI_GROUP_SCAN_HPP
#define SHIRAYUKI_GROUP_SCAN_HPP

#include "Access/Memory.hpp"
#include "Values/ValueFormat.hpp"
#include <string>
#include <vector>

namespace Shirayuki {

// A single field inside a struct being scanned for.
struct GroupField {
    int64_t offset; // signed offset from the struct base
    ValueType type;
    std::vector<uint8_t> value; // exact bytes to match
};

// A description of the whole struct: list of fields to match together.
struct GroupPattern {
    std::vector<GroupField> fields;
    size_t maxSpan() const {
        int64_t lo = 0, hi = 0;
        for (auto &f : fields) {
            if (f.offset < lo)
                lo = f.offset;
            int64_t end = f.offset + (int64_t)valueTypeSize(f.type);
            if (end > hi)
                hi = end;
        }
        return static_cast<size_t>(hi - lo);
    }

    // Parse fields separated by spaces, each `[OFFSET:]TYPE=VALUE`:
    //   i32=100 i32=50 f32=1.5      three members in a row, aligned as in C
    //   i32=100 0x20:i32=50         the second one 0x20 bytes after the base
    // Returns false and sets `error` for malformed input.
    static bool parse(const std::string &text, GroupPattern &out, std::string *error = nullptr);
};

// Group / structure scan — finds base addresses `A` such that every field
// in `pattern` matches when read from `A + field.offset`.
namespace GroupScanner {
// Search the given regions, or all writable memory.
std::vector<uintptr_t> scan(const GroupPattern &pattern, const std::vector<RegionInfo> &regions,
                            size_t maxResults);
std::vector<uintptr_t> scan(const GroupPattern &pattern, size_t maxResults);

// Verify that a specific candidate address satisfies the pattern (all fields match).
bool matchAt(uintptr_t base, const GroupPattern &pattern);
} // namespace GroupScanner

} // namespace Shirayuki

#endif // SHIRAYUKI_GROUP_SCAN_HPP
