# Test framework

A small framework for C++11 tests, which all tests in this repository use except those of `macho-run`.  
Every test runs in its own process, and several tests run at the same time.

It is based on the tests of the OSXCross wrapper (commit `70e0f27d`).

## Contents

- [Writing a test](#writing-a-test)
- [Checks](#checks)
- [Files and processes](#files-and-processes)
- [Running tests](#running-tests)
- [License](#license)

## Writing a test

```cpp
#include "test-framework/test.h"

TEST("quote escapes a newline") {
  CHECK_EQ(ut::quote("a\nb"), "\"a\\nb\"");
}
```

`TEST` registers the test. You do not need to add it to a list.  
The full name contains the path of the file, for example `base/util/text: UTF-8 of each length`.

Put helpers for one tool into `<tool>/tests/harness/`.  
To set up the tests of a new tool, use [`plutil/tests/Makefile`](../plutil/tests/Makefile) and  
[`plutil/tests/run.sh`](../plutil/tests/run.sh) as examples.  
[tests.mk](tests.mk) has the make rules of the tests and [run-tests.sh](run-tests.sh) does the work of  
`run.sh`. The comments at the start of each file list what a program sets.

## Checks

| Macro | Effect |
|---|---|
| `CHECK(expr)` | Fail if the expression is false, but continue the test. |
| `CHECK_EQ(a, b)`, `CHECK_NE(a, b)` | Compare two values, and print both if the check fails. |
| `CHECK_CONTAINS(text, part)`, `CHECK_NOT_CONTAINS(text, part)` | Search for a part of a text. |
| `REQUIRE(expr)` | Like `CHECK`, but end the test if it fails. |
| `FAIL(message)` | Print a message and end the test as failed. |
| `SKIP(reason)` | End the test as skipped. |
| `TEST_XFAIL(reason, name)` | Define a test for a known bug. It must fail until the bug is fixed. |

## Files and processes

- [files.h](files.h) has functions for test files, and classes that change the environment or  
  the current directory for one test or capture the output.
- [process.h](process.h) runs programs. `EXPECT_EXIT` checks the exit status and message of code that ends the process.

## Running tests

Run these commands from the root of the repository:

```sh
make -C test-framework check    # the tests of the framework itself
make -C codesign check          # the tests of one tool
```

To run only some tests, pass a part of the name to the `run.sh` of a tool or of `common`:

```sh
xc-unpack/tests/run.sh xar
xc-unpack/tests/run.sh --list
```

`--no-fork` runs the tests in one process, which you need for a debugger. `run.sh --help` shows all options.

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
