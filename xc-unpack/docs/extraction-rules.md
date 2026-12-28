# Extraction rules

This page describes the behavior of `x` in detail. [Extracting files](extracting.md) is the guide for users.

- [Target directory](#target-directory)
- [Names](#names)
- [Existing entries](#existing-entries)
- [Order and attributes](#order-and-attributes)
- [Limits](#limits)
- [Errors](#errors)
- [Hard links](#hard-links)
- [Installer packages](#installer-packages)
- [Xcode downloads and pbzx](#xcode-downloads-and-pbzx)
- [Paths of `cat`](#paths-of-cat)
- [Messages](#messages)

## Target directory

- The target is created if its parent exists.
- An existing target must be a directory. If the last component is a symbolic link,  
  this is an error, but `link/` and `link/sub` are followed.
- Below the target, all entries are created and opened relative to an open directory and without following links.
- `x` assumes that no other process changes the target. Otherwise it could write to another place.

## Names

- These names are errors, even if they are not selected: absolute names, names with an empty, `.` or `..` component,  
  names with a NUL and components of more than 255 bytes. cpio and XAR are checked before the first write.
- A leading `./` is ignored, in the archive and on the command line.
- A selected path matches whole components: `a` selects `a` and `a/b`, but not `ab`.
- The same path twice is an error (`collides`). The same applies to names that the file system treats as one,  
  because of upper and lower case or the Unicode form.

## Existing entries

- **Directory:** `x` enters it and does not change its mode and time.
- **File or symbolic link:** an error without `-f`.  
  With `-f`, the new entry gets the temporary name `.xc-unpack-`  
  with 16 hexadecimal digits and is then renamed over the old one.  
  Other hard links to the old file keep their data.
- **Directory, FIFO, socket or device:** never replaced.
- **The input file:** never replaced. It is recognized by its device and inode, and by the symbolic link that was given.  
  If the input cannot be identified, `x` refuses an existing target.
- **Symbolic link in the middle of a path:** always an error, even with `-f`.
- **Another spelling of an existing name:** always an error.  
  HFS+ stores names decomposed, so it can refuse an existing name that was written composed. This was only tested on APFS.

For cpio, XAR and packages, `x` checks all selected entries first and creates nothing if there is a conflict.  
Apple Archive, AEA and disk images are read once, so `x` stops at the entry with the conflict.  
Collisions that depend on the file system are only found while writing, so the first of the two entries can remain.

## Order and attributes

- Files are written first, then hard links, then symbolic links.
- Directories have the mode 0700 while `x` runs. At the end, they get their mode and time, the deepest ones first.  
  Directories without an entry of their own keep 0700.
- Files get their permission bits with the umask removed, and their time.  
  Without a time in the archive, as in some AEA files, they get the time of the extraction.
- setuid, setgid and sticky bits are not set. `x` prints a note about them.

## Limits

| Limit | Value |
|---|---|
| File data | 64 GiB, or the value of `--max-size` |
| Entries | 50 million |
| Depth of a path | 1024 components |
| Memory for names, existing directory contents and hard link records | 1 GiB |
| Target of a symbolic link | 64 KiB |

A selected device, FIFO, socket or unknown type is an error.  
A XAR member whose encoding is not zlib, bzip2, xz, lzma or stored ends with status 4 before anything is written.

## Errors

- The file that was being written and temporary files are removed. Complete files and replaced entries stay.
- No hard links or symbolic links are created after an error. New directories keep the mode 0700.
- With several threads, files and directories of a disk image that come after the wrong entry are removed.
- After a forced stop or on a full disk, other parts can remain.
- If renaming fails with an I/O error, for example on a network file system, either the old or the new entry remains.
- A damaged gzip stream with cpio is found before the first write.  
  A damaged AEA segment or pbzx chunk stops `x` in the middle.

## Hard links

These paths belong to one file:

| Format | Condition |
|---|---|
| HFS+, APFS | Hard links of the file system |
| cpio, also inside other formats | The same device and inode in one archive, and a link count above 1 |
| XAR | A hard link entry and the entry that it refers to |
| Apple Archive, also inside other formats | The same hard link cluster (`HLC`) |

- A path becomes a hard link if the archive has no data for it, or the same data as for the first path.  
  With other data, it becomes a file of its own. `x` compares the data while it reads and does not keep it in memory.
- All links have the mode and time of the first selected entry with data.  
  On macOS 26, `aa extract`, `ditto -x` and `pkgutil --expand-full` do the same, but `cpio -idm` uses the last entry.
- `--max-size` counts the data once. If the file system cannot create a link, `x` writes a copy, which counts again.
- If the owner cannot read a file because of its mode, it is written again for each path.

**Links without data:** `x` finds the data even if the entry that contains it is not selected.

- cpio (`newc`): one of the links has the data. If several have data and another one has none, this is an error.
- Apple Archive: a link without the field `DAT` uses the only entry of its cluster with data.  
  If there is none or more than one, this is an error. An empty field `DAT` counts as data.
- XAR: a hard link must refer to an entry with data, not to a link, a directory or a missing entry.

For Xcode 27.3, `x` creates the same 6006 groups of links as `xip --expand` on macOS 27.3.

## Installer packages

`ls`, `cat <path>` and `x` show a package like `pkgutil --expand-full`.

- `Payload` and `Scripts` are opened at the top level and in the directories `<name>.pkg` at the top level.  
  They can be cpio archives, also compressed with pbzx, gzip, xz or bzip2.
- `LargeSegmentedPayload` is opened like `Payload`. A large file that is stored in several segments is one file.
- Other contents stay a file. A compressed stream that cannot be decoded is an error.
- If the XAR archive itself compresses the member, it stays a file, because it cannot be read in place.
- The directory gets its mode, owner and time from the entry `.` of the cpio archive.  
  Without this entry, it is listed last, with mode 755, owner and group 0 and the time of the member.
- Before writing, `x` checks the cpio archives and the selected members:  
  sizes, checksums, link targets, conflicts and the total size.

`--format pkg` forces this view and `--format xar` turns it off.

## Xcode downloads and pbzx

`x` extracts an `.xip` like Archive Utility.  
`--format xar` shows its members `Content` and `Metadata` instead.

- In the cpio archive, only the first hard link to a file has the data.  
  The later ones have the same size, but contain `NULLcanary` and zeros. `x` creates hard links for them.
- If the first link is not selected, the first selected one gets the data. If necessary, the chunks are decoded again.
- `cat <path>` prints the real data of a later link. `ls` and `cat` without a path show the archive as it is.
- The SHA-1 of `Content` is only known at the end. If it does not match, `x` ends with an error, but the files stay.

A pbzx file with an odc cpio archive is handled in the same way.  
With newc and crc archives, `x` reads the file twice, because a link can come before its data.  
If a pbzx file contains something else, only `cat` without a path works.

## Paths of `cat`

- `cat` uses the first entry with the path. A leading `./` and a trailing `/` are ignored.
- For a symbolic link, it prints the target and a newline.
- Directories and special files are errors.
- For a hard link without data, it prints the data of the file.

In a newc cpio archive, `ls` shows the real size of links without data.  
If several links have data, it shows the stored size.  
In Apple Archive, `ls` shows the size 0 for links without data.

## Messages

All messages of `x` go to the standard error. On a terminal, it shows its progress, unless `-v` is given.  
`-v` prints a line for every complete entry. Symbolic links come last.

The summary at the end counts links and copies separately. After an error, it is only printed with `-v`.
