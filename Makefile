THEOS_DEVICE_IP = iphone
ARCHS = arm64
TARGET := iphone:clang:latest:15.0

# Rootless is the only layout that works on iOS 15+ jailbreaks (palera1n,
# Dopamine, XinaA15); a rooted .deb installs to paths that do not exist there.
# Override with `make THEOS_PACKAGE_SCHEME=` to produce a legacy rooted package.
THEOS_PACKAGE_SCHEME ?= rootless

# The verification targets at the bottom of this file run without Theos, so that
# tests and the iOS syntax check work on any machine with Xcode. Only the tweak
# build itself needs $THEOS.
ifneq ($(wildcard $(THEOS)/makefiles/common.mk),)
THEOS_AVAILABLE = 1
endif

ifdef THEOS_AVAILABLE

include $(THEOS)/makefiles/common.mk

TWEAK_NAME = Shirayuki

# Discovered rather than listed: the syntax check finds sources by itself, so a
# file missing from a list here would pass every local check and only fail to
# link in the Theos build.
Shirayuki_FILES = Tweak/Tweak.xm $(sort \
	$(wildcard ShirayukiMemory/*/*.cpp) \
	$(wildcard GUI/*/*.cpp GUI/*/*.m GUI/*/*.mm))

# Core headers are included by folder ("Scan/Scanner.hpp"), GUI headers by name.
Shirayuki_CFLAGS = -fobjc-arc \
	-I$(THEOS_PROJECT_DIR)/ShirayukiMemory \
	$(addprefix -I$(THEOS_PROJECT_DIR)/,$(sort $(wildcard GUI/*)))
# GNU extensions are required, not optional: plain -std=c++17 removes `typeof`,
# which ARC's __weak/__strong self idiom depends on in ObjC++.
Shirayuki_CCFLAGS = -std=gnu++17
Shirayuki_FRAMEWORKS = Foundation UIKit CoreGraphics QuartzCore
Shirayuki_PRIVATE_FRAMEWORKS =
Shirayuki_LDFLAGS = -lc++

include $(THEOS_MAKE_PATH)/tweak.mk

after-install::
	install.exec "killall -9 SpringBoard"

else

# Without Theos, building the tweak is the only thing that is unavailable.
all package install:
	@echo "\$$THEOS is not set — install Theos to build the tweak."
	@echo "Verification targets work without it: make check (fmt-check, test, syntax-check)"
	@exit 1

endif

FMT_FILES = $(shell find ShirayukiMemory GUI Tweak tests \
	-name '*.cpp' -o -name '*.hpp' -o -name '*.mm' \
	-o -name '*.m' -o -name '*.h')

CLANG_FORMAT ?= clang-format

fmt:
	$(CLANG_FORMAT) -i $(FMT_FILES)

fmt-check:
	$(CLANG_FORMAT) --dry-run --Werror $(FMT_FILES)

# --- Verification without a device -----------------------------------------
#
# The core is pure C++ and the Mach VM APIs it uses exist on macOS, so it builds
# and runs natively here. UIKit component tests have a separate simulator target.

BUILD_DIR = build/tests

test:
	cmake -S tests -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=Debug
	cmake --build $(BUILD_DIR) -j
	cd $(BUILD_DIR) && ctest --output-on-failure

# Type-check the ObjC/ObjC++ layer against the real iPhoneOS SDK. Catches
# everything a Theos build would except the Logos preprocessing of Tweak.xm.
syntax-check:
	./scripts/check-ios-syntax.sh

# Optional UIKit tests require one booted iOS Simulator.
ui-test:
	./scripts/test-ui.sh

# Host and SDK checks without Theos, a booted simulator or a device.
check: fmt-check test syntax-check

.PHONY: fmt fmt-check test syntax-check ui-test check
