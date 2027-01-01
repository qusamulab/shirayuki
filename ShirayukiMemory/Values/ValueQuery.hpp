#ifndef SHIRAYUKI_VALUE_QUERY_HPP
#define SHIRAYUKI_VALUE_QUERY_HPP

#include "Values/ValueFormat.hpp"
#include <array>
#include <string>

namespace Shirayuki {

// What a scan or a narrowing pass keeps.
struct ValueQuery {
    bool any = false; // every value, for a scan with an unknown initial value
    CompareMode mode = CompareMode::Exact;
    std::array<uint8_t, kMaxValueSize> target{}; // lower bound for Between
    std::array<uint8_t, kMaxValueSize> upper{};  // Between only

    static ValueQuery anyValue();
    // Compare against the previous scan: Changed, Unchanged, Increased, Decreased.
    static ValueQuery sinceLastScan(CompareMode mode);

    // Parse what the user typed:
    //   100       exactly 100          >100  <100   above, below
    //   10..20    from 10 to 20        100~5 100±5  within 5 of 100
    //   ?         any value
    // Returns false, leaving `out` alone, for anything else. Each number follows
    // the rules of ValueFormat::parse.
    static bool parse(const std::string &text, ValueType type, ValueQuery &out);

    // `previous` may be null on a first scan; modes that need it then never match.
    bool matches(ValueType type, const uint8_t *current, const uint8_t *previous) const {
        return any ||
               matchesCompareMode(mode, type, current, previous, target.data(), upper.data());
    }
};

} // namespace Shirayuki

#endif // SHIRAYUKI_VALUE_QUERY_HPP
