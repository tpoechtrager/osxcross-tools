# Third-party libraries

The tools use three libraries (through `common/formats/`), and a fourth with `LZFSE=1`. The module `tls` uses a fifth. Each has a
directory with its version, a make fragment and a probe program, and a README with the details:

| Library | Used for | Directory |
|---|---|---|
| liblzma (xz-utils) | xz output, xz payloads (pbzx), xz XAR members and files, ULMO blocks, AEA segments | [xz/](xz/README.md) |
| libdeflate | gzip output, zlib data (XAR, UDIF, HFS+) | [libdeflate/](libdeflate/README.md) |
| libbz2 (bzip2) | bzip2 blocks of disk images, bzip2 XAR members and files | [bzip2/](bzip2/README.md) |
| LZFSE (Apple) | LZFSE data of Apple Archive streams, AEA files, ULFO images and HFS+ and APFS files, only with `LZFSE=1` (default `0`) | [lzfse/](lzfse/README.md) |
| Mbed TLS | `https`, in tools with the module `tls` if there is no OpenSSL | [mbedtls/](mbedtls/README.md) |
| Apple root and intermediate certificates | Trust anchors for AEA, XIP and package signatures, plus issuers for signing identities | [apple-roots/](apple-roots/README.md) |

`compress/lzbitmap.cpp` is our own decoder of LZBITMAP. The format was learned from  
[libzbitmap](https://github.com/eafer/libzbitmap), Copyright (c) 2022 Corellium LLC, under the MIT license.  
The license text is in [lzbitmap.h](../compress/lzbitmap.h).

## System library or pinned version

`SYSTEM_LZMA`, `SYSTEM_LIBDEFLATE`, `SYSTEM_BZIP2` and `SYSTEM_LZFSE` choose for each library (the
last one only matters with `LZFSE=1`):

- `auto` (default): use the library of the system if `system-probe.sh` passes, else download and
  build the pinned version.
- `1`: use the system library. The build stops with the reason if the test fails.
- `0`: always build the pinned version. Release builds use this (and a MinGW build does it
  without being asked: the default there is `0`).

Mbed TLS has other rules, because a build must succeed without it. They are in  
[Building the libraries](../../docs/building.md#variables-of-the-tls-library).

The flags for a system library come from `pkg-config` (`SYSTEM_<NAME>_CFLAGS` and
`SYSTEM_<NAME>_LIBS` replace them; without `pkg-config`: `-llzma`, `-ldeflate`, `-lbz2`). The build
prints which library it uses and why, for example
`xz: using the system library, liblzma 5.8.5 (SYSTEM_LZMA=auto)` or
`libdeflate: building 1.27 from source, the system library cannot be used: <reason>`.

The test (`system-probe.sh`) uses the compiler and the flags of the build. It compiles the sources of
the tool that call the library (`common/formats/compress/xz.cpp`, `gzip.cpp`, `zlib.cpp`) together with the
`probe.cpp` of the library, links them and runs the program. It fails if

- the header is missing, or the library does not link or run (a library for another target, for
  example);
- the header and the library report different versions (liblzma: `LZMA_VERSION` and
  `lzma_version_number()`; libbz2 and libdeflate have no such pair, see the READMEs);
- a fixed xz, zlib or bzip2 stream written by Python does not decode to the known text;
- a fixed buffer (224 KiB of text, random bytes, repeats and zeros, made by `probe-data.h`)
  compresses to other bytes than the pinned version gives: liblzma at levels 0 to 9, libdeflate at
  levels 1 to 12. The SHA-256 of each result is in the probe. The tarballs of the tools must be the
  same on every machine, and a library of another version may encode differently.

The result is kept in `common/obj/<target>/system-probe/<library>/` and used again until the compiler, its
flags, the library flags, the header of the library or the sources of the probe change. The log of
the last run is in the same directory.

## Download and checksum

`fetch.sh <library> <download dir> <destination dir>` reads `<library>/<library>.version`
(`XZ_VERSION`, `XZ_SHA256`, `XZ_URL` and the same for the others), downloads the release tarball
(`<LIBRARY>_SUFFIX` names its type, default `tar.gz`) with the first of `curl`, `wget`, `fetch` (FreeBSD) and `ftp` (OpenBSD) that exists, checks its
SHA-256 and unpacks it. It stops with a message if no download tool exists (the message says how to
pass the file instead), or if the checksum differs.

If the download fails and `<LIBRARY>_URL2` is set, the script tries that URL once. LZFSE 1.0  
comes from Debian with Debian Snapshot as the fallback. Both copies must match the pinned  
SHA-256. A checksum mismatch stops the build before extraction without trying another URL.

The checksum comes from `sha256sum`, `shasum -a 256` or `sha256`, whichever exists first. If none
exists, `fetch.sh` builds [`../../tools/shasum.cpp`](../../tools/shasum.cpp)
([`build-shasum.sh`](../../tools/build-shasum.sh), which macho-run uses too) with
`HOST_CXX` (default `c++`; in a cross build it must be the compiler of the machine that runs the
build, not the target) into `third_party/download/`, checks it against the SHA-256 of `abc`, and uses
it. `OWN_SHASUM=1` uses that tool even if the system has one.

`check-third-party.sh` tests the download script (right and wrong hash, with a system
tool and with ours, with a given file, no download tool), the scripts for Apple's certificates,
the checksum tool, and each failure mode of the probe. It needs the network and is not part of
`make check`.  
A [weekly GitHub Actions workflow](../../../.github/workflows/weekly.yml) runs it,  
and also checks every pinned URL with `check-urls.sh`.  
It compares Apple's certificates with [update-certs.sh](apple-roots/README.md#updating) as well.  
`common/tests/scripts/check-shasum.sh` tests our checksum tool there, without network.
