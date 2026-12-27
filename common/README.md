# common

This directory contains the code that the tools share, such as readers for archives and cryptographic functions.  
This page and the guides are for developers. All tools use this code except `macho-run`.

## Contents

- [Libraries](#libraries)
- [Using the libraries](#using-the-libraries)
- [Adding shared code](#adding-shared-code)
- [Running the tests](#running-the-tests)
- [Documentation](#documentation)
- [License](#license)

## Libraries

There are six static libraries, one for each module:

| Module | Contents | Depends on |
|---|---|---|
| [base](base/) | Operating system functions, property lists, JSON, XML, Mach-O files and helpers | |
| [crypto](crypto/) | Hashes, signatures and certificates | `base` |
| [tls](tls/) | TLS for `https`, with OpenSSL, LibreSSL or Mbed TLS | `base` |
| [codesign](codesign/) | Apple's code signatures and code requirements | `crypto`, `base` |
| [formats](formats/) | Archives, disk images, compression and extraction | `crypto`, `base` |
| [resources](formats/resources/) | String catalogs, asset catalogs and app icons | `base` |

[Modules](docs/modules.md) lists the headers of each module.

## Using the libraries

The Makefile of a tool includes [library.mk](library.mk) and links the libraries:

```make
COMMON := $(abspath ../common)
COMMON_MODULES = formats
COMMON_LIB_CXXFLAGS = $(CXXFLAGS)
include $(COMMON)/library.mk

program: $(OBJS) $(COMMON_LIBS)
	$(CXX) -o $@ $(OBJS) $(COMMON_LIBS) $(COMMON_LIB_LIBS) $(PLATFORM_LIBS)
```

- `COMMON_MODULES` names the modules. Their dependencies are added automatically. The default is `base`.
- `COMMON_LIB_CXXFLAGS` are the flags that the libraries are compiled with.
- `COMMON_LIBS` must come after your own objects, and before the system libraries.

Pass the root of the repository to the compiler with `-I`. Then include headers with their full path:

```cpp
#include "common/base/plist/plist.h"
```

## Adding shared code

1. Check in [Modules](docs/modules.md) whether the function already exists.
2. Add the source file to its module and to [sources.mk](sources.mk).
3. Add tests in `tests/<module>/`.

The [coding style](../CODING_STYLE.md#layers-and-includes) says which module can include which headers.  
[check_coding_style.sh](check_coding_style.sh) checks this.

Options and output belong into the tool.  
For example, the reader of an archive is in `formats/archive/`, but `ls` is in `xc-unpack`.

## Running the tests

Run these commands from the root of the repository:

```sh
common/tests/run.sh plist    # the library tests with plist in their name
make -C common check         # all tests of the libraries
make check                   # these tests and those of the tools
```

## Documentation

| Guide | Covers |
|---|---|
| [docs/modules.md](docs/modules.md) | Directories and headers of each module. |
| [docs/building.md](docs/building.md) | Build of the libraries, and variables for OpenSSL, Mbed TLS and compression. |
| [docs/platform.md](docs/platform.md) | Files, processes and threads on POSIX systems and Windows. |
| [docs/ordered-pool.md](docs/ordered-pool.md) | Running jobs in parallel and getting the results in order. |
| [docs/testing.md](docs/testing.md) | Tests, coverage and incremental builds. |
| [fuzz/README.md](fuzz/README.md) | Fuzz targets. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
