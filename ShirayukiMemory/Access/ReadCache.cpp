#include "Access/ReadCache.hpp"
#include "Values/Bytes.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>

namespace Shirayuki {

uint64_t ReadCache::nowMs() {
    using namespace std::chrono;
    return static_cast<uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

Status ReadCache::read(uintptr_t address, void *out, size_t len) {
    if (!m_ttlMs)
        return Memory::read(address, out, len);

    const uint64_t now = nowMs();
    auto slot = find(address);
    if (slot != m_entries.end()) {
        const Entry &entry = slot->second;
        if (entry.bytes.size() == len && now - entry.timestampMs <= m_ttlMs) {
            memcpy(out, entry.bytes.data(), len);
            return Status::Success;
        }
    }

    // Missing, stale, or cached at a different length.
    const Status status = Memory::read(address, out, len);
    if (status == Status::Success) {
        Entry entry{copyBytes(out, len), now};
        if (slot != m_entries.end())
            slot->second = std::move(entry);
        else
            m_entries.push_back({address, std::move(entry)});
    }
    return status;
}

// Linear search is fine — Freeze/Watch have O(entries) items and each poll
// touches them all anyway.
ReadCache::Entries::iterator ReadCache::find(uintptr_t address) {
    return std::find_if(m_entries.begin(), m_entries.end(),
                        [address](const auto &slot) { return slot.first == address; });
}

void ReadCache::invalidate(uintptr_t address) {
    auto slot = find(address);
    if (slot != m_entries.end())
        m_entries.erase(slot);
}

void ReadCache::clear() {
    m_entries.clear();
}

} // namespace Shirayuki
