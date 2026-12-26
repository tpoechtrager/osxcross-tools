# Tests

From the repository root, run `common/tests/run.sh`.  
It builds the test binaries in `common/obj/` in a clean environment and runs the tests in each
`tests/<module>/` directory.  
Arguments select tests by name, and `--help` lists the options and variables:

```sh
common/tests/run.sh formats/archive/aea:       # one suite
common/tests/run.sh --list plist
```

`make -C common check` also checks the scripts in `formats/known-archives/` and then calls `run.sh`.  
The test helpers are in `tests/harness/`.  
The `xc-sdk-gen` tests also use the fixtures in `tests/scripts/fixtures/`.

Set `V=1` to print compiler commands.  
`CXX`, `SANITIZE`, `OPTIMIZE` and `COVERAGE=1` work as in `codesign/tests/Makefile`.  
`./check_coding_style.sh` checks the sources, the tests and the fuzz targets against the
[coding style of the tools](../../CODING_STYLE.md).  
It finds the files itself and fails for a
file that none of its directory rules covers (and for a rule whose directory does not exist), so a
new directory needs a rule there.

## Incremental builds

After changing a Makefile, run `make check-incremental` from the repository root.  
This check runs separately from `make check`.  
It verifies that Make rebuilds only affected files.  
It copies
the sources to a temporary directory and counts what each build compiles and links, for changed
sources, our headers, system headers, `CXXFLAGS`, `LDFLAGS`, `PCH`, a compiler that was replaced
under the same path and builds for two targets in one tree.  
It runs `common/tests/scripts/check-incremental.sh`, which also takes a compiler as argument.  
Run it directly to select a compiler.

## Coverage and dependencies

```sh
common/tests/scripts/coverage.sh    # lines and branches per file (Clang, llvm-cov), in common/obj-coverage/
```

The tests use the [test framework](../../test-framework/).  
The plist tests use `python3` for the
test data and as a reference (`plistlib`); `make` fails without it (`PYTHON=<path>`).

The tests of the tools and of `common/` use the `openssl` tool as a reference.  
They take one of
OpenSSL 3 before another; with LibreSSL only, such as the `openssl` of macOS, the tests that need
OpenSSL 3 are skipped.
