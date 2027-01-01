#ifndef SHIRAYUKI_CANDIDATE_SET_HPP
#define SHIRAYUKI_CANDIDATE_SET_HPP

#include "ShirayukiConfig.hpp"
#include "Values/ValueQuery.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace Shirayuki {

/// The addresses a numeric search is still considering, each with the value it had
/// at the last scan.
///
/// A list of Scanner::Candidate costs about 50 bytes per address, so it had to be
/// cut off after a few thousand, and the address being looked for was usually
/// beyond the cut. This keeps one block per scanned chunk. A block with many
/// candidates stores the chunk and a bitmap, and one with few stores the slot
/// numbers and values, whichever is smaller.
///
/// Not thread-safe: one thread at a time may use an instance.
class CandidateSet {
  public:
    explicit CandidateSet(ValueType type, size_t maxMemory = defaultMemoryBudget());

    /// kMaxCandidateMemory, or less when the process is close to its limit.
    static size_t defaultMemoryBudget();

    /// Add every slot in [start, start+len) that matches. Slots are aligned to the
    /// value's width, relative to `start`.
    void scan(uintptr_t start, size_t len, const ValueQuery &query);

    /// Drop candidates that no longer match or can no longer be read, and remember
    /// the current value of the rest.
    void narrow(const ValueQuery &query);

    ValueType type() const {
        return m_type;
    }
    size_t size() const {
        return m_count;
    }
    /// Whether the memory budget ran out, leaving part of the range unscanned.
    bool isTruncated() const {
        return m_truncated;
    }
    size_t memoryUsage() const {
        return m_memory;
    }

    /// The lowest `limit` addresses in scan order.
    std::vector<uintptr_t> addresses(size_t limit) const;

  private:
    struct Block {
        uintptr_t address = 0;
        uint32_t slots = 0;
        uint32_t count = 0;
        // Dense: one bit per slot, and `values` holds every slot.
        // Sparse: `bits` is empty, `indices` lists the slots and `values` is packed.
        std::vector<uint64_t> bits;
        std::vector<uint32_t> indices;
        std::vector<uint8_t> values;

        size_t memoryUsage() const;
    };

    // Matching slots of one block, before choosing how to store them.
    struct Matches {
        std::vector<uint32_t> indices;
        std::vector<uint8_t> values;
        void clear() {
            indices.clear();
            values.clear();
        }
        void add(uint32_t index, const uint8_t *value, size_t width) {
            indices.push_back(index);
            values.insert(values.end(), value, value + width);
        }
    };

    Block makeBlock(uintptr_t address, uint32_t slots, const Matches &matches) const;
    template <typename F> void forEachSlot(const Block &block, F &&onSlot) const;

    ValueType m_type;
    size_t m_width;
    size_t m_maxMemory;
    size_t m_memory = 0;
    size_t m_count = 0;
    bool m_truncated = false;
    std::vector<Block> m_blocks;
};

} // namespace Shirayuki

#endif // SHIRAYUKI_CANDIDATE_SET_HPP
