# Options

```
hdiutil create [options] -srcfolder <source> [-srcfolder <source> ...] <image>
hdiutil verify [-quiet] <image>
hdiutil help | -help | --help | --version
```

`create` adds `.dmg` to an image name that does not end in it. `verify` takes the name as it is.

## create

| Option | Meaning |
|---|---|
| `-srcfolder <source>`, `-srcdir <source>` | a folder or file to put into the volume |
| `-volname <name>` | name of the volume; HFS+ stores `:` as `/` |
| `-format <format>` | `UDZO` (zlib, default), `UDRO` (not compressed), `ULMO` (xz), `ULFO` (LZFSE) or `UDBZ` (bzip2) |
| `-imagekey zlib-level=<0..9>` | compression level of `UDZO`, default 1; 0 stores the data |
| `-fs <name>` | file system: `HFS+` (default), `APFS` or `"Case-sensitive APFS"` |
| `-layout GPTSPUD`, `-layout NONE` | with (default) or without partition table |
| `-size <n>[b\|k\|m\|g\|t]` | size of the image; `b` counts sectors of 512 bytes |
| `-sectors <n>`, `-megabytes <n>` | the same in sectors or MiB |
| `-ov` | replace an existing image |
| `-uid <id>`, `-gid <id>`, `-mode <octal>` | owner and permissions of the root folder of the volume |
| `-o <image>` | the image name |
| `-quiet` | print nothing on success, except the lines of `-puppetstrings` |
| `-plist` | print the path of the image as a property list |
| `-puppetstrings` | print `PERCENT:` lines with the progress |

`-anyowners`, `-noanyowners`, `-atomic`, `-noatomic` and `-verbose` are accepted and change nothing.
`-fsargs` is ignored with a warning.

## verify

Checks the CRC-32 checksums of the image, of each of its parts and of the stored data.  
Images with other checksum types are not supported. `-quiet` prints nothing for an image that is valid.  
An image in which something has no checksum is refused; Apple's `hdiutil` reports it as valid when  
the checksum over the checksums of its parts matches.

## Build

`ULFO` needs a build with LZFSE support: `make LZFSE=1`. It uses an LZFSE library of the system  
if there is a usable one.
