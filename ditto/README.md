# ditto

`ditto` copies files and directory trees, and creates and extracts CPIO and PKZip archives. It takes  
the options of Apple's `ditto` that scripts use and runs on Linux, \*BSD and macOS.

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Copying](#copying)
- [Archives](#archives)
- [Options](#options)
- [Differences from Apple's ditto](#differences-from-apples-ditto)
- [Building and testing](#building-and-testing)
- [License](#license)

## Copying

[Build](../README.md#building) `ditto`, then copy an app bundle into a directory that may exist:

```sh
./ditto Example.app dist/Example.app
```

The contents of a source directory are merged into the destination. Existing files are replaced, the  
rest of the destination stays. Permissions, modification times, hard links, extended attributes and,  
if the process may set them, owner and group are kept.

## Archives

Pack an app as the notary service takes it, and extract it again:

```sh
./ditto -c -k --keepParent Example.app Example.zip
./ditto -x -k Example.zip out
```

Without `-k`, the archive is a CPIO archive; `-z` and `-j` compress it. Extended attributes are  
stored in AppleDouble files, `._name` next to the file or below `__MACOSX` with `--sequesterRsrc`.

`ditto` checks a whole archive before it writes the first file, and writes nothing outside of the  
destination.

## Options

| Option | What it does |
|---|---|
| `-c`, `-x` | Create or extract an archive. |
| `-k` | The archive is a PKZip archive. |
| `-z`, `-j` | Compress a CPIO archive with gzip or bzip2. |
| `--keepParent` | Keep the name of the source directory in the archive. |
| `--sequesterRsrc` | Put the AppleDouble files into `__MACOSX`. |
| `--zlibCompressionLevel <num>` | The compression of a PKZip archive, 0 to 9. |
| `--arch <arch>` | Copy universal files with this architecture only; may be given more than once. |
| `--bom <file>` | Copy only what this bill of materials lists. |
| `-X` | Do not descend into directories of another file system. |
| `-v`, `-V` | Print a line for each source, or for each file. |
| `--norsrc`, `--noextattr`, `--noqtn`, `--noacl` | Leave out resources, attributes, quarantine or ACLs. |

The environment variable `DITTONORSRC` works as `--norsrc`. `--clone`, `--noclone`, `--nocache` and  
the options for HFS+ compression are accepted and have no effect.

## Differences from Apple's ditto

- A damaged archive, or one with a name that leads out of the destination, extracts nothing.
- A destination that is the source or inside of it is an error.
- FIFOs are skipped. Apple's `ditto` waits for them.
- Archive entries are ordered by name, so that the same tree gives the same archive.
- Not supported: `--password` for extraction, `--segmentLargeFiles`, `--nonAtomicCopies`, `--lang`,  
  `--outBom` and `--keepBinaries`.

The [status page](docs/status.md) lists all differences.

## Building and testing

See [Building](../README.md#building) for the dependencies. To build only `ditto`, run `make` in  
its directory. Run the tests and the style check with

```sh
make check
./check_coding_style.sh
```

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
