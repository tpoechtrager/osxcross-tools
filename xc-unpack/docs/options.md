# Commands and options

```text
xc-unpack [options] <command> <file> [arguments]
```

- [Commands](#commands)
- [Options](#options)
- [Exit statuses](#exit-statuses)

## Commands

| Command | Effect |
|---|---|
| `info <file>` | Show the format, the structure and what was checked. |
| `ls <file>` | [List the entries](listing.md). With `-s`, add the SHA-1 of every file. |
| `x <file> [<path>...]` | [Extract](extracting.md) everything, or only the given paths. |
| `cat <file> <path>` | Print one file. For a symbolic link, print its target. |
| `cat <file>` | Print the decompressed data of the [whole file](formats.md). |
| `rsrc <file> <path>` | Print the [resource fork](disk-images.md#resource-forks) of a file on a disk image. |
| `dump <file> <n>` | Print a [partition](disk-images.md#partitions) of a disk image. |
| `bench <file> <threads>` | Measure how fast a disk image, `.xip` or `.aea` file can be decompressed. |

## Options

Options can stand before or after the command. `--` ends them, so that a path can start with `-`.

| Option | Commands | Effect |
|---|---|---|
| `-C <dir>` | `x` | Extract into this directory. The default is the current directory. |
| `-f` | `x` | Replace existing files and symbolic links. |
| `--max-size <bytes>` | `x` | Stop if the files are larger than this in total. The default is 64 GiB. |
| `--volume <name or number>` | `ls`, `cat`, `x`, `rsrc` | Choose an [APFS volume](disk-images.md#volumes). |
| `-j <n>`, `--jobs <n>` | `ls`, `cat`, `x` | Use this many threads. The default is the number of processors, up to 8. |
| `--verify-signature` | `info`, `ls`, `cat`, `x` | Require [Apple's signature](checks.md#signatures). |
| `--no-verify` | all | Skip most [checksums](checks.md#checksums). Not together with `--verify-signature`. |
| `--raw` | `ls` | Print names with [special characters](listing.md#special-characters) as they are. |
| `-v`, `--verbose` | `ls`, `cat` | Print what was checked. |
| `-v`, `--verbose` | `x` | Print the path of every entry when it is complete. |
| `--format <name>` | all | Do not detect the format, but use this one. |
| `-h`, `--help` | | Show a summary of the options. |
| `--version` | | Print the commit and the build date. |

The names for `--format` are `xip`, `xar`, `pkg`, `aea`, `aar`, `pbzx`, `cpio`, `gzip`, `gzip-cpio`, `xz`, `xz-cpio`,  
`bzip2`, `bzip2-cpio`, `macbinary`, `udif` (disk images), `sparse` (sparse images),  
`disk` (raw disks) and `apfs`.

## Exit statuses

| Status | Meaning |
|---|---|
| 0 | Success |
| 1 | Error, such as a wrong option, a damaged file, a missing path or a wrong checksum |
| 2 | `ls` finished, but could not read some of the files |
| 3 | Unknown format |
| 4 | The command, format or compression is not supported, or you have to choose a volume |
