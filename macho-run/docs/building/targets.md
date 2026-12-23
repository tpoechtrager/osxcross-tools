# Build and test the emulator

`make` builds the C++ loader, the native helpers and every runtime whose SDK is in `sdks/` (on macOS only the loader).  
The helpers need `clang` and `ld.lld` in `PATH`.  
You can override them with `CC=<path>` and `LD=<path>`.

| Command | What it builds |
|---|---|
| `make loader` | `build/loader/macho-run` and the symlinks `macho-run` and `macho-binfmt`. Clang builds it by default. Use `make CXX=g++ loader` to build with GCC. |
| `make helpers` | The four Linux helpers in `build/native-runner/`. |
| `make rt` | Missing runtimes and those whose sources or `env.sh` changed. The compiler and linker commands are also in `tmp/<variant>.log`. |
| `make rt-all` | All available runtimes. Use this after switching SDKs or compilers. |
| `make rt OPTLIBS=all` | The runtimes with the [optional libraries](../development/linking.md#optional-libraries). |
| `make rt LIBCXX=0 ZLIB=0` | The runtimes without libc++ and zlib. Both are built by default (see [Dynamic linking](../development/linking.md#dynamic-linking)) and take about 10 s per runtime longer (36% on iPhoneOS 11.4: 1:01 min without, 1:23 min with, for `armv7`, `armv7s` and `arm64`). Use `make rt-all` to add them to runtimes that already exist. |
| `make V=0` | The same as `make`, without the output of the ld64 and runtime builds and of the downloads. |
| `make clean` | Removes `build/` and keeps the downloads and tools in `tmp/`. |

On Linux with just one SDK, run the self-tests for your target directly.

```sh
EMU_RUN=macho-run EMU_ARCH=arm64 tests/selftest.sh -v
```

`make check` runs `arm64`, `arm64e`, `armv7`, `x86_64` and `i386` under Unicorn.  
On `x86_64` Linux it also runs `x86_64`
natively, on `aarch64` Linux `arm64`, `arm64_32` and `armv7` (`armv7` needs a CPU with `AArch32`, such as the RK3399).  
It builds the loader but leaves the runtimes and helpers alone.  
A target without an SDK is skipped.  
On Linux, [mode.sh](../../tests/mode.sh) checks automatic mode selection.  
[native-emulate/run.sh](../../tests/native-emulate/run.sh) tests the instruction decoder and, on `aarch64` Linux, compares emulated instructions with hardware and checks atomic memory ordering.  
On a Mac, use the [prebuilt tests](macos.md#running-on-macos).

The tests deliberately crash some programs.  
[selftest.sh](../../tests/selftest.sh) checks their exit codes
and saves the executables, compiler and linker logs, stdout and stderr in `tmp/selftest-<arch>/`
(with a `-native` suffix for native runs).  
Use `SELFTEST_OUT=<dir>` to keep runs for different platforms separate.  
To add a regression test, put the source in [tests/selftest/](../../tests/selftest/)
and add the expected status to the appropriate table in the script.
