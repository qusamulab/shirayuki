#include "Process/Image.hpp"
#include <algorithm>
#include <cstring>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <optional>
#include <string_view>

namespace Shirayuki {

static ImageInfo imageAtIndex(uint32_t index) {
    ImageInfo info;
    info.name = _dyld_get_image_name(index) ?: "";
    info.base = reinterpret_cast<uintptr_t>(_dyld_get_image_header(index));
    info.slide = _dyld_get_image_vmaddr_slide(index);
    return info;
}

static std::string_view fileName(std::string_view path) {
    const size_t slash = path.rfind('/');
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

// Runs on every tick of a chain freeze, so it compares without copying the names.
ImageInfo Image::find(const std::string &imageName) {
    if (imageName.empty())
        return {};
    const std::string_view wanted = imageName;
    const uint32_t count = _dyld_image_count();
    std::optional<uint32_t> sameFile, partial;
    for (uint32_t i = 0; i < count; i++) {
        const char *name = _dyld_get_image_name(i);
        if (!name)
            continue;
        const std::string_view path = name;
        if (path == wanted)
            return imageAtIndex(i);
        if (!sameFile && fileName(path) == fileName(wanted))
            sameFile = i;
        if (!partial && path.find(wanted) != std::string_view::npos)
            partial = i;
    }
    if (sameFile)
        return imageAtIndex(*sameFile);
    return partial ? imageAtIndex(*partial) : ImageInfo{};
}

ImageInfo Image::getBase() {
    return imageAtIndex(0);
}

std::vector<ImageInfo> Image::listAll() {
    std::vector<ImageInfo> images;
    const uint32_t count = _dyld_image_count();
    images.reserve(count);
    for (uint32_t i = 0; i < count; i++)
        images.push_back(imageAtIndex(i));
    return images;
}

// Without "/private", which dyld reports for some images of a bundle and not others.
static std::string_view normalizedPath(std::string_view path) {
    static constexpr std::string_view kPrivate = "/private/";
    return path.substr(0, kPrivate.size()) == kPrivate ? path.substr(kPrivate.size() - 1) : path;
}

std::vector<ImageInfo> Image::listBundled() {
    auto images = listAll();
    if (images.empty())
        return images;
    const std::string main = images.front().name;
    std::string_view directory = normalizedPath(main);
    directory = directory.substr(0, directory.rfind('/') + 1);
    images.erase(std::remove_if(images.begin(), images.end(),
                                [&](const ImageInfo &image) {
                                    return normalizedPath(image.name).substr(0, directory.size()) !=
                                           directory;
                                }),
                 images.end());
    return images;
}

// Call `onSegment(command)` for every segment, until it returns false.
template <typename F> static void forEachSegment(const ImageInfo &img, F &&onSegment) {
    if (!img.isValid())
        return;
    const auto *header = reinterpret_cast<const mach_header_64 *>(img.base);
    if (header->magic != MH_MAGIC_64)
        return;
    const auto *command = reinterpret_cast<const load_command *>(header + 1);
    for (uint32_t i = 0; i < header->ncmds; i++) {
        if (command->cmd == LC_SEGMENT_64 &&
            !onSegment(*reinterpret_cast<const segment_command_64 *>(command)))
            return;
        command = reinterpret_cast<const load_command *>(
            reinterpret_cast<const uint8_t *>(command) + command->cmdsize);
    }
}

static bool hasProgramData(const segment_command_64 &segment) {
    return segment.vmsize && segment.initprot &&
           strncmp(segment.segname, SEG_LINKEDIT, sizeof(segment.segname)) != 0;
}

std::vector<RegionInfo> Image::segments(const ImageInfo &img) {
    std::vector<RegionInfo> regions;
    forEachSegment(img, [&](const segment_command_64 &segment) {
        if (hasProgramData(segment)) {
            RegionInfo region;
            region.label =
                std::string(segment.segname, strnlen(segment.segname, sizeof(segment.segname)));
            region.start = static_cast<uintptr_t>(segment.vmaddr) + img.slide;
            region.size = segment.vmsize;
            region.protection = segment.initprot;
            regions.push_back(std::move(region));
        }
        return true;
    });
    return regions;
}

ImageInfo Image::containing(uintptr_t address) {
    const uint32_t count = _dyld_image_count();
    for (uint32_t i = 0; i < count; i++) {
        ImageInfo image;
        image.base = reinterpret_cast<uintptr_t>(_dyld_get_image_header(i));
        image.slide = _dyld_get_image_vmaddr_slide(i);
        bool found = false;
        forEachSegment(image, [&](const segment_command_64 &segment) {
            const uintptr_t start = static_cast<uintptr_t>(segment.vmaddr) + image.slide;
            found = hasProgramData(segment) && address >= start && address - start < segment.vmsize;
            return !found;
        });
        if (found)
            return imageAtIndex(i);
    }
    return {};
}

uintptr_t Image::absoluteAddress(const ImageInfo &img, uintptr_t offset) {
    if (!img.isValid())
        return 0;
    return img.base + offset;
}

uintptr_t Image::absoluteAddress(const std::string &imageName, uintptr_t offset) {
    return absoluteAddress(find(imageName), offset);
}

uintptr_t Image::findSymbol(const std::string &imageName, const std::string &symbolName) {
    // RTLD_NOLOAD only returns a handle for an already-loaded image, so this
    // never triggers a load. The handle is released only after the symbol has
    // been read out — dlclose first can unmap the very address being returned.
    void *handle = dlopen(imageName.c_str(), RTLD_NOLOAD);
    if (!handle)
        return 0;
    void *sym = dlsym(handle, symbolName.c_str());
    const uintptr_t address = reinterpret_cast<uintptr_t>(sym);
    dlclose(handle);
    return address;
}

uintptr_t Image::findSymbol(const ImageInfo &img, const std::string &symbolName) {
    return findSymbol(img.name, symbolName);
}

} // namespace Shirayuki
