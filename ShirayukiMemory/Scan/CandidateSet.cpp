#include "Scan/CandidateSet.hpp"
#include "Access/Memory.hpp"
#include <TargetConditionals.h>
#include <algorithm>
#include <cstring>
#if TARGET_OS_IPHONE
#include <os/proc.h>
#endif

namespace Shirayuki {

// Chunks start on a slot boundary for every width, so no value straddles two.
static_assert(kScanChunkSize % kMaxValueSize == 0, "a chunk must hold whole values");

CandidateSet::CandidateSet(ValueType type, size_t maxMemory)
    : m_type(type), m_width(valueTypeSize(type)), m_maxMemory(maxMemory) {
}

size_t CandidateSet::defaultMemoryBudget() {
#if TARGET_OS_IPHONE
    // 0 means the process has no limit, as in the simulator, not that none is left.
    const size_t available = os_proc_available_memory();
    return available ? std::min(kMaxCandidateMemory, available / kCandidateMemoryShare)
                     : kMaxCandidateMemory;
#else
    return kMaxCandidateMemory;
#endif
}

size_t CandidateSet::Block::memoryUsage() const {
    return sizeof(Block) + bits.size() * sizeof(uint64_t) + indices.size() * sizeof(uint32_t) +
           values.size();
}

CandidateSet::Block CandidateSet::makeBlock(uintptr_t address, uint32_t slots,
                                            const Matches &matches) const {
    Block block;
    block.address = address;
    block.slots = slots;
    block.count = static_cast<uint32_t>(matches.indices.size());

    const size_t words = (slots + 63) / 64;
    const size_t denseSize = words * sizeof(uint64_t) + slots * m_width;
    const size_t sparseSize = matches.indices.size() * (sizeof(uint32_t) + m_width);
    if (sparseSize <= denseSize) {
        // Copied, not moved: the scratch buffers keep their capacity for the next
        // block, and the copy has none to spare.
        block.indices = matches.indices;
        block.values = matches.values;
        return block;
    }

    block.bits.resize(words);
    block.values.resize(slots * m_width);
    const uint8_t *value = matches.values.data();
    for (uint32_t index : matches.indices) {
        block.bits[index / 64] |= 1ull << (index % 64);
        memcpy(block.values.data() + index * m_width, value, m_width);
        value += m_width;
    }
    return block;
}

// Call `onSlot(index, value)` for every candidate, until it returns false.
template <typename F> void CandidateSet::forEachSlot(const Block &block, F &&onSlot) const {
    if (block.bits.empty()) {
        for (size_t i = 0; i < block.indices.size(); i++) {
            if (!onSlot(block.indices[i], block.values.data() + i * m_width))
                return;
        }
        return;
    }
    for (size_t word = 0; word < block.bits.size(); word++) {
        for (uint64_t bits = block.bits[word]; bits; bits &= bits - 1) {
            const auto index = static_cast<uint32_t>(word * 64 + __builtin_ctzll(bits));
            if (!onSlot(index, block.values.data() + index * m_width))
                return;
        }
    }
}

void CandidateSet::scan(uintptr_t start, size_t len, const ValueQuery &query) {
    if (m_truncated)
        return;
    Matches matches;
    Memory::forEachChunk(start, len, 0, [&](const MemoryChunk &chunk) {
        if (m_memory >= m_maxMemory) {
            m_truncated = true;
            return false;
        }
        matches.clear();
        const auto slots = static_cast<uint32_t>(chunk.size / m_width);
        for (uint32_t i = 0; i < slots; i++) {
            const uint8_t *value = chunk.data + i * m_width;
            if (query.matches(m_type, value, nullptr))
                matches.add(i, value, m_width);
        }
        if (!matches.indices.empty()) {
            m_blocks.push_back(makeBlock(chunk.address, slots, matches));
            m_memory += m_blocks.back().memoryUsage();
            m_count += m_blocks.back().count;
        }
        return true;
    });
}

void CandidateSet::narrow(const ValueQuery &query) {
    Matches matches;
    std::vector<uint8_t> chunk;
    m_memory = 0;
    m_count = 0;

    size_t kept = 0;
    for (Block &block : m_blocks) {
        matches.clear();
        bool haveChunk = false;
        if (block.count >= kCandidateBlockReadThreshold) {
            chunk.resize(block.slots * m_width);
            haveChunk = Memory::read(block.address, chunk.data(), chunk.size()) == Status::Success;
        }
        // One unmapped page fails the read of the whole chunk. Candidates on its
        // other pages are still good, so then read them one at a time.
        forEachSlot(block, [&](uint32_t index, const uint8_t *previous) {
            uint8_t single[kMaxValueSize];
            const uint8_t *current = chunk.data() + index * m_width;
            if (!haveChunk) {
                if (Memory::read(block.address + index * m_width, single, m_width) !=
                    Status::Success)
                    return true;
                current = single;
            }
            if (query.matches(m_type, current, previous))
                matches.add(index, current, m_width);
            return true;
        });
        if (matches.indices.empty())
            continue;
        Block narrowed = makeBlock(block.address, block.slots, matches);
        m_memory += narrowed.memoryUsage();
        m_count += narrowed.count;
        m_blocks[kept++] = std::move(narrowed);
    }
    m_blocks.resize(kept);
}

std::vector<uintptr_t> CandidateSet::addresses(size_t limit) const {
    std::vector<uintptr_t> out;
    out.reserve(std::min(limit, m_count));
    for (const Block &block : m_blocks) {
        if (out.size() >= limit)
            break;
        forEachSlot(block, [&](uint32_t index, const uint8_t *) {
            out.push_back(block.address + index * m_width);
            return out.size() < limit;
        });
    }
    return out;
}

} // namespace Shirayuki
