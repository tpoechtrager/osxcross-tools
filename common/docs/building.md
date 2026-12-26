# Building the libraries

- [How the build works](#how-the-build-works)
- [Precompiled header](#precompiled-header)
- [Variables of the crypto library](#variables-of-the-crypto-library)
- [Variables of the formats library](#variables-of-the-formats-library)
- [Keys in memory](#keys-in-memory)

The [README](../README.md#using-the-libraries) shows how a tool uses the libraries.

## How the build works

`sources.mk` lists the sources of each module and selects the platform.

Every tool builds the libraries itself, with its own compiler and flags.  
`library.mk` runs `library-build.mk` for each library.  
The files go into `common/obj/<target>/<key>/`. The key is a checksum of the compiler, flags, platform and source list.

- Tools with the same compiler and flags share the files.  
  Tests, fuzz targets and other compilers get their own directories.
- `COMMON_LIB_OBJ=<dir>` selects another directory.
- `make -C common clean` deletes the files of all builds.
- `AR=<path>` selects the archiver. By default, it is the one that belongs to the compiler,  
  such as `llvm-ar` for Clang and `x86_64-w64-mingw32-ar` for `x86_64-w64-mingw32-g++`.

**Parallel builds:** `make` in the root builds the libraries once before the tools.  
If two builds need the same library at the same time, one waits for the other (`lock.sh`).

**Checks of the system:** the first build checks `openssl`  
and the compression libraries of the system, all at the same time.  
The results are kept for the next build.

## Precompiled header

The libraries and tools use a precompiled header with standard headers (`pch/standard.h`). `PCH=0` turns it off.  
Tests and fuzz targets do not use it, so a missing `#include` is an error there.

`pch/build-pch.sh` builds the header in `common/obj/<target>/pch-<key>/` and tests it with a small program.  
If a step fails or the compiler prints a warning, the build continues without the header.  
The file `log` in this directory contains the commands and messages.

The header is not used in these cases:

- with ccache
- with relative include paths in `CXXFLAGS`
- for a library whose external libraries need other flags than `-I`

If `pch/standard.h` or a system header in it changes, the header and all sources that use it are built again.

## Variables of the crypto library

Set these variables when you build a tool. [Building codesign](../../codesign/docs/building.md#openssl) has examples.

| Variable | Effect |
|---|---|
| `ENABLE_OPENSSL=auto` | Use OpenSSL 3.0 or later or LibreSSL, if it passes a test. This is the default. |
| `ENABLE_OPENSSL=1` | Require OpenSSL or LibreSSL, and skip the test. |
| `ENABLE_OPENSSL=0` | Do not use OpenSSL. This is needed for Windows. |
| `OPENSSL_CFLAGS=<flags>`, `OPENSSL_LIBS=<flags>` | Use these flags instead of those from `pkg-config`. |
| `BUILTIN=0` | Leave out the built-in implementation, except for its SHA code. |
| `CRYPTO=openssl` or `CRYPTO=builtin` | Select the default implementation. It must be part of the build. |

If a program contains both, `OSXCROSS_TOOLS_CRYPTO=openssl` or `OSXCROSS_TOOLS_CRYPTO=builtin` selects one when it runs.

`xc-project-build` only needs MD5, so its default is `ENABLE_OPENSSL=0`.

## Variables of the formats library

For each compression library, the build uses the one of the system, or it downloads and builds a fixed version.  
The [README of third_party](../formats/third_party/README.md) lists the versions.

| Variable | Effect |
|---|---|
| `SYSTEM_LZMA=<mode>`, `SYSTEM_LIBDEFLATE=<mode>`, `SYSTEM_BZIP2=<mode>` | `auto`: use the system library if it passes a test (default). `1`: require it. `0`: always build the fixed version. |
| `SYSTEM_LZMA_CFLAGS=<flags>`, `SYSTEM_LZMA_LIBS=<flags>` | Flags for liblzma of the system, instead of those from `pkg-config`. The same exists for `LIBDEFLATE` and `BZIP2`. |
| `XZ_SOURCE=<path>`, `LIBDEFLATE_SOURCE=<path>`, `BZIP2_SOURCE=<path>` | Use this source archive or directory instead of a download. |
| `LZFSE=1` | Add support for LZFSE with [Apple's library](../formats/third_party/lzfse/README.md). `SYSTEM_LZFSE` and `LZFSE_SOURCE` work like the variables above. |
| `CC=<compiler>` | C compiler for these libraries. By default, it belongs to `CXX`. |
| `HOST_CXX=<compiler>` | Compiler for the checksum tool that runs during the build. The default is `c++`. |
| `OWN_SHASUM=1` | Use this checksum tool even if the system has one. This is for tests. |

Use `0` for `SYSTEM_...` in builds that you give to others. It is the default for Windows.

## Keys in memory

Both implementations leave private keys and passwords in memory, so they can appear in core dumps or swap.  
The built-in implementation does not protect against timing and cache attacks.
