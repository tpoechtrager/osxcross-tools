# Development

- [Tests](#tests)
- [Source layout](#source-layout)
- [How files are replaced](#how-files-are-replaced)
- [Verification](#verification)
- [Comparison with Apple's codesign](#comparison-with-apples-codesign)

## Tests

`make check` builds and runs the [tests](../tests/README.md).  
`tests/scripts/macos-check.sh` [compares](../tests/README.md#comparison-with-apples-codesign) the results with those of Apple's tool on a Mac.

## Source layout

| Directory | Contents |
|---|---|
| `src/program/` | The command line and the main sequence of each command. |
| `src/sign/` | Signing of Mach-O files and disk images, and the executable segment flags that entitlements set. |
| `src/verify/` | Checking disk images. |
| `src/display/` | The output of `codesign -d`. |
| `src/bundle/` | Signing bundles: `_CodeSignature/CodeResources`, nested code and replacing the files. |
| `src/dmg/` | The trailer of disk images (UDIF), the header of encrypted images and the place of their signature. |
| `src/identity/` | Which files are searched for an identity, passwords and signing with an identity. |
| `src/policy/` | The names of flags and hash types. |

Code that other tools use as well is in [common](../../common/README.md):

| Directory | Contents |
|---|---|
| `codesign/` | Apple's signature format: blobs, CodeDirectory, requirements, entitlements, constraints and detached signatures. `verify/` checks the signatures of Mach-O files, their certificates and requirements, and has the architectures of `-a` and which CodeDirectory `-d` shows. `bundle/` reads and checks bundles. |
| `crypto/` | Hashes, signatures, certificates, PKCS#12, keychain files and CMS, with OpenSSL or built-in code. |
| `base/macho/` | Reading Mach-O files and making room for a signature. |
| `base/plist/`, `base/http/`, `base/util/regex.*` | Property lists, requests to timestamp services and the regular expressions of `CodeResources`. |

## How files are replaced

- `codesign` prepares all signatures of a bundle in memory, including nested code with `--deep`.  
  An error up to this point, also a failed timestamp request, leaves all files unchanged.
- It checks signatures that were made with a certificate and writes all new files under temporary names.  
  Only then does it replace the old files. If one replacement fails, it restores the originals in reverse order.  
  If that fails too, the error message names the backup.
- Ctrl-C and `SIGTERM` wait until the files are replaced or restored.
- The new files keep mode, ACLs and extended attributes. They keep the owner if `codesign` runs as root or as the owner.  
  Otherwise, they belong to the user who signs and lose the setuid and setgid bits.
- Other hard links to a replaced file keep the old contents.
- A disk image is changed in place, so that it needs no room for a copy (`src/dmg/write.h`).  
  A trailer of the unsigned image stays at the end of the file until the new signature is written.  
  If `codesign` is killed, the image is unsigned or signed, and its data is the same.  
  Apple's `codesign` on macOS 27 refuses the file in two short moments: after the added trailer is  
  written and before the magic of the old signature is removed, and after the new magic is written  
  and before the file is cut. `codesign` signs it in all cases.
- In an encrypted image, only the header changes (`src/dmg/write.h`). The new key blobs and signature  
  are first written into free space, so that the table of the header always points to complete ones.  
  If `codesign` is killed, the image has the old or the new signature. Without room for that copy,  
  the file is replaced.
- Each bundle on the command line is handled separately.

## Verification

Without `--strict`, the check of a bundle already refuses

- files next to `Contents/` or at the root of a framework that are not signed
- unexpected files in `_CodeSignature/`
- a main program or an `Info.plist` that is a symbolic link
- bytes outside of the slices of a universal binary
- a nested framework with an invalid signature in any of its versions

`--no-strict` turns this off, and so does `--strict=none` for verification.  
When signing, the main program must still be a regular file,  
and `--deep` never leaves the nested bundle.

Nested code must satisfy its sealed requirement in every architecture.  
This is enough if it was signed again and its CDHash differs. `-a` does not limit the check of nested code,  
and the bytes between the slices are checked as well.

A CMS signature needs a complete chain of certificates that are allowed to sign code.  
Without a timestamp, expired certificates are accepted, unless the program was signed with `-o expires`.  
With a timestamp, they must have been valid at its time.  
A chain that ends at an Apple root needs a timestamp from an authority that also ends at an Apple root.  
For other chains, only the signature and the chain of the timestamp are checked.

These inputs are rejected even if Apple's tool accepts them:

- Mach-O files with two `LC_CODE_SIGNATURE` commands or with the signature in front of the code
- CodeDirectories with different identifiers, or that do not cover all parts of the signature
- slices of an app that do not seal the resources
- resource rules and requirements that exceed the resource limits
- bundles that contain themselves through symbolic links
- RSA keys with fewer than 1024 or more than 8192 bits
- CMS algorithms other than RSA PKCS #1 v1.5 and ECDSA with SHA-1 or SHA-2
- RFC 3161 tokens with an unsupported version, critical extensions or data at the end

## Comparison with Apple's codesign

For an ad hoc signature, `codesign` reserves the same space as Apple's tool on macOS 27.3,  
which is only what it needs. For one with a certificate, it reserves 18000 bytes for the CMS signature.  
That size was not measured on macOS 27.3.

Ad hoc signed files are identical to Apple's, except in these cases:

- **Identifier of universal files:** if it contains a UUID, Apple's tool on Apple silicon takes that of the `arm64` slice.  
  `codesign` takes the first slice.
- **`PowerPC`:** Apple's tool stores the size of `__TEXT` byte-swapped in the CodeDirectory.  
  `codesign` stores the correct size.  
  Each tool accepts the signatures of the other one, and the Mac OS X releases for `PowerPC` do not read this field.

For encrypted disk images, `codesign` differs from Apple's tool on macOS 27 in these points:

- `--dryrun` leaves the file. Apple's tool writes a signature without CodeDirectory into it,  
  which removes an existing one.
- The magic of the header must be complete. Apple's published source also takes one half of it.
- Damaged headers that Apple's source does not check, such as entries outside of the header area, are refused.
- A signature that does not fit gets its own message.
- The image stays usable if `codesign` is killed. Apple's source rewrites the key blobs in place.

Other differences:

- With `-vvv`, the nested code is listed in the order of the files.  
  Apple's tool checks several at once, so its order varies.
- On macOS 26, Apple's tool rejects its own detached signature of an empty file if it was signed with `-i`.  
  `codesign` accepts it.
