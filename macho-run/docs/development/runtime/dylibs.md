# Dylibs of the runtime

Besides the C library, a runtime contains other libraries that programs expect in `/usr/lib` and `/System/Library`.  
The loader [finds them by their file name](../loader/images.md#finding-dylibs).

- [Always built](#always-built)
- [Optional libraries](#optional-libraries)
- [Certificates for curl](#certificates-for-curl)
- [Adding an optional library](#adding-an-optional-library)
- [Adding a stand-in](#adding-a-stand-in)
- [C++ standard library](#c-standard-library)

## Always built

| Library | Content | Left out with |
|---|---|---|
| `libc++.1`, `libc++abi` | from the llvm-project version of your Clang, not for `armv6` | `LIBCXX=0` |
| `libstdc++.6` | [Apple's libstdc++ 4.2.1](#libstdc-of-apple), only where the SDKs had it | `LIBSTDCXX=0`, or `LIBCXX=0` except for `armv6` |
| `libz.1` | zlib | `ZLIB=0` |
| `libobjc.A` | the [Objective-C runtime](frameworks.md#objective-c-runtime), 64-bit and arm64_32 only | `OBJC=0` or `LIBCXX=0` |
| `CoreFoundation` | [CoreFoundation](frameworks.md#corefoundation), 64-bit macOS only | `COREFOUNDATION=0` |

With Clang 16 and 17, `libc++` and `libc++abi` come from LLVM 18.1.8 instead.  
Other LLVM sources, such as libunwind, still have the version of Clang (`libcxx_version` in `env.sh`).

The runtime also has stand-ins for libraries that some programs link but hardly use.  
They contain only the functions that these programs import:

- `libresolv.9`, `libxar.1`, `libutil`
- `SystemConfiguration`, `CoreServices`, `CoreAnalytics`
- `libobjc.A`, `CoreFoundation` and `Foundation`, if the runtime does not have the real library

The sources are in [usrlib](../../../src/macho-runtime/usrlib).

The frameworks of a [computer without a GPU](frameworks.md#computers-without-a-gpu) are stand-ins too.

## Optional libraries

The macOS runtimes contain open source versions of more libraries.  
`make CORE=1` builds the runtimes without them. The runtimes for other platforms only get them if you ask for them.

`OPTLIBS` selects the libraries for all platforms. The value is `all` or a list of names:

```sh
make rt OPTLIBS="ncurses edit"
make rt-all OPTLIBS=all
```

| Name | Library | Source | License |
|---|---|---|---|
| `iconv` | `libiconv.2` | the C library of the runtime | MIT |
| `ncurses` | `libncurses.5.4`, `libform`, `libmenu`, `libpanel` | [ncurses](https://invisible-island.net/ncurses/) | X11 |
| `edit` | `libedit.3`, also as `libreadline` | [libedit](https://thrysoee.dk/editline/) | BSD |
| `bz2` | `libbz2.1.0` | [bzip2](https://sourceware.org/bzip2/) | bzip2 |
| `lzma` | `liblzma.5` | [XZ Utils](https://tukaani.org/xz/) | 0BSD |
| `expat` | `libexpat.1` | [Expat](https://libexpat.github.io/) | MIT |
| `ffi` | `libffi` | [libffi](https://sourceware.org/libffi/) | MIT |
| `sqlite3` | `libsqlite3` | [SQLite](https://sqlite.org/) | public domain |
| `xml2` | `libxml2.2` | [libxml2](https://gitlab.gnome.org/GNOME/libxml2) | MIT |
| `curl` | `libcurl.4` | [curl](https://curl.se/), [LibreSSL](https://www.libressl.org/) | curl, OpenSSL, ISC |
| `security` | `Security` that checks certificates | the runtime and [LibreSSL](https://www.libressl.org/) | MIT, OpenSSL, ISC |
| `foundation` | `Foundation`, `CoreFoundation` | [Darling](https://www.darlinghq.org/) | see [Foundation](frameworks.md#foundation) |

The versions are set in the scripts in [optlibs](../../../src/macho-runtime/optlibs).

Some of them differ from the libraries on macOS:

- `edit` also selects `ncurses`, which it needs.
- `ncurses` reads the terminal descriptions of the host.
- `ffi` and `foundation` are not built for arm64e.
- `security` is only built for `x86_64`, `arm64` and `arm64e` macOS with CoreFoundation.  
  Without it, `Security` rejects every certificate. [Limits](../../using/limits.md) says what it checks.
- `curl` has no HTTP/2 and does not use the proxy settings of the system.
- `xml2` and `iconv` only know the encodings of the C library.

`make rt` builds a runtime again if this selection or another build option has changed.  
The license texts are in `licenses/` in the directory of the runtime. Keep them when you pass on a runtime.

## Certificates for curl

`libcurl` checks the certificates of HTTPS servers against those of the host.  
It uses the first of these that exists:

- `/etc/ssl/certs/ca-certificates.crt`
- `/etc/pki/tls/certs/ca-bundle.crt`
- `/etc/ssl/cert.pem`
- `/etc/ssl/certs`

`CURL_CA_BUNDLE`, `SSL_CERT_FILE` and `SSL_CERT_DIR` select others, as for the `curl` program.  
Without any certificates, the connection fails with `error adding trust anchors`.

## Adding an optional library

1. Add the name to `OPT_ALL` and the name of its stub in the SDK to `optlib_stub`, both in  
   [optlib-names.sh](../../../src/macho-runtime/optlibs/optlib-names.sh).  
   `OPT_ALL` is also the build order, so put the library after those that it needs.
2. Write `<name>.sh`. [expat.sh](../../../src/macho-runtime/optlibs/expat.sh) is a short example.  
   `opt_fetch` downloads the archive and checks its SHA-256, `opt_configure` and `opt_make` build it,  
   `opt_license` copies the license text, and `opt_dylib` links the dylib.
3. Add the library to the table above and to [Licenses](../licenses.md).
4. Add a test in [tests/selftest](../../../tests/selftest).

The library is skipped on platforms whose SDK has no stub for it, because no program can link it there.

## Adding a stand-in

If a program only needs a few functions of a library, a stand-in is enough:

1. Write a C file in `usrlib/` with the functions that the program imports.  
   They should fail in the way that the header describes, or do nothing if that is safe.
2. Build it in `build.sh`, next to the other stand-ins.

`--trace` and the message about the missing symbol show what the program needs.

## C++ standard library

A C++ program needs one of these:

- the libc++ of the runtime, which Clang uses by default (`armv6` has none)
- [Apple's libstdc++](#libstdc-of-apple) of the runtime, for older programs
- GCC's libstdc++, linked statically or as a dylib with `--lib-dir`

Clang and the runtime have to use the same kind of exceptions:

| Architecture | Exceptions |
|---|---|
| `armv6`, `armv7`, `armv7s` | SjLj (`setjmp` and `longjmp`) |
| all others | DWARF |

For `armv7k`, compile with `-femit-dwarf-unwind=dwarf-only`.  
By default, Clang and ld64 use Apple's compact format for the unwind information,  
and LLVM's libunwind cannot read it for this architecture.

The iPhoneOS SDKs for `armv7` have no usable libc++.  
The self-tests take the headers from llvm-project instead.

### libstdc++ of Apple

Before libc++, the C++ library of macOS and iOS was libstdc++ 4.2.1, which supports C++98.  
These runtimes have it: `i386` and `x86_64` for macOS, `armv6`, `armv7`, `armv7s` and `arm64` for iOS.

[build-libstdcxx.sh](../../../src/macho-runtime/libstdcxx/build-libstdcxx.sh) builds it from Apple's `libstdcxx-104.1`.  
Exceptions and RTTI come from `libc++abi`, as in Apple's systems. iOS 4.2 (`armv6`) has no `libc++abi`:  
there they come from a few files of `libstdcxx-39`. The build downloads only these, not the large archive.

The sources go into `tmp/`, not into the repository, and the build checks their SHA-256.  
The dylib exports the symbols of Apple's list for the platform, except for eight that only GCC emits  
and that programs do not import.

On `arm64`, a program cannot catch `std::out_of_range` and similar classes by their own type when the library  
throws them, only by a base class such as `std::logic_error`. Apple's library behaves the same.

A program from GCC that needs its own `libstdc++.6.dylib` still gets that one with `--lib-dir`,  
because the loader searches there before the runtime.
