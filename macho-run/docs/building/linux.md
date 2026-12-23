# Run a first test on Linux

Start in `macho-run/`.  
For this example, put an unpacked iPhoneOS SDK with `arm64` support in `sdks/`.  
A symlink such as `sdks/iPhoneOS27.3.sdk` works too.  
An SDK archive in `sdks/` (`.tar.xz`, `.tar.gz`, `.tar.bz2`, `.tar.zst`, `.tar` or `.zip`, such as the
packages of OSXCross) works as well: `make`, `make rt` and `make check` unpack it first with
`tools/unpack-sdks.sh`, into the directory named in the archive.  
They skip an archive that is already unpacked and unpack it again when the archive changed.  
A directory or link that you put there yourself is never replaced.

You need `bash` with `wait -n`, `git`, `make`, `cmake`, `python3` and a C++14 compiler.  
Put `clang`, `clang++` and `llvm-ar` from a recent LLVM release in your `PATH`.  
Building the bundled version of `unicorn` also requires `libatomic`.

On Debian and Ubuntu, install the build dependencies with

```sh
sudo apt update
sudo apt install build-essential git cmake python3 clang llvm lld \
  libxml2-dev uuid-dev zlib1g-dev
```

The first build downloads compiler-rt, libunwind, cctools-port and libtapi into `tmp/`, and Unicorn
if the system has none (see below).  
Use a released Clang version since the build looks up the corresponding `llvmorg-<version>` tag.  
The build skips cctools-port and libtapi if `xcrun -f ld` finds ld64 with TAPI support and the
architecture, as in OSXCross with the `stable` or `latest` flavor. lld does not work.  
Set `LD64=<path>` to use a particular ld64.

If `pkg-config` finds Unicorn 2.1 or newer (for example `pacman -S unicorn` or
`brew install unicorn`), the loader takes its headers and does not build its own.  
It loads
`libunicorn.so.2` (`libunicorn.2.dylib` on macOS) with `dlopen` when it first needs Unicorn.  
Native execution never loads it, so a host without Unicorn can run compatible programs.  
If the library is missing, the loader prints an error.  
Set `EMU_UNICORN_LIB=<path>` to load a library from another location.  
`make UNICORN_DLOPEN=0 loader` links the system library at build time instead.  
Without a system Unicorn, the build compiles Unicorn 2.1.4 and links it statically.  
`make UNICORN_SYSTEM=0 loader` builds 2.1.4 even with a system Unicorn.

```sh
make -j"$(getconf _NPROCESSORS_ONLN)" loader
export EMU_ARCH=arm64
src/macho-runtime/build.sh

tests/clang-ref -O2 -c tests/selftest/print.c -o tmp/print.o
tests/link-static -o tmp/print tmp/print.o
./macho-run --clean-env --env TEST=1 tmp/print hello
```

On an `x86_64` host, the `arm64` example uses Unicorn and reports the reason on stderr.  
The first line should read `argc=2 argv1=hello env=TEST=1`.  
The last line, `atexit`, comes from
a handler that [print.c](../../tests/selftest/print.c) registers before it calls `printf`.

To try your own test case, replace `tests/selftest/print.c` with your source file.  
To test GCC, replace
the compile command with your cross-compiler's `-c` command and keep the link step the same.  
`tests/link-static` adds the startup code, `libc.a` and compiler-rt's builtins.  
To test GCC's builtins as well, pass `--helpers=/path/to/libgcc.a` to `tests/link-static`.

If you already have a Mach-O executable, run `./macho-run ./program [args...]`.  
The loader reads the architecture from the executable.  
`EMU_ARCH` and `EMU_PLATFORM` tell the build and test scripts what to compile.

On 32-bit x86 hosts, system Unicorn 2.1.4 gives incorrect results for some vector instructions.  
Build the patched copy with `make UNICORN_SYSTEM=0 loader` on those hosts.
