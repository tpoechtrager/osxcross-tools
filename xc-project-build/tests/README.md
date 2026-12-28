# Tests

The tests need a C++ compiler, GNU make and Python 3.

## Running the tests

`run.sh` builds `xc-project-build` and the tests in `tests/obj/` and runs all tests:

```sh
tests/run.sh
tests/run.sh settings           # all tests with "settings" in the name
tests/run.sh settings/xcconfig: # all tests in tests/settings/xcconfig.cpp
tests/run.sh --verbose -j1 plist  # one at a time, and list each test that passes
```

`run.sh --help` lists all options and variables. Test files follow the layout of `src/`:  
`tests/settings/xcconfig.cpp` tests `src/settings/xcconfig.cpp`.  
Tests that run the `xc-project-build` program are in `tests/program/`.  
The tests of the code in `../../common/` run with `make -C ../../common check`.

On failure, the runner writes the failures to `tests/obj/unit-tests-failures.log` and keeps the  
temporary directory of the test.

## The sandbox for Package.swift

`tests/scripts/manifest-sandbox.py` checks it with a real Swift toolchain. The package in  
`tests/scripts/hostile-manifest/` tries to read and write files, to connect to local listeners and more.  
Each attempt must work without the sandbox and fail in it. The script needs no network:

```sh
make
tests/scripts/manifest-sandbox.py /path/to/osxcross/target/bin  # the directory with xcrun
```

## Comparison with Apple's xcodebuild

The output of Apple's xcodebuild is measured on a Mac for the test projects and kept outside of  
the repository (`_scratch/xcodebuild/oracle/` next to the checkouts, with `projects/` and  
`apple/`). `tests/scripts/oracle-compare.py` runs `xc-project-build` with the same arguments  
and compares `-list` line by line and `-showBuildSettings` setting by setting, with the paths of the  
Mac replaced. It also compares the steps of `-dry-run` with the steps of Apple's `-verbose build`  
log (`build.txt`): kind, title and every argument of the compile, link and signing commands, and  
the order of compiling, linking and signing. The steps and arguments that `xc-project-build`  
does not have on purpose are listed with their reasons at the top of the script.  
Finally it runs the command line cases of `apple/_cli` (exit codes and error messages):

```sh
make
tests/scripts/oracle-compare.py                 # all measured projects
tests/scripts/oracle-compare.py --verbose tool  # also list the settings that only Apple's has
tests/scripts/oracle-compare.py --no-plan tool  # without the build plan
```

It needs the `xcrun` of OSXCross in `PATH` to find the SDK. It fails if a setting differs or if  
`xc-project-build` prints a setting that Apple's does not. If Apple's xcodebuild used an SDK  
that this host does not have (the iPhoneOS SDK), the settings that come from that SDK are skipped.

With `--build`, the script also builds each project with OSXCross in a temporary directory, with  
the arguments of Apple's build log, and compares the result with Apple's products: the exit code,  
the files, directories and links of the build directory (`tree.txt`), the load commands of the  
Mach-O files (`otool.txt`), the Info.plist files (`plists.txt`) and the signatures  
(`codesign.txt`), the header maps (`hmaps/`) and the `.LinkFileList` files (`resp/`). A second build must run the same steps as Apple's  
second build. Then it touches a source, builds again and lists the steps that ran. The  
scheme build of `build-scheme.txt` is compared with `tree-scheme.txt`. Builds that a tool of  
OSXCross cannot reproduce, and projects that need tools of Xcode, are listed with the reason in the  
script (`BUILD_WORKAROUNDS`, `PLAN_SKIPPED_PROJECTS`).

```sh
CODESIGN=/path/to/osxcross-codesign tests/scripts/oracle-compare.py --build tool
tests/scripts/oracle-compare.py --build --sdk /path/to/MacOSX26.4.sdk app
```

