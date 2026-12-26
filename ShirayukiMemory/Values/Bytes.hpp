#ifndef SHIRAYUKI_BYTES_HPP
#define SHIRAYUKI_BYTES_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Shirayuki {

/// Copy `len` raw bytes into a vector. Empty when `data` is null.
inline std::vector<uint8_t> copyBytes(const void *data, size_t len) {
    if (!data)
        return {};
    const uint8_t *bytes = static_cast<const uint8_t *>(data);
    return std::vector<uint8_t>(bytes, bytes + len);
}

} // namespace Shirayuki

#endif // SHIRAYUKI_BYTES_HPP
