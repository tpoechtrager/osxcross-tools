# Release packages

The release packages contain `macho-run` with Unicorn and the runtimes for macOS programs.  
They run on Linux without further dependencies. Only the [libLTO bridge](#contents) needs libraries of the system.

- [Installing a package](#installing-a-package)
- [Contents](#contents)
- [Linux kernel](#linux-kernel)
- [Building the packages](#building-the-packages)

## Installing a package

There are packages for `x86_64`, `i386`, `arm64` and `armv7` Linux. Install one of the two formats:

```sh
sudo dpkg -i macho-run-<version>-linux-x86_64.deb
```

```sh
sudo tar -xJf macho-run-<version>-linux-x86_64.tar.xz -C /opt
```

Both install to `/opt/macho-run`.  
The Debian package also creates `/usr/bin/macho-run`. With the archive, run `/opt/macho-run/macho-run`.

## Contents

| Programs for | Included libraries |
|---|---|
| macOS `x86_64` and `arm64` | all [optional libraries](../development/runtime/dylibs.md#optional-libraries) and [Foundation](../development/runtime/frameworks.md#foundation) |
| macOS `arm64e` | all optional libraries except `ffi`, no Foundation |
| macOS `i386` | only `iconv` |

To run programs for other platforms, [build `macho-run`](setup.md) with the matching SDK.  
A package cannot build runtimes. It says which one it does not contain.

The packages also contain the [libLTO bridge](../using/xcode-tools.md#link-time-optimization-with-xcodes-ld-and-a-non-xcode-clang) in  
`/opt/macho-run/build/lto-bridge/`. It uses the `libLTO.so` of the system and needs glibc 2.38 or later (Debian 13,  
Ubuntu 24.04). For an older system, build it there with `make lto-bridge`.

An archive is about 14 MB in size, and 60 MB when unpacked.  
The file `SOURCES` lists where the sources come from, and `licenses/` contains the licenses.

The packages look up host names only in `/etc/hosts` and with DNS.

## Linux kernel

| Mode | Oldest kernel |
|---|---|
| Unicorn | 3.2, or 3.7 on `arm64` |
| native | 3.17, or 3.19 on `arm64`. Some functions need 5.3. |
| native `arm64e` | 5.13 |

These versions follow from the system calls that `macho-run` uses. Such old kernels have not been tested.

## Building the packages

`tools/release.sh` builds the packages on an `x86_64` Linux host.  
It needs Clang, LLD, the LLVM tools, `cmake`, `make`, `git`, `curl`, `ar`, GNU `tar`, `xz` and `python3`.

```sh
tools/release.sh --open-sdks /path/to/open-sdks
```

The packages and `SHA256SUMS` are then in `build/release/`.  
`macho-run --version` of a package shows the commit, with the date of the commit as the build date.

`--open-sdks` is currently required for packages with Foundation.  
Without it, the script downloads the released [Open SDKs](https://github.com/tpoechtrager/osxcross-open-sdk), which lack some headers for Foundation, and stops.

| Option | Effect |
|---|---|
| `--open-sdks DIR` | Use the Open SDK archives in DIR instead of downloading them. |
| `--local-sdks` | Use the SDKs in `sdks/`. Do not publish these packages. |
| `--no-optlibs` | Leave out the optional libraries and Foundation. An archive is then about 6 MB in size. |
| `--hosts LIST` | Only build for these hosts, for example `x86_64,arm64`. |
| `--formats LIST` | Only build `tar.xz` or `deb`. |
| `--version VERSION` | Set the version. The default is the date of the last commit. |
| `--output DIR` | Write the packages to DIR. |
