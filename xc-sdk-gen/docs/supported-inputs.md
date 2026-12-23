# Supported inputs

The tool identifies downloads by their contents, so you can keep the original file names.

| Download | Supported contents |
|---|---|
| Xcode `.xip` | Xcode 8 and later with a pbzx-compressed cpio archive. |
| Xcode `.aea` | Signed, unencrypted profile 0 archives with xz, zlib, LZFSE (`LZFSE=1`) or uncompressed segments. |
| Xcode `.dmg` or `.dmg.bin` | UDIF images with HFS+ or HFSX volumes, including images wrapped in MacBinary II or III. |
| Command Line Tools `.dmg` | Images with standalone macOS SDKs starting with the tools for Xcode 8.2. |
| Installed developer tools | An Xcode application, its `Contents/Developer` directory or a Command Line Tools directory. Not on Windows. |

For older downloads such as `xcode_tools_1.5_cd.dmg.bin`, the tool reads the disk image directly
from the MacBinary file.  
The output depends on how Apple packaged the SDKs.

- **Xcode 1 and 2**, including 2.4.1, store SDKs in package bundles.  
  The tool reads each
  `Contents/Archive.pax.gz` and writes a tarball per SDK, such as `MacOSX10.4u.sdk.tar.gz`.
- **Xcode 3.0 to 3.2.6** store individual SDK packages on the disk image.  
  The tool copies
  files such as `Packages/MacOSX10.6.pkg` unchanged.
- **Xcode 4.1 and 4.2 for Lion** contain `InstallXcodeLion.pkg`.  
  The tool copies
  `MacOSX10.6.pkg` and `MacOSX10.7.pkg` unchanged from the installer.

Command Line Tools images before Xcode 8.2 have no standalone SDK to extract.

The disk image reader handles zlib, bzip2, ADC and LZMA (ULMO) blocks, and LZFSE (ULFO) blocks
if the tool is built with `LZFSE=1`.  
It supports HFS+ files that are compressed with zlib
(decmpfs types 3 and 4), LZVN (7 and 8), stored data (9 and 10), LZBITMAP (13 and 14) and, with `LZFSE=1`, LZFSE (11 and 12).  
Other types are not read.  
Without `LZFSE=1` the tool says that LZFSE data is not supported and names the option.

## Input checks

Keep the default checks enabled to catch damaged downloads.  
They check data integrity.  
They do not authenticate the publisher.

- **XIP** checks the SHA-1 of the XAR table of contents and the `Content` payload.  
  `--no-verify` skips only the payload check.
- **AEA** checks the SHA-256 of each segment it decodes unless you pass `--no-verify`.  
  Add `--verify-signature` to authenticate the headers and the stored segments you read.
- **Command Line Tools** checks the SHA-1 of each package it reads unless you pass `--no-verify`.

## Signature check

