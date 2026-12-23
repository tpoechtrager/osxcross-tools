# Development

## Build

```sh
make                  # ./xc-unpack
make check            # the tests (needs Python 3)
./check_coding_style.sh
```

`make fuzz` builds the libFuzzer target of [fuzz/](../fuzz/), which runs the commands of the tool on
its input; it needs `clang`.  
The input format is described in
[fuzz/fuzz-tool.cpp](../fuzz/fuzz-tool.cpp), the targets of the readers are in
[../common/fuzz/](../../common/fuzz/README.md).

```sh
make fuzz
make -C fuzz corpus
fuzz/obj/fuzz-tool -timeout=10 -rss_limit_mb=2048 -max_total_time=300 /tmp/tool-corpus \
  fuzz/obj/corpus/tool
```

See [build requirements](../../README.md#building) and
[compression library settings](../../common/docs/building.md#variables-of-the-formats-library).

Windows binaries are built with `make CXX=x86_64-w64-mingw32-g++`.

`make LZFSE=1` adds the LZFSE library of Apple (release 1.0, downloaded and checked like the
others).  
Without it the tool does not read LZFSE data (see [LZFSE, LZVN and LZBITMAP](formats.md#lzfse-lzvn-and-lzbitmap)).

## Source layout

| Path | Contents |
|---|---|
| `src/detect/` | the detection of the format and the names of the formats |
| `common/formats/extract/` | `x`: the checks of names and the extractor, which writes a tree into a directory and knows nothing of the formats (shared with other tools) |
| `src/handler/` | the commands of each format (`xar` with the installer packages, `pbzx`, `aea`, `aar`, `cpio`, `compressed`, `macbinary`, `udif`, `apfs`) and the helpers that they share, among them the session of `x` |
| `src/listing/` | the lines of `ls` |
| `src/io/` | where the output goes |
| `src/program/` | the command line |
| `tests/` | unit tests per module; `tests/scripts/` writes the test data with Python (see [tests/README.md](../tests/README.md)) |
| `fuzz/` | the libFuzzer target of the whole tool, and its start corpus from the test data |
