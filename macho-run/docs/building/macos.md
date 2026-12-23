# Running on macOS

macOS hosts are not officially supported.  
The loader builds there, but the runtimes have to be built on Linux.

On macOS, `macho-run` uses Unicorn for every program, even when the binary matches the host CPU.  
Emulation is slower than native execution.  
The loader reports the use of Unicorn on stderr unless you pass `--unicorn`.  
`--native` exits with status 2.

macOS host testing covered an Apple M1 running macOS 27.3.1.  
See [macOS host limits](../using/limits.md#macos-hosts).

## Build the loader

On the Mac, install Xcode or its Command Line Tools and put `cmake` in your `PATH`.  
If the build does not find a suitable system Unicorn, it downloads and builds its own.

```sh
make -j"$(sysctl -n hw.ncpu)" loader
```

You can also cross-build the loader on Linux with OSXCross.  
The [loader Makefile](../../src/loader/Makefile) lists the cross-build variables.  
Sign a cross-built `arm64` loader on the Mac before running it.

```sh
codesign -f -s - macho-run
```

## Run a program

You can now copy the statically linked `tmp/print` from the [Linux example](setup.md)
to the same path on the Mac and run it without an iPhoneOS SDK.

```sh
./macho-run --clean-env --env TEST=1 tmp/print hello
```

For dynamically linked programs, run `make rt` on Linux and copy `build/macho-runtime/` to the
same location on the Mac.  
On macOS, `make` skips the runtimes and native helpers.  

## Run the self-tests

To run the `arm64` self-tests, run `MACHO_RUN_LOADER=macho-run MACHO_RUN_ARCH=arm64 tests/selftest.sh` on Linux
first.  
Copy `tmp/selftest-arm64/` along with the runtime, keeping the executable bits.  
Then run this on the Mac.

```sh
MACHO_RUN_PREBUILT=1 MACHO_RUN_LOADER=macho-run MACHO_RUN_ARCH=arm64 tests/selftest.sh -v
```

`MACHO_RUN_PREBUILT=1` reuses the Mach-O binaries.  
You can ignore the SDK lookup warning in this mode.  
The script still builds a local copy of `print.c` with `cc` to compare its output.
Use `MACHO_RUN_ONLY=<regex>` to run only tests whose names match the regular expression.
