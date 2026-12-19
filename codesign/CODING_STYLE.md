# Coding style

This applies to the C++ code in `src/`, `tests/` and `fuzz/`, and to the shared code in  
[`../common/`](../common/), which the other tools use as well. It is the style of the OSXCross  
compiler wrapper (`wrapper/CODING_STYLE.md` in OSXCross) with the parts that only concern the  
wrapper left out. [`check_coding_style.sh`](check_coding_style.sh) and  
[`../common/check_coding_style.sh`](../common/check_coding_style.sh) check these rules.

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
| Macros | UPPER_CASE | `CODESIGN_VERSION` |

- **Abbreviations:** an abbreviation at the start of a camelCase name is written in lower case as  
  a whole (`cdHash`, `derEntitlements`), elsewhere in upper case (`getCDHash()`, `teamID`,  
  `parseDER()`).
- **Namespaces follow the directories:** the code in `common/base/macho/` is in `macho`, the code in  
  `common/crypto/openssl/` in `crypto::openssl`. `src/main.cpp` has no namespace.
- **Members have no marker** (no `m_` prefix, no `_` suffix).
- **Unknown enumerators** carry the name of their enum, so that the unscoped enums of one  
  namespace do not clash.

## Formatting

- Indent with 2 spaces, no tabs.
- No line is longer than 80 columns.
- `*` and `&` belong to the name: `Image *image`, `const char *path`. Without a name they are still  
  preceded by a space: `int run(Options *, char **)`.
- Comments are written in English and follow `CLAUDE.md` of OSXCross: they explain reasons,  
  formats and constraints, not what the code plainly does.
- A `bool` or a literal whose meaning is not clear at the call site gets the parameter name as a  
  comment: `parseImage(data, /*strict=*/true)`.
- A namespace ends with a comment that names it: `} // namespace macho`. An unnamed namespace ends  
  with `} // unnamed namespace`.
- New files start with the license header of the other files, with the year the file was  
  created.

## Order

- New functions, members and variables go next to the ones they belong with, not at the end of a  
  file, a struct or a list.
- Small helpers that the other functions of a block build on go at the start of that block.
- The definitions in a `.cpp` file are in the same order as the declarations in its `.h` file.

## Structure

- Each directory of `src/` is one layer with one job (see [README.md](README.md#source-layout)).  
  A layer uses only the layers below it. The code in `common/` has its own layers and libraries  
  (see [../common/README.md](../common/README.md)): the base (`util/`, `platform/`, ...),  
  `crypto/`, `codesign/` (the signature format) and `formats/`. `src/` may use all of them;  
  `common/` never includes anything of `src/`.
- `common/crypto/` is the only place that uses a crypto library. Code outside of it calls the  
  interface in `common/crypto/crypto.h` and has no `#ifdef` for a backend.
- Byte data is `std::vector<uint8_t>` (`crypto::Bytes`) or `std::string`, depending on what the  
  surrounding code uses; integers in Apple's formats are big-endian, those of Mach-O  
  little-endian. Read and write them with the helpers in `common/base/util/`, never by casting pointers.
- Errors are returned (`bool` and an error message), not thrown. A message starts with a lower  
  case letter and has no trailing period, so that callers can prefix the file name.

## Language and platforms

- C++11 (`-std=c++11`); no newer language or library features.
- It must build and work on Linux, macOS, FreeBSD and OpenBSD. Code that only works on one system  
  goes into an `#ifdef` branch.
- It must build without warnings with current Clang and GCC, and with GCC 9.5 and Clang 10.

## Checking the style

```sh
./check_coding_style.sh
CLANG_TIDY=/opt/llvm/21.1.0/bin/clang-tidy ./check_coding_style.sh
```

It checks the names and parameter comments with `clang-tidy` and the rules in  
[`src/.clang-tidy`](src/.clang-tidy), lines longer than 80 columns, tabs, trailing whitespace, a  
`*` without a space in front of it and the license header. No output and exit code 0 mean that  
the sources follow the rules.
