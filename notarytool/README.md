# notarytool

`notarytool check` looks for problems that make Apple's notary service refuse software for macOS.  
It checks programs, apps and whole directories, for example for missing timestamps or a missing hardened runtime.  
You do not need a Mac, an Apple account or a network connection. Nothing is sent to Apple.

`notarytool submit`, `wait`, `info`, `log` and `history` work with [Apple's service](docs/submitting.md). They need a  
key of App Store Connect. **They were never tried with Apple's service**, only with a server that the tests bring along.

## Status

See [What works and what does not](docs/status.md).

## Contents

- [Checking an app](#checking-an-app)
- [Options of `check`](#options-of-check)
- [What the result means](#what-the-result-means)
- [Before you submit](#before-you-submit)
- [Building and testing](#building-and-testing)
- [Documentation](#documentation)
- [License](#license)

## Checking an app

[Build](../README.md#building) `notarytool`, then check the signed app:

```sh
./notarytool check Example.app
```

```text
error: the signature has no secure timestamp [no-timestamp]
  Example.app/Contents/MacOS/helper (x86_64, arm64)
  -> Sign it with --timestamp.

error: the hardened runtime is not enabled [no-hardened-runtime]
  Example.app/Contents/MacOS/helper (x86_64)
  -> Sign it with --options runtime.

Checked 4 Mach-O files and 3 bundles: 2 errors, 0 warnings, 0 not checked.
```

Each result names the files and their architectures, and says what to do.  
You can also check a single program or a directory with several of them.

For an archive, a disk image or an installer package, unpack it first and check the directory.  
[`xc-unpack`](../xc-unpack/README.md) and [`pkgutil --expand-full`](../pkgutil/README.md) can do that.

## Options of `check`

| Option | What it does |
|---|---|
| `--json` | Print the result as [JSON](docs/check.md#json). |
| `--strict` | Count warnings as errors. |
| `--version` | Show the version of the build. |
| `--help` | Show the usage. |

| Exit status | Meaning |
|---|---|
| 0 | No known problem. |
| 1 | Errors, or warnings with `--strict`. |
| 2 | Wrong arguments, a file that cannot be read, or nothing to check. |

## What the result means

| Result | Meaning |
|---|---|
| `error` | The software breaks a rule that Apple documents. |
| `warning` | This is right in some cases, but often a mistake. |
| `not checked` | This program cannot tell what Apple's service says about the files. |

Without an error, the result is `No known problem found`. This is no promise that Apple accepts the software.  
Apple's service also looks for malicious code, and Apple does not document all of its checks.  
The rules here were not compared with answers of Apple's service.

See [Rules](docs/check.md#rules) for all checks.

## Before you submit

Apple gives this advice in  
[its documentation](https://developer.apple.com/documentation/security/customizing-the-notarization-workflow):

- Do not submit software more than 75 times a day.
- Submit few files. Leave out large files that are only data, above all if they change often.
- Do not compress disk images heavily. The service then takes longer.
- For an installer of your own that contains other software: first notarize the software and attach its tickets.  
  Then put it into the installer and notarize the installer.

## Building and testing

See [Building](../README.md#building) for the dependencies. To build only `notarytool`, run `make` in  
its directory. The tests need Python 3 and OpenSSL 3. They also build [`codesign`](../codesign/README.md).

```sh
make check
./check_coding_style.sh
```

For Windows, `make CXX=x86_64-w64-mingw32-g++` builds `notarytool.exe`.

## Documentation

| Guide | Covers |
|---|---|
| [docs/status.md](docs/status.md) | What works and what does not. |
| [docs/check.md](docs/check.md) | All rules, how files are chosen, and the JSON output. |
| [docs/submitting.md](docs/submitting.md) | The key for Apple's service, submitting software, and looking at the result. |
| [tests/README.md](tests/README.md) | For developers: the tests and their server. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
