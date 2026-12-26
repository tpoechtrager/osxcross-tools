# Options

- [Platforms](#platforms)
- [All options](#all-options)
- [Environment variables](#environment-variables)
- [Exit statuses](#exit-statuses)

```text
xc-sdk-gen [options] [<input>...]
```

You can pass several downloads. The options apply to all of them, and `xc-sdk-gen` stops at the first error.

## Platforms

| Platform | Device or Mac | Simulator |
|---|---|---|
| macOS | `macos` | |
| iOS | `ios` | `ios-simulator` |
| tvOS | `tvos` | `tvos-simulator` |
| watchOS | `watchos` | `watchos-simulator` |
| visionOS | `xros` | `xros-simulator` |

If the download has no SDK for a platform, `xc-sdk-gen` prints a warning and continues.  
Only a missing macOS SDK is an error.

## All options

| Option | Effect |
|---|---|
| `-l`, `--list` | List the SDKs and write nothing. |
| `-p`, `--platform <list>` | Extract the SDKs of these platforms, separated by commas. The default is `all`. |
| `-o`, `--output-dir <dir>` | Write the tarballs into this directory. The default is the current one. |
| `-f`, `--force` | Replace existing tarballs. |
| `--format <gz\|xz>` | [Compress](compression.md) with gzip (default) or xz. |
| `--level <n>` | Compression level: 1 to 12 for gzip (default 6), 0 to 9 for xz (default 5). |
| `--reproducible` | Write [the same tarball](compression.md#reproducible-tarballs) on every computer. |
| `-j`, `--jobs <n>` | Use this many threads. |
| `--verify-signature` | Require [Apple's signature](checks.md#signatures). |
| `--no-verify` | Do not compare checksums. This is faster, but a damaged download goes unnoticed. |
| `--full-scan` | Read the whole download, not only the parts with the SDKs. |
| `--full-index` | Read the whole `.aea` when looking for SDKs. |
| `-v`, `-vv`, `--verbose` | Print more, for example the contents of the SDKs and the memory use. |
| `-q`, `--quiet` | Print only errors. |
| `-h`, `--help` | Show the options. |
| `--version` | Print the version. |

`--full-scan` and `--full-index` do not change the tarballs. `--full-scan` also finds damage outside of the SDKs.

The list goes to the standard output. Progress and other messages go to stderr.

## Environment variables

| Variable | Effect |
|---|---|
| `SOURCE_DATE_EPOCH=<seconds>` | The newest time in a tarball with [`--reproducible`](compression.md#reproducible-tarballs). |
| `DEVELOPER_DIR=<path>` | On macOS, the [installed Xcode](supported-inputs.md#installed-xcode) to use. |
| `OSXCROSS_TOOLS_CRYPTO=openssl\|builtin` (extension) | Choose the [crypto library](building.md#openssl). |

## Exit statuses

| Status | Meaning |
|---|---|
| 0 | Success |
| 1 | An error |
| 2 | Wrong option |
