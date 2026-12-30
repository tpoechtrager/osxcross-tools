# stapler

`stapler` attaches the ticket of Apple's notary service to an app, a disk image or an installer  
package, and checks a ticket that is there. With a stapled ticket, Gatekeeper does not have to ask  
Apple when the software is first opened. It has the commands of Apple's `stapler` and runs on Linux,  
\*BSD, macOS and Windows.

It does not fetch tickets from Apple yet. You give it one with `--ticket` (extension).

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Stapling and validating](#stapling-and-validating)
- [What is checked](#what-is-checked)
- [Exit status](#exit-status)
- [Differences from Apple's stapler](#differences-from-apples-stapler)
- [Building and testing](#building-and-testing)
- [License](#license)

## Stapling and validating

[Build](../README.md#building) `stapler`, then check an app that has a ticket:

```sh
./stapler validate -v My.app
```

Attach the ticket of the same build to a copy that has none:

```sh
./stapler staple --ticket Stapled.app/Contents/CodeResources My.app
```

A ticket is the file that starts with `s8ch`. A stapled bundle has it at `Contents/CodeResources`.  
It names the code of one build, so a ticket of another build is refused.

The supported items are:

| Item | Where the ticket is |
|---|---|
| Bundle with `Contents/` and a signed main executable | `Contents/CodeResources` |
| Signed UDIF disk image (`.dmg`) | In its signature |
| Signed flat installer package (`.pkg`) | Behind the package |

Sign a disk image before you submit it for notarization. A ticket in an image that is not signed  
cannot be checked, because nothing ties it to the image.

ZIP files and programs outside of a bundle cannot be stapled, as with Apple's tool.

| Option | What it does |
|---|---|
| `-v` | Say what was checked. It wins over `-q`. |
| `-q` | Print nothing. |
| `--ticket <file>` | (extension) The ticket for `staple`. |
| `--version` | (extension) Show the version of the build. |

## What is checked

Both commands check:

1. The ticket is signed by Apple's notary service, under Apple's roots.
2. The ticket names the item: each architecture of the main executable of a bundle, the signature of a  
   disk image, or the table of contents of a package.
3. The signature of the item is valid, including its code pages, the data of the image or the files  
   of the package.

**`stapler validate` cannot see that Apple revoked a ticket, and it does not compare the ticket with  
Apple's service**, as Apple's tool does. It works without a network.

The resources and nested code of a bundle are not checked. Use `codesign --verify --deep` for that.

`stapler` writes nothing if a check fails. A disk image or a package is written to a new file next to  
it, which then replaces the old one, so you need free space for a second copy. An interrupted run  
leaves the complete old file or the complete new one, and can leave a file named `.stapler-<random>`  
that you can delete. Extended attributes and ACLs of the old file are copied where the system allows  
it. On Windows the new file gets the owner and permissions of a new file.

## Exit status

| Status | Meaning |
|---|---|
| 0 | Done. |
| 64 | Wrong command line. Several paths are an error. |
| 65 | The ticket given with `--ticket` cannot be read or is not from Apple. |
| 66 | The item is missing, unsupported, not signed or not valid, or has no ticket that is valid for it (also a ticket of other software that is attached). |
| 68 | The ticket given with `--ticket` does not cover the item, or `staple` was run without `--ticket`. |
| 73 | The item cannot be written safely. |

## Differences from Apple's stapler

- `staple` needs `--ticket`. Apple's tool downloads the ticket.
- `validate` does not ask Apple, so it works offline and cannot see a revocation.
- Several paths are an error. Apple's tool uses the last one.
- A symbolic link, a file with several names and a read-only file are not replaced. Below a bundle,  
  no symbolic link is followed.
- Messages, other than the usage text and the one for a missing file, are our own.

## Building and testing

See [Building](../README.md#building) for the dependencies. To build only `stapler`, run `make` in  
its directory. Run the tests and the style check with

```sh
make check
./check_coding_style.sh
```

For Windows, `make CXX=x86_64-w64-mingw32-g++` builds `stapler.exe`.

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
