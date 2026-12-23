# Command line

```
xc-unpack [options] <command> <file> [arguments]
```

| Command | Meaning |
|---|---|
| `info <file>` | The format and its structure, and what was checked and what was not. |
| `ls <file> [-s]` | The entries, one line each. `-s` adds the SHA-1 of the content. |
| `x <file> [-C <dir>] [-f] [--] [<path>...]` | Extracts the entries, or those at the paths, into a directory (see [`x`](formats.md#x)). |
| `cat <file> [<path>]` | One entry, or without a path the decoded stream, to the standard output. |
| `dump <image> <n>` | Partition `n` (from 0) of a disk image. |
| `bench <file> <threads>` | Decodes the whole disk of an image, or the content of a `.xip` or AEA file, with that many threads and prints the speed. Writes nothing. AEA: checks the SHA-256 of the segments unless `--no-verify`. `.xip`: does not compute the SHA-1 of `Content`. |
| `rsrc <file> <path>` | The stored resource fork of a file in HFS+ or APFS. A missing APFS resource fork is an error. |

| Option | Meaning |
|---|---|
| `--format <name>` | Do not detect the format. The names are `xar`, `xip`, `pbzx`, `aea`, `aar`, `cpio`, `gzip`, `gzip-cpio`, `xz`, `xz-cpio`, `bzip2`, `bzip2-cpio`, `pkg`, `macbinary`, `udif` and `apfs`. |
| `--volume <name or number>` | Select an APFS volume for `ls`, `cat`, `x` or `rsrc`. Use `info` to find volume numbers. [Volume selection](formats.md#apfs) |
| `--no-verify` | Skip the optional checks of the data: the SHA-256 of AEA segments, the checksums of a XAR member in `cat` and `x`, and the file data hashes on sealed APFS volumes. |
| `--verify-signature` | `info`, `ls`, `cat`, `x` of a `.aea`, `.xip` or `.pkg`: require Apple's signature before the command writes anything. For a `.dmg` or `.dmg.bin`: require a [known Xcode archive](../../common/formats/known-archives/README.md) (see [Signatures](checks.md#signatures)). Not with `--no-verify`. |
| `--raw` | `ls`: write paths and link targets as they are, without escapes. |
| `-C <dir>` | `x`: the target directory. Default: the current directory. It is created if it does not exist, and it may have content. |
| `-f` | `x`: replace an existing file or symbolic link of the target. Without it, an existing name is an error. |
| `--max-size <bytes>` | `x`: stop when more than that many bytes of file data would be written (default 68719476736, 64 GiB). The data of hard links counts once, plus any fallback copies. |
| `-j <n>`, `--jobs <n>` | `x`, `ls`, `cat`: the threads that decode AEA segments and pbzx chunks (default: the processors, at most 8). For disk image extraction, workers also create and write files. `-j 1` starts no workers. Other formats write on one thread. Successful output is independent of the worker count. |
| `-v`, `--verbose` | After `ls` and `cat`, print what was checked and what was not to the standard error. `x`: one line for each entry when it is complete (see [`x`](formats.md#x)). |

Disk image extraction also writes on one thread if the open-file limit is below 124 or the umask removes any owner permission.

The options can stand anywhere.  
`--` ends them.

## Exit status

| Status | Meaning |
|---|---|
| 0 | Success. |
| 1 | An error: a wrong command line, a file that cannot be read, a recognized format that is damaged, a missing entry, a checksum that does not match, an extraction that failed. Output that was written before the error stays. |
| 2 | `ls` finished but could not read the content of some entries. |
| 3 | Unknown format. |
| 4 | Unsupported command, format feature or compression, or multiple volumes without a selection. Unsupported compression includes LZFSE without `LZFSE=1` and LZ4 or LZBITMAP chunks in pbzx-like streams. |
