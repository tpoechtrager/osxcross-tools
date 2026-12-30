# stapler

`stapler` attaches the ticket of Apple's notary service to an app, a disk image or an installer  
package, and checks a ticket that is there. With a stapled ticket, Gatekeeper does not have to ask  
Apple when the software is first opened. It has the commands of Apple's `stapler` and runs on Linux,  
\*BSD, macOS and Windows.

`staple` asks Apple for the ticket, or takes one that you have with `--ticket` (extension).

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Stapling and validating](#stapling-and-validating)
- [Fetching the ticket](#fetching-the-ticket)
- [What is checked](#what-is-checked)
- [Exit status](#exit-status)
- [Differences from Apple's stapler](#differences-from-apples-stapler)
- [Building and testing](#building-and-testing)
- [License](#license)

## Stapling and validating

[Build](../README.md#building) `stapler`. After Apple has notarized an app, attach its ticket and  
check it:

```sh
./stapler staple -v My.app
./stapler validate -v My.app
```

Without a network, or if you have the ticket already, give it as a file:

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
| `--ticket <file>` | (extension) The ticket for `staple`, which then uses no network. |
| `--version` | (extension) Show the version of the build. |

## Fetching the ticket

Without `--ticket`, `staple` sends one request over `https` to `api.apple-cloudkit.com`. It holds no  
login and no file, only a hash that names the build: 20 bytes of the hash of the code directory of  
an app or a disk image, or of the table of contents of a package. Apple sees your IP address and the  
program name in the `User-Agent` header (`stapler/<commit>`). The item is checked before the  
request, so nothing is asked for an item that could not be stapled. The ticket that arrives has to  
pass the same checks as one from `--ticket`.

**Apple does not document this interface and can change it at any time.** The request has been tried  
by hand for one app with a SHA-256 hash. It has not been tried for an item with a SHA-1 hash, such  
as a package with a SHA-1 table of contents, and `stapler` itself has not fetched a ticket from  
Apple yet. If it does not work, get the ticket elsewhere and use `--ticket`.

The certificate of the server is always checked. As in `notarytool`, `https_proxy` and `no_proxy`  
select a proxy and `SSL_CERT_FILE` other root certificates for the connection (extensions). Neither  
changes which tickets are accepted.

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
| 68 | The ticket does not cover the item. Also: Apple has no ticket for it, cannot be reached or sent an answer that cannot be used. |
| 73 | The item cannot be written safely. |

## Differences from Apple's stapler

- `--ticket` is an extension. A ticket that is downloaded is checked before anything is written.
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
