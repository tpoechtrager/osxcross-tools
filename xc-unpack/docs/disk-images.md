# Disk images

- [Volumes](#volumes)
- [Sparse images](#sparse-images)
- [LZFSE compression](#lzfse-compression)
- [Resource forks](#resource-forks)
- [Partitions](#partitions)
- [What cannot be read](#what-cannot-be-read)

[hdiutil](../../hdiutil/README.md) makes disk images from folders.

## Volumes

`info` lists the partitions of an image and its APFS volumes:

```sh
./xc-unpack info Example.dmg
```

```text
...
partition 0: APFS container, blocks of 4096 bytes, 281590 blocks, transaction 8
volume 0: 'First', role none, case-insensitive, not encrypted, not sealed
volume 1: 'Second', role none, case-insensitive, not encrypted, not sealed
```

`ls`, `cat`, `x` and `rsrc` choose the volume automatically if only one can be read.  
Otherwise, choose an APFS volume with `--volume` and its name or number.

- **Several HFS+ volumes:** only the first one can be read.
- **HFS+ and APFS in one image:** the HFS+ volume is used, unless you pass `--volume`.

You can also read APFS containers that are not inside a disk image, such as the cryptexes of macOS and iOS.

A writable image (`UDRW`) is a raw disk without a container. `xc-unpack` reads it like any other image.  
It recognizes a raw disk by its partition table (GPT, Apple partition map, or MBR with an HFS+  
partition) or by the header of an HFS+ volume.

## Sparse images

A sparse image (`.sparseimage`) is one file and a sparse bundle (`.sparsebundle`) is a directory. Both
store only the parts of a disk that are in use. `xc-unpack` reads them like other disk images:

```sh
./xc-unpack ls Example.sparseimage
./xc-unpack x Example.sparsebundle -C output
```

Parts that are not stored are read as zeros. `x` does not extract into the bundle that it reads.

Apple does not document these formats. The reader follows public descriptions and was not tested with
an image of Apple's `hdiutil`. A sparse image with more than 1008 stored bands needs more than one
index, and the layout of the further ones is the least certain part. `xc-unpack` stops with an error
if an index does not look as expected.

## LZFSE compression

Some disk images and archives use Apple's LZFSE compression. `xc-unpack` then prints this message:

```text
the image has LZFSE blocks (ULFO): LZFSE is not part of this build; build with LZFSE=1
```

Build it again with LZFSE support. This downloads the source code of Apple's library:

```sh
make clean
make LZFSE=1
```

## Resource forks

Old Mac files can have a resource fork, a second part with icons or other data.  
`x` does not extract it, but `rsrc` prints it:

```sh
./xc-unpack rsrc Example.dmg path/to/file > file.rsrc
```

If the file has no resource fork, this is an error.  
In some files, the resource fork contains the compressed contents of the file.

## Partitions

`dump` prints a whole partition, for example for use with another tool.  
The number comes from the output of `info`:

```sh
./xc-unpack dump Example.dmg 0 > partition.img
```

## What cannot be read

- encrypted APFS volumes and encrypted disk images
- Fusion Drives
- APFS snapshots, and volumes that will be reset to a snapshot
- file systems other than HFS+ and APFS
- files whose contents are not stored on the volume (*dataless* files); `ls` shows them, but `cat` and `x` fail
