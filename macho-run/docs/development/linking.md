# Dynamic linking

- [Library lookup](#dlopen-and-the-image-list)
- [Optional libraries](#optional-libraries)
- [C++ libraries and `ARM` exceptions](#c-libraries-and-arm-exceptions)

For a dynamically linked program the loader maps `build/macho-runtime/<variant>/libsystem`
in place of Apple's libSystem.  
Clang builds this image against the SDK headers so the data
types and structure layouts match the target.  
You don't need the SDK to run the binary.

For `arm64` and `x86_64`, the loader checks `LC_BUILD_VERSION` for the platform.  
For example, an `arm64` macOS executable uses `arm64-macos/libsystem` if present.  
If the platform image is missing, the loader falls back to `arm64/libsystem` or `x86_64/libsystem`.  
If a macOS symbol is missing, check that you built the macOS runtime first.  
`i386` programs use `i386-macos/libsystem`.

Programs and dylibs for macOS 10.4 and 10.5 have no `LC_DYLD_INFO`.  
The loader binds them through the
indirect symbol table and the external relocations, and rebases a dylib through its local relocations.  
A program for macOS before 10.8 starts in `crt1.o` of the SDK (`LC_UNIXTHREAD`).  
The loader calls its `main` directly, as for `armv6`.  
An `x86_64` program without `main`, such as every Go program, begins in its own start code with the stack of a new process
([unixthread-start.c](../../tests/selftest/unixthread-start.c)).

The loader follows the install name, expanding `@executable_path`, `@loader_path` and `@rpath`.  
Use `--lib-dir` to supply extra search directories.  
You can try this with the `arm64` self-test that copies an executable away from its dylib.  
As dyld does, the loader first tries the file name in each directory of `DYLD_LIBRARY_PATH`, and after
the install name and `--lib-dir` the file name in each directory of `DYLD_FALLBACK_LIBRARY_PATH`
(default `/usr/local/lib:/usr/lib`; `/usr/lib` also means the runtime directory).  
Both variables come from
the environment that the program starts with (the inherited host environment plus `--env` overrides); `setenv` in the program changes nothing.

```sh
./macho-run tmp/selftest-arm64/nodylib/dylib-main
# exits with 118 because @rpath/libselfdy.dylib is missing
./macho-run --lib-dir tmp/selftest-arm64 tmp/selftest-arm64/nodylib/dylib-main
# exits with 0
```

The loader resolves even lazy imports before `main`.  
An `undefined symbol` error can therefore come from a function you never call.  
Missing weak imports resolve to zero, and a missing dylib linked
with `-weak_library` is not loaded.  
Symbols that a dylib re-exports, with `LC_REEXPORT_DYLIB` or with
`-reexported_symbols_list`, are found in the dylib that defines them.  
Weak definitions, such as C++
inline functions and templates, are bound to one definition in all images: the first non-weak one in
load order, else the first weak one.  
A program's `operator new` therefore replaces the one of libc++.

## dlopen and the image list

`dlopen`, `dlsym`, `dlclose`, `dlerror` and `dladdr` work in Unicorn and native mode.  
The loader maps and binds the image and its dependencies; the runtime then runs their initializers.  
`dlopen` takes a
path, the install name of a loaded image, or a name with `@rpath`, `@loader_path` (the directory of the
image that calls `dlopen`) or `@executable_path`, and opens dylibs and bundles.  
`dlopen(NULL, ...)` returns `RTLD_DEFAULT`.

| Mode or handle | Behavior |
|---|---|
| `RTLD_LAZY`, `RTLD_NOW` | Both bind every import at once. A missing import makes `dlopen` fail. |
| `RTLD_GLOBAL` (default), `RTLD_LOCAL` | A local image is not searched by `RTLD_DEFAULT` and flat lookups. |
| `RTLD_NOLOAD` | Returns the handle of a loaded image, else `NULL`. |
| `RTLD_NODELETE` | The image stays loaded after the last `dlclose`. |
| handle of `dlopen` | `dlsym` searches the image, then its dependencies (breadth first). |
| `RTLD_DEFAULT`, `RTLD_MAIN_ONLY` | All global images in load order, then libSystem; only the program. |
| `RTLD_NEXT`, `RTLD_SELF` | The images after the caller's, or from it on, then libSystem. |

`dlopen` counts references.  
The last `dlclose` runs the destructors and `atexit` functions that the
image registered and its `__mod_term_func` functions.  
The loader then unmaps the image and the dependencies that no other image needs.  
Images of the launch stay loaded.  
Error messages follow dyld's form, for example `dlsym(RTLD_DEFAULT, foo): symbol not found`.  
`dladdr` gives the image path,
its mach header and the nearest symbol (from the symbol table, also local ones).

`_dyld_image_count`, `_dyld_get_image_header`, `_dyld_get_image_name` and
`_dyld_get_image_vmaddr_slide` list the images of `dlopen` too.  
Callbacks of
`_dyld_register_func_for_add_image` run for the loaded images and before the initializers of each new
one; those of `_dyld_register_func_for_remove_image` run at `dlclose`.  
The C library image is listed as `/usr/lib/libSystem.B.dylib`.

Dylibs loaded at launch can replace functions with a `__DATA,__interpose` section, as with dyld.  
The replacement applies to the imports of all other images, including those of `dlopen`.  
Inside the C library image only the calls of the functions in
[interposable.c](../../src/macho-runtime/dyld/interposable.c) reach it: `malloc`, `calloc`, `realloc`,
`reallocf`, `free`, `valloc`, `posix_memalign`, `aligned_alloc`, `malloc_size`, `malloc_good_size`, `memcpy`,
`memmove`, `memset`, `strcpy`, `strncpy`, `strcat` and `strncat`.  
So the memory that `strdup`, `getline` or `realpath` return comes from a replaced `malloc`, as on
macOS, where these calls cross from libsystem_c to libsystem_malloc.  
The checked `__strcpy_chk` and
`__strcat_chk` (what the SDK headers make of `strcpy` and `strcat`) call `memmove`, as on macOS, so that an
AddressSanitizer runtime sees the access.  
The other calls inside the C library keep its own functions.  
As on macOS 26, `dlsym` returns the replacement for every handle, also to the interposer itself.

There is no dyld and no dyld shared cache.  
`_dyld_get_shared_cache_uuid` returns false,
`_dyld_get_shared_cache_range` returns `NULL` and `dyld_shared_cache_iterate_text` returns -1.  
The
loader maps a page of its own with a mach header of type `MH_DYLINKER` (install name `/usr/lib/dyld`,
one `__TEXT` segment), which `_dyld_get_dyld_header` returns; AddressSanitizer looks for it.  
Also there: `_dyld_get_image_slide`, `getsectiondata`, `getsegmentdata`, `_NSGetArgc`, `_NSGetArgv`,
`_NSGetProgname` and `_NSGetMachExecuteHeader`.

Not supported: symbols with a resolver function (`EXPORT_SYMBOL_FLAGS_STUB_AND_RESOLVER`), which are
reported as not found; interposing by the program itself and `DYLD_INSERT_LIBRARIES`.  
The table for
thread-local variables has 256 entries for the whole run: entries of unloaded images are not reused.

A dylib below `/usr/lib` that the loader does not find at its path or in `--lib-dir` is taken
from the runtime directory by its file name.  
`build.sh` builds these:

| File | Built | Contents |
|---|---|---|
| `libresolv.9.dylib` | always | `res_9_ninit` and `res_9_nsearch` (fail), `res_9_getservers`, `res_9_nclose` and `res_9_ndestroy` (do nothing). |
| `libxar.1.dylib` | always | The 19 functions that `ld-classic` of the Command Line Tools imports. They fail (null pointer or -1): no archive can be opened. |
| `libc++.1.dylib`, `libc++abi.dylib` | unless `LIBCXX=0`, every variant | libc++ and libc++abi of the llvm-project version of your Clang, configured like the SDK's. `libc++.1.dylib` re-exports `libc++abi.dylib`. Exceptions: DWARF (`arm64`, `arm64_32`, `armv7k`, `x86_64`) or SjLj (`armv6`, `armv7`, `armv7s`). |
| `libz.1.dylib` | unless `ZLIB=0`, every variant | zlib 1.3.1, from the pinned tarball of zlib.net. |
| `libobjc.A.dylib` | `arm64`, `arm64e`, `arm64_32` and `x86_64` unless `OBJC=0` or `LIBCXX=0` | The [Objective-C runtime](frameworks.md#objective-c-and-corefoundation). |
| `CoreFoundation` | `arm64` and `x86_64` macOS unless `COREFOUNDATION=0` | [CoreFoundation](frameworks.md#objective-c-and-corefoundation) of swift-corelibs-foundation. |
| `SystemConfiguration` | with `CoreFoundation` | The `kSCPropNetProxies*` keys and `SCDynamicStoreCopyProxies`, which returns an empty dictionary: there are no system proxies. |
| `Security` | with `CoreFoundation` | Certificates and policies as objects, random bytes and error texts. There is no keychain, and a certificate is never trusted: `SecTrustEvaluateWithError` always fails. |
| `IOKit` | with `CoreFoundation` | A registry without entries: searches find nothing, and there are no power sources. |
| `libobjc.A.dylib`, `Foundation`, `CoreFoundation`, `CoreAnalytics` | where the two above are not built; 32-bit `ARM` only `libobjc.A.dylib` | Stand-ins for the libraries that [Xcode's ld](../using/xcode-tools.md) imports. They are found by their file name, also below `/System/Library/`. `CoreAnalytics` is always a stand-in, and `Foundation` without `OPTLIBS=foundation` ([Foundation](frameworks.md#foundation)). |
| `SystemConfiguration`, `CoreServices` | `arm64` and `x86_64` macOS | Stand-ins that programs link by default, such as curl: `SCDynamicStoreCopyProxies` returns no dictionary. `LSOpenCFURLRef` finds no application, and `FSEventStreamCreate` returns no stream. |

`make` fetches `libcxx`, `libcxxabi` and `libc` of llvm-project into `tmp/` on the first build (not with `LIBCXX=0`).  
With `LIBCXX=0` or `ZLIB=0` a program that needs `/usr/lib/libc++.1.dylib` fails with status 118 and a
message that names the option.  
[libcxx.cpp](../../tests/selftest/libcxx.cpp) and
[zlib.c](../../tests/selftest/zlib.c) run in `selftest.sh` when the runtime has the dylibs.

### Optional libraries

The macOS runtimes include open source versions of several libraries of `/usr/lib` and Foundation.  
`make CORE=1` builds the runtimes without them.  
The runtimes for other platforms have them only if you select them with `OPTLIBS`.

`OPTLIBS` selects the libraries for all platforms.  
The value is `all` or names from the table, separated by spaces or commas:

```sh
make rt OPTLIBS="ncurses edit"
make rt-all OPTLIBS=all
```

`make rt` builds a runtime again when its configuration changes: the SDK, `OBJC`, `COREFOUNDATION`, `LIBCXX`,
`ZLIB` or the selected libraries, so `make CORE=1` removes them.  
It also builds a runtime again whose last build failed.  
The sources are archives that are downloaded into `tmp/optlibs/`, checked against
their SHA-256 and unpacked anew for each build.  
A library whose stub the SDK of a platform does not have is skipped there.  
A program linked against the SDK finds the library in the runtime directory.  
The license texts are in `licenses/` of that directory.

| Name | Files | Source and license | Contents |
|---|---|---|---|
| `iconv` | `libiconv.2.dylib` | The `iconv` of the runtime's C library (`libc/locale/iconv.c`), no third party code. | The encodings and names of the C library's [`iconv`](locales.md); `iconv_canonicalize` gives the first name that the library has for an encoding. |
| `ncurses` | `libncurses.5.4.dylib` (also as `libcurses`, `libtermcap`), `libform.5.4`, `libmenu.5.4`, `libpanel.5.4` | [ncurses](https://invisible-island.net/ncurses/) 6.5, MIT-style license (X11) | ABI 5 with wide characters, and the `$NCURSES60` names of macOS 15 where the SDK has them. Uses the terminfo database of the host (`/etc/terminfo`, `/lib/terminfo`, `/usr/share/terminfo`, with directories named by letter or by hex code, and `TERMINFO`, `TERMINFO_DIRS`, `~/.terminfo`); `xterm`, `xterm-256color` and `vt100` are built in when the host has `tic`. In programs of SDKs up to macOS 14 that use the wide `WACS_` constants or `add_wchnstr` and `in_wchnstr` on a 64-bit runtime, the size of `cchar_t` does not match. |
| `edit` | `libedit.3.dylib` (also as `libreadline`) | [libedit](https://thrysoee.dk/editline/) 20260512-3.1, BSD | NetBSD's editline with its readline interface, not GNU readline. Selects `ncurses` too. |
| `bz2` | `libbz2.1.0.dylib` | [bzip2](https://sourceware.org/bzip2/) 1.0.8, BSD-style (bzip2 license) | |
| `lzma` | `liblzma.5.dylib` | liblzma of [XZ Utils](https://tukaani.org/xz/) 5.8.5, 0BSD | The SDKs have no `lzma.h`; programs bring their own headers. |
| `expat` | `libexpat.1.dylib` | [Expat](https://libexpat.github.io/) 2.11.0, MIT | |
| `ffi` | `libffi.dylib` | [libffi](https://sourceware.org/libffi/) 3.8.3, MIT | Without Apple's `ffi_find_closure_for_code_np`. Not built for `arm64e`. |
| `sqlite3` | `libsqlite3.dylib` | [SQLite](https://sqlite.org/) 3.55.0, public domain | With FTS3 to FTS5, R-tree, column metadata, snapshots, unlock notification and loadable extensions; without the locking styles of macOS (`flock`, AFP, proxy files). |
| `xml2` | `libxml2.2.dylib` | [libxml2](https://gitlab.gnome.org/GNOME/libxml2) 2.13.9, MIT | The last series with the ABI of `libxml2.2`, without the DocBook functions. Other encodings come from `libiconv.2`, not ICU: only those of the C library. |
| `curl` | `libcurl.4.dylib` | [curl](https://curl.se/) 8.24.0, curl license, with TLS from [LibreSSL](https://www.libressl.org/) 4.4.1 (OpenSSL, SSLeay and ISC licenses) | Also built for platforms whose SDK has no libcurl (iOS). Without the other optional libraries of curl but zlib (none with `ZLIB=0`), without HTTP/2 and without the system proxy lookup of macOS. See below for HTTPS. |
| `foundation` | `Foundation`, `CoreFoundation` (frameworks) | [darling-foundation](https://github.com/darlinghq/darling-foundation) (LGPL-2.1), [darling-corefoundation](https://github.com/darlinghq/darling-corefoundation) (APSL 2.0, MPL-2.0) and [darling-swift-corelibs-foundation](https://github.com/darlinghq/darling-swift-corelibs-foundation) (Apache-2.0), at pinned commits | For `x86_64` and `arm64` macOS. See [Foundation](frameworks.md#foundation). |

The `libcurl` of `OPTLIBS=curl` verifies the certificate and the host name of HTTPS servers by
default.  
LibreSSL is linked into it and exports nothing, so a program may bring its own OpenSSL.  
The random numbers are those of the runtime, which takes them from the host.  
The CA certificates are those of the host: the first of `/etc/ssl/certs/ca-certificates.crt`,
`/etc/pki/tls/certs/ca-bundle.crt` and `/etc/ssl/cert.pem` that exists, else the directory
`/etc/ssl/certs`.  
`CURL_CA_BUNDLE`, `SSL_CERT_FILE` and `SSL_CERT_DIR` choose others, as for the
`curl` tool, and `CURLOPT_CAINFO` or `CURLOPT_CAPATH` of the program replace all of them.  
Without
any certificates the connection fails with `error adding trust anchors`; verification stays on.  
Apple's Keychain and `openssl.cnf` are not used.

## C++ libraries and `ARM` exceptions

Choose one way to provide the C++ standard library for your program.

- Link GCC's libstdc++ statically.
- Provide `libstdc++.6.dylib` and its dependencies at runtime.
- Link against the libc++ of the emulator's runtime (built unless `LIBCXX=0`).

| Architecture | Exception handling | Compiler flags |
|---|---|---|
| `armv6`, `armv7`, `armv7s` | SjLj (setjmp/longjmp) | No extra flag required for unwinding |
| `armv7k` | DWARF with LLVM's libunwind | `-femit-dwarf-unwind=dwarf-only` |
| `arm64`, `arm64e`, `arm64_32` | DWARF with LLVM's libunwind | No extra flag required for unwinding |

**Why `armv7k` needs DWARF-only output.**  
Its libunwind cannot read compact unwind information.  
When a function has compact unwind information, ld64 drops its DWARF entries.  
The flag keeps
the DWARF entries that libunwind needs.

**Older iPhoneOS SDKs** have two limitations that affect the runtime build and self-tests.

- **`armv6`:** The 4.2 SDK's C headers are too old.  
  The runtime uses headers from the newest
  iPhoneOS SDK that still supports `armv7`.  
  Its `armv6` dylibs use a flat namespace so functions
  missing from the 4.2 libSystem stub resolve by name in the runtime's libsystem.
- **`armv6` and `armv7`:** Neither SDK provides a usable libc++.  
  The self-test compiles with
  headers from llvm-project and links against the dylibs in the runtime directory.
