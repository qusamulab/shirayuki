#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Objective-C classes of the running app. Uses the C interface of the runtime, so it
// is plain C++ and is tested on the host like SYScanHelper.

struct SYClassMember {
    enum Kind { ClassMethod, InstanceMethod, Ivar };
    Kind kind;
    std::string name;
    std::string type;  // encoding, as in @encode
    uintptr_t address; // implementation of a method, 0 for an ivar
    ptrdiff_t offset;  // of an ivar from the start of the object
};

/// Names of the app's own classes that contain `filter`, ignoring case, sorted. A
/// system class is listed only when `filter` is its exact name: there are tens of
/// thousands of them.
std::vector<std::string> SYClassNames(const std::string &filter);

/// Members the class itself defines, without inherited ones: ivars, then instance
/// and class methods, each by name. Empty if there is no such class.
std::vector<SYClassMember> SYClassMembers(const std::string &className);

/// Name of the superclass, or empty for a root or unknown class.
std::string SYSuperclassName(const std::string &className);
