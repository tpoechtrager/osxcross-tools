# xc-unpack

Shows what is inside Apple archive and disk image formats, writes one entry or the decoded
stream to the standard output, and extracts the entries into a new directory. It reads `.xip` and
`.pkg` (XAR), `pbzx`, `.aea`, Apple Archive, cpio, gzip, MacBinary (`.dmg.bin`) and UDIF disk
images (`.dmg`) with HFS+ volumes. It never writes archives or images. It is a thin driver over the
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
| `x <file> -C <dir> [--] [<path>...]` | Extracts the entries, or those at the paths, into a new or empty directory (see [`x`](#x)). |
| `cat <file> [<path>]` | One entry, or without a path the decoded stream, to the standard output. |
| `dump <image> <n>` | Partition `n` (from 0) of a disk image. |
| `bench <image> <threads>` | Reads the whole disk with that many threads and prints the speed. |
| `rsrc <image> <path>` | The raw resource fork of a file of the HFS+ volume. |

| Option | Meaning |
|---|---|
| `--format <name>` | Do not detect the format. The names are `xar`, `pbzx`, `aea`, `aar`, `cpio`, `gzip`, `gzip-cpio`, `macbinary`, `udif`, `xz` and `bzip2`. |
| `--no-verify` | Skip the optional checks of the data: the SHA-256 of AEA segments, and the checksum of a XAR member in `cat`. |
| `--raw` | `ls`: write paths and link targets as they are, without escapes. |
| `-C <dir>` | `x`: the target directory. |
| `--max-size <bytes>` | `x`: stop when more than that many bytes of file data would be written (default 68719476736, 64 GiB). |
| `-j <n>`, `--jobs <n>` | `x`, `ls`, `cat`: the threads that decode AEA segments and pbzx chunks (default: the processors, at most 8). The output is the same with any number; writing stays on one thread. |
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

| Format | `info` | `ls` | `cat <path>` | `cat` | `dump`, `bench` | `rsrc` | `x` |
|---|---|---|---|---|---|---|---|
| XAR (`.xip`, `.pkg`) | yes | table of contents | stored members | no | no | no | stored members |
| pbzx | yes | no | no | decoded cpio stream | no | no | no |
| AEA | yes | Apple Archive inside | yes | decoded Apple Archive stream | no | no | yes |
| Apple Archive | yes | yes | yes | no | no | no | yes |
| cpio (odc, newc, crc) | yes | yes | yes | no | no | no | yes |
| gzip, plain | yes | no | no | decoded stream | no | no | no |
| gzip with cpio | yes | cpio inside | yes | decoded cpio stream | no | no | yes |
| MacBinary | yes | HFS+ of the image | yes (HFS+) | the data fork | yes | yes | yes (HFS+) |
| UDIF | yes | HFS+ volume | yes (HFS+) | no | yes | yes | yes (HFS+) |
| xz, bzip2 | no | no | no | no | no | no | no |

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
for files, as stored, with one exception. In a cpio archive of the new format the data of a
hard-linked file is with one link and the others have size 0 in the archive. `ls` reads such an
archive twice and shows the size of the data for them, and with `-s` its hash. If it cannot tell
which link has the data (several links have data), it shows the size of the header. `link` is the target of a symbolic link, or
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

### `x`

```sh
xc-unpack x Xcode_27.3.aea -C Xcode-27.3
xc-unpack x Payload -C out -- usr/include   # only the entries at and below usr/include
```

The target `<dir>` must not exist (its parent must) or be an empty directory, and it must not be  
a symbolic link. Anything else is an error before anything is written. `x` never writes to a  
directory that has files. The paths select entries by whole components: `a` selects `a` and  
`a/b`, not `ab`. A path that matches no entry is an error. A leading `./` of a name or path is  
ignored.

What is refused or not taken over:

| Archive | Result |
|---|---|
| An absolute name, or a name with an empty, `.` or `..` component, a NUL, or a component of more than 255 bytes | Error. All names are checked, also those that are not selected. For cpio and XAR before the first write. |
| The same path twice, a file where a directory is, names that the file system treats as one (case, Unicode form) | Error ("collides"). Nothing is overwritten. |
| Device, FIFO, socket or other type | Error, if selected. |
| setuid, setgid and sticky bits | Not set. The other permission bits are, with the umask removed. |
| Owner and group | Not set. |
| Extended attributes, resource forks, flags, HFS+ compression attributes | Not written. Compressed HFS+ files are written decompressed. |
| A time that the archive does not have (AEA) | The time of the extraction. |
| XAR members that are compressed | Status 4 ("not supported"), before anything is written. |
| More than `--max-size` bytes, 50 million entries, a path deeper than 1024 components, more than 1 GiB of names that have to be kept (directories and symbolic links), a link target of more than 64 KiB | Error. |

Hard links are written as copies. In cpio archives of the new format the data is with one link;  
the other links get a copy of it, also if the link that has it is not selected, and every copy  
counts for `--max-size`. In the cpio stream of an Xcode `.xip` only the first link has data. The  
later links have the size of the file but the bytes `NULLcanary` and zeros (`cpio -i` of Apple  
replaces them by links). `x` gives them the data of the first link. In other archives in which  
every link has data, each link keeps its own. A link without data in a group in which several links have data is an  
error, because it is not known which data it should get. A XAR hard link must refer to one entry  
that holds the data, not to a symbolic link, a directory, an id that does not exist or another  
link.

Directories that only hold an entry get the mode 0700. A directory that has an entry of its own  
gets its mode and time after everything else is written, deepest first, so that a mode without  
access does not stop the entries below it. Symbolic links are created last, with the target as  
stored. A link can point outside of the extracted tree (`../x`, `/etc`). `x` never follows a  
link while it writes, but a program that later opens a path through such a link leaves the tree.

If `x` fails, the file that was being written is removed. Files that were completed stay, the  
directories keep the mode 0700 and the time of the creation, and the symbolic links are missing.  
cpio finds the errors of the gzip stream in a first pass before it writes. The streams of Apple  
Archive and AEA are read once, so that a damaged segment stops them in the middle. A XAR member  
is checked before its file is created. The target is only for extraction: nothing in it is  
changed or deleted when it was not empty or `x` failed before the first write.

`x` assumes that nothing else changes the target directory while it runs. Another process that  
moves or replaces directories in it can make it write elsewhere.

`x` ends with a line on the standard error such as  
`Extracted 126208 files, 30087 directories, 11257 symbolic links (10.4 GB) in 1 min 4 s`, and a  
note if setuid, setgid or sticky bits were not set. After a failure these lines need `-v`. On a  
terminal that understands ANSI escape sequences, a progress line is rewritten in place while it  
writes: the percent of the input that was read, the files and the bytes written, and the speed.

Windows: `x` is refused as a whole (status 4). The tool builds.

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
`x` checks what `cat` does. A cpio archive that is damaged at its end gives an error before the
first file is written; the other streams can leave completed files (see [`x`](#x)).

## Exit status

| Status | Meaning |
|---|---|
| 0 | Success. |
| 1 | An error: a wrong command line, a file that cannot be read, a recognized format that is damaged, a missing entry, a checksum that does not match, an extraction that failed. Output that was written before the error stays. |
| 2 | `ls` finished but could not read the content of some entries. |
| 3 | Unknown format. |
| 4 | The command or a feature is not supported for the format. |

## Source layout

| Path | Contents |
|---|---|
| `src/detect/` | the detection of the format and the names of the formats |
| `src/extract/` | `x`: the checks of names and the extractor, which writes a tree into a new directory and knows nothing of the formats |
| `src/handler/` | the commands of each format (`xar`, `pbzx`, `aea`, `aar`, `cpio`, `gzip`, `macbinary`, `udif`) and the helpers that they share, among them the session of `x` |
| `src/listing/` | the lines of `ls` |
| `src/io/` | where the output goes |
| `src/program/` | the command line |
| `tests/` | unit tests per module; `tests/scripts/` writes the test data with Python (see [tests/README.md](tests/README.md)) |

## License

GPL-2.0-only, with an exception that allows linking with OpenSSL and LibreSSL; see
[COPYING](COPYING). It uses the code in [../common/](../common/) (same license).
