# Tests

- [Running the tests](#running-the-tests)
- [Choice of OpenSSL](#choice-of-openssl)
- [Coverage](#coverage)
- [Coding style](#coding-style)
- [Incremental builds](#incremental-builds)

Run all commands from the root of the repository.

## Running the tests

```sh
make -C common check
```

To run only some tests, pass a part of the name or a suite to `run.sh`. `--help` shows all options:

```sh
common/tests/run.sh --list plist
common/tests/run.sh formats/archive/aea:       # one suite
```

The tests are in `common/tests/<module>/` and use the [test framework](../../test-framework/README.md).  
Helpers are in `tests/harness/`. Scripts in `tests/scripts/` create the test data, also for the tests of the tools.

| Variable | Effect |
|---|---|
| `CXX=<compiler>` | Use this compiler. |
| `SANITIZE=<list>` | Use these sanitizers. The default is `address,undefined`. An empty value turns them off. |
| `OPTIMIZE=<level>` | Compile with this `-O` level. The default is 1. |
| `PYTHON=<path>` | Use this Python 3. The tests need it for their data. |
| `V=1` | Print the complete commands. |

Some tests compare the results with the program `openssl`. They prefer OpenSSL 3.  
If there is only LibreSSL, as on macOS, the tests that need OpenSSL 3 are skipped.

## Choice of OpenSSL

`make check` also runs this script. It builds a small program with missing, old and damaged libraries  
and checks that every default build succeeds:

```sh
common/tests/scripts/check-openssl.sh
```

`OPENSSL_CFLAGS` and `OPENSSL_LIBS` select the OpenSSL or LibreSSL to test with.

## Coverage

This shows the covered lines and branches of each file. It needs Clang and `llvm-cov`:

```sh
common/tests/scripts/coverage.sh
```

The files go into `common/obj-coverage/`.

## Coding style

```sh
common/check_coding_style.sh
```

This checks sources, tests and fuzz targets against the [coding style](../../CODING_STYLE.md).  
Every directory needs a rule in the script. A file without a rule is an error, so add one for a new directory.

## Incremental builds

After a change to a Makefile, check that `make` builds only what is necessary:

```sh
make check-incremental
```

This copies the sources to a temporary directory and counts what is compiled after different changes,  
such as a changed header, other flags or a new compiler. It is not part of `make check`.

To test with another compiler, run the script directly:

```sh
common/tests/scripts/check-incremental.sh g++
```
