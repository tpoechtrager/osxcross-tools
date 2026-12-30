# Builds the libFuzzer targets of common/. Not part of the normal build.
#
#   make                 builds obj/fuzz-<target> for every target
#   make corpus          writes the start corpus of every target into
#                        obj/corpus/<target>/ (see corpus.sh)
#   make clean
#
#   CXX=...              a clang++ with libFuzzer (default: clang++)
#   SANITIZE=...         default: address,undefined
#   V=0                  print "CXX <file>" instead of the whole commands
#
# The crypto backends are chosen as for the tools (see crypto/crypto.mk).
# The libraries are built into common/obj/ with the flags of the targets;
# liblzma, libdeflate and libbz2 are built as for the tools, without the
# sanitizers.
#
# Running a target:
#
#   obj/fuzz-udif -timeout=10 -rss_limit_mb=2048 -max_total_time=300 \
#     obj/corpus/udif

HERE := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
COMMON := $(abspath $(HERE)..)
OBJ_ROOT := $(HERE)obj
PYTHON ?= python3

# GNU make predefines CXX as g++, so ?= would never assign.
ifeq ($(origin CXX),default)
CXX := clang++
endif

# One directory of objects for each target of the compiler, so that a build with
# another compiler (MinGW after a Linux build, in the same tree) does not link
# the objects of the first. The programs and the data are in OBJ_ROOT.
include $(COMMON)/compiler.mk
OBJ_TARGET := $(or $(strip $(TARGET_MACHINE)),unknown)
OBJ := $(OBJ_ROOT)/$(OBJ_TARGET)
SANITIZE ?= address,undefined
CXXFLAGS =
LDFLAGS =

# The targets that fuzz.cpp builds, and those with a source file of their own:
# fuzz-<name>.cpp.
TARGETS = xz adc lzvn lzbitmap udif hfsplus xar pbzx cpio macbinary \
          der x509 pkcs12 cms requirements regex http \
          blob signature macho ar openstep plist xcstrings appicon \
          catalog png icc jpeg
OWN_TARGETS = aea aar apfs xml partitions gzip known xcode pkg streams crypto \
              xmlwrite xarsign car sparse zip ticket nib

V ?= 1
Q = $(if $(filter 1,$(V)),,@)
show = $(if $(filter 1,$(V)),,@echo "  $(1)")

# The libraries of common/, built into common/obj/ with the flags of the
# targets.
COMMON_MODULES = formats resources codesign crypto
COMMON_LIB_CXXFLAGS = -g -O1 -fsanitize=fuzzer-no-link,$(SANITIZE) \
  -fno-omit-frame-pointer -fno-sanitize-recover=all
include $(COMMON)/library.mk

FLAGS = -std=c++11 -g -O1 -Wall -Wextra -MD -MP -I$(COMMON)/.. \
        $(THREAD_FLAGS) $(LARGEFILE_FLAGS) \
        -fsanitize=fuzzer-no-link,$(SANITIZE) \
        -fno-omit-frame-pointer -fno-sanitize-recover=all

MAKEFLAGS += -r
.SECONDARY:
.PHONY: all corpus clean FORCE
all: $(addprefix $(OBJ_ROOT)/fuzz-,$(TARGETS) $(OWN_TARGETS))

# Objects are rebuilt if the compiler or its flags change.
$(OBJ)/.config: export FZ_CONFIG = $(CXX)|$(CXX_ID)|$(FLAGS)
$(OBJ)/.config: FORCE
	@mkdir -p $(OBJ)
	@printf '%s\n' "$$FZ_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$FZ_CONFIG" > $@

# The binaries are linked again if the list of the objects or libraries
# changes: a library that was kept may be older than them.
$(OBJ_ROOT)/.link: export LINK_CONFIG = $(COMMON_LIBS)|$(COMMON_LIB_LIBS)|$(PLATFORM_LIBS)
$(OBJ_ROOT)/.link: FORCE
	@mkdir -p $(@D)
	@printf '%s\n' "$$LINK_CONFIG" | cmp -s - $@ || \
	  printf '%s\n' "$$LINK_CONFIG" > $@

$(addprefix $(OBJ)/target/,$(OWN_TARGETS:=.o)): $(OBJ)/target/%.o: $(HERE)fuzz-%.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX fuzz-$*.cpp)
	$(Q)$(CXX) $(FLAGS) -c -o $@ $<

$(OBJ)/target/%.o: $(HERE)fuzz.cpp $(OBJ)/.config
	@mkdir -p $(@D)
	$(call show,CXX fuzz.cpp ($*))
	$(Q)$(CXX) $(FLAGS) -DFUZZ_TARGET_$(shell echo $* | tr a-z A-Z) -c -o $@ $<

$(OBJ_ROOT)/fuzz-%: $(OBJ)/target/%.o $(COMMON_LIBS) $(OBJ_ROOT)/.link
	$(call show,LD  $(notdir $@))
	$(Q)$(COMMON_LINK)$(CXX) $(FLAGS) -fsanitize=fuzzer -o $@ $(filter-out %/.link,$^) \
	  $(COMMON_LIB_LIBS) $(PLATFORM_LIBS) $(COMMON_LINK_AGAIN)

# The signer of the target xarsign: a test PKI with new keys (needs the
# openssl tool).
PKI = $(OBJ_ROOT)/pki/developer-id-installer-identity.pem

$(OBJ_ROOT)/fuzz-xarsign: | $(PKI)

$(PKI): $(COMMON)/tests/scripts/mkpki.sh
	$(call show,PKI $(notdir $(@D)))
	$(Q)$< $(@D) > /dev/null

corpus:
	@PYTHON='$(PYTHON)' '$(HERE)corpus.sh' '$(OBJ_ROOT)' '$(COMMON)' $(TARGETS) $(OWN_TARGETS)

clean:
	rm -rf $(OBJ_ROOT)

-include $(addprefix $(OBJ)/target/,$(TARGETS:=.d) $(OWN_TARGETS:=.d))
