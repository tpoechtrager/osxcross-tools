# Libraries

- [Precompiled header](#precompiled-header)
- [Variables of the crypto library](#variables-of-the-crypto-library)
- [Keys in memory](#keys-in-memory)
- [Variables of the formats library](#variables-of-the-formats-library)

The sources are built into static libraries, one for each module:

| Library | Directories | Depends on |
|---|---|---|
| `libosxcross-tools-formats.a` | `formats/` (with the objects of `liblzma`, `libdeflate` and `libbz2` if they are built) | `crypto`, `base` |
| `libosxcross-tools-codesign.a` | `codesign/` | `crypto`, `base` |
| `libosxcross-tools-crypto.a` | `crypto/` | `base` |
| `libosxcross-tools-base.a` | `base/` (`plist/`, `util/`, `platform/`, `http/`, `json/`, `xml/`, `macho/`, `hmap/`, `udif/`) | |

`sources.mk` lists the sources (`MODULE_SRCS_<module>`) and chooses the platform.

Every tool builds the libraries itself, with its own compiler and flags: a tool Makefile includes
`library.mk`, sets `COMMON_MODULES` (default: `base`; the modules they depend on are added) and
`COMMON_LIB_CXXFLAGS` (optimization, debug, sanitizer and coverage flags), and links `$(COMMON_LIBS)`
(in the order of the dependencies) after its own objects and before the other libraries.  
`$(COMMON_LIB_LIBS)` holds the system libraries that the modules need:

```make
COMMON_MODULES = formats
COMMON_LIB_CXXFLAGS = $(CXXFLAGS)
include $(COMMON)/library.mk
program: $(OBJS) $(COMMON_LIBS)
	$(CXX) -o $@ $(OBJS) $(COMMON_LIBS) $(COMMON_LIB_LIBS) $(PLATFORM_LIBS)
```

`library.mk` runs `library-build.mk` for each library.  
It builds into
`common/obj/<target of CXX>/<key>/`, where the key is a checksum of the compiler and its version, the
flags, the platform and the source list.  
Builds with the same compiler and flags (the tools, and `make` in the root) share the
objects; the tests, the fuzz targets, coverage builds and other compilers each get a directory.  
The
library is rebuilt from the `.d` files of its objects; a tool links again when the library file changed.  
`make -C common clean` removes all of them; `COMMON_LIB_OBJ=<dir>` puts them elsewhere.  
The archiver
is the `ar` that matches the compiler (`x86_64-w64-mingw32-ar` for `x86_64-w64-mingw32-g++`, the
`llvm-ar` of a Clang), unless `AR` is set.  
The root `Makefile` builds the libraries once before it starts
the tools, so that `make -j` does not compile them several times.

Two builds that run at the same time, such as `make` in two tools, wait for each other at a library
(`lock.sh`).

The first `make` tests `openssl` and the libraries of the system at the same time (`probe-start.mk`),
also with `-j1`.  
Each test keeps its result for the next run.

A tool that needs a new general function adds it here, so that the tools keep one copy.

## Precompiled header

`make` compiles the libraries and the tools with a precompiled header of standard headers
(`pch/standard.h`).  
`PCH=0` turns it off.  
The tests and the fuzz targets are always built without it,
so that a source with a missing `#include` does not compile there.

`pch/build-pch.sh` builds the header once for each compiler and set of flags, in
`common/obj/<target of CXX>/pch-<key>/`, then compiles, links and runs a small program with it (a program
for Windows is not run).  
If a step fails or the compiler prints a warning, the build goes on without the precompiled header.  
`make` prints the result when it has built the header; `log` in the directory has the
commands and the messages of the compiler.  
With ccache, or with relative include paths in `CXXFLAGS`, the precompiled header is not used.

It is built again, and then all sources that use it, when `pch/standard.h` or the date or size of a system
header in it changes.  
A library whose external libraries need other flags than `-I` is compiled without it.

## Variables of the crypto library

`crypto/crypto.mk` chooses the backends (see [codesign build options](../../codesign/docs/building.md#build-options)
for the effect):

| Variable | Meaning |
|---|---|
| `ENABLE_OPENSSL=auto\|1\|0` | Probe `openssl` 3.0 or later or `libressl` (default), require it without the probe, or disable it. The probe result is part of the key of the library. Windows builds use `0`. |
| `OPENSSL_CFLAGS=<flags>`, `OPENSSL_LIBS=<flags>` | Override the flags from `pkg-config libcrypto` or the fallback `-lcrypto`. |
| `BUILTIN=0` | Omit the builtin backend (its SHA code stays). |
| `CRYPTO=openssl\|builtin` | The default backend. Selecting a backend that was not compiled in is an error. |

`xc-project-build` uses only the built-in MD5 implementation. It defaults to `ENABLE_OPENSSL=0` and accepts `CRYPTO=openssl` for builds shared with the other tools.  
If both backends are compiled in, the environment variable `OSXCROSS_TOOLS_CRYPTO=openssl|builtin`
selects one when a program runs.

## Keys in memory

Neither backend clears private keys or passwords from process memory.  
They may remain in core dumps or swap.  
The built-in backend does not protect against timing or cache side channels.

## Variables of the formats library

The make fragments in `formats/third_party/` choose, for each of `liblzma`, `libdeflate` and `libbz2`,
the library of the system or the pinned version (see its [README](../formats/third_party/README.md)).  
They are build variables of every tool that uses `formats`:

| Variable | Meaning |
|---|---|
| `LZFSE=0\|1` | `1` builds the support for LZFSE with the library of Apple (see [third_party/lzfse](../formats/third_party/lzfse/README.md)). Default `0`: LZFSE data is reported as not supported. `LZFSE_SOURCE=<file or dir>` and `SYSTEM_LZFSE=auto\|1\|0` work as for the other libraries. |
| `SYSTEM_LZMA=auto\|1\|0`, `SYSTEM_LIBDEFLATE=auto\|1\|0`, `SYSTEM_BZIP2=auto\|1\|0` | `auto` (default) uses the library of the system if a test program passes, else builds the pinned version. `1` uses the system library and stops if the test fails. `0` always builds the pinned version (use it for a release build; MinGW builds do it by default). |
| `SYSTEM_LZMA_CFLAGS`, `SYSTEM_LZMA_LIBS` (and `..._LIBDEFLATE_...`, `..._BZIP2_...`) | Flags for the system library (default: `pkg-config`, else `-llzma`, `-ldeflate`, `-lbz2`). |
| `XZ_SOURCE=<file or dir>`, `LIBDEFLATE_SOURCE=<file or dir>`, `BZIP2_SOURCE=<file or dir>` | The tarball or source tree of the pinned version, for an offline build. |
| `CC=<compiler>` | The C compiler for the pinned libraries (default: derived from `CXX`). |
| `HOST_CXX=<compiler>`, `OWN_SHASUM=1` | The compiler of the build machine for the checksum tool (default: `c++`), and use that tool even if the system has one (tests). |
