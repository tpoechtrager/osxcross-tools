# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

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
| Several commands in a call | ✅ | all run, also after a failure. A command after `--expand` or `--flatten` runs too, Apple's tool drops it. |
| Additional arguments after a command | ⚠️ | ignored, **no message**, as with Apple's tool |
| Shortened names of long options | ✅ | |
| Output that scripts read | ⚠️ | [other file lists](#unpacking-and-listing) for several packages |

## Checking a signature

| Feature | | Notes |
|---|---|---|
| *Developer ID Installer* | ✅ | |
| Signature of Apple itself | ✅ | |
| Old signatures, as in packages from 2018 to 2021 | ✅ | two forms that productsign wrote then: a CMS signature without signed attributes, and an RSA signature over the SHA-1 of the table digest |
| Certificate of the Mac App Store installer | ❔ | only tried with test certificates |
| Your own certificates | ✅ | name the root in a [variable](signatures.md#trusting-your-own-certificates) (extension) |
| Unknown issuer, damaged signature, damaged files | ✅ | reported, with status 1 |
| Trusted timestamp | ✅ | shown, and the certificates are checked at its time |
| Timestamp of DigiCert or Sectigo | ✅ | shown as trusted. Their roots are built in, for timestamps only |
| Timestamp of another service | ⚠️ | reported as `invalid signature`, as Apple's tool does for a service that macOS does not trust. Other services that macOS trusts are reported the same way. |
| [Expired certificates](signatures.md#expired-certificates) | ✅ | |
| Certificates, SHA-256 fingerprints, expiry dates | ✅ | |
| `Notarization:` in `--check-signature` | ⚠️ | from the ticket in the package. Apple's tool also asks the notary service, so the line can be missing here |
| Revoked certificates | ❌ | not checked, **no message** |
| Trust settings of a Mac | ❌ | |

## Unpacking and listing

| Feature | | Notes |
|---|---|---|
| `--expand` | ✅ | |
| `--expand-full` | ✅ | |
| Payloads as cpio, plain or packed with gzip, bzip2, xz or pbzx | ✅ | |
| Payloads packed with pbze (packages for macOS 26.4 and later) | ⚠️ | only in a build with `LZFSE=1`, else an error |
| A product inside a product | ✅ | expanded and listed |
| Files of 8 GiB and more (`LargeSegmentedPayload`) | ✅ | joined by `--expand-full`. `--payload-files` names them once per GiB, as Apple's tool does. |
| A payload that cannot be unpacked | ❌ | `--expand-full` fails, also for one that the archive compressed. Apple's tool fails for those too. |
| File modes | ✅ | as in the package, whatever the umask, without set-user-ID, set-group-ID and sticky bits |
| Symbolic links, hard links in a payload | ✅ | |
| `com.apple.PackageKit.PayloadEncoding` on the directory of a component | ❌ | not set, **no message**. Apple's tool sets it. |
| Extended attributes | ⚠️ | restored, also from `._` files with `--expand-full`. On Linux as `user.` attributes, not for symbolic links. A `._` file whose attributes cannot be read or set stays, with a warning, which can break the signature of an app. |
| `._` files without a file beside them, or that are not AppleDouble | ⚠️ | kept, as they may be files of the package. Apple's tool removes them. |
| Damaged attributes in the table, or more than 1 GiB of them | ❌ | the command fails before it writes anything |
| Set-user-ID and set-group-ID bits | ❌ | dropped, **no message**, as with Apple's tool |
| Devices, FIFOs and sockets in a payload | ❌ | the command stops with an error that names the file |
| `--payload-files` with several packages | ✅ | lists all of them. Apple's tool on macOS 27.3 lists only the first. |
| `--bom` | ✅ | extracts the `Bom` files, `lsbom` shows their contents |
| A file that the package has twice with the same content | ✅ | written once |

## lsbom

| Feature | | Notes |
|---|---|---|
| Paths, modes, owners, sizes, checksums | ✅ | |
| `-s`, `-f`, `-d`, `-l`, `-b`, `-c`, `-m`, `-x`, `--arch`, `-p` | ✅ | |
| Names of users and groups (`-p U`, `G`, `?`) | ⚠️ | those of the system accounts of macOS; other IDs are `<unknown>` |
| A file that cannot be read, or that is damaged | ✅ | status 1. Apple's tool ends with 0. |
| Damaged index of hard links, as Apple's tools write it | ✅ | not read |

## Building a package

| Feature | | Notes |
|---|---|---|
| `--flatten` after `--expand` | ✅ | the new package is not signed |
| Scripts | ✅ | packed again, at most 1 GiB of files |
| `--flatten` after `--expand-full` | ❌ | refused |
| Extended attributes of the files | ✅ | stored for files and symbolic links, not for directories and `Scripts`, as with Apple's tool |
| Hard links | ✅ | stored as copies, except in `Scripts`. Apple's tool cannot unpack its own packages with links. |
| Devices, FIFOs and sockets | ❌ | refused with the name of the file. Apple's tool stores an entry. |
| Compression of the files | ❌ | stored without, except for `Payload` and `Scripts` |
| Fixed creation time | ✅ | `SOURCE_DATE_EPOCH` (extension) |
| New package from a folder of programs | ❌ | that is what [pkgbuild](../../pkgbuild/README.md) does |

## Kinds of packages

| Package | | Notes |
|---|---|---|
| Component package | ✅ | |
| Product archive with several packages | ✅ | |
| Signed package | ✅ | |
| Old packages that are directories (`.pkg`, `.mpkg`) | ❌ | refused |

## Options of Apple's pkgutil

| Option | | Notes |
|---|---|---|
| `--help`, `-h` | ✅ | |
| `--verbose`, `-v`, `--force`, `-f` | ⚠️ | accepted without an effect |
| `--expand`, `--expand-full`, `--flatten`, `--bom`, `--payload-files`, `--check-signature` | ✅ | see above |
| `--flatten-full` | ❌ | ends with *unrecognized option* |
| `--pkgs`, `--files`, `--pkg-info`, `--forget`, `--learn` and the other [commands for installed packages](commands.md#commands-for-installed-packages) | ❌ | end with status 2, also on macOS |
| `--volume`, `--only-files`, `--only-dirs`, `--regexp`, `--edit-pkg` | ❌ | they belong to those commands. Next to other commands they are ignored. |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | `lsbom` has not been run there. |
| FreeBSD | ✅ | `lsbom` has not been run there. |
| OpenBSD | ⚠️ | no extended attributes, so none are restored or stored. Measured at e2b4815b: 43 tests passed, 3 skipped, those of extended attributes. `lsbom` has not been run there. |
| Windows | ⚠️ | `--expand`, `--expand-full` and `--flatten` do not work. `lsbom` builds, but has not been run there. |
