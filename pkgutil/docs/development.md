# Development

- [Build](#build)
- [Platforms](#platforms)
- [Comparison with Apple's pkgutil](#comparison-with-apples-pkgutil)

## Build

```sh
make                  # ./pkgutil
make check            # the tests (needs the openssl tool)
./check_coding_style.sh
```

See [compression library settings](../../common/docs/building.md#variables-of-the-formats-library) for the variables
of the libraries.

The [fuzz target](../fuzz/fuzz-tool.cpp) `tool` runs `--payload-files`, `--bom`, `--expand`,
`--expand-full` and `--check-signature` on a file.  
A command can write up to 8 MiB into one file,
so that a stream that expands a lot ends with a write error (`-handle_xfsz=0` keeps libFuzzer from
reporting it).  
The [target](../fuzz/fuzz-flatten.cpp) `flatten` makes a directory tree of the input,
flattens it and checks the package.  
It works below `$TMPDIR`, or `/tmp`.  
Both need `clang` with libFuzzer:

```sh
make -C fuzz -j4
make -C fuzz corpus
fuzz/obj/fuzz-tool -timeout=20 -rss_limit_mb=2048 -handle_xfsz=0 -max_total_time=300 \
  /tmp/pkgutil-corpus fuzz/obj/corpus/tool
fuzz/obj/fuzz-flatten -timeout=20 -rss_limit_mb=2048 -max_total_time=300 \
  /tmp/flatten-corpus fuzz/obj/corpus/flatten
```

## Platforms

Linux, macOS and the BSDs.  
The MinGW build compiles (checked) and was not run.  
On Windows
`--expand`, `--expand-full` and `--flatten` fail, because the platform layer has no directory
functions there, and `--bom` writes below `/tmp`.  
`--check-signature` and `--payload-files` should work.

## Comparison with Apple's pkgutil

`tests/scripts/macos-check.sh` compares this tool and productsign with Apple's pkgutil on a Mac
(steps `input`, `prepare`, `check` and `compare`, described in the script).  
It signs packages with
this productsign, lets Apple's pkgutil read them, and compares `--check-signature`,
`--payload-files`, `--bom`, `--expand` and `--expand-full` byte by byte or tree by tree.  
The last run compared 12 packages with no difference.
