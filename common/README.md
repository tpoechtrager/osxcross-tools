# common

Code that the tools share:

| Path | Contents |
|---|---|
| `base/plist/` | Property lists: reading XML and binary, writing XML and binary; the OpenStep format (`openstep.*`). |
| `base/json/` | JSON reader and writer. |
| `base/xml/` | XML: a scanner (`scanner.h`: tokens, entities and character references), a tree reader (`element.h`: elements, attributes and text, with limits and a few rules set by `Settings`) and a writer (`writer.h`: the layout of libxml2's formatted output). The property list reader is built on the scanner. |
| `base/http/` | HTTP POST requests (time-stamp authorities). |
| `base/util/bytes.*` | Byte buffers, byte order, hexadecimal text. |
| `base/util/text.*` | Base64, UTF-8, and string primitives: prefix and suffix tests, trimming, ASCII lower case, escaping of control characters. |
| `base/util/output-file.*`, `signing-time.*` | `OutputFile`: a file that appears at its destination only when it is complete (temporary file, checked close, rename; the input is never the destination). `getSigningTime()`: SOURCE_DATE_EPOCH or now; an invalid SOURCE_DATE_EPOCH is an error. |
| `base/util/file.*` | Reading and writing files, paths, directory trees, links, modification times, modes. |
| `base/util/format.*` | Sizes, durations and plurals as short text for messages. |
| `base/util/glob.*` | Shell patterns for file names. |
| `base/util/regex.*` | Regular expressions of POSIX with the behavior of macOS. |
| `base/util/worker-pool.*`, `base/util/thread-budget.*` | `WorkerPool`: worker threads that run queued jobs with a bound on queued and running jobs, each job while it holds a slot of a `ThreadBudget`, which limits the busy threads of several pools (needs `THREAD_FLAGS` when linking). |
| `base/util/ordered-pool.*` | A thread pool with a bounded queue that returns the results in the order of the jobs (needs `THREAD_FLAGS` when linking). |
| `pch/` | The precompiled header of the build, see [below](#precompiled-header). |
| `tools/shasum.cpp` | `shasum [-a 1\|256\|384] <file>...`: prints digests like `sha256sum`. Built with `tools/shasum.mk` by `formats/third_party/fetch.sh` when the machine has no checksum tool. |
| `base/platform/` | The interface to the operating system (`platform.h`) and its implementations for POSIX systems (`posix/`) and Windows (`win32/`). `process.h` (running other programs, with the output captured or collected from several at once) has only a POSIX implementation. `tree.h` walks a directory tree with the owner ids, times and link targets (Windows: an error). `directory.h` has `Directory`, an open directory whose entries are created and opened by one name at a time without following links, for writing the tree of an untrusted archive (Windows: an error). |
| `crypto/` | Hashes, RSA, ECDSA, ciphers and key derivation behind one interface (`crypto.h`), with the backends OpenSSL (`openssl/`) and builtin (`builtin/`, which has `sha.*`: SHA-1, SHA-256 and SHA-384; SHA-1 and SHA-256 use the SHA extensions of x86 CPUs when there are any, and `OSXCROSS_TOOLS_SHA=generic` selects the C code). `md5.*` is MD5; `der/`, `x509/` (certificates, private keys, PEM, PKCS#12), `keychain/` (the files of keychains and the identities in them), `identity/` (finding the identity that a tool's `--sign` names in the keychains and completing its chain, also with the built-in Apple certificates), `cms/` (CMS signatures, time stamps) and `trust/` (certificate paths to fixed trust anchors for one purpose, at one time or with expired certificates allowed, without revocation) are built on the interface. |
| `codesign/` | Apple's code signature format: `blob/` (the indexed blob that signatures and requirement sets are, with its magic numbers, reader and writer), `signature/` (embedded and detached signatures, CodeDirectory, entitlements, launch constraints) and `requirements/` (compiling, decompiling and evaluating code requirements). It holds the format and its parsing only: which of several valid results codesign prefers, the option spellings and the signing flow are in the tool. |
| `formats/compress/` | Decoders and encoders: zlib, gzip (the decoder streams, with a window of 32 KiB), xz, ADC, LZBITMAP; the output interface `Sink`. |
| `formats/archive/` | The Apple root certificates built in from `third_party/apple-roots/` (`apple-roots.h`), the table of known Xcode archives without a signature, built in from `formats/known-archives/` (`known-archives.h`, looked up by size and hash) and the check of signed AEA headers and segments (`aea-signature.h`), Apple's RSA and CMS signatures of XAR archives (the chain at the time of the time-stamp, or with expired certificates when there is none) and of the archived member data against the table (`xar-signature.h`); readers of XAR, pbzx, AEA, Apple Archive, cpio (also inside a gzip stream) and the MacBinary header, and a tar writer; `decodeChunks()`, which decodes independent chunks (pbzx, AEA segments) on several threads and hands them on in order; `HashingSource`, a `Source` that hashes what is read; the input interface `Source` and `FileSource`, a `Source` on a file (or a part of it). |
| `formats/archive/` (packages) | `pkg.h` finds the `Payload` members of a component or product archive and reads their cpio archives (plain, gzip, xz, bzip2, pbzx); `xar-member.h` has the checks of the members against the table and the lookups of hard links; `xar-sign.h` signs a XAR archive as Apple's productsign does (`signXar()`); `xar-signature.h` can also inspect a signature in detail (`inspectXarSignature()`) and has the policies of the installer signers (`getInstallerTrust()`). |
| `formats/extract/` | `unpack::Extractor`, which writes the entries of an archive into a directory, one name at a time through `platform::Directory`, with the checks of names, existing entries, links and limits (`extractor.h`, `names.h`), which knows nothing of the formats; `TreeWriter` (`tree-writer.h`), with which it can create files and directories on several threads; and `CpioExtraction` (`cpio-extraction.h`), which writes a cpio archive with it in two passes, also below a directory such as the `Payload` of a package. |
| `formats/image/` | Disk images: UDIF (.dmg), partition tables, the interface of a volume, HFS compression (decmpfs types 3, 4 and 7 to 14), HFS+ and HFSX volumes, and `HfsDisk`, which opens the first HFS volume of a disk. `apfs/` reads APFS: `apfs/container.h` has the checkpoints and volumes, `apfs/file-system.h` the B-trees (also the hashed ones of sealed volumes) and the extents of files, `apfs/volume.h` the files and directories, whose data it checks on a sealed volume. |
| `base/hmap/` | Header maps (`.hmap`): writing and reading, as Clang reads them. |
| `base/udif/` | The 512-byte trailer of a UDIF disk image (.dmg): the magic and the fields (`trailer.h`). The readers of the images are in `formats/image/`. |
| `base/macho/` | Reading and editing Mach-O files (thin and universal): load commands, room for a code signature. |
| `formats/third_party/` | liblzma, libdeflate and libbz2: versions, make fragments, the test of a system library, `fetch.sh`; the manifests of the Apple root and intermediate certificates (`apple-roots/`) ([README](formats/third_party/README.md)). |
| `formats/known-archives/` | The manifest of known Xcode archives, the scripts that write it and the table for the build ([README](formats/known-archives/README.md)). |
| `fuzz/` | libFuzzer targets of the parsers: formats, the stream decoders, DER, certificates, PKCS#12, CMS, the crypto backends against each other, requirements, regular expressions, URLs, the formats of the signature, Mach-O files, installer packages, property lists and XML (`make -C fuzz`, needs Clang; see [fuzz/README.md](fuzz/README.md)). |

The base directories (`plist/`, `json/`, `xml/`, `http/`, `util/`, `platform/`, `hmap/`, `udif/` and
`macho/`) are in `base/`. The namespaces are `plist`, `xml`, `platform`, `util`, `compress`, `archive`, `image`, `crypto`, `macho`, `hmap`, `udif`, `keychain`, `identity`, `blob`, `signature`, `requirements` and others (see the headers). The tools include
the headers as `"common/base/plist/plist.h"` with the root of the repository in the include path.

The code is in layers, which `check_coding_style.sh` checks by the paths of the includes:
In `base/`, `plist/`, `util/`, `platform/`, `http/`, `json/` and `xml/` include only each other (`xml/` only `util/`), and `macho/`, `hmap/` and `udif/` include
only those and themselves. `codesign/` includes `crypto/` and the base; inside it `blob/` includes none of its
siblings, `requirements/` only `blob/`, and `signature/` both. In `formats/`, `compress/` includes only those, `archive/` may also include `compress/`,
`image/` all three, and `extract/` `compress/` and `archive/`. `formats/` knows nothing of the tools. Only `compress/xz.cpp` includes `lzma.h`, only `compress/gzip.cpp`, `gzip-reference.cpp` and `zlib.cpp`
include `libdeflate.h`, only `compress/bzip2.cpp` includes `bzlib.h`, and only `compress/lzfse.cpp` includes `lzfse.h`.

## Libraries

The sources are built into static libraries, one for each module:

| Library | Directories | Depends on |
|---|---|---|
| `libosxcross-tools-formats.a` | `formats/` (with the objects of liblzma, libdeflate and libbz2 if they are built) | `crypto`, `base` |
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

`library.mk` runs `library-build.mk` for each library. It builds into
`common/obj/<target of CXX>/<key>/`, where the key is a checksum of the compiler and its version, the
flags, the platform and the source list. Builds with the same compiler and flags (the tools, and `make` in the root) share the
objects; the tests, the fuzz targets, coverage builds and other compilers each get a directory. The
library is rebuilt from the `.d` files of its objects; a tool links again when the library file changed.
`make -C common clean` removes all of them; `COMMON_LIB_OBJ=<dir>` puts them elsewhere. The archiver
is the `ar` that matches the compiler (`x86_64-w64-mingw32-ar` for `x86_64-w64-mingw32-g++`, the
`llvm-ar` of a Clang), unless `AR` is set. The root `Makefile` builds the libraries once before it starts
the tools, so that `make -j` does not compile them several times.

Two builds that run at the same time, such as `make` in two tools, wait for each other at a library
(`lock.sh`).

The first `make` tests OpenSSL and the libraries of the system at the same time (`probe-start.mk`),
also with `-j1`. Each test keeps its result for the next run.

A tool that needs a new general function adds it here, so that the tools keep one copy.

### Precompiled header

`make` compiles the libraries and the tools with a precompiled header of standard headers
(`pch/standard.h`). `PCH=0` turns it off. The tests and the fuzz targets are always built without it,
so that a source with a missing `#include` does not compile there.

`pch/build-pch.sh` builds the header once for each compiler and set of flags, in
`common/obj/<target of CXX>/pch-<key>/`, then compiles, links and runs a small program with it (a program
for Windows is not run). If a step fails or the compiler prints a warning, the build goes on without the
precompiled header. `make` prints the result when it has built the header; `log` in the directory has the
commands and the messages of the compiler. With ccache, or with relative include paths in `CXXFLAGS`,
the precompiled header is not used.

It is built again, and then all sources that use it, when `pch/standard.h` or the date or size of a system
header in it changes. A library whose external libraries need other flags than `-I` is compiled without
it.

### Variables of the crypto library

`crypto/crypto.mk` chooses the backends (see [codesign/README.md](../codesign/README.md#build-options)
for the effect):

| Variable | Meaning |
|---|---|
| `ENABLE_OPENSSL=auto\|1\|0` | Probe OpenSSL 3.0 or later or LibreSSL (default), require it without the probe, or disable it. The probe result is part of the key of the library. Windows builds use `0`. |
| `OPENSSL_CFLAGS=<flags>`, `OPENSSL_LIBS=<flags>` | Override the flags from `pkg-config libcrypto` or the fallback `-lcrypto`. |
| `BUILTIN=0` | Omit the builtin backend (its SHA code stays). |
| `CRYPTO=openssl\|builtin` | The default backend. A backend that is not compiled in is an error. |

xcodebuild uses only the builtin MD5 and sets `ENABLE_OPENSSL=0` unless you set it; it accepts
`CRYPTO=openssl`, which is meant for the other tools. If both backends are
compiled in, the environment variable `OSXCROSS_TOOLS_CRYPTO=openssl|builtin`
selects one when a program runs.

### Variables of the formats library

The make fragments in `formats/third_party/` choose, for each of liblzma, libdeflate and libbz2,
the library of the system or the pinned version (see its [README](formats/third_party/README.md)).
They are build variables of every tool that uses `formats`:

| Variable | Meaning |
|---|---|
| `LZFSE=0\|1` | `1` builds the support for LZFSE with the library of Apple (see [third_party/lzfse](formats/third_party/lzfse/README.md)). Default `0`: LZFSE data is reported as not supported. `LZFSE_SOURCE=<file or dir>` and `SYSTEM_LZFSE=auto\|1\|0` work as for the other libraries. |
| `SYSTEM_LZMA=auto\|1\|0`, `SYSTEM_LIBDEFLATE=auto\|1\|0`, `SYSTEM_BZIP2=auto\|1\|0` | `auto` (default) uses the library of the system if a test program passes, else builds the pinned version. `1` uses the system library and stops if the test fails. `0` always builds the pinned version (use it for a release build; MinGW builds do it by default). |
| `SYSTEM_LZMA_CFLAGS`, `SYSTEM_LZMA_LIBS` (and `..._LIBDEFLATE_...`, `..._BZIP2_...`) | Flags for the system library (default: `pkg-config`, else `-llzma`, `-ldeflate`, `-lbz2`). |
| `XZ_SOURCE=<file or dir>`, `LIBDEFLATE_SOURCE=<file or dir>`, `BZIP2_SOURCE=<file or dir>` | The tarball or source tree of the pinned version, for an offline build. |
| `CC=<compiler>` | The C compiler for the pinned libraries (default: derived from `CXX`). |
| `HOST_CXX=<compiler>`, `OWN_SHASUM=1` | The compiler of the build machine for the checksum tool (default: `c++`), and use that tool even if the system has one (tests). |

### Keys in memory

The crypto library does not clear private keys or passwords from memory, with either backend.  
Copies of them stay in the memory of a process until it exits, so they can end up in a core dump or  
in swap. The builtin backend also has no protection against timing or cache side channels.

## Platform

Code in the tools does not call POSIX or Windows functions for files, the environment, the
terminal or network connections. It calls `base/platform/platform.h`, which has one implementation for
each system. `sources.mk` chooses it with `PLATFORM=posix|win32`; the default is `win32` if
`$(CXX) -dumpmachine` names MinGW, else `posix`. Paths inside the tools use `/` on every system;
`platform::normalizePath()` converts a path from the command line or the environment.

`FileReader` reads a file at an offset (`pread()`, or `ReadFile()` with an offset on Windows) and may be
used by several threads at once; it works for files above 4 GiB. `FileWriter` writes a file from start
to end and reports errors that only show when the file is closed.

`Directory` (`base/platform/directory.h`) is for writing the files of an archive that cannot be trusted. It
opens the target directory once (a symbolic link as the last component is refused) and then creates, opens and
changes entries by one name at a time with `openat()` and its relatives, without following a link and without
a path that could lead out of the directory. Files are created exclusively and their mode and time are set
through the open descriptor. To replace an entry, `makeTempFile()` and `makeTempSymlink()` create one under a
random name in the same directory and `renameEntry()` renames it over the old one. `listNames()` gives the
sorted names of the directory within a byte budget, and `getIdentity()` its device and inode (`FileReader` has
one as well, for the file that is open). The functions assume that no other process changes the tree
meanwhile. Windows builds it and every call fails.

`Thread`, `Mutex`, `MutexLock`, `Condition`, `getCpuCount()` and `sleepMilliseconds()` use pthreads or the Win32
API (`CreateThread`, `SRWLOCK`, `CONDITION_VARIABLE`), not `std::thread`, which older MinGW versions lack with the
`win32` thread model. They are in the library, which is compiled with `THREAD_FLAGS`; a tool that uses them adds
`THREAD_FLAGS` (`-pthread` on POSIX systems) to its linker flags.

## Ordered pool

`util::OrderedPool` runs jobs on worker threads and hands them back in the order of submission. A
producer thread calls `submit()` with an `OrderedJob`, a consumer thread calls `take()`. The pool holds at
most `capacity` jobs, counted from `submit()` to `take()`, so `submit()` blocks when the consumer is slow
and the memory of the results stays bounded. `close()` ends the input; `take()` returns the jobs that are
left and then a null pointer. `abort()` wakes both sides after an error. The producer and the consumer
must be different threads.

## Tests

```sh
make -C common check
```

builds the tests in `common/obj/` and runs them (the tests of `base/`, `crypto/`, `codesign/` and `formats/` are in the directory of the same name under `tests/`; they
use the helpers in `tests/harness/` and the fixtures of `tests/scripts/fixtures/`, which the tests of
xc-sdk-gen use as well). `V=1` prints the whole compiler commands, and  
`CXX`, `SANITIZE`, `OPTIMIZE` and `COVERAGE=1` work as in `codesign/tests/Makefile`.  
`./check_coding_style.sh` checks the sources, the tests and the fuzz targets against the  
[coding style of the tools](../CODING_STYLE.md). It finds the files itself and fails for a  
file that none of its directory rules covers (and for a rule whose directory does not exist), so a  
new directory needs a rule there.

```sh
make check-incremental              # at the root
```

checks that `make` builds again what a change needs, and nothing when nothing changed. It copies  
the sources to a temporary directory and counts what each build compiles and links, for changed  
sources, our headers, system headers, `CXXFLAGS`, `LDFLAGS`, `PCH`, a compiler that was replaced  
under the same path and builds for two targets in one tree. It runs  
`common/tests/scripts/check-incremental.sh`, which also takes a compiler as argument. Run it  
after a change to a Makefile; `make check` does not.

```sh
common/tests/scripts/coverage.sh    # lines and branches per file (Clang, llvm-cov), in common/obj-coverage/
```

The tests use the [test framework](../test-framework/). The plist tests use Python 3 for the  
test data and as a reference (`plistlib`); `make` fails without it (`PYTHON=<path>`).

The tests of the tools and of `common/` use the `openssl` tool as a reference. They take one of  
OpenSSL 3 before another; with LibreSSL only, such as the `openssl` of macOS, the tests that need  
OpenSSL 3 are skipped.

## License

GPL-2.0-only, with an exception that allows linking with OpenSSL and LibreSSL; see  
[COPYING](COPYING).
