# Options

```
diskutil image create from [options] <source> <image>
diskutil image create blank --size <size> [options] <image>
diskutil image info [--plist] [--extra] <image>
diskutil --help | --version
```

## create from

`<source>` is a folder or a disk image: a UDIF image (`.dmg`) or a raw disk. A file whose size is a  
multiple of 512 bytes is taken as a raw disk. `<image>` gets `.dmg` if it has no extension.

| Option | Meaning |
|---|---|
| `-f`, `--format <format>` | `ULFO` (LZFSE), `UDZO` (zlib), `ULMO` (xz), `UDRO` (not compressed) or `RAW` |
| `--volumeName <name>` | name of the volume that is made of a folder; an image keeps its own |
| `--plist` | print the path of the image as a property list |
| `--verbose` | name the image and the source folder on standard error |

A folder:

- The volume contains what is in the folder, also for `.app` and other bundles.
- `.DS_Store`, `.Spotlight-V100`, `.Trashes` and `.fseventsd` at the top are left out.
- Sockets and pipes are left out. Hard links become separate files.
- Permissions, owners, modification times, symbolic links and extended attributes are kept, also  
  those of the folder itself.

An image can be converted in place (the same path twice) from `UDRO` or `RAW` to a UDIF format.

## create blank

| Option | Meaning |
|---|---|
| `-s`, `--size <size>` | size of the disk, see below |
| `--fs APFS`, `--fs None` | with an APFS volume in a GUID partition table (default), or zeros |
| `-f`, `--format RAW` | the only format |
| `--volumeName <name>` | name of the volume, default `untitled` |
| `--plist` | as above |

A size is a number of bytes, or has a unit: `b`, `s` (sectors of 512 bytes), `k`, `m`, `g`, `t`,  
`p` or `e`. The units are powers of 1000; with `i` (`KiB`, `mi`) powers of 1024. The size is rounded  
down to whole sectors.

## info

Takes a UDIF image or a raw disk.

| Option | Meaning |
|---|---|
| `--plist` | print a property list |
| `--extra` | add the entries of the block tables of a UDIF image |

## Exit status

0 on success, 1 on an error and 64 for wrong arguments, as Apple's tool.
