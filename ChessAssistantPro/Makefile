# Tweak.xm is plain Objective-C++. Linux uses the Theos SDK and toolchain layout.
# No implicit layout staging, Theos post-processing or bundled host libraries.
SHELL := /bin/bash
BUILD := .theos/pure-maia
TWEAK := ChessAssistantPro
DYLIB := $(BUILD)/$(TWEAK).dylib
DEB := packages/$(TWEAK).deb
WARN := -Wall -Wextra -Wpedantic -Werror
ARCHS := arm64
ifeq ($(shell uname -s),Linux)
SDK := $(THEOS)/sdks/iPhoneOS17.5.sdk
BIN := $(THEOS)/toolchain/linux/iphone/bin
HOST := clang++-18
else
IOS := xcrun --sdk iphoneos clang++
HOST := xcrun --sdk macosx clang++
endif

.PHONY: all test package
all: $(DYLIB)

test:
	@mkdir -p $(BUILD)
	@set -eu; for name in board_rules engine_pipeline style_session_audit study arrow_route bullet_tactics bullet_learning; do \
	  $(HOST) -std=c++20 -O2 $(WARN) ../tests/$$name.cpp -o $(BUILD)/$$name; \
	  $(BUILD)/$$name; \
	done

$(DYLIB): Tweak.xm CAPArrowRoute.hpp bulletdb.hpp BulletProfiles.inc BulletLearn.hpp BulletPatterns.hpp BulletWeights.inc BulletStudy.inc BulletReview.hpp BulletScoreboard.inc bulletdb.mm CAPForeground.hpp CAPChessBoard.hpp CAPMaiaEngine.hpp CAPPosition.hpp CAPHumanMind.hpp CAPDecision.hpp CAPSimulation.hpp CAPOpeningBook.hpp substrate.tbd Makefile \
          BulletPosition.hpp BulletOutcomes.inc BulletResponse.hpp BulletResponses.inc BulletContinuation.inc
	@mkdir -p $(BUILD)
ifeq ($(shell uname -s),Linux)
	$(BIN)/clang++ --target=$(ARCHS)-apple-ios17.0 -isysroot "$(SDK)" -nostdinc++ \
	  -isystem "$(SDK)/usr/include/c++/v1" -std=c++20 $(WARN) -Oz -fvisibility=hidden \
	  -fobjc-arc -fblocks -x objective-c++ -c Tweak.xm -o $(BUILD)/Tweak.o
	$(BIN)/clang++ --target=$(ARCHS)-apple-ios17.0 -isysroot "$(SDK)" -nostdinc++ -isystem "$(SDK)/usr/include/c++/v1" -std=c++20 $(WARN) -Oz -fvisibility=hidden -fobjc-arc -fblocks -c bulletdb.mm -o $(BUILD)/bulletdb.o
	$(BIN)/ld64.lld -arch $(ARCHS) -dylib -dead_strip -x -platform_version ios 17.0 17.5 \
	  -syslibroot "$(SDK)" -install_name @rpath/$(TWEAK).dylib -rpath @executable_path/Frameworks \
	  -framework Foundation -framework UIKit -framework CoreML -framework QuartzCore -framework UniformTypeIdentifiers \
	  substrate.tbd -lc++ -lobjc -lSystem $(BUILD)/Tweak.o $(BUILD)/bulletdb.o -o $@
	$(THEOS)/bin/ldid -S $@
else
	@test "$(xcrun --sdk iphoneos --show-sdk-version | cut -d. -f1)" -ge 17
	$(IOS) -arch arm64 -miphoneos-version-min=17.0 -std=c++20 $(WARN) \
	  -Oz -fvisibility=hidden -fobjc-arc -fblocks -dynamiclib \
	  -framework Foundation -framework UIKit -framework CoreML -framework QuartzCore -framework UniformTypeIdentifiers \
	  -Wl,-dead_strip,-x,-install_name,@rpath/$(TWEAK).dylib,-rpath,@executable_path/Frameworks \
	  -x objective-c++ Tweak.xm bulletdb.mm -x none substrate.tbd -o $@
	codesign --force --sign - --timestamp=none $@
	codesign --verify $@
	@test "$$(xcrun lipo -archs $@)" = arm64
	@xcrun otool -L $@ | grep -F '@rpath/CydiaSubstrate.framework/CydiaSubstrate'
endif

package: $(DYLIB)
	python3 package.py $(DYLIB) $(DEB)

# Main-image alternative for a local bundle. The original host remains a sibling.
.PHONY: main-image
main-image: $(DYLIB) ChessHost.tbd
ifeq ($(shell uname -s),Linux)
	$(BIN)/ld64.lld -arch arm64 -dylib -dead_strip -x -platform_version ios 17.0 17.5 \
	  -syslibroot "$(SDK)" -install_name @rpath/Chess.dylib -rpath @executable_path/Frameworks \
	  -framework Foundation -framework UIKit -framework CoreML -framework QuartzCore -framework UniformTypeIdentifiers \
	  -needed_library ChessHost.tbd substrate.tbd -lc++ -lobjc -lSystem \
	  $(BUILD)/Tweak.o $(BUILD)/bulletdb.o -o $(BUILD)/Chess.dylib
	$(THEOS)/bin/ldid -S $(BUILD)/Chess.dylib
else
	$(IOS) -arch arm64 -miphoneos-version-min=17.0 -std=c++20 $(WARN) -Oz -fvisibility=hidden \
	  -fobjc-arc -fblocks -dynamiclib -framework Foundation -framework UIKit -framework CoreML \
	  -framework QuartzCore -framework UniformTypeIdentifiers -Wl,-dead_strip,-x,-install_name,@rpath/Chess.dylib,-rpath,@executable_path/Frameworks \
	  -x objective-c++ Tweak.xm bulletdb.mm -x none substrate.tbd -Wl,-needed_library,ChessHost.tbd -o $(BUILD)/Chess.dylib
	codesign --force --sign - --timestamp=none $(BUILD)/Chess.dylib
endif
	python3 verify_macho.py $(BUILD)/Chess.dylib
