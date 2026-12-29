# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design · ❔ still to be checked

**No message** means that the command ends without saying that it left something out.

- [Command line](#command-line)
- [Checking a signature](#checking-a-signature)
- [Unpacking and listing](#unpacking-and-listing)
- [lsbom](#lsbom)
- [Building a package](#building-a-package)
- [Kinds of packages](#kinds-of-packages)
- [Options of Apple's pkgutil](#options-of-apples-pkgutil)
- [Hosts](#hosts)

## Command line

| Feature | | Notes |
|---|---|---|
| One command in a call | ✅ | |
| Several commands in a call | ✅ | All run, also after a failure. A command after `--expand` or `--flatten` runs too, Apple's tool drops it. |
| Additional arguments after a command | ℹ️ | Ignored, **no message**, as with Apple's tool |
| Shortened names of long options | ✅ | |
| Output that scripts read | ⚠️ | [Other file lists](#unpacking-and-listing) for several packages |

## Checking a signature

| Feature | | Notes |
|---|---|---|
| *Developer ID Installer* | ✅ | |
| Signature of Apple itself | ✅ | |
| Old signatures, as in packages from 2018 to 2021 | ✅ | Two forms that productsign wrote then: a CMS signature without signed attributes, and an RSA signature over the SHA-1 of the table digest |
| Certificate of the Mac App Store installer | ❔ | Only tried with test certificates |
| Your own certificates | ✅ | Name the root in a [variable](signatures.md#trusting-your-own-certificates) (extension) |
| Unknown issuer, damaged signature, damaged files | ✅ | Reported, with status 1 |
| Trusted timestamp | ✅ | Shown, and the certificates are checked at its time |
| Timestamp of DigiCert or Sectigo | ✅ | Shown as trusted. Their roots are built in, for timestamps only |
| Timestamp of another service | ⚠️ | Reported as `invalid signature`, as Apple's tool does for a service that macOS does not trust. Other services that macOS trusts are reported the same way. |
| [Expired certificates](signatures.md#expired-certificates) | ✅ | |
| Certificates, SHA-256 fingerprints, expiry dates | ✅ | |
| `Notarization:` in `--check-signature` | ⚠️ | From the ticket in the package. Apple's tool also asks the notary service, so the line can be missing here |
| Revoked certificates | ❌ | Not checked, **no message** |
| Trust settings of a Mac | ❌ | |

## Unpacking and listing

| Feature | | Notes |
|---|---|---|
| `--expand` | ✅ | |
| `--expand-full` | ✅ | |
| Payloads as cpio, plain or packed with gzip, bzip2, xz or pbzx | ✅ | |
| Payloads packed with pbze (packages for macOS 26.4 and later) | ✅ | Needs a build with `LZFSE=1`, else an error |
| A product inside a product | ✅ | Expanded and listed |
| Files of 8 GiB and more (`LargeSegmentedPayload`) | ✅ | Joined by `--expand-full`. `--payload-files` names them once per GiB, as Apple's tool does. |
| A payload that cannot be unpacked | ℹ️ | `--expand-full` fails, also for one that the archive compressed. Apple's tool fails for those too. |
| File modes | ✅ | As in the package, whatever the umask, without set-user-ID, set-group-ID and sticky bits |
| Symbolic links, hard links in a payload | ✅ | |
| `com.apple.PackageKit.PayloadEncoding` on the directory of a component | ✅ | Set by `--expand-full`, where the file system takes extended attributes |
| Extended attributes | ⚠️ | Restored, also from `._` files with `--expand-full`. On Linux as `user.` attributes, not for symbolic links. A `._` file whose attributes cannot be read or set stays, with a warning, which can break the signature of an app. |
| `._` files without a file beside them, or that are not AppleDouble | ℹ️ | Kept, as they may be files of the package. Apple's tool removes them. |
| Damaged attributes in the table, or more than 1 GiB of them | ❌ | The command fails before it writes anything |
| Set-user-ID and set-group-ID bits | ℹ️ | Dropped, **no message**, as with Apple's tool |
| Devices, FIFOs and sockets in a payload | ❌ | The command stops with an error that names the file |
| `--payload-files` with several packages | ✅ | Lists all of them. Apple's tool on macOS 27.3 lists only the first. |
| `--bom` | ✅ | Extracts the `Bom` files, `lsbom` shows their contents |
| A file that the package has twice with the same content | ✅ | Written once |

## lsbom

| Feature | | Notes |
|---|---|---|
| Paths, modes, owners, sizes, checksums | ✅ | |
| `-s`, `-f`, `-d`, `-l`, `-b`, `-c`, `-m`, `-x`, `--arch`, `-p` | ✅ | |
| Names of users and groups (`-p U`, `G`, `?`) | ⚠️ | Those of the system accounts of macOS; other IDs are `<unknown>` |
| A file that cannot be read, or that is damaged | ✅ | Status 1. Apple's tool ends with 0. |
| Damaged index of hard links, as Apple's tools write it | ✅ | Not read |

## Building a package

| Feature | | Notes |
|---|---|---|
| `--flatten` after `--expand` | ✅ | The new package is not signed |
| Scripts | ✅ | Packed again, at most 1 GiB of files |
| `--flatten-full` after `--expand-full` | ✅ | The new package is not signed. Files of the current user are owned by root on the installed system, see [the owners and modes](commands.md#owners-modes-and-compression). |
| `--flatten` after `--expand-full` | ❌ | Refused. Apple's tool writes a package that it cannot expand. |
| Extended attributes of the files | ✅ | Stored for files and symbolic links, not for directories and `Scripts`, as with Apple's tool |
| Hard links | ✅ | Stored as copies, except in `Scripts`. Apple's tool cannot unpack its own packages with links. |
| Devices, FIFOs and sockets | ❌ | Refused with the name of the file. Apple's tool stores an entry. |
| Compression of the files | ❌ | Stored without, except for `Payload` and `Scripts` |
| Fixed creation time | ✅ | `SOURCE_DATE_EPOCH` (extension) |
| New package from a folder of programs | ℹ️ | That is what [pkgbuild](../../pkgbuild/README.md) does |

## Kinds of packages

| Package | | Notes |
|---|---|---|
| Component package | ✅ | |
| Product archive with several packages | ✅ | |
| Signed package | ✅ | |
| Old packages that are directories (`.pkg`, `.mpkg`) | ❌ | Refused |

## Options of Apple's pkgutil

| Option | | Notes |
|---|---|---|
| `--help`, `-h` | ✅ | |
| `--verbose`, `-v`, `--force`, `-f` | ⚠️ | Accepted without an effect |
| `--expand`, `--expand-full`, `--flatten`, `--flatten-full`, `--bom`, `--payload-files`, `--check-signature` | ✅ | See above |
| `--pkgs`, `--files`, `--pkg-info`, `--forget`, `--learn` and the other [commands for installed packages](commands.md#commands-for-installed-packages) | ❌ | End with status 2, also on macOS |
| `--volume`, `--only-files`, `--only-dirs`, `--regexp`, `--edit-pkg` | ❌ | They belong to those commands. Next to other commands they are ignored. |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ✅ | Files have no extended attributes there |
| Windows | ⚠️ | `--expand`, `--expand-full`, `--flatten` and `--flatten-full` do not work. |
