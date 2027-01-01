# macho-run: build the C++ loader, the helpers of --native and the runtimes.
#   make           unpack the SDK archives in sdks/ (tools/unpack-sdks.sh), then all three; a runtime
#                  only for the architectures and platforms whose SDK is in sdks/
#   make loader    build/loader/macho-run (the first build fetches and builds Unicorn and dynarmic into tmp/, see
#                  src/loader/Makefile; DYNARMIC=0 leaves out dynarmic), with the
#                  symlinks macho-run and macho-binfmt (the interpreter of tools/binfmt.sh) next to this Makefile
#   make native    build/native-runner/*, the helpers of --native for this machine: x86_64 and i386, or arm64 and arm.
#                  NATIVE_ARCHS="arm arm64" LD=ld.lld builds those of another machine
#   make rt        build/macho-runtime/*, built again when a file of src/macho-runtime/ or env.sh changed;
#                  with libc++, libstdc++ and zlib (/usr/lib dylibs of the runtime) unless LIBCXX=0, LIBSTDCXX=0 or ZLIB=0.
#                  The macOS runtimes also get the other open source libraries of /usr/lib and Foundation; one that
#                  cannot be built is left out with a warning. CORE=1 builds core runtimes without them.
#                  OPTLIBS="names" or OPTLIBS=all selects them for every platform, and a failure is an error
#   make rt-all    every runtime again
#   make lto-bridge  build/lto-bridge/libLTO.dylib and lto-helper, with which Apple's ld reads bitcode through the
#                  libLTO.so of this machine, see docs/using/xcode-tools.md. Not part of "make"
#   make check     tests/command-line.sh (--version and files that are no Mach-O binary), self tests: arm64, arm64e,
#                  armv7, x86_64 and i386 in Unicorn (skipped without an SDK), the tests of split-libc.py,
#                  symbol-variants.py, fetch.sh, the emulated arm64 instructions (tests/native-emulate), the
#                  messages to the native helper (tests/native-messages), on Linux
#                  tests/mode.sh (choice of the mode), tests/interface.sh, tests/runtime-choice.sh and
#                  tests/lto-bridge/run.sh, then
#                  native: x86_64 and i386 on an x86_64 Linux host (there also tests/large-files.sh, a 32-bit loader),
#                  arm64, arm64_32 and armv7 on an aarch64 Linux host (armv7 needs a CPU with AArch32). macOS:
#                  Unicorn only; native and rt are skipped there
#   make clean     removes build/ and the symlinks; Unicorn, ld64 and compiler-rt in tmp/ stay
# CXX selects the compiler of the loader (default clang++; make CXX=g++). V=0 hides the output of the ld64 and
# runtime builds and of the downloads (tmp/cctools.log and tmp/<runtime>.log have it in both cases) and the commands
# of make native.

HOST_ARCH := $(shell uname -m)
HOST_OS := $(shell uname -s)
V ?= 1

all: loader native rt

# Every SDK archive in MACHO_RUN_SDK_DIR (default sdks/) is unpacked before an SDK is looked for.
unpack-sdks:
	tools/unpack-sdks.sh "$${MACHO_RUN_SDK_DIR:-sdks}"

rt rt-all check: unpack-sdks

# Symlinks, not scripts: a shell in front of every run of a test program costs as much time as the run.
loader:
	$(MAKE) -C src/loader
	ln -sf build/loader/macho-run macho-run
	ln -sf build/loader/macho-run macho-binfmt

ifeq ($(HOST_OS),Darwin)
# The helpers belong to --native (Linux only); the runtimes are built on Linux and copied (see README).
native:
	@echo "make native: skipped on macOS (the native mode is Linux only)"

rt rt-all:
	@echo "make $@: skipped on macOS (build build/macho-runtime/ on Linux and copy it, see README)"
else
native:
	V=$(V) src/native-runner/build.sh

rt:
	V=$(V) src/macho-runtime/build-all.sh

rt-all:
	V=$(V) src/macho-runtime/build-all.sh -f
endif

lto-bridge: unpack-sdks
	src/lto-bridge/build.sh

# MACHO_RUN_NATIVE is set for every run, so that one from the environment does not turn the Unicorn runs native.
check: loader
	tests/command-line.sh
	MACHO_RUN_NATIVE=0 MACHO_RUN_ARCH=arm64 tests/selftest.sh
	MACHO_RUN_NATIVE=0 MACHO_RUN_ARCH=arm64e tests/selftest.sh
	MACHO_RUN_NATIVE=0 MACHO_RUN_ARCH=armv7 tests/selftest.sh
	MACHO_RUN_NATIVE=0 MACHO_RUN_ARCH=x86_64 tests/selftest.sh
	MACHO_RUN_NATIVE=0 MACHO_RUN_ARCH=i386 tests/selftest.sh
	tests/binfmt-magic.sh
	tests/fetch-test.sh
	tests/source-notices.sh
	python3 tests/split-libc-test.py
	python3 tests/symbol-variants-test.py
	python3 tests/symbol-variants-test.py
	tests/native-emulate/run.sh
	tests/native-messages/run.sh
ifeq ($(HOST_ARCH)-$(HOST_OS),x86_64-Linux)
	MACHO_RUN_NATIVE=1 MACHO_RUN_ARCH=x86_64 tests/selftest.sh
	MACHO_RUN_NATIVE=1 MACHO_RUN_ARCH=i386 tests/selftest.sh
	tests/large-files.sh
endif
ifeq ($(HOST_OS),Linux)
	tests/mode.sh
	tests/interface.sh
	tests/runtime-choice.sh
	tests/lto-bridge/run.sh
endif
ifeq ($(HOST_ARCH)-$(HOST_OS),aarch64-Linux)
	MACHO_RUN_NATIVE=1 MACHO_RUN_ARCH=arm64 tests/selftest.sh
	MACHO_RUN_NATIVE=1 MACHO_RUN_ARCH=arm64_32 tests/selftest.sh
	MACHO_RUN_NATIVE=1 MACHO_RUN_ARCH=armv7 tests/selftest.sh
endif

clean:
	rm -rf build macho-run macho-run-native macho-binfmt

.PHONY: all unpack-sdks loader native rt rt-all lto-bridge check clean
