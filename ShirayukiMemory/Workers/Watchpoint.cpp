#include "Workers/Watchpoint.hpp"
#include "Access/Memory.hpp"
#include "Values/Bytes.hpp"
#include <algorithm>
#include <utility>

namespace Shirayuki {
namespace {

// Whether the trigger condition holds for this entry's current bytes. Without a
// threshold, the previous value stands in for it.
bool triggerMatches(const WatchEntry &entry) {
    const uint8_t *previous = entry.previousValue.data();
    const uint8_t *target = previous;
    if (!entry.threshold.empty()) {
        const bool complete = entry.threshold.size() >= valueTypeSize(entry.type);
        target = complete ? entry.threshold.data() : nullptr;
    }
    return matchesCompareMode(entry.condition, entry.type, entry.currentValue.data(), previous,
                              target);
}

// Re-read the watched address and update the change statistics.
bool refresh(WatchEntry &entry) {
    if (!entry.chain.empty())
        entry.address = entry.chain.resolve();
    std::vector<uint8_t> latest(valueTypeSize(entry.type));
    if (Memory::read(entry.address, latest.data(), latest.size()) != Status::Success)
        return false;

    entry.previousValue = std::exchange(entry.currentValue, std::move(latest));
    entry.hasChanged = entry.currentValue != entry.previousValue;
    if (entry.hasChanged) {
        entry.changeCount++;
        entry.lastChangeTime = std::chrono::steady_clock::now();
    }
    return true;
}

} // namespace

WatchManager &WatchManager::shared() {
    // Deliberately leaked. A function-local static would be destroyed via
    // atexit, and this code lives in a dylib injected into a host app: joining
    // a worker thread during process teardown is a known way to deadlock, and
    // the entries are worthless at that point anyway. Instances that tests own
    // are destroyed normally, which joins the worker.
    static WatchManager *instance = new WatchManager();
    return *instance;
}

WatchEntry *WatchManager::find(uint64_t id) {
    auto it = std::find_if(m_entries.begin(), m_entries.end(),
                           [id](const WatchEntry &e) { return e.id == id; });
    return it == m_entries.end() ? nullptr : &*it;
}

uint64_t WatchManager::add(uintptr_t address, ValueType type, const std::string &label) {
    WatchEntry entry{};
    entry.address = address;
    entry.type = type;
    entry.label = label;
    return append(std::move(entry));
}

uint64_t WatchManager::add(const PointerChain &chain, ValueType type, const std::string &label) {
    WatchEntry entry{};
    entry.chain = chain;
    entry.address = chain.resolve();
    entry.type = type;
    entry.label = label;
    return append(std::move(entry));
}

uint64_t WatchManager::append(WatchEntry entry) {
    const size_t size = valueTypeSize(entry.type);
    entry.active = true;
    entry.currentValue.resize(size, 0);
    entry.lastChangeTime = std::chrono::steady_clock::now();

    // Read initial value
    Memory::read(entry.address, entry.currentValue.data(), size);
    entry.previousValue = entry.currentValue;

    std::lock_guard<std::mutex> lock(m_mutex);
    entry.id = m_nextId++;
    m_entries.push_back(std::move(entry));
    return m_entries.back().id;
}

void WatchManager::remove(uint64_t id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(),
                                   [id](const WatchEntry &e) { return e.id == id; }),
                    m_entries.end());
}

void WatchManager::removeAll() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_entries.clear();
}

void WatchManager::setTrigger(uint64_t id, CompareMode condition, const void *threshold,
                              size_t thresholdLen, bool oneShot,
                              std::function<void(const WatchEntry &)> callback) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (WatchEntry *entry = find(id)) {
        entry->hasTrigger = true;
        entry->condition = condition;
        entry->oneShot = oneShot;
        entry->onTriggered = std::move(callback);
        entry->threshold = copyBytes(threshold, thresholdLen);
    }
}

void WatchManager::clearTrigger(uint64_t id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (WatchEntry *entry = find(id)) {
        entry->hasTrigger = false;
        entry->threshold.clear();
        entry->onTriggered = nullptr;
    }
}

void WatchManager::setActive(uint64_t id, bool active) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (WatchEntry *entry = find(id))
        entry->active = active;
}

void WatchManager::setCallback(WatchCallback callback) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_callback = std::move(callback);
}

void WatchManager::pollAll() {
    // (callback, entry copy) pairs, invoked after the lock is released so a
    // callback may call back into the manager. Changes are reported first.
    std::vector<std::pair<WatchCallback, WatchEntry>> changes;
    std::vector<std::pair<WatchCallback, WatchEntry>> triggers;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto &entry : m_entries) {
            if (!entry.active || !refresh(entry))
                continue;

            if (entry.hasChanged && m_callback)
                changes.push_back({m_callback, entry});

            if (entry.hasTrigger && entry.onTriggered && triggerMatches(entry)) {
                entry.triggerCount++;
                triggers.push_back({entry.onTriggered, entry});
                if (entry.oneShot) {
                    entry.hasTrigger = false;
                    entry.onTriggered = nullptr;
                }
            }
        }
    }
    for (const auto &[callback, entry] : changes)
        callback(entry);
    for (const auto &[callback, entry] : triggers)
        callback(entry);
}

std::vector<WatchEntry> WatchManager::entries() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_entries;
}

size_t WatchManager::count() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_entries.size();
}

} // namespace Shirayuki
