# Xcode's clang and ld

macho-emu runs `clang` and `ld` from Xcode and the Command Line Tools. You can run them in two ways:

- **Native (Linux only):** The host CPU runs the program directly, without emulation. The binary  
  must contain a slice for the host's architecture:
  - An x86_64 PC runs the x86_64 slice.
  - An arm64 host, such as a board, a server or an Android phone with a Linux chroot, runs the  
    arm64 slice if its CPU has the [instructions that Apple uses](#which-slice-runs-where).
- **Unicorn:** Unicorn emulates the CPU. It runs any slice on Linux and macOS hosts, but is much  
  slower.

The Xcode and Command Line Tools license agreements govern where you may use the tools. Check the  
agreements before running the tools on other hardware.

## Which slice runs where

| Tools | Slices |
|---|---|
| Xcode 27.3 | arm64 |
| Command Line Tools 26.3 | x86_64 and arm64 |

Only the two versions in the table were tested. Xcode versions that still run on Intel Macs  
should have universal tools as well.

`emu-run-native` selects the slice that matches the host's architecture. With Unicorn, choose a  
slice with `--arch arm64` or `--arch x86_64`.

To run the arm64 slice natively, the CPU must support the instructions Apple uses, such as LSE  
atomics and RCpc loads. The Dimensity 9000 (Redmi K50 Pro) supports them. The RK3399 does not, so  
it can run the tools only under Unicorn.

## Setup

Follow the [README](README.md) to build the emulator. Include libc++ and zlib in the macOS runtime:

```sh
make loader helpers
make rt
TC=/path/to/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr
SDK=sdks/MacOSX27.3.sdk
```

For the Command Line Tools, set `TC` to `/path/to/CommandLineTools/usr` and link against the macOS  
26.5 SDK. The libtapi in the Command Line Tools cannot read the `.tbd` files in the 27.3 SDKs  
("unknown architecture arm64e.x1").

Keep the directory layout under `$TC` intact. `clang` needs `lib/clang/<version>`. `ld` loads  
`lib/libtapi.dylib`, `lib/libcodedirectory.dylib` and `lib/libLTO.dylib` relative to its own  
location.

Use `emu-run-native` to run the tools natively. `emu-run` uses Unicorn and stops the program after  
10 seconds. For real work, add `--timeout 0`.

## Compile and link

```sh
./emu-run-native "$TC/bin/clang" -target arm64-apple-macos14 -isysroot "$SDK" -c hello.c -o hello.o
./emu-run-native "$TC/bin/clang" -target arm64-apple-macos14 -isysroot "$SDK" hello.c -o hello
./emu-run-native "$TC/bin/clang++" -target arm64-apple-macos14 -isysroot "$SDK" -O2 hello.cpp -o hellopp
./emu-run-native "$TC/bin/ld" -arch arm64 -platform_version macos 14.0 27.3 \
  -syslibroot "$SDK" -lSystem hello.o -o hello
```

The two versions after `-platform_version` are the minimum version and the SDK version, in that  
order. If you omit `-c`, the driver calls `ld` for you. `-flto` and `-flto=thin` work.

`ld` signs arm64 macOS programs ad hoc, as it does on a Mac. For iOS and x86_64 macOS, `ld` signs  
programs only if you pass `-adhoc_codesign`. For an iOS device, sign the program with `codesign`  
afterwards.

For both arm64 and x86_64 targets, the object files and programs were byte-for-byte identical to  
those produced by the same tools on a Mac. Native mode and Unicorn also produced identical files.

## Other tools

The other command-line tools of the toolchains run in the same ways as `clang` and `ld`: `ar`,  
`ranlib`, `libtool -static`, `lipo`, `nm`, `otool` (`otool-classic` and `llvm-otool`, also `-tV`),  
`size`, `strings`, `strip`, `install_name_tool`, `codesign_allocate`, `vtool`, `segedit`, `nmedit`,  
`dyld_info`, `dsymutil`, `dwarfdump`, `llvm-nm`, `llvm-size`, `llvm-objdump`, `c++filt`,  
`clang-format` and `clangd`. Natively on an x86_64 host they run the x86_64 slices of the Command Line  
Tools 26.3. The arm64 slices of both toolchains run natively if the host CPU supports arm64, and with  
Unicorn on any host.

Of 1168 command lines, 1151 give the same output, exit status and output files with the x86_64 slices on  
the PC as on an Intel Mac, apart from times, user IDs and code signatures (`ar`, `ranlib`, `libtool`,  
`strip` and `nmedit` write them into their files, also on a Mac). The other 17 differ in these ways:

- `strip` on objects and archives starts `ld-classic`, which warns about the missing directory  
  `/System/Library/Frameworks/` (15 command lines).
- `lipo -create -fat64` leaves the reserved field of the fat headers uninitialized. It was 0 on the Mac  
  and 4 in macho-emu.
- `dsymutil -statistics` prints the tables of the two architectures from two threads, and they mix  
  differently from run to run, also on a Mac.

`bitcode_strip` does not work (the `ld` of Xcode 27.3 does not take the option that it passes), and  
`libtool -dynamic` is obsolete: use `clang -dynamiclib`. `ar`, `bitcode_strip` and `llvm-otool` start  
other programs with `fork`.

## Speed

Compile times of Xcode's `clang` in macho-emu, with a Linux `clang` for comparison (`-O2 -c`, target  
`arm64-apple-macos14`, same SDK).

