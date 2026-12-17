# common

Code that codesign and xcodebuild share:

| Path | Contents |
|---|---|
| `plist/` | Property lists: reading XML and binary, writing XML and binary. |
| `util/bytes.*` | Byte buffers, byte order, hexadecimal text. |
| `util/text.*` | Base64, UTF-8. |
| `util/file.*` | Reading and writing files, paths, directory trees, links, modification times, modes. |
| `util/glob.*` | Shell patterns for file names. |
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

MIT, see [../LICENSE](../LICENSE).
