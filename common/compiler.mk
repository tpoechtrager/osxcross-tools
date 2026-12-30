# The compiler and its target. Included by the Makefiles before they use
# TARGET_MACHINE, after COMMON is set.
#
#   CLEAN_ONLY       1 if "clean" is the only goal. It asks neither the
#                    compiler nor the system, so the values below are empty.
#   CXX              set if it is make's default: clang++, else g++
#   TARGET_MACHINE   the output of $(CXX) -dumpmachine
ifndef COMPILER_MK
COMPILER_MK = 1

CLEAN_ONLY := $(if $(MAKECMDGOALS),$(if $(filter-out clean,$(MAKECMDGOALS)),,1))

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := $(if $(CLEAN_ONLY),g++,$(shell command -v clang++ 2>/dev/null || echo g++))
endif

TARGET_MACHINE := $(if $(CLEAN_ONLY),,$(shell $(CXX) -dumpmachine 2>/dev/null))

endif
