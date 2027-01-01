#include "SYClassList.hpp"
#include "Process/Image.hpp"
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <objc/runtime.h>
#include <strings.h>

using namespace Shirayuki;

namespace {

// The runtime's copy functions return malloc'ed arrays, or null when empty.
template <typename T> std::unique_ptr<T, decltype(&free)> owned(T *array) {
    return {array, &free};
}

std::string orEmpty(const char *text) {
    return text ? text : "";
}

void addMethods(Class cls, SYClassMember::Kind kind, std::vector<SYClassMember> &out) {
    unsigned count = 0;
    const auto methods = owned(class_copyMethodList(cls, &count));
    for (unsigned i = 0; i < count; i++) {
        const Method method = methods.get()[i];
        out.push_back({kind, sel_getName(method_getName(method)),
                       orEmpty(method_getTypeEncoding(method)),
                       reinterpret_cast<uintptr_t>(method_getImplementation(method)), 0});
    }
}

} // namespace

std::vector<std::string> SYClassNames(const std::string &filter) {
    std::vector<std::string> names;
    for (const ImageInfo &image : Image::listBundled()) {
        unsigned count = 0;
        const auto classes = owned(objc_copyClassNamesForImage(image.name.c_str(), &count));
        for (unsigned i = 0; i < count; i++) {
            if (strcasestr(classes.get()[i], filter.c_str()))
                names.push_back(classes.get()[i]);
        }
    }
    if (!filter.empty() && objc_lookUpClass(filter.c_str()))
        names.push_back(filter);
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

std::vector<SYClassMember> SYClassMembers(const std::string &className) {
    std::vector<SYClassMember> members;
    const Class cls = objc_lookUpClass(className.c_str());
    if (!cls)
        return members;

    unsigned count = 0;
    const auto ivars = owned(class_copyIvarList(cls, &count));
    for (unsigned i = 0; i < count; i++) {
        const Ivar ivar = ivars.get()[i];
        members.push_back({SYClassMember::Ivar, orEmpty(ivar_getName(ivar)),
                           orEmpty(ivar_getTypeEncoding(ivar)), 0, ivar_getOffset(ivar)});
    }
    const auto methodsStart = static_cast<ptrdiff_t>(members.size());
    addMethods(cls, SYClassMember::InstanceMethod, members);
    addMethods(object_getClass(reinterpret_cast<id>(cls)), SYClassMember::ClassMethod, members);

    // Ivars stay in memory order, which is what matters when reading an object.
    std::sort(members.begin() + methodsStart, members.end(),
              [](const SYClassMember &a, const SYClassMember &b) {
                  return a.kind != b.kind ? a.kind == SYClassMember::InstanceMethod
                                          : a.name < b.name;
              });
    return members;
}

std::string SYSuperclassName(const std::string &className) {
    const Class cls = objc_lookUpClass(className.c_str());
    const Class super = cls ? class_getSuperclass(cls) : nullptr;
    return super ? class_getName(super) : "";
}
