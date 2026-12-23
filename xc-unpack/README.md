# xc-unpack

Shows what is inside Apple archive and disk image formats, writes one entry or the decoded
stream to the standard output, and extracts the entries into a directory. It reads `.xip` and
`.pkg` (installer packages, XAR), `pbzx`, `.aea`, Apple Archive, cpio, gzip, xz, bzip2, MacBinary
(`.dmg.bin`), UDIF disk images (`.dmg`) with HFS+ or APFS volumes and APFS containers without an  
image around them (the cryptexes of macOS and iOS). It never writes archives or images. It is a thin  
driver over the readers in [../common/formats/](../common/formats/).

## Build

```sh
make                  # ./xc-unpack
make check            # the tests (needs Python 3)
./check_coding_style.sh
```

`make fuzz` builds the libFuzzer target of [fuzz/](fuzz/), which runs the commands of the tool on  
its input; it needs Clang. The input format is described in  
[fuzz/fuzz-tool.cpp](fuzz/fuzz-tool.cpp), the targets of the readers are in  
[../common/fuzz/](../common/fuzz/README.md).

```sh
make fuzz
make -C fuzz corpus
fuzz/obj/fuzz-tool -timeout=10 -rss_limit_mb=2048 -max_total_time=300 /tmp/tool-corpus \
  fuzz/obj/corpus/tool
```

