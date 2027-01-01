#ifndef SHIRAYUKI_POINTER_CHAIN_HPP
#define SHIRAYUKI_POINTER_CHAIN_HPP

#include <cstdint>
#include <deque>
#include <string>

namespace Shirayuki {

// An address that survives a relaunch: an offset into a loaded image, followed by
// any number of pointers to dereference. Without offsets it names a fixed place in
// the image, such as an instruction or a global.
struct PointerChain {
    std::string moduleName;      // module containing the base address
    uintptr_t moduleOffset = 0;  // offset within the module (ASLR-independent)
    std::deque<int64_t> offsets; // chain of dereference offsets

    // The chain naming `address` inside the image that contains it. Empty when no
    // image does, which is the case for the heap and the stack.
    static PointerChain forAddress(uintptr_t address);

    bool empty() const {
        return moduleName.empty();
    }

    // Resolve the chain at runtime (returns 0 on failure)
    uintptr_t resolve() const;

    // Serialize to string representation
    std::string toString() const;
};

} // namespace Shirayuki

#endif // SHIRAYUKI_POINTER_CHAIN_HPP
