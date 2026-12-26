# common

Six tools share four static libraries.  
Each tool builds the modules it needs with its own compiler flags.  
`macho-run` builds independently.

## Contents

- [Libraries](#libraries)
- [Using the libraries](#using-the-libraries)
- [Adding shared code](#adding-shared-code)
- [Running the tests](#running-the-tests)
- [Documentation](#documentation)
- [License](#license)

## Libraries

| Module | Provides | Depends on |
|---|---|---|
| [base](base/) | Platform APIs, property lists, JSON, XML, Mach-O and utilities | |
| [crypto](crypto/) | Cryptographic operations and certificate handling | `base` |
| [codesign](codesign/) | Code signatures and requirements | `crypto`, `base` |
| [formats](formats/) | Archives, disk images, compression and extraction | `crypto`, `base` |

## Using the libraries

Set `COMMON` to the absolute path of this directory in your Makefile.  
Select the modules you use before including [library.mk](library.mk).  
It adds their dependencies automatically.  
Add the repository root to the include path for headers such as `"common/base/plist/plist.h"`.

```make
COMMON_MODULES = formats
COMMON_LIB_CXXFLAGS = $(CXXFLAGS)
include $(COMMON)/library.mk
program: $(OBJS) $(COMMON_LIBS)
	$(CXX) -o $@ $(OBJS) $(COMMON_LIBS) $(COMMON_LIB_LIBS) $(PLATFORM_LIBS)
```

Link your objects first, then `$(COMMON_LIBS)` and the system libraries.  
If you only need `base`, you can omit `COMMON_MODULES`.

## Adding shared code

Check the [module directory](docs/modules.md) for an existing implementation.  
Keep command-line handling in the tool.  
For example, an archive reader belongs in `formats/archive/`, while the
decision to list or extract its entries belongs in `xc-unpack`.

Register new source files in [sources.mk](sources.mk) and add tests under `tests/<module>/`.  
Follow the [include rules](../CODING_STYLE.md#layers-and-includes) when adding dependencies.

## Running the tests

From the repository root, run the library tests first, then check all the tools that use them.

```sh
common/tests/run.sh plist     # the library tests whose names contain "plist"
make -C common check          # all library tests
make check
```

## Documentation

| Guide | Covers |
|---|---|
| [docs/modules.md](docs/modules.md) | Source directories, public headers and dependencies. |
| [docs/building.md](docs/building.md) | Library builds, precompiled headers, crypto and compression options. |
| [docs/platform.md](docs/platform.md) | File access, processes and operating system differences. |
| [docs/ordered-pool.md](docs/ordered-pool.md) | Parallel work with ordered output. |
| [docs/testing.md](docs/testing.md) | Test fixtures, coverage and fuzzing. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
