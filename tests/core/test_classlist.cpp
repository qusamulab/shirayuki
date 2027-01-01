// The Objective-C class list. Classes are made with the runtime's C functions, so
// this needs no Objective-C compiler either.
#include "SYClassList.hpp"
#include "syharness.hpp"

#include <algorithm>
#include <objc/runtime.h>

static int instanceMethod(id, SEL) {
    return 1;
}
static int classMethod(id, SEL) {
    return 2;
}

static void testMembers() {
    Class cls = objc_allocateClassPair(objc_getClass("NSObject"), "SYTestPlayer", 0);
    SY_CHECK(cls != nullptr);
    class_addIvar(cls, "_zHealth", sizeof(int), 2, "i");
    class_addIvar(cls, "_aSpeed", sizeof(double), 3, "d");
    class_addMethod(cls, sel_registerName("isDead"), reinterpret_cast<IMP>(instanceMethod), "i@:");
    class_addMethod(object_getClass(reinterpret_cast<id>(cls)), sel_registerName("current"),
                    reinterpret_cast<IMP>(classMethod), "i@:");
    objc_registerClassPair(cls);

    const auto members = SYClassMembers("SYTestPlayer");
    SY_CHECK_EQ(members.size(), 4u);
    if (members.size() == 4) {
        SY_CHECK_EQ(members[0].name, std::string("_zHealth")); // memory order
        SY_CHECK_EQ(members[0].type, std::string("i"));
        SY_CHECK(members[1].offset > members[0].offset);
        SY_CHECK(members[2].kind == SYClassMember::InstanceMethod);
        SY_CHECK_EQ(members[2].address, reinterpret_cast<uintptr_t>(&instanceMethod));
        SY_CHECK(members[3].kind == SYClassMember::ClassMethod);
        SY_CHECK_EQ(members[3].address, reinterpret_cast<uintptr_t>(&classMethod));
    }
    SY_CHECK_EQ(SYSuperclassName("SYTestPlayer"), std::string("NSObject"));
    SY_CHECK(SYSuperclassName("NSObject").empty());
    SY_CHECK(SYClassMembers("NoSuchClass").empty());
}

static void testNames() {
    // A system class only by its exact name.
    const auto exact = SYClassNames("NSObject");
    SY_CHECK(std::find(exact.begin(), exact.end(), "NSObject") != exact.end());
    const auto partial = SYClassNames("NSObjec");
    SY_CHECK(std::find(partial.begin(), partial.end(), "NSObject") == partial.end());
    SY_CHECK(SYClassNames("NoSuchClass").empty());
}

static void run() {
    testMembers();
    testNames();
}

SY_MAIN("test_classlist")
