#include "Process/PointerChain.hpp"
#include "Access/Memory.hpp"
#include "Process/Image.hpp"
#include <sstream>

namespace Shirayuki {

PointerChain PointerChain::forAddress(uintptr_t address) {
    const ImageInfo image = Image::containing(address);
    if (!image.isValid())
        return {};
    return {image.name, address - image.base, {}};
}

uintptr_t PointerChain::resolve() const {
    ImageInfo img = Image::find(moduleName);
    if (!img.isValid())
        return 0;

    uintptr_t current = img.base + moduleOffset;

    for (auto off : offsets) {
        uintptr_t ptr = 0;
        if (Memory::read(current, &ptr, sizeof(ptr)) != Status::Success)
            return 0;
        if (ptr == 0)
            return 0;
        current = ptr + off;
    }

    return current;
}

std::string PointerChain::toString() const {
    std::ostringstream ss;
    // Extract short module name
    size_t lastSlash = moduleName.rfind('/');
    std::string shortName =
        (lastSlash != std::string::npos) ? moduleName.substr(lastSlash + 1) : moduleName;

    ss << shortName << "+0x" << std::hex << moduleOffset;
    for (auto off : offsets) {
        ss << " -> [";
        if (off >= 0)
            ss << "+0x" << std::hex << off;
        else
            ss << "-0x" << std::hex << (-off);
        ss << "]";
    }
    return ss.str();
}

} // namespace Shirayuki