The build needs a C++11 compiler, GNU make and a C compiler. It uses liblzma, libdeflate and
libbz2, as xc-sdk-gen does (see
[../common/README.md](../common/README.md#variables-of-the-formats-library)). Windows binaries are
built with `make CXX=x86_64-w64-mingw32-g++`.

`make LZFSE=1` adds the LZFSE library of Apple (release 1.0, downloaded and checked like the
others). Without it the tool does not read LZFSE data (see [LZFSE and LZVN](#lzfse-lzvn-and-lzbitmap)).

## Command line

```
xc-unpack [options] <command> <file> [arguments]
```

| Command | Meaning |
|---|---|
| `info <file>` | The format and its structure, and what was checked and what was not. |
| `ls <file> [-s]` | The entries, one line each. `-s` adds the SHA-1 of the content. |
| `x <file> [-C <dir>] [-f] [--] [<path>...]` | Extracts the entries, or those at the paths, into a directory (see [`x`](#x)). |
| `cat <file> [<path>]` | One entry, or without a path the decoded stream, to the standard output. |
| `dump <image> <n>` | Partition `n` (from 0) of a disk image. |
| `bench <file> <threads>` | Decodes the whole disk of an image, or the content of a `.xip` or AEA file, with that many threads and prints the speed. Writes nothing. AEA: checks the SHA-256 of the segments unless `--no-verify`. `.xip`: does not compute the SHA-1 of `Content`. |
| `rsrc <image> <path>` | The raw resource fork of a file of the HFS+ or APFS volume. |

| Option | Meaning |
|---|---|
| `--format <name>` | Do not detect the format. The names are `xar`, `xip`, `pbzx`, `aea`, `aar`, `cpio`, `gzip`, `gzip-cpio`, `xz`, `xz-cpio`, `bzip2`, `bzip2-cpio`, `pkg`, `macbinary`, `udif` and `apfs`. |
| `--no-verify` | Skip the optional checks of the data: the SHA-256 of AEA segments, the checksums of a XAR member in `cat` and `x`, and the hashes of the file data of a sealed APFS volume. |
| `--volume <name or number>` | `ls`, `cat`, `x`, `rsrc`: the APFS volume, see [APFS](#apfs). |
| `--verify-signature` | `info`, `ls`, `cat`, `x` of a `.aea`, `.xip` or `.pkg`: require Apple's signature before the command writes anything. For a `.dmg` or `.dmg.bin`: require a [known Xcode archive](../common/formats/known-archives/README.md) (see [Signatures](#signatures)). Not with `--no-verify`. |
| `--raw` | `ls`: write paths and link targets as they are, without escapes. |
| `-C <dir>` | `x`: the target directory. Default: the current directory. It is created if it does not exist, and it may have content. |
| `-f` | `x`: replace an existing file or symbolic link of the target. Without it, an existing name is an error. |
| `--max-size <bytes>` | `x`: stop when more than that many bytes of file data would be written (default 68719476736, 64 GiB). |
| `-j <n>`, `--jobs <n>` | `x`, `ls`, `cat`: the threads that decode AEA segments and pbzx chunks (default: the processors, at most 8). `x` of a disk image: the threads that decode, create and write the files, each in another directory; `-j 1` starts none. The other formats write with one thread. The result is the same with any number. |
| `-v`, `--verbose` | After `ls` and `cat`, print what was checked and what was not to the standard error. `x`: one line for each entry when it is complete (see [`x`](#x)). |

The options can stand anywhere. `--` ends them.

## Formats and commands

The format is detected from the bytes, not from the name of the file. The tests are made in this
order, and the first that matches wins:

1. MacBinary: a header with a valid layout and CRC-16 (a MacBinary file can end with the trailer of
   the disk image inside it).
2. UDIF: the `koly` trailer in the last 512 bytes (the first bytes of a disk image are compressed
   data and can look like another format).
3. An APFS container without an image around it: `NXSB` at offset 32 and a valid checksum of the  
   first block. It is tested before the magic numbers, which its checksum can look like.
4. The magic number at the start: `xar!` (an Xcode `.xip` if the stored member `Content` starts with  
   `pbzx`, an installer package if the table of contents has a file `Distribution` or `Payload` at  
   the top level or a file `Payload` in a top level directory `<name>.pkg`), `pbzx` (also `pbze`,  
   `pbzz`, `pbz4` and `pbzb`, the same layout with other compressions), `AEA1`, `AA01`, the cpio  
   magics (`070707`, `070701`, `070702`), gzip (`1f 8b`), xz and bzip2.
5. A gzip, xz or bzip2 file whose decoded bytes start with a cpio magic is a compressed cpio
   archive (`gzip-cpio`, `xz-cpio`, `bzip2-cpio`), else a plain stream.

A file that none of these matches but has `NXSB` at offset 32 is a damaged APFS container. Any other  
file that none of these matches is an unknown format. A file that matches but is damaged inside
is reported as recognized but unreadable. `--format` skips the detection.

An Xcode `.xip` is a XAR archive with a stored member `Content` (a pbzx stream of an odc cpio
archive, the `Xcode.app` tree) and a `Metadata` member. The commands work on the cpio entries of
`Content`, and `x` does what Archive Utility does. `Metadata` is not read. `--format xar` treats the
file as a plain XAR archive and lists the members.

The commands open gzip, xz and bzip2 streams containing cpio, pbz streams containing cpio or Apple  
Archive, AEA files containing Apple Archive, MacBinary files containing UDIF and UDIF images  
containing HFS+ or APFS. Within XAR, they open the cpio archive in Xcode's `Content` and the installer  
members `Payload` and `Scripts` described below. Other members stay opaque.

| Format | `info` | `ls` | `cat <path>` | `cat` | `dump` | `bench` | `rsrc` | `x` |
|---|---|---|---|---|---|---|---|---|
| Xcode `.xip` | yes | cpio entries of `Content` | yes | the cpio stream | no | yes | no | yes |
| Installer package (`.pkg`) | yes | members, and the trees of `Payload` and `Scripts` | yes | no | no | no | no | members and trees |
| XAR, any other | yes | table of contents | members | no | no | no | no | members |
| pbzx, pbze, pbzz | yes | cpio or Apple Archive inside | yes | decoded stream | no | no | no | yes |
| AEA | yes | Apple Archive inside | yes | decoded Apple Archive stream | no | yes | no | yes |
| Apple Archive | yes | yes | yes | no | no | no | no | yes |
| cpio (odc, newc, crc) | yes | yes | yes | no | no | no | no | yes |
| gzip, xz, bzip2, plain | yes | no | no | decoded stream | no | no | no | no |
| gzip, xz, bzip2 with cpio | yes | cpio inside | yes | decoded cpio stream | no | no | no | yes |
| MacBinary | yes | volume of the image | yes | the data fork | yes | yes | yes | yes |
| UDIF | yes | HFS+ or APFS volume | yes | no | yes | yes | yes | yes |
| APFS container | yes | APFS volume | yes | no | no | no | yes | yes |

A command that the format does not have exits with status 4 and says so. A standalone xz or bzip2
file is handled as a gzip file is: `cat` writes the decoded stream (several streams one after the
other, and xz padding between them, are read as one), and if the decoded bytes are a cpio archive,
`ls`, `cat <path>` and `x` work on its entries.

The blocks of a UDIF image can be raw, zero, ignore, zlib, bzip2, ADC, LZMA (type `ULMO`, an xz
stream) and, with `LZFSE=1`, LZFSE (`ULFO`). An image with a block of another type is refused when
it is opened.

### LZFSE, LZVN and LZBITMAP

LZVN is always read: HFS+ and APFS files of the decmpfs types 7 (data in the attribute) and 8 (in the  
resource fork), and no other format here uses it on its own. The stored types 9 and 10 and the  
LZBITMAP types 13 and 14 are read as well and need no library. LZFSE needs a build with `LZFSE=1` (default: off). It is the compression  
of Apple Archive streams (`aa archive` uses it by default, `pbze`), of AEA files (compression `e`),  
of ULFO disk images and of HFS+ and APFS files of the decmpfs types 11 and 12. Without the library, commands  
that need to decode LZFSE exit with status 4 and name the build option. On an otherwise readable  
HFS+ or APFS volume, `ls` can list the metadata without decoding the files. If a file needs LZFSE, `ls -s`  
marks it with `ERROR` and exits with status 2. It also does this for unknown decmpfs types. For  
these types `cat` and `x` exit with status 1.

Files produced by `aa archive` on macOS 26 with compression enabled use a chunked layout like pbzx.  
The first four bytes identify the compression. `xc-unpack` reads `pbzx` (xz), `pbzz` (zlib) and,  
with `LZFSE=1`, `pbze` (LZFSE). It recognizes `pbz4` (LZ4) and `pbzb` (LZBITMAP), but cannot decode  
their compressed chunks.

This layout was inferred from files produced by `aa`. The reader uses the sizes recorded for each  
chunk. It does not require a fixed chunk size.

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

The two directories in which HFS+ keeps the targets of hard links, `HFS+ Private Data` and  
`.HFS+ Private Directory Data` (both directly below the root), are not listed, as in macOS. A hard  
link of a file has its data and attributes. A hard link of a directory is listed as a directory  
with the entries of its target under each link, its `linkInode` not 0, and `x` writes a copy of the  
tree for each. A missing target, a directory that contains itself and more than 4194304 entries  
below such links are errors. No volume with a hard-linked directory was available; the layout is  
that of Apple's HFS sources.

`x` of a disk image writes the first selected path of a file with hard links and makes the other  
paths hard links to it, after all files are written and before the symbolic links, so their  
mode and time are those of the one file. `--max-size` counts the data of such a file once. Where  
the file system cannot make a link (`EPERM`, `ENOTSUP`, `EMLINK`, `EXDEV`), `x` writes a copy,  
which counts against `--max-size` again, and the summary tells both numbers. A file that its  
owner may not read (after the umask) is written at each path. After an error no hard link is  
made. The archive formats other than disk images write a copy for each link.

### APFS

`info`, `ls`, `cat`, `x` and `rsrc` work on the volumes of a container in a partition of a disk image,  
or in a file of its own. An image with an HFS+ volume and an APFS container shows the HFS+ volume and  
says so; `--volume` selects an APFS volume.

`info` lists the volumes with their number, name, role, case sensitivity, encryption and seal. With  
one volume that can be read, the commands take it. With several, they exit with status 4 and list  
them, and `--volume` takes a name or a number of the list. A container that cannot be read is  
named on standard error if another one in the image can.

```sh
xc-unpack ls Runtime.dmg
xc-unpack x os.dmg --volume 0 -C out
```

The listing has the columns of HFS+. The entries of a directory come in the byte order of their  
names. `rsrc` writes the stored fork (of a compressed file the compressed data) and fails for a file  
without one.

A small image can have files of any size, because holes and blocks that are used more than once take  
no space. `ls -s` reads at most 64 GiB plus 64 times the size of the container. Files beyond that have  
an error in place of the SHA-1, and the exit status is 2.

Encrypted volumes, Fusion drives, GUID partition tables with sectors of 4096 bytes, volumes sealed  
with SHA-512/256 and volumes that are to be reverted to a snapshot are refused with status 4.  
Snapshots are not listed. Files whose content is not in the image (dataless) are listed, but not  
read. If the newest checkpoint of a container cannot be used, the commands take an older one and  
warn about it.

A sealed volume has hashes. The hashes of the file system tree are always checked. `x`, `cat` and  
`ls -s` also check the hashes of the file data, unless `--no-verify`. The signature of the root hash  
is not checked. A broken seal (the volume was changed after sealing) is reported.

### Installer packages

A `.pkg` is a XAR archive. It is a flat component package (`Bom`, `PackageInfo`, `Payload`,  
`Scripts` at the top level) or a product archive (`Distribution`, `Resources/` and a directory  
`<name>.pkg/` with those members for each component). `ls`, `cat <path>` and `x` show it as `pkgutil  
--expand-full` expands it: the members are files, and a `Payload` or `Scripts` member that is a cpio  
archive is a directory of that name with the tree of the archive.

```
Bom  PackageInfo  Payload/usr/bin/tool  Scripts/postinstall          (flat package)
Distribution  Resources/...  Foo.pkg/Bom  Foo.pkg/Payload/Applications/...   (product archive)
```

- A `Payload` or `Scripts` member is a cpio archive if its bytes are pbzx, gzip, xz or bzip2 with
  a cpio archive in them, or a cpio archive. It is looked for at the top level and in the top
  level directories `<name>.pkg`. Any other content stays a file. A member that starts like a
  gzip, xz, bzip2 or pbzx stream that cannot be decoded is an error. A member that the XAR
  archive stores compressed stays a file, because the cpio archive cannot be read from it in
  place.
- The directory of a cpio archive gets its mode, owner and time from its entry `.` wherever it  
  occurs. If there is no such entry, `ls` lists the directory last with mode 755, owner and group  
  0 and the time of the XAR member.
- Before writing, `x` checks the cpio archives and selected XAR members, including data ranges,  
  sizes and checksums. It checks symbolic link targets and exact path conflicts and counts all  
  selected file data, including hard link copies, against `--max-size`. It decodes compressed  
  members again when writing. The [extraction rules](#x) apply to every entry.
- `--format xar` shows the members of the package as they are, `--format pkg` forces this view.
  A `.xip` is not a package.

### `.xip` and pbzx

A pbzx file is read as the `Content` of a `.xip` is, if its decoded bytes are a cpio archive (`info`  
tells it): `ls`, `cat <path>` and `x` work on the cpio entries, `cat` writes the decoded stream. If  
they are an Apple Archive stream (the file of `aa archive -a lzma`, or `-a lzfse` or `-a zlib` for  
`pbze` and `pbzz`), the commands work on its entries as for an `.aar` file. If the content is  
something else, they exit with status 4 and `cat` still writes the stream. The `NULLcanary` rule  
below applies to odc archives. For standalone pbz streams containing newc or crc archives, `x`  
uses two passes so a selected hard link can precede the entry with the data.

`ls`, `cat <path>` and `x` read the pbzx chunks in order, `-j` of them on several threads, and the cpio  
entries on one. `cat` without a path writes the decoded cpio stream. In the cpio archive of a `.xip`  
only the first link of a hard-linked file has the data. The later links have `NULLcanary` and zeros.  
`x` copies the data of the first link into each later link, as `cpio -i` of Apple does. If the first  
link is not selected, `x` decodes the chunks that hold its data once more after it has read the  
archive, and writes the data to the selected links. A link without data before the first link is an  
error. `cat <path>` of a later link writes the data of the first link, as `x` would. `ls` and `cat`  
without a path show the bytes of the later links as they are stored.  
Because the stream is read once, a damaged chunk stops `x` in the middle, as with AEA, and the  
entries that were written stay. The SHA-1 of `Content` in the table of contents is checked after the  
whole stream was read (`--no-verify` skips it). A mismatch is an error at the end, and the extracted  
files stay.

### `cat`

A path matches an entry if both are equal after removing a leading `./` and a trailing `/`. The
first entry with that path is used. A symbolic link is not followed: `cat` writes its target and a
newline. A directory is an error (status 1), and so is an entry that is not a regular file, a
symbolic link or a directory. In a cpio archive a hard link without data (new format) is read from
the first link that has data, and a later link with `NULLcanary` and zeros (`.xip`) from the first
link. For Apple Archive hard links without data see [`x`](#x). XAR hard links read the original.

### `x`

```sh
xc-unpack x Xcode_27.3.aea -C Xcode-27.3
xc-unpack x Payload -C out -- usr/include   # only the entries at and below usr/include
xc-unpack x Payload -f                      # into the current directory, replacing files
```

The target `<dir>` is the current directory without `-C`. If it does not exist, it is created  
(its parent must exist). If it exists, it must be a directory and not a symbolic link; `x` enters  
it and writes into it. A symbolic link in the path of `<dir>` (`link/` or `link/sub`) is followed  
as the system does it; the rule below applies inside the target. The paths select entries by  
whole components: `a` selects `a` and `a/b`, not `ab`. A path that matches no entry is an error.  
A leading `./` of a name or path is ignored.

### Into a directory that has content

- A directory that exists is entered. Its mode and time are never set, also if the archive has an  
  entry for it, and neither are those of the target itself. Writing a file changes the time of its  
  directory, as it always does.
- An existing file or symbolic link at a path that the archive writes is an error ("exists; use  
  `-f` to replace it"). With `-f` it is replaced: the new file is written under a temporary name  
  (`.xc-unpack-` and 16 hex digits) in the same directory with its mode and time, and renamed over  
  the old one, so that the old entry stays until the new one is complete. A symbolic link is made  
  the same way. Other names of an existing hard-linked file keep their data; only the name is  
  replaced.
- Never replaced, also with `-f`: a directory (not by a file, a file not by a directory), a FIFO,  
  socket or device, and the input file. The input is compared by device and inode with the file  
  that was opened, and with the symbolic link that it was named through, so that `x` run in the  
  directory of the archive does not destroy it. If the input cannot be identified, `x` refuses a  
  target that exists.
- A symbolic link that exists in a path (`a` is a link and the archive has `a/b`) is an error,  
  also with `-f`. `x` never writes through a link, also not one that was there before.
- A name that the file system finds but that the directory did not have in its list is another  
  spelling of an existing name (case, Unicode form) and an error, with and without `-f`. HFS+  
  stores names decomposed, so a composed name of the archive over an existing name that was written  
  composed can be refused there. This was tested on APFS only.
- Two entries of the archive for one name are an error with and without `-f`, also over an  
  existing name. Installer packages catch exact conflicts before writing. Other formats and  
  collisions that depend on the file system can leave the first entry in place. The 1 GiB limit  
  for retained names includes existing directory contents, the package path index and an allowance  
  for hard link records across all package components.
- For cpio, XAR and installer packages every selected destination is checked in a first pass, before  
  anything is created: an existing name without `-f`, a type that does not fit, a link in a path.  
  Apple Archive, AEA, HFS+ and APFS are read once and stop at the entry. A target that does not exist is  
  created after the first pass.
- If `x` fails, files that were completed and names that were replaced stay as they are, and names  
  that were not reached are unchanged. The file that was being written and its temporary file are  
  removed, and with several threads also what this run already created for later entries. Nothing  
  else is rolled back. A rename that fails with an I/O error (on a network file  
  system, for example) can leave either the old or the new entry.

What is refused or not taken over:

| Archive | Result |
|---|---|
| An absolute name, or a name with an empty, `.` or `..` component, a NUL, or a component of more than 255 bytes | Error. All names are checked, also those that are not selected. For cpio and XAR before the first write. |
| The same path twice, a file where a directory is, names that the file system treats as one (case, Unicode form) | Error ("collides"). |
| Device, FIFO, socket or other type | Error, if selected. |
| setuid, setgid and sticky bits | Not set. The other permission bits are, with the umask removed. |
| Owner and group | Not set. |
| Extended attributes, resource forks, flags, HFS+ compression attributes | Not written. Compressed HFS+ and APFS files are written decompressed. |
| A time that the archive does not have (AEA) | The time of the extraction. |
| A XAR member with an encoding that is not zlib, bzip2, xz, lzma or stored | Status 4 ("not supported"), before anything is written. |
| More than `--max-size` bytes, 50 million entries, a path deeper than 1024 components, more than 1 GiB of names and related records that have to be kept, a link target of more than 64 KiB | Error. |

Hard links are written as copies. In cpio archives of the new format the data is with one link; the  
other links get a copy of it, also if the link that has it is not selected, and every copy counts  
for `--max-size`. In the cpio stream of an Xcode `.xip` only the first link has data. The later  
links have the size of the file but the bytes `NULLcanary` and zeros (`cpio -i` of Apple replaces  
them by links). `x` gives them the data of the first link, also if that link is not selected (see  
[`.xip` and pbzx](#xip-and-pbzx)). In other archives in which every link has  
data, each link keeps its own. A link without data in a group in which several links have data is an  
error, because it is not known which data it should get. A XAR hard link must refer to one entry  
that holds the data, not to a symbolic link, a directory, an id that does not exist or another link.

In an Apple Archive (also in pbzx or AEA), the file records with the same hard link cluster (the  
field `HLC`) are links of one file. `x` gives a record without data (no `DAT` field) the data of  
the record of its cluster that has it, before or after it, also if that one is not selected. If the  
data is needed after it was passed, `x` reads the part of the archive that holds it a second time  
and decodes only the chunks or segments of that part. A record with a `DAT` field, also an empty  
one, keeps its own data. It is an error if no record of the cluster has data, or if several have  
data and a selected record has none. `cat <path>` of a record without data writes the same data as  
`x`. It reads the whole stream first and then the part that holds the data once more. `ls` shows  
the records as they are stored, so a link without data has the size 0 there. `aa archive` of  
macOS 26 stores the data with every link. `aa convert` of a newc cpio archive writes links without  
data.

Extended attributes, ACLs and the other fields of a record besides the data are skipped. Two  
records for one path, as `aa append` can write them, are an error like any other duplicate.

Directories that only hold an entry get the mode 0700. A directory that has an entry of its own  
gets its mode and time after everything else is written, deepest first, so that a mode without  
access does not stop the entries below it. Symbolic links are created last, with the target as  
stored. A link can point outside of the extracted tree (`../x`, `/etc`). `x` never follows a  
link while it writes, but a program that later opens a path through such a link leaves the tree.

If `x` fails, the file that was being written is removed. Files that were completed stay, the  
directories that `x` created keep the mode 0700 and the time of the creation, and the symbolic  
links are missing. cpio finds the errors of the gzip stream in a first pass before it writes. The  
streams of Apple Archive and AEA are read once, so that a damaged segment stops them in the  
middle. The checksum of the stored bytes of a XAR member is checked before its file is created.  
Nothing that was in the target before is deleted, and nothing that the archive does not name is  
changed.

With several threads, a disk image leaves the same after a failure: files and directories that  
were created for entries after the failed one are removed again. A run that is killed, or a disk  
that is full, can leave more or less than a run with `-j 1`. With few descriptors (`ulimit -n`  
below 124) or a umask that removes permissions of the owner, `x` writes with one thread.

`x` assumes that nothing else changes the target directory while it runs. Another process that  
moves or replaces directories in it can make it write elsewhere. A directory that is reachable  
under two paths (a bind mount) is one directory for `x`.

With `-v`, `x` writes one line to the standard error for each entry when it is complete: the path  
as in the archive (with the escapes of `ls`), `/` after a directory, `path -> target` for a  
symbolic link, and ` (replaced)` after an entry that replaced one. The order is that of the  
writing, so symbolic links come last. With `-v` there is no progress line.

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
| UDIF | The block tables and the position of every block. | The CRC-32 of the data fork and of the blocks, the signature. |
| APFS | The checksums of the structures; of a sealed volume the hashes of the file system tree and of the file data that was read (unless `--no-verify`). | The file data of a volume that is not sealed, the signature of the root hash. |

`cat` writes while it decodes, so an error at the end (a gzip CRC, a late AEA segment) can leave
partial output. For XAR, `cat` checks the stored checksum before writing. It can only check the  
decoded checksum of a compressed member after writing the last byte.
`x` checks what `cat` does. A cpio archive that is damaged at its end gives an error before the
first file is written; the other streams can leave completed files (see [`x`](#x)).

### Signatures

For a profile 0 `.aea`, `--verify-signature` checks the signing certificate chain to  
Apple Root CA - G3, the ECDSA signature on the prologue and the message authentication codes (MACs)  
of the root and every cluster header before writing output. The signed prologue anchors the chain  
of MACs. The keys are public in this profile. There is no time-stamp. The signer and intermediate may  
have expired, but the root must be valid now.

`info` reads no segment data. The other commands check each segment's MAC before decoding it  
and its SHA-256 after decoding. A request for one entry can finish without checking later  
segments. If a segment fails, the command exits with status 1 and earlier output remains.

For a `.xip` or `.pkg`, `--verify-signature` checks the following before the command runs.

- that the table of contents has an RSA signature over its SHA-1 or SHA-256 digest, made with the  
  key of the first certificate in the table (a package may have only a CMS signature instead, see  
  below);
- that this certificate chains to an Apple root built into the program (see  
  [apple-roots](../common/formats/third_party/apple-roots/README.md)) through the certificates in  
  the table, and is Apple's software update signer: extended key usage 1.2.840.113635.100.4.1  
  with Apple's marker extensions, as in Xcode `.xip` files and Command Line Tools packages, its  
  variant "Development Update" with 1.2.840.113635.100.4.1.1 and a marker of its own (Xcode 11.4  
  to 12.5 beta 3), or an older signer without markers under one of two intermediates that the  
  program knows by their SHA-256: that of 2007 to 2015 (Xcode 3.2.6 and 4.2) and that of 2011 to  
  2019 (Command Line Tools of 2013 to 2015, `.xip` files from Xcode 8 to the GM seeds of Xcode 11);
- that the CMS signature, if there is one, signs the same digest with a valid  
  time-stamp token and a signer that passes the same chain check. The authority of the token must  
  chain to the same Apple root and have the extended key usage timeStamping. A package without an  
  RSA signature, such as the Command Line Tools for Xcode 27.3, passes only if its CMS signature  
  has such a time-stamp token. An RSA signature that does not verify is always an error;
- that the archived bytes of every member match the SHA-1 or SHA-256 of the table. This reads  
  the whole archive once more.

The certificates are checked at the time of the time-stamp token if the archive has one, so that  
a signature stays valid after its certificate expired. Of the `.xip` files, only those of Xcode 10,  
10.1, 10.2, 10.2.1, 10.3 and 11 have a token, not those of their beta versions. Without a token  
(the other `.xip` files, packages before 2019), the signer and the intermediate may have expired,  
if each was issued while its issuer was valid; the Apple root must be valid now. A certificate  
that is not yet valid is an error. The message says what was found:

```
checked: Apple signature (certificate "Software Update", Apple Software Update CA, valid until 2029-04-14)
checked: Apple signature, but the certificate has expired (certificate "Software Update", Apple Software Update CA, expired 2019-10-24)
checked: Apple signature, valid when signed on 2019-10-04 (certificate "Software Update", Apple Software Update CA, expired 2019-10-24)
```

With an expired certificate and no time-stamp, nothing shows when the file was signed. `-v` also  
says whether the RSA signature, the CMS signature or both were checked.

A missing signature, an untrusted signer, a signature that does not match and a damaged member  
exit with status 1, a signature style that is not supported and every format but `.aea`, `.xip` and  
`.pkg` with status 4. Nothing is written then; `x` does not create the target.

A disk image (UDIF, or a MacBinary file with one in its data fork) has no signature that this  
program checks. With `--verify-signature` it passes if it is a known Xcode archive: the Xcode 1  
to 3.2.x and Xcode 4 to 5.1.1 downloads that Apple did not sign in a way that can be checked.  
The program looks for the size of the file in a table built in from  
[known-archives](../common/formats/known-archives/README.md). Only if an entry has the size does  
it hash the whole file, with the one algorithm of the entry (SHA-256 or SHA-1), before the command  
runs. For a MacBinary file it looks up the data fork alone. A match prints

```
checked: Known archive (Xcode 3.1, 9M2199; SHA-256 matches, confirmed by xcodereleases)
```

It says that the file is the one that Apple released, as far as the hash list is right, and nothing  
else about its contents. It is not an Apple signature. Any other disk image keeps the exit status 4  
and the message above. A signed archive never goes through the table. The file must not change  
while the command runs; the command reads it again after the check.

Not checked: revocation (it needs the network), a file that changes between the signature check  
and the command (the command reads the file again), and packages inside a disk image. Apple  
signs the table with SHA-1 digests, so the protection is that of SHA-1. Without the option,  
nothing changes.

## Exit status

| Status | Meaning |
|---|---|
| 0 | Success. |
| 1 | An error: a wrong command line, a file that cannot be read, a recognized format that is damaged, a missing entry, a checksum that does not match, an extraction that failed. Output that was written before the error stays. |
| 2 | `ls` finished but could not read the content of some entries. |
| 3 | Unknown format. |
| 4 | The command or a feature is not supported for the format, the choice of a volume is open, or the data uses a compression that the build or the tool does not have (LZFSE without `LZFSE=1`, LZ4, LZBITMAP). |

## Source layout

| Path | Contents |
|---|---|
| `src/detect/` | the detection of the format and the names of the formats |
| `common/formats/extract/` | `x`: the checks of names and the extractor, which writes a tree into a directory and knows nothing of the formats (shared with other tools) |
| `src/handler/` | the commands of each format (`xar` with the installer packages, `pbzx`, `aea`, `aar`, `cpio`, `compressed`, `macbinary`, `udif`, `apfs`) and the helpers that they share, among them the session of `x` and the visitors of a volume |
| `src/listing/` | the lines of `ls` |
| `src/io/` | where the output goes |
| `src/program/` | the command line |
| `tests/` | unit tests per module; `tests/scripts/` writes the test data with Python (see [tests/README.md](tests/README.md)) |
| `fuzz/` | the libFuzzer target of the whole tool, and its start corpus from the test data |

## License

GPL-2.0-only, with an exception that allows linking with OpenSSL and LibreSSL; see
[COPYING](COPYING). It uses the code in [../common/](../common/) (same license).
