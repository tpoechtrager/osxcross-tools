# Release packages

On an `x86_64` Linux host, `tools/release.sh` builds static packages with Unicorn for `x86_64`, `i386`, `arm64` and `armv7` Linux.  
It needs Clang, LLD and the LLVM tools, plus `cmake`, `make`, `git`, `curl`, `ar`, GNU `tar`, `xz` and `python3`.

```sh
tools/release.sh
```

The `.tar.xz` and `.deb` packages and `SHA256SUMS` are written to `build/release/`.  
Install either package format.

```sh
sudo tar -xJf macho-run-<version>-linux-x86_64.tar.xz -C /opt
sudo dpkg -i macho-run-<version>-linux-x86_64.deb
```

Both formats install to `/opt/macho-run`. The Debian package also installs the `/usr/bin/macho-run` link.  
The package includes source provenance in `SOURCES` and license texts under `licenses/`.

The default packages include `x86_64`, `arm64`, `arm64e` and `i386` macOS runtimes built with the released [OSXCross Open SDK](https://github.com/tpoechtrager/osxcross-open-sdk).  
They omit `OPTLIBS`. For dynamically linked programs on other targets, build the matching runtime.  
Static builds resolve host names through `/etc/hosts` and DNS.

| Option | Effect |
|---|---|
| `--open-sdks DIR` | Use self-built open SDK archives from DIR. |
| `--local-sdks` | Use the SDKs in `sdks/`. Keep these packages for local use only. |
| `--hosts LIST` | Build for a comma-separated subset of host architectures. |
| `--formats LIST` | Build `tar.xz`, `deb` or both. |
| `--version VERSION` | Set the package version. |
| `--output DIR` | Change the output directory. |

## Linux kernel requirements

| Mode | Minimum kernel |
|---|---|
| Unicorn in the static release | Linux 3.2, or 3.7 on `arm64`, as required by the static C library |
| Native | Linux 3.17, or 3.19 on `arm64`. Linux 5.3 for all functions. |
| Native `arm64e` | Linux 5.13 for pointer authentication controls |

These versions follow the interfaces used by the build and loader. The oldest kernels in the table have not been tested.
