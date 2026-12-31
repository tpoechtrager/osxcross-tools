# Coding style

These rules cover C++ in `common/` and the tools (codesign, xc-project-build, xc-sdk-gen,  
xc-unpack, productsign, pkgutil, csreq, notarytool, stapler, diskutil, actool, ibtool, plutil, PlistBuddy and ditto), including tests and fuzz targets. They follow the OSXCross compiler  
wrapper's style. The loader and the helper of macho-run (`macho-run/src/loader/` and  
`macho-run/src/native-runner/`) follow them with the differences in [macho-run](#macho-run). The  
runtime (`macho-run/src/macho-runtime/`) and `macho-run/src/lto-bridge/` keep their own style.

## Language and platforms

Use only C++11 language and library features (`-std=c++11`). Every part must build with zero  
warnings under current GCC and Clang, GCC 9.5, GCC 4.9.4 and Clang 10. GCC 4.9.4 builds and runs  
the tests only without sanitizers (`SANITIZE=`), since it lacks `-fno-sanitize-recover=all`. Keep  
the tools working on Linux, macOS, FreeBSD and OpenBSD. Keep the MinGW builds of codesign,  
xc-project-build, xc-sdk-gen, xc-unpack, productsign, pkgutil, csreq, notarytool, stapler, plutil  
and PlistBuddy working too.
`ditto` is for POSIX systems only.

Use `common/base/platform/platform.h` for operating system services. Put implementations in  
`posix/` and `win32/` under `common/base/platform/`. Guard system-specific code within an  
implementation with `#ifdef`. For a POSIX-only service, add `<name>.h` and `posix/<name>.cpp`  
there and select the source in `common/sources.mk`. If a Windows build has to link it, add a  
`win32/<name>.cpp` whose calls fail, as for `process.h`.

## Names

| What | Style | Examples |
|---|---|---|
| Types (classes, structs, enums, typedefs) | PascalCase | `CodeDirectory`, `SuperBlob`, `HashAlgorithm` |
| Functions and methods | camelCase | `parseImage()`, `getCDHash()`, `update()` |
| Variables, parameters, members | camelCase | `pageSize`, `codeLimit`, `teamID` |
| `const` with static storage (namespace scope or `static`) | PascalCase | `MagicCodeDirectory`, `SlotEntitlements` |
| Local `const` and `constexpr` (not `static`) | camelCase | `headerSize`, `slotCount` |
| Enumerators | UPPER_CASE | `SHA256`, `P256`, `ARM64E` |
| Enumerator for an unknown value | `UNKNOWN_<ENUM>` | `UNKNOWN_HASH_ALGORITHM`, `UNKNOWN_CURVE` |
| Namespaces | lower case | `macho`, `crypto`, `der` |
| Template parameters | PascalCase | `T` |
| Macros | UPPER_CASE | `UT_SOURCE_DIR` |

- Lowercase a whole abbreviation at the start of a camelCase name (`sdkRoot`, `cdHash`).  
  Capitalize it elsewhere (`getCDHash()`, `teamID`).
- Leave member names unmarked. Omit prefixes like `m_` and suffixes like `_`.
- Include the enum name in an unknown value to avoid clashes between unscoped enums in the same  
  namespace.
- Follow the module directory for namespaces. Use `plist` in `common/base/plist/`,  
  `crypto::openssl` in `common/crypto/openssl/` and `project` in  
  `xc-project-build/src/project/`. Keep `src/main.cpp` at global scope.

Use `OSXCROSS_TOOLS_<NAME>` for shared environment variables, such as `OSXCROSS_TOOLS_CRYPTO`. For  
new tool-specific variables use `OSXCROSS_TOOLS_<TOOL>_<NAME>`. Give each variable one spelling,  
without aliases. Keep the existing codesign names `OSXCROSS_CODESIGN_PASSWORD` and  
`OSXCROSS_CODESIGN_PASSWORD_FILE`.

## Files and formatting

- Copy the part's license header into new files. Use the creation year,  
  `SPDX-License-Identifier: GPL-2.0-only` in the first 20 lines and the OpenSSL exception with  
  `see <part>/COPYING`.
- Use `OSXCROSS_<PATH>_H` for header guards. Uppercase the repository path, omit `src/` and  
  replace separators and hyphens with underscores, as in `OSXCROSS_COMMON_BASE_UTIL_BYTES_H`. In  
  xc-sdk-gen use its existing prefix, as in `XC_SDK_GEN_SDK_PATH_H`.
- Indent with two spaces. Keep lines within 80 columns. Do not use tabs or trailing whitespace.
- Put `*` and `&` next to the name (`Image *image`, `const Options &options`). Keep the space  
  after the type even without a name (`int run(Options *, char **)`).
- Label a boolean or other literal whose meaning is unclear at the call site with the parameter  
  name, as in `parseImage(data, /*strict=*/true)`.
- Close namespaces with `} // namespace macho` or `} // unnamed namespace`.

## Comments

- Follow the [writing style](AGENTS.md#writing-style). Match the style and frequency of nearby  
  comments. Write for the next maintainer. Leave out task history and descriptions of your edits.
- Explain non-obvious reasons, format constraints, invariants, units, ownership and compatibility  
  requirements. Explain an algorithm if its intent is unclear. Skip descriptions of obvious code.
- Keep comments near the code they explain. Name the relevant version, protocol, bug or condition  
  when known. Never guess at a reason. Avoid banners, numbered steps and redundant labels.
- Preserve useful comments and update them when behavior changes. Leave unrelated comments alone.
- Document public APIs in the surrounding style. Cover behavior, inputs, outputs, side effects,  
  errors, ownership and constraints where relevant. Use as much space as the contract needs. Avoid  
  repeating the signature.

## Order

Group new functions, members and variables with related declarations. Put small helpers first in  
the block that uses them. Order definitions in a `.cpp` file like the declarations in its header.

## Layers and includes

The directory `common/formats/extract/` is the exception to the rule that a directory and its  
namespace have the same name: its code is in the namespace `unpack`, because xc-sdk-gen has a  
namespace `extract` of its own. It may use `compress` and `archive` and nothing of a tool.

Give each tool's source directories one job each. A layer may use its own code and the layers  
below it. See the source layouts for [codesign](codesign/docs/development.md#source-layout),  
[xc-project-build](xc-project-build/docs/development.md#development),  
[xc-sdk-gen](xc-sdk-gen/docs/implementation.md#source-layout) and  
[xc-unpack](xc-unpack/docs/development.md#source-layout).

Include shared headers by their full path from the repository root, as in  
`#include "common/base/util/bytes.h"`. The build already includes the root. Do not add `-I` paths  
for subdirectories of `common/`. Include tool headers relative to that tool's `src/`, as in  
`#include "program/codesign.h"`.

Put reusable code in [common](common/README.md). Its libraries never include tool headers. Each  
library may include its own headers and those of the dependencies below.

| Library | Dependencies | Internal include rules |
|---|---|---|
| `base` | None | `plist`, `util`, `platform`, `http`, `json` and `xml` may use each other, except that `xml` may use only `util`. Each of `macho`, `hmap` and `udif` may use those six. |
| `crypto` | `base` | Keep backend selection and backend conditionals here. |
| `tls` | `base` | Uses only `util`, `platform` and `http`. Keep the choice of the TLS library here. |
| `codesign` | `crypto`, `base` | `blob` uses only the base. `requirements` may use `blob`, `signature` may use both, `verify` may use these three, and `bundle` may use all of them. |
| `resources` (`formats/resources/`) | `base` | Uses no other library. |
| `formats` | `crypto`, `base` | `compress` uses neither sibling. `archive` may use `compress`, `image` may use both, `extract` may use `compress` and `archive`, and so may `package`, which nothing else in `formats` uses. `diskimage` may use `compress`, `archive` and `image`, and none of them uses it. |

List sources in `common/sources.mk`. Set `COMMON_MODULES` in the tool's Makefile and include  
`common/library.mk`. It adds dependencies and orders the selected static libraries as  
`formats resources codesign tls crypto base`. Link `$(COMMON_LIBS)` after the tool's objects and before other  
libraries.

- Use `common/crypto/crypto.h` for backend operations. Only `common/crypto/openssl/` and  
  `common/tls/openssl/` include OpenSSL headers in production code, and only `common/tls/mbedtls/`  
  those of Mbed TLS.
- Use `common/base/http/http.h` with `tls::getConnector()` for `https`.
- In `common/formats/`, keep `lzma.h` in `compress/xz.cpp`, `libdeflate.h` in `compress/gzip.cpp`,  
  `compress/gzip-reference.cpp` and `compress/zlib.cpp`, `bzlib.h` in `compress/bzip2.cpp`, and `lzfse.h` in `compress/lzfse.cpp`. xc-sdk-gen and xc-unpack use the  
  format interfaces.
- Keep the parsing and the verification of signatures in `common/codesign/`. The codesign tool handles  
  options, output and signing.

## Data and errors

Use `std::vector<uint8_t>` (`util::Bytes` or `crypto::Bytes`) or `std::string` to match the  
surrounding code. Read and write fixed-order integers with the helpers in  
`common/base/util/bytes.h`. Never cast pointers to do this. Code signature integers are  
big-endian. Mach-O slices on current Apple architectures are little-endian. Follow the detected  
byte order for other slices and read universal headers as big-endian.

Return errors with a `bool` and a message. Do not throw exceptions. Start the message with a  
lowercase letter and omit the final period so callers can prefix the file name.

## Tests and fuzzing

Add unit tests in the same part as the code. Mirror module paths under `tests/`, dropping a tool's  
`src/` prefix. For example, test `common/base/util/bytes.cpp` in  
`common/tests/base/util/bytes.cpp`. Derive expected values from independent references. Never  
use the output of the code under test. Keep `test-framework/` usable outside the repository and  
free of dependencies on `common/` and the tools.

Put libFuzzer targets in the part's `fuzz/` directory. Register cases from `fuzz.cpp` in `TARGETS`  
and separate `fuzz-<name>.cpp` files in `OWN_TARGETS` where supported. Build with Clang, for  
example `make -C common/fuzz`.

## macho-run

These rules replace those above for the loader and the helper.

- The loader is C++14, and C++20 where it is built with dynarmic. It uses exceptions (`Fail`,  
  `Deferred`) and nothing from `common/`.
- Use `OSXCROSS_MACHO_RUN_<PATH>_H` for header guards. The path is that below `src/` without  
  `loader/`, as in `OSXCROSS_MACHO_RUN_SYSCALLS_HOST_H` and  
  `OSXCROSS_MACHO_RUN_NATIVE_RUNNER_DIRECT_CALL_H`.
- The license header has `SPDX-License-Identifier: GPL-2.0-or-later`, "version 2 or (at your  
  option) any later version" and `see macho-run/COPYING`, without the OpenSSL exception.
- The C code of the helper keeps `lower_case` functions and variables and `UPPER_CASE` macros,  
  since it shares names with the assembler files and with the headers of the runtime. Structures  
  shared with the runtime (`mrun_*`) keep their names.
- Keep `.cpp` files up to 600 lines and functions up to 100 lines, better 60. A `switch` with one  
  or two lines for each case and a table may be longer.
- Give a function that serves a call named and typed parameters (`int fd, uint64_t buffer,  
  uint64_t size`), not register names.
- Run `macho-run/check_coding_style.sh` before committing and `make check` in `macho-run/`.

## Checks and commits

Run `make check` at the root for all test suites. Run the style checker in each affected part  
before committing. For example, from `common/`:

```sh
./check_coding_style.sh
CLANG_TIDY=/path/to/clang-tidy ./check_coding_style.sh
```

The scripts use clang-tidy with `common/.clang-tidy` or the tool's `src/.clang-tidy` for names and  
parameter comments. They check line length, tabs, trailing whitespace, pointer spacing and license  
headers. A clean run is silent and exits with status 0.

The common checker also checks include layers. Add rules for new directories it does not cover.  
Both common and xc-project-build check fuzz targets.  
xc-project-build skips `tests/projects/`. The codesign,  
xc-sdk-gen, xc-unpack, productsign, pkgutil, csreq, notarytool, stapler, diskutil, actool, ibtool, plutil,  
PlistBuddy and ditto formatting checks  
cover `src/` and `tests/`,  
those of xc-unpack and pkgutil also `fuzz/`. xc-sdk-gen, xc-unpack, productsign and pkgutil also check  
for direct includes of compression libraries in those directories and `fuzz/`.

For changes to one part, prefix the commit subject with `[common]`, `[codesign]`,  
`[xc-project-build]`, `[xc-sdk-gen]`, `[xc-unpack]`, `[productsign]`, `[pkgutil]`, `[csreq]`, `[actool]`,  
`[ibtool]`, `[plutil]`, `[PlistBuddy]`, `[ditto]`, `[stapler]`, `[diskutil]`  
or `[notarytool]`, followed by  
`<area>: <Imperative summary>`, as in `[common] Refactor: Move the base library into common/base`.
