#ifndef SHIRAYUKI_IMAGE_HPP
#define SHIRAYUKI_IMAGE_HPP

#include "Access/Memory.hpp"
#include "ShirayukiConfig.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace Shirayuki {

// --- Image info (loaded binary) ---
struct ImageInfo {
    std::string name;
    uintptr_t base = 0;
    intptr_t slide = 0;

    bool isValid() const {
        return base != 0;
    }

    // Whether `address` falls in the window an image plausibly occupies. A
    // heuristic: see kModuleMaxSize.
    bool mayContain(uintptr_t address) const {
        return isValid() && address >= base && address - base < kModuleMaxSize;
    }
};
// --- Image / module utilities ---
namespace Image {
// The image with this path, else the one with this file name, else the first whose
// path contains `imageName`. Matching the file name of a full path matters because
// an app's container moves when it is updated, and saved paths go stale.
ImageInfo find(const std::string &imageName);
ImageInfo getBase();
std::vector<ImageInfo> listAll();

// The app's own code: the main executable and the images inside its bundle.
std::vector<ImageInfo> listBundled();

// Mapped segments with their exact bounds, labelled with the segment name. Leaves
// out __LINKEDIT, which holds no program data and is shared between system images.
std::vector<RegionInfo> segments(const ImageInfo &img);

// The image with a segment covering `address`, or an invalid one.
ImageInfo containing(uintptr_t address);
uintptr_t absoluteAddress(const ImageInfo &img, uintptr_t offset);
uintptr_t absoluteAddress(const std::string &imageName, uintptr_t offset);

// Symbol resolution
uintptr_t findSymbol(const std::string &imageName, const std::string &symbolName);
uintptr_t findSymbol(const ImageInfo &img, const std::string &symbolName);
} // namespace Image

} // namespace Shirayuki

#endif // SHIRAYUKI_IMAGE_HPP
