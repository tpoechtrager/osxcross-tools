# Tests

The tests need a C++ compiler, GNU make and Python 3. `openssl` (the command line tool) and a Clang  
with `ld64.lld` are optional: tests that need them are skipped without them.

## Running the tests

`run.sh` builds codesign and the tests in `tests/obj/` and runs all tests:

```sh
tests/run.sh
tests/run.sh sign                # all tests with "sign" in the name
tests/run.sh sign/macho:        # all tests in tests/sign/macho.cpp
tests/run.sh --verbose -j1 bundle  # one at a time, and list each test that passes
```

`run.sh --help` lists all options and variables. Test files follow the layout of `src/`:  
`tests/sign/macho.cpp` tests `src/sign/macho.cpp`. Tests that run the `codesign` program are in  
`tests/program/`. The tests of the code in `../../common/` run with  
`make -C ../../common check`; they include those of the signature format  
(`blob`, `signature` and `requirements` in `common/tests/codesign/`).

On failure, the runner writes the failures to `tests/obj/unit-tests-failures.log` and keeps the  
temporary directory of the test.

## Comparison with Apple's codesign

A Mac compares this codesign with Apple's in three steps:

```sh
tests/scripts/macos-check.sh prepare /tmp/cmp     # Linux
tests/scripts/macos-check.sh check /tmp/cmp       # macOS, after copying /tmp/cmp
tests/scripts/macos-check.sh compare /tmp/cmp     # Linux, after copying it back
```

`prepare` links programs, libraries, universal files and bundles with `ld64.lld`, writes synthetic
disk images and signs about 120 cases with this codesign: every platform, `-o`, `-i`, `--prefix`,
`-r`, entitlements, the digest algorithms, signing again, `--preserve-metadata`,
`--remove-signature` and `--deep`. The cases `cert-*` sign iOS and macOS apps with provisioning
profiles and programs with the identities of `scripts/mkpki.sh` (development, distribution, iPhone
distribution, Developer ID), nested code first as Xcode does. `CODESIGN_TEST_IOS_CC` (a compiler
for iOS with an SDK, such as `arm64-apple-ios-clang` of OSXCross) builds the programs of these
apps.

`check` makes disk images with `hdiutil` in the UDIF formats UDZO, UDBZ, ULFO, ULMO and UDRO and
an encrypted image for the cases `hd-*` and `cert-hd-*`, signs all cases with Apple's codesign, compares the files byte by
byte and verifies ours with `codesign -v --strict --deep`. For the cases `cert-*`, it imports the
test identities into a temporary keychain and puts it into the user's keychain search list while it
signs, then restores the list and deletes the keychain. `compare` runs this codesign `-d`, `-r-`,
`--entitlements` and `-v` on the files that Apple signed and compares the output with Apple's. It
also signs the cases `cert-*` again with the signing times of Apple's files (except `cert-ts-*`,
whose time-stamps come from Apple's service), and the cases of the
images of `hdiutil`, and compares them byte by byte. Use `tar` to copy the directory, so that
symbolic links stay. The script lists the cases in which the result of Apple's codesign on macOS
26.0 is expected to differ, with the reason.

The space of ad-hoc signatures follows macOS 27.3, so on macOS 26 the ad-hoc cases differ in it.
On 27.3, the list does not cover the
[differences from macOS 27.3](../docs/development.md#comparison-with-apples-codesign).

`prepare-real` replaces `prepare` with code that Apple signed, such as apps, frameworks, plug-ins  
and Mach-O files copied from Xcode. Put them into one directory; they stay on your machines and  
are never committed. `check` and `compare` then run as above.

```sh
tests/scripts/macos-check.sh prepare-real /tmp/real ~/bundles   # Linux
```

Each entry is signed again four times: ad hoc and with the Developer ID identity of  
`scripts/mkpki.sh`, each with and without `--deep`, all with `--timestamp=none`. `check` and  
`compare` also run `-d`, `-r-`, `--entitlements` and `-v` of both tools on the copies with the  
signatures of Apple and compare the output. Spaces in names become `_`, and each case is named  
after its kind (`real-deep-<name>`), so a bundle that has no `CFBundleExecutable` and relies on  
its name loses its executable in both tools. With `--deep`, nested code can get other signing  
times than the bundle, so the cases `cert-real-deep-*` can differ in those bytes. `compare` does  
not sign a case again if Apple's file has no single signing time, for example an object file,  
which Apple's codesign signs in extended attributes.

## Layout

The test framework is in [`../../test-framework/`](../../test-framework/), shared with the other  
tools of the repository.

| Path | Contents |
|---|---|
| `harness/` | Helpers for codesign: running the program, building Mach-O files and bundles, test certificates. |
| `scripts/` | `common.sh` for `run.sh`, Python scripts that write fixtures and check signatures independently of codesign, `mkpki.sh` (a test PKI with Apple's kinds of developer certificates), `common/tests/scripts/mkprofile.py` (provisioning profiles signed with it) and `tsa.py` (a time-stamp authority with `openssl ts`, also as a local HTTP service). |

## Fuzzing

`../fuzz/` has libFuzzer targets for what codesign does with untrusted bytes: the output of  
entitlements and the executable segment flags (`entitlements`), the display, certificates and  
verification of embedded signatures (`superblob`), the spelling of flags (`codedirectory`),  
verification and signing of Mach-O files (`machosigning`), disk images (`dmg`) and CodeResources  
(`resources`). The parsers are targets of `../../common/fuzz/`: DER (`der`), certificates and keys  
(`x509`), PKCS#12 (`pkcs12`), CMS and time-stamp responses (`cms`), requirements (`requirements`),  
regular expressions (`regex`), time-stamp URLs (`http`), indexed blobs (`blob`), the formats of the  
signature such as embedded signatures, CodeDirectories and entitlements (`signature`) and Mach-O  
files with the edits that make room for a signature (`macho`). The targets need a Clang with  
libFuzzer and are not part of the normal build:

```sh
make fuzz              # fuzz/obj/fuzz-<target>, with ASan and UBSan
make -C fuzz corpus    # start corpus from the test fixtures in fuzz/obj/corpus/
fuzz/obj/fuzz-machosigning -timeout=10 -rss_limit_mb=2048 -max_total_time=300 fuzz/obj/corpus/machosigning
```

`make -C fuzz corpus` needs Python 3 and the `openssl` tool, and builds the test version of codesign  
for the signed files. It also writes the signed files and the pieces of their signatures into  
`fuzz/obj/corpus/for-common/<target>/`, as more seeds for the targets of the same name in  
`common/fuzz`. The response parser of the HTTP client has no entry point without a socket and is  
not a target. A crash, hang or sanitizer report that the fuzzer finds becomes a regular test in  
`tests/`.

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