On an x86_64 PC, also with [Darling](https://www.darlinghq.org/):

| Source | Xcode clang, native | Xcode clang, Darling | Xcode clang, Unicorn | Linux clang 23.1.6 |
|---|---:|---:|---:|---:|
| `hello.c` | 0.04 s | 0.16 s | 1.0 s | 0.02 s |
| `templates.cpp` (208 lines) | 1.03 s | 1.06 s | 68 s | 0.95 s |
| SQLite amalgamation (`sqlite3.c`) | 8.7 s | 9.7 s | 561 s | 8.8 s |

On an arm64 phone (Redmi K50 Pro, Dimensity 9000, fastest core):

| Source | Xcode clang, native | Xcode clang, Unicorn | Linux clang 23.1.7 |
|---|---:|---:|---:|
| `hello.c` | 0.27 s | 2.1 s | 0.07 s |
| `templates.cpp` (208 lines) | 3.4 s | 195 s | 4.2 s |
| SQLite amalgamation (`sqlite3.c`) | 24 s | too long | 29 s |

On the PC, native mode and Darling (master, a187a9940) ran the x86_64 slice of `clang` 17.0.0 from  
Xcode's Command Line Tools 26.3 and wrote identical object files. The time of `hello.c` with Darling  
includes entering its container; started inside the container, `clang` took 0.06 s. Unicorn and the phone ran  
the arm64 `clang` 21.0.0 from Xcode 27.3. "Too long" is a run that was stopped after 5 minutes.

Link times with `ld` from Xcode 27.3:

| Input | Native, Dimensity 9000 | Unicorn, x86_64 PC |
|---|---:|---:|
| Hello world | 0.3 s | 4 s |
| SQLite (1.4 MB of object files) | 0.3 s | 45 s |
| Dynamic library (320 object files) | 0.3 s | 16 s |

## Tested

On a Redmi K50 Pro (Dimensity 9000) running Arch Linux in a chroot on Android, Xcode 27.3's  
arm64 `clang` successfully built a native Linux toolchain using macho-emu's `--native` mode.  
The build used CMake and Ninja to compile LLVM 23.1.7, including Clang, LLD and clang-tools-extra.

Xcode's `clang` targeted Linux with `--target=aarch64-unknown-linux-gnu` and used the host's  
linker via `--ld-path=/usr/bin/ld`. The resulting Linux Clang runs without any issues.

This works because programs running under macho-emu have direct access to the host's file  
system and can launch native host programs. Xcode's `clang` can therefore use the host's  
headers and libraries, including glibc and libstdc++, and invoke the system linker just like  
a native Linux compiler.

The funny thing is: The Clang we built runs faster than the host’s own Clang.
