#include "Values/ValueQuery.hpp"

namespace Shirayuki {

ValueQuery ValueQuery::anyValue() {
    ValueQuery query;
    query.any = true;
    return query;
}

ValueQuery ValueQuery::sinceLastScan(CompareMode mode) {
    ValueQuery query;
    query.mode = mode;
    return query;
}

bool ValueQuery::parse(const std::string &text, ValueType type, ValueQuery &out) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return false;
    const std::string input = text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);

    if (input == "?") {
        out = anyValue();
        return true;
    }

    ValueQuery query;
    auto parseInto = [type](const std::string &number, auto &bytes) {
        return ValueFormat::parse(number, type, bytes.data()) != 0;
    };

    if (input[0] == '>' || input[0] == '<') {
        query.mode = input[0] == '>' ? CompareMode::GreaterThan : CompareMode::LessThan;
        if (!parseInto(input.substr(1), query.target))
            return false;
        out = query;
        return true;
    }

    const size_t range = input.find("..");
    if (range != std::string::npos) {
        query.mode = CompareMode::Between;
        if (!parseInto(input.substr(0, range), query.target) ||
            !parseInto(input.substr(range + 2), query.upper) ||
            compareTypedBytes(query.target.data(), query.upper.data(), type) > 0)
            return false;
        out = query;
        return true;
    }

    for (const std::string separator : {"~", "\xC2\xB1"}) { // the second is "±"
        const size_t at = input.find(separator);
        if (at == std::string::npos)
            continue;
        std::array<uint8_t, kMaxValueSize> center{}, tolerance{};
        query.mode = CompareMode::Between;
        if (!parseInto(input.substr(0, at), center) ||
            !parseInto(input.substr(at + separator.size()), tolerance) ||
            !valueRangeAround(center.data(), tolerance.data(), type, query.target.data(),
                              query.upper.data()))
            return false;
        out = query;
        return true;
    }

    if (!parseInto(input, query.target))
        return false;
    out = query;
    return true;
}

} // namespace Shirayuki
