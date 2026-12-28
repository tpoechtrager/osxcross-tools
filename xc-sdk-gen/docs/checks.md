# Checking downloads

- [Checksums](#checksums)
- [Signatures](#signatures)
- [Which downloads can be checked?](#which-downloads-can-be-checked)
- [Expired certificates](#expired-certificates)
- [What is not checked](#what-is-not-checked)

## Checksums

Newer downloads contain checksums, and `xc-sdk-gen` compares them while it reads.  
If the download is damaged, it prints an error and writes no tarball.

| Download | What is compared |
|---|---|
| `.xip` | The whole contents |
| `.aea` | The parts that are read. Use `--full-scan` to read everything. |
| Command Line Tools | The packages that are read and have a SHA-1 |
| `.dmg` of Xcode | Only the packages in Xcode 4.1 and 4.2. Use `--verify-signature` for the others. |

A checksum finds damage, but it does not prove that the file comes from Apple.

## Signatures

`--verify-signature` requires a valid signature from Apple:

```sh
./xc-sdk-gen --verify-signature -p macos -o sdks Xcode_27.3.xip
```

If the check fails, `xc-sdk-gen` ends with status 1 and leaves no tarball behind.  
The option also works with `--list`, but for Xcode 6 and 7, only the names of the files are checked then.  
It cannot be combined with `--no-verify`.

## Which downloads can be checked?

| Download | Check |
|---|---|
| Xcode 8 and later (`.xip`, `.aea`) | Apple's signature |
| Xcode 6 and 7 | Apple's signature of `Xcode.app`, which covers the files of the SDKs |
| Xcode 1 to 5.1.1 | A list of known downloads, because these versions have no suitable signature |
| Command Line Tools | Apple's signature of every package |
| Installed Xcode or Command Line Tools | Not possible |

For Xcode 1 to 5.1.1, `xc-sdk-gen` compares the hash of the whole file with a built-in [list](../../common/formats/known-archives/README.md):

```text
Known archive: ok (Xcode 3.1, 9M2199; SHA-256 matches, confirmed by xcodereleases)
```

This shows that you have the original file, as far as the list is correct. It is not a signature by Apple.

## Expired certificates

The certificates of older downloads have expired. `xc-sdk-gen` accepts them and says so:

```text
Apple signature: ok, but the certificate has expired (certificate "Software Update", Apple Software Update CA, expired 2019-10-24)
```

The signature is still valid. It only does not prove that the file was signed before the certificate expired.  
Some downloads contain a timestamp, which proves it. The message then contains `valid when signed on` with the date.

## What is not checked

- `xc-sdk-gen` does not check whether a certificate has been revoked.
- With an `.aea`, the parts that are not read are not checked.
- With Xcode 6 and 7, only the files of the SDKs are checked. Permissions and the rest of the image are not.
- Do not change the file while `xc-sdk-gen` runs, because it reads some parts twice.

[How the signatures are checked](implementation.md#signatures) has the details.
