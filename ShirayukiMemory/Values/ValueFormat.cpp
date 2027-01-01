#include "Values/ValueFormat.hpp"
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <limits>
#include <sstream>
#include <type_traits>

namespace Shirayuki {

namespace {

// Dispatch a callable at (buf, ValueType) to the concrete T for that type.
// Centralizes the 10-case switch so each caller doesn't repeat it.
template <typename F> auto dispatchByType(ValueType type, F &&f) {
    switch (type) {
        case ValueType::Int8:
            return f((int8_t *)nullptr);
        case ValueType::UInt8:
            return f((uint8_t *)nullptr);
        case ValueType::Int16:
            return f((int16_t *)nullptr);
        case ValueType::UInt16:
            return f((uint16_t *)nullptr);
        case ValueType::Int32:
            return f((int32_t *)nullptr);
        case ValueType::UInt32:
            return f((uint32_t *)nullptr);
        case ValueType::Int64:
            return f((int64_t *)nullptr);
        case ValueType::UInt64:
            return f((uint64_t *)nullptr);
        case ValueType::Float32:
            return f((float *)nullptr);
        case ValueType::Float64:
            return f((double *)nullptr);
    }
    return f((int32_t *)nullptr);
}

// --- Type table -----------------------------------------------------------

// One row per ValueType, in enumerator order. `canonical` is the stable
// identifier written to sessions and JSON; `label` is the compact form the UI
// shows, accepted as a tag too; `alt` covers the legacy "float32"/"float64"
// spellings.
struct TypeRow {
    ValueType type;
    size_t size;
    const char *canonical;
    const char *label;
    const char *alt;
};

constexpr TypeRow kTypeRows[] = {
    {ValueType::Int8, 1, "int8", "i8", nullptr},
    {ValueType::UInt8, 1, "uint8", "u8", nullptr},
    {ValueType::Int16, 2, "int16", "i16", nullptr},
    {ValueType::UInt16, 2, "uint16", "u16", nullptr},
    {ValueType::Int32, 4, "int32", "i32", nullptr},
    {ValueType::UInt32, 4, "uint32", "u32", nullptr},
    {ValueType::Int64, 8, "int64", "i64", nullptr},
    {ValueType::UInt64, 8, "uint64", "u64", nullptr},
    {ValueType::Float32, 4, "float", "f32", "float32"},
    {ValueType::Float64, 8, "double", "f64", "float64"},
};

constexpr size_t kTypeRowCount = sizeof(kTypeRows) / sizeof(kTypeRows[0]);

// The table must stay aligned with the enum: one row per enumerator, in order,
// so index == static_cast<size_t>(type).
constexpr bool typeRowsMatchEnum() {
    for (size_t i = 0; i < kTypeRowCount; i++) {
        if (static_cast<size_t>(kTypeRows[i].type) != i || kTypeRows[i].size > kMaxValueSize)
            return false;
    }
    return kTypeRowCount == static_cast<size_t>(ValueType::Float64) + 1;
}
static_assert(typeRowsMatchEnum(), "kTypeRows must have one row per ValueType, in order");

// Null when `type` was cast from an out-of-range integer.
const TypeRow *typeRow(ValueType type) {
    const size_t i = static_cast<size_t>(type);
    return i < kTypeRowCount ? &kTypeRows[i] : nullptr;
}

std::string trimmed(const std::string &s) {
    const char *ws = " \t\r\n\f\v";
    size_t b = s.find_first_not_of(ws);
    if (b == std::string::npos)
        return {};
    size_t e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}

// --- Parsing --------------------------------------------------------------

// Parse an entire string as an integer of type T. Accepts an optional sign and
// an optional 0x/0X prefix for hexadecimal. Returns false for empty input,
// stray characters anywhere (including trailing), and out-of-range values.
//
// std::stoll/stoull silently accepted trailing garbage ("12abc" parsed as 12)
// and range-checked only against the widest type, so a value of 300 written into
// an int8 truncated to 44 instead of being refused. Never throws: input arrives
// straight from a UITextField, and an exception escaping this translation unit
// through ObjC frames calls std::terminate.
template <typename T> bool parseIntegral(const std::string &in, T &out) {
    static_assert(std::is_integral<T>::value, "parseIntegral requires an integral type");

    const std::string s = trimmed(in);
    if (s.empty())
        return false;

    size_t i = 0;
    bool negative = false;
    if (s[i] == '+' || s[i] == '-') {
        negative = (s[i] == '-');
        ++i;
    }
    if (negative && !std::is_signed<T>::value)
        return false;

    int base = 10;
    if (i + 2 <= s.size() && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
        base = 16;
        i += 2;
    }
    if (i >= s.size())
        return false;

    // from_chars rejects leading whitespace, signs and stray characters without
    // throwing, which is exactly the contract we need.
    unsigned long long magnitude = 0;
    const char *begin = s.data() + i;
    const char *end = s.data() + s.size();
    auto res = std::from_chars(begin, end, magnitude, base);
    if (res.ec != std::errc() || res.ptr != end)
        return false;

    if (negative) {
        // |min| for a signed T is max + 1, computed in unsigned arithmetic so
        // INT64_MIN does not overflow on the way.
        const unsigned long long limit =
            static_cast<unsigned long long>(std::numeric_limits<T>::max()) + 1ull;
        if (magnitude > limit)
            return false;
        out = static_cast<T>(0ull - magnitude);
        return true;
    }

    if (magnitude > static_cast<unsigned long long>(std::numeric_limits<T>::max()))
        return false;
    out = static_cast<T>(magnitude);
    return true;
}

// Parse an entire string as a floating point value. std::from_chars for
// floating point is not available across the libc++ versions this targets, so
// strtof/strtod are used with an explicit end pointer and an errno check.
template <typename T> bool parseFloating(const std::string &in, T &out) {
    static_assert(std::is_floating_point<T>::value, "parseFloating requires a float type");

    const std::string s = trimmed(in);
    if (s.empty())
        return false;

    errno = 0;
    char *endp = nullptr;
    T v;
    if constexpr (std::is_same<T, float>::value)
        v = std::strtof(s.c_str(), &endp);
    else
        v = std::strtod(s.c_str(), &endp);

    if (endp != s.c_str() + s.size())
        return false;
    if (errno == ERANGE)
        return false;

    out = v;
    return true;
}

} // namespace

size_t valueTypeSize(ValueType type) {
    const TypeRow *row = typeRow(type);
    return row ? row->size : kDefaultValueSize;
}

std::string valueTypeLabel(ValueType type) {
    const TypeRow *row = typeRow(type);
    return row ? row->label : "?";
}

namespace ValueFormat {

std::string format(const uint8_t *buf, ValueType type) {
    if (!buf)
        return {};
    return dispatchByType(type, [&](auto tag) -> std::string {
        using T = typename std::remove_pointer<decltype(tag)>::type;
        T v{};
        memcpy(&v, buf, sizeof(T));
        std::ostringstream os;
        if constexpr (std::is_floating_point<T>::value) {
            // max_digits10 is what makes parse(format(x)) == x bit-exact; fixed
            // notation at 3 or 5 decimals silently rounded the value away.
            os << std::setprecision(std::numeric_limits<T>::max_digits10) << v;
        } else if constexpr (std::is_signed<T>::value) {
            // Promote so int8_t/uint8_t print as numbers rather than characters.
            os << static_cast<long long>(v);
        } else {
            os << static_cast<unsigned long long>(v);
        }
        return os.str();
    });
}

std::string formatDisplay(const uint8_t *buf, ValueType type) {
    if (!buf)
        return {};
    return dispatchByType(type, [&](auto tag) -> std::string {
        using T = typename std::remove_pointer<decltype(tag)>::type;
        T v{};
        memcpy(&v, buf, sizeof(T));
        std::ostringstream os;
        if constexpr (std::is_same<T, float>::value) {
            // Fixed notation is easier to scan in a table cell than the
            // round-trippable form.
            os << std::fixed << std::setprecision(3) << v;
        } else if constexpr (std::is_same<T, double>::value) {
            os << std::fixed << std::setprecision(5) << v;
        } else {
            // Hex annotation for every integer type, not just Int32. Going
            // through the unsigned counterpart makes -1 read as 0xFF rather
            // than a sign-extended 0xFFFFFFFFFFFFFFFF.
            using U = typename std::make_unsigned<T>::type;
            os << format(buf, type) << " (0x" << std::hex << std::uppercase
               << static_cast<unsigned long long>(static_cast<U>(v)) << ")";
        }
        return os.str();
    });
}

size_t parse(const std::string &input, ValueType type, uint8_t buf[kMaxValueSize]) {
    if (!buf)
        return 0;
    memset(buf, 0, kMaxValueSize);

    return dispatchByType(type, [&](auto tag) -> size_t {
        using T = typename std::remove_pointer<decltype(tag)>::type;
        T v{};
        if constexpr (std::is_floating_point<T>::value) {
            if (!parseFloating<T>(input, v))
                return 0;
        } else {
            if (!parseIntegral<T>(input, v))
                return 0;
        }
        memcpy(buf, &v, sizeof(T));
        return sizeof(T);
    });
}

bool tryFromTag(const std::string &tag, ValueType &out) {
    const std::string t = trimmed(tag);
    if (t.empty())
        return false;
    for (const TypeRow &row : kTypeRows) {
        if (t == row.canonical || t == row.label || (row.alt && t == row.alt)) {
            out = row.type;
            return true;
        }
    }
    return false;
}

ValueType fromTag(const std::string &tag) {
    // Lenient by design: legacy call sites pass a tag straight from a session
    // file or a UI label and expect a usable type back.
    ValueType out = ValueType::Int32;
    tryFromTag(tag, out);
    return out;
}

std::string toTag(ValueType type) {
    // The canonical tag, not valueTypeLabel: returning the short label made
    // fromTag(toTag(t)) collapse 9 of 10 types to Int32.
    const TypeRow *row = typeRow(type);
    return row ? row->canonical : toTag(ValueType::Int32);
}

std::vector<std::string> allTags() {
    std::vector<std::string> tags;
    tags.reserve(kTypeRowCount);
    for (const TypeRow &row : kTypeRows)
        tags.push_back(row.canonical);
    return tags;
}

} // namespace ValueFormat

// Compare two typed values pointed to by a and b. Returns -1/0/1 like memcmp.
// Public entry point declared in ValueFormat.hpp.
int compareTypedBytes(const uint8_t *a, const uint8_t *b, ValueType type) {
    if (!a || !b)
        return 0;
    return dispatchByType(type, [&](auto tag) -> int {
        using T = std::remove_pointer_t<decltype(tag)>;
        T va, vb;
        memcpy(&va, a, sizeof(T));
        memcpy(&vb, b, sizeof(T));
        return (va > vb) - (va < vb);
    });
}

bool valueRangeAround(const uint8_t *center, const uint8_t *tolerance, ValueType type, uint8_t *low,
                      uint8_t *high) {
    if (!center || !tolerance || !low || !high)
        return false;
    return dispatchByType(type, [&](auto tag) -> bool {
        using T = std::remove_pointer_t<decltype(tag)>;
        using Limits = std::numeric_limits<T>;
        T middle, distance;
        memcpy(&middle, center, sizeof(T));
        memcpy(&distance, tolerance, sizeof(T));
        if (!(distance >= T(0))) // also false for NaN
            return false;
        T bottom, top;
        if constexpr (std::is_floating_point<T>::value) {
            bottom = middle - distance;
            top = middle + distance;
        } else {
            // Compare before adding: the sum may not fit in T.
            bottom = middle < Limits::min() + distance ? Limits::min()
                                                       : static_cast<T>(middle - distance);
            top = middle > Limits::max() - distance ? Limits::max()
                                                    : static_cast<T>(middle + distance);
        }
        memcpy(low, &bottom, sizeof(T));
        memcpy(high, &top, sizeof(T));
        return true;
    });
}

// Whether low <= value <= high. Not written with compareTypedBytes, which reports
// NaN as equal to everything and would put it inside every range.
static bool isBetween(const uint8_t *value, const uint8_t *low, const uint8_t *high,
                      ValueType type) {
    return dispatchByType(type, [&](auto tag) -> bool {
        using T = std::remove_pointer_t<decltype(tag)>;
        T v, bottom, top;
        memcpy(&v, value, sizeof(T));
        memcpy(&bottom, low, sizeof(T));
        memcpy(&top, high, sizeof(T));
        return v >= bottom && v <= top;
    });
}

bool matchesCompareMode(CompareMode mode, ValueType type, const uint8_t *current,
                        const uint8_t *previous, const uint8_t *target, const uint8_t *upper) {
    const bool usesTarget = mode == CompareMode::Exact || mode == CompareMode::GreaterThan ||
                            mode == CompareMode::LessThan || mode == CompareMode::Between;
    const uint8_t *reference = usesTarget ? target : previous;
    if (!current || !reference)
        return false;

    // Equality is bytewise, so an unchanged NaN counts as unchanged. Ordering has
    // to go through the type.
    switch (mode) {
        case CompareMode::Exact:
        case CompareMode::Unchanged:
            return memcmp(current, reference, valueTypeSize(type)) == 0;
        case CompareMode::Changed:
            return memcmp(current, reference, valueTypeSize(type)) != 0;
        case CompareMode::Increased:
        case CompareMode::GreaterThan:
            return compareTypedBytes(current, reference, type) > 0;
        case CompareMode::Decreased:
        case CompareMode::LessThan:
            return compareTypedBytes(current, reference, type) < 0;
        case CompareMode::Between:
            return upper && isBetween(current, reference, upper, type);
    }
    return false;
}

} // namespace Shirayuki
