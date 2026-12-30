# diskutil

`diskutil` makes and describes macOS disk images without a Mac.  
It takes the `image create` and `image info` commands of Apple's `diskutil` and runs on Linux,  
\*BSD and macOS. Apple names these commands as the successors of `hdiutil create` and `convert`.

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Making an image](#making-an-image)
- [Format](#format)
- [Converting an image](#converting-an-image)
- [Showing an image](#showing-an-image)
- [On macOS](#on-macos)
- [License](#license)

## Making an image

[Build](../README.md#building) `diskutil`, then pack a folder:

```sh
./diskutil image create from build/Tool Tool.dmg
```

The volume is an APFS volume with what is in `build/Tool`, named after the folder.  
`--volumeName` gives it another name. An image that exists already is replaced without a question.

An empty disk of 100 MB with an APFS volume, which can be attached and written to:

```sh
./diskutil image create blank --size 100m Data.dmg
```

All options are listed in [Options](docs/options.md).

## Format

The default of Apple's tool is `ULFO`, which needs LZFSE. A default build has none (`LZFSE=0`) and  
writes `UDZO` instead, which every macOS reads. Build with `make LZFSE=1` for `ULFO`.

```sh
./diskutil image create from --format UDZO build/Tool Tool.dmg
```

With `SOURCE_DATE_EPOCH=<seconds>` (extension), the same sources always give the same image,  
as with [`hdiutil`](../hdiutil/README.md#reproducible-images).

## Converting an image

`create from` also takes a disk image as the source:

```sh
./diskutil image create from --format ULMO Tool.dmg Tool-xz.dmg
```

## Showing an image

```sh
./diskutil image info Tool.dmg
./diskutil image info --plist Tool.dmg
```

The output is that of Apple's tool: format, sizes, compression, checksum and partitions.

## On macOS

`image attach`, `image resize`, `image chpass` and every command other than `image` are passed on  
to `/usr/sbin/diskutil` with the arguments unchanged. Options of `image create` and `image info`  
that are not supported are refused, not passed on. On other systems these commands fail.

## License

GPL-2.0-only with an OpenSSL exception, see [COPYING](COPYING).
