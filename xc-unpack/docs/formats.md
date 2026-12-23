# Formats and commands

- [APFS](#apfs)
- [LZFSE, LZVN and LZBITMAP](#lzfse-lzvn-and-lzbitmap)
- [The listing](#the-listing)
- [Installer packages](#installer-packages)
- [`.xip` and pbzx](#xip-and-pbzx)
- [`cat`](#cat)
- [`x`](#x)
- [Into a directory that has content](#into-a-directory-that-has-content)
- [Hard links](#hard-links)

`xc-unpack` identifies a file by its contents.  
It uses the first match in this order.

1. MacBinary: a header with a valid layout and CRC-16 (a MacBinary file can end with the trailer of
   the disk image inside it).
2. UDIF: the `koly` trailer in the last 512 bytes (the first bytes of a disk image are compressed
   data and can look like another format).
3. A standalone APFS container with an `NXSB` superblock at offset 32 and a valid first-block checksum.
4. The magic number at the start: `xar!` (an Xcode `.xip` if the stored member `Content` starts with
   `pbzx`, an installer package if the table of contents has a file `Distribution` or `Payload` at
   the top level or a file `Payload` in a top level directory `<name>.pkg`), `pbzx` (also `pbze`,
   `pbzz`, `pbz4` and `pbzb`, the same layout with other compressions), `AEA1`, `AA01`, the cpio
   magics (`070707`, `070701`, `070702`), gzip (`1f 8b`), xz and bzip2.
5. A gzip, xz or bzip2 file whose decoded bytes start with a cpio magic is a compressed cpio
   archive (`gzip-cpio`, `xz-cpio`, `bzip2-cpio`), else a plain stream.

An otherwise unrecognized file with `NXSB` at offset 32 is reported as damaged APFS. Other unmatched files are unknown.  
A file that matches but is damaged inside is reported as recognized but unreadable.  
`--format` skips the detection.

An Xcode `.xip` is a XAR archive with a stored member `Content` (a pbzx stream of an odc cpio
archive, the `Xcode.app` tree) and a `Metadata` member.  
The commands work on the cpio entries of `Content`, and `x` does what Archive Utility does.  
`Metadata` is not read.  
`--format xar` treats the file as a plain XAR archive and lists the members.

The commands open gzip, xz and bzip2 streams containing cpio, pbz streams containing cpio or Apple
Archive, AEA files containing Apple Archive, MacBinary files containing UDIF and UDIF images
containing HFS+ or APFS.  
Within XAR, they open the cpio archive in Xcode's `Content` and the installer
members `Payload` and `Scripts` described below.  
Other members stay opaque.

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
| MacBinary | yes | volume inside the image | yes | the data fork | yes | yes | yes | yes |
| UDIF | yes | HFS+ or APFS volume | yes | no | yes | yes | yes | yes |
| Standalone APFS container | yes | APFS volume | yes | no | no | no | yes | yes |

A command that the format does not have exits with status 4 and says so.  
A standalone xz or bzip2
file is handled as a gzip file is: `cat` writes the decoded stream (several streams one after the
other, and xz padding between them, are read as one), and if the decoded bytes are a cpio archive,
`ls`, `cat <path>` and `x` work on its entries.

The blocks of a UDIF image can be raw, zero, ignore, zlib, bzip2, ADC, LZMA (type `ULMO`, an xz
stream) and, with `LZFSE=1`, LZFSE (`ULFO`).  
An image with a block of another type is refused when it is opened.

In HFS+ images, regular hard links have the target's data and attributes ([extraction](#hard-links)).  
Directory hard links list and extract a copy of the target tree at each link.  
Missing targets, cycles and directory-link expansion beyond 4,194,304 entries are errors.  
The internal HFS+ hard-link directories are omitted from listings.

## APFS

`info`, `ls`, `cat <path>`, `x` and `rsrc` read APFS in disk image partitions and standalone containers.  
`info` lists each volume's number, name, role, case sensitivity, encryption and seal.  
With one readable APFS volume, file commands select it automatically. With several, they list the volumes and exit with status 4 unless you pass `--volume` with a name or number.  
An image with both HFS+ and APFS defaults to HFS+ and reports that choice. Use `--volume` to select APFS.

A damaged container gives a warning if another container is readable.  
If an older checkpoint is used because the latest one is unreadable, the tool reports that too.

`rsrc` writes the stored resource fork, which can contain compressed data. It fails if the file has no fork.  
Dataless files appear in listings, but their contents cannot be read. Snapshots are omitted from listings.

Encrypted volumes, Fusion drives, GPT with 4096-byte sectors, SHA-512/256 seals and volumes marked for reversion to a snapshot are rejected with status 4.  
For `ls -s`, the read budget is 64 GiB plus 64 times the container size. Files beyond it show `ERROR` in the hash column and the command exits with status 2.  
See [APFS integrity checks](checks.md#apfs).

## LZFSE, LZVN and LZBITMAP

HFS+ and APFS files can use LZVN (decmpfs types 7 and 8), stored data (9 and 10) or LZBITMAP (13 and 14) without an extra library.  
For LZFSE (types 11 and 12), build with `LZFSE=1`. The same option enables LZFSE in Apple Archive streams, AEA and ULFO disk images.  
Without it, commands that need to decode LZFSE report the build option. Listing metadata does not require decoding file data.  
`ls -s` reports `ERROR` and exits with status 2 for unreadable compression types. Unknown decmpfs types give status 1 with `cat` and `x`.

Files produced by `aa archive` on macOS 26 with compression enabled use a chunked layout like pbzx.  
The first four bytes identify the compression.  
`xc-unpack` reads `pbzx` (xz), `pbzz` (zlib) and, with `LZFSE=1`, `pbze` (LZFSE).  
It recognizes `pbz4` (LZ4) and `pbzb` (LZBITMAP), but cannot decode their compressed chunks.

This layout was inferred from files produced by `aa`.  
The reader uses the sizes recorded for each chunk.  
It does not require a fixed chunk size.

## The listing

`ls` writes one line for each entry in the order of the archive.  
The fields are separated by tabs:

```
path  type  mode  uid  gid  mtime  size  link  [sha1]
```

`type` is `file`, `dir`, `symlink`, `hardlink` or `other`.  
`mode` is octal and has the permission bits only (also setuid, setgid and sticky).  
`mtime` is in seconds since 1970.  
`size` is only given for files, as stored, with one exception.  
In a cpio archive of the new format the data of a
hard-linked file is with one link and the others have size 0 in the archive.  
`ls` reads such an archive twice and shows the size of the data for them, and with `-s` its hash.  
If it cannot tell
which link has the data (several links have data), it shows the size of the header.  
`link` is the target of a symbolic link, or
for a `hardlink` the path of the file it refers to (in cpio the first path with the same device
and inode).  
A field that the format or the archive does not have is `-`.  
`sha1` is there with `-s`;
it is `ERROR <reason>` for content that cannot be read, and then the exit status is 2.

Control characters and backslashes in paths and link targets are written as `\xNN` and `\\`, so
that one entry is always one line.  
`--raw` writes them as they are.

HFS+ and APFS listings use the same columns:

```
path  type  mode  uid  gid  mtime  size  linkInode  storage  extra
```

`mode` has the type bits as stored (`100644`), `linkInode` is the inode number of a hard link or
0, `storage` is `plain`, `decmpfs-attr`, `decmpfs-rsrc` or `unsupported`, and `extra` is the target
of a symbolic link, with `-s` the SHA-1 of a file, or `ERROR <reason>`.  
The line `volume '<name>' ...` goes to the standard error.  
For HFS+, the first partition with an HFS+ volume is used. APFS directory entries are sorted by name in byte order.

## Installer packages

A `.pkg` is a XAR archive.  
It is a flat component package (`Bom`, `PackageInfo`, `Payload`,
`Scripts` at the top level) or a product archive (`Distribution`, `Resources/` and a directory
`<name>.pkg/` with those members for each component).  
`ls`, `cat <path>` and `x` show it as `pkgutil
--expand-full` expands it: the members are files, and a `Payload` or `Scripts` member that is a cpio
archive is a directory of that name with the tree of the archive.

```
Bom  PackageInfo  Payload/usr/bin/tool  Scripts/postinstall          (flat package)
Distribution  Resources/...  Foo.pkg/Bom  Foo.pkg/Payload/Applications/...   (product archive)
```

- A `Payload` or `Scripts` member is a cpio archive if its bytes are pbzx, gzip, xz or bzip2 with
  a cpio archive in them, or a cpio archive.  
  It is looked for at the top level and in the top
  level directories `<name>.pkg`.  
  Any other content stays a file.  
  A member that starts like a
  gzip, xz, bzip2 or pbzx stream that cannot be decoded is an error.  
  A member that the XAR
  archive stores compressed stays a file, because the cpio archive cannot be read from it in
  place.
- The directory of a cpio archive gets its mode, owner and time from its entry `.` wherever it
  occurs.  
  If there is no such entry, `ls` lists the directory last with mode 755, owner and group
  0 and the time of the XAR member.
- Before writing, `x` checks the cpio archives and selected XAR members, including data ranges,
  sizes and checksums.  
  It checks symbolic link targets and exact path conflicts and counts all
  selected file data against `--max-size`, the data of hard links once.  
  It decodes compressed
  members again when writing.  
  The [extraction rules](#x) apply to every entry.
- `--format xar` shows the members of the package as they are, `--format pkg` forces this view.  
  A `.xip` is not a package.

## `.xip` and pbzx

A pbzx file is read as the `Content` of a `.xip` is, if its decoded bytes are a cpio archive (`info`
tells it): `ls`, `cat <path>` and `x` work on the cpio entries, `cat` writes the decoded stream.  
If they are an Apple Archive stream (the file of `aa archive -a lzma`, or `-a lzfse` or `-a zlib` for
`pbze` and `pbzz`), the commands work on its entries as for an `.aar` file.  
If the content is something else, they exit with status 4 and `cat` still writes the stream.  
The `NULLcanary` rule below applies to odc archives.  
For standalone pbz streams containing newc or crc archives, `x`
uses two passes so a selected hard link can precede the entry with the data.

`ls`, `cat <path>` and `x` read the pbzx chunks in order, `-j` of them on several threads, and the cpio
entries on one.  
`cat` without a path writes the decoded cpio stream.  
In the cpio archive of a `.xip` only the first link of a hard-linked file has the data.  
The later links have `NULLcanary` and zeros.  
`x` makes later links hard links to the file of the first one. If the first link is outside the selection, the first selected link gets its data.  
If needed, it decodes the chunks containing the data again. A link with missing data before the original is an error.  
`cat <path>` writes the file data for a later link. `ls` and `cat` without a path still show the stored stream entries.  
Because the stream is read once, a damaged chunk stops `x` in the middle, as with AEA, and the
entries that were written stay.  
The SHA-1 of `Content` in the table of contents is checked after the
whole stream was read (`--no-verify` skips it).  
A mismatch is an error at the end, and the extracted files stay.

## `cat`

A path matches an entry if both are equal after removing a leading `./` and a trailing `/`.  
The first entry with that path is used.  
A symbolic link is not followed: `cat` writes its target and a newline.  
A directory is an error (status 1), and so is an entry that is not a regular file, a
symbolic link or a directory.  
In a cpio archive a hard link without data (new format) is read from the first link that has data.  
XAR hard links read the original.  
In Apple Archive, including streams in pbzx and AEA, a hard link with no `DAT` field reads from the one record in its cluster that has data.  
`x` resolves the same data even when the source record is outside the selection.  
A present `DAT` field, including an empty field, supplies that record's own data.  
A selected link without data fails if its cluster has no source or more than one.  
`ls` reports the recorded size, so a link without data is listed with size zero.

## `x`

```sh
xc-unpack x Xcode_27.3.aea -C Xcode-27.3
xc-unpack x Payload -C out -- usr/include   # only the entries at and below usr/include
xc-unpack x Payload -f                      # into the current directory, replacing files
```

The target `<dir>` is the current directory without `-C`.  
If it does not exist, it is created (its parent must exist).  
If it exists, it must be a directory and not a symbolic link; `x` enters it and writes into it.  
A symbolic link in the path of `<dir>` (`link/` or `link/sub`) is followed
as the system does it; the rule below applies inside the target.  
The paths select entries by whole components: `a` selects `a` and `a/b`, not `ab`.  
A path that matches no entry is an error.  
A leading `./` of a name or path is ignored.

## Into a directory that has content

- A directory that exists is entered.  
  Its mode and time are never set, also if the archive has an
  entry for it, and neither are those of the target itself.  
  Writing a file changes the time of its
  directory, as it always does.
- An existing file or symbolic link at a path that the archive writes is an error ("exists; use
  `-f` to replace it").  
  With `-f` it is replaced: the new file is written under a temporary name
  (`.xc-unpack-` and 16 hex digits) in the same directory with its mode and time, and renamed over
  the old one, so that the old entry stays until the new one is complete.  
  A symbolic link is made
  the same way.  
  Other names of an existing hard-linked file keep their data; only the name is
  replaced.
- Never replaced, also with `-f`: a directory (not by a file, a file not by a directory), a FIFO,
  socket or device, and the input file.  
  The input is compared by device and inode with the file
  that was opened, and with the symbolic link that it was named through, so that `x` run in the
  directory of the archive does not destroy it.  
  If the input cannot be identified, `x` refuses a
  target that exists.
- A symbolic link that exists in a path (`a` is a link and the archive has `a/b`) is an error,
  also with `-f`.  
  `x` never writes through a link, also not one that was there before.
- A name that the file system finds but that the directory did not have in its list is another
  spelling of an existing name (case, Unicode form) and an error, with and without `-f`.  
  HFS+
  stores names decomposed, so a composed name of the archive over an existing name that was written
  composed can be refused there.  
  This was tested on APFS only.
- Two entries of the archive for one name are an error with and without `-f`, also over an
  existing name.  
  Installer packages catch exact conflicts before writing.  
  Other formats and
  collisions that depend on the file system can leave the first entry in place.  
  The 1 GiB limit
  for retained names includes existing directory contents, the package path index and an allowance
  for the hard link records of a cpio archive or of all components of a package.
- For cpio, XAR and installer packages every selected destination is checked in a first pass, before
  anything is created: an existing name without `-f`, a type that does not fit, a link in a path.  
  Apple Archive, AEA and disk image volumes are read in entry order and stop at the entry.  
  A target that does not exist is
  created after the first pass.
- If `x` fails, files that were completed and names that were replaced stay as they are, and names
  that were not reached are unchanged.  
  In parallel disk image extraction, files and directories created for entries after the failure are removed. A forced stop or a full disk can leave a different partial tree.  
  The file that was being written
  and its temporary file are removed.  
  A rename that fails with an I/O error (on a network file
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

Directories that only hold an entry get the mode 0700.  
A directory that has an entry of its own
gets its mode and time after everything else is written, deepest first, so that a mode without
access does not stop the entries below it.  
Symbolic links are created last, with the target as stored.  
A link can point outside of the extracted tree (`../x`, `/etc`).  
`x` never follows a
link while it writes, but a program that later opens a path through such a link leaves the tree.

If `x` fails, the file that was being written is removed.  
Files that were completed stay, the
directories that `x` created keep the mode 0700 and the time of the creation, and the symbolic
links are missing. cpio finds the errors of the gzip stream in a first pass before it writes.  
The streams of Apple Archive and AEA are read once, so that a damaged segment stops them in the
middle.  
The checksum of the stored bytes of a XAR member is checked before its file is created.  
Nothing is deleted, and nothing that the archive does not name is changed.

`x` assumes that nothing else changes the target directory while it runs.  
Another process that moves or replaces directories in it can make it write elsewhere.  
A directory that is reachable under two paths (a bind mount) is one directory for `x`.

With `-v`, `x` writes one line to the standard error for each entry when it is complete: the path
as in the archive (with the escapes of `ls`), `/` after a directory, `path -> target` for a
symbolic link, and ` (replaced)` after an entry that replaced one.  
The order is that of the writing, so symbolic links come last.  
With `-v` there is no progress line.

`x` ends with a line on the standard error such as
`Extracted 126208 files, 30087 directories, 11257 symbolic links (10.4 GB) in 1 min 4 s`, and a
note if setuid, setgid or sticky bits were not set.  
After a failure these lines need `-v`.  
On a terminal that understands ANSI escape sequences, a progress line is rewritten in place while it
writes: the percent of the input that was read, the files and the bytes written, and the speed.

Windows: `x` is refused as a whole (status 4).  
The tool builds.

### Hard links

`x` writes the paths of one file as hard links. The archive says which paths are one file:

| Format | Paths of one file |
|---|---|
| Disk images | HFS+ and APFS hard links. Hard-linked HFS+ directories are extracted as copies. |
| cpio, also compressed, in pbzx, in a `.xip` or in a package | The same device and inode in one cpio archive, with a link count above 1. |
| XAR | A hard link entry and the entry that it refers to. |
| Apple Archive, also in pbzx and AEA | The same hard link cluster (`HLC`). |

In archives, a path becomes a link only if the archive stores no data for it or the same data as for the first path written.  
A path with other data is a file of its own.  
`x` compares the data while it reads the archive and does not keep it in memory.

- All links have the mode and time of the entry that was written, the first selected one with data.  
  `aa extract`, `ditto -x` and `pkgutil --expand-full` do the same on macOS 26. `cpio -idm` takes those of the last entry.
- `--max-size` counts the data of a linked file once.
- Links are made after all files are written and before the symbolic links. After an error no hard link is made.
- If the file system cannot make a link, `x` writes a copy, which counts against `--max-size` again. The summary reports links and copies separately.
- A file that its owner may not read (after the umask) is written at each path.

A link without data gets the data of its file even if the entry that has it is not selected.  
In cpio archives of the new format, one link has the data.  
In the cpio stream of an Xcode `.xip`, only the first link has it. The later ones have the size of the file but the bytes `NULLcanary` and zeros.  
If several links of a file have data and another one has none, `x` stops with an error, because it is not known which data is right.  
A XAR hard link must refer to one entry that holds the data, not to a symbolic link, a directory, an id that does not exist or another link.

For Xcode 27.3, `x` makes the same 6006 groups of links as `xip --expand` of macOS 27.3.
