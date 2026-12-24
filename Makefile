export THEOS ?= /Users/macos/theos
export TARGET := iphone:clang:16.5:15.0

# Two build variants:
#   make clean && make package FINALPACKAGE=1                   -> SCHEME=roothide (arm64e)
#   make clean && make package FINALPACKAGE=1 SCHEME=rootless   -> SCHEME=rootless (arm64 + arm64e)
SCHEME ?= roothide

ifeq ($(SCHEME),rootless)
export ARCHS := arm64 arm64e
export THEOS_PACKAGE_SCHEME := rootless
else
export ARCHS := arm64e
export THEOS_PACKAGE_SCHEME := roothide
endif

include $(THEOS)/makefiles/common.mk

TWEAK_NAME := VFlow
VFlow_FILES := Tweak.x
VFlow_CFLAGS := -fobjc-arc -Wall -Wno-deprecated-declarations -Wno-unused-function -Wno-unused-variable -Wno-objc-method-access -Wno-arc-performSelector-leaks
VFlow_FRAMEWORKS := UIKit Foundation
ifeq ($(SCHEME),rootless)
VFlow_LDFLAGS :=
else
VFlow_LDFLAGS := -lroothide
endif

include $(THEOS_MAKE_PATH)/tweak.mk
