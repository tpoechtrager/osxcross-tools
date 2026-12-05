# Tests

The tests need a C++ compiler, GNU make and Python 3. `openssl` (the command line tool) and a Clang  
with `ld64.lld` are optional: tests that need them are skipped without them.

## Running the tests

`run.sh` builds codesign and the tests in `tests/obj/` and runs all tests:

```sh
tests/run.sh
tests/run.sh macho              # all tests with "macho" in the name
tests/run.sh macho/image:       # all tests in tests/macho/image.cpp
tests/run.sh --verbose -j1 cms  # one at a time, and list each test that passes
```

`run.sh --help` lists all options and variables. Test files follow the layout of `src/`:  
`tests/macho/image.cpp` tests `src/macho/image.cpp`. Tests that run the `codesign` program are in  
`tests/program/`.

On failure, the runner writes the failures to `tests/obj/unit-tests-failures.log` and keeps the  
temporary directory of the test.

## Comparison with Apple's codesign

`tests/scripts/macos-check.sh prepare <dir>` signs programs (linked with `ld64.lld`) and an app
on Linux and records what this codesign prints for them. On a Mac,
`tests/scripts/macos-check.sh check <dir>` runs Apple's `codesign -v --strict`, `codesign -d`,
`-r-`, `--entitlements` and `spctl` on the same files and compares the output.

## Layout

| Path | Contents |
|---|---|
| `framework/` | The test framework. It is a copy of the framework of the OSXCross compiler wrapper (`wrapper/unit-tests/framework/`) without its driver harness and knows nothing of codesign. |
| `harness/` | Helpers for codesign: running the program, building Mach-O files and bundles, test certificates. |
| `scripts/` | `common.sh` for `run.sh`, and Python scripts that write fixtures and check signatures independently of codesign. |
| `framework.cpp` | Tests of the framework itself. |

## Writing tests

```cpp
TEST("what is checked") {
  CHECK_EQ(util::readBE32(data), 0xfade0cc0u);
}
```

`CHECK` records a failure and continues. `REQUIRE` stops on failure, and `FAIL(text)` fails and  
stops the test. `SKIP(text)` marks a test as skipped. `CHECK_EQ` prints both values on failure.  
In a loop, `ut::Context context("row 3");` adds the row to each failure. `ut::tmpDir()` returns a  
per-test directory that is kept on failure. `EXPECT_EXIT(code, "stderr part") { ... };` runs a  
block in a child process and checks how it ends.

**Expected values.** Never copy them from the output of codesign. Use independent references:  
Python's `hashlib` and `plistlib`, `openssl` (`asn1parse`, `cms -verify`), the published test  
vectors of the standards, signatures that `ld64.lld` writes, or the format descriptions in  
Apple's sources.

**Known bugs.** Test the correct behavior and mark the test with  
`TEST_XFAIL("what is wrong", "name")`. Once the bug is fixed, the runner reports xpass and fails.
