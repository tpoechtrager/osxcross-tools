# Testing GCC

You can run GCC's own test suites with `macho-run` and compare the results with Clang.  
This is how our [GCC fork](https://github.com/tpoechtrager/gcc-apple-platforms) is tested.

- [Before you start](#before-you-start)
- [C torture tests](#c-torture-tests)
- [DejaGnu tests](#dejagnu-tests)
- [Mixing GCC and Clang](#mixing-gcc-and-clang)
- [libgcc](#libgcc)
- [When a test fails](#when-a-test-fails)

## Before you start

Build `macho-run` and the runtime for the architecture that you want to test.  
The scripts read these variables:

| Variable | Meaning |
|---|---|
| `G=<dir>` | the GCC sources, which contain the tests |
| `GB=<dir>` | the `gcc` directory in the build directory of GCC. Only for [mixed tests](#mixing-gcc-and-clang) and [libgcc](#libgcc) |
| `MACHO_RUN_ARCH=<arch>` | the architecture to test |
| `MACHO_RUN_PLATFORM=<platform>` | the platform for `arm64` and `x86_64`, for example `macos` |

The programs run under Unicorn, so the results do not depend on the host CPU.

## C torture tests

These small C programs check that the compiler generates correct code.  
[run-torture.py](../../tests/run-torture.py) runs them without DejaGnu, first with Clang and then with GCC:

```sh
export G=/path/to/gcc-sources
export MACHO_RUN_ARCH=x86_64 MACHO_RUN_PLATFORM=macos

tests/run-torture.py run -o clang.txt
tests/run-torture.py run --preset gcc -o gcc.txt \
  --cc "x86_64-apple-darwinXX-gcc -mmacosx-version-min=12.0"
```

Each line of a result file has a status and the name of the test:

| Status | Meaning |
|---|---|
| `PASS` | The program ran and returned 0. |
| `FAIL` | The program ran but failed. |
| `NOCOMPILE`, `NOLINK` | Compiling or linking failed. |
| `UNSUPPORTED` | The test does not apply to this architecture. |

`compare` lists the tests whose status differs:

```sh
tests/run-torture.py compare clang.txt gcc.txt
```

Use `--filter 'execute/2000*'` to run only some of the tests, and `--flags -O3` for another optimization level.

## DejaGnu tests

[run-dejagnu.sh](../../tests/run-dejagnu.sh) runs GCC's DejaGnu tests without `make check`.  
You need `runtest` from DejaGnu. This example tests `arm64_32`:

```sh
G=/path/to/gcc-sources \
MACHO_RUN_ARCH=arm64_32 MACHO_RUN_VERSION_MIN=10.2 \
GCC_UNDER_TEST="arm64_32-apple-darwinXX-gcc -mwatchos-version-min=10.2 -isysroot $PWD/sdks/WatchOSXX.sdk" \
MACHO_RUN_HELPERS="/path/to/libgcc.a /path/to/libemutls_w.a" \
  tests/run-dejagnu.sh -o "$PWD/tmp/dejagnu" execute.exp
```

- `GCC_UNDER_TEST` is the compiler with its options.
- `MACHO_RUN_HELPERS` contains the libraries of GCC that the programs are linked with.
- `'execute.exp=2000*'` runs only the tests whose names match.

The results are in `gcc.sum` and `gcc.log` in the output directory.  
[run-dejagnu-cxx.sh](../../tests/run-dejagnu-cxx.sh) does the same for C++. It uses the GCC in the build directory `GB`.

## Mixing GCC and Clang

Code from GCC has to work together with code from Clang, for example with a library built by Xcode.  
These tests compile the caller with one compiler and the called function with the other.  
They cover 32-bit `ARM`.

| Script | Tests |
|---|---|
| [abi/run-abi.sh](../../tests/abi/run-abi.sh) | arguments, return values and registers in C |
| [abi/run-layout.sh](../../tests/abi/run-layout.sh) | size, alignment and layout of types |
| [abi-cxx/run-abi-cxx.sh](../../tests/abi-cxx/run-abi-cxx.sh) | C++, including exceptions |

```sh
MACHO_RUN_ARCH=armv7 GB=/path/to/gcc-build/gcc tests/abi/run-abi.sh
```

## libgcc

libgcc contains helper functions, for example for 64-bit division on 32-bit `ARM`. Clang uses compiler-rt instead.  
[run-helpers-test.sh](../../tests/libgcc/run-helpers-test.sh) calls the functions of both and compares the results.

## When a test fails

| What you see | Look at |
|---|---|
| It fails with GCC and with Clang. | the runtime of `macho-run`, or what the test expects from the system |
| It fails with GCC only. | Link with compiler-rt instead of libgcc. If the test then passes, the error is in libgcc, otherwise probably in the generated code. |
| It only fails if GCC and Clang are mixed. | the calling convention or the layout of a type |

See [Debugging](../using/debugging.md) for how to examine a single program.
