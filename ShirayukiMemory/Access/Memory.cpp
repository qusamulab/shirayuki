#include "Access/Memory.hpp"
#include "ShirayukiConfig.hpp"
#include <algorithm>
#include <libkern/OSCacheControl.h>
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <mach/vm_map.h>
#include <utility>

namespace Shirayuki {

namespace {

// Allocator tags the kernel assigns to malloc-family mappings.
bool isMallocTag(unsigned int tag) {
    switch (tag) {
        case VM_MEMORY_MALLOC:
        case VM_MEMORY_MALLOC_SMALL:
        case VM_MEMORY_MALLOC_LARGE:
        case VM_MEMORY_MALLOC_HUGE:
        case VM_MEMORY_REALLOC:
        case VM_MEMORY_MALLOC_TINY:
        case VM_MEMORY_MALLOC_LARGE_REUSABLE:
        case VM_MEMORY_MALLOC_LARGE_REUSED:
        case VM_MEMORY_MALLOC_NANO:
            return true;
        default:
            return false;
    }
}

// Short human-readable name for a region, used in the dump/region UI. The
// `label` field was previously declared but never assigned by any code path.
std::string labelForTag(unsigned int tag, vm_prot_t prot) {
    if (isMallocTag(tag))
        return "MALLOC";
    switch (tag) {
        case VM_MEMORY_STACK:
            return "STACK";
        case VM_MEMORY_DYLIB:
            return "DYLIB";
        case VM_MEMORY_SHARED_PMAP:
            return "SHARED";
        case VM_MEMORY_OS_ALLOC_ONCE:
            return "OS_ONCE";
        case 0:
            // Untagged: file-backed image mappings and the like. Fall back to
            // naming it by protection, which is what the user actually cares
            // about when picking a scan target.
            if (prot & VM_PROT_EXECUTE)
                return "__TEXT";
            if (prot & VM_PROT_WRITE)
                return "__DATA";
            return "__RODATA";
        default:
            return "OTHER";
    }
}

// The region containing `address`, or failing that the next one above it.
std::optional<RegionInfo> regionAtOrAfter(uintptr_t address) {
    vm_address_t start = (vm_address_t)address;
    vm_size_t size = 0;
    uint32_t depth = 0;
    vm_region_submap_short_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_SUBMAP_SHORT_INFO_COUNT_64;
    if (vm_region_recurse_64(mach_task_self(), &start, &size, &depth,
                             (vm_region_recurse_info_t)&info, &count) != KERN_SUCCESS)
        return std::nullopt;

    RegionInfo region;
    region.start = (uintptr_t)start;
    region.size = (size_t)size;
    region.protection = info.protection;
    region.userTag = info.user_tag;
    region.label = labelForTag(info.user_tag, info.protection);
    return region;
}

bool writeRaw(uintptr_t address, const void *buffer, size_t len) {
    if (vm_write(mach_task_self(), (vm_address_t)address, (vm_offset_t)buffer,
                 (mach_msg_type_number_t)len) != KERN_SUCCESS)
        return false;
    sys_icache_invalidate((void *)address, len);
    return true;
}

} // namespace

bool RegionInfo::isHeap() const {
    return isMallocTag(userTag);
}

bool RegionInfo::isStack() const {
    return userTag == VM_MEMORY_STACK;
}

Status Memory::read(uintptr_t address, void *buffer, size_t len) {
    if (!address)
        return Status::InvalidAddress;
    if (!buffer)
        return Status::InvalidBuffer;
    if (!len)
        return Status::InvalidLength;

    vm_size_t outSize = 0;
    kern_return_t kr = vm_read_overwrite(mach_task_self(), (vm_address_t)address, (vm_size_t)len,
                                         (vm_address_t)buffer, &outSize);

    return (kr == KERN_SUCCESS) ? Status::Success : Status::Failed;
}

Status Memory::write(uintptr_t address, const void *buffer, size_t len) {
    if (!address)
        return Status::InvalidAddress;
    if (!buffer)
        return Status::InvalidBuffer;
    if (!len)
        return Status::InvalidLength;

    if (writeRaw(address, buffer, len))
        return Status::Success;

    // Not writable as mapped. Make the pages copy-on-write writable, retry, and
    // put the original protection back.
    const vm_address_t pageStart = address & ~(vm_page_size - 1);
    const vm_size_t pageLen = (address + len - pageStart + vm_page_size - 1) & ~(vm_page_size - 1);
    const auto region = regionAtOrAfter(pageStart);
    const vm_prot_t originalProt = region ? region->protection : VM_PROT_READ | VM_PROT_EXECUTE;

    if (protect(pageStart, pageLen, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY) != Status::Success)
        return Status::ProtectionFailed;
    const bool written = writeRaw(address, buffer, len);
    protect(pageStart, pageLen, originalProt);
    return written ? Status::Success : Status::Failed;
}

void Memory::forEachChunk(uintptr_t start, size_t len, size_t overlap,
                          const std::function<bool(const MemoryChunk &)> &onChunk) {
    std::vector<uint8_t> buf;
    size_t step = 0;
    for (size_t offset = 0; offset < len; offset += step) {
        step = std::min(kScanChunkSize, len - offset);
        const uintptr_t address = start + offset;

        size_t size = std::min(step + overlap, len - offset);
        buf.resize(size);
        Status status = read(address, buf.data(), size);
        if (status != Status::Success && size > step) {
            // Retry without the overlap: the tail may cross into an unmapped
            // page while the chunk proper is still readable.
            size = step;
            status = read(address, buf.data(), size);
        }
        if (status == Status::Success && !onChunk({buf.data(), size, step, address}))
            return;
    }
}

RegionInfo Memory::getRegionInfo(uintptr_t address) {
    // A hit that starts beyond the requested address does not contain it.
    auto region = regionAtOrAfter(address);
    if (region && address >= region->start && address < region->start + region->size)
        return *region;
    return {};
}

Status Memory::protect(uintptr_t address, size_t len, vm_prot_t prot) {
    kern_return_t kr =
        vm_protect(mach_task_self(), (vm_address_t)address, (vm_size_t)len, false, prot);
    return (kr == KERN_SUCCESS) ? Status::Success : Status::ProtectionFailed;
}

std::vector<RegionInfo> Memory::listRegions(vm_prot_t requiredProt) {
    std::vector<RegionInfo> regions;
    uintptr_t address = 0;

    while (auto region = regionAtOrAfter(address)) {
        // A zero-size region would leave `address` unchanged and spin here
        // forever, appending the same entry until memory runs out. Likewise a
        // region at the very top of the address space would wrap `address` back
        // to 0 and restart the walk.
        const uintptr_t next = region->start + region->size;
        const bool advances = next > region->start;

        // VM_PROT_NONE is 0, so requiring it keeps every region.
        if ((region->protection & requiredProt) == requiredProt)
            regions.push_back(std::move(*region));
        if (!advances)
            break;
        address = next;
    }

    return regions;
}

namespace {

struct AddressSpan {
    uintptr_t start = 0;
    uintptr_t end = 0;
};

// Exact bounds of every writable data segment across all loaded images.
//
// Testing "within kModuleMaxSize of an image base" instead does not work: that
// 256 MB window routinely swallows malloc zones allocated near the main binary,
// so heap regions were also reported as image data.
std::vector<AddressSpan> writableSegmentSpans() {
    static const char *kSegments[] = {SEG_DATA, "__DATA_CONST", "__DATA_DIRTY"};

    std::vector<AddressSpan> spans;
    const uint32_t imageCount = _dyld_image_count();
    for (uint32_t i = 0; i < imageCount; i++) {
        // _dyld_get_image_header returns mach_header* even on LP64, where the
        // real layout — and what getsegmentdata expects — is mach_header_64.
        const auto *header =
            reinterpret_cast<const struct mach_header_64 *>(_dyld_get_image_header(i));
        if (!header)
            continue;
        for (const char *segment : kSegments) {
            unsigned long size = 0;
            uint8_t *data = getsegmentdata(header, segment, &size);
            if (!data || size == 0)
                continue;
            const uintptr_t start = reinterpret_cast<uintptr_t>(data);
            spans.push_back({start, start + size});
        }
    }
    return spans;
}

bool overlapsAnySpan(const std::vector<AddressSpan> &spans, const RegionInfo &r) {
    const uintptr_t regionEnd = r.start + r.size;
    for (const auto &s : spans) {
        if (r.start < s.end && s.start < regionEnd)
            return true;
    }
    return false;
}

} // namespace

std::vector<RegionInfo> Memory::listRegionsFiltered(RegionFilter filter) {
    auto all = listRegions(VM_PROT_NONE);
    if (filter == RegionFilter::All)
        return all;

    // Only DataOnly needs the segment list; building it per region would make
    // the filter O(regions x images x segments).
    std::vector<AddressSpan> dataSpans;
    if (filter == RegionFilter::DataOnly)
        dataSpans = writableSegmentSpans();

    std::vector<RegionInfo> filtered;
    filtered.reserve(all.size());
    for (auto &r : all) {
        const bool readWrite = r.isReadable() && r.isWritable();
        bool keep = false;
        switch (filter) {
            case RegionFilter::All:
                keep = true;
                break;
            // Malloc-tagged mappings. HeapOnly and DataOnly previously shared
            // one predicate, so the two filters returned identical results.
            case RegionFilter::HeapOnly:
                keep = readWrite && r.isHeap();
                break;
            // rw- mappings overlapping a __DATA* segment of a loaded image.
            case RegionFilter::DataOnly:
                keep = readWrite && !r.isExecutable() && overlapsAnySpan(dataSpans, r);
                break;
            case RegionFilter::StackOnly:
                keep = readWrite && r.isStack();
                break;
            case RegionFilter::ReadWrite:
                keep = readWrite;
                break;
            case RegionFilter::Executable:
                keep = r.isExecutable();
                break;
        }
        if (keep)
            filtered.push_back(r);
    }
    return filtered;
}

} // namespace Shirayuki