`--verify-signature` authenticates an `.xip`, or the packages of a Command Line Tools `.dmg`.  
It checks the RSA signature of the XAR table of contents, and a CMS signature if there is one.  
A package with only a CMS signature needs a trusted time-stamp.  
The signer must chain to an Apple root
built into the program (see [apple-roots](../../common/formats/third_party/apple-roots/README.md)) and
be Apple's software update signer.  
The [xc-unpack guide](../../xc-unpack/docs/checks.md#signatures) lists the
accepted signers and how the time of the check is chosen.  
The output says what was found:

```
Apple signature: ok (certificate "Software Update", Apple Software Update CA, valid until 2029-04-14)
Apple signature: ok, but the certificate has expired (certificate "Software Update", Apple Software Update CA, expired 2019-10-24)
Apple signature: ok, valid when signed on 2019-10-04 (certificate "Software Update", Apple Software Update CA, expired 2019-10-24)
```

If the CA has expired as well, the text says so (`..., expired 2019-10-24, CA expired 2015-02-14`).  
Without a time-stamp, an expired certificate shows only that Apple issued it, not when the file
was signed.

- **XIP:** the signature and the table are checked before anything is written.  
  The table holds
  the SHA-1 of `Content`, which the default check compares, so the option requires that check.  
  With `-j` 1 it is done before writing.  
  With more threads it runs beside the extraction and can
  end after the tarballs are written.  
  They keep their temporary names until the SHA-1 matches,
  and a mismatch deletes them.
- **Command Line Tools:** every package of the image must be signed, and the archived data of
  every member of every package must match the table; an unsigned package is an error.  
  This
  is checked before anything is written.  
  The disk image itself is not signed.
- **AEA** requires a profile 0 archive signed by the observed Apple platform signing group.  
  Before
  writing, the tool checks the certificate chain to Apple Root CA - G3, the ECDSA signature and the
  message authentication codes (MACs) of the root and all cluster headers.  
  It checks each stored
  segment's MAC before decoding it, even on a second read.  
  Skipped segments remain unchecked.  
  There is no time-stamp.  
  The leaf and intermediate may have expired.  
  The root must be valid now.

Revocation is not checked.  
XAR uses SHA-1 and assumes the file stays unchanged between passes.  
Installed trees are refused with this option.

### Xcode 6 and 7 disk images

```sh
xc-sdk-gen --verify-signature -p macos -o sdks Xcode_6.4.dmg
```

The tool checks the CMS signature of the first architecture's CodeDirectory in
`Xcode.app/Contents/MacOS/Xcode`.  
It covers the CodeDirectory directly, or in 7.2.1 and 7.3, which
Apple signed again, through signed attributes with its SHA-256.  
It requires Apple's Software Signing
certificate with code signing usage and marker `1.2.840.113635.100.6.22` under the pinned Apple Code
Signing CA and Apple Root CA.  
The signer and intermediate have expired.  
There is no trusted signing time.  
The root must be valid now.  
The signed hashes of Info.plist and CodeResources bind the displayed version and the resource
list to Xcode.  
For example, the command above reports

```
Apple signature: ok, but the certificates have expired (certificate "Software Signing", Apple Code Signing CA, expired 2021-04-12, CA expired 2026-10-24), Xcode 6.4
```

The SDK paths and literal symlink targets must match `files2` in both directions.  
The same holds
for the libc++ headers and manual pages of the toolchain that the tool adds to the SDKs: every
sealed one must be present and match, also if no SDK needs it.  
Optional entries are required.  
Omission rules grant no exceptions.  
Nested code in an SDK is unsupported.  
Listing checks this inventory.  
Extraction also checks each file it writes against SHA-256 (`hash2`) or,
when absent, SHA-1, before applying SDK changes.  
Of the tested images, 7.2.1 and 7.3 have SHA-256, the others only SHA-1.  
A file of more than 4 MiB is hashed in pieces as it goes into the tarball.  
A mismatch fails the command and deletes the tarballs, which still have their temporary names.

The check excludes executable pages, the rest of the disk image, directory metadata, modes and
owners.  
Keep the input unchanged during extraction.  
Xcode 4.3 to 5.1.1 omit the SDKs from their signed resources, so the signature does not cover them.  
The checks were tested on 6.0.1, 6.4, 7, 7.2.1, 7.3 and 7.3.1.

### Known Xcode archives

Xcode 1 to 3.2.x and Xcode 4 to 5.1.1 have no signature that covers their SDKs.  
If the signature
check of a disk image fails, `--verify-signature` still passes the file when it is a known Xcode
archive: its size and hash are in a table built into the program from
[known-archives](../../common/formats/known-archives/README.md).  
The tool hashes the whole file
with the one algorithm of the entry before it writes anything, and prints

```
Known archive: ok (Xcode 3.1, 9M2199; SHA-256 matches, confirmed by xcodereleases)
```

For a MacBinary file (`.dmg.bin`) the data fork is looked up, and the line ends with `; data fork
of a MacBinary file`.  
The hash says that the file is the one Apple released, as far as the list is right.  
It does not authenticate the contents beyond that and is no Apple signature.  
Any other image keeps the error of the signature check.  
Keep the input unchanged during extraction.

SDK extraction from disk images requires an HFS+ or HFSX volume. An APFS-only image gives a missing HFS+ volume error.
