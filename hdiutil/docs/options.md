# Options

```
hdiutil create [options] -srcfolder <source> [-srcfolder <source> ...] <image>
hdiutil create [options] -size <n> <image>
hdiutil convert <image> -format <format> -o <image> [options]
hdiutil verify [-quiet] <image>
hdiutil help | -help | --help | --version
```

`create` and `convert` add `.dmg` to the name of the new image unless it ends in it.  
The other names are taken as they are.

## create

| Option | Meaning |
|---|---|
| `-srcfolder <source>`, `-srcdir <source>` | a folder or file to put into the volume |
| `-volname <name>` | name of the volume; HFS+ stores `:` as `/` |
| `-format <format>` | `UDZO` (zlib, default), `UDRO` (not compressed), `ULMO` (xz), `ULFO` (LZFSE), `UDBZ` (bzip2) or `UDRW` |
| `-type UDIF` | accepted and changes nothing; other types are not supported |
| `-imagekey zlib-level=<0..9>` | compression level of `UDZO`, default 1; 0 stores the data |
| `-fs <name>` | file system: `HFS+` (default), `APFS` or `"Case-sensitive APFS"` |
| `-layout GPTSPUD`, `-layout NONE` | with (default) or without partition table |
| `-size <n>[b\|k\|m\|g\|t\|p\|e]` | size of the image in bytes, sectors (`b`) or powers of 1024, see below |
| `-sectors <n>`, `-megabytes <n>` | the same in sectors or MiB |
| `-ov` | replace an existing image, see below |
| `-uid <id>`, `-gid <id>`, `-mode <octal>` | owner and permissions of the root folder of the volume |
| `-o <image>` | the image name |
| `-quiet` | print nothing on success, except the lines of `-puppetstrings` |
| `-plist` | print the path of the image as a property list |
| `-puppetstrings` | print `PERCENT:` lines with the progress |

Only what is at the path when the command starts is replaced: a file or symbolic link that another  
program puts there in the meantime is an error. The new image has the usual permissions of a new  
file, also when the old one could be read by its owner only, as with Apple's tool. An old image  
inside of a source folder is left out of the volume, with a warning.

A folder or link with a resource fork is an error, as it cannot be stored.

`-anyowners`, `-noanyowners`, `-atomic`, `-noatomic` and `-verbose` are accepted and change nothing.
`-fsargs` is ignored with a warning.

A size is rounded down to whole sectors and may have a fraction, such as `1.5g`. `k` to `e` may be  
followed by `b` or `ib`. A number without a unit counts bytes. Numbers are decimal: Apple's tool  
reads a leading `0` as octal and `0x` as hexadecimal, and rounds fractions with more than about  
15 digits.

`UDRW` is the disk without a container: a file of the size of the disk, which can be attached and
written to. An HFS+ volume made from a folder has no free space unless `-size` gives it some.

Without `-srcfolder`, `-size` makes an empty volume, `UDRW` unless `-format` says otherwise. It is
named `untitled` unless `-volname` is given, and its root folder has mode 755 and belongs to the
user and group that run `hdiutil`.

## convert

`convert` writes the disk of an image in another format. It copies the sectors as they are, and
builds no partition map and no file system.

| Option | Meaning |
|---|---|
| `-format <format>` | the formats of `create`, or `UDRW`: the sectors without a container |
| `-o <image>` | the new image, only once |
| `-ov` | replace an existing file, never the source |
| `-imagekey zlib-level=<0..9>`, `-tgtimagekey` | compression level of `UDZO` |
| `-imagekey diskimage-class=CRawDiskImage`, `-srcimagekey` | take the source as a raw disk |
| `-tasks <n>` | number of threads that compress, at most 16 |
| `-quiet`, `-plist`, `-puppetstrings` | as for `create` |

The source is a UDIF image (`.dmg`) or a raw disk. Encrypted, segmented and sparse images, sparse
bundles and devices are refused. A raw disk is taken when it has an intact partition map with nothing
but zeros behind the disk that it describes (nothing behind the second copy of a GPT), or an HFS+ volume or APFS container that fits into the
file; anything else only with `diskimage-class=CRawDiskImage`, which keeps every byte. Both GPT
copies have to be intact.

A file that ends in a UDIF trailer is read as a UDIF image and never as a raw disk. To catch damaged
images, the last 64 MiB are searched for a trailer with data behind it and for an XML property list
that the file ends in; such a file is refused, also with `diskimage-class=CRawDiskImage`. This does
not find every damaged image, for example one with much data appended or one that was cut before its
property list: a partition map or file system that says more than the file has is then the only sign,
and `diskimage-class=CRawDiskImage` takes the file anyway. A raw disk that looks like this, such as
one with an image file at its very start and end, is refused too.

The block tables of a UDIF source have to describe every sector up to the number in the trailer.  
The trailer has to be of version 4, a CRC-32 of 32 bits and the property list XML. `verify` refuses  
the same images, also a segment of a segmented image.

The checksums of the source are checked first. A wrong checksum is an error, a missing one is a
warning. The new image is written to a temporary file, read back and then renamed. Without `-ov` it
does not replace a file that appeared in the meantime (on filesystems with neither hard links nor an
exclusive rename, a file that appears at the very end can still be replaced).

Two things of the source are not kept, each with a warning: its signature (sign the new image
again) and other resources of a UDIF image, such as a licence that has to be accepted. A stapled
notarization ticket is part of the signature.

## verify

Checks the CRC-32 checksums of the image, of each of its parts and of the stored data.  
Images with other checksum types are not supported. `-quiet` prints nothing for an image that is valid.  
An image in which something has no checksum is refused; Apple's `hdiutil` reports it as valid when  
the checksum over the checksums of its parts matches.

## Build

`ULFO` needs a build with LZFSE support: `make LZFSE=1`. It uses an LZFSE library of the system  
if there is a usable one.