The signatures are read with the codesign of `CODESIGN`. Without `--sdk`, each project is built  
with the SDK of OSXCross for the platform of the SDK in Apple's build log: the same version if  
there is one, otherwise the nearest. SDKs without the headers of Foundation are left out, since the  
projects in Objective-C need them.

## Generated projects

`tests/scripts/compare-generated.py` writes projects with random contents, copies them to a Mac with  
`ssh` and `rsync`, runs Apple's `xcodebuild` there and compares the results. A seed always gives the  
same case. The script is for finding differences and is not part of `make check`; each rule that it  
found has a small test with Apple's result.

```sh
tests/scripts/compare-generated.py --host mac settings 0 1000    # seeds 0 to 999
tests/scripts/compare-generated.py --host mac build --variant ios 0 200
tests/scripts/compare-generated.py --host mac build --single tool  # each value of each setting
tests/scripts/compare-generated.py --host mac build --reduce 5 0 200  # shrink the first 5
tests/scripts/compare-generated.py --only-compare build 0 200    # with the last output of the Mac
```

| Phase | What it compares |
|---|---|
| `settings` | The expansion, conditions and precedence of settings (`-showBuildSettings`). |
| `build` | The steps and arguments of Apple's build log with those of `-dry-run`. |
| `info-plist` | The products of targets with random Info.plist files and `INFOPLIST_KEY_` settings. |
| `resources` | The products of targets with resources, copy phases, headers and embedded products. |

`--developer-dir` selects the Xcode on the Mac. The last two phases build with OSXCross, so its  
`xcrun` must be in `PATH`; `--codesign` names the directory of `codesign`. For `settings`, the SDKs of  
both sides should have the same version, since conditions such as `[sdk=macosx26.5]` depend on it.

## Layout

The test framework is in [`../../test-framework/`](../../test-framework/), shared with the other  
tools of the repository.

| Path | Contents |
|---|---|
| `harness/` | Helpers for `xc-project-build`, such as running the program. The Python helper is `common/tests/harness/python.*`. |
| `scripts/` | `common.sh` for `run.sh`, Python scripts that write the test data, `oracle-compare.py`, and `compare-generated.py` with `generated/`. |
| `projects/` | Test projects, written by hand. Of `sync-folders` and `sync-types` only the project files and the read `Info.plist` files are here; `scripts/write-test-project.sh <name> <directory>` writes a whole project, as the tests do, also for a comparison with Xcode. |

## Fuzzing

`../fuzz/` has libFuzzer targets for the parsers: `project.pbxproj` (`project`), schemes  
(`scheme`), workspaces (`workspace`), xcconfig files (`xcconfig`), the expansion of build settings  
(`expand`) and the command line (`options`). The reader of the OpenStep text format (`openstep`),  
the one of XML and binary property lists (`plist`) and the XML reader (`xml`) are targets of  
`../../common/fuzz/`; `make -C fuzz corpus` also writes the project files, property lists, schemes  
and workspaces of `tests/projects/` into `fuzz/obj/corpus/for-common/` as seeds for them. The targets need a Clang with libFuzzer and are not  
part of the normal build:

```sh
make fuzz              # fuzz/obj/fuzz-<target>, with ASan and UBSan
make -C fuzz corpus    # start corpus from tests/projects/ in fuzz/obj/corpus/
fuzz/obj/fuzz-expand -max_total_time=300 fuzz/obj/corpus/expand
```

A crash or hang that the fuzzer finds becomes a regular test in `tests/`.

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

**Expected values.** Never copy them from the output of `xc-project-build` itself. Use what Apple's  
`xcodebuild` prints for the same project, or the formats as Apple documents them.

**Known bugs.** Test the correct behavior and mark the test with  
`TEST_XFAIL("what is wrong", "name")`. Once the bug is fixed, the runner reports xpass and fails.

To compare resource processing with Apple's `xcodebuild`, run the resource cases on a Mac.

```sh
tests/scripts/compare-generated.py --host mac resources --cases FILE
```

`FILE` lists the cases to run, one per line.
