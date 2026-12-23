# macho-run

macho-run runs Mach-O command-line programs on Linux and [macOS](#running-on-macos). We use it to  
test the Darwin port of GCC. If GCC miscompiles a loop on armv7, you can run the test case on  
an x86_64 PC, compile it again with Clang and compare the results. You don't need an iPhone.

On Linux, macho-run [runs a program on the host CPU](#native-mode) if the binary has an architecture  
that the host runs. Otherwise [Unicorn](https://www.unicorn-engine.org/) emulates the CPU, which is  
much slower.

macho-run has its own Mach-O loader and a small C library. The runtime implements enough of  
libSystem to run Apple's compiler and linker, `clang` and `ld` (ld-prime), from Xcode and the  
Command Line Tools. Most of the other command-line tools of Xcode's toolchain run as well (`ar`, `lipo`, `nm`, `otool`  
without `-tV`, `strip`, `dsymutil`, `clang-format` and more). On Linux, the host CPU runs them natively, without emulation, if the binary has  
a slice for the host's architecture:

- An x86_64 PC runs the x86_64 slice.
- An arm64 host, such as a board, a server or an Android phone with a Linux chroot, runs the arm64  
  slice if its CPU has the instructions that Apple uses.

See [XCODE-TOOLS.md](XCODE-TOOLS.md). The runtime doesn't provide Apple frameworks such as UIKit.

**Only run programs you trust.** A program can read and write your files and start host  
programs with your privileges. This applies in both modes.

## How it works

```text
 Mach-O program: thin or universal, static or dyld-linked
 armv6, armv7, armv7s, armv7k, arm64, arm64e, arm64_32, x86_64, i386; iOS,
 watchOS, tvOS, visionOS, their simulators, Mac Catalyst, macOS

 $ macho-run [--arch A] [--native | --unicorn] program [args]
                                       │
                                       ▼
 ┌──────────────────────────── macho-run: loading ───────────────────────────┐
 │ 1. pick the slice of a universal binary (--arch, --cpu or the host)       │
 │ 2. map the segments of the program                                        │
 │ 3. dyld-linked: map libsystem and the dylibs of /usr/lib and              │
 │    /System/Library that the runtime has (libc++, libz, libresolv,         │
 │    stand-ins), all from build/macho-runtime/<variant>/, and the program's │
 │    own dylibs (@rpath, @loader_path, --lib-dir), each in the program's    │
 │    slice                                                                  │
 │ 4. rebase and bind (opcodes or chained fixups), lazy imports up front;    │
 │    an unresolved import stops here with exit 118                          │
 │ 5. publish images, initializers, TLS and unwind info to the runtime       │
 │ 6. stack with argv and envp (those of the host, plus --env); start in the │
 │    startup code of the runtime, which runs initializers and calls main    │
 └─────────────────┬───────────────────────────────────────┬─────────────────┘
                   │ no native mode, or --unicorn          │ default, or --native
                   ▼                                       ▼
 ┌───────────── Unicorn ─────────────┐   ┌───────────── native ──────────────┐
 │ Emulates the CPU. Runs on any     │   │ Linux only, on the host's own     │
 │ host (Linux or macOS) and runs    │   │ architecture: x86_64 and i386 on  │
 │ every guest architecture above.   │   │ x86_64; arm64, arm64_32 and       │
 │                                   │   │ 32-bit ARM on aarch64.            │
 │ CPU models: 1176, a8, a15, a7,    │   │                                   │
 │ max, haswell and others.          │   │ A helper process (helper32,       │
 │ --check-align checks alignment.   │   │ helper64, helper-x86_64,          │
 │                                   │   │ helper-i386) maps the program     │
 │ Threads take turns on one CPU:    │   │ from shared memfds and runs it on │
 │ each runs N instructions          │   │ the host CPU. seccomp turns each  │
 │ (--slice), then the next one. A   │   │ system call into SIGSYS, and the  │
 │ switch never happens inside the C │   │ handler sends the registers to    │
 │ library. Waits advance the clock. │   │ the loader.                       │
 │ If all threads wait, the program  │   │                                   │
 │ ends with exit 122.               │   │ By default every guest thread     │
 │                                   │   │ runs on its own host thread, so   │
 │                                   │   │ all threads run in parallel on    │
 │                                   │   │ several CPUs. With                │
 │                                   │   │ --green-threads they take turns   │
 │                                   │   │ on one CPU instead, switched by a │
 │                                   │   │ timer.                            │
 └─────────────────┬─────────────────┘   └─────────────────┬─────────────────┘
                   │ svc, syscall, int $0x80               │ SIGSYS
                   └───────────────────┬───────────────────┘
                                       ▼ Darwin system calls and Mach traps
 ┌────────────────────────── macho-run: system calls ────────────────────────┐
 │ Files: open, read, stat and the rest, with Darwin's struct layouts and    │
 │ errno values.                                                             │
 │ Processes: posix_spawn and exec. A Mach-O program runs through macho-run  │
 │ again; a host program starts directly.                                    │
 │ Memory: mmap of anonymous memory and of files, mprotect, munmap (64-bit   │
 │ programs get up to 188 GB), Mach vm_allocate. Also time and threads.      │
 │ An unsupported call stops the program with exit 120.                      │
 └─────────────────────────────────────┬─────────────────────────────────────┘
                                       ▼
                              Linux or macOS host
```

## Native mode

On Linux, the program runs on the CPU of the host when it can. Unicorn is the fallback.

| Call | Mode |
|---|---|
| `macho-run program` | native if the program has an architecture that the host runs, else Unicorn |
| `--native` | native or an error, never Unicorn |
| `--unicorn` | always Unicorn |
| `--gdb`, `--check-align`, `--cpu`, `--max-insns`, `--slice` | Unicorn, unless `--native` is given |
| `--arch NAME` | native if the host runs NAME, else Unicorn |

`--native` and `--unicorn` are mutually exclusive, and `--native` rejects `--gdb`. It ignores the  
other options that would select Unicorn.

Unicorn is selected without `--unicorn` only if it is known before the start that the native mode  
cannot work: the program has no slice for the host, it is 32-bit ARM and the CPU has no AArch32, it  
is arm64e and the CPU has no pointer authentication (FEAT_PAuth), a segment lies below  
`vm.mmap_min_addr`, or the host is a Mac. The loader then says why on stderr, once:

```text
macho-run: arm64 program on an x86_64 host: running in Unicorn (much slower).
```

`MACHO_RUN_QUIET=1` in the environment turns off this line and the CPU warning below. Errors are  
still reported.

The messages of the loader have colors only when stderr is a terminal. `NO_COLOR=1` turns them off.

A universal x86_64 and arm64 binary runs its x86_64 slice natively on an x86_64 host. Its arm64 slice  
needs `--arch arm64` and runs under Unicorn.

A program that the guest starts gets the mode chosen again for its own file: a native program can  
start one for another architecture, which then runs under Unicorn. `--native` and `--unicorn` apply  
to the children too.

### Missing CPU features

Clang builds arm64 code for macOS, Mac Catalyst and the simulators for the Apple M1, which has  
instructions that older ARMv8 CPUs lack. On such a CPU, the native mode emulates those of LSE (atomics  
such as `ldadd`, `swp`, `cas` and `casp`), RCpc and RCpc2 (`ldapr`, `ldapur`, `stlur`), DotProd (`udot`,  
`sdot`), SHA3 (`eor3`, `bcax`, `rax1`, `xar`), RDM (`sqrdmlah`, `sqrdmlsh`), FP16 (arithmetic with half  
precision), FHM (`fmlal`, `fmlsl`), FCMA (`fcmla`, `fcadd`) and JSCVT (`fjcvtzs`). Before a program for  
these platforms starts natively, the loader warns about the features that are missing. This is the  
warning on an ARMv8.0 CPU such as the RK3399:

```text
macho-run: Your CPU lacks LSE, RCpc, RCpc2, DotProd, SHA3, RDM, FP16, FHM, FCMA and JSCVT. macho-run emulates these instructions (slower).
An ARMv8.4+ host CPU is recommended. Use --unicorn to emulate a compatible CPU (much slower).
```

The loader does not scan the program, so the warning does not mean that it uses the instructions. The  
program runs anyway.

An emulated instruction takes about 4 us on the Cortex-A72 and 7 us on the Cortex-A53 of an RK3399.  
A program that executes very many of them, such as one that counts references in a loop, is slow. The  
emulation has these limits:

- An emulated instruction with an unaligned address raises `SIGBUS`. The M1 accepts such an address within  
  16 bytes (LSE2).
- Clang compiles atomic loads and stores of 16 bytes for the M1 to `ldp` and `stp`, which are atomic  
  only with LSE2. On a CPU without it, another thread can see half of a store. These instructions do not  
  trap, so macho-run cannot help.
- A loop of `ldxr` and `stxr` with one of the emulated instructions in between never ends. Compilers do  
  not generate that.
- An emulated atomic can wait for a long time while another core changes the same word in a loop of `ldxr`  
  and `stxr` without a pause (up to 90 ms measured on the RK3399). The signals of the thread wait too.
- Floating-point exceptions that a program has enabled to trap do not raise a signal in an emulated  
  instruction. The bits of FPSR are set.
- A CPU without FP16 does not keep the bit FZ16 of FPCR. A program that sets it to flush half-precision  
  subnormal numbers to zero still gets subnormal numbers.
- Code in memory that is executable but not readable is not emulated on a CPU that enforces this (EPAN),  
  because macho-run has to read the instruction. The program gets the `SIGILL`.

An x86_64h program needs AVX, AVX2, FMA, F16C, BMI1, BMI2, LZCNT and MOVBE  
(Haswell or later). Without them it ends with status 118 before it starts: Unicorn has no AVX, and a  
CPU without LZCNT runs the instruction as BSR, with wrong results. A universal binary with a plain  
x86_64 slice runs that one.

A `SIGILL` without a handler of the program ends it with status 111. The message gives the  
instruction and, for x86, the feature that it needs when the loader knows it.

### Hosts and programs

On x86_64 Linux, x86_64 and i386 binaries run natively. i386 needs a kernel that runs 32-bit  
programs (`CONFIG_IA32_EMULATION`). On aarch64 Linux you can run arm64, [arm64e](#arm64e-and-pointer-authentication) and arm64_32 binaries. For  
32-bit ARM code you also need a CPU with AArch32 and a kernel built with `CONFIG_COMPAT`. On older  
ARMv8 boards, compile arm64 macOS programs with `-mcpu=generic` to avoid instructions that Clang  
emits for its default Apple M1 target and that have to be emulated.  
See [missing CPU features](#missing-cpu-features).

A 32-bit macho-run runs 32-bit programs natively: i386 on an x86 kernel and 32-bit ARM on an ARM  
one, 32-bit or 64-bit. 64-bit programs run under Unicorn, and `--native` refuses them with status 118.  
The helper of a 32-bit program lies at 0xa0000000, also with a 64-bit macho-run. A program cannot  
map anything from there up, and one with a fixed segment there runs under Unicorn. A 32-bit  
macho-run also has at most 4 GB of addresses for the memory of the program and its own.

arm64_32 programs run in the same helper as arm64 programs. The loader keeps all of their memory below 4 GB,  
as under Unicorn. A branch to an address with garbage in the upper half, which Clang emits for an  
indirect `goto`, continues at the lower half, as on the processor of a watch. On a universal watchOS  
binary, the native mode picks the arm64_32 slice over armv7k.

A helper process maps the program into memory shared with the loader. When the program makes  
a system call, seccomp traps it and the helper passes the registers to the loader. Both modes  
use the same system call handlers and C library. Each guest thread is a thread of the helper with  
a channel of its own to a thread of the loader.

The kernel refuses a mapping below `vm.mmap_min_addr`. A static armv7, armv7k or arm64_32 program  
starts at 0x1000 or 0x4000, and every i386 program at 0x1000. Many hosts have a higher limit (Android  
sets 32768, Arch Linux and Ubuntu 65536). The loader moves a PIE program above the limit, as dyld  
would slide it. Other programs run under Unicorn, and `--native` refuses them with status 118. Lower  
the limit as root (`sysctl vm.mmap_min_addr=4096`), or link the program with `-pagezero_size 0x10000`.  
`EMU_LDFLAGS="-pagezero_size 0x10000" tests/selftest.sh` builds the static test programs that way.  
`EMU_NATIVE=1 EMU_ARCH=i386 tests/selftest.sh` does this by itself when the limit is above 4096.

Native mode runs [threads](#threads), up to 64 as under Unicorn. It ignores `--max-insns` and  
`--check-align`. Use `--timeout` to stop a runaway test. The host CPU determines which  
instructions work, apart from the [emulated](#missing-cpu-features) ones.  
Without a [signal handler](#signals) of the program, `SIGILL` gives 111, `SIGSEGV` and `SIGBUS` give 112,  
and `SIGFPE` and `SIGTRAP` give 121. For a memory fault, rerun under Unicorn to distinguish a bad read from a  
write or fetch.

## Run a first test on Linux

Start in the directory containing this README. For this example, put an unpacked iPhoneOS SDK  
with arm64 support in `sdks/`. A symlink such as `sdks/iPhoneOS27.3.sdk` works too.  
An SDK archive in `sdks/` (`.tar.xz`, `.tar.gz`, `.tar.bz2`, `.tar.zst`, `.tar` or `.zip`, such as the  
packages of OSXCross) works as well: `make`, `make rt` and `make check` unpack it first with  
`tools/unpack-sdks.sh`, into the directory named in the archive. They skip an archive that is already  
unpacked and unpack it again when the archive changed. A directory or link that you put there yourself is  
never replaced.

You'll need Bash with `wait -n`, Git, Make, CMake, Python 3, a C++14 compiler and a recent LLVM  
release with `clang`, `clang++` and `llvm-ar` in `PATH`. With its own Unicorn build, the loader also  
links against `libatomic`.

On Debian and Ubuntu, install the build dependencies with

```sh
sudo apt update
sudo apt install build-essential git cmake python3 clang llvm lld \
  libxml2-dev uuid-dev zlib1g-dev
```

The first build downloads compiler-rt, libunwind, cctools-port and libtapi into `tmp/`, and Unicorn  
if the system has none (see below).  
Use a released Clang version since the build looks up the corresponding `llvmorg-<version>` tag.  
The build skips cctools-port and libtapi if `xcrun -f ld` finds ld64 with TAPI support and the  
architecture, as in OSXCross with the `stable` or `latest` flavor. lld does not work. Set  
`LD64=<path>` to use a particular ld64.

If `pkg-config` finds Unicorn 2.1 or newer (for example `pacman -S unicorn` or  
`brew install unicorn`), the loader takes its headers and does not build its own. It loads  
`libunicorn.so.2` (`libunicorn.2.dylib` on macOS) with `dlopen` when it first needs Unicorn.  
`--native` never loads it, so a host without Unicorn can run native programs. If the library is  
missing, the loader prints an error. Set `EMU_UNICORN_LIB=<path>` to load a library from another  
location. `make UNICORN_DLOPEN=0 loader` links the system library at build time instead.  
Without a system Unicorn, the build compiles Unicorn 2.1.4 and links it statically.  
`make UNICORN_SYSTEM=0 loader` builds 2.1.4 even with a system Unicorn.

```sh
make -j"$(getconf _NPROCESSORS_ONLN)" loader
export EMU_ARCH=arm64
src/macho-runtime/build.sh

tests/clang-ref -O2 -c tests/selftest/print.c -o tmp/print.o
tests/link-static -o tmp/print tmp/print.o
./macho-run --clean-env --env TEST=1 tmp/print hello
```

On an x86_64 host, this arm64 program runs under Unicorn, and the loader says so on stderr.  
The first line of the output should read `argc=2 argv1=hello env=TEST=1`. The last line, `atexit`, comes from  
a handler that [print.c](tests/selftest/print.c) registers before it calls `printf`.

To try your own test case, replace `tests/selftest/print.c` with your source file. To test GCC, replace  
the compile command with your cross-compiler's `-c` command and keep the link step the same.  
`tests/link-static` adds the startup code, `libc.a` and compiler-rt's builtins. To test GCC's  
builtins as well, pass `--helpers=/path/to/libgcc.a` to `tests/link-static`.

If you already have a Mach-O executable, run `./macho-run ./program [args...]`. The loader  
reads the architecture from the executable. `EMU_ARCH` and `EMU_PLATFORM` tell the build and test  
scripts what to compile.

## Running on macOS

A macOS host only emulates: the loader runs every program under Unicorn, also one that the Mac  
could run itself, so programs run slowly. It says so on stderr unless you pass `--unicorn`, and  
rejects `--native` with exit status 2.

With Xcode or its Command Line Tools installed and `cmake` in your `PATH`, build the loader on  
the Mac. Without Unicorn from Homebrew, the first build downloads and compiles it.  
[src/loader/Makefile](src/loader/Makefile) says how to cross build it on Linux with OSXCross.

```sh
make -j"$(getconf _NPROCESSORS_ONLN)" loader
```

You can now copy the statically linked `tmp/print` from the [Linux example](#run-a-first-test-on-linux)  
to the same path on the Mac and run it without an iPhoneOS SDK.

```sh
./macho-run --clean-env --env TEST=1 tmp/print hello
```

For dynamically linked programs, run `make rt` on Linux and copy `build/macho-runtime/` to the  
same location on the Mac. On macOS, `make` skips the runtimes and native helpers.

To run the arm64 self-tests, run `EMU_RUN=macho-run EMU_ARCH=arm64 tests/selftest.sh` on Linux  
first. Copy `tmp/selftest-arm64/` along with the runtime, keeping the executable bits. Then  
run this on the Mac, and likewise for other architectures.

```sh
EMU_PREBUILT=1 EMU_RUN=macho-run EMU_ARCH=arm64 tests/selftest.sh -v
```

`EMU_PREBUILT=1` reuses the Mach-O binaries. You can ignore the SDK lookup warning in this mode.  
The script still builds a local copy of `print.c` with `cc` to compare its output.  
`EMU_ONLY=<regex>` runs only the tests whose name matches.

Some tests fail on a macOS host. The loader has no pseudo terminals, terminal settings or  
extended attributes there. `kqueue` reports no vnode events, the process and system queries  
(`sysctl`, `task_info`) are incomplete, and tests that expect users in `/etc/passwd` fail.

## Pick an SDK

[env.sh](env.sh) selects the newest SDK for the platform whose libSystem stub lists the requested  
architecture. Set `EMU_SDK_DIR=<dir>` to search another directory. To pin an SDK, point it at a  
directory containing just that SDK. Use `CLANG_DIR=<dir>` to select the LLVM bin directory.

| `EMU_ARCH` | Default target | Example SDK | Default Unicorn CPU |
|---|---|---|---|
| `armv6` | iOS | `iPhoneOS4.2.sdk` | `1176` |
| `armv7` (default) | iOS | `iPhoneOS11.4.sdk` | `a8` |
| `armv7s` | iOS | `iPhoneOS11.4.sdk` | `a15` |
| `armv7k` | watchOS | `WatchOS27.3.sdk` | `a7` |
| `arm64_32` | watchOS | `WatchOS27.3.sdk` | `max` |
| `arm64` | iOS and iPadOS | `iPhoneOS27.3.sdk` | `max` |
| `arm64e` | macOS | `MacOSX27.3.sdk` | `max` |
| `x86_64` | iOS Simulator | `iPhoneSimulator27.2.sdk` | `haswell` |
| `i386` | macOS | `MacOSX10.12.sdk` | `penryn` |

For armv6 you need an iPhoneOS SDK older than 6.0. For armv7 and armv7s use one older than 16.0.  
For i386 you need a MacOSX SDK of 10.13 or older. i386 runs for macOS only.  
The runtime for arm64e exists for macOS only (see [arm64e](#arm64e-and-pointer-authentication)).  
`arm64_32` runs AArch64 instructions with 32-bit pointers. The loader keeps its mappings below 4 GB.

On arm64 and x86_64, set `EMU_PLATFORM` to build for another platform. x86_64 supports the  
simulators, Mac Catalyst and macOS. Both Mac targets use the MacOSX SDK.

| Platform | Device | Simulator |
|---|---|---|
| iOS | `ios` | `ios-sim` |
| tvOS | `tvos` | `tvos-sim` |
| watchOS | `watchos` | `watchos-sim` |
| visionOS | `xros` | `xros-sim` |
| Mac Catalyst | `macabi` | |
| macOS | `macos` | |

To build and test the arm64 macOS runtime on Linux, run these commands in a subshell so the  
settings don't carry over to the next test.

```sh
(
  export EMU_ARCH=arm64 EMU_PLATFORM=macos
  src/macho-runtime/build.sh && EMU_RUN=macho-run tests/selftest.sh -v
)
```

## Build and test the emulator

`make` builds the C++ loader, the native helpers and every runtime whose SDK is in `sdks/` (on macOS only the loader).  
The helpers need `clang` and `ld.lld` in `PATH`. You can override them with `CC=<path>` and `LD=<path>`.

| Command | What it builds |
|---|---|
| `make loader` | `build/loader/macho-run` and the symlinks `macho-run` and `macho-binfmt`. Clang builds it by default. Use `make CXX=g++ loader` to build with GCC. |
| `make helpers` | The four Linux helpers in `build/native-runner/`. |
| `make rt` | Missing runtimes and those whose sources or `env.sh` changed. The compiler and linker commands are also in `tmp/<variant>.log`. |
| `make rt-all` | All available runtimes. Use this after switching SDKs or compilers. |
| `make rt OPTLIBS=all` | The runtimes with the [optional libraries](#optional-libraries). |
| `make rt LIBCXX=0 ZLIB=0` | The runtimes without libc++ and zlib. Both are built by default (see [Dynamic linking](#dynamic-linking)) and take about 10 s per runtime longer (36% on iPhoneOS 11.4: 1:01 min without, 1:23 min with, for armv7, armv7s and arm64). Use `make rt-all` to add them to runtimes that already exist. |
| `make V=0` | The same as `make`, without the output of the ld64 and runtime builds and of the downloads. |
| `make clean` | Removes `build/` and keeps the downloads and tools in `tmp/`. |

On Linux with just one SDK, run the self-tests for your target directly.

```sh
EMU_RUN=macho-run EMU_ARCH=arm64 tests/selftest.sh -v
```

`make check` runs arm64, arm64e, armv7, x86_64 and i386 under Unicorn. On x86_64 Linux it also runs x86_64  
natively, on aarch64 Linux arm64, arm64_32 and armv7 (armv7 needs a CPU with AArch32, such as the RK3399).  
On Linux it also runs [mode.sh](tests/mode.sh), the tests of the choice between the two modes.  
[native-emulate/run.sh](tests/native-emulate/run.sh) tests the decoder of the arm64 instructions that the  
native mode knows. On aarch64 Linux it also compares their emulation with the instructions of the CPU  
and tests the memory order of the emulated atomics.  
`make check` builds the loader but leaves the runtimes and helpers alone. A target without an SDK is  
skipped. On a Mac, use the [prebuilt tests](#running-on-macos).

The tests deliberately crash some programs. [selftest.sh](tests/selftest.sh) checks their exit codes  
and saves the executables, compiler and linker logs, stdout and stderr in `tmp/selftest-<arch>/`  
(with a `-native` suffix for native runs). Use `SELFTEST_OUT=<dir>` to keep runs for different  
platforms separate. To add a regression test, put the source in [tests/selftest/](tests/selftest/)  
and add the expected status to the appropriate table in the script.

## Release packages

`tools/release.sh` builds packages for x86_64, i386, arm64 and armv7 Linux on an x86_64 Linux PC.  
The programs in them are static (glibc 2.41 of Debian 13), contain Unicorn and need Linux 3.2 (arm64:  
3.7) or newer, whatever the distribution. The script needs no root and no Docker, only Clang, lld, the LLVM tools,  
`cmake`, `make`, `git`, `curl`, `ar`, GNU `tar`, `xz` and `python3`. It downloads the  
[open macOS SDK](https://github.com/tpoechtrager/osxcross-open-sdk), packages of Debian, Unicorn and the  
sources of the runtime.

```sh
tools/release.sh
```

The packages go to `build/release/`, as `.tar.xz` and `.deb`, with their checksums in `SHA256SUMS`.  
They contain the runtimes for x86_64, arm64, arm64e and i386 macOS. Programs for other architectures and  
platforms run only if they are statically linked.

| Option | Meaning |
|---|---|
| `--open-sdks <dir>` | The newest open SDKs in this directory, such as `out/` of a checkout of osxcross-open-sdk, instead of the released ones: `MacOSX26.*-open-sdk-*.tar.xz` and `MacOSX10.13-open-core-sdk-*.tar.xz`. |
| `--local-sdks` | A runtime for every SDK in `sdks/`. The files have `-local-sdks` in their names. Do not publish them, they were built with Apple's SDKs. |
| `--hosts x86_64,arm64` | Only these hosts (default: all four). |
| `--formats deb` | Only these formats (`tar.xz`, `deb`). |
| `--version 1.0` | The version (default: the date of the last commit). |
| `--output <dir>` | Another directory for the packages. |

To install a package, use one of these:

```sh
sudo tar -xJf macho-run-<version>-linux-x86_64.tar.xz -C /opt
sudo dpkg -i macho-run-<version>-linux-x86_64.deb
```

Both put the files into `/opt/macho-run`. The `.deb` also makes `/usr/bin/macho-run`. With the  
`.tar.xz`, run `/opt/macho-run/macho-run` or make that link yourself. The file `SOURCES` in the package  
lists the commit and the origin of the sources, and `licenses/` has the license texts.  
`/opt/macho-run/tools/binfmt.sh` lets the kernel [run Mach-O files directly](#run-mach-o-files-directly).

A static glibc would load name service modules from the system, so these programs look up host names  
only in `/etc/hosts` and DNS. Names that only other modules know, such as mDNS names, are not found.

## Dynamic linking

For a dynamically linked program the loader maps `build/macho-runtime/<variant>/libsystem`  
in place of Apple's libSystem. Clang builds this image against the SDK headers so the data  
types and structure layouts match the target. You don't need the SDK to run the binary.

For arm64 and x86_64, the loader checks `LC_BUILD_VERSION` for the platform. For example, an  
arm64 macOS executable uses `arm64-macos/libsystem` if present. If the platform image is missing,  
the loader falls back to `arm64/libsystem` or `x86_64/libsystem`. If a macOS symbol is missing,  
check that you built the macOS runtime first. i386 programs use `i386-macos/libsystem`.

Programs and dylibs for macOS 10.4 and 10.5 have no `LC_DYLD_INFO`. The loader binds them through the  
indirect symbol table and the external relocations, and rebases a dylib through its local relocations.  
A program for macOS before 10.8 starts in `crt1.o` of the SDK (`LC_UNIXTHREAD`). The loader calls its  
`main` directly, as for armv6.

The loader follows the install name, expanding `@executable_path`, `@loader_path` and `@rpath`.  
Use `--lib-dir` to supply extra search directories. You can try this with the arm64 self-test  
that copies an executable away from its dylib.  
As dyld does, the loader first tries the file name in each directory of `DYLD_LIBRARY_PATH`, and after  
the install name and `--lib-dir` the file name in each directory of `DYLD_FALLBACK_LIBRARY_PATH`  
(default `/usr/local/lib:/usr/lib`; `/usr/lib` also means the runtime directory). Both variables come from  
the environment that the program starts with (that of the host and `--env`); `setenv` in the program changes nothing.

```sh
./macho-run tmp/selftest-arm64/nodylib/dylib-main
# exits with 118 because @rpath/libselfdy.dylib is missing
./macho-run --lib-dir tmp/selftest-arm64 tmp/selftest-arm64/nodylib/dylib-main
# exits with 0
```

The loader resolves even lazy imports before `main`. An `undefined symbol` error can therefore  
come from a function you never call. Missing weak imports resolve to zero, and a missing dylib linked  
with `-weak_library` is not loaded. Symbols that a dylib re-exports, with `LC_REEXPORT_DYLIB` or with  
`-reexported_symbols_list`, are found in the dylib that defines them. Weak definitions, such as C++  
inline functions and templates, are bound to one definition in all images: the first non-weak one in  
load order, else the first weak one. A program's `operator new` therefore replaces the one of libc++.

### dlopen and the image list

`dlopen`, `dlsym`, `dlclose`, `dlerror` and `dladdr` work in Unicorn and native mode. The loader maps  
and binds the image and its dependencies; the runtime then runs their initializers. `dlopen` takes a  
path, the install name of a loaded image, or a name with `@rpath`, `@loader_path` (the directory of the  
image that calls `dlopen`) or `@executable_path`, and opens dylibs and bundles. `dlopen(NULL, ...)`  
returns `RTLD_DEFAULT`.

| Mode or handle | Behavior |
|---|---|
| `RTLD_LAZY`, `RTLD_NOW` | Both bind every import at once. A missing import makes `dlopen` fail. |
| `RTLD_GLOBAL` (default), `RTLD_LOCAL` | A local image is not searched by `RTLD_DEFAULT` and flat lookups. |
| `RTLD_NOLOAD` | Returns the handle of a loaded image, else `NULL`. |
| `RTLD_NODELETE` | The image stays loaded after the last `dlclose`. |
| handle of `dlopen` | `dlsym` searches the image, then its dependencies (breadth first). |
| `RTLD_DEFAULT`, `RTLD_MAIN_ONLY` | All global images in load order, then libSystem; only the program. |
| `RTLD_NEXT`, `RTLD_SELF` | The images after the caller's, or from it on, then libSystem. |

`dlopen` counts references. The last `dlclose` runs the destructors and `atexit` functions that the  
image registered and its `__mod_term_func` functions. The loader then unmaps the image and the  
dependencies that no other image needs. Images of the launch stay loaded. Error messages follow  
dyld's form, for example `dlsym(RTLD_DEFAULT, foo): symbol not found`. `dladdr` gives the image path,  
its mach header and the nearest symbol (from the symbol table, also local ones).

`_dyld_image_count`, `_dyld_get_image_header`, `_dyld_get_image_name` and  
`_dyld_get_image_vmaddr_slide` list the images of `dlopen` too. Callbacks of  
`_dyld_register_func_for_add_image` run for the loaded images and before the initializers of each new  
one; those of `_dyld_register_func_for_remove_image` run at `dlclose`. The C library image is listed  
as `/usr/lib/libSystem.B.dylib`.

Dylibs loaded at launch can replace functions with a `__DATA,__interpose` section, as with dyld. The  
replacement applies to the imports of all other images, including those of `dlopen`. Inside the C  
library image only the calls of the functions in  
[interposable.c](src/macho-runtime/dyld/interposable.c) reach it: `malloc`, `calloc`, `realloc`,  
`reallocf`, `free`, `valloc`, `posix_memalign`, `aligned_alloc`, `malloc_size`, `malloc_good_size`, `memcpy`,  
`memmove`, `memset`, `strcpy`, `strncpy`, `strcat` and `strncat`.  
So the memory that `strdup`, `getline` or `realpath` return comes from a replaced `malloc`, as on  
macOS, where these calls cross from libsystem_c to libsystem_malloc. The checked `__strcpy_chk` and  
`__strcat_chk` (what the SDK headers make of `strcpy` and `strcat`) call `memmove`, as on macOS, so that an  
AddressSanitizer runtime sees the access. The other calls inside the C  
library keep its own functions. As on macOS 26, `dlsym` returns the replacement for every handle, also  
to the interposer itself.

There is no dyld and no dyld shared cache. `_dyld_get_shared_cache_uuid` returns false,  
`_dyld_get_shared_cache_range` returns `NULL` and `dyld_shared_cache_iterate_text` returns -1. The  
loader maps a page of its own with a mach header of type `MH_DYLINKER` (install name `/usr/lib/dyld`,  
one `__TEXT` segment), which `_dyld_get_dyld_header` returns; AddressSanitizer looks for it. Also  
there: `_dyld_get_image_slide`, `getsectiondata`, `getsegmentdata`, `_NSGetArgc`, `_NSGetArgv`,  
`_NSGetProgname` and `_NSGetMachExecuteHeader`.

Not supported: symbols with a resolver function (`EXPORT_SYMBOL_FLAGS_STUB_AND_RESOLVER`), which are  
reported as not found; interposing by the program itself and `DYLD_INSERT_LIBRARIES`. The table for  
thread-local variables has 256 entries for the whole run: entries of unloaded images are not reused.

A dylib below `/usr/lib` that the loader does not find at its path or in `--lib-dir` is taken  
from the runtime directory by its file name. `build.sh` builds these:  

| File | Built | Contents |
|---|---|---|
| `libresolv.9.dylib` | always | `res_9_ninit` (fails), `res_9_getservers` and `res_9_ndestroy` (do nothing). |
| `libxar.1.dylib` | always | The 19 functions that `ld-classic` of the Command Line Tools imports. They fail (null pointer or -1): no archive can be opened. |
| `libc++.1.dylib`, `libc++abi.dylib` | unless `LIBCXX=0`, every variant | libc++ and libc++abi of the llvm-project version of your Clang, configured like the SDK's. `libc++.1.dylib` re-exports `libc++abi.dylib`. Exceptions: DWARF (arm64, arm64_32, armv7k, x86_64) or SjLj (armv6, armv7, armv7s). |
| `libz.1.dylib` | unless `ZLIB=0`, every variant | zlib 1.3.1, from the pinned tarball of zlib.net. |
| `libobjc.A.dylib` | arm64, arm64e, arm64_32 and x86_64 unless `OBJC=0` or `LIBCXX=0` | The [Objective-C runtime](#objective-c-and-corefoundation). |
| `CoreFoundation` | arm64 and x86_64 macOS unless `COREFOUNDATION=0` | [CoreFoundation](#objective-c-and-corefoundation) of swift-corelibs-foundation. |
| `SystemConfiguration` | with `CoreFoundation` | The `kSCPropNetProxies*` keys and `SCDynamicStoreCopyProxies`, which returns an empty dictionary: there are no system proxies. |
| `libobjc.A.dylib`, `Foundation`, `CoreFoundation`, `CoreAnalytics` | where the two above are not built; 32-bit ARM only `libobjc.A.dylib` | Stand-ins for the libraries that [Xcode's ld](XCODE-TOOLS.md) imports. They are found by their file name, also below `/System/Library/`. `CoreAnalytics` is always a stand-in, and `Foundation` without `OPTLIBS=foundation` ([Foundation](#foundation)). |
| `SystemConfiguration`, `CoreServices` | arm64 and x86_64 macOS | Stand-ins that programs link by default, such as curl: `SCDynamicStoreCopyProxies` returns no dictionary, `CoreServices` is empty. |

`make` fetches `libcxx`, `libcxxabi` and `libc` of llvm-project into `tmp/` on the first build (not with `LIBCXX=0`).  
With `LIBCXX=0` or `ZLIB=0` a program that needs `/usr/lib/libc++.1.dylib` fails with status 118 and a  
message that names the option. [libcxx.cpp](tests/selftest/libcxx.cpp) and  
[zlib.c](tests/selftest/zlib.c) run in `selftest.sh` when the runtime has the dylibs.  

#### Optional libraries

`OPTLIBS` adds open source libraries of `/usr/lib` to the runtimes. It is off by default. The value is  
`all` or names from the table, separated by spaces or commas:

```sh
make rt OPTLIBS="ncurses edit"
make rt-all OPTLIBS=all
```

`make rt` builds a runtime again when its configuration changes: the SDK, `OBJC`, `COREFOUNDATION`, `LIBCXX`,  
`ZLIB` or the selected libraries, so a build without `OPTLIBS` removes them. It also builds a runtime again  
whose last build failed. The sources are archives that are downloaded into `tmp/optlibs/`, checked against  
their SHA-256 and unpacked anew for each build. A library whose stub the SDK of a platform does not have is  
skipped there. A program linked against the SDK finds the library in the runtime directory.

| Name | Files | Source and license | Contents |
|---|---|---|---|
| `iconv` | `libiconv.2.dylib` | The `iconv` of the runtime's C library (`libc/locale/iconv.c`), no third party code. | The encodings and names of the C library's `iconv`, listed below; `iconv_canonicalize` gives the first name that the library has for an encoding. |
| `ncurses` | `libncurses.5.4.dylib` (also as `libcurses`, `libtermcap`), `libform.5.4`, `libmenu.5.4`, `libpanel.5.4` | [ncurses](https://invisible-island.net/ncurses/) 6.5, MIT-style license (X11) | ABI 5 with wide characters, and the `$NCURSES60` names of macOS 15 where the SDK has them. Uses the terminfo database of the host (`/etc/terminfo`, `/lib/terminfo`, `/usr/share/terminfo`, with directories named by letter or by hex code, and `TERMINFO`, `TERMINFO_DIRS`, `~/.terminfo`); `xterm`, `xterm-256color` and `vt100` are built in when the host has `tic`. In programs of SDKs up to macOS 14 that use the wide `WACS_` constants or `add_wchnstr` and `in_wchnstr` on a 64-bit runtime, the size of `cchar_t` does not match. |
| `edit` | `libedit.3.dylib` (also as `libreadline`) | [libedit](https://thrysoee.dk/editline/) 20260512-3.1, BSD | NetBSD's editline with its readline interface, not GNU readline. Selects `ncurses` too. |
| `bz2` | `libbz2.1.0.dylib` | [bzip2](https://sourceware.org/bzip2/) 1.0.8, BSD-style (bzip2 license) | |
| `lzma` | `liblzma.5.dylib` | liblzma of [XZ Utils](https://tukaani.org/xz/) 5.8.5, 0BSD | The SDKs have no `lzma.h`; programs bring their own headers. |
| `expat` | `libexpat.1.dylib` | [Expat](https://libexpat.github.io/) 2.11.0, MIT | |
| `ffi` | `libffi.dylib` | [libffi](https://sourceware.org/libffi/) 3.8.3, MIT | Without Apple's `ffi_find_closure_for_code_np`. Not built for arm64e. |
| `sqlite3` | `libsqlite3.dylib` | [SQLite](https://sqlite.org/) 3.55.0, public domain | With FTS3 to FTS5, R-tree, column metadata, snapshots, unlock notification and loadable extensions; without the locking styles of macOS (`flock`, AFP, proxy files). |
| `xml2` | `libxml2.2.dylib` | [libxml2](https://gitlab.gnome.org/GNOME/libxml2) 2.13.9, MIT | The last series with the ABI of `libxml2.2`, without the DocBook functions. Other encodings come from `libiconv.2`, not ICU: only those of the C library. |
| `curl` | `libcurl.4.dylib` | [curl](https://curl.se/) 8.24.0, curl license, with TLS from [LibreSSL](https://www.libressl.org/) 4.4.1 (OpenSSL, SSLeay and ISC licenses) | Also built for platforms whose SDK has no libcurl (iOS). Without the other optional libraries of curl but zlib (none with `ZLIB=0`), without HTTP/2 and without the system proxy lookup of macOS. See below for HTTPS. |
| `foundation` | `Foundation`, `CoreFoundation` (frameworks) | [darling-foundation](https://github.com/darlinghq/darling-foundation) (LGPL-2.1), [darling-corefoundation](https://github.com/darlinghq/darling-corefoundation) (APSL 2.0, MPL-2.0) and [darling-swift-corelibs-foundation](https://github.com/darlinghq/darling-swift-corelibs-foundation) (Apache-2.0), at pinned commits | For x86_64 and arm64 macOS. See [Foundation](#foundation). |

The `libcurl` of `OPTLIBS=curl` verifies the certificate and the host name of HTTPS servers by  
default. LibreSSL is linked into it and exports nothing, so a program may bring its own OpenSSL. The  
random numbers are those of the runtime, which takes them from the host. The CA certificates are  
those of the host: the first of `/etc/ssl/certs/ca-certificates.crt`,  
`/etc/pki/tls/certs/ca-bundle.crt` and `/etc/ssl/cert.pem` that exists, else the directory  
`/etc/ssl/certs`. `CURL_CA_BUNDLE`, `SSL_CERT_FILE` and `SSL_CERT_DIR` choose others, as for the  
`curl` tool, and `CURLOPT_CAINFO` or `CURLOPT_CAPATH` of the program replace all of them. Without  
any certificates the connection fails with `error adding trust anchors`; verification stays on. Apple's  
Keychain and `openssl.cnf` are not used.

### C++ libraries and ARM exceptions

Choose one way to provide the C++ standard library for your program.

- Link GCC's libstdc++ statically.
- Provide `libstdc++.6.dylib` and its dependencies at runtime.
- Link against the libc++ of the emulator's runtime (built unless `LIBCXX=0`).

| Architecture | Exception handling | Compiler flags |
|---|---|---|
| armv6, armv7, armv7s | SjLj (setjmp/longjmp) | No extra flag required for unwinding |
| armv7k | DWARF with LLVM's libunwind | `-femit-dwarf-unwind=dwarf-only` |
| arm64, arm64e, arm64_32 | DWARF with LLVM's libunwind | No extra flag required for unwinding |

**Why armv7k needs DWARF-only output.** Its libunwind cannot read compact unwind information.  
When a function has compact unwind information, ld64 drops its DWARF entries. The flag keeps  
the DWARF entries that libunwind needs.

**Older iPhoneOS SDKs** have two limitations that affect the runtime build and self-tests.

- **armv6:** The 4.2 SDK's C headers are too old. The runtime uses headers from the newest  
  iPhoneOS SDK that still supports armv7. Its armv6 dylibs use a flat namespace so functions  
  missing from the 4.2 libSystem stub resolve by name in the runtime's libsystem.
- **armv6 and armv7:** Neither SDK provides a usable libc++. The self-test compiles with  
  headers from llvm-project and links against the dylibs in the runtime directory.

### Objective-C and CoreFoundation

On arm64, arm64e, arm64_32 and x86_64, `make rt` builds an Objective-C runtime into the runtime directory, and for macOS  
also CoreFoundation. A program built with Apple's Clang and linked against the SDK's `libobjc` or  
`CoreFoundation.framework` runs with them. [objc-basic.m](tests/selftest/objc-basic.m) and  
[cf-basic.c](tests/selftest/cf-basic.c) print the same as on macOS 26.

The Objective-C runtime ([src/macho-runtime/objc/](src/macho-runtime/objc/)) is written for macho-run. It  
reads the metadata that Clang emits for Apple's modern runtime (`__objc_classlist`, `__objc_catlist`,  
`__objc_selrefs`, relative method lists) from each image that the loader maps.

- Classes, metaclasses, categories, protocols, `+load`, `+initialize`, `super`, `respondsToSelector:`,  
  `+resolveInstanceMethod:`, `-forwardingTargetForSelector:`, `imp_implementationWithBlock` (512 at a time).
- ARC, `__weak`, `@autoreleasepool`, the hand-over of returned objects without the pool (as objc4 does it),  
  properties, associated objects, `@synchronized`.
- Blocks are objects of the classes `__NSStackBlock__`, `__NSMallocBlock__` and `__NSGlobalBlock__`.
- `@try`, `@catch`, `@finally` and `@throw` are C++ exceptions of `libc++abi.dylib`, as on Darwin, so they need  
  `LIBCXX=1`.
- A handler of `objc_setForwardHandler` gets the messages that no method answers.
- Not there: `NSInvocation` forwarding (`-forwardInvocation:`), tagged pointers and the clearing of weak  
  references to a block that has been freed. Without a forward handler, an unknown selector ends the program with  
  status 134 and objc4's message `unrecognized selector sent to instance ... (no message forward handler is  
  installed)`. On macOS, CoreFoundation raises an `NSInvalidArgumentException` instead, as does the  
  `CoreFoundation` of [Foundation](#foundation).
- `class_setSuperclass` refuses a superclass with larger instances if the class or a subclass has instance  
  variables or instances.

CoreFoundation is the one of [swift-corelibs-foundation](https://github.com/swiftlang/swift-corelibs-foundation)  
6.4.4, which `make rt` fetches into `tmp/` with the headers of swift-foundation-icu. Its sources do not build for  
the other platforms of Darwin. It is built in Darwin's layout without Swift, so the constant strings of `CFSTR`  
work, and without ICU: the functions that need ICU (localized comparison, calendars, time zone names, the  
formatters) fail or return nothing.  
[swift-corelibs-foundation.patch](src/macho-runtime/corefoundation/swift-corelibs-foundation.patch) has the  
changes to its sources. The run loop sleeps and wakes in a small replacement of Mach ports and timers inside  
CoreFoundation ([emu-cf.c](src/macho-runtime/corefoundation/emu-cf.c)): timers, `CFRunLoopRunInMode` with a  
timeout, `CFRunLoopStop` and `CFRunLoopPerformBlock` work; `CFMachPort` and `CFMessagePort` do not exist.  
Foundation (`NSString` and the other classes) is only there with `OPTLIBS=foundation`, which also replaces this  
CoreFoundation.

#### Foundation

`make rt OPTLIBS=foundation` builds `Foundation` and `CoreFoundation` from the sources of  
[Darling](https://www.darlinghq.org/) into the x86_64 and arm64 macOS runtimes (not arm64e). This `CoreFoundation`  
takes the place of the one above: it has the Objective-C bridging, so a `CFString` is an `NSString`,  
and it is the older CF 1153.18 with additions (no `CFDateComponents`, `CFDateInterval` or  
`CFRunArray`). `libobjc` stays the one of macho-run. `OPTLIBS=all` includes `foundation`; if the SDK lacks  
headers that it needs, `all` skips it with a message and naming `foundation` is an error.

Works: `NSString`, `NSArray`, `NSDictionary`, `NSSet`, `NSNumber`, `NSData`, literals, fast  
enumeration, `NSException`, `NSError`, `NSLog`, `NSFileManager`, `NSFileHandle`, JSON and property  
lists, `NSInvocation` (calls), key-value coding and observing, timers and the run loop, `NSThread`,  
`NSOperationQueue`, locks, notifications, `NSURL`, `NSScanner`, predicates, keyed archiving.  
[foundation-basic.m](tests/selftest/foundation-basic.m),  
[foundation-more.m](tests/selftest/foundation-more.m) and  
[foundation-limits.m](tests/selftest/foundation-limits.m) test these. Their expected output follows  
Apple's documentation and was not compared with a Mac.

Does not work:

- There is no ICU: `NSDateFormatter` and `NSNumberFormatter` raise an exception when they format or parse,  
  `NSRegularExpression` returns `nil`, and there is no locale data, calendar other than the built-in Gregorian  
  one or time zone name.
- `NSUserDefaults` does not keep values.
- Message forwarding through `NSInvocation` (`-forwardInvocation:`): an unknown selector raises  
  `NSInvalidArgumentException`.
- Because the GPL files are left out: distributed objects, scripting (and `-className`), `CFPasteboard`,  
  `CFFileDescriptor`, `NSISO8601DateFormatter`, `NSListFormatter`, and `NSDateInterval`, `NSMeasurement` and  
  units, of which `Foundation` has no implementation.
- Also left out: XPC, `NSXMLParser` and the XML document classes, Bonjour, `NSURLConnection` and  
  the other parts of CFNetwork, and the compression of `NSData`.
- `-description` of `NSData` and of containers does not print as on current macOS.
- A directory cannot be copied with `NSFileManager`, and a keyed archive of an `NSMutableString` cannot be read.
- Archives of text checking results have keys of their own, which macOS does not read.

GPL code: Darling also has files under the GPL, which is not compatible with the APSL of most of  
CoreFoundation. The downloaded archives, which stay in `tmp/optlibs/`, contain them. The build unpacks an  
archive there, copies into the build tree only the files without a GPL notice, and stops if a file that it  
compiled depends on one with such a notice. The two exceptions are generated by Bison  
(`NSPredicateParser.tab.c` and `.tab.h`), whose notice lifts the GPL for them. The headers that the sources  
need in place of the GPL ones are in [optlibs/foundation/include/](src/macho-runtime/optlibs/foundation/include/).  
The headers of the SDK are not checked (some of Security name the MPL, the GPL and the LGPL).

The build downloads the source archives into `tmp/optlibs/`, checks their SHA-256, applies the  
patches in [optlibs/foundation/](src/macho-runtime/optlibs/foundation/) and writes the license texts  
to `licenses/foundation/` in the runtime directory. Changes to a file have the license of that file.  
`Foundation` is under the LGPL-2.1 and `CoreFoundation` under the APSL 2.0, the MPL-2.0 and the  
Apache License 2.0; some files of both name a copyright holder and no license, and are under the  
license of their repository. Keep the license texts and name the sources when you pass a runtime on.

### Starting other programs

A guest can start a program with `posix_spawn`, `posix_spawnp`, `execve` or `execvp` in both  
Unicorn and native mode. `fork` copies the process in all modes, for 64-bit and 32-bit programs.  
How it works and what it costs with `--native` is in [C library notes](#c-library-notes).

| Program started by the guest | How it runs |
|---|---|
| Thin or universal Mach-O | A new `macho-run` process gets the same options and the guest environment. It [chooses the mode](#native-mode) for the file. |
| Mach-O on a macOS host | Only the original guest executable runs under emulation again. Other Mach-O programs run natively. |
| ELF executable (such as GNU `ld`) or script with a `#!` line | The host runs it directly. |
| Script whose `#!` line names a Mach-O program | The loader runs that program, with the arguments that macOS passes. |

The host starts the program with the guest's arguments, environment, working directory and  
file descriptors. As on Darwin, the child inherits every descriptor without `FD_CLOEXEC`, such as  
a pipe on descriptor 3 or the descriptors of a jobserver. A new `macho-run` takes over the descriptors  
that it inherits. `posix_spawn` supports the file actions `addopen`, `addclose`, `adddup2`,  
`addinherit_np`, `addchdir_np` and `addfchdir_np`, and the flags `POSIX_SPAWN_SETPGROUP`,  
`SETSIGMASK`, `SETSIGDEF`, `SETSID`, `RESETIDS`, `SETEXEC` and `CLOEXEC_DEFAULT`. Other flags,  
such as `POSIX_SPAWN_START_SUSPENDED`, make `posix_spawn` fail with `ENOTSUP`. `posix_spawnp`  
searches the `PATH` of the caller, as on Darwin, not the one of the new environment.  
As on Darwin, `execve` and `posix_spawn` fail with `ENOEXEC` for a script whose interpreter is a script, and  
`posix_spawnp` runs a file that fails with `ENOEXEC` with `/bin/sh`.  
`waitpid`, `wait3` and `wait4` report the status with Darwin's signal numbers and the resource usage of  
the child, with `ru_maxrss` in bytes.

A host program gets the signal mask of the guest. The loader ignores `SIGPIPE`, so a host program  
gets the default action for it unless the guest ignores it too. A signal that only the guest ignores  
has the default action in a host program, and a new `macho-run` starts with an empty mask.

The program gets the environment of `macho-run`, and `--env` adds or replaces variables. With  
`--clean-env` it starts with an empty environment and the variables of `--env`. If `PATH` is missing,  
`getenv("PATH")` returns `/usr/local/bin:/usr/bin:/bin`. This lets programs such as Clang  
find host tools by name. See [spawn-host.c](tests/selftest/spawn-host.c) for the tests.

### Terminals

`isatty` and `ioctl(fd, TIOCGWINSZ)` ask the loader whether the host descriptor is a terminal. This  
works for standard input, output and error and for files the program opened, in Unicorn and native  
mode. On a terminal, `TIOCGWINSZ` returns the host window size (24 by 80 if the host reports none); on  
anything else both fail with `ENOTTY`. A change of the window size sends `SIGWINCH`.  
Programs that choose escape sequences by `isatty(2)` and `TERM` find the latter in the environment of  
the host, so do not pass `--clean-env` for them.

On a Linux host a program can also read and change the settings of its terminals, including the one  
that `macho-run` was started on (standard input, output, error or `/dev/tty`): `tcgetattr`,  
`tcsetattr`, `TIOCGETA`/`TIOCSETA*`, `tcflush`, `tcdrain`, `tcflow`, `tcsendbreak`, `tcgetpgrp`  
and `tcsetpgrp`. So a shell has line editing and job control, and `readpassphrase` and `getpass`  
do not echo. In the background, `tcsetattr` behaves as on Darwin: `SIGTTOU` stops the program  
unless it ignores or blocks the signal. On a macOS or BSD host, `tcsetattr` and `tcgetattr` fail.

The outermost `macho-run` puts the settings of its terminal back to what they were before the first  
change:

- when it ends: normally, with an [error status](#debug-a-failing-test), by a signal of the program  
  or one sent to it (`SIGINT`, `SIGTERM`, `SIGHUP`, `SIGQUIT` and so on), or by `--timeout`;
- while it is stopped (Ctrl+Z). After `fg` the program has its own settings again; after `bg` the  
  terminal stays with the shell, also when the program ends.

A nested `macho-run` or a forked child leaves the settings as its program left them, as a process does  
on macOS: `stty` from a shell keeps its effect while the shell runs. A nested run is one that has an  
outermost `macho-run` among its parent processes, also with host programs in between.

This also means that a program that is meant to change the terminal for good, such as a Mach-O `stty`  
started from a host shell, has no lasting effect. A change made by a host program, such as `stty` in an  
emulated shell, is undone too when the outermost `macho-run` ends, if an emulated program also changed  
the settings. They are not restored after `SIGKILL` of the loader (run `stty sane` or `reset`), or  
after an `execve` of a host program by the outermost run, which then has the terminal. The foreground  
process group is not restored: that is left to the host shell.

Tests: [tty-settings.c](tests/selftest/tty-settings.c) with [tty-host.py](tests/tty-host.py).

Pseudo terminals work: `posix_openpt`, `grantpt`, `unlockpt`, `ptsname`, `ptsname_r`, `openpty`, `login_tty`  
and `forkpty`. The calls above work on them, and so does `TIOCSWINSZ` (only on a pseudo terminal of the  
program), with the flag values, `c_cc` indices and disabled characters of Darwin converted to the  
host's. The slave has the host's name (`/dev/pts/N`). A Linux pseudo terminal is always 8 bits  
without parity: a `tcsetattr` with `CS7` or `PARENB` reads back as `CS8`. `login_tty` and `forkpty`  
start a new session in the child and make the slave its controlling terminal (a terminal that the  
child opens first, or `TIOCSCTTY`), so `/dev/tty` opens and job control works.  
Tests: [pty.c](tests/selftest/pty.c), [pty-fork.c](tests/selftest/pty-fork.c).

### Extended attributes

`getxattr`, `setxattr`, `listxattr`, `removexattr` and their `f` variants use the attributes of the host in the  
namespace `user.` under the names that the program gives (a Linux `user.com.example.a` is `com.example.a`).  
The names, the `XATTR_CREATE`/`XATTR_REPLACE` rules and the errno values (`ENOATTR` 93, `ENAMETOOLONG` for  
names of 128 bytes or more) are those of macOS 26 ([xattr.c](tests/selftest/xattr.c)). A file system without  
user attributes, such as the tmpfs of Linux before 6.6 (`/tmp` of many systems), gives `ENOTSUP`. Linux keeps no  
`user.` attributes on symbolic links, so `XATTR_NOFOLLOW` on a link finds none and cannot set one.  

### Attribute lists

`getattrlist`, `fgetattrlist`, `getattrlistat` and `getattrlistbulk` fill the buffer in the layout of macOS 26 (length,  
`ATTR_CMN_RETURNED_ATTRS`, common, directory and file attributes, name data last) from `stat` and `statfs`.  
Supported are the common attributes `NAME`, `DEVID`, `FSID`, `OBJTYPE`, `OBJTAG` (0), `OBJID`, the four times,  
`BKUPTIME` (0), `OWNERID`, `GRPID`, `ACCESSMASK`, `FLAGS`, `FILEID`, `FULLPATH` and `ERROR`, the directory  
attributes `LINKCOUNT`, `ENTRYCOUNT`, `ALLOCSIZE`, `IOBLOCKSIZE`, `DATALENGTH` and the file attributes  
`LINKCOUNT`, `TOTALSIZE`, `ALLOCSIZE`, `IOBLOCKSIZE`, `DATALENGTH`, `DATAALLOCSIZE`. The volume attributes `FSTYPE`, `SIGNATURE` (0), `SIZE`, `SPACEFREE` and `SPACEAVAIL` (both the blocks available to users), `MINALLOCATION`, `ALLOCATIONCLUMP`, `IOBLOCKSIZE`, `MOUNTPOINT`, `NAME` (the last component of the mount point), `MOUNTFLAGS`, `MOUNTEDDEVICE`, `CAPABILITIES` (the values that macOS gives for APFS, the host's file system is not examined), `FSTYPENAME` and `SPACEUSED` are there. Other volume attributes and the fork attributes are  
not (`EINVAL`, or left out with `FSOPT_PACK_INVAL_ATTRS`); `PARENTID`, `UUID` and the like are not returned.  
`setattrlist` and `fsetattrlist` set the modification and access time, owner, group and mode. A buffer that is too  
small gets the part that fits. `getattrlistbulk` keeps its position in the open directory, so copies of the descriptor  
and fork children share it, and `lseek` to 0 starts again. The list of names is that of the first call: files created  
later are missing until then. Tests: [attrlist.c](tests/selftest/attrlist.c) and  
[attrlist-bulk.c](tests/selftest/attrlist-bulk.c) (64-bit only).  

### Process information

`sysctl` answers `KERN_PROC` with `KERN_PROC_PID`, `KERN_PROC_ALL`, `KERN_PROC_PGRP`, `KERN_PROC_UID` and  
`KERN_PROC_RUID`, and `KERN_PROCARGS2`, from `/proc` of the host. For the program itself `KERN_PROCARGS2` gives its own  
path, arguments and initial environment (not those of `macho-run`); for another process it gives what `/proc` has, which  
for a guest started by the emulator is the command line of `macho-run`. With the macOS SDK (`<libproc.h>`)  
`proc_pidinfo` (`PROC_PIDTASKINFO`, `PROC_PIDTBSDINFO`, `PROC_PIDVNODEPATHINFO`, `PROC_PIDLISTFDS`), `proc_pidpath`,  
`proc_name` and `proc_listpids` work the same way. The list of descriptors of the program is that of the loader  
process, so it includes descriptors that belong to the loader. Tests: [proc-sysctl.c](tests/selftest/proc-sysctl.c),  
[libproc.c](tests/selftest/libproc.c) (macOS SDK only).  

### copyfile and mounted file systems

`copyfile` and `fcopyfile` copy regular files with `COPYFILE_DATA`, `COPYFILE_STAT` (mode, owner, times) and  
`COPYFILE_XATTR` (the extended attributes above); `COPYFILE_ACL` does nothing, and directories  
(`COPYFILE_RECURSIVE`) fail with `ENOTSUP`. `getfsstat` and `getmntinfo` list the mounts of `/proc/mounts` with  
`statfs` of each mount point. Test: [copyfile-fsstat.c](tests/selftest/copyfile-fsstat.c).  

### Xcode's clang and ld

macho-run runs the `clang` and `ld` of Xcode and of the Command Line Tools, natively or under Unicorn.  
See [XCODE-TOOLS.md](XCODE-TOOLS.md) for setup, commands and timings.

### Universal binaries

The native mode runs the slice of the host (on x86_64: x86_64, then i386; on aarch64: arm64, then  
arm64_32 and 32-bit ARM). Under Unicorn, the loader runs the 32-bit ARM slice of a universal binary,  
then arm64, arm64_32, x86_64 and i386, and `--cpu` prefers the slice of its CPU.  
`--arch NAME` runs exactly that slice and fails with status 118 if the file has none.  
Of the slices arm64 and arm64e, the loader takes arm64 unless you give `--arch arm64e`.

Dylibs follow the program as with dyld: the slice of the same CPU type, and on 32-bit ARM the  
best subtype the CPU runs (armv7s, then armv7, then armv6). An arm64e program takes the arm64e slice,  
else the arm64 one.

### arm64e and pointer authentication

An arm64e program signs its function pointers, return addresses and vtable pointers, and checks the  
signatures before it uses them. A program for macOS runs in one of two modes:

- Under Unicorn the CPU checks the signatures. The program uses the runtime `arm64e-macos`, which  
  `make rt` builds from a MacOSX SDK with arm64e. A pointer with a wrong signature ends the program with  
  SIGSEGV (status 112 to 114), or with SIGTRAP (121) where Clang has put a check behind the  
  authentication. The message names the key:

  ```
  macho-run: pointer authentication failed: wrong signature (key IA) of the pointer to 0x100003df4, instruction fetch ...
  ```

- Without authentication the loader writes unsigned pointers, the instructions do nothing, and the  
  arm64 runtime serves (that for arm64e when only an arm64 dylib is the reason). The loader says so in one line on stderr, but not again for the programs that  
  the program starts. This is the mode of `--native`, of `--no-ptrauth`, of dyld-linked programs for  
  other platforms than macOS, of a program that links an arm64 dylib, and of a program whose runtime  
  `arm64e-macos` is missing. A static program needs `ld -static -threaded_starts_section` for the  
  checks; without that option ld64 leaves the signatures out.

A library that `arm64e-macos` lacks comes from `arm64-macos`, which means without authentication.  
While signatures are checked, `dlopen` refuses an arm64 dylib. `--no-ptrauth` runs such a program.

An arm64 program can link arm64e dylibs, or open universal ones without an arm64 slice. They run without  
authentication, and the loader says nothing. With `--native`, `dlopen` of one works only if the program  
also links an arm64e dylib: the keys can be switched off before the program starts, not later.

`--native` needs a CPU with the instructions (FEAT_PAuth, ARMv8.3), also when the kernel has them  
switched off (`arm64.nopauth`). Where the kernel has the keys on, the helper switches them off, for which  
it needs Linux 5.13. If one of the two is missing, the program ends with status 118 and a message.

- Unicorn computes a signature in about 0.3 us, so a call with a signed return address costs 0.7 us  
  more. Use `--no-ptrauth` for a program that makes many calls.
- The keys are constants, the same for every run. A fork child keeps them, and so do pointers in  
  memory that processes share.
- As on macOS, the signature of a data pointer has only 7 bits: 1 of 128 wrong signatures is not  
  noticed. That of a code pointer has 15 bits.
- The loader reads the chained pointer formats 1, 9 and 12 and the opcodes that programs for macOS 11  
  and older have (`BIND_OPCODE_THREADED`).
- A signal handler gets the registers of the program without signatures, with the flag in the thread  
  state that tells the `arm_thread_state64_get_pc` family so. `thread_get_state` does the same.
- A program that puts code into memory itself has to sign the pointer to it, as on macOS.

The tests are in [tests/arm64e/](tests/arm64e/) (run by `tests/selftest.sh` for arm64), and  
`EMU_ARCH=arm64e tests/selftest.sh` runs the arm64 tests as arm64e programs. To run the first on a  
host without an SDK, copy the directory that they were built into:

```sh
ARM64E_OUT=$PWD/arm64e tests/arm64e/run.sh -v                                # builds and runs
ARM64E_OUT=$PWD/arm64e ARM64E_PREBUILT=1 EMU_NATIVE=1 tests/arm64e/run.sh -v  # on the other host
```

## Debug a failing test

Put loader options before the executable. Everything after it goes into the program's `argv`.

| Option | Effect |
|---|---|
| `--timeout S` | Stop after S seconds of wall time (default 0: no limit). A program that waits in a host call, such as a `read` from a pipe, ends about a second later. |
| `--max-insns N` | Select Unicorn and stop after N instructions. Useful for reproducing a loop at the same instruction. |
| `--env NAME=value` | Add a variable to the program's environment, or replace one of the host. Repeat for more variables. |
| `--clean-env` | Start with an empty environment instead of that of the host. |
| `--lib-dir DIR` | Search DIR after the paths recorded in the binary. Repeat for more directories. |
| `--trace[=FILE]` | Log every system call (thread, name, arguments, result), process launches and the frame chain on `abort()` to stderr, or to FILE. |
| `--gdb PORT` | Wait for [LLDB or GDB](#debug-with-lldb-or-gdb) on 127.0.0.1:PORT before the first instruction (0: a free port, which the loader prints). Selects Unicorn. |
| `--stack-mb N` | Set the main thread's stack size in MiB (default 8). |
| `--arch NAME` | Run the [slice](#universal-binaries) NAME of a universal binary: `armv6`, `armv7`, `armv7s`, `armv7k`, `arm64`, `arm64e`, `arm64_32`, `x86_64`, `x86_64h` or `i386`. |
| `--no-ptrauth` | Run an arm64e program without [pointer authentication](#arm64e-and-pointer-authentication). |
| `--cpu NAME` | Override the [default CPU](#pick-an-sdk) of Unicorn and select Unicorn. Other models include `a9`, `a53`, `a57`, `a72`, `nehalem`, `skylake` and `qemu64`, and for i386 `coreduo` (the first Intel Macs) and `core2duo`. |
| `--check-align` | Select Unicorn and check alignment on 32-bit ARM for instructions such as `ldrd`, `stm` and `vldm`. This slows execution considerably. |
| `--slice N` | Select Unicorn and give each runnable thread N instructions per turn (default 20000). |
| `--slice-us US` | With `--native --green-threads`, give each runnable thread US microseconds per turn (default 1000). |
| `--fixed-clock` | Keep the clocks still, as before the emulator had real ones: `time` and `gettimeofday` return 0 and `clock_gettime` advances by one microsecond for every reading. The environment variable `EMU_FIXED_CLOCK=1` does the same. Use it when output must be the same on every run. |
| `--green-threads` | In the native mode, let the threads take turns on one CPU as under Unicorn, instead of running each on a host thread. Under Unicorn it changes nothing. |
| `--unicorn` | Emulate the CPU with Unicorn. |
| `--native` | Run on the host CPU (Linux only) or fail. |

The loader returns the program's exit status. `abort()` gives 134. For loader failures, check  
stderr for the `macho-run:` diagnostic as well as the status. A test can return the same number.
These statuses are those of the program that you start. A child of the program that ends by a fault  
(of `fork` or of `posix_spawn`) ends by the signal of the fault, so that `wait`, `waitpid` and  
`waitid` in the parent report it, as on macOS. The `macho-run:` line still goes to stderr.

| Status | Meaning |
|---|---|
| 2 | Invalid loader arguments |
| 111 | Undefined instruction |
| 112, 113, 114 | Read, write or instruction fetch at an unmapped address, respectively |
| 115 | Memory protection fault |
| 116 | Unaligned access detected by `--check-align` |
| 117 | Time or instruction limit reached |
| 118 | Unsupported image, missing dylib or unresolved import |
| 119 | Internal error or missing loader executable |
| 120 | Unsupported system call |
| 121 | Other CPU exception, e.g. `bkpt` |
| 122 | Deadlock |

### Debug with LLDB or GDB

`macho-run --gdb PORT` serves the GDB remote protocol on 127.0.0.1:PORT. The program stops before its first  
instruction, in the startup code of the runtime, until a debugger connects and continues it. Compile with `-g` and  
keep the object files (or run `dsymutil`): the debugger reads the DWARF of the program from them.

```sh
./macho-run --gdb 1234 tmp/prog arg &
lldb -o "gdb-remote 1234" -o "b main" -o c tmp/prog
```

LLDB gets the images (the program, its dylibs and the C library image of the runtime) with their addresses and  
finds their symbols. LLDB must be built with libxml2: the stub describes the registers in XML. GDB needs a build for the  
architecture (such as `gdb-multiarch`) with Mach-O support; `set osabi none` before `target remote` makes it take the  
dylibs from the stub, otherwise it only knows the program. Tested with LLDB 21.1 and GDB 18.1.

```sh
gdb -ex "set osabi none" -ex "target remote 127.0.0.1:1234" -ex "b main" -ex c tmp/prog
```

The stub has registers (the general ones and those of the FPU and SIMD unit), memory, breakpoints (hooks of  
Unicorn, the code stays unchanged), watchpoints for writes, reads or both (they stop after the access), single steps, interrupts (Ctrl-C), the threads of the scheduler with their own  
registers, and stops for the signals of faults, `__builtin_trap` and `brk`. Continuing with a signal (`signal SIGSEGV`  
in GDB) passes the signal of the fault to the program, whatever number the debugger names; continuing without one  
runs the instruction again. Detaching lets the program run on without a debugger, and killing ends the loader with  
137. See [gdbstub_check in selftest.sh](tests/selftest.sh) for the tested commands.

Limits:

- Unicorn only: `--gdb` selects it, and `--native` rejects `--gdb`.
- A stepped thread may block in a system call; the step then stops in the thread that runs next.
- After `dlopen` and `dlclose`, GDB gets a stop that names the new list of images (`library:`), reads the list and  
  continues by itself, so a pending breakpoint in the new dylib works. LLDB learns of new images at its next stop.
- A child of `fork` runs without the debugger, and `exec` ends the session.
- LLDB never reads inside `__PAGEZERO`. Because macho-run keeps stacks below 4 GB, the stub reports the  
  `__PAGEZERO` of a 64-bit program as ending at 0x20000000.

### Threads

Unicorn runs `pthread_create` and `std::thread` on a single emulated CPU. Threads take turns  
in round-robin order. A blocking call gives up the rest of the turn. If all threads are waiting,  
the clock jumps to the next timeout, so a lone `sleep(3600)` returns immediately. It does not jump  
past the timer of `setitimer` or `alarm`, whose signal can end the sleep, and not at all while a child  
process of the program runs or a thread waits for a lock in shared memory. If no thread has a timeout, the loader  
reports a deadlock.

Try a smaller `--slice` to change how threads interleave. The scheduler avoids switching threads  
inside the C library. Tests that depend on two cores executing simultaneously won't reproduce  
that behaviour here.

With `--native`, every guest thread runs on a thread of the host and the threads run at the  
same time: atomics, memory ordering and contention are real. `--timeout` is then the only limit  
for a program that deadlocks (exit 117; the loader cannot see that all threads wait), and  
`sleep` and timed waits take their real time. The C library and the pthread functions use locks and  
atomic operations for this, so a program that is correct on a real Mac is correct here.  
`fork` stops the other threads, copies the process and lets them go on. The child  
has only the thread that called it.

`--native --green-threads` keeps the behavior of Unicorn on the host CPU. The threads take turns  
on one CPU. A timer ends each turn instead of an instruction count, so the threads interleave  
differently than under Unicorn. Use `--slice-us` to set the length of a turn. A thread that blocks  
or yields gives up the rest of its turn. The helper keeps the registers, the flags and the FP and  
SIMD registers of each thread that does not run. The other rules of the scheduler apply as under  
Unicorn: no switch inside the C library, the virtual clock and exit 122. The turn also ends where a  
system call that the program made itself returns. A thread that calls functions of the C library back  
to back is only switched when its turn ends in its own code. That often takes some hundred milliseconds,  
but a loop with nothing except `getaddrinfo` kept the CPU for more than 100 s.

Mutexes, condition variables and rwlocks with `PTHREAD_PROCESS_SHARED` work between processes. Under Unicorn the  
atomic instructions of two processes are not atomic for each other, so a lock that both use at the same moment can  
fail there. With green threads, a waiter notices the change of another process after up to 0.5 ms.

`pthread_t` is a pointer to the thread's structure, as on Darwin, so `pthread_cleanup_push` and  
`pthread_cleanup_pop` work. `pthread_cancel` takes effect at a cancellation point: `pthread_testcancel`,  
`pthread_cond_wait` and `pthread_cond_timedwait`, `pthread_join`, `sleep`, `usleep` and `nanosleep`. A thread  
blocked in one of them is woken. The cleanup handlers and the key destructors run, and `pthread_join` returns  
`PTHREAD_CANCELED`. `PTHREAD_CANCEL_ASYNCHRONOUS` is accepted but behaves like the deferred type, and a blocking  
system call such as `read` is no cancellation point. `pthread_kill` with signal 0 checks that the thread exists;  
a signal reaches the thread it names (see [Signals](#signals)).  
`pthread_attr_setstack` uses the size and ignores the address. There are up to 511 thread-specific keys  
(`PTHREAD_KEYS_MAX`).  
The hook of `pthread_introspection_hook_install` gets the events of Apple's libpthread: create and destroy  
on the creating or joining thread, start and terminate on the thread itself, and destroy of a detached  
thread on the thread itself. The address and size are those of the stack.  
On i386 and x86_64, `%gs` of each thread points at two of Darwin's thread data slots: `%gs:0` is the  
`pthread_t`, the next word (`%gs:4`, `%gs:8`) the address of `errno`. The other slots hold other data, and the  
values of `pthread_getspecific` are not there. arm64 programs read 0 from `tpidrro_el0` (natively Linux keeps it  
0).

POSIX semaphores are named ones, as on Darwin: `sem_open`, `sem_close`, `sem_unlink`, `sem_post`, `sem_wait` and  
`sem_trywait` use a named semaphore of the host (a file in `/tmp` when the host has no `/dev/shm`), so other guest processes share  
it. `sem_init`, `sem_getvalue`  
and `sem_destroy` fail with `ENOSYS`, as on macOS. A name has up to 30 characters, a value up to 32767. A handler  
ends `sem_wait` with `EINTR`, also with `SA_RESTART`. `pthread_setschedparam` and `pthread_getschedparam` store the  
policy and the priority without effect; `sched_get_priority_min` and `sched_get_priority_max` return 15 and 47.

A POSIX shared memory object (`shm_open`) is a file in `/dev/shm` of the host. A host without it gets a directory  
of the user, `/tmp/macho-run-shm.<uid>` with mode 0700, so only processes of the same user see those objects.  
Unlike on macOS, `ftruncate` can change the size of an object again and does not round it up to whole pages.

### Time and CPUs

`time`, `gettimeofday`, `clock_gettime`, `mach_absolute_time` and the timed waits (`pthread_cond_timedwait`,  
`dispatch_semaphore_wait`, `dispatch_group_wait` with `dispatch_time` or `dispatch_walltime`) follow the clocks  
of the host. Under Unicorn and with `--green-threads`, the clocks also include the time that the scheduler  
skipped when all threads waited for a timeout. A lone `sleep(3600)` still returns at once, and the clocks have  
moved by that hour. With `--native` and real threads, the helper reads the clock itself, without asking the loader.  
`--fixed-clock` stops the clocks.

`localtime`, `mktime`, `timelocal`, `tzset`, `tzname`, `timezone` and `daylight` use the time zone as Darwin  
does: the environment variable `TZ` (a POSIX string such as `CET-1CEST,M3.5.0,M10.5.0/3`, `:Area/City`,  
`Area/City` or a file path), else the host's `/etc/localtime`. Zone files are the TZif files of  
`/usr/share/zoneinfo` on the host, including the rule string of their footer for dates after the last  
transition. The zone is read again when `TZ` changes. Without a usable zone, the local time is UTC.  
A program starts with an empty environment (`--env TZ=<zone>` sets one). `tm_gmtoff` and `tm_zone` are filled in.  
`gettimeofday` returns 0 for the time zone argument.

`strftime`, `strptime`, `mktime`, `asctime`, `tzname` and `clock_getres` follow macOS 26 where it differs from  
glibc. `%z` of `strftime` is the offset of the zone for `tm_isdst`, not `tm_gmtoff`. `mktime` with `tm_isdst` 0  
or 1 takes the offset of that kind even when it is not in effect, and `mktime` and `timegm` fail for times  
before 1900. `%p` of `strptime` changes the hour parsed so far: `%I %p` works, `%p %I` loses the PM.  
`clock_settime` and `settimeofday` fail with `EPERM`. Known differences from macOS: before the first transition  
of a `TZ` rule in 1970, macOS uses standard time; `strptime` with `%z` and a `TZ` other than UTC can give  
another time; for years such as 33658, macOS stops applying daylight saving time.  

### System queries

`sysctl`, `sysctlbyname`, `sysctlnametomib`, `uname`, `gethostname` and the Mach host and task calls answer  
with values of the host where the host has them, and with fixed values of Darwin otherwise. A size query  
(`oldp` is NULL) returns the length, a buffer that is too short gives `ENOMEM`, an unknown name `ENOENT`,  
and setting a value `EPERM`. `sysctlnametomib` returns the Darwin numbers for the names that have one  
(`hw.ncpu` is `{6, 3}`) and numbers of its own for the others.  

| Query | Value |
|-------|-------|
| `hw.ncpu`, `hw.activecpu`, `hw.logicalcpu` and `_max` | The CPUs that the loader may run on with `--native` and real threads (the affinity of the process, as `nproc` counts them). Under Unicorn and with `--green-threads`: 1. |
| `hw.physicalcpu` and `_max`, `machdep.cpu.core_count` | The cores among those CPUs (the topology in `/sys`), else the CPU count. |
| `hw.nperflevels`, `hw.perflevelN.*` | CPUs grouped by `cpu_capacity` in `/sys` (Arm) or the core and atom sets of hybrid Intel CPUs, the fastest group first. One level when the host does not tell. |
| `hw.memsize`, `hw.physmem`, `hw.usermem` | `MemTotal` and `MemAvailable` of the host. |
| `hw.pagesize`, `hw.pagesize32` | The page size of the program: 16 KiB for arm64 and arm64_32, 4 KiB otherwise. |
| `hw.cachelinesize`, `hw.l1icachesize`, `hw.l1dcachesize`, `hw.l2cachesize`, `hw.l3cachesize` | The host's caches from `/sys`. A host without them gives 64, 32 KiB, 32 KiB and 256 KiB, and no L3. |
| `hw.cpufrequency` | The highest frequency of the host's CPUs. It does not exist for arm64 and arm64_32, as on Apple silicon. |
| `hw.optional.*` | arm64 and arm64_32: `neon`, `AdvSIMD`, `armv8_*` and `arm.FEAT_*` from `AT_HWCAP` and `AT_HWCAP2` of the host with `--native`. Under Unicorn a fixed set that matches the CPU model `max` (AES, PMULL, SHA1, SHA2, SHA3, SHA512, CRC32, LSE, RDM, FP16, FHM, DotProd), which was not checked against the model. 32-bit ARM: `floatingpoint` and `neon`. x86_64: `cpuid`. |
| `machdep.cpu.*` | x86_64: `cpuid` (`brand_string`, `vendor`, `family`, `model`, `stepping`, `features`, `leaf7_features`), the CPU of the host with `--native` and the CPU model of Unicorn otherwise. Other architectures: `brand_string` (`/proc/cpuinfo`, else the name of an Arm core, else "Unicorn <model>"), `core_count`, `thread_count`. |
| `hw.machine`, `uname().machine` | `arm64`, `arm64_32`, `x86_64`, `arm` |
| `hw.model` | A fixed identifier for the platform (`Mac14,2`, `D63AP`, ...). The emulator is none of these machines. |
| `hw.cputype`, `hw.cpusubtype` | The architecture of the program. |
| `hw.tbfrequency` | 24 MHz on arm64 and arm64_32, 1 GHz otherwise (see `mach_timebase_info`). |
| `kern.ostype`, `kern.osrelease`, `kern.version`, `uname()` | `Darwin`, and the Darwin release of the [OS version](#os-version). macOS 26.0 has its own `kern.version` (`Darwin Kernel Version 25.0.0: Fri May 30 19:24:43 PDT 2025; root:xnu-12377.0.81.0.3~308/RELEASE_X86_64`, `RELEASE_ARM64` for arm64); other versions get fixed text for the date and `xnu` build. |
| `kern.osproductversion`, `kern.osversion` | The [OS version](#os-version) (`18.4`). `kern.osversion` is `25A5279m` for macOS 26.0, else the Darwin release with the letter `A` and `0` (`24A0`). |
| `kern.hostname`, `gethostname`, `uname().nodename` | The host name. |
| `kern.boottime`, `vm.loadavg`, `vm.swapusage` | Boot time, load average and swap of the host. |
| `kern.maxproc`, `kern.maxfiles` | `pid_max` (at most 99999) and `file-max` of the host. `kern.argmax` is `ARG_MAX` of the SDK. |
| `kern.proc.pid.<pid>` | `struct kinfo_proc` with pid, parent, name, status, user, group and start time of the process. Of another process, only if it is a host process. `P_TRACED` is never set. |

`security.mac.*` and the other names are not there.  

`host_info` (`HOST_BASIC_INFO`, `HOST_SCHED_INFO`), `host_statistics` and `host_statistics64`  
(`HOST_VM_INFO`, `HOST_VM_INFO64`, `HOST_CPU_LOAD_INFO`, `HOST_LOAD_INFO`) and `host_processor_info`  
(`PROCESSOR_BASIC_INFO`, `PROCESSOR_CPU_LOAD_INFO`) take their numbers from the host. In `vm_statistics`,  
`free_count` is the memory that the host has available (free and reclaimable), and the other fields are  
`Active`, `Inactive`, the kernel's unevictable and slab memory and the counters of `/proc/vmstat`.  
The CPU time is that of all CPUs of the host, in ticks of 10 ms.  

`task_info` (`TASK_BASIC_INFO`, `MACH_TASK_BASIC_INFO`, `TASK_VM_INFO`, `TASK_THREAD_TIMES_INFO`) describes the  
process that runs the program: the loader, or with `--native` the helper process. Memory and CPU times come  
from `/proc`. `phys_footprint` is the resident size. `thread_info(THREAD_BASIC_INFO)` knows the CPU time of  
the calling thread only, `THREAD_IDENTIFIER_INFO` the `thread_id` of `pthread_threadid_np`.  

`task_threads` lists the threads of the program. `thread_suspend` and `thread_resume` stop and continue a thread,  
and `thread_get_state` and `thread_set_state` read and write its general registers (`x86_THREAD_STATE64`,  
`x86_THREAD_STATE32`, `ARM_THREAD_STATE64`, `ARM_THREAD_STATE`; `x86_THREAD_STATE` too), in all modes. As on Darwin,  
a thread that is suspended in a system call has the registers of the call, the calls of `thread_suspend` are counted,  
and a signal for a suspended thread runs its handler after the last `thread_resume`. With `--native`, registers that  
`thread_set_state` gives to a thread in a wait or a system call take effect when that call ends, and the segment  
registers read as 0. If all threads are suspended, a run with `--native` and real threads hangs until `--timeout`;  
the other modes report a deadlock.    
`thread_policy_set` and `thread_policy_get` keep the policies of a thread and give them back as macOS 26 does; they  
change nothing about how the host schedules it.

`mach_timebase_info` returns 125/3 on arm64 and arm64_32 and 1/1 otherwise, and `mach_absolute_time` counts in  
that unit. The other clocks stay in nanoseconds. Mach semaphores (`semaphore_create`, `semaphore_destroy`,  
`semaphore_signal`, `semaphore_signal_all`, `semaphore_wait`, `semaphore_timedwait`, `semaphore_wait_signal`)  
work with real and green threads; a wait that nothing ends is a deadlock for the scheduler like any other.  

#### OS version

macOS programs see macOS 26.0, whatever SDK the runtime was built with. Set the environment variable  
`EMU_OS_VERSION` of the loader (not of the program) to `MAJOR[.MINOR[.PATCH]]` to change it, for example  
`EMU_OS_VERSION=15.5 macho-run ./program`. MAJOR is 10 to 99. A malformed value is an error. iOS, tvOS,  
watchOS, visionOS and Mac Catalyst programs see the version of the SDK and ignore the variable.

The Darwin release follows from it (macOS 26.0 is 25.0.0, 15.5 is 24.5.0, 10.15.6 is 19.6.0), and  
`__builtin_available` and `@available` compare with it (`_availability_version_check`). There is no `Gestalt`.

macOS programs also find `/System/Library/CoreServices/SystemVersion.plist` with that version. The loader  
makes the file (`ProductName`, `ProductVersion`, `ProductUserVisibleVersion`, `ProductBuildVersion`, from 26  
on `iOSSupportVersion`); on a macOS host it replaces the host's. It is read-only and owned by root: opening  
it for writing and `access` with `W_OK` fail with `EPERM`. Only this absolute path names it. It does not show  
in a listing of the directory, and `posix_spawn_file_actions_addopen` does not find it. Not there:  
`SystemVersionCompat.plist` and the version `16.0` that macOS 26 shows to programs built with an SDK before  
26 (`SYSTEM_VERSION_COMPAT`). Other platforms get no such file from the loader. A static program counts as  
macOS only with a version load command (`ld -version_load_command`), or for i386.

### Mach messages

The C library has Mach IPC within one process and between the processes of one run (the first `macho-run`,  
its children and their children). It covers port rights and their reference counts  
(`mach_port_allocate`, `mach_port_allocate_name`, `mach_port_construct`, `mach_port_destruct`,  
`mach_port_insert_right`, `mach_port_extract_right`, `mach_port_mod_refs`, `mach_port_deallocate`,  
`mach_port_destroy`, `mach_port_get_refs`, `mach_port_type`, `mach_port_names`, `mach_reply_port`) and  
`mach_msg` and `mach_msg_overwrite` with timeouts, queue limits, `MACH_RCV_LARGE` and the trailers up to  
the audit token. Messages can carry port rights, out-of-line memory and port arrays. Port sets, dead names,  
the send-once, no-senders and dead-name notifications, `mach_msg_destroy` and the MIG reply port  
(`mig_get_reply_port`) work too. The return codes and reference counts match macOS 26  
([mach-ipc.c](tests/selftest/mach-ipc.c)).  

`bootstrap_port`, `task_get_special_port` and `bootstrap_check_in`, `bootstrap_register` and  
`bootstrap_look_up` form a name service for the processes of the run, so that a program can talk to itself  
or to its children ([mach-ipc-proc.c](tests/selftest/mach-ipc-proc.c)). There are no system services: a name  
that no process of the run has registered is unknown. A child that `fork` creates has no rights of the parent,  
as on Darwin, and keeps the bootstrap port.  

Between processes, each process that takes part has a socket in the directory `$TMPDIR/macho-run-mach-<pid>`  
(`/tmp/macho-run-mach-<pid>` if the path is too long for a socket address), where `<pid>` is the first  
`macho-run`. A registered name is a file there. The first `macho-run` removes the directory when it ends, unless  
it is killed. Limits:  

- A receive right sent to another process keeps its old process as a relay: messages from other processes  
  still go there and are forwarded, so they are lost when the old process ends.  
- A process notices that another one has ended when it sends to it (the send fails with  
  `MACH_SEND_INVALID_DEST` and the name becomes a dead name) or, for ports with a dead-name request, within  
  about 50 ms while one of its threads waits in `mach_msg`. No-senders notifications do not count the rights  
  that other processes hold.  
- The queue limit does not hold up a sender in another process.  
- A port is in at most one port set: `mach_port_insert_member` into a second set moves it.  
- Vouchers and guarded port descriptors are not supported.  

### Signals

`sigaction`, `signal`, `sigprocmask`, `pthread_sigmask`, `raise`, `kill`, `pthread_kill`, `sigpending`,  
`sigsuspend`, `sigwait`, `pause`, `sigaltstack`, `alarm`, `ualarm` and `setitimer` work in both modes, with Darwin's  
signal numbers and flags. As on Darwin, there is no `sigtimedwait`, `sigwaitinfo` or `sigqueue`. The loader delivers a signal as the kernel does: the handler gets Darwin's `siginfo_t` and  
`ucontext_t`, and `uc_mcontext` holds the general registers and the pc. A handler can change them; sigreturn  
takes them from there. `setjmp`, `sigsetjmp(env, 1)` and `siglongjmp` save and restore the signal mask, so a  
handler can leave with `siglongjmp`. See [signals.c](tests/selftest/signals.c), [sigflags.c](tests/selftest/sigflags.c)  
and [sigdefault.c](tests/selftest/sigdefault.c) for the tests; the last two compare with the output of macOS 26.

- The rules of xnu apply: signals that become deliverable at once all get a frame, and the handler of the highest  
  number runs first. A signal that is ignored, by `SIG_IGN` or by its default action, is dropped even while it is  
  blocked (except `SIGCONT`). `sigaction` reports the flags as xnu does (no `SA_RESETHAND`; `SA_NOCLDSTOP` and  
  `SA_NOCLDWAIT` only for `SIGCHLD`, where `SIG_IGN` implies `SA_NOCLDWAIT`), and `SA_RESETHAND` does not reset  
  `SIGILL` and `SIGTRAP`. `uc_onstack`, `uc_stack` and `si_addr` (the pc for a signal that is no fault) and  
  `si_status` (the signal number for `kill`, `raise`, `pthread_kill` and the timer) have the values of xnu.

- Faults go to a handler with `si_addr`, `si_code` and the pc of the faulting instruction: `SIGSEGV` for an  
  unmapped address, `SIGBUS` for a protected one (as on Darwin), `SIGILL`, `SIGTRAP`, and `SIGFPE` for an integer  
  division by zero on x86_64. Without a handler the program ends with the [exit status](#debug-a-failing-test)  
  of the fault. The exception state in `uc_mcontext` has the fault address and, for x86_64 and arm64, whether  
  the access read or wrote: `__err` (4 for a read, 6 for a write, as on macOS) and `__trapno` 14 on x86_64,  
  the class of a data abort and the WnR bit in `__esr` on arm64 (its fault status code is 0).
- Signals from the host, such as `SIGINT`, `SIGTERM`, `SIGHUP`, `SIGUSR1` and `SIGCHLD`, reach a  
  handler of the program. `kill` of another process sends the host's signal, and `waitpid` reports the Darwin  
  number of the signal that ended a child. As on Darwin, `si_code` is 0 for `kill`, `raise` and `pthread_kill`,  
  with `si_pid` and `si_uid` of the sender. `SIGCHLD` has `CLD_EXITED`, `CLD_KILLED` or `CLD_STOPPED`, `si_pid`,  
  and `si_status` (the exit status, or the Darwin number of the signal); as on Darwin, a child that continues  
  sends none, and with `SA_NOCLDWAIT` no child sends one and `waitpid` fails with `ECHILD`.
- A child that ends by a fault reports the Darwin signal to its parent: `SIGSEGV` for an unmapped address,  
  `SIGBUS` for a protected one or a misaligned access, `SIGILL`, `SIGFPE` or `SIGTRAP`. On macOS 26, a fault  
  whose signal the program ignores or blocks repeats forever; here it ends the program. A child that the host  
  starts, such as a Mach-O program that a host shell runs through binfmt_misc, reports the exit status of  
  `macho-run` instead.
- A write to a pipe or socket without a reader fails with `EPIPE` and sends `SIGPIPE` to the thread, as on  
  Darwin: a program without a handler ends by `SIGPIPE`. `send` with `MSG_NOSIGNAL` and a socket with  
  `SO_NOSIGPIPE` give only the error.
- A signal whose default action ends the program ends the loader by the same signal of the host (a shell  
  shows 128 plus the Linux number), without a core file. `SIGEMT`, which Linux lacks, ends it by `SIGSTKFLT`, which  
  a parent under the emulator sees as `SIGEMT`. `abort()` ends the program by `SIGABRT` (134 in a shell) after a  
  handler of `SIGABRT`, or without one, also when the signal is blocked or ignored. The stop  
  signals (`SIGSTOP`, `SIGTSTP`, `SIGTTIN`, `SIGTTOU`) stop the loader by the same signal, and with `--native` its  
  helper.

Limits:

- A signal from a timer, from the host or from another thread waits until the thread is outside the C library  
  or in a call that blocks. Such a call is interrupted as on Darwin: `read`, `write`, `recv`, `send`, `accept`  
  and `waitpid` fail with `EINTR`, or start again after a handler with `SA_RESTART`. `poll`, `select`, `connect`,  
  `sem_wait`, `semop`, `msgsnd`, `msgrcv`, `sleep`, `usleep` and `nanosleep` always fail with `EINTR` (`sleep` returns  
  the seconds left), and the wait of a condition variable returns 0. `flock` and `fcntl` with `F_SETLKW` follow  
  `SA_RESTART` as `read` does. A thread that waits for a mutex, an rwlock, `os_unfair_lock`, a Mach message or semaphore or  
  in `dispatch_semaphore_wait`, `dispatch_group_wait` or `dispatch_sync` runs the handler and goes on waiting.
- Under Unicorn and with `--green-threads`, the timer of `setitimer` follows the [clock](#time-and-cpus) of the  
  program. With `--native`, the segment registers in `uc_mcontext` read as 0. The FP and SIMD registers are not  
  in `uc_mcontext` in either mode, but they are restored. A handler cannot change the segment registers of i386.
- `ITIMER_VIRTUAL` counts the user time of the program and `ITIMER_PROF` its user and system time: with `--native`  
  that of the helper, under Unicorn that of the loader. The loader looks at them every 2 ms; the user time of the  
  helper comes in clock ticks (10 ms on most hosts). `kill` with pid 0 or -1 only  
  reaches the program itself.

### Memory

`mmap` gives 64-bit programs up to 236 GB of address space (47 GB for programs of iOS and the other devices, see  
[Address space](#address-space)) and 32-bit programs 1 GB. It uses the lowest free address, which for 64-bit  
programs starts at 16 GB. The memory of a freed  
block goes back to the host with `--native`. The calls take the flags and errno values of Darwin and work  
in pages of the program: 16 KB on arm64 and arm64_32, 4 KB on x86_64 and 32-bit ARM.

- `mmap` honours `prot`. `MAP_PRIVATE` of a file is a copy of the file. `MAP_SHARED` maps the host file:  
  writes reach the file, `read` and the other mappings of the file. Pages past the end of the file read  
  zeros instead of raising SIGBUS. `MAP_FIXED` works inside the address range of `mmap` (where it  
  replaces what is mapped) and in free memory outside it (see [Address space](#address-space)). The  
  address hint is ignored.
- `mprotect` and `vm_protect` change the protection of any mapped page. W^X is not enforced, as for a  
  process without the hardened runtime, and `MAP_JIT` is ignored. `pthread_jit_write_protect_np` does  
  nothing and `pthread_jit_write_protect_supported_np` returns 0, as on an Intel Mac. `__clear_cache` and  
  `sys_icache_invalidate` flush the instruction cache of the host for code that the program wrote.
- An unaligned address in `munmap`, `mprotect` or `msync` gives `EINVAL`, as in Darwin's kernel.  
  `mlock`, `minherit` and `madvise` round the address down. A range that is not mapped gives `ENOMEM`  
  (`EINVAL` for `madvise`).
- An access that the protection forbids goes to a handler of `SIGBUS` (`BUS_ADRERR`), as on Darwin. Without  
  one, the program ends with 115 under Unicorn and with 112 (SIGSEGV) with `--native`.
- `malloc` keeps free blocks of up to 1024 bytes in 64 caches, so that threads which allocate at the same time do not  
  wait for the one lock of the heap. The number of the thread selects the cache, and a thread uses the heap directly while  
  another one is at its cache. A cache keeps up to 32 blocks, and at most 16 KB, of each size: about 0.8 MB if a program  
  uses all sizes. Memory of small blocks never goes back to the host.
- `msync` writes shared file mappings back. `mlock` and `munlock` lock nothing. `minherit` changes  
  nothing: `fork` copies all memory except `MAP_SHARED` mappings (also with `MAP_ANON`), which parent and child share.  
  As on macOS 26, `madvise` keeps the contents of the pages, also with  
  `MADV_DONTNEED`, `MADV_FREE` and `MADV_FREE_REUSABLE`. `MADV_ZERO` zeroes whole pages,  
  `MADV_PAGEOUT` fails with `ENOTSUP`. Read-only memory and private file mappings do not give the  
  `EPERM` and `ENOTSUP` of macOS for some advice.
- System calls of the loader write into read-only pages instead of failing with `EFAULT`.

### Address space

`mach_vm_region_recurse` and `vm_region_recurse_64` list the mappings of the program in its pages: with  
`--native` the mappings of the helper process as Linux lists them (the helper itself, its stack and the vdso  
without access), under Unicorn those of the emulator. There are no submaps and no shared cache. `task_info(TASK_VM_INFO)` gives the lowest mapping  
as `min_address` and the end of the address space as `max_address`: the smaller of the host's limit (2^47 on  
x86_64, often 2^39 on aarch64) and Darwin's (`0x7fffffe00000` on x86_64, `0x7ffffe000000` on arm64). Where the  
host has less than Darwin, the rest up to Darwin's limit is listed as one region without access.

An arm64 program for macOS, a simulator or Mac Catalyst also sees the free parts of `0x1000000000` to `0x7000000000`  
(64 GB to 448 GB) as regions without access, because xnu keeps that range from the process  
(`MACH_VM_MIN_GPU_CARVEOUT_ADDRESS` in `<mach/arm/vm_param.h>`). Here it holds the upper part of the `mmap` area and  
the native helper. Without these regions, the ASan runtime of GCC puts its shadow memory there.

A 64-bit program for iOS, tvOS, watchOS or visionOS (its `LC_BUILD_VERSION` or `LC_VERSION_MIN_*`; not a simulator  
or Mac Catalyst) ends at `0xfc0000000` (63 GB), and its `mmap` area lies between 16 GB and that end. On a device,  
`max_address` is not `MACH_VM_MAX_ADDRESS` of the SDK (8 TB in the iOS 27 SDK) but the end of the process's map,  
which xnu sets in `pmap_max_64bit_offset` to 11.375 or 15.375 GB depending on the memory of the device, or to  
`MACH_VM_JUMBO_ADDRESS` (63 GB) for a process with the extended virtual addressing entitlement. The emulator uses  
the jumbo value, because its dylibs and `mmap` area need more than 15 GB. Static programs have no platform and keep  
the layout above.

`MAP_FIXED` also works outside the range of `mmap`, or across its end, if nothing but other such mappings lies  
there, below the limit. AddressSanitizer reserves its shadow memory this way (16 TB on x86_64). Such a mapping costs no memory  
until the program touches its pages. Under Unicorn, a mapping of 4 GB or more reaches the emulated CPU in  
pieces of 64 MB when the program first touches them, so `munmap`, `mprotect` and `MAP_FIXED` over a part of  
it only change the pieces that exist. (Unicorn takes time in proportion to the size of a region to split or  
unmap it, about 15 seconds per terabyte.) `__mmap` and `__munmap` are `mmap` and `munmap`.

### UndefinedBehaviorSanitizer

Programs that Clang built with `-fsanitize=undefined` (and `-fsanitize=vptr`, `-fsanitize-minimal-runtime`,
`-fsanitize=address,undefined`) use LLVM's `libclang_rt.ubsan_osx_dynamic.dylib` (the minimal runtime:
`libclang_rt.ubsan_minimal_osx_dynamic.dylib`). Both need no emulator support beyond what ASan needs. The tests in
[tests/ubsan/](tests/ubsan/) (signed overflow, shifts, null and misaligned access, array bounds, unreachable, float
casts, division, `nonnull`, `bool` and `enum` values, `vptr`, fatal errors, stack traces, UBSan with ASan) compare
exit status, stdout and report with the same binary on macOS 26; they use the `normalize.py` of the ASan tests.

```sh
EMU_ARCH=x86_64 tests/ubsan/run.sh -v [id ...]      # --native by default, EMU_NATIVE=0 for Unicorn
EMU_ARCH=x86_64 tests/ubsan/run.sh --gen-expected   # rewrite the .expected files on a Mac (ssh)
```

`selftest.sh` runs them like the ASan tests. The `.expected` files come from x86_64. Hardware differences of arm64
(an integer division by zero does not trap) are avoided by `halt_on_error=1` in `div-zero`.

### AddressSanitizer

Programs that Clang built with `-fsanitize=address` for macOS use LLVM's `libclang_rt.asan_osx_dynamic.dylib`.  
Put the dylib next to the program (the compiler adds `@executable_path` as an rpath). The tests in  
[tests/asan/](tests/asan/) build about 20 such programs (heap, stack and global overflows, use after  
free, double and invalid free, `memcpy` overlap, a null access, threads, C++) and compare exit status,  
stdout and the report with the report of the same binary on macOS 26. `normalize.py` drops addresses,  
offsets and the frames of other libraries first.

```sh
EMU_ARCH=x86_64 tests/asan/run.sh -v [id ...]      # --native by default, EMU_NATIVE=0 for Unicorn
EMU_ARCH=x86_64 tests/asan/run.sh --gen-expected   # rewrite the .expected files on a Mac (ssh)
```

LeakSanitizer is part of this runtime. It is off by default, as on macOS: `ASAN_OPTIONS=detect_leaks=1` turns it on.

`selftest.sh` runs them for x86_64 and arm64, under Unicorn and with `--native`, and skips them when  
the LLVM of `clang` has no ASan runtime. Frames are symbolized with `ASAN_SYMBOLIZER_PATH=<llvm-symbolizer>`  
(a host program, started with `posix_spawn`) or, without it, with `dladdr`. `tests/asan/run.sh` passes the host's  
`llvm-symbolizer`; `sym-dladdr` points the variable to a missing program on purpose. A test marked `XFAIL` in  
[tests/asan/TESTS](tests/asan/TESTS) has a known difference and prints `limit`. `ASAN_PREBUILT=1` runs programs that  
an earlier run built (for a host without SDK and ld64, such as a phone).

All tests pass for x86_64 (`--native` and Unicorn) and arm64 (Unicorn). On an aarch64 host with 39-bit  
addresses, such as an Android phone, the macOS runtimes do not start: they need 16 TB for their shadow memory and  
stop with "Unable to find a memory range for dynamic shadow".

`ASAN_PLATFORM=ios` builds the tests as iOS programs, for the iOS runtime of Xcode's clang. They pass  
under Unicorn and natively on a phone with 39-bit addresses (aarch64 Linux). The runtime puts its shadow memory  
below the end of the [address space](#address-space) of a device program, as on a device whose `max_address` is  
at most 448 GB, and does not use the sysctls of the debug memory range (`vm.debug_range_enabled`,  
`vm.vm_map_user_range_debug`, `vm.all_map_ranges`), which the emulator does not have. The `.expected` files of  
macOS are compared after the name of the runtime is changed; `normalize.py` also drops the `.cold` frames and  
the spelling `Hint:` of the zero page hint of Xcode's runtime.

```sh
EMU_ARCH=arm64 ASAN_PLATFORM=ios ASAN_RT=<Xcode>/usr/lib/clang/21/lib/darwin/libclang_rt.asan_ios_dynamic.dylib \
  ASAN_CFLAGS="-mllvm -asan-guard-against-version-mismatch=0" tests/asan/run.sh -v
```

`ASAN_CFLAGS` is needed when `clang` is newer than Xcode's. `selftest.sh` runs them as well when `ASAN_IOS_RT` names  
that runtime.  

The ASan of the GCC fork (`libasan.8.dylib` with `libstdc++.6.dylib` and `libgcc_s.1.1.dylib` next to the program)
runs the same programs: [tests/asan-gcc/](tests/asan-gcc/) builds them with the fork's GCC (`GCC_TARGET=<install dir>`),
for x86_64 and arm64, and compares exit status and the error lines (no frames: the Mac symbolizes with `atos`, the
emulator has none) with macOS 26 (x86_64 programs). `selftest.sh` runs them for both; they are skipped without such a GCC.
All pass for x86_64 (`--native` and Unicorn) and arm64 (Unicorn). The arm64 runtime needs 16 TB for its shadow memory,
so it cannot run natively on an aarch64 host with 39-bit addresses.

```sh
EMU_ARCH=arm64 EMU_NATIVE=0 tests/asan-gcc/run.sh [id ...]
```

### Run Mach-O files directly

On Linux, binfmt_misc can start Mach-O files without `macho-run` in front: `./clang --version`, or  
`clang` found through `PATH`. The kernel then starts `macho-binfmt`, a symlink to the loader that  
`make loader` creates, with the path of the file. Check that binfmt_misc is available:

```sh
tools/binfmt.sh status
```

If it says that binfmt_misc is not mounted, mount it as root with  
`mount -t binfmt_misc binfmt_misc /proc/sys/fs/binfmt_misc`. The kernel needs to be built with  
`CONFIG_BINFMT_MISC`, which an Android kernel may lack.

Register the entries as root, with `-n` to see first what would be done. Remove them again with  
`unregister`.

```sh
tools/binfmt.sh -n register
sudo tools/binfmt.sh register
sudo tools/binfmt.sh unregister
```

Registrations are lost at reboot. For a permanent one, write the entries for systemd-binfmt  
and let it load them:

```sh
tools/binfmt.sh conf | sudo tee /etc/binfmt.d/macho-run.conf
sudo systemctl restart systemd-binfmt
```

The interpreter path in the entries is the absolute path of `macho-binfmt`, so register again after  
you move the directory. `-i PATH` selects another interpreter.

**Entries.** The four entries match the first 8 bytes of a file:

| Entry | Matches |
|---|---|
| `macho-run-64` | thin x86_64 and arm64 (`MH_MAGIC_64`, CPU type 0x01000007 or 0x0100000c) |
| `macho-run-32` | thin 32-bit ARM and arm64_32 (`MH_MAGIC`, CPU type 0x0c or 0x0200000c) |
| `macho-run-i386` | thin i386 (`MH_MAGIC`, CPU type 7) |
| `macho-run-fat` | universal files (`0xcafebabe` or `0xcafebabf`) with at most 31 architectures |

A Java class file starts with the same bytes as a universal file: `0xcafebabe`, then a version.  
The mask requires the last byte of the architecture count to be below 32, and the major version of a  
class file is at least 45, so no class file matches. [binfmt-magic.sh](tests/binfmt-magic.sh) applies the masks to generated headers  
and to files that you name.

**Flags.** The entries use `P` and `O`:

- `P` keeps the original `argv[0]`. Without it the kernel replaces `argv[0]` with the full path, and  
  a program that looks at its own name (a multi-call tool, `clang++`, Clang's driver mode) sees the  
  wrong one. The kernel runs `macho-binfmt PATH ARGV0 ARG...`.
- `O` makes the kernel open the file and pass the descriptor. The loader reads the program from it,  
  so a file that you can execute but not read starts too. The loader reads dylibs and other files  
  by path as usual.
- `C` is not used. It would run the loader with the setuid and setgid credentials of the file.
- `-F` adds `F`: the kernel opens `macho-binfmt` at registration. That makes it work in chroots  
  and containers where the path does not exist. A rebuilt loader takes effect only after you  
  register again.

**Behavior.** A program started this way runs as with `macho-run` without options: the same  
[choice of the mode](#native-mode), the same messages and the environment of the calling process.  
Set `MACHO_RUN_UNICORN=1` to use Unicorn anyway, for example on a CPU that lacks  
instructions the program needs. There is no way to pass `--arch`, `--cpu` or `--env`. Use `macho-run`  
for that. Programs that the guest starts run through `macho-run` as before.

To try it without root, `unshare -Urm` gives a shell with its own binfmt_misc mount (Linux 6.7 or  
later) in which `tools/binfmt.sh register` works. [binfmt-run.sh](tests/binfmt-run.sh) does that and  
checks `argv[0]`, arguments, the environment, the exit status and an unreadable file. `make check`  
runs only the magic test.

On an Android phone with an Arch chroot, binfmt_misc is part of the kernel, not of the chroot. Check  
`grep binfmt /proc/filesystems` and `ls /proc/sys/fs/binfmt_misc` from inside the chroot as root. If  
the directory is missing, mount it as above. The kernel looks up the interpreter path in the  
namespace of the process that starts the program. If that namespace does not see the chroot's  
files, register with `-F`. This is not tested.

## Test a compiler

Start with the same source, target and optimization level in GCC and Clang. If both builds  
fail the same way, check the runtime and the test's assumptions before investigating code  
generation. If only GCC fails, check whether switching from libgcc to compiler-rt changes  
the result.

The scripts that run GCC's own tests need its sources: set `G=<dir>`.

- [run-torture.py](tests/run-torture.py) runs GCC's C torture tests. Its `compare` command  
  compares two result files.
- [run-dejagnu.sh](tests/run-dejagnu.sh) and [run-dejagnu-cxx.sh](tests/run-dejagnu-cxx.sh)  
  run GCC's DejaGnu tests with the `macho-run` board.
- [abi/](tests/abi/) and [abi-cxx/](tests/abi-cxx/) mix GCC and Clang callers and callees  
  on 32-bit ARM. The C++ tests also pass exceptions across that boundary.
- [run-helpers-test.sh](tests/libgcc/run-helpers-test.sh) compares libgcc with compiler-rt.  
  [dylib-tests.sh](tests/dylib-tests.sh) compares static and dynamic links.

For example, to run GCC's `execute.exp` for arm64_32, adjust the SDK and library paths below.  
Use `execute.exp=2000*` in single quotes to narrow the run to matching tests.

```sh
G=/path/to/gcc EMU_RUN=macho-run EMU_ARCH=arm64_32 EMU_VERSION_MIN=10.2 \
  GCC_UNDER_TEST="arm64_32-apple-darwin27.3-gcc -mwatchos-version-min=10.2 -isysroot $PWD/sdks/WatchOS27.3.sdk" \
  EMU_HELPERS="/path/to/libgcc.a /path/to/libemutls_w.a" \
  tests/run-dejagnu.sh -o "$PWD/tmp/dg" execute.exp
```

In an earlier arm64 run, 8,326 of 8,332 GCC test programs produced the same output here and in  
the iOS Simulator. The other six printed stack addresses.

## C library notes

The C library in [src/macho-runtime/](src/macho-runtime/) is small. It covers the functions that the  
tests and the Clang and GCC drivers need, and the ones that the tools of OSXCross (`codesign`,  
`xc-sdk-gen`, `xcodebuild`) call.  
Its sources are in [libc/](src/macho-runtime/libc/), in directories by subject (`string/`, `stdio/`,  
`stdlib/`, `malloc/`, `locale/`, `file/`, `process/` and so on). `system/` also holds the files that  
mix several subjects, `arch/` the code for one architecture, and `bsd/`, `db/`, `libm/` and `regex/`  
the third party code.  
The linker takes whole members of `libc.a`, so a program that defines its own `strcpy` must not  
get a second one. [tools/split-libc.py](src/macho-runtime/tools/split-libc.py) therefore cuts the  
files that `build.sh` lists for it (`string/string.c`, `malloc/malloc.c` and others) into one unit per  
global function, each with [libc/libc-shared.h](src/macho-runtime/libc/libc-shared.h); the variables  
that they share are in [libc/libc-data.c](src/macho-runtime/libc/libc-data.c).  

The functions of `<string.h>` that programs call most have a file each in  
[libc/string/](src/macho-runtime/libc/string/): `memcpy`, `memmove`, `memset`, `memcmp`, `bcmp`,  
`memchr`, `memmem`, `memset_pattern4`, `8` and `16`, `strlen`, `strnlen`, `strcpy`, `stpcpy`,  
`strncpy`, `strcmp`, `strncmp`, `strchr`, `strrchr` and `strstr`. They work on vectors (up to SSSE3  
on x86_64, SSE3 on i386, NEON on ARM; ARMv6 has none). On x86_64 they use AVX2 when the CPU has it and the system saves the  
YMM registers, which [cpu-x86_64.c](src/macho-runtime/libc/string/cpu-x86_64.c) checks at the first  
call. Unicorn has no AVX2, so the baseline runs there.  

- `memcpy` copies like `memmove`: overlapping areas are copied correctly, as on macOS.  
- The functions for strings read past the NUL, at most to the end of its page.  

Real implementations of the functions that are easy to miss:  

- Files: `open` and `openat` (with the flags of Darwin and its errno values), `read`, `write`, `readv`,  
  `writev`, `pread`, `pwrite`, `lseek`, `rename`, `unlink`, `mkdir`, `rmdir`, `chdir`, `fchdir`, `mkstemp`,  
  `mkstemps`, `mkostemp`, `mkostemps`, `mkdtemp`, `mkfifo`, `mkfifoat`, `chmod`, `chown`, `truncate`, `ftruncate`, `utimes`, `lutimes`, `futimes`, `futimens`, `umask`, `dup`,  
  `dup2`, `pipe`, `fsync`, `flock`, `realpath`, `access`.  
  `stat`, `lstat`, `fstat` and `fstatat` fill every field of `struct stat` of the SDK, including the  
  nanoseconds and the birth time (the modification time on a host without it). `statfs`, `fstatfs`,  
  `statvfs` and `fstatvfs` report the file system of the host (`f_type` is the number of the host,  
  `f_fssubtype` is 0).  
  The `*at` calls (`mkdirat`, `unlinkat`, `renameat`, `symlinkat`, `readlinkat`, `linkat`, `fchmodat`,  
  `fchownat`, `utimensat`, `faccessat`) take `AT_FDCWD` or a directory descriptor, and the flags  
  `AT_SYMLINK_NOFOLLOW`, `AT_SYMLINK_FOLLOW`, `AT_REMOVEDIR` and `AT_EACCESS`; other flags give `EINVAL`.  
  `fcntl` handles `F_DUPFD`, `F_DUPFD_CLOEXEC`, `F_GETFD`, `F_SETFD`, `F_GETFL`, `F_SETFL` (`O_APPEND`,  
  `O_NONBLOCK`, `O_ASYNC`), `F_GETOWN`, `F_SETOWN`, `F_GETLK`, `F_SETLK`, `F_SETLKW`, the `F_OFD_` locks,  
  `F_GETPATH`, `F_FULLFSYNC` and `F_BARRIERFSYNC`. `F_NOCACHE`, `F_RDAHEAD`, `F_NODIRECT`,  
  `F_GLOBAL_NOCACHE` and `F_FLUSH_DATA` succeed without effect. Other commands give `EINVAL`. Record  
  locks belong to the emulator process, so two guest processes conflict as two host processes.  
  `open` accepts `O_NONBLOCK`, `O_APPEND`, `O_SYNC`, `O_DSYNC`, `O_NOFOLLOW`, `O_NOFOLLOW_ANY` (as  
  `O_NOFOLLOW`), `O_DIRECTORY`, `O_NOCTTY`, `O_ASYNC`, `O_CLOEXEC`, `O_SHLOCK`, `O_EXLOCK`, `O_EVTONLY`  
  and `O_SYMLINK` (Linux hosts).  
- Processes: `fork`, `execve`, `execv`, `execvp`, `execl`, `execle`, `execlp`, `posix_spawn`,  
  `posix_spawnp`, `waitpid`, `wait3`, `wait4`, `system`. `execvp` searches `PATH` of the current  
  environment (default `/usr/bin:/bin`).  
- Ids and limits from the host: `getuid`, `geteuid`, `getgid`, `getegid`, `getgroups`, `setgroups` (fails with `EPERM`, the list cannot be changed), `issetugid`, `getpgrp`,  
  `getpgid`, `setpgid`, `getsid`, `setsid`, `getrlimit` and `setrlimit` (with Darwin's resource  
  numbers; `RLIMIT_STACK` is the stack of the program, `--stack-mb`, and cannot be changed), `getrusage`  
  (with `--native` only the time of the loader, not of the helper that runs the program).  
  `setuid`, `seteuid`, `setreuid` and the `gid` calls succeed for the current ids and fail with `EPERM`  
  otherwise, as for a user without privileges. `getpriority` and `setpriority` keep the nice value of the  
  process in the C library, without effect on the host; other processes report 0. `getdtablesize`  
  is `RLIMIT_NOFILE`.  
- Directories: `opendir`, `fdopendir`, `readdir`, `readdir_r`, `rewinddir`, `telldir`, `seekdir`, `closedir`, `dirfd`
  with `d_type`, `d_namlen`, `d_ino` and `d_seekoff` (the host lists the whole directory when it is opened),
  `scandir`, `alphasort`, `ftw`, `nftw` (without `FTW_CHDIR`), and `symlink`, `readlink`, `link`. `fts` is  
  missing.  
- Environment: `getenv`, `setenv`, `unsetenv`, `putenv` (they change `environ` of the program only). `setenv`  
  writes over or frees the strings that it allocated itself. A pointer that `getenv` returned for such a variable  
  is not valid after the variable has changed. The strings of `putenv` and of the initial environment are never  
  changed or freed.  
- System V IPC: `ftok`, `semget`, `semop`, `semctl`, `shmget`, `shmat`, `shmdt`, `shmctl`, `msgget`, `msgsnd`,  
  `msgrcv` and `msgctl`. The semaphore sets, segments and queues are those of the host (see `ipcs`), with its  
  limits, and they stay there until the program removes them.  
- Mach: `mach_task_self`, `mach_host_self`, `host_page_size` (16 KiB on arm64 and arm64_32,  
  4 KiB on x86_64, i386 and 32-bit ARM), the host and task queries and the semaphores of  
  [System queries](#system-queries), [Mach messages](#mach-messages), `vm_allocate`, `vm_deallocate`,  
  `vm_remap`, `vm_protect` and the `mach_vm_*` variants of the first three. See [Memory](#memory) for `mmap` and the other memory calls.  
- Strings: `string.h` and `strings.h` as on macOS 26, including `strlcpy`, `strlcat`, `strsep`, `strnstr`,  
  `strcasestr`, `strndup`, `stpcpy`, `memmem` (NULL for an empty needle, as on Darwin), `memccpy`, `memset_s`,  
  `fls` and `swab`. `strcmp`, `memcmp` and their relatives return the difference of the first differing  
  bytes (as unsigned values), not -1 and 1; Clang folds calls with constant arguments to -1 and 1.  
  `strerror`, `strerror_r`, `perror`, `strsignal`, `sys_errlist` and `sys_siglist` have the texts of macOS 26.  
- Formatting and numbers: the `printf` family (`%a`, positional arguments, `%ls`, `%lc` and `long double`  
  included), the `scanf` family, `strtod`, `strtof`, `strtold` (hexadecimal floats, `inf`, `nan`), `strtol`  
  and the other integer conversions, `strtonum`, `atof`, `atoi`. Output and input of floating point numbers are exact and  
  rounded to nearest, ties to even. The decimal point of `printf`, `scanf` and `strtod` is the one of `LC_NUMERIC`  
  (`,` in `de_DE`); the thousands grouping of `%'d` is not implemented. `ecvt`, `fcvt` and `gcvt` round like `printf`; their results for zero, infinity, NaN and negative digit counts are those of macOS 26.  
  On x86_64, `%La` of a `long double` prints the top nibble of the 64-bit mantissa before the point (`0xcp-2`  
  for 3.0L), as Darwin does.  
  `arc4random` and `arc4random_uniform` come from the host. The math functions are in [Math library](#math-library).  
  `rand`, `rand_r`, `random`, `initstate`, `setstate` and the `*rand48` functions give the same numbers as macOS for a seed. `qsort`, `qsort_r`,
  `qsort_b`, `heapsort` and `mergesort` sort like macOS. `qsort`, `qsort_r`, `qsort_b` and `heapsort` call the  
  comparison function in the order of macOS 26, so equal elements end up in the same order.  
- Patterns and ids: `fnmatch` with Darwin's flags (single-byte characters; a `[` without its `]` returns 2 once a  
  character is left to match, as on macOS 26), `getdate` with `DATEMSK` and `getdate_err`, `uuid_generate`, `uuid_generate_random`, `uuid_generate_time` (version 1 with a random node),  
  `uuid_parse`, `uuid_unparse` and its `_lower` and `_upper` forms, `uuid_compare`, `uuid_copy`, `uuid_clear`,  
  `uuid_is_null`. The regular expressions are in [Regular expressions](#regular-expressions).  
- The `*_l` variants of the `printf` and `scanf` families, `strtol_l` and the other integer conversions,  
  `ato*_l`, `wcsto*_l`, `strptime_l`, `tolower_l` and `toupper_l` run their function with the given locale  
  as the locale of the thread (a null locale is the C locale, as on Darwin).
- Limits: `sysconf`, `pathconf`, `fpathconf` and `confstr` return the values of macOS 26.  
- Memory: `malloc_size` of a pointer that malloc did not return is 0, `realloc(p, 0)` returns a minimum-size block,
  `aligned_alloc` needs a power of two and a size that is a multiple of it, and `valloc`, `reallocf` and the
  `malloc_zone_*` calls exist (see [Malloc zones](#malloc-zones)). `mincore` never fails: a page is 0x87 (resident) when it has
  been written, else 0x80 (a page that was only read looks like one that was not touched).  
  `malloc_size` and `malloc_good_size` follow Darwin's size classes on 64-bit targets: 16 byte steps up to 1008, 512
  byte steps up to 32768 and whole pages above.  
  `free` clears blocks of up to 1008 bytes, as on macOS 26, where programs can depend on it without knowing. It does so  
  for every platform. A second `free` ends the program with `SIGABRT` while the block is still free and mapped, unless two  
  threads free it at the same moment. Very large blocks are unmapped by `free`.  
- Sockets: `socket`, `socketpair` (AF_UNIX), `bind`, `listen`, `accept`, `connect`, `send`, `sendto`, `sendmsg`, `recv`,
  `recvfrom`, `recvmsg` (with `SCM_RIGHTS` over AF_UNIX and `IP_PKTINFO` and `IPV6_PKTINFO` for datagrams), `shutdown`, `getsockname`, `getpeername`, `setsockopt`,
  `getsockopt`, `poll`, `select` (also `select$DARWIN_EXTSN`), `sendfile`, `sendmsg_x`, `recvmsg_x`, `connectx`, `dup`, and `fcntl` (`F_GETFL`, `F_SETFL` with `O_NONBLOCK`, `F_DUPFD`) and `ioctl`
  (`FIONBIO`, `FIONREAD`). A socket is a host socket: AF_UNIX, AF_INET and AF_INET6 work like on the host, and the loader
  converts `sockaddr` (with `sa_len`), `msghdr`, the constants and the errno values to Darwin's. `getaddrinfo`,
  `getnameinfo`, `gethostbyname`, `gethostbyname2` and `gethostbyaddr` resolve through the host, so they see the
  host's `/etc/hosts` and DNS configuration. `getservbyname`, `getservbyport`, `getprotobyname` and `getprotobynumber` read the host's `/etc/services` and  
  `/etc/protocols`. `inet_pton` and `inet_ntop` handle IPv6, and there are `inet_aton`,
  `inet_addr` and `inet_ntoa`. The options are those of `SOL_SOCKET` that programs set (`SO_REUSEADDR`, `SO_REUSEPORT`,
  `SO_KEEPALIVE`, `SO_LINGER`, `SO_SNDBUF`, `SO_RCVBUF`, `SO_SNDTIMEO`, `SO_RCVTIMEO`, `SO_ERROR`, `SO_TYPE`,
  `SO_NOSIGPIPE`), `TCP_NODELAY`, `TCP_MAXSEG`, `TCP_KEEPALIVE`, `TCP_KEEPINTVL`, `TCP_KEEPCNT`, `IPV6_V6ONLY` and the IP
  and IPv6 TTL, TOS and multicast options (also  
  source-specific ones and the `MCAST_*` options of RFC 3678). Other options fail with `ENOPROTOOPT`. A blocking call waits in the host
  with real threads (`--native`), so only its thread waits. With Unicorn and `--green-threads` the thread gives its turn
  to the others until the descriptor is ready, so a server thread and a client thread in one program work.
  A write to a closed connection fails with `EPIPE` and sends `SIGPIPE`, unless the socket has `SO_NOSIGPIPE` or
  `send` has `MSG_NOSIGNAL`.
  Where Darwin differs from Linux: `shutdown` fails with `ENOTCONN` for a side that is shut already (also when the
  peer's end of the stream has arrived) and for a socket without a peer; `getsockopt(SO_ACCEPTCONN)` fails with
  `ENOPROTOOPT`; an accepted socket has `O_NONBLOCK` when the listening socket has it; `select` ignores a
  descriptor that is not open and lies beyond the descriptor table (25 entries, then 50, 100, 200, ...) and fails with
  `EBADF` for one inside it.
  `getifaddrs`, `if_nametoindex`, `if_indextoname` and `if_nameindex` report the interfaces of the host (their names,  
  such as `lo` and `eth0`, too) in the layouts of Darwin: `AF_LINK` with `if_data`, `AF_INET` and `AF_INET6` with the  
  scope id of link-local addresses.
- `kqueue`, `kevent` and `kevent64` ([syscalls/kqueue.cpp](src/loader/syscalls/kqueue.cpp)), with the filters  
  `EVFILT_READ` and `EVFILT_WRITE` (pipes, sockets, terminals and files, with the byte counts in `data` and  
  `EV_EOF`), `EVFILT_TIMER` (all units, `NOTE_ABSOLUTE`, periodic timers count the expirations),  
  `EVFILT_SIGNAL` (signals sent to the process with `kill`, a timer or from the host, also when blocked or  
  ignored; `raise` and `pthread_kill` don't count, as on Darwin), `EVFILT_PROC` with `NOTE_EXIT` and  
  `NOTE_EXITSTATUS`, `EVFILT_VNODE` (Linux: inotify, `NOTE_DELETE`, `NOTE_WRITE`, `NOTE_EXTEND`, `NOTE_ATTRIB`,  
  `NOTE_LINK`, `NOTE_RENAME`) and `EVFILT_USER`, and the flags `EV_ADD`, `EV_DELETE`, `EV_ENABLE`, `EV_DISABLE`,  
  `EV_ONESHOT`, `EV_CLEAR`, `EV_DISPATCH` and `EV_RECEIPT`. Failed changes come back as `EV_ERROR` events, as on  
  Darwin. As there, a kqueue takes either `kevent` or `kevent64` (the other fails with `EINVAL`), and it is not  
  inherited by `fork`. Missing: the other filters (`EINVAL`), `NOTE_FORK`, `NOTE_EXEC`  
  and `NOTE_SIGNAL` of `EVFILT_PROC` (accepted, never reported), `kevent_qos`, and `poll` or `select` on a kqueue  
  descriptor (never ready). `EV_CLEAR` on a socket reports again when the byte count grew since the last `kevent`,  
  so data that arrives after a read of the same amount is missed. On a pipe any change of the count reports, as  
  on Darwin. The `fflags` of `EV_EOF` are 0, not the error of the socket. A listening socket reports 1 in `data`, not the number of  
  connections that wait.
- Standard I/O (`FILE`, [libc/stdio/stdio.c](src/macho-runtime/libc/stdio/stdio.c) and  
  [libc/stdio/stdio-extra.c](src/macho-runtime/libc/stdio/stdio-extra.c)), as in the BSD libc of Darwin: a buffer  
  per stream, fully buffered for files and pipes, line buffered for a terminal, unbuffered for `stderr`.  
  `exit` and a return from `main` write out the buffers, `_exit` and `abort` don't. The inline `getc`  
  and `putc` of `<stdio.h>` work on the same structure. A stream locks itself; `flockfile`,  
  `ftrylockfile` and `funlockfile` are recursive, so threads get whole lines from `fprintf`.  
  Besides `fopen` (modes `r`, `w`, `a`, `+`, `b`, `x`, `e`), `fdopen`, `freopen`, `fclose`, `fflush` (also  
  `fflush(NULL)` and on input), `setvbuf`, the character, line and block functions, `ungetc` (any number of  
  characters), `fseek`, `fseeko`, `ftell`, `ftello`, `fgetpos`, `fsetpos` and `rewind`, there are  
  `getline`, `getdelim`, `fgetln`, `tmpfile`, `popen` and `pclose` (the command runs with `/bin/sh -c` of the  
  host), `fmemopen`, `open_memstream`, `funopen` (and `fropen`, `fwopen`), `dprintf` and `fpurge`.  
  The wide character functions of `<wchar.h>` are there as well, with their `_l` variants: `fwide`,  
  `fgetwc`, `fputwc`, `ungetwc`, `fgetws`, `fputws`, `fgetwln`, the `wprintf` and `wscanf` families and  
  `open_wmemstream`. A stream converts with the locale that is current at each call.  
- `mach_absolute_time`, `ldexp`, `exp2`, `uuid_unparse`, `getentropy`.  
- `iconv` ([libc/locale/iconv.c](src/macho-runtime/libc/locale/iconv.c)) with these encodings and the names that macOS  
  accepts for them. The `libiconv_*` names exist too.  
  - Unicode: UTF-7, UTF-8, UTF-16, UTF-32 (with `LE` and `BE`), UCS-2, UCS-4, WCHAR_T (little endian).  
    As on macOS, `UTF-16` and `UTF-32` write a byte order mark and big endian, and read a mark, else  
    big endian; `UCS-2` and `UCS-4` are big endian without a mark.  
  - ASCII, ISO-8859-1 to -11 and -13 to -16, CP1250 to CP1258, KOI8-R, KOI8-U, CP437, CP850, CP866,  
    MacRoman.  
  - Japanese: EUC-JP, Shift_JIS, CP932, ISO-2022-JP. Chinese: EUC-CN, GBK, GB18030, Big5, CP950,  
    Big5-HKSCS. Korean: EUC-KR, CP949, ISO-2022-KR.  
  - `//TRANSLIT` and `//IGNORE` work as on macOS, and like macOS some single byte code sets write a  
    similar character for one they lack, without a suffix.  
  - Differences from macOS 26: the encoders of BIG5-HKSCS and ISO-2022-KR, which are broken there, work  
    here. Three BIG5 codes (C87A, C87C, C8A4) give characters of plane 2. The encoders of ISO-8859-2  
    and -3 have no words such as `gal.` for characters they lack. After `E2BIG`, `*outbuf` is always  
    behind what was written, which macOS 26 did not do in all cases that were tried. GB18030 has no characters beyond U+FFFF, as on macOS. ISO-2022-JP-1,  
    ISO-2022-JP-2, ISO-2022-CN, UTF-8-MAC, EBCDIC and the other encodings of macOS are missing.  
  - The tables in [libc/locale/iconv-tables.h](src/macho-runtime/libc/locale/iconv-tables.h) are written by  
    [tools/gen-iconv-tables.py](tools/gen-iconv-tables.py).  
- Atomics: the functions of `<libkern/OSAtomic.h>` (`OSAtomic*`, `OSMemoryBarrier`, `OSSpinLock*` and the atomic  
  queues; the FIFO queues for macOS). The queues take a lock, so unlike Apple's they are not safe in a signal  
  handler.  
- `wcscasecmp`, `wcsncasecmp`, `wcpcpy`, `wcpncpy`, `wcstoimax`, `wcstoumax`, `a64l`, `l64a`, and `digittoint`,  
  `isascii` and `toascii` as functions.  
- `strfmon` and `strfmon_l` (FreeBSD's).  
- The vis(3) family: `vis`, `nvis`, `svis`, `snvis`, the `strvis`, `strnvis`, `strsvis` and `strunvis` variants  
  and `unvis` (NetBSD's).  
- `fmtcheck` and `fparseln`.  
- `<search.h>`: `hsearch` (with `hcreate`, `hdestroy`), `lsearch`, `lfind`, `insque`, `remque`, besides the  
  `tsearch` family; the red-black trees of `<sys/rbtree.h>` (NetBSD's).  
- `psort`, `psort_r`, `psort_b` (in the calling thread), `radixsort` and `sradixsort` (FreeBSD's).  
- `err`, `warn` and their relatives, `errc`, `warnc`, `err_set_file`, `err_set_exit` and `err_set_exit_b`.  
- `setmode`, `getmode`, `strtofflags`, `fflagstostr`, `getbsize` (FreeBSD's), `devname`, `devname_r`, `getwd`,  
  `sranddev`, `user_from_uid` and `group_from_gid`.  
- The `cgetent(3)` family of capability files (FreeBSD's; `<file>.db` is not read).  
- `dispatch_assert_queue$V2`, `dispatch_assert_queue_not$V2` and `dispatch_queue_create_with_target$V2`, the names  
  that newer SDK headers use.  
- `vm_copy` and `vm_map` (anonymous memory only, no memory objects). `mach_make_memory_entry` and  
  `mach_make_memory_entry_64` fail with `KERN_NOT_SUPPORTED`; on macOS they succeed.  
- `mach_msg_server` and `mach_msg_server_once` (not on tvOS and watchOS), with `NDR_record`.  
- `pthread_attr_setstackaddr` and `pthread_attr_getstackaddr`. As with `pthread_attr_setstack`, the address is  
  kept, but a thread runs on a stack of the runtime.  
- `proc_listallpids`, `proc_listchildpids` and `proc_listpgrppids` where the SDK has `<libproc.h>`. The emulator's  
  own helper process shows up as a child.  
- `getiopolicy_np` and `setiopolicy_np`: the policies are kept, no I/O behaves differently.  
- `gethostid` (0), `getdomainname` (empty), `adjtime` (`EPERM`), `sbrk` (a region of its own of 4 MB that does not  
  shrink) and `brk` (`ENOMEM`), as for an unprivileged program on macOS 26.  
- On Intel macOS also `finite`, `drem`, `gamma` (`tgamma`, as on Darwin), `significand` and `nlist`.  
- `inet_network`, `inet_netof`, `inet_lnaof`, `inet_makeaddr`, `inet_net_pton`, `inet_net_ntop` and the IPv6  
  option and routing header calls `inet6_opt_*`, `inet6_rth_*` and `inet6_option_*` (FreeBSD's).  
- `dbopen` (btree, hash, recno) and the `dbm_*` calls of `<ndbm.h>` (FreeBSD's).  
- `asl_*` within one process: messages and queries in memory, output to stderr (`ASL_OPT_STDERR`) and to files  
  (`asl_add_log_file`, `asl_add_output_file`). There is no log daemon and no store: a message that goes to no file  
  is dropped and `asl_search` finds nothing.  
- `mbr_*` without a directory service: a user or group has the UUID that macOS gives one without a directory record,  
  names and group members come from the user database of the host, and the calls that need a SID return `ENOENT`.  
- `getsectdatafromFramework`, `getsectbynamefromheaderwithswap(_64)` (converts the segment commands and sections  
  in place) and `NXCombineCpuSubtypes`.  

Stubs that fail like a system without the feature (no abort, the errno values of Darwin):  

| Functions                                                      | Result                           |
|----------------------------------------------------------------|----------------------------------|
| `clonefile`, `fsctl`, `gethostuuid`, `kdebug_trace`            | -1, `ENOTSUP`                    |
| `tcgetattr`, `tcsetattr`                                       | -1, `ENOTTY`                     |

Guest file descriptors are host descriptors. The loader keeps its own at 32768 and above (half of  
the host's hard limit when that is lower), which is also the hard limit that the program sees, so  
that for the program they are closed. On the host, descriptors above 2 always have  
`FD_CLOEXEC`. The loader keeps the flag of the guest (`O_CLOEXEC`, `fcntl` with `F_SETFD`,  
`F_GETFD`, `F_DUPFD` and `F_DUPFD_CLOEXEC`, `dup`) and applies it when the guest starts a program.  
The errno values of the host that differ from Darwin (`EAGAIN`, `ENAMETOOLONG`, `ENOTEMPTY`, `ELOOP`,  
`EOVERFLOW`, `ENOTSUP`, the socket errors and others) are translated on Linux hosts. `unlink` of a  
directory gives `EPERM`, as on Darwin.  
`st_rdev` of `/dev/null`, `/dev/zero`, `/dev/random`, `/dev/urandom`, `/dev/tty`, `/dev/console`, `/dev/ptmx` and the pseudo
terminals has the major and minor numbers of Darwin (`/dev/null` is 3, 2).  

`fork` copies the process in all modes. As on macOS, the child has only the thread that called `fork`, no pending  
signal, no timer and no kqueue, and the functions of `pthread_atfork` run in both processes. The locks of the C library  
and of the malloc zones are free in the child. If another thread was using a [cache of `malloc`](#memory) at the moment of  
the `fork`, this cache and its free blocks are lost in the child, which uses the heap instead. The statistics of `malloc`  
in the child can be off by the calls that were running in other threads. `vfork` makes such a copy with Unicorn, and the  
parent does not wait for the child.

With `--native`:

- `fork` copies the memory that the program has written at once, not page by page on the first write.  
  Creating the child and waiting for it took about 12 ms with 10 MB, 90 ms with 200 MB and 300 ms with 1 GB on a PC,  
  and 27 ms, 160 ms and 890 ms on a Dimensity 9000 (both under load).  
  `posix_spawn` and `vfork` copy nothing.
- `vfork` shares the memory with the child until it calls `exec` or `_exit`, and the calling thread of the parent waits  
  until then. macOS 26 copies the memory, and the parent does not wait. A program that uses `vfork` as POSIX allows (only  
  `exec` or `_exit` in the child) does not notice the difference, only one that changes variables in the child does.  
  `vfork` and `exec` took 2 to 7 ms on the PC and 7 ms on the Dimensity 9000, with 10 MB as with 1 GB.
- `vfork` copies like `fork` with `--green-threads` when the program has more than one thread, in the child of another  
  `vfork`, and on a host without `pidfd_open` (Linux before 5.3).
- In the child of `vfork`, `dlopen` and `dlclose` fail until `exec`.
- The CPU time of a child (`wait4`, `getrusage(RUSAGE_CHILDREN)`) includes that of the process that ran its  
  program. A child that `SIGKILL` ends reports only that of its loader.
- `fork` fails with `ENOMEM` without memory for the copy, and with `EAGAIN` without processes or descriptors.  
  The parent goes on as before.
- `execve` ends the program with exit status 119 when the host cannot start the file for a reason that the loader does  
  not find before (real threads only). It checks the permission, the interpreter of a `#!` line and for a text  
  file without one (`ENOEXEC`).
- `shm_nattch` of System V shared memory does not count the child.

### Files, directory trees and ACLs

- `glob`, `glob_b` and `globfree` are FreeBSD's ([libc/file/glob.c](src/macho-runtime/libc/file/glob.c)). A range such as
  `[a-z]` compares code points in every locale. Brace expansions are sorted together, as in FreeBSD 14.
- `fts_open`, `fts_open_b` and the other `fts_*` calls are FreeBSD's ([libc/file/fts.c](src/macho-runtime/libc/file/fts.c)),
  with the `FTS` and `FTSENT` of the SDK headers. The newer interface for deployment targets of macOS 28 (`$NFTS`)
  is missing.
- On x86_64 and i386 macOS only the `$INODE64` names of `glob` and `fts` exist.
- `removefile`, `removefileat` and the `removefile_state_*` calls work. The secure flags overwrite the data of a file
  with one hard link; whether the old blocks are gone depends on the host's file system.
- `creat`, `renamex_np` and `renameatx_np` (`RENAME_SWAP` and `RENAME_EXCL`, on Linux with `renameat2`; `ENOTSUP` on a host file system without the flag) work.
  `RENAME_SECLUDE`, `RENAME_NOFOLLOW_ANY` and `RENAME_RESOLVE_BENEATH` fail with `ENOTSUP`, as do `clonefile`,
  `clonefileat` and `fclonefileat`.
- ACLs exist in memory only (`sys/acl.h`, with the text and the external forms). A file has none: `acl_get_file` and
  the like fail with `ENOENT`, and setting a non-empty ACL on a file fails with `ENOTSUP`. There is no directory
  service, so `acl_to_text` knows names only for the UUIDs that stand for a user or group id.
- `filesec_t`, `statx_np`, `openx_np`, `mkdirx_np`, `mkfifox_np` and `chmodx_np` work with owner, group and mode.

### Math library

The `<math.h>`, `<complex.h>` and `<fenv.h>` functions are musl's, built into `libc.a` and into the
`libsystem` image (sources in [src/macho-runtime/libc/libm/](src/macho-runtime/libc/libm/), license in
`COPYRIGHT-musl` there). They compute in the emulated CPU, so results do not depend on the host.
`libc/libm/darwin.c` and `libc/libm/fenv.c` add what Darwin has and musl lacks. The library has:

- float, double and long double variants (long double is the x87 type on x86_64, else double);
- the Darwin names `__sinpi`, `__cospi`, `__tanpi` (and the `f` variants), `__exp10`, `__sincos_stret` and its
  relatives, `__fpclassify*`, `__isnan*` and the like, `__math_errhandling`, `lgamma_r`, `signgam`, `j0` to `yn`;
- `fenv_t` and the constants of the SDK, with `feclearexcept`, `fetestexcept`, `feraiseexcept`, `fegetround`,
  `fesetround`, `fegetenv`, `fesetenv`, `feholdexcept`, `feupdateenv`, `fegetexceptflag`, `fesetexceptflag`,
  `FE_DFL_ENV` and, on arm64, `FE_DFL_DISABLE_DENORMS_ENV`.

Behavior to know:

- Like Darwin, the functions raise exceptions and never set `errno` (`math_errhandling` is `MATH_ERREXCEPT`).
  glibc sets `errno` too.
- The library is built with `-ffp-model=strict`: the compiler neither moves floating-point operations across
  flag tests nor evaluates both branches of a condition, so the flags are those of the algorithm. musl's
  algorithms assume round to nearest; `libm-fenv.c` checks only that the common functions give nearly the
  same results in the directed modes.
- Errors against glibc (the largest of 3000 random inputs per function): up to 1 ulp for most functions, up to
  2 for the hyperbolic functions, `erfc`, `expm1` and `hypot`. Near their zeros `lgamma` is off by up to 147 ulps
  (`lgammaf` 15) and `y0` by 96. `tgamma` is off by up to 5.5 ulps, and `powl` by up to 416 ulps for large
  results on x86_64.
- Unicorn does not set the exception flags of x86_64 (SSE and x87): `fetestexcept` always returns 0 there. With
  `--native` and on arm64 and 32-bit ARM the flags work.
- `lrint` and `lround` of a value outside the range follow the CPU (arm64: saturation, x86_64: the most negative
  number), as on Darwin.
- The SIMD functions of libsystem_m (`__sin_d2`, `_simd_*`) and the half-precision functions are missing.
### Regular expressions

`regcomp`, `regexec`, `regerror` and `regfree` are musl's version of TRE (2-clause BSD license, sources in
[src/macho-runtime/libc/regex/](src/macho-runtime/libc/regex/)) with Darwin's `regex_t`, flags, error numbers
and messages, and the behavior of macOS 26 for basic and extended expressions. `REG_NOSPEC`, `REG_PEND`,
`REG_STARTEND`, `regncomp`, `regnexec`, the wide character functions (`regwcomp` and the others) and the `*_l`
variants work.

Known limits:

- `REG_ENHANCED` is there in part: `\|`, `\+` and `\?` in basic expressions and `\d`, `\w`, `\s` with their
  negations. Non-greedy repetition, `REG_MINIMAL`, `(?:...)`, word boundaries and the other escapes of the
  enhanced syntax are missing: `regcomp` returns `REG_INVARG`.
- Where a match can be divided among the groups in more than one way, the groups can report other offsets
  than on macOS, mostly with repeated or empty groups: `(a|ab)(c|bcd)(d*)` on `abcd` gives `a`, `bcd`
  and an empty third group, macOS gives `ab`, `c` and `d`. The offsets of the whole match are the same.
- An equivalence class `[[=e=]]` holds `e` only; macOS adds the accented letters in UTF-8 locales.
- Back references to multibyte characters and the offsets of `regwexec` are correct; macOS 26 finds no
  match for the former and reports offsets one too high for the latter.

### libdispatch

libdispatch (Grand Central Dispatch) is swift-corelibs-libdispatch (swift-6.4.4-RELEASE), built into `libc.a`
and into the `libsystem` image (sources in [src/macho-runtime/dispatch/libdispatch/](src/macho-runtime/dispatch/libdispatch/),
Apache License 2.0 with the Runtime Library Exception, `LICENSE` there). It is compiled with Darwin's headers as
for a generic Unix ([dispatch/emu-platform.h](src/macho-runtime/dispatch/emu-platform.h)): its own pool of worker
threads, a manager thread for timers and sources, and the futex calls of the loader. The changes for macho-run are
marked with `DISPATCH_EMU`. Programs use the SDK's headers and get queues (serial, concurrent, the global and the
main queue with `dispatch_main`), barriers, target queues, suspension, queue-specific data, groups, semaphores,
`dispatch_once`, `dispatch_apply`, `dispatch_after`, the block objects (`dispatch_block_create` and the like),
`dispatch_data`, `dispatch_read` and `dispatch_write`.

- Sources: timers, `DATA_ADD`, `DATA_OR`, and `READ` and `WRITE` on descriptors work. libdispatch does
  not use the C library's kqueue; [dispatch/kevent-local.c](src/macho-runtime/dispatch/kevent-local.c) stands in for
  the filters that these need. A `SIGNAL`, `PROC` or `VNODE` source is created but never fires (with
  `LIBDISPATCH_LOG=stderr`, libdispatch reports `kevent add: "Operation not supported"`). `dispatch_mach_create`
  returns `NULL`.
- `dispatch_io` and `dispatch_write` do not set `F_SETNOSIGPIPE` on a pipe as libdispatch does on macOS (the C
  library lacks it), so a write to a pipe without a reader sends `SIGPIPE`.
- When a worker blocks in a wait of libdispatch (a semaphore, a group, `dispatch_sync`) while work waits, another
  worker starts, as Darwin's kernel does, up to 255. A worker that blocks elsewhere (a mutex, `sleep`, `read`) does
  not start one.
- A descriptor that a read or write source watches is polled every millisecond, so that a wait for it can end at the
  next timer in the virtual clock of Unicorn and `--green-threads`.
- Messages that libdispatch logs before it crashes a program (`BUG IN CLIENT OF LIBDISPATCH`) go nowhere, as on a
  terminal of macOS; `--env LIBDISPATCH_LOG=stderr` shows them.

### CommonCrypto

`libc/crypto/commoncrypto.c` and `libc/crypto/commoncryptor.c` implement the interfaces of `<CommonCrypto/...>` that need  
no hardware: `CC_MD4`, `CC_MD5`, `CC_SHA1`, `CC_SHA224`, `CC_SHA256`, `CC_SHA384` and `CC_SHA512` (one-shot and  
`_Init`/`_Update`/`_Final`), `CCHmac*`, `CCKeyDerivationPBKDF` (PBKDF2 with HMAC-SHA-1 to SHA-512),  
`CCRandomGenerateBytes` and `CCCryptor*` / `CCCrypt` for AES (128, 192, 256), DES, 3DES and RC4 in ECB, CBC,  
CFB, CFB8, CTR and OFB mode, with PKCS7 padding for ECB and CBC. The results and the sizes of the output of  
update and final are those of macOS 26 ([commoncrypto-digest.c](tests/selftest/commoncrypto-digest.c),  
[commoncrypto-cryptor.c](tests/selftest/commoncrypto-cryptor.c)). `CCCryptorGCMOneshotEncrypt`, `CCCryptorGCMOneshotDecrypt` and the streaming `CCCryptorGCMAddIV`, `AddAAD`, `Encrypt`, `Decrypt`, `Final` and `Reset` of a `kCCModeGCM` cryptor (AES-GCM, IV of 12 bytes or more, as the SPI of macOS; a wrong tag gives `-4308` and the plaintext is written anyway) work too. Not implemented: CAST, RC2 and Blowfish  
(`kCCUnimplemented`), CCM and XTS, `CCCalibratePBKDF`, `CC_MD2`. As on macOS, decrypting with padding does  
not check the padding bytes, only a last byte between 1 and the block size is removed; `CCCryptorCreateFromData`  
allocates the cryptor itself and ignores the memory it gets.  

SHA-1 and SHA-256, also those of corecrypto (`ccsha1_di`, `ccsha256_di`, `CCDigest`), use the SHA  
extensions of x86 when the CPU has them ([sha.c](src/macho-runtime/libc/crypto/sha.c)).  

### Backtraces

`backtrace` walks the frame pointer chain (r7 on 32-bit ARM, as Darwin has it) and ends at the first frame  
pointer that is zero. `backtrace_symbols` and `backtrace_symbols_fd` print the lines of macOS 26 (`0   prog  
0x0000000100003f40 main + 32`, with the symbol from `dladdr`). A static program has no image list, so  
`dladdr` fails there and every line shows `???`; a program that links libSystem dynamically gets the names. The last  
frame is the `start` function of the runtime's startup code, where macOS shows `start` in dyld.  
Test: [backtrace.c](tests/selftest/backtrace.c), 64-bit only (32-bit lines have 8 hex digits).  

### Locales and wide characters

Programs start in the C locale. As on Darwin, its code set is `US-ASCII`, but every byte is a character  
(`mbrtowc` returns the byte value, `MB_CUR_MAX` is 1). `setlocale` and `newlocale` know the names of the  
directory `/usr/share/locale` of macOS 26 (`en_US.UTF-8`, `de_DE`, `fr_FR.ISO8859-15`, `ja_JP.SJIS`, ...) and  
`C`, `POSIX` (the name stays `POSIX`) and `C.UTF-8`. Other names fail with a null pointer, also `UTF-8`  
(that directory has `LC_CTYPE` only, so it works for `LC_CTYPE` alone), `en_US.utf8` and `xx_YY.UTF-8`.  
`setlocale(LC_ALL, "")` reads `LC_ALL`, `LC_<category>` and `LANG`. The environment of the guest is that of  
the host, so programs can switch to UTF-8 as they would on the host, unless you pass `--clean-env`.  

Every valid name has numeric, monetary, time and message data (`localeconv`, `nl_langinfo`): `de_DE` has  
the decimal point `,`, `%d.%m.%Y` and German day names. The data are not those of macOS 26, though many  
values are equal. Month and day names, `%p` and the separators and position of the currency symbol differ in  
a number of locales; in `de_DE.UTF-8`, for example, `%b` of March is `März` and `%p` is empty. `strftime`,  
`strptime`, `wcsftime` and their `_l` variants use the names and formats of `LC_TIME`, too. The data lack the  
second set of month names (`%OB` is `%B`) and the format of `%+`, which stays that of the C locale. The tables  
([libc/locale/locale-data.h](src/macho-runtime/libc/locale/locale-data.h)) are generated by  
[tools/gen-locale-data.py](src/macho-runtime/tools/gen-locale-data.py) from the locale sources of FreeBSD 13.5  
and, for what FreeBSD lacks, from CLDR 49.  

The characters follow the code set of the name. A name without a code set (`en_US`) and `UTF-8` names are  
UTF-8: `MB_CUR_MAX` is 4, and conversion rejects overlong forms, surrogates, values above U+10FFFF and the  
lead bytes C0, C1 and F5 to FF. `US-ASCII` names reject bytes above 127. The single-byte code sets  
(`ISO8859-1`, -2, -4, -5, -7, -9, -13, -15, `KOI8-R`, `KOI8-U`, `CP1251`, `CP866`, `PT154`) work like the C  
locale (a byte is a character of the same value), with the classes and case mapping of their characters.  
The names of `CP1131`, `ARMSCII-8`, `ISCII-DEV` and `Big5HKSCS` are valid, but their characters are bytes.  
The multibyte code sets `SJIS`, `eucJP`, `eucKR`, `eucCN`, `GB2312`, `GBK`, `GB18030`, `Big5` and `CP949` convert  
between bytes and `wchar_t` as macOS 26 does (`mbrtowc`, `wcrtomb`, `mbstowcs`, `MB_CUR_MAX`, with its checks and  
quirks; the `wchar_t` is the bytes as one number). The classes, case mapping and widths of their wide  
characters (`iswalpha`, `towupper`, `wcwidth` and the like) are not those of macOS 26. Those of `SJIS` are  
computed from Unicode 16 data for the characters of `CP932`. The others come from the `mklocale` sources of  
FreeBSD 10.4 (`GB2312` uses the table of `eucCN`), with two additions: upper and lower case characters,  
ideographs and phonograms are alphabetic, and ideographs are two columns wide. Characters that FreeBSD leaves  
out have no class, for example the `eucJP` characters of JIS X 0212. The tables  
([libc/locale/cjk-data.h](src/macho-runtime/libc/locale/cjk-data.h)) are generated by  
[tools/gen-cjk-data.py](tools/gen-cjk-data.py).  
UTF-8 locales have the Unicode character classes, case mapping and column widths (`iswalpha`, `towupper`,  
`wcwidth` and the like) for the whole range of Unicode, also for the bytes 128 to 255 of `isalpha(c)`, which  
Darwin treats as U+0080 to U+00FF. These tables ([libc/locale/unicode-data.h](src/macho-runtime/libc/locale/unicode-data.h))  
come from glibc 2.44 (Unicode 16), generated by  
[tools/gen-unicode-data.c](src/macho-runtime/tools/gen-unicode-data.c), and are only linked into programs that  
call `setlocale`, `newlocale` or `uselocale`.  

`strcoll`, `wcscoll` and the `_l` versions compare by byte value or code point in `C`, `POSIX` and `C.UTF-8`.  
The other locales order strings like macOS 26: the Unicode Collation Algorithm with the DUCET and the rules  
of CLDR for the language, so `a`, `A`, `ä`, `b`, `B` come in that order in `en_US.UTF-8`. Each locale sorts  
only the characters that macOS sorts there (the Latin locales no Cyrillic, for example). The other characters  
only count when everything else is equal. The tables  
([libc/locale/collation-data.h](src/macho-runtime/libc/locale/collation-data.h)) are generated by  
[tools/gen-collation-data.py](src/macho-runtime/tools/gen-collation-data.py) from the public Unicode files and  
add about 100 KB to programs that call `setlocale`, `newlocale` or `uselocale`. Differences from macOS:  

- In the Chinese, Japanese and Korean locales only ASCII is sorted this way. Ideographs, kana and Hangul are  
  compared by value.  
- `strcoll` returns -1, 0 or 1, not the difference of two weights. `strxfrm` and `wcsxfrm` keep the order of  
  `strcoll`, which those of macOS do not.  
- `be_BY.CP1131`, `kk_KZ.PT154`, `ARMSCII-8` and `ISCII-DEV` names compare by value.  
- Apple's C library misses a few contractions and ignored characters. In `hu_HU`, `dz` and `ddz` stay  
  contractions before every letter. In the single-byte locales, a symbol that is not sorted can count  
  differently before letters such as `Å`.  

`uselocale` sets a locale per thread.  

### Malloc zones

`malloc_default_zone`, `malloc_create_zone`, `malloc_destroy_zone`, the `malloc_zone_*` calls,  
`malloc_set_zone_name`, `malloc_default_purgeable_zone` and the list of registered zones (`malloc_zones`,  
`malloc_num_zones`, `malloc_zone_register`, `malloc_zone_unregister`) are in  
[libc/malloc/malloc-zone.c](src/macho-runtime/libc/malloc/malloc-zone.c). All zones of the C library allocate from the one  
heap, so `free` takes a block of any of them. `malloc_zone_from_ptr` therefore names the first registered  
zone of the C library for such a block, not the zone it came from, and `malloc_destroy_zone` does not free  
the blocks of the zone. A zone that the program registers itself (AddressSanitizer registers its own) gets  
the calls through its function pointers, and `malloc_size` and `malloc_zone_from_ptr` ask it for pointers  
that the heap did not return. `malloc_zone_statistics` reports the whole heap for every zone.  
`blocks_in_use` and `size_in_use` are exact while no other thread allocates or frees.  
`max_size_in_use` and `size_allocated` are approximate: they can be too low or too high by what the  
[caches of `malloc`](#memory) hold. As in libmalloc, `malloc_zone_register` makes the list read-only  
with `mprotect` after it adds a zone. Purgeable memory is never purged. `aligned_alloc` allocates from  
`malloc_default_zone()`, which a dylib can interpose for the calls inside the C library too: under  
AddressSanitizer its blocks come from ASan's zone, as on macOS, where ASan's zone is the default zone.  
The order of `malloc_zones` differs from macOS: there ASan's zone is the first one, here the C  
library's zone is.

`os_log` and its variants and `asl_log` drop the message: on macOS it goes to the system log, not to stdout or  
stderr. `os_log_type_enabled` is false for debug messages only, as on macOS 26.  

`syslog` drops the message for the same reason. With `LOG_PERROR` it also writes it to stderr, in the form of  
macOS 26. `setlogmask` applies to that copy.  

`getcontext`, `setcontext`, `makecontext` and `swapcontext` switch the callee-saved registers, the stack and the  
signal mask ([libc/thread/ucontext.c](src/macho-runtime/libc/thread/ucontext.c)). The registers in `uc_mcontext` are not in  
Darwin's layout.  

The user and group databases (`getpwnam`, `getpwuid`, `getpwent`, their `_r` variants, `getgrnam`, `getgrgid`,  
`getgrent` and theirs) read `/etc/passwd` and `/etc/group` of the host for every lookup  
([libc/user/passwd.c](src/macho-runtime/libc/user/passwd.c)), so users of NIS or LDAP are missing. `pw_passwd` is `********`
for an account with a login shell and `*` for the others, as macOS shows it, and `gr_passwd` is `*`. `initgroups` fails  
with `EPERM`, and `getusershell` reads `/etc/shells`.  

`getmntinfo` lists the mounts of the host (`/proc/self/mounts`, else only `/`) as `statfs` reports them. The  
`getfsent` calls find nothing, as on a Mac without `/etc/fstab`. On macOS x86_64, `stat`, `lstat`, `fstat`,  
`statfs`, `fstatfs` and `getmntinfo` also exist under their plain names, with the structs of 32-bit inode  
numbers (`_DARWIN_NO_64_BIT_INODE`). `realpath` also exists without `$DARWIN_EXTSN` on every platform.  

`wordexp` lets `/bin/sh` of the host expand the words, as Darwin runs its `/bin/sh`.  

Other calls that AddressSanitizer wraps: `tsearch`, `tfind`, `tdelete` and `twalk`  
([libc/stdlib/tsearch.c](src/macho-runtime/libc/stdlib/tsearch.c)); `waitid` (through `waitpid`, so without `WNOWAIT`);  
`sigwait`; `times` and `ftime`; `tempnam`; `ttyname` and `ttyname_r` (the name of the host's terminal);  
`getpass` (without turning off the echo); the Ethernet address calls with `/etc/ethers` of the host  
([libc/net/network-databases.c](src/macho-runtime/libc/net/network-databases.c)). `getutxent` and the other utmpx  
calls and `gethostent` find no entries; `if_indextoname` fails with `ENXIO`, and `mlockall` and  
`munlockall` with `ENOSYS`, as on macOS 26. For the ASan runtime of Xcode's clang: `sandbox_check` allows  
everything, `_dyld_get_image_uuid` gives the `LC_UUID` of a loaded image, and `pthread_atfork` registers  
handlers that `fork` runs.  

`daemon` forks as `fork` does (also with `--native`), and the first process leaves with `_exit(0)`.  
`readpassphrase` cannot switch off the echo of the user's terminal (nor of `/dev/tty`), like `getpass`.  

The quality of service classes of macOS (`pthread_set_qos_class_self_np` and the other `qos` calls) are stored and  
answered, nothing schedules by them; a thread without a requested class has `QOS_CLASS_DEFAULT`.  
`dlopen_preflight` loads and binds as `dlopen` would and unmaps again, without running initializers.  

`aio_*` and `lio_listio` ([libc/io/aio.c](src/macho-runtime/libc/io/aio.c)) run `pread`, `pwrite` and `fsync` on up to four  
threads of the program. A refused request (a pipe, a socket, a bad descriptor or  
argument) fails with `EAGAIN` and a failed one returns 0 from `aio_return`, as on macOS 26. A completion is notified with  
`SIGEV_SIGNAL` only, and the signal carries no `sigev_value`.  

The `notify_*` calls of `<notify.h>` ([libc/log/notify.c](src/macho-runtime/libc/log/notify.c)) work within one process:  
`notify_post` reaches only the registrations of the process itself, not other processes, and the system posts nothing.  

## Known limits

- The C library covers the functions needed by the tests and Clang. For the limits of  
  signals, see [Signals](#signals).
- Unicorn can miss unaligned accesses on ARM and unaligned `movaps` on x86_64.  
  `--check-align` covers selected 32-bit ARM instructions only.
- Native 32-bit ARM needs a CPU that runs AArch32 and a kernel built with `CONFIG_COMPAT`. Where only  
  some cores run AArch32 (the Dimensity 9000), the kernel moves the program to them itself  
  (`allow_mismatched_32bit_el0`).
- Natively, 32-bit programs that are not PIE need a low `vm.mmap_min_addr` (see [Native mode](#native-mode)).
- Under Unicorn and with `--green-threads`, `open` of a FIFO that waits for the other end stops all threads of  
  the program.
- Up to 4096 threads can run at a time in 64-bit programs. Other programs take thread stacks (512 KB by  
  default, as on Darwin) from 1 GB of address space that the heap shares, so they get fewer than 2000.  
  `pthread_cancel` is deferred only (see [Threads](#threads)).  
  armv6, armv7 and armv7s lack `__thread`.
- The runtime's image table holds the executable, libSystem and 254 dylibs. Beyond that,  
  initializers, thread-local storage and unwinding can fail. See [dlopen and the image list](#dlopen-and-the-image-list)  
  for what `dlopen` supports.
- Terminal settings can be changed on a Linux host only, and they are not restored after `SIGKILL`  
  (see [Terminals](#terminals)). A nested run whose parents have ended counts as the outermost one.
- arm64e: `--native` does not authenticate pointers, and under Unicorn only programs for macOS do  
  (see [arm64e](#arm64e-and-pointer-authentication)).
- An x86_64h executable runs only natively, on an x86_64 Linux host with the required  
  [CPU features](#missing-cpu-features). Unicorn lacks AVX support.

## Working on the emulator

For a missing C function, start in [src/macho-runtime/](src/macho-runtime/). After rebuilding  
the runtime, relink static tests to pick up the change. Dynamically linked tests load the new  
`libsystem` on the next run.

For a missing system call, check [the guest ABI](src/loader/syscalls/abi.h) and  
[the dispatcher](src/loader/syscalls/syscalls.cpp). The matching assembly stubs live in  
[src/macho-runtime/syscalls/](src/macho-runtime/syscalls/).

For a loader error, start with [Mach-O parsing](src/loader/macho/macho.cpp),  
[dylib lookup](src/loader/macho/loader.cpp) or [symbol binding](src/loader/macho/binding.cpp).  
[Machine::run](src/loader/core/machine.cpp) shows how the pieces fit together. See the  
[loader design notes](LOADER-DESIGN.md) for the execution loop and CPU backends.

## License

Copyright (C) 2026 Thomas Pöchtrager

- macho-run is under the GNU General Public License, version 2 or later ([COPYING](COPYING)).  
  The `macho-run` executable links Unicorn (GPLv2) or loads it at run time.
- The runtime in [src/macho-runtime/](src/macho-runtime/), which programs link, is under the  
  MIT license ([LICENSE](src/macho-runtime/LICENSE)).  
  It includes musl's math library (MIT, `src/macho-runtime/libc/libm/COPYRIGHT-musl`), the TRE regular  
  expression library of Ville Laurikari as changed by musl (2-clause BSD license in the files of  
  `src/macho-runtime/libc/regex/musl/`, `src/macho-runtime/libc/regex/COPYRIGHT-musl`), the Berkeley DB of  
  FreeBSD (3-clause BSD license in the files of `src/macho-runtime/libc/db/`), files of  
  FreeBSD and NetBSD (public domain and BSD licenses in the files of `src/macho-runtime/libc/bsd/`, see its  
  [README.md](src/macho-runtime/libc/bsd/README.md)), the DES  
  `crypt` of FreeBSD (3-clause BSD license in `src/macho-runtime/libc/crypto/crypt-des.c`), `daemon` and `getsubopt`  
  of FreeBSD (3-clause BSD license in `libc/process/daemon.c` and `libc/stdlib/getsubopt.c`), `readpassphrase` of OpenBSD  
  (ISC license in `libc/io/readpassphrase.c`), `glob` and `fts` of FreeBSD  
  (3-clause BSD license in `src/macho-runtime/libc/file/glob.c` and `fts.c`) and  
  swift-corelibs-libdispatch (Apache License 2.0 with the Runtime Library Exception,  
  [src/macho-runtime/dispatch/libdispatch/LICENSE](src/macho-runtime/dispatch/libdispatch/LICENSE)).
- The locale data in `libc/locale/locale-data.h` come from the locale sources of FreeBSD (BSD license) and from  
  CLDR (Unicode License V3); the file has both notices.
- The mapping tables of `iconv` in `libc/locale/iconv-tables.h` come from the mapping files of FreeBSD (BSD  
  licenses, Unicode License V3), from mapping files of Unicode (Unicode License V3), from musl (MIT) and  
  from the WHATWG Encoding Standard (BSD 3-Clause License); the file has the notices.  
- The class tables of the Asian code sets in `libc/locale/cjk-data.h` come from the `mklocale` sources of FreeBSD 10.4  
  (BSD licenses) and, for `SJIS`, from Unicode data (Unicode License V3); the file has the notices.
- CoreFoundation is built from swift-corelibs-foundation, Copyright Apple Inc. and the Swift project  
  authors, under the Apache License 2.0 with the Runtime Library Exception  
  ([LICENSE-swift-corelibs-foundation](src/macho-runtime/corefoundation/LICENSE-swift-corelibs-foundation)).  
  The prototypes in `corefoundation/icu-stubs.c` come from the headers of swift-foundation-icu  
  ([LICENSE-swift-foundation-icu](src/macho-runtime/corefoundation/LICENSE-swift-foundation-icu)).

I designed macho-run and reviewed the results. Most of the code was written by AI models  
(Claude, Codex).
