#pragma once
#include <cstddef>
#include <cstdint>

namespace Shirayuki {

static constexpr size_t kMBytes = 1024 * 1024;

// --- Value types ---

// Widest ValueType in bytes. Every staging buffer for a single scanned value is
// sized to this. Previously spelled as a bare 8 in roughly a dozen places.
static constexpr size_t kMaxValueSize = 8;

// Byte width assumed when a type tag cannot be resolved.
static constexpr size_t kDefaultValueSize = 4;

// --- Scanning ---

// Results shown in the search list, and the most a pattern, text or group search
// returns. Numeric scans keep every candidate (see kMaxCandidateMemory) and only
// list this many.
static constexpr size_t kMaxScanResults = 2000;

// Memory a CandidateSet may use. It lives inside the host app, so the budget is
// also capped to a fraction of what iOS still allows the process.
static constexpr size_t kMaxCandidateMemory = 256 * kMBytes;
static constexpr size_t kCandidateMemoryShare = 4; // at most 1/4 of what is left

// Below this many candidates in a block, narrowing reads them one by one instead
// of copying the whole block.
static constexpr size_t kCandidateBlockReadThreshold = 32;

// Largest distance from a struct's base to a field in a group search.
static constexpr int64_t kMaxGroupOffset = 64 * 1024;

// Maximum memory region size to scan (100 MB)
static constexpr size_t kMaxRegionSize = 100 * kMBytes;

// Chunk size used when copying target memory before scanning or walking it.
// Scanning a copy rather than dereferencing the region directly keeps a
// concurrent free()/munmap() in the host app from faulting the whole process.
static constexpr size_t kScanChunkSize = 1 * kMBytes;

// Maximum raw pointer-to results per findPointersTo call
static constexpr size_t kPointerScanMaxRawResults = 10000;

// Heuristic upper bound of a Mach-O image's contiguous VM range.
// Larger than any single iOS binary observed in practice (main app ~50–200 MB
// including __TEXT+__DATA+__LINKEDIT). Kept as 256 MB to give headroom for
// unusually large binaries without letting the pointer scan wander into
// unrelated adjacent regions.
static constexpr uintptr_t kModuleMaxSize = 256 * kMBytes;

// Deepest pointer chain a user may ask for. Each level rescans all memory.
static constexpr unsigned kPointerScanMaxDepth = 16;

// Upper bound on a single Hex::dump request, so a bad length cannot turn into an
// unbounded allocation.
static constexpr size_t kMaxHexDumpLength = 64 * 1024;

// Bytes per line in hex dumps.
static constexpr size_t kHexDumpBytesPerLine = 16;

// Dump tab: default and largest byte count, and default instruction count.
static constexpr size_t kDefaultDumpLength = 64;
static constexpr size_t kMaxDumpLength = 4096;
static constexpr size_t kDefaultDisasmCount = 16;

// Browse tab: default and largest byte count of one page.
static constexpr size_t kDefaultBrowseLength = 1024;
static constexpr size_t kMaxBrowseLength = 64 * 1024;

// Queries remembered by the search tab.
static constexpr size_t kMaxSearchHistory = 20;

// Maximum compiled-regex cache entries before the cache is cleared. Every
// keystroke in the search field compiles a new pattern.
static constexpr size_t kMaxRegexCacheEntries = 32;

// --- Background worker intervals (milliseconds) ---

static constexpr unsigned kFreezeIntervalMs = 16;
static constexpr unsigned kWatchIntervalMs = 100;

// Clamp for caller-supplied worker intervals: 0 would spin, and an unbounded
// value would stall shutdown.
static constexpr unsigned kMinWorkerIntervalMs = 1;
static constexpr unsigned kMaxWorkerIntervalMs = 5000;

// --- Access tracing ---

// How often the tracer looks for new threads to put the watchpoint on, and how
// long it waits for exceptions still in flight when it stops (milliseconds).
static constexpr unsigned kTraceRearmIntervalMs = 100;
static constexpr unsigned kTraceDrainMs = 50;

// Distinct instructions remembered by one trace.
static constexpr size_t kMaxTraceHits = 256;

// --- Speedhack ---

static constexpr double kMinSpeedScale = 0.05;
static constexpr double kMaxSpeedScale = 100.0;

} // namespace Shirayuki
