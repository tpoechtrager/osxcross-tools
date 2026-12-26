# Supported formats

- [Resource bundles and static frameworks](#resource-bundles-and-static-frameworks)
- [Disk images](#disk-images)
- [`PowerPC` files](#powerpc-files)
- [Scripts and other single files](#scripts-and-other-single-files)
- [Compatibility and limitations](#compatibility-and-limitations)
- [Differences from macOS 27.3](#differences-from-macos-273)
- [Stricter verification](#stricter-verification)

## Resource bundles and static frameworks

For a bundle without executable code, `codesign` signs `Info.plist` and stores the signature
in `_CodeSignature/` alongside `CodeResources`.  
This also applies when `CFBundleExecutable` names a missing file.

For a static framework, the signature covers the archive and leaves its contents unchanged.  
This works with thin and universal archives and other non-Mach-O executables inside bundles.  
`-d` reports `bundle with generic`.  
You can inspect, verify and remove these signatures just as you would for an app.

## Disk images

Sign the finished image.  
The signature goes between the image data and the UDIF trailer.

```sh
./codesign -s "Developer ID Application" Example.dmg
./codesign -dvvv Example.dmg
./codesign -vv Example.dmg
```

Supported UDIF formats include UDZO, UDBZ, ULFO, ULMO and UDRO.  
Encrypted images, sparse
images (`.sparseimage`), CD/DVD masters (`.cdr`) and read-write images (UDRW) are unsupported.

Use `-f` to replace a disk image signature.  
`--remove-signature` cannot remove it.  
To apply entitlements to a disk image, pass `--force-library-entitlements` with `--entitlements`.

## `PowerPC` files

`codesign` signs, inspects, verifies and unsigns `ppc` and `ppc64` Mach-O files, thin or in
universal files together with Intel or `ARM` slices.  
Select a slice with `-a ppc` or `-a ppc64`.

Files without a minimum OS version, such as those built for Mac OS X 10.4, get SHA-1 and SHA-256
hashes, as with Apple's `codesign` on macOS 26.  
This applies to all architectures.

With a minimum OS version, the signatures match those of Apple's `codesign` on macOS 27.3, except
for one field: Apple's
`codesign` stores the size of `__TEXT` byte-swapped in the CodeDirectory of `PowerPC` files, and
`osxcross-codesign` stores the correct size.  
Each tool verifies the other's signatures, and the
Mac OS X releases that run `PowerPC` code do not read this field.

## Scripts and other single files

Sign, display, verify and remove signatures on scripts, object files and static archives with the same commands as for executables.  
Signatures are stored in `com.apple.cs.*` extended attributes. The file contents stay intact.  
On Linux, the attribute names start with `user.`, so macOS does not see those signatures.  
Copying tools can discard extended attributes. OpenBSD and Windows do not support this signature storage.

ext4 typically has about 4 KB for extended attributes.  
Use [detached signatures](detached-signatures.md) for certificate signing when the attributes will not fit or travel with the file.  
The tool does not add a requirement for a script's interpreter.

## Compatibility and limitations

This project is still under development.  
It reads signing identities from files instead of macOS keychains.  
It cannot notarize software.

The following options from Apple's `codesign` cause `osxcross-codesign` to exit with status 2.

| Feature | Unsupported options |
|---|---|
| System-wide signature database | `--detached-database` |
| Notarization status | `--check-notarization` |
| Hosting paths for running processes | `-h` (`--hosting`) |

For compatibility with existing scripts, `osxcross-codesign` accepts but ignores
`--generate-entitlement-der` and `--single-threaded-signing`.

A successful verification tells you that the signature matches the content checked.  
It does not tell you whether macOS trusts the signer or will allow the app to run.

Bundle signature removal refuses directories and symbolic links in `_CodeSignature/`.  
Unrelated regular files in that directory stay in place. Apple's tool removes them.

## Differences from macOS 27.3

`codesign` reserves the space for a signature as Apple's tool of macOS 27.3 does: ad hoc only what
the signature needs, and 18000 bytes for the CMS signature of a certificate.  
The size with a certificate was not measured with Apple's tool of 27.3.

The files of the two tools differ in these cases:

- For Mach-O files without a minimum OS version and for bundles without code, Apple's tool signs
  with SHA-256 only.  
  `codesign` adds SHA-1, as macOS 26 does.
- Apple's tool refuses `--digest-algorithm=sha1`.
- For an ad-hoc signed universal file, Apple's tool on Apple silicon takes the UUID in the
  identifier from the `arm64` slice.  
  `codesign` takes it from the first slice.

With `-dvvvv`, Apple's tool also prints `Total signatures` and `Chosen signature`.  
For a universal file, it shows the slice of the Mac's architecture.

## Stricter verification

Verification rejects the following inputs even if Apple's `codesign` accepts them.

- Mach-O files with duplicate `LC_CODE_SIGNATURE` commands or a signature before the code.
- CodeDirectories with inconsistent identifiers or incomplete coverage of the signature.
- App slices that fail to seal resources.
- Resource rules or requirements that exceed resource limits.
- Bundles that contain themselves through symbolic links.
- RSA keys outside the supported range of 1024 through 8192 bits.
- CMS signature algorithms other than RSA PKCS #1 v1.5 or ECDSA with SHA-1 or SHA-2, or an algorithm incompatible with the key.
- RFC 3161 tokens with unsupported versions, critical extensions or trailing data.

Even when `-a` selects a slice, verification checks the bytes between slices and all architectures of nested code.
