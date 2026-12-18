# The sources of common/, shared by the Makefiles of the tools and of the
# tests in common/. The paths are relative to common/; the tools include
# the headers as "common/<path>" with the root of the repository in the
# include path.

COMMON_SRCS = \
  plist/plist.cpp \
  util/bytes.cpp \
  util/file.cpp \
  util/sha.cpp \
  util/text.cpp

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

COMMON_SRCS += \
  platform/windows-error.cpp \
  platform/windows-path.cpp \
  util/glob.cpp \
  $(addprefix platform/$(PLATFORM)/, \
    env.cpp file.cpp handle.cpp init.cpp memory.cpp net.cpp path.cpp \
    terminal.cpp \
    $(if $(filter win32,$(PLATFORM)),native.cpp))

# Threads (Thread, Mutex and Condition of platform/platform.h, and what is
# built on them). Only the tools that use them compile these sources, and
# only they add THREAD_FLAGS to the compiler and linker flags: the POSIX
# systems need -pthread, MinGW has it in PLATFORM_LIBS already.
THREAD_SRCS = \
  platform/$(PLATFORM)/thread.cpp \
  util/ordered-pool.cpp
