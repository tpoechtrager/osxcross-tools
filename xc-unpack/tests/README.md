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
Archive, AEA, pbzx, UDIF and HFS+. The cpio, XAR and MacBinary files are written by hand. A case is
the file `<name>.in` and the expectations, which Python computes from the model:

| File | Content |
|---|---|
| `<name>.ls`, `<name>.lss` | the output of `ls` and `ls -s` |
| `<name>.cat` | for each entry the kind, the size and the SHA-256 that `cat` must write (the SHA-1 for HFS+ files, the target of a link); paths are escaped as in the listing |
| `<name>.raw` | what `cat` without a path writes |
| `<name>.info` | parts of the text of `info` |
| `udif*.part2` | the bytes of partition 2, for `dump` |

The expectations never come from the output of the tool. The HFS+ listings are those of the
volume model of `common`. Damaged and unknown files (`*-cut`, `*-bad-*`, `unknown`, `empty`) have
no expectation but the exit status and the kind of message.

## Files

| Path | Tests |
|---|---|
| `detect/detect.cpp` | the detection of every format, damaged and unknown files, the precedence |
| `listing/listing.cpp` | the escapes and the fields of a line |
| `program/options.cpp` | the command line |
| `program/commands.cpp` | every command and format, the exit statuses, partial output, `--no-verify`, `--format` |
| `harness/run.cpp` | runs the program and reads the data |
