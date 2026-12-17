# xc-sdk-gen

Makes the SDK tarballs for OSXCross's `build.sh` (`MacOSX27.3.sdk.tar.xz` and so on) straight
from an Xcode `.xip`, without extracting it to disk.

**Status:** under construction. The format layers are in (`src/compress/` and `src/archive/`,
with tests and fuzz targets); the program that ties them together does nothing yet.

## Build

```sh
make                  # ./xc-sdk-gen
make check            # the tests (needs Python 3)
./check_coding_style.sh
```

The build needs a C++11 compiler, GNU make and a C compiler. It downloads the source of
liblzma once (see [third_party/xz/README.md](third_party/xz/README.md); `XZ_SOURCE=<file>` for
an offline build). Windows binaries are built on Linux with `make CXX=x86_64-w64-mingw32-g++`.

## Source layout

| Path | Contents |
|---|---|
| `src/compress/` | `inflate` (deflate and zlib decoder), `xz` (decoder and multithreaded encoder on liblzma), `sink` (the output interface) |
| `src/archive/` | `source` (the input interface), `xml`, `xar` (table of contents of a .xip), `pbzx` (chunk list and decoding), `cpio` (streaming reader), `tar` (writer) |
| `third_party/xz/` | fetch script and make fragment for liblzma |
| `tests/` | unit tests per module; `tests/scripts/` writes the test data with Python, bsdtar, GNU cpio and xz |
| `fuzz/` | libFuzzer targets (`make fuzz`, needs Clang) |

Code that is not tied to the tool goes to [`../common/`](../common/) (platform, utilities). The
format code (`compress`, `archive`, later `image`) only depends on `common/` and on itself, so
that it can move there. [`AGENTS.md`](AGENTS.md) has the rules, and the style is that of
[`../codesign/CODING_STYLE.md`](../codesign/CODING_STYLE.md).

## Tests

```sh
tests/run.sh                   # builds in tests/obj/ and runs everything
tests/run.sh cpio              # tests with "cpio" in the name
make fuzz                      # fuzz/obj/fuzz-<target>
make -C fuzz corpus
fuzz/obj/fuzz-cpio -timeout=10 -rss_limit_mb=2048 -max_total_time=300 fuzz/obj/corpus/cpio
```

Expected values come from independent tools: Python's `zlib`, `lzma`, `tarfile` and
`xml.etree`, `bsdtar`, GNU `cpio` and `tar`, and the `xz` tool (see
[`tests/scripts/gen-fixtures.py`](tests/scripts/gen-fixtures.py)). Sanitizers are on in the test
build.

## License

MIT, see [../LICENSE](../LICENSE). liblzma is built in; see
[third_party/xz/README.md](third_party/xz/README.md).
