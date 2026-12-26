# Checks

- [Checksums](#checksums)
- [Signatures](#signatures)
- [Old Xcode downloads](#old-xcode-downloads)
- [Expired certificates](#expired-certificates)
- [What is not checked](#what-is-not-checked)

## Checksums

`ls`, `cat` and `x` compare the checksums of the data that they read, if the format has any:

| Format | What is compared |
|---|---|
| `.xip` | All contents, after they were read |
| `.pkg` and XAR | Every file that `cat` and `x` read |
| `.aea` | The parts of the archive that are read |
| gzip, xz, bzip2 | All contents |
| pbzx | All contents, if the file has checksums |
| APFS volumes | The file system. The contents of files only on sealed volumes. |
| Other disk images | Nothing |
| Apple Archive, cpio | Nothing, because these formats have no checksums |

If something does not match, the exit status is 1.  
The error can come late, when `cat` or `x` have already written some data.

`info` prints what it checked and what not. With `-v`, `ls` and `cat` print this too.  
`--no-verify` skips most of these checks.

## Signatures

`--verify-signature` requires a valid signature from Apple before a command writes anything:

```sh
./xc-unpack --verify-signature x Xcode_27.3.xip -C output
```

It works with `.xip`, `.aea` and `.pkg` files.

- If the signature is missing, wrong or not from Apple, the exit status is 1.
- If the format has no signature that can be checked, the exit status is 4.

Packages from other developers fail, even if they are signed.  
Use [`pkgutil --check-signature`](../../pkgutil/docs/signatures.md) for them.

## Old Xcode downloads

The disk images of Xcode 1 to 3.2.x and Xcode 4 to 5.1.1 have no suitable signature.  
For them, `--verify-signature` compares the hash of the whole file with a built-in [list](../../common/formats/known-archives/README.md):

```text
checked: Known archive (Xcode 2.4.1, 8M1910; SHA-256 matches, confirmed by xcodereleases)
```

This shows that you have the original file, as far as the list is correct. It is not a signature by Apple.  
All other disk images end with status 4.

## Expired certificates

The certificates of older downloads have expired. `xc-unpack` accepts them, but says so:

```text
checked: Apple signature, but the certificate has expired (certificate "Software Update", Apple Software Update CA, expired 2019-10-24)
```

The signature itself is valid. It is only unknown whether the file was signed before the certificate expired.

Some files contain a timestamp, which proves this. The message is then:

```text
checked: Apple signature, valid when signed on 2019-10-04 (certificate "Software Update", Apple Software Update CA, expired 2019-10-24)
```

## What is not checked

- `xc-unpack` does not check whether a certificate has been revoked.
- Packages inside a disk image are not checked. Extract them first, then check them.
- Do not change the file while `xc-unpack` runs, because it reads the file again after the check.

[Development](development.md#signatures) describes how the signatures are checked.
