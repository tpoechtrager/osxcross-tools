# The compiler and its target. Included by the Makefiles before they use
# TARGET_MACHINE, after COMMON is set.
#
#   CLEAN_ONLY       1 if "clean" is the only goal (once.mk)
#   CXX              set if it is make's default: clang++, else g++
#   TARGET_MACHINE   the output of $(CXX) -dumpmachine, empty for "make clean"
#   COMPILER_INPUT   the input of $(call once,...) for values of the compiler
ifndef COMPILER_MK
COMPILER_MK = 1

include $(dir $(lastword $(MAKEFILE_LIST)))once.mk

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := $(if $(CLEAN_ONLY),g++,$(call once,clangxx,$(PATH)$(call once_given,PATH),command -v clang++ 2>/dev/null || echo g++))
endif

COMPILER_INPUT = $(CXX)|$(PATH)|$(call once_relative,$(CXX))$(call once_given,PATH)
TARGET_MACHINE := $(if $(CLEAN_ONLY),,$(call once,target,$(COMPILER_INPUT),$(CXX) -dumpmachine 2>/dev/null))

endif
