#include "Workers/Freeze.hpp"
#include "Access/Memory.hpp"
#include "Values/Bytes.hpp"
#include <algorithm>
#include <cstring>
#include <utility>

namespace Shirayuki {
namespace {

struct TriggeredCallback {
    std::function<void(uint64_t, uintptr_t)> callback;
    uint64_t id;
    uintptr_t address;
};

bool conditionMatches(const FreezeEntry &entry, const std::vector<uint8_t> &current) {
    // Numeric comparisons need a complete typed value on both sides.
    const size_t typeWidth = valueTypeSize(entry.type);
    const bool thresholdUsable = entry.threshold.size() >= typeWidth && current.size() >= typeWidth;

    switch (entry.condition) {
        case CompareMode::GreaterThan:
            return thresholdUsable &&
                   compareTypedBytes(current.data(), entry.threshold.data(), entry.type) > 0;
        case CompareMode::LessThan:
            return thresholdUsable &&
                   compareTypedBytes(current.data(), entry.threshold.data(), entry.type) < 0;
        case CompareMode::Unchanged:
            return current == entry.value;
        case CompareMode::Changed:
            return current != entry.value;
        case CompareMode::Exact:
        case CompareMode::Increased:
        case CompareMode::Decreased:
            // These modes have no prior sample or useful freeze threshold.
            return true;
        case CompareMode::Between:
            // An entry stores one threshold, not a range.
            return false;
    }
    return false;
}

template <typename T>
void incrementStoredValue(FreezeEntry &entry, const std::vector<uint8_t> &current) {
    T value;
    std::memcpy(&value, current.data(), sizeof(value));
    value += static_cast<T>(entry.incrementStep);
    std::memcpy(entry.value.data(), &value, sizeof(value));
}

void incrementStoredValue(FreezeEntry &entry, const std::vector<uint8_t> &current) {
    switch (current.size()) {
        case 1:
            incrementStoredValue<int8_t>(entry, current);
            break;
        case 2:
            incrementStoredValue<int16_t>(entry, current);
            break;
        case 4:
            incrementStoredValue<int32_t>(entry, current);
            break;
        case 8:
            incrementStoredValue<int64_t>(entry, current);
            break;
    }
}

// Write one entry according to its mode. Returns whether a condition triggered.
bool applyEntry(FreezeEntry &entry) {
    if (!entry.chain.empty())
        entry.address = entry.chain.resolve();
    if (!entry.address)
        return false;
    if (entry.hasCondition || entry.autoIncrement) {
        std::vector<uint8_t> current(entry.value.size());
        if (Memory::read(entry.address, current.data(), current.size()) != Status::Success)
            return false;
        if (entry.hasCondition && !conditionMatches(entry, current))
            return false;
        // A condition takes precedence: such an entry writes its fixed value.
        if (!entry.hasCondition)
            incrementStoredValue(entry, current);
    }
    Memory::write(entry.address, entry.value.data(), entry.value.size());
    return entry.hasCondition;
}

FreezeEntry makeEntry(uintptr_t address, const void *value, size_t len, ValueType type) {
    FreezeEntry entry{};
    entry.address = address;
    entry.value = copyBytes(value, len);
    entry.type = type;
    entry.active = true;
    return entry;
}

} // namespace

FreezeManager &FreezeManager::shared() {
    // Deliberately leaked. A function-local static would be destroyed via
    // atexit, and this code lives in a dylib injected into a host app: joining
    // a worker thread during process teardown is a known way to deadlock, and
    // the entries are worthless at that point anyway. Instances that tests own
    // are destroyed normally, which joins the worker.
    static FreezeManager *instance = new FreezeManager();
    return *instance;
}

uint64_t FreezeManager::append(FreezeEntry entry) {
    entry.id = m_nextId++;
    m_entries.push_back(std::move(entry));
    return m_entries.back().id;
}

FreezeEntry *FreezeManager::find(uint64_t id) {
    auto it = std::find_if(m_entries.begin(), m_entries.end(),
                           [id](const FreezeEntry &e) { return e.id == id; });
    return it == m_entries.end() ? nullptr : &*it;
}

uint64_t FreezeManager::add(uintptr_t address, const void *value, size_t len, ValueType type,
                            const std::string &label) {
    FreezeEntry entry = makeEntry(address, value, len, type);
    entry.label = label;

    std::lock_guard<std::mutex> lock(m_mutex);
    return append(std::move(entry));
}

uint64_t FreezeManager::add(FreezeEntry entry) {
    std::lock_guard<std::mutex> lock(m_mutex);
    return append(std::move(entry));
}

uint64_t FreezeManager::addConditional(uintptr_t address, const void *value, size_t len,
                                       ValueType type, CompareMode condition, const void *threshold,
                                       size_t thresholdLen,
                                       std::function<void(uint64_t, uintptr_t)> callback) {
    FreezeEntry entry = makeEntry(address, value, len, type);
    entry.hasCondition = true;
    entry.condition = condition;
    entry.threshold = copyBytes(threshold, thresholdLen);
    entry.onTriggered = std::move(callback);

    std::lock_guard<std::mutex> lock(m_mutex);
    return append(std::move(entry));
}

void FreezeManager::setCondition(uint64_t id, CompareMode condition, const void *threshold,
                                 size_t thresholdLen) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (FreezeEntry *entry = find(id)) {
        entry->hasCondition = true;
        entry->condition = condition;
        entry->threshold = copyBytes(threshold, thresholdLen);
    }
}

void FreezeManager::clearCondition(uint64_t id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (FreezeEntry *entry = find(id)) {
        entry->hasCondition = false;
        entry->threshold.clear();
    }
}

void FreezeManager::remove(uint64_t id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(),
                                   [id](const FreezeEntry &e) { return e.id == id; }),
                    m_entries.end());
}

void FreezeManager::removeAll() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_entries.clear();
}

void FreezeManager::setActive(uint64_t id, bool active) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (FreezeEntry *entry = find(id))
        entry->active = active;
}

void FreezeManager::updateValue(uint64_t id, const void *value, size_t len) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (FreezeEntry *entry = find(id))
        entry->value = copyBytes(value, len);
}

void FreezeManager::setAutoIncrement(uint64_t id, bool enabled, int64_t step) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (FreezeEntry *entry = find(id)) {
        entry->autoIncrement = enabled;
        entry->incrementStep = step;
    }
}

void FreezeManager::applyAll() {
    // Collected here and invoked after the lock is released, so a callback may
    // call back into the manager.
    std::vector<TriggeredCallback> pendingCallbacks;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto &entry : m_entries) {
            if (entry.active && applyEntry(entry) && entry.onTriggered)
                pendingCallbacks.push_back({entry.onTriggered, entry.id, entry.address});
        }
    }
    for (const auto &pending : pendingCallbacks)
        pending.callback(pending.id, pending.address);
}

std::vector<FreezeEntry> FreezeManager::entries() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_entries;
}

size_t FreezeManager::count() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_entries.size();
}

std::optional<FreezeEntry> FreezeManager::getEntry(uint64_t id) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto &entry : m_entries) {
        if (entry.id == id)
            return entry;
    }
    return std::nullopt;
}

} // namespace Shirayuki
