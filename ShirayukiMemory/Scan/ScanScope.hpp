#ifndef SHIRAYUKI_SCAN_SCOPE_HPP
#define SHIRAYUKI_SCAN_SCOPE_HPP

#include "Access/Memory.hpp"
#include <string>
#include <vector>

namespace Shirayuki {

// The part of memory a search covers: the regions passing `filter`, or the segments
// of one loaded image when `image` is set.
struct ScanScope {
    RegionFilter filter = RegionFilter::ReadWrite;
    std::string image; // as accepted by Image::find

    // Readable ranges to scan. Regions over kMaxRegionSize are left out, except in
    // an image, whose segments are known to be worth reading.
    std::vector<RegionInfo> regions() const;
};

} // namespace Shirayuki

#endif // SHIRAYUKI_SCAN_SCOPE_HPP
