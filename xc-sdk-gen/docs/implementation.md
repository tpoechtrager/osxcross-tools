# How SDKs are packaged

- [XIP](#xip)
- [AEA](#aea)
- [Disk images](#disk-images)
- [Compression](#compression)
- [Source layout](#source-layout)

The tool follows the naming rules of OSXCross's `gen_sdk_package.sh`.  
If several aliases refer to the same SDK, it uses the one with the most version components.  
For example, `MacOSX27.3.sdk` takes precedence over `MacOSX27.sdk`.  
The top-level directory inside the tarball has the same SDK name.  
SDKs without a versioned alias are skipped.

If an SDK lacks libc++ headers, the tool adds them from the toolchain when available.  
Full Xcode downloads also provide manual pages for macOS.  
Toolchain files replace SDK files at the same path.  
Symbolic links are preserved and hard links become independent copies.

## XIP

The first pass indexes SDK paths, aliases and toolchain files in the cpio archive.  
It records which SDKs have entries in each pbzx chunk.  
The second pass decodes only the chunks needed for the selected SDKs.  
Only the first occurrence of a hard-linked file carries its data.  
Later entries contain a `NULLcanary` placeholder, so the tool routes the first
copy to every SDK and path that needs it.

## AEA

Apple Archive records are sorted by path.  
The indexer samples every eighth segment,
then narrows the search to the ranges containing SDKs and toolchain files.  
It falls back to a full index for small archives or if it detects out-of-order paths.  
In Xcode Apple Archives, every hard link carries its data. A selected SDK file or toolchain addition with a data-less hard link is an error.  
Entries without timestamps share the time of extraction unless normalized with `--reproducible`.

## Disk images

The reader walks the HFS+ catalog twice, first to locate SDKs and then to
write them in catalog order.  
For Command Line Tools images, it reads the installer package
and selects the payloads containing the SDKs and any missing libc++ headers.

## Compression

All tarballs share a pool of workers.  
They compress independent blocks in parallel and write them in order.  
At level 5, xz uses 24 MiB blocks.  
Gzip uses consecutive 4 MiB members, which `gzip` and `tar` read as one stream.  
Each tar archive ends with two zero blocks without extra padding to a 10 KiB boundary.

The index allows up to 64 SDK directories and 128 MiB of toolchain additions.

## Source layout

| Directory | Responsibility |
|---|---|
| [src/program](../src/program/) | Parse arguments and select the operation. |
| [src/sdk](../src/sdk/) | Match platform names and SDK paths, then select toolchain additions. |
| [src/extract](../src/extract/) | Index the input, route files to SDKs and write the tarballs. |
| [common/formats](../../common/formats/) | Read archives and images and handle compression. |
