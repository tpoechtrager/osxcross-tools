# common

Code that codesign and xcodebuild share:

| Path | Contents |
|---|---|
| `plist/` | Property lists: reading XML and binary, writing XML and binary. |
| `util/bytes.*` | Byte buffers, byte order, hexadecimal text. |
| `util/sha.*` | SHA-1, SHA-256 and SHA-384. |
| `util/text.*` | Base64, UTF-8. |
| `util/file.*` | Reading and writing files, paths, directory trees, links, modification times, modes. |
| `util/glob.*` | Shell patterns for file names. |
| `util/ordered-pool.*` | A thread pool with a bounded queue that returns the results in the order of the jobs (needs `THREAD_SRCS`). |
| `tools/shasum.cpp` | `shasum [-a 1\|256\|384] <file>...`: prints digests like `sha256sum`. Built with `tools/shasum.mk` by `xc-sdk-gen/third_party/fetch.sh` when the machine has no checksum tool. |
| `platform/` | The interface to the operating system (`platform.h`) and its implementations for POSIX systems (`posix/`) and Windows (`win32/`). |

The namespaces are `plist`, `platform` and `util`. The tools include the headers as `"common/plist/plist.h"`  
with the root of the repository in the include path, and compile the sources listed in  
`sources.mk` into their own `obj/common/`. There is no library. A tool that needs a new function  
adds it here, so that both tools keep one copy.

## Platform

Code in the tools does not call POSIX or Windows functions for files, the environment, the
terminal or network connections. It calls `platform/platform.h`, which has one implementation for
each system. `sources.mk` chooses it with `PLATFORM=posix|win32`; the default is `win32` if
`$(CXX) -dumpmachine` names MinGW, else `posix`. Paths inside the tools use `/` on every system;
`platform::normalizePath()` converts a path from the command line or the environment.

`FileReader` reads a file at an offset (`pread()`, or `ReadFile()` with an offset on Windows) and may be
used by several threads at once; it works for files above 4 GiB. `FileWriter` writes a file from start
to end and reports errors that only show when the file is closed.

`Thread`, `Mutex`, `MutexLock`, `Condition`, `getCpuCount()` and `sleepMilliseconds()` use pthreads or the Win32
API (`CreateThread`, `SRWLOCK`, `CONDITION_VARIABLE`), not `std::thread`, which older MinGW versions lack with the
`win32` thread model. They are not in `COMMON_SRCS`: a tool that uses them adds `THREAD_SRCS` to its sources and
`THREAD_FLAGS` (`-pthread` on POSIX systems) to its compiler and linker flags.

## Ordered pool

`util::OrderedPool` runs jobs on worker threads and hands them back in the order of submission. A
producer thread calls `submit()` with an `OrderedJob`, a consumer thread calls `take()`. The pool holds at
most `capacity` jobs, counted from `submit()` to `take()`, so `submit()` blocks when the consumer is slow
and the memory of the results stays bounded. `close()` ends the input; `take()` returns the jobs that are
left and then a null pointer. `abort()` wakes both sides after an error. The producer and the consumer
must be different threads.

## Tests

```sh
make -C common check
```

builds the tests in `common/obj/` and runs them. `V=1` prints the whole compiler commands, and  
`CXX`, `SANITIZE`, `OPTIMIZE` and `COVERAGE=1` work as in `codesign/tests/Makefile`.  
`./check_coding_style.sh` checks the sources and the tests against the  
[coding style of the tools](../codesign/CODING_STYLE.md).

The tests use the [test framework](../test-framework/). The plist tests use Python 3 for the  
test data and as a reference (`plistlib`); `make` fails without it (`PYTHON=<path>`).

## License

GPL-2.0-only, with an exception that allows linking with OpenSSL and LibreSSL; see  
[COPYING](COPYING).
