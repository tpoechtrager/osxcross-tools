# Building the libraries

- [How the build works](#how-the-build-works)
- [Precompiled header](#precompiled-header)
- [Variables of the crypto library](#variables-of-the-crypto-library)
- [Variables of the TLS library](#variables-of-the-tls-library)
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

**Answers of the system:** `make` in the root asks the compiler and `pkg-config` once.  
It hands the answers to the makes of the tools ([once.mk](../once.mk)), which also leave out the libraries that it has just built.  
A tool takes an answer only if it was found for the same compiler, flags and `PATH`. Nothing is kept for the next build.

**Checks of the system:** the first build checks OpenSSL  
and the compression libraries of the system, all at the same time.  
The results for the compression libraries are kept for the next build. OpenSSL and Mbed TLS are checked  
[in every build](#choice-of-openssl).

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
| `ENABLE_OPENSSL=auto` | Use OpenSSL 3.0 or later or LibreSSL 3.4.1 or later, if it passes a test. This is the default. |
| `ENABLE_OPENSSL=1` | Require OpenSSL or LibreSSL, and skip the test. |
| `ENABLE_OPENSSL=0` | Do not use OpenSSL. This is needed for Windows. |
| `OPENSSL_CFLAGS=<flags>`, `OPENSSL_LIBS=<flags>` | Use these flags instead of those from `pkg-config`. |
| `OPENSSL_PROBE_SECONDS=<num>` | Limit the time of the test. The default is 120 seconds. After that, OpenSSL is not used. |
| `BUILTIN=0` | Leave out the built-in implementation, except for its SHA code. |
| `CRYPTO=openssl` or `CRYPTO=builtin` | Select the default implementation. It must be part of the build. |

If a program contains both, `OSXCROSS_TOOLS_CRYPTO=openssl` or `OSXCROSS_TOOLS_CRYPTO=builtin` selects one when it runs.

`xc-project-build` only needs MD5, so its default is `ENABLE_OPENSSL=0`.

### Choice of OpenSSL

With `ENABLE_OPENSSL=auto`, a build never fails because of OpenSSL.  
If OpenSSL is missing, too old, damaged or built for another architecture, the built-in code is used.  
The line that starts with `crypto:` names the version or the reason.

- `crypto/openssl-probe.sh` compiles `openssl.cpp` with the command of the build, links a test program and runs it.  
  The library takes this object, so it is not compiled twice.
- Later builds keep the object. They link and run the test program again,  
  because a library can change or disappear while its headers stay.
- If linking a tool, a test or a fuzz target with OpenSSL fails, `link-again.sh` builds it once more without OpenSSL.  
  An error that has another cause appears again and stops the build.
- In a cross build, the test program cannot run. Use `ENABLE_OPENSSL=1` if you want OpenSSL there.

Only `openssl.cpp` is compiled with `OPENSSL_CFLAGS`.  
Tested versions: OpenSSL 3.0.0, 3.2.0, 3.5 and 4.1.1, LibreSSL 3.4.1, 3.8.4 and 4.4.0.

## Variables of the TLS library

A tool with the module `tls` can use `https`. TLS comes from the first of these libraries that works:

1. OpenSSL or LibreSSL
2. the installed Mbed TLS, 3.6 or any 4.x
3. Mbed TLS [4.1.2](../formats/third_party/mbedtls/README.md), which the build downloads and links statically

Without any of them, the build still succeeds. It says at its end that `https` does not work, and why.  
The line that starts with `tls:` names the library.  
After a failed download, builds do not try again for 15 minutes, except with `ENABLE_MBEDTLS=1`.

`ENABLE_OPENSSL`, `OPENSSL_CFLAGS`, `OPENSSL_LIBS` and `OPENSSL_PROBE_SECONDS` work as for the crypto library.  
`OPENSSL_LIBS` can leave out `libssl`: it is added next to `libcrypto`.

| Variable | Effect |
|---|---|
| `ENABLE_MBEDTLS=auto` | Use Mbed TLS if there is no OpenSSL that works. This is the default. |
| `ENABLE_MBEDTLS=1` | Require Mbed TLS, also in addition to OpenSSL. |
| `ENABLE_MBEDTLS=0` | Do not use Mbed TLS. |
| `SYSTEM_MBEDTLS=<mode>` | `auto`: use the installed Mbed TLS if it passes a test (default). `1`: use only this one. `0`: always build it from source, which is the default for Windows. |
| `SYSTEM_MBEDTLS_CFLAGS=<flags>`, `SYSTEM_MBEDTLS_LIBS=<flags>` | Flags for the installed Mbed TLS, instead of those from `pkg-config`. |
| `MBEDTLS_SOURCE=<path>` | Use this source archive or directory instead of a download. |
| `MBEDTLS_DOWNLOAD=<dir>` | Keep the downloaded archive here. |
| `MBEDTLS_CFLAGS=<flags>` | Compile Mbed TLS with these flags. The default is `-O2`. |
| `MBEDTLS_DOWNLOAD_SECONDS=<num>`, `MBEDTLS_BUILD_SECONDS=<num>` | Limit the time of the download, and of download and build together. |

The test of a library makes a TLS connection in memory, with a valid certificate and one for another host.  
In a cross build it is only compiled and linked. OpenSSL is not used there unless `ENABLE_OPENSSL=1` is set.

If a program contains both libraries, it uses OpenSSL.  
`OSXCROSS_TOOLS_TLS=openssl` or `OSXCROSS_TOOLS_TLS=mbedtls` selects one when it runs.

The root certificates come from the file in `SSL_CERT_FILE`, or from the usual places of the system.  
Windows checks the certificates itself. This was tested there with valid, expired and self-signed certificates  
and with a wrong host name.

Tested versions: OpenSSL 3.0.0, 3.2.0, 3.5 and 4.1.1, LibreSSL 3.4.1, 3.8.4 and 4.4.0, Mbed TLS 3.6.5, 3.6.8, 4.1.2 and 4.3.0.

## Variables of the formats library

For each compression library, the build uses the one of the system, or it downloads and builds a fixed version.  
The [README of third_party](../formats/third_party/README.md) lists the versions.

| Variable | Effect |
|---|---|
| `SYSTEM_LZMA=<mode>`, `SYSTEM_LIBDEFLATE=<mode>`, `SYSTEM_BZIP2=<mode>` | `auto`: use the system library if it passes a test (default). `1`: require it. `0`: always build the fixed version. |
| `SYSTEM_LZMA_CFLAGS=<flags>`, `SYSTEM_LZMA_LIBS=<flags>` | Flags for liblzma of the system, instead of those from `pkg-config`. The same exists for `LIBDEFLATE` and `BZIP2`. |
| `XZ_SOURCE=<path>`, `LIBDEFLATE_SOURCE=<path>`, `BZIP2_SOURCE=<path>` | Use this source archive or directory instead of a download. An archive must be that of the fixed version, a directory is used as it is. |
| `LZFSE=1` | Add support for LZFSE with [Apple's library](../formats/third_party/lzfse/README.md). `SYSTEM_LZFSE` and `LZFSE_SOURCE` work like the variables above. |
| `CC=<compiler>` | C compiler for these libraries. By default, it belongs to `CXX`. |
| `HOST_CXX=<compiler>` | Compiler for the checksum tool that runs during the build. The default is `c++`. |
| `OWN_SHASUM=1` | Use this checksum tool even if the system has one. This is for tests. |

Use `0` for `SYSTEM_...` in builds that you give to others. It is the default for Windows.

## Keys in memory

Both implementations leave private keys and passwords in memory, so they can appear in core dumps or swap.  
The built-in implementation does not protect against timing and cache attacks.
