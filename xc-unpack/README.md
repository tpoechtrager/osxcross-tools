# xc-unpack

Shows what is inside Apple archive and disk image formats, and writes one entry or the decoded
stream to the standard output. It reads `.xip` and `.pkg` (XAR), `pbzx`, `.aea`, Apple Archive,
cpio, gzip, MacBinary (`.dmg.bin`) and UDIF disk images (`.dmg`) with HFS+ volumes. It never
writes archives or images and does not extract to a directory. It is a thin driver over the
readers in [../common/formats/](../common/formats/).

## Build

```sh
make                  # ./xc-unpack
make check            # the tests (needs Python 3)
./check_coding_style.sh
```

The build needs a C++11 compiler, GNU make and a C compiler. It uses liblzma, libdeflate and
libbz2, as xc-sdk-gen does (see
[../common/README.md](../common/README.md#variables-of-the-formats-library)). Windows binaries are
built with `make CXX=x86_64-w64-mingw32-g++`.

## Command line

```
xc-unpack [options] <command> <file> [arguments]
```

| Command | Meaning |
|---|---|
| `info <file>` | The format and its structure, and what was checked and what was not. |
| `ls <file> [-s]` | The entries, one line each. `-s` adds the SHA-1 of the content. |
| `cat <file> [<path>]` | One entry, or without a path the decoded stream, to the standard output. |
| `dump <image> <n>` | Partition `n` (from 0) of a disk image. |
| `bench <image> <threads>` | Reads the whole disk with that many threads and prints the speed. |
| `rsrc <image> <path>` | The raw resource fork of a file of the HFS+ volume. |

| Option | Meaning |
|---|---|
| `--format <name>` | Do not detect the format. The names are `xar`, `pbzx`, `aea`, `aar`, `cpio`, `gzip`, `gzip-cpio`, `macbinary`, `udif`, `xz` and `bzip2`. |
| `--no-verify` | Skip the optional checks of the data: the SHA-256 of AEA segments, and the checksum of a XAR member in `cat`. |
| `--raw` | `ls`: write paths and link targets as they are, without escapes. |
| `-v`, `--verbose` | After `ls` and `cat`, print what was checked and what was not to the standard error. |

The options can stand anywhere. `--` ends them.

## Formats and commands

The format is detected from the bytes, not from the name of the file. The tests are made in this
order, and the first that matches wins:

1. MacBinary: a header with a valid layout and CRC-16 (a MacBinary file can end with the trailer of
   the disk image inside it).
2. UDIF: the `koly` trailer in the last 512 bytes (the first bytes of a disk image are compressed
   data and can look like another format).
3. The magic number at the start: `xar!`, `pbzx`, `AEA1`, `AA01`, the cpio magics (`070707`,
   `070701`, `070702`), gzip (`1f 8b`), xz and bzip2.
4. A gzip file whose decoded bytes start with a cpio magic is a gzip-wrapped cpio archive, else a
   plain gzip stream.

A file that none of these matches is an unknown format. A file that matches but is damaged inside
is reported as recognized but unreadable. `--format` skips the detection.

Four wrappers are opened by the commands: gzip to cpio, AEA to Apple Archive, MacBinary to UDIF and
UDIF to HFS+. Other nesting is not followed: the members `Payload` and `Content` of a XAR archive
are opaque, and so is the cpio stream inside a pbzx file.

| Format | `info` | `ls` | `cat <path>` | `cat` | `dump`, `bench` | `rsrc` |
|---|---|---|---|---|---|---|
| XAR (`.xip`, `.pkg`) | yes | table of contents | stored members | no | no | no |
| pbzx | yes | no | no | decoded cpio stream | no | no |
| AEA | yes | Apple Archive inside | yes | decoded Apple Archive stream | no | no |
| Apple Archive | yes | yes | yes | no | no | no |
| cpio (odc, newc, crc) | yes | yes | yes | no | no | no |
| gzip, plain | yes | no | no | decoded stream | no | no |
| gzip with cpio | yes | cpio inside | yes | decoded cpio stream | no | no |
| MacBinary | yes | HFS+ of the image | yes (HFS+) | the data fork | yes | yes |
| UDIF | yes | HFS+ volume | yes (HFS+) | no | yes | yes |
| xz, bzip2 | no | no | no | no | no | no |

A command that the format does not have exits with status 4 and says so. Standalone xz and bzip2
streams are recognized and refused, because the decoders in `common/formats` take whole buffers.
Compressed members of a XAR archive (zlib, bzip2, xz, lzma) cannot be read yet: `cat` exits with
status 4 for them, and `ls -s` marks them.

### The listing

`ls` writes one line for each entry in the order of the archive. The fields are separated by tabs:

```
path  type  mode  uid  gid  mtime  size  link  [sha1]
```

`type` is `file`, `dir`, `symlink`, `hardlink` or `other`. `mode` is octal and has the permission
bits only (also setuid, setgid and sticky). `mtime` is in seconds since 1970. `size` is only given
for files, as stored: in a cpio archive of the new format the earlier links of a hard-linked file
have size 0 because the data is with the last link. `link` is the target of a symbolic link, or
for a `hardlink` the path of the file it refers to (in cpio the first path with the same device
and inode). A field that the format or the archive does not have is `-`. `sha1` is there with `-s`;
it is `ERROR <reason>` for content that cannot be read, and then the exit status is 2.

Control characters and backslashes in paths and link targets are written as `\xNN` and `\\`, so
that one entry is always one line. `--raw` writes them as they are.

The listing of an HFS+ volume (UDIF and MacBinary) keeps the columns of the former `image-tool`:

```
path  type  mode  uid  gid  mtime  size  linkInode  storage  extra
```

`mode` has the type bits as stored (`100644`), `linkInode` is the inode number of a hard link or
0, `storage` is `plain`, `decmpfs-attr`, `decmpfs-rsrc` or `unsupported`, and `extra` is the target
of a symbolic link, with `-s` the SHA-1 of a file, or `ERROR <reason>`. The line `volume '<name>'
...` goes to the standard error. HFS+ volumes use the first partition that holds one.

### `cat`

A path matches an entry if both are equal after removing a leading `./` and a trailing `/`. The
first entry with that path is used. A symbolic link is not followed: `cat` writes its target and a
newline. A directory is an error (status 1), and so is an entry that is not a regular file, a
symbolic link or a directory. In a cpio archive a hard link without data (new format) is read from
the first link that has data. XAR hard links read the original.

## Checks

`info` always ends with `checked:` and `not checked:` lines; `-v` adds them to `ls` and `cat`.

| Format | Checked | Not checked |
|---|---|---|
| XAR | The checksum of the table of contents (SHA-1 or SHA-256). `cat` checks the checksum of a member before it writes anything, unless `--no-verify`. | The signature, other checksum kinds, members in `ls`. |
| pbzx | The xz integrity check of a chunk, if it has one, when the chunk is decoded. | |
| AEA | The headers and tables of all clusters. `ls` and `cat` check the SHA-256 of each segment they decode, unless `--no-verify`; that finds damage but does not authenticate. | The MACs and the signature (they need keys). |
| Apple Archive | The structure of the records. | The contents (the format has no checksums). |
| cpio | The structure up to the trailer. | The checksums of the crc variant (`070702`). |
| gzip | The CRC-32 and the length of each member. | |
| MacBinary | The CRC-16 of the header. | The resource fork. |
| UDIF | The block tables and the position of every block. | The CRC-32 of the data fork and of the blocks, the signature. |

`cat` writes while it decodes, so an error at the end (a gzip CRC, a late AEA segment) can leave
data that was written before it. XAR members are the exception: their checksum is checked first.

## Exit status

| Status | Meaning |
|---|---|
| 0 | Success. |
| 1 | An error: a wrong command line, a file that cannot be read, a recognized format that is damaged, a missing entry, a checksum that does not match. Output that was written before the error stays. |
| 2 | `ls` finished but could not read the content of some entries. |
| 3 | Unknown format. |
| 4 | The command or a feature is not supported for the format. |

## Source layout

| Path | Contents |
|---|---|
| `src/detect/` | the detection of the format and the names of the formats |
| `src/handler/` | the commands of each format (`xar`, `pbzx`, `aea`, `aar`, `cpio`, `gzip`, `macbinary`, `udif`) and the helpers that they share |
| `src/listing/` | the lines of `ls` |
| `src/io/` | where the output goes |
| `src/program/` | the command line |
| `tests/` | unit tests per module; `tests/scripts/` writes the test data with Python (see [tests/README.md](tests/README.md)) |

## License

GPL-2.0-only, with an exception that allows linking with OpenSSL and LibreSSL; see
[COPYING](COPYING). It uses the code in [../common/](../common/) (same license).
