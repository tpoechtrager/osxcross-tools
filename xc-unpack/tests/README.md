# Tests of xc-unpack

```sh
./run.sh                 # builds and runs the tests
./run.sh --list          # the names of the tests
./run.sh xar             # the tests whose name has "xar"
```

`run.sh --help` lists the options and variables. The tests run `program::run()` in the test
process, with the output in memory, as the tests of xc-sdk-gen do.

## Test data

`scripts/gen-fixtures.py` writes the files into `obj/data/` (`tests/Makefile` runs it). It
builds one model of a few files (`fixtures/unpack.py`) and writes it in every format, with the
helpers of [../../common/tests/scripts/fixtures/](../../common/tests/scripts/fixtures/) for Apple
Archive, AEA, pbzx, UDIF, HFS+ and APFS. The cpio, XAR and MacBinary files are written by hand. A case is
the file `<name>.in` and the expectations, which Python computes from the model:

| File | Content |
|---|---|
| `<name>.ls`, `<name>.lss` | the output of `ls` and `ls -s` |
| `<name>.cat` | for each entry the kind, the size and the SHA-256 that `cat` must write (the SHA-1 for HFS+ and APFS files, the target of a link); paths are escaped as in the listing |
| `<name>.raw` | what `cat` without a path writes |
| `<name>.info` | parts of the text of `info` |
| `udif*.part2` | the bytes of partition 2, for `dump` |
| `xip*.in` | an Xcode .xip (XAR with a stored pbzx `Content` of an odc cpio archive and a bzip2 `Metadata`) with the listings, `cat` data and info of `cpio-odc`; `xip-bad-sha1` and `xip-bad-chunk` are damaged |
| `x-*.in`, `h-*.in` and `.x` | for `x`: the archive of the model or a hostile one, and what must be in the target afterwards (see `scripts/fixtures/extract.py`); `x-cases.list` names them |

The expectations never come from the output of the tool. HFS+ and APFS listing expectations come from the volume models in `common`. Damaged and unknown files (`*-cut`, `*-bad-*`, `unknown`, `empty`) have
no expectation but the exit status and the kind of message.

## Files

| Path | Tests |
|---|---|
| `detect/detect.cpp` | the detection of every format, damaged and unknown files, the precedence |
| `listing/listing.cpp` | the escapes and the fields of a line |
| `program/options.cpp` | the command line |
| `program/commands.cpp` | every command and format, the exit statuses, partial output, `--no-verify`, `--format` |
| `program/extract.cpp` | `x`: the tree of every format, the hostile archives with files outside the target that must not change, the target, a target that has content (`-f`, type conflicts, links in a path, the input, aliases on a case-insensitive file system), the limits, the extractor with small limits and with failures forced in the write and the rename |
| `harness/run.cpp` | runs the program and reads the data |

## Comparing with another reader

[scripts/compare-extract.py](scripts/compare-extract.py) compares a complete extraction with another reader and checks five selective extractions against the full tree.  
Supported references include `bsdtar`, `7z` and the macOS tools `xip`, `aa` and `hdiutil`.  
Run it separately from `run.sh`. The script header lists the available commands.
