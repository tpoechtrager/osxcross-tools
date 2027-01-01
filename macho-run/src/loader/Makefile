# macho-run: the C++ loader. With an installed Unicorn 2.1 or newer (pkg-config unicorn), it takes the
# headers from it and loads libunicorn with dlopen when Unicorn mode starts (--native never loads it).
# Otherwise Unicorn 2.1.4 is built from source (static, ARM, AArch64 and x86 only) into tmp/ of the macho-run
# directory and linked. The objects and the program go into build/loader/ (both ignored by git).
#   make            build Unicorn (once, if there is none of the system) and macho-run
#   make UNICORN_SYSTEM=0   build Unicorn 2.1.4 even if the system has one
#   make UNICORN_DLOPEN=0   link the system libunicorn directly (it must then be installed to run --native too)
#   (other hosts than Linux: Unicorn mode only; cmake must be in PATH, see README)
#   make UNICORN=0  build without Unicorn (only a native runner)
#   make DYNARMIC=0 build without the experimental dynarmic backend for arm64, arm64e and arm64_32 programs. It is
#                   built by default for an x86_64 Linux host, not with STATIC=1, and needs Git, cmake and a compiler
#                   with C++20. The loader then uses it instead of Unicorn where it can. A pinned commit is built,
#                   DYNARMIC_COMMIT=<hash> selects another one, see docs/development/loader/dynarmic.md
#   make STATIC=1   a static program with Unicorn built from source (needs the static C, C++ and atomic libraries)
# For another Linux host, CXX and UC_CC are compilers for it (such as scripts around Clang with --target and --sysroot),
# UC_PROCESSOR is its CMake name (x86_64, i386, aarch64, arm); give OUT and UC_BUILD directories of their own.
# For a macOS host (with OSXCross) also pass HOST_OS=Darwin, UNICORN_SYSTEM=0, UC_PROCESSOR=arm64 or x86_64, and
# UC_AR and UC_RANLIB of the cross tools. An arm64 program must then be signed (codesign -f -s - macho-run).
# The C files of Unicorn and dynarmic are built with the C compiler that belongs to CXX, see c-compiler.sh.
# Make predefines CXX, so "CXX ?=" would keep its g++.
ifeq ($(origin CXX),default)
CXX := clang++
endif
CXXFLAGS ?= -std=c++14 -O2 -Wall
UNICORN ?= 1
STATIC ?= 0
UNICORN_SYSTEM ?= $(if $(filter 1,$(STATIC)),0,1)
UNICORN_DLOPEN ?= 1
MRUN := ../..
TMP := $(MRUN)/tmp
OUT := $(MRUN)/build/loader
UC_SRC := $(TMP)/unicorn-src
UC_BUILD := $(TMP)/unicorn-build
UC_LIB := $(UC_BUILD)/libunicorn.a
UC_PATCHES := $(wildcard patches/unicorn-*.patch)
UC_CC ?=
# A -j<num> of gmake is also the number of Unicorn's build jobs.
UC_JOBS ?= $(or $(patsubst -j%,%,$(filter -j%,$(MAKEFLAGS))),$(shell getconf _NPROCESSORS_ONLN))
HOST_OS := $(shell uname -s)
CPPFLAGS += -I.
# 32-bit hosts: 64-bit file offsets and time_t (64-bit hosts have them anyway).
CPPFLAGS += -D_FILE_OFFSET_BITS=64 -D_TIME_BITS=64
ifeq ($(STATIC),1)
CPPFLAGS += -DMACHO_RUN_STATIC=1
LDFLAGS += -static
endif
SRCS := main.cpp $(wildcard core/*.cpp signals/*.cpp debugger/*.cpp guest/*.cpp \
                     driver/*.cpp syscalls/*.cpp syscalls/files/*.cpp syscalls/ipc/*.cpp syscalls/memory/*.cpp syscalls/process/*.cpp syscalls/network/*.cpp syscalls/events/*.cpp syscalls/system/*.cpp \
                     support/*.cpp macho/*.cpp cpu/*.cpp cpu/native/*.cpp)
ifeq ($(UNICORN),1)
SRCS += $(wildcard cpu/unicorn/*.cpp)
UC_SYS := $(if $(filter 1,$(UNICORN_SYSTEM)),$(shell pkg-config --atleast-version=2.1.0 unicorn 2>/dev/null && \
            pkg-config --modversion unicorn))
ifneq ($(UC_SYS),)
$(info macho-run: Unicorn $(UC_SYS) of the system)
CPPFLAGS += -DHAVE_UNICORN=1 $(shell pkg-config --cflags unicorn)
ifeq ($(UNICORN_DLOPEN),1)
CPPFLAGS += -DUNICORN_DLOPEN=1
# dlopen is in libc on macOS, FreeBSD, OpenBSD and glibc 2.34 or newer; older glibc needs libdl.
LIBS := -lpthread -lm
ifeq ($(HOST_OS),Linux)
LIBS += -ldl
endif
else
LIBS := $(shell pkg-config --libs unicorn) -lpthread -lm
endif
DEPLIB :=
else
CPPFLAGS += -DHAVE_UNICORN=1 -I$(UC_SRC)/include
# Unicorn uses 16-byte atomics, which GCC and Clang compile into calls to libatomic. g++ links it by
# itself, clang++ does not. macOS and FreeBSD have no libatomic and do not need it.
LIBS := $(UC_LIB) -lpthread -lm
ifeq ($(HOST_OS),Linux)
LIBS += -latomic
else
LIBS += $(shell echo 'int main() {}' | $(CXX) -x c++ - -latomic -o /dev/null 2>/dev/null && echo -latomic)
endif
DEPLIB := $(UC_LIB)
endif
endif

# dynarmic: the fork of the Darling project, see cpu/dynarmic/build.sh. It needs the headers of Boost: those of the
# system, or a release archive.
# DY_CAN: the loader can have it. The compiler is asked for its target, as CXX can be a cross compiler or have -m32.
HASH := \#
DY_TARGET_TEST := printf '%s\n' '$(HASH)if !defined(__x86_64__) || !defined(__linux__) || defined(__ILP32__)' \
                  '$(HASH)error' '$(HASH)endif' | $(CXX) $(CXXFLAGS) $(LDFLAGS) -E -x c++ - >/dev/null 2>&1 && echo yes
ifneq ($(DYNARMIC),0)
DY_CAN := $(strip $(if $(filter x86_64-Linux-Linux-0,$(shell uname -m)-$(shell uname -s)-$(HOST_OS)-$(STATIC)),\
            $(shell $(DY_TARGET_TEST))))
endif
DYNARMIC ?= $(if $(DY_CAN),1,0)
# What follows the command that compiles or links, see below.
AFTER :=
ifeq ($(DYNARMIC),1)
ifeq ($(DY_CAN),)
$(error DYNARMIC=1 needs an x86_64 Linux host, a compiler for it and does not work with STATIC=1)
endif
# Stops before anything is built when a tool is missing.
ifneq ($(filter-out clean distclean,$(or $(MAKECMDGOALS),all)),)
DY_MISSING := $(shell cpu/dynarmic/missing.sh $(CXX))
ifneq ($(DY_MISSING),)
$(error dynarmic needs $(DY_MISSING). Install it, or build without dynarmic: make DYNARMIC=0)
endif
endif
DYNARMIC_COMMIT ?=
DY_SRC := $(TMP)/dynarmic-src
DY_BUILD := $(TMP)/dynarmic-build
DY_BOOST := $(if $(wildcard /usr/include/boost/icl/interval_set.hpp),/usr/include,$(TMP)/boost_1_92_0)
DY_LIBS := $(addprefix $(DY_BUILD)/,src/dynarmic/libdynarmic.a externals/mcl/src/libmcl.a externals/fmt/libfmt.a \
           externals/zydis/libZydis.a externals/zydis/zycore/libZycore.a)
SRCS += $(wildcard cpu/dynarmic/*.cpp)
CPPFLAGS += -DHAVE_DYNARMIC=1
LIBS := $(DY_LIBS) $(LIBS)
# The translations on disk belong to one build of the loader.
LIBS += -Wl,--build-id=sha1
endif

# Some 32-bit targets call into libatomic for 64-bit atomics. It is linked only if the program needs it to link.
ATOMIC_TEST := printf '%s\n' 'unsigned long long v; int main(int c, char**) { __atomic_add_fetch(&v, c, 5); \
               return (int)__atomic_load_n(&v, 5); }' | $(CXX) $(CXXFLAGS) $(LDFLAGS) -x c++ - -o /dev/null
LIBS += $(shell $(ATOMIC_TEST) 2>/dev/null || { $(ATOMIC_TEST) -latomic 2>/dev/null && echo -latomic; })
OBJS := $(SRCS:%.cpp=$(OUT)/obj/%.o) $(OUT)/obj/build-info.o

# Everything is built again when the choice of Unicorn changes (other headers, other library).
UC_CHOICE := $(if $(filter 1,$(UNICORN)),$(if $(UC_SYS),system-$(UC_SYS)-dlopen$(UNICORN_DLOPEN),2.1.4),none)$(if $(filter 1,$(STATIC)),-static)$(if $(filter 1,$(DYNARMIC)),-dynarmic)
UC_STAMP := $(OUT)/unicorn-choice
$(shell mkdir -p $(OUT); [ "$$(cat $(UC_STAMP) 2>/dev/null)" = "$(UC_CHOICE)" ] || echo "$(UC_CHOICE)" > $(UC_STAMP))

all: $(OUT)/macho-run

# The commit and the date of the build for --version; build-info.sh decides on every run whether the file changes.
$(OUT)/build-info.cpp: export BUILD_INFO_OPTIONS = $(CXX)|$(CXXFLAGS)|$(CPPFLAGS)|$(UC_CHOICE)
$(OUT)/build-info.cpp: FORCE
	@sh build-info.sh $@

$(OUT)/obj/build-info.o: $(OUT)/build-info.cpp driver/build-info.h Makefile
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -c -o $@ $<

$(OUT)/macho-run: $(OBJS) $(DEPLIB) $(UC_STAMP)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(OBJS) $(LIBS) $(AFTER)

$(OUT)/obj/%.o: %.cpp Makefile $(DEPLIB) $(UC_STAMP)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -MMD -MP -c -o $@ $< $(AFTER)

$(UC_SRC)/CMakeLists.txt:
	git clone $(if $(filter 0,$(V)),-q,--progress) --depth 1 --branch 2.1.4 https://github.com/unicorn-engine/unicorn $(UC_SRC)

# macOS: Unicorn builds a universal library unless ARCHFLAGS names one architecture.
# Unicorn's configure script insists on a pkg-config binary that it never uses, so on hosts other than Linux
# PKG_CONFIG=false stands in for it when there is none.
UC_ENV :=
ifeq ($(HOST_OS),Darwin)
UC_ARCH := $(or $(UC_PROCESSOR),$(shell uname -m))
UC_ENV := ARCHFLAGS="-arch $(UC_ARCH)"
endif
ifneq ($(HOST_OS),Linux)
UC_ENV += $(if $(shell command -v pkg-config 2>/dev/null),,PKG_CONFIG=false)
endif

# Unicorn's configure script does not see the flags of CMake, only CC: UC_CC has to contain them. Without
# UC_CC, both get the C compiler that belongs to CXX.
UC_CMAKE :=
ifeq ($(UC_CC),)
UC_HOST_CC := $(shell ./c-compiler.sh "$(firstword $(CXX))")
ifneq ($(UC_HOST_CC),)
UC_ENV += CC="$(UC_HOST_CC)"
UC_CMAKE := -DCMAKE_C_COMPILER="$(UC_HOST_CC)"
endif
else
UC_ENV += CC="$(UC_CC)"
UC_CMAKE := -DCMAKE_C_COMPILER="$(UC_CC)" -DCMAKE_SYSTEM_PROCESSOR=$(UC_PROCESSOR)
ifeq ($(HOST_OS),Darwin)
UC_CMAKE += -DCMAKE_SYSTEM_NAME=Darwin -DCMAKE_OSX_ARCHITECTURES=$(UC_PROCESSOR)
else
UC_CMAKE += -DCMAKE_SYSTEM_NAME=Linux
endif
UC_CMAKE += $(if $(UC_AR),-DCMAKE_AR=$(UC_AR)) $(if $(UC_RANLIB),-DCMAKE_RANLIB=$(UC_RANLIB))
endif

# OpenBSD: cmake builds with BSD make, which rejects the MAKEFLAGS of gmake.
UC_BUILD_ENV := $(if $(filter OpenBSD,$(HOST_OS)),MAKEFLAGS=)

# A patch that is applied already (the source is shared by the builds of all hosts) is left alone.
$(UC_LIB): $(UC_SRC)/CMakeLists.txt $(UC_PATCHES)
	for p in $(abspath $(UC_PATCHES)); do \
	  git -C $(UC_SRC) apply --reverse --check $$p 2>/dev/null || git -C $(UC_SRC) apply $$p || exit 1; \
	done
	$(UC_ENV) cmake -S $(UC_SRC) -B $(UC_BUILD) -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
	  -DUNICORN_ARCH="arm;aarch64;x86" -DUNICORN_BUILD_TESTS=OFF $(UC_CMAKE)
	$(UC_BUILD_ENV) cmake --build $(UC_BUILD) -j$(UC_JOBS)

ifeq ($(DYNARMIC),1)
DY_FAILED = { cpu/dynarmic/failed.sh $$(cat $(DY_BUILD)/built) '$(DYNARMIC_COMMIT)'; exit 1; }
$(OUT)/obj/cpu/dynarmic/%.o: CXXFLAGS := $(filter-out -std=%,$(CXXFLAGS)) -std=c++20 -mcx16
$(OUT)/obj/cpu/dynarmic/%.o: CPPFLAGS += -isystem $(DY_SRC)/src -DDYNARMIC_COMMIT=\"$$(cat $(DY_BUILD)/built)\"
$(OUT)/obj/cpu/dynarmic/%.o: private AFTER = || $(DY_FAILED)
$(filter $(OUT)/obj/cpu/dynarmic/%,$(OBJS)): $(DY_BUILD)/built
$(OUT)/macho-run: private AFTER = || $(DY_FAILED)
$(OUT)/macho-run: $(DY_BUILD)/built
# A dynarmic that cannot be fetched or built stops the build before the loader and Unicorn are compiled.
$(OBJS) $(DEPLIB): | $(DY_BUILD)/built

$(TMP)/boost_1_92_0/boost/version.hpp:
	@mkdir -p $(TMP)
	FETCH_SH_DIR=../macho-runtime && . $$FETCH_SH_DIR/fetch.sh && fetch_archive $(TMP)/boost_1_92_0.tar.bz2 \
	  5c1d40cb8e19adbf740a4ec2da35b3e58f3f5804b1dce44deb53df72193cbc6c \
	  https://archives.boost.io/release/1.92.0/source/boost_1_92_0.tar.bz2 || \
	  { echo "macho-run: cannot fetch the headers of Boost; make DYNARMIC=0 builds without dynarmic" >&2; exit 1; }
	@# Unpacked aside and renamed: version.hpp must not appear before all the other headers.
	mkdir -p $(TMP)/boost.part
	tar -xjmf $(TMP)/boost_1_92_0.tar.bz2 -C $(TMP)/boost.part boost_1_92_0/boost
	FETCH_SH_DIR=../macho-runtime && . $$FETCH_SH_DIR/fetch.sh && install_dir $(TMP)/boost.part/boost_1_92_0 $(TMP)/boost_1_92_0 boost/version.hpp
	rmdir $(TMP)/boost.part
	rm $(TMP)/boost_1_92_0.tar.bz2

# Runs every time, but changes the file only after a build.
$(DY_BUILD)/built: FORCE | $(DY_BOOST)/boost/version.hpp
	@V="$(V)" cpu/dynarmic/build.sh $(DY_SRC) $(DY_BUILD) $(abspath $(DY_BOOST)) "$(firstword $(CXX))" $(UC_JOBS) \
	  '$(DYNARMIC_COMMIT)'
endif

# Removes the objects and the program; keeps the Unicorn library.
clean:
	rm -rf $(OUT)
# Removes the build directories of Unicorn and dynarmic (the libraries) and their sources.
distclean: clean
	rm -rf $(UC_BUILD) $(UC_SRC) $(TMP)/dynarmic-build $(TMP)/dynarmic-src $(TMP)/boost_1_92_0

FORCE:

.PHONY: all clean distclean FORCE

-include $(OBJS:.o=.d)
