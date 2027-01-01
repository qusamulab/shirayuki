#ifndef SHIRAYUKI_FREEZE_HPP
#define SHIRAYUKI_FREEZE_HPP

#include "Process/PointerChain.hpp"
#include "Values/ValueFormat.hpp"
#include "Workers/PollingWorker.hpp"
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace Shirayuki {

struct FreezeEntry {
    uint64_t id;
    uintptr_t address;
    // When set, resolved again on every pass: `address` is then where the chain
    // led last, or 0 while it leads nowhere, and nothing is written.
    PointerChain chain;
    std::vector<uint8_t> value;
    ValueType type;
    std::string label;
    bool active;

    // Conditional freeze
    bool hasCondition = false;
    CompareMode condition = CompareMode::Exact;
    std::vector<uint8_t> threshold;
    std::function<void(uint64_t id, uintptr_t addr)> onTriggered;

    // Auto-increment: each tick adds incrementStep to the current memory value
    bool autoIncrement = false;
    int64_t incrementStep = 1;
};

class FreezeManager {
  public:
    /// App-wide instance. Deliberately never destroyed — see Freeze.cpp.
    static FreezeManager &shared();

    /// Constructible directly so tests can own an instance with a known, empty
    /// state instead of mutating the process-wide one.
    FreezeManager() = default;

    FreezeManager(const FreezeManager &) = delete;
    FreezeManager &operator=(const FreezeManager &) = delete;

    // Add a freeze entry (returns ID)
    uint64_t add(uintptr_t address, const void *value, size_t len,
                 ValueType type = ValueType::Int32, const std::string &label = "");

    // Typed freeze
    template <typename T>
    uint64_t addValue(uintptr_t address, T value, const std::string &label = "") {
        return add(address, &value, sizeof(T), valueTypeOf<T>(), label);
    }

    // Conditional freeze: write only when condition is met
    uint64_t addConditional(uintptr_t address, const void *value, size_t len, ValueType type,
                            CompareMode condition, const void *threshold, size_t thresholdLen,
                            std::function<void(uint64_t, uintptr_t)> callback = nullptr);

    // Add a prepared entry, such as one from a session. Its ID is assigned here.
    uint64_t add(FreezeEntry entry);

    // Write only while the value in memory satisfies `condition` against
    // `threshold`, or always again after clearCondition.
    void setCondition(uint64_t id, CompareMode condition, const void *threshold,
                      size_t thresholdLen);
    void clearCondition(uint64_t id);

    // Remove by ID
    void remove(uint64_t id);
    void removeAll();

    // Pause/resume a single entry
    void setActive(uint64_t id, bool active);

    // Update value for existing entry
    void updateValue(uint64_t id, const void *value, size_t len);

    // Enable auto-increment on an entry
    void setAutoIncrement(uint64_t id, bool enabled, int64_t step = 1);

    // Start/stop the freeze loop and set its interval. See PollingWorker.
    void start(uint32_t intervalMs = kFreezeIntervalMs) {
        m_worker.start(intervalMs);
    }
    void stop() {
        m_worker.stop();
    }
    bool isRunning() const {
        return m_worker.isRunning();
    }
    void setInterval(uint32_t ms) {
        m_worker.setInterval(ms);
    }
    uint32_t interval() const {
        return m_worker.interval();
    }

    // Get all entries (thread-safe copy)
    std::vector<FreezeEntry> entries() const;
    size_t count() const;

    // Get single entry by value (thread-safe copy)
    std::optional<FreezeEntry> getEntry(uint64_t id) const;

  private:
    // One pass over the entries, on the worker thread.
    void applyAll();

    // The two below require m_mutex to be held.
    uint64_t append(FreezeEntry entry);
    FreezeEntry *find(uint64_t id);

    mutable std::mutex m_mutex;
    std::vector<FreezeEntry> m_entries;
    uint64_t m_nextId = 1;

    // Last, so it is joined before the members above are destroyed.
    PollingWorker m_worker{kFreezeIntervalMs, [this] { applyAll(); }};
};

} // namespace Shirayuki

#endif // SHIRAYUKI_FREEZE_HPP
