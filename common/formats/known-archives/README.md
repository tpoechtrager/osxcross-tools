# Known Xcode archives

Apple signed no Xcode archive before Xcode 6 in a way that the tools can check. These are the  
Xcode 1 to 3.2.x disk images and the disk images of Xcode 4 to 5.1.1, so `--verify-signature`  
refuses them. For these, xc-sdk-gen and xc-unpack recognize the exact file that Apple released by  
its size and hash. The table is built into the programs from [manifest.tsv](manifest.tsv). The  
repository holds no Apple file, only sizes, hashes, versions, builds and names.

A match says that the file is the one that Apple released, as far as the hash is right. It says  
nothing about the contents beyond that, and a hash is no signature: it only helps while the list  
itself is trusted.

```
Known archive: ok (Xcode 3.1, 9M2199; SHA-256 matches, confirmed by xcodereleases)
```

Signed archives (AEA, XIP, package and the signed disk images of Xcode 6 and later) never go  
through the table.

## Manifest

`manifest.tsv` has one line per archive and eight fields separated by tabs. Lines that start with  
`#` are comments.

| Field | Meaning |
|---|---|
| size | The size of the whole file in bytes (of the data fork for a MacBinary file) |
| SHA-256 | 64 lower case hexadecimal digits, or `-` |
| SHA-1 | 40 lower case hexadecimal digits, or `-` |
| product | `Xcode` or `Xcode Tools` |
| version | The release, such as `3.1` or `4.5.2` |
| build | The build number, such as `9M2199` |
| sources | Who confirms the hash: `own`, `xcr` or `own,xcr` |
| file name | Information only. A file is never found by its name |

`own` is the SHA-256 from a checksum list of the files that were downloaded from Apple. `xcr` is  
the SHA-1 that [xcodereleases](https://xcodereleases.com/data.json) lists for the release.  
An entry has at least one hash.

## Lookup

`checkKnownArchive()` in `formats/archive/known-archives.h` looks for the size of the file in the  
table by binary search. If no entry has the size, nothing is read. Otherwise it hashes the whole  
file with the one algorithm of the entries of that size, SHA-256 if the entry has one, else SHA-1,  
and compares the digest. It never computes both. The input must not change while it is read.

`checkKnownDiskImage()` is the entry point of the tools for disk images. For a MacBinary file  
(`image.dmg.bin`) it looks up the data fork, with the size and the hash of the fork alone, never  
the file as a whole. xcodereleases lists the fork of such a download (Xcode Tools 1.5). The result  
line then ends with `; data fork of a MacBinary file`. The header and the resource fork are not  
covered by the hash.

`make-table.sh` checks the manifest when it builds the table, and fails if the entries of one  
size need different algorithms, if a hash occurs twice or if a line is malformed.

## Build

`known-archives.mk`, included by `formats/external.mk`, runs `make-table.sh manifest.tsv  
<output dir>` whenever the `formats` library is built. It writes  
`common/obj/known-archives/known-archives.inc` with the entries sorted by size, and only when its  
contents change. It needs only a POSIX shell, `awk` and `sort`.

## Regenerate the manifest

`generate-manifest.py` (Python 3.4 or later) writes the manifest from four inputs. They stay  
outside the repository.

| Option | Input |
|---|---|
| `--checksums <file>` | SHA-256 of each archive in `sha256sum` format |
| `--sha1 <file>` | SHA-1 of the same files in `sha1sum` format |
| `--sizes <file>` | The size in bytes and the name of each file, separated by a tab |
| `--releases <file>` | `data.json` of xcodereleases.com |

```sh
python3 -I generate-manifest.py --checksums checksums.txt --sha1 sha1.txt \
    --sizes sizes.tsv --releases data.json
```

The script treats a file as release X only if its SHA-1 is the SHA-1 that xcodereleases lists for  
X. A file that matches no release is not added and is printed with its name and size. A release  
before Xcode 6 that xcodereleases lists with a SHA-1 and a size, and that no file has, is added with  
its SHA-1 alone (`xcr`). It stops if two entries of one size would need different hashes.

`check-known-archives.sh` tests both scripts with small synthetic inputs. `make check` in  
`common/` runs it.
