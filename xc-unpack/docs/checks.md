# Checks

`info` always ends with `checked:` and `not checked:` lines; `-v` adds them to `ls` and `cat`.

| Format | Checked | Not checked |
|---|---|---|
| Xcode `.xip` | The table of contents, the headers of the chunks and (`ls`, `cat`, `x`, after the whole stream was read, unless `--no-verify`) the SHA-1 of `Content`. | `Metadata`, the signature. |
| XAR | The checksum of the table of contents (SHA-1 or SHA-256). `cat` and `x` check the checksum of the stored bytes of a member before they write anything, and the checksum of the decoded content of a compressed member after its last byte, unless `--no-verify`. A decoded size that is not the size in the table is an error. | The signature, other checksum kinds, members in `ls`. |
| Installer package | As XAR. `ls`, `cat` and `x` read the cpio archives of `Payload` and `Scripts` as a cpio archive of their kind. | The contents of the entries, the signature. |
| pbzx, pbze, pbzz | The integrity check of the compression of a chunk (xz: the check of the stream if it has one; zlib: the Adler-32), when the chunk is decoded. LZFSE has none. | |
| AEA | Raw segments and xz, zlib or LZFSE (`LZFSE=1`) streams. The headers and tables of all clusters. `ls`, `cat` and `x` check the SHA-256 of each segment they decode, unless `--no-verify`; that finds damage but does not authenticate. | The MACs and the signature unless you use `--verify-signature`. |
| Apple Archive | The structure of the records. | The contents (the format has no checksums). |
| cpio | The structure up to the trailer. | The checksums of the crc variant (`070702`). |
| gzip | The CRC-32 and the length of each member. | |
| xz | The integrity check of each block (CRC-32, CRC-64 or SHA-256), if the stream has one. | |
| bzip2 | The CRC-32 of each block and of the stream. | |
| MacBinary | The CRC-16 of the header. | The resource fork. |
| APFS | Structure checksums and sealed file system tree hashes. `x`, `cat` and `ls -s` also check sealed file data unless `--no-verify` is set. | The signature of the root hash. Unsealed volumes have no file data checksums. |
| UDIF | The block tables and the position of every block. | The CRC-32 of the data fork and of the blocks, the signature. |

`cat` writes while it decodes, so an error at the end (a gzip CRC, a late AEA segment) can leave
partial output.  
For XAR, `cat` checks the stored checksum before writing.  
It can only check the decoded checksum of a compressed member after writing the last byte.  
`x` checks what `cat` does.  
A cpio archive that is damaged at its end gives an error before the
first file is written; the other streams can leave completed files (see [`x`](formats.md#x)).

## APFS

The hashes of the file system tree on a sealed volume are always checked.  
`--no-verify` skips the file data hashes only. The tool reports a broken seal and does not check the signature of the root hash.  
Unsealed volumes have no file data checksums.

## Signatures

For a profile 0 `.aea`, `--verify-signature` checks the signing certificate chain to
Apple Root CA - G3, the ECDSA signature on the prologue and the message authentication codes (MACs)
of the root and every cluster header before writing output.  
The signed prologue anchors the chain of MACs.  
The keys are public in this profile.  
There is no time-stamp.  
The signer and intermediate may have expired, but the root must be valid now.

`info` reads no segment data.  
The other commands check each segment's MAC before decoding it and its SHA-256 after decoding.  
A request for one entry can finish without checking later segments.  
If a segment fails, the command exits with status 1 and earlier output remains.

For a `.xip` or `.pkg`, `--verify-signature` checks the following before the command runs.

- that the table of contents has an RSA signature over its SHA-1 or SHA-256 digest, made with the
  key of the first certificate in the table (a package may have only a CMS signature instead, see
  below);
- that this certificate chains to an Apple root built into the program (see
  [apple-roots](../../common/formats/third_party/apple-roots/README.md)) through the certificates in
  the table, and is Apple's software update signer: extended key usage 1.2.840.113635.100.4.1
  with Apple's marker extensions, as in Xcode `.xip` files and Command Line Tools packages, its
  variant "Development Update" with 1.2.840.113635.100.4.1.1 and a marker of its own (Xcode 11.4
  to 12.5 beta 3), or an older signer without markers under one of two intermediates that the
  program knows by their SHA-256: that of 2007 to 2015 (Xcode 3.2.6 and 4.2) and that of 2011 to
  2019 (Command Line Tools of 2013 to 2015, `.xip` files from Xcode 8 to the GM seeds of Xcode 11);
- that the CMS signature, if there is one, signs the same digest with a valid
  time-stamp token and a signer that passes the same chain check.  
  The authority of the token must
  chain to the same Apple root and have the extended key usage timeStamping.  
  A package without an
  RSA signature, such as the Command Line Tools for Xcode 27.3, passes only if its CMS signature
  has such a time-stamp token.  
  An RSA signature that does not verify is always an error;
- that the archived bytes of every member match the SHA-1 or SHA-256 of the table.  
  This reads
  the whole archive once more.

The certificates are checked at the time of the time-stamp token if the archive has one, so that
a signature stays valid after its certificate expired.  
Of the `.xip` files, only those of Xcode 10,
10.1, 10.2, 10.2.1, 10.3 and 11 have a token, not those of their beta versions.  
Without a token
(the other `.xip` files, packages before 2019), the signer and the intermediate may have expired,
if each was issued while its issuer was valid; the Apple root must be valid now.  
A certificate that is not yet valid is an error.  
The message says what was found:

```
checked: Apple signature (certificate "Software Update", Apple Software Update CA, valid until 2029-04-14)
checked: Apple signature, but the certificate has expired (certificate "Software Update", Apple Software Update CA, expired 2019-10-24)
checked: Apple signature, valid when signed on 2019-10-04 (certificate "Software Update", Apple Software Update CA, expired 2019-10-24)
```

With an expired certificate and no time-stamp, nothing shows when the file was signed.  
`-v` also says whether the RSA signature, the CMS signature or both were checked.

A missing signature, an untrusted signer, a signature that does not match and a damaged member
exit with status 1, a signature style that is not supported and every format but `.aea`, `.xip` and
`.pkg` with status 4.  
Nothing is written then; `x` does not create the target.

A disk image (UDIF, or a MacBinary file with one in its data fork) has no signature that this
program checks.  
With `--verify-signature` it passes if it is a known Xcode archive: the Xcode 1
to 3.2.x and Xcode 4 to 5.1.1 downloads that Apple did not sign in a way that can be checked.  
The program looks for the size of the file in a table built in from
[known-archives](../../common/formats/known-archives/README.md).  
Only if an entry has the size does
it hash the whole file, with the one algorithm of the entry (SHA-256 or SHA-1), before the command
runs.  
For a MacBinary file it looks up the data fork alone.  
A match prints

```
checked: Known archive (Xcode 3.1, 9M2199; SHA-256 matches, confirmed by xcodereleases)
```

It says that the file is the one that Apple released, as far as the hash list is right, and nothing
else about its contents.  
It is not an Apple signature.  
Any other disk image keeps the exit status 4 and the message above.  
A signed archive never goes through the table.  
The file must not change while the command runs; the command reads it again after the check.

Not checked: revocation (it needs the network), a file that changes between the signature check
and the command (the command reads the file again), and packages inside a disk image.  
Apple signs the table with SHA-1 digests, so the protection is that of SHA-1.  
Without the option, nothing changes.
