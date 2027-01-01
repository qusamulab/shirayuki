#include "Scan/ScanScope.hpp"
#include "Process/Image.hpp"
#include "ShirayukiConfig.hpp"
#include <algorithm>

namespace Shirayuki {

std::vector<RegionInfo> ScanScope::regions() const {
    if (!image.empty())
        return Image::segments(Image::find(image));

    auto regions = Memory::listRegionsFiltered(filter);
    regions.erase(std::remove_if(regions.begin(), regions.end(),
                                 [](const RegionInfo &region) {
                                     return !region.isReadable() || region.size > kMaxRegionSize;
                                 }),
                  regions.end());
    return regions;
}

} // namespace Shirayuki
