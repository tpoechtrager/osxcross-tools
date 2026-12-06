# Tests

The tests need a C++ compiler, GNU make and Python 3.

## Running the tests

`run.sh` builds xcodebuild and the tests in `tests/obj/` and runs all tests:

```sh
tests/run.sh
tests/run.sh settings           # all tests with "settings" in the name
tests/run.sh util/text:         # all tests in tests/util/text.cpp
tests/run.sh --verbose -j1 plist  # one at a time, and list each test that passes
```

`run.sh --help` lists all options and variables. Test files follow the layout of `src/`:  
`tests/util/text.cpp` tests `src/util/text.cpp`. Tests that run the `xcodebuild` program are in  
`tests/program/`.

On failure, the runner writes the failures to `tests/obj/unit-tests-failures.log` and keeps the  
temporary directory of the test.

## Comparison with Apple's xcodebuild

The output of Apple's xcodebuild is measured on a Mac for the test projects and kept outside of  
the repository (`_scratch/xcodebuild/oracle/` next to the checkouts, with `projects/` and  
`apple/`). `tests/scripts/oracle-compare.py` runs this xcodebuild with the same arguments and  
compares `-list` line by line and `-showBuildSettings` setting by setting, with the paths of the  
Mac replaced. It also compares the steps of `-dry-run` with the steps of Apple's `-verbose build`  
log (`build.txt`): kind, title and every argument of the compile, link and signing commands, and  
the order of compiling, linking and signing. The steps and arguments that this xcodebuild does not  
have on purpose are listed with their reasons at the top of the script. Finally it runs the command  
line cases of `apple/_cli` (exit codes and error messages):

```sh
make
tests/scripts/oracle-compare.py                 # all measured projects
tests/scripts/oracle-compare.py --verbose tool  # also list the settings that only Apple's has
tests/scripts/oracle-compare.py --no-plan tool  # without the build plan
```

It needs the `xcrun` of OSXCross in `PATH` to find the SDK. It fails if a setting differs or if  
this xcodebuild prints a setting that Apple's does not. If Apple's xcodebuild used an SDK that this  
host does not have (the iPhoneOS SDK), the settings that come from that SDK are skipped.

With `--build`, the script also builds each project with OSXCross in a temporary directory, with  
the arguments of Apple's build log, and compares the result with Apple's products: the exit code,  
the files, directories and links of the build directory (`tree.txt`), the load commands of the  
Mach-O files (`otool.txt`), the Info.plist files (`plists.txt`) and the signatures  
(`codesign.txt`) and the header maps (`hmaps/`). A second build must not run a step that Apple's  
second build did not run. Then it touches a source, builds again and lists the steps that ran. The  
scheme build of `build-scheme.txt` is compared with `tree-scheme.txt`. Builds that a tool of  
OSXCross cannot reproduce, and projects that need tools of Xcode, are listed with the reason in the  
script (`BUILD_WORKAROUNDS`, `PLAN_SKIPPED_PROJECTS`).

```sh
CODESIGN=/path/to/osxcross-codesign tests/scripts/oracle-compare.py --build tool
tests/scripts/oracle-compare.py --build --sdk /path/to/MacOSX26.4.sdk app
```

The signatures are read with the codesign of `CODESIGN`. Projects in Objective-C need an SDK with  
the headers of Foundation and AppKit (`--sdk`); the SDK of OSXCross can be one without them.

## Layout

| Path | Contents |
|---|---|
| `framework/` | The test framework. It is a copy of the framework of the OSXCross compiler wrapper (`wrapper/unit-tests/framework/`) without its driver harness and knows nothing of xcodebuild. |
| `harness/` | Helpers for xcodebuild, such as running the program. |
| `scripts/` | `common.sh` for `run.sh`, Python scripts that write the test data, and `oracle-compare.py`. |
| `projects/` | Test projects, written by hand. |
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

**Expected values.** Never copy them from the output of xcodebuild itself. Use what Apple's  
`xcodebuild` prints for the same project, or the formats as Apple documents them.

**Known bugs.** Test the correct behavior and mark the test with  
`TEST_XFAIL("what is wrong", "name")`. Once the bug is fixed, the runner reports xpass and fails.
