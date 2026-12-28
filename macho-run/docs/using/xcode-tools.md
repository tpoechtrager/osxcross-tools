# Xcode's clang and ld

- [Which slice runs where](#which-slice-runs-where)
- [Setup](#setup)
- [Compile and link](#compile-and-link)
- [Link-time optimization with another Clang](#link-time-optimization-with-another-clang)
- [Other tools](#other-tools)
- [Speed](#speed)
- [Tested](#tested)

macho-run runs `clang` and `ld` from Xcode and the Command Line Tools.  
You can run them in two ways:

- **Native (Linux only):** The host CPU runs the slice for its architecture.
  On `arm64`, `macho-run` emulates [supported instructions the CPU lacks](native-mode.md#missing-arm64-instructions) at a performance cost.
- **Unicorn:** Unicorn emulates the CPU.  
  It runs any slice on Linux and macOS hosts, but is much
  slower.

The Xcode and Command Line Tools license agreements govern where you may use the tools.  
Check the agreements before running the tools on other hardware.

## Which slice runs where

| Tools | Slices |
|---|---|
| Xcode 27.3 | `arm64` |
| Command Line Tools 26.3 | `x86_64` and `arm64` |

Only the two versions in the table were tested.  
Xcode versions that still run on Intel Macs should have universal tools as well.

`macho-run` selects the slice that matches the host's architecture.  
With Unicorn, choose a slice with `--arch arm64` or `--arch x86_64`.

The `arm64` slice uses instructions such as LSE atomics and RCpc loads.  
On an RK3399, [native instruction emulation](native-mode.md#missing-arm64-instructions) handles instructions the CPU lacks.  
In testing, Clang from Xcode 27.3 ran natively on the RK3399 and produced the same object files as on a Dimensity 9000.

## Setup

[Build](../../README.md#building) `macho-run` with a MacOSX SDK, then set the paths used below:

```sh
TC=/path/to/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr
SDK=sdks/MacOSX27.3.sdk
```

Some older versions of Xcode do not work with a `CORE=1` build.  
The `clang` of Xcode 12.2, for example, needs `libncurses`.

Keep the directory layout under `$TC` intact.  
`clang` needs `lib/clang/<version>`.  
`ld` loads
`lib/libtapi.dylib`, `lib/libcodedirectory.dylib` and `lib/libLTO.dylib` relative to its own
location.

On Linux, `macho-run` runs the tools natively when a host-compatible slice is available.  
Use `--native` to require native execution or `--unicorn` to force emulation.

## Compile and link

```sh
./macho-run "$TC/bin/clang" -target arm64-apple-macos14 -isysroot "$SDK" -c hello.c -o hello.o
./macho-run "$TC/bin/clang" -target arm64-apple-macos14 -isysroot "$SDK" hello.c -o hello
./macho-run "$TC/bin/clang++" -target arm64-apple-macos14 -isysroot "$SDK" -O2 hello.cpp -o hellopp
./macho-run "$TC/bin/ld" -arch arm64 -platform_version macos 14.0 27.3 \
  -syslibroot "$SDK" -lSystem hello.o -o hello
```

The two versions after `-platform_version` are the minimum version and the SDK version, in that
order.  
If you omit `-c`, the driver calls `ld` for you.  
`-flto` and `-flto=thin` work.

`ld` signs `arm64` macOS programs ad hoc, as it does on a Mac.  
For iOS and `x86_64` macOS, `ld` signs programs only if you pass `-adhoc_codesign`.  
For an iOS device, sign the program with `codesign` afterwards.

For both `arm64` and `x86_64` targets, the object files and programs were byte-for-byte identical to
those produced by the same tools on a Mac.  
Native mode and Unicorn also produced identical files.

## Link-time optimization with another Clang

`ld` reads bitcode with the `libLTO.dylib` of Xcode. Its LLVM can be older than the Clang of your system, and then  
the link of files that this Clang compiled with `-flto` fails, for example with "Broken module found".  
The bridge lets `ld` use the `libLTO.so` of that Clang instead (Linux only):

```sh
make lto-bridge
export MACHO_RUN_LIBLTO=/usr/lib/llvm-23/lib/libLTO.so
clang -target arm64-apple-macos14 -isysroot "$SDK" -O2 -flto=thin -c hello.c -o hello.o
DYLD_LIBRARY_PATH=$PWD/build/lto-bridge ./macho-run "$TC/bin/ld" -arch arm64 \
  -platform_version macos 14.0 27.3 -syslibroot "$SDK" -lSystem hello.o -o hello
```

- `MACHO_RUN_LIBLTO` names the library. It needs LLVM 5 or later, and its LLVM must not be older than the Clang that  
  wrote the bitcode. Before LLVM 21, `ld` is not told which symbols module-level inline assembly refers to, and before  
  LLVM 10 not which functions of the C library LLVM itself can call.
- The [release packages](../building/releases.md) already contain the bridge, in `/opt/macho-run/build/lto-bridge/`.
- `build/lto-bridge/` contains `libLTO.dylib` and `lto-helper`, which have to stay in one directory.  
  Instead of setting `DYLD_LIBRARY_PATH`, you can replace `lib/libLTO.dylib` in a copy of the toolchain by a symlink to  
  the bridge.
- `ld -v` prints the version of the LLVM in use.
- Bitcode of Apple's `clang` for `arm64` needs Apple's libLTO: LLVM 23 does not know its method of stack probing and  
  ends with "Unsupported stack probing method".
- The bridge has the functions that `ld`, `ld-classic`, `libtool` and the tools of cctools in Xcode 26.6 use for  
  bitcode. It has no disassembler: use Apple's libLTO for `otool-classic -tV`.

[The libLTO bridge](../development/lto-bridge.md) describes how it works.

## Other tools

The other command-line tools of the toolchains run in the same ways as `clang` and `ld`:

- **Archives and universal binaries:** `ar`, `ranlib`, `libtool -static`, `lipo`
- **Inspection:** `nm`, `llvm-nm`, `otool` (`otool-classic` and `llvm-otool`, also `-tV`), `llvm-objdump`,
  `size`, `llvm-size`, `strings`, `dyld_info`, `c++filt`
- **Editing Mach-O files:** `strip`, `nmedit`, `install_name_tool`, `vtool`, `segedit`, `codesign_allocate`
- **Debug information:** `dsymutil`, `dwarfdump`
- **Source code:** `clang-format`, `clangd`

Natively on an `x86_64` host they run the `x86_64` slices of the Command Line Tools 26.3.  
The `arm64` slices of
both toolchains run natively if the host CPU supports `arm64`, and with Unicorn on any host.

**Matching command output:** Of 1168 command lines, 1151 give the same result on the PC as on an Intel Mac.  
The differences in the other 17 can all be explained.

## Speed

Compile times of Xcode's `clang` in macho-run, with [Darling](https://www.darlinghq.org/) and a Linux
`clang` for comparison (`-O2 -c`, target `arm64-apple-macos14`, same SDK).

On an `x86_64` PC:

| Source | Xcode clang, macho-run native | Xcode clang, macho-run Unicorn | Xcode clang, Darling | Linux clang 23.1.6 |
|---|---:|---:|---:|---:|
| `hello.c` | 0.04 s | 1.1 s | 0.06 s | 0.02 s |
| `templates.cpp` (208 lines) | 1.01 s | 70 s | 1.06 s | 1.01 s |
| SQLite amalgamation (`sqlite3.c`) | 8.3 s | 514 s | 9.7 s | 9.2 s |

On an `arm64` phone (Redmi K50 Pro, Dimensity 9000, fastest core):

| Source | Xcode clang, macho-run native | Xcode clang, macho-run Unicorn | Xcode clang, Darling | Linux clang 23.1.7 |
|---|---:|---:|---:|---:|
| `hello.c` | 0.29 s | 2.1 s | 0.23 s | 0.09 s |
| `templates.cpp` (208 lines) | 3.4 s | 189 s | 3.4 s | 3.9 s |
| SQLite amalgamation (`sqlite3.c`) | 23.3 s | too long | 27.9 s | 28.1 s |

## Tested

On a Redmi K50 Pro (Dimensity 9000) running Arch Linux in a chroot on Android, Xcode 27.3's
`arm64` `clang` successfully built a native Linux toolchain using macho-run's `--native` mode.  
The build used CMake and Ninja to compile LLVM 23.1.7, including Clang, LLD and clang-tools-extra.

Xcode's `clang` targeted Linux with `--target=aarch64-unknown-linux-gnu` and used the host's
linker via `--ld-path=/usr/bin/ld`.  
The resulting Linux Clang runs without any issues.

This works because programs running under macho-run have direct access to the host's file
system and can launch native host programs.  
Xcode's `clang` can therefore use the host's
headers and libraries, including glibc and libstdc++, and invoke the system linker just like
a native Linux compiler.

The funny thing is: The Clang we built runs faster than the host’s own Clang.
