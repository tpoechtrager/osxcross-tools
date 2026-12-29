# Formats

| Format | `ls`, `x`, `cat <path>` | `cat` without a path | Other commands |
|---|---|---|---|
| Xcode `.xip` | Files of `Xcode.app` | cpio archive | `bench` |
| Installer package | Files of the package, its payload and scripts | | |
| XAR | Files | | |
| AEA | Files | Apple Archive | `bench` |
| Apple Archive | Files | | |
| cpio (odc, newc, crc) | Files | | |
| pbzx, pbze, pbzz | Files, if it contains cpio or Apple Archive | Decompressed data | |
| gzip, xz, bzip2 | Files, if it contains cpio | Decompressed data | |
| Disk image | Files of a volume | | `dump`, `bench`, `rsrc` |
| Disk image in MacBinary (`.dmg.bin`) | Files of a volume | Disk image | `dump`, `bench`, `rsrc` |
| Raw disk, such as a `UDRW` image | Files of a volume | | `dump`, `bench`, `rsrc` |
| Sparse image and sparse bundle | Files of a volume | | `dump`, `bench`, `rsrc` |
| APFS container | Files of a volume | | `rsrc` |

`info` works with all formats. If a command does not fit the format, the exit status is 4.

## Installer packages

`Payload` and `Scripts` appear as directories with the files that they contain:

```text
PackageInfo
Payload/usr/local/bin/example
Scripts/postinstall
```

If a package consists of several others, each of them has its own directory, such as `Example.pkg/Payload/`.  
To see the packed files `Payload` and `Scripts` themselves, use `--format xar`.

## Compression

LZFSE needs a [separate build option](disk-images.md#lzfse-compression).  
Archives from Apple's `aa` that use LZ4 or LZBITMAP (`pbz4` and `pbzb`) are recognized, but cannot be decompressed.

## Unknown files

If `xc-unpack` does not recognize a file, the exit status is 3.  
You can name the format with [`--format`](options.md#options), which skips the detection.
