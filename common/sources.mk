# The sources of common/, shared by the Makefiles of the tools and of the
# tests in common/. The paths are relative to common/; the tools include
# the headers as "common/<path>" with the root of the repository in the
# include path.

COMMON_SRCS = \
  plist/plist.cpp \
  util/bytes.cpp \
  util/file.cpp \
  util/text.cpp

# The system interface (platform/platform.h): platform/<system>/ has one
# implementation of it. PLATFORM is posix, or win32 if the compiler targets
# MinGW; set it to choose another one. platform/windows-path.cpp holds the
# string rules of Windows paths, which every system builds for the tests.
ifeq ($(origin PLATFORM),undefined)
PLATFORM := $(if $(findstring mingw,$(shell $(CXX) -dumpmachine 2>/dev/null)),win32,posix)
endif
ifeq ($(filter $(PLATFORM),posix win32),)
$(error PLATFORM must be posix or win32, not "$(PLATFORM)")
endif
ifeq ($(PLATFORM),win32)
# The Windows tools are built static, so that they run without the DLLs of
# MinGW, and stripped (-s), which makes codesign.exe 2 MB instead of 14 MB.
PLATFORM_LIBS = -static -s -lws2_32 -lbcrypt
EXE = .exe
else
PLATFORM_LIBS =
EXE =
endif

COMMON_SRCS += \
  platform/windows-error.cpp \
  platform/windows-path.cpp \
  util/glob.cpp \
  $(addprefix platform/$(PLATFORM)/, \
    env.cpp file.cpp init.cpp net.cpp path.cpp terminal.cpp \
    $(if $(filter win32,$(PLATFORM)),native.cpp))
