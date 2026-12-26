# Running on macOS

macOS hosts are not officially supported.  
The loader builds there, but the runtimes have to be built on Linux.

On macOS, `macho-run` uses Unicorn for every program, even when the binary matches the host CPU.  
Emulation is slower than native execution.

It has been tested on an Apple M1 with macOS 27.3.1.

- [Build the loader](#build-the-loader)
- [Run a program](#run-a-program)
- [Run the self-tests](#run-the-self-tests)
- [Limits](#limits)

## Build the loader

You need Xcode or its Command Line Tools, and `cmake`.  
If Unicorn is not installed, the build downloads and builds it.

```sh
make -j"$(sysctl -n hw.ncpu)" loader
```

You can also build the loader on Linux with OSXCross.  
The [Makefile of the loader](../../src/loader/Makefile) lists the variables for this.  
An `arm64` loader built this way has to be signed on the Mac:

```sh
codesign -f -s - macho-run
```

## Run a program

Run `make rt` on Linux and copy `build/macho-runtime/` to the same location on the Mac.  
Then run the program:

```sh
./macho-run --unicorn ./program
```

Without `--unicorn`, `macho-run` prints a message that it uses Unicorn.

## Run the self-tests

Build the tests on Linux first:

```sh
MACHO_RUN_LOADER=macho-run MACHO_RUN_ARCH=arm64 tests/selftest.sh
```

Copy `tmp/selftest-arm64/` and the runtimes to the Mac, then run them there:

```sh
MACHO_RUN_PREBUILT=1 MACHO_RUN_LOADER=macho-run MACHO_RUN_ARCH=arm64 tests/selftest.sh -v
```

You can ignore the warning about the missing SDK.  
`MACHO_RUN_ONLY=<regex>` runs only the tests whose names match.

## Limits

These features do not work:

- pseudo-terminals, terminal settings and extended attributes
- watching files and directories for changes with `kqueue` (`EVFILT_VNODE`)

Queries about processes and the system, such as `task_info` and `sysctl`, are incomplete.  
Tests that expect users in `/etc/passwd` fail.
