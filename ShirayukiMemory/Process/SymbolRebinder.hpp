#ifndef SHIRAYUKI_SYMBOL_REBINDER_HPP
#define SHIRAYUKI_SYMBOL_REBINDER_HPP

#include "Process/Image.hpp"
#include <cstddef>
#include <vector>

namespace Shirayuki {

// Redirects calls an image makes to functions in other images, by rewriting the
// image's table of imported addresses. Calls made from anywhere else, and calls
// inside the dyld shared cache, are unaffected.
namespace SymbolRebinder {
struct Binding {
    const char *symbol; // C name, without the leading underscore
    void *target;
};

// Point every import of these symbols in `image` at its target. Returns the number
// of table entries that now hold one.
size_t rebind(const ImageInfo &image, const std::vector<Binding> &bindings);
} // namespace SymbolRebinder

} // namespace Shirayuki

#endif // SHIRAYUKI_SYMBOL_REBINDER_HPP
