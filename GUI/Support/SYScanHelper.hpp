#pragma once
#include <cstddef>
#include <cstdint>
#ifdef __cplusplus
#include "Scan/ScanScope.hpp"
#include <string>
#include <vector>
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Scan a single memory region. Returns a heap-allocated array of matching addresses
// (caller must call SYScanFreeResults).
// *outCount = number of addresses found.
// *outValSize = byte width of the matched type (0 for pattern/regex/string).
uintptr_t *SYScanRegion(uintptr_t start, size_t len, const char *type, const char *input,
                        size_t *outCount, size_t *outValSize);

// Free results array returned by SYScan*.
void SYScanFreeResults(uintptr_t *results);

// Read `valSize` bytes from `addr` into `buf` (up to 8 bytes). Returns 1 on success.
int SYMemRead(uintptr_t addr, unsigned char *buf, size_t valSize);

#ifdef __cplusplus
} // extern "C"

// RAII wrapper for scan results — ensures SYScanFreeResults is always called.
// Usage:
//   ScanResults r;
//   r.data = SYScanRegion(..., &r.count, &r.valSize);
struct ScanResults {
    uintptr_t *data = nullptr;
    size_t count = 0;
    size_t valSize = 4;

    ScanResults() = default;
    ~ScanResults() {
        SYScanFreeResults(data);
    }
    ScanResults(const ScanResults &) = delete;
    ScanResults &operator=(const ScanResults &) = delete;
};

// Search `scope` for a hex pattern, text or regex, stopping at `maxResults`.
std::vector<uintptr_t> SYScanScope(const Shirayuki::ScanScope &scope, const std::string &type,
                                   const std::string &input, size_t maxResults);

#endif // __cplusplus
