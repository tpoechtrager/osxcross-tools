# The sources of common/ and the platform settings, shared by the Makefiles of
# the tools and of the tests. The sources are built into libraries by
# library.mk; the paths are relative to common/. The tools include the headers
# as "common/<path>" with the root of the repository in the include path.
#
# Included more than once (library.mk and the Makefile of a tool); the guard
# keeps the += lists from growing.
ifndef COMMON_SOURCES_MK
COMMON_SOURCES_MK = 1

# Module "formats": libosxcross-tools-formats.a. The file formats and
# compression of the tools; formats/external.mk has the libraries they use.
MODULE_SRCS_formats = \
  formats/archive/aar.cpp \
  formats/archive/aea.cpp \
  formats/archive/cpio.cpp \
  formats/archive/file-source.cpp \
  formats/archive/pbzx.cpp \
  formats/archive/source.cpp \
  formats/archive/tar.cpp \
  formats/archive/xar.cpp \
  formats/compress/adc.cpp \
  formats/compress/gzip.cpp \
  formats/compress/xz.cpp \
  formats/compress/zlib.cpp \
  formats/image/hfs-disk.cpp \
  formats/image/hfsplus.cpp \
  formats/image/partitions.cpp \
  formats/image/udif.cpp

# Module "codesign": libosxcross-tools-codesign.a. Apple's code signature
# format: the indexed blobs, the signature (CodeDirectory, entitlements,
# constraints, embedded and detached signatures) and code requirements.
MODULE_SRCS_codesign = \
  codesign/blob/blob.cpp \
  codesign/requirements/requirements.cpp \
  codesign/signature/code-directory.cpp \
  codesign/signature/constraints.cpp \
  codesign/signature/detached.cpp \
  codesign/signature/embedded.cpp \
  codesign/signature/entitlements.cpp

# Module "crypto": libosxcross-tools-crypto.a; its sources are chosen by
# crypto/crypto.mk.

# Module "common": libosxcross-tools-common.a.
MODULE_SRCS_common = \
  http/http.cpp \
  hmap/hmap.cpp \
  json/json.cpp \
  macho/edit.cpp \
  macho/file.cpp \
  macho/image.cpp \
  macho/macho.cpp \
  plist/openstep.cpp \
  plist/plist.cpp \
  udif/trailer.cpp \
  util/bytes.cpp \
  util/file.cpp \
  util/format.cpp \
  util/regex.cpp \
  util/text.cpp \
  xml/element.cpp \
  xml/scanner.cpp

# The system interface (platform/platform.h): platform/<system>/ has one
# implementation of it. PLATFORM is posix, or win32 if the compiler targets
# MinGW (GCC reports x86_64-w64-mingw32, Clang x86_64-w64-windows-gnu); set
# it to choose another one. platform/windows-path.cpp holds the string rules
# of Windows paths, which every system builds for the tests.
ifeq ($(origin PLATFORM),undefined)
TARGET_MACHINE := $(shell $(CXX) -dumpmachine 2>/dev/null)
PLATFORM := $(if $(or $(findstring mingw,$(TARGET_MACHINE)),$(findstring windows,$(TARGET_MACHINE))),win32,posix)
endif
ifeq ($(filter $(PLATFORM),posix win32),)
$(error PLATFORM must be posix or win32, not "$(PLATFORM)")
endif
ifeq ($(PLATFORM),win32)
# The Windows tools are built static, so that they run without the DLLs of
# MinGW, and stripped (-s), which makes codesign.exe 2 MB instead of 14 MB.
# The libstdc++ of MinGW needs winpthreads; GCC links it always, Clang only
# with -pthread.
PLATFORM_LIBS = -static -s -pthread -lws2_32 -lbcrypt
THREAD_FLAGS =
EXE = .exe
else
PLATFORM_LIBS =
THREAD_FLAGS = -pthread
EXE =
endif

MODULE_SRCS_common += \
  platform/windows-error.cpp \
  platform/windows-path.cpp \
  util/glob.cpp \
  $(addprefix platform/$(PLATFORM)/, \
    env.cpp file.cpp handle.cpp init.cpp memory.cpp net.cpp path.cpp \
    terminal.cpp \
    $(if $(filter win32,$(PLATFORM)),native.cpp,process.cpp))

# Threads (Thread, Mutex and Condition of platform/platform.h, and what is
# built on them). The tools that use them add THREAD_FLAGS to their linker
# flags: the POSIX systems need -pthread, MinGW has it in PLATFORM_LIBS
# already. The library is always compiled with THREAD_FLAGS; a tool links
# these objects only if it calls them.
MODULE_SRCS_common += \
  platform/$(PLATFORM)/thread.cpp \
  util/ordered-pool.cpp \
  util/thread-budget.cpp \
  util/worker-pool.cpp

endif
