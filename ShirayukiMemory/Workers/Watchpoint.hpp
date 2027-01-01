#ifndef SHIRAYUKI_WATCHPOINT_HPP
#define SHIRAYUKI_WATCHPOINT_HPP

#include "Process/PointerChain.hpp"
#include "Values/ValueFormat.hpp"
#include "Workers/PollingWorker.hpp"
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace Shirayuki {

struct WatchEntry {
    uint64_t id;
    uintptr_t address;
    // When set, resolved again on every poll: `address` is then where the chain
    // led last, or 0 while it leads nowhere.
    PointerChain chain;
    ValueType type;
    std::string label;
    bool active;

    // Current and previous values
    std::vector<uint8_t> currentValue;
    std::vector<uint8_t> previousValue;
    bool hasChanged = false;

    // Stats
    uint64_t changeCount = 0;
    std::chrono::steady_clock::time_point lastChangeTime;

    // --- Conditional trigger ---
    // When `hasTrigger` is true, the watch loop evaluates `condition` against
    // (currentValue, threshold) each tick. If it matches, `onTriggered` fires
    // (executed outside the manager lock). Set `oneShot` to auto-disable after
    // the first firing.
    bool hasTrigger = false;
    uint64_t triggerCount = 0;
    CompareMode condition = CompareMode::Exact;
    std::vector<uint8_t> threshold;
    bool oneShot = false;
    std::function<void(const WatchEntry &)> onTriggered;
};

// Callback when a watch value changes
using WatchCallback = std::function<void(const WatchEntry &entry)>;

class WatchManager {
  public:
    /// App-wide instance. Deliberately never destroyed — see Watchpoint.cpp.
    static WatchManager &shared();

    /// Constructible directly so tests can own an instance with a known, empty
    /// state instead of mutating the process-wide one.
    WatchManager() = default;

    WatchManager(const WatchManager &) = delete;
    WatchManager &operator=(const WatchManager &) = delete;

    // Add a watchpoint
    uint64_t add(uintptr_t address, ValueType type, const std::string &label = "");
    // Watch whatever address the chain leads to at each poll.
    uint64_t add(const PointerChain &chain, ValueType type, const std::string &label = "");

    // Attach a conditional trigger to an existing watchpoint. Passing `threshold=nullptr`
    // with a compare mode of Changed/Unchanged uses the previousValue as the reference.
    void setTrigger(uint64_t id, CompareMode condition, const void *threshold, size_t thresholdLen,
                    bool oneShot, std::function<void(const WatchEntry &)> callback);
    void clearTrigger(uint64_t id);

    // Remove
    void remove(uint64_t id);
    void removeAll();

    // Pause/resume
    void setActive(uint64_t id, bool active);

    // Set change callback
    void setCallback(WatchCallback callback);

    // Start/stop polling and set its interval. stop() does not wait out the
    // interval, so the main thread can call it. See PollingWorker.
    void start(uint32_t intervalMs = kWatchIntervalMs) {
        m_worker.start(intervalMs);
    }
    void stop() {
        m_worker.stop();
    }
    bool isRunning() const {
        return m_worker.isRunning();
    }

    // Get entries
    std::vector<WatchEntry> entries() const;
    size_t count() const;

    // Read current value as string for display
    static std::string formatValue(const WatchEntry &entry) {
        return ValueFormat::format(entry.currentValue.data(), entry.type);
    }

  private:
    // One pass over the entries, on the worker thread.
    void pollAll();

    uint64_t append(WatchEntry entry);

    // Requires m_mutex to be held.
    WatchEntry *find(uint64_t id);

    mutable std::mutex m_mutex;
    std::vector<WatchEntry> m_entries;
    uint64_t m_nextId = 1;
    WatchCallback m_callback;

    // Last, so it is joined before the members above are destroyed.
    PollingWorker m_worker{kWatchIntervalMs, [this] { pollAll(); }};
};

} // namespace Shirayuki

#endif // SHIRAYUKI_WATCHPOINT_HPP
