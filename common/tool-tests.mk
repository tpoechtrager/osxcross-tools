# What the tests of a tool need of common/. Its Makefile sets HERE, ROOT and
# COMMON_MODULES and includes this file, which includes
# ../test-framework/tests.mk.
#
# Optional:
#
#   TOOL_SOURCES_FIRST  1: include the sources.mk of the tool before the one of
#                       common/
#   HARNESS_SRCS        the helpers of common/tests/harness that the tests use
#                       (default: none)
#
# The libraries of common/ are built into common/obj/ with the flags of the
# tests.

SRC := $(ROOT)/src
COMMON := $(abspath $(ROOT)/../common)

TEST_INCLUDES = $(if $(TOOL_SOURCES_FIRST),$(ROOT)/sources.mk) \
                $(COMMON)/sources.mk \
                $(if $(TOOL_SOURCES_FIRST),,$(ROOT)/sources.mk) \
                $(COMMON)/library.mk

TOOL_FLAGS ?= -std=c++11 -I$(SRC) $(THREAD_FLAGS)
TEST_CXXFLAGS = $(LARGEFILE_FLAGS)
CONFIG_EXTRA += $(CXX_ID)

# The test program stops at the first report of a sanitizer.
COMMON_LIB_CXXFLAGS = $(COMMON_FLAGS) \
  $(if $(strip $(SANITIZE)),-fno-sanitize-recover=all)

# The helpers of the tests of common/ (fixtures, Python, sinks).
HARNESS := $(COMMON)/tests/harness
ifneq ($(HARNESS_SRCS),)
TEST_DEFINES += -DUT_COMMON_DIR='"$(COMMON)"'
endif
FIXTURES_DEPS += $(wildcard $(COMMON)/tests/scripts/fixtures/*.py)

TEST_LIBS = $(COMMON_LIBS)
TEST_LIB_LIBS = $(COMMON_LIB_LIBS) $(PLATFORM_LIBS)
TEST_LINK_START = $(COMMON_LINK)
TEST_LINK_END = $(COMMON_LINK_AGAIN)

include $(ROOT)/../test-framework/tests.mk
