# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design

## Archives and packages

| Format | | Notes |
|---|---|---|
| Xcode `.xip` | ✅ | |
| `.aea` | ⚠️ | Unencrypted archives only |
| Installer packages (`.pkg`), with their payload and scripts | ✅ | |
| XAR, cpio | ✅ | |
| Apple Archive (`.aar`) | ⚠️ | LZMA and zlib work, and LZFSE in a build with `LZFSE=1`. LZ4 and LZBITMAP do not work. |
| pbzx, pbzz | ✅ | |
| pbze | ✅ | Needs a build with `LZFSE=1` |
| gzip, xz, bzip2 | ✅ | `ls` and `x` need a cpio archive inside |

## Disk images

| Format | | Notes |
|---|---|---|
| Compressed and read-only images: `UDRO`, `UDZO`, `UDBZ`, `ULMO` | ✅ | |
| `ULFO` | ✅ | Needs a build with `LZFSE=1` |
| Writable images (`UDRW`) and other raw disks | ✅ | Recognized by the partition table or volume header |
| Sparse images (`.sparseimage`, `.sparsebundle`) | ✅ | A `.sparseimage` with more than 1008 stored bands was not tried with one of Apple's |
| Encrypted images | ❌ | |
| Old images in MacBinary (`.dmg.bin`) | ✅ | |
| HFS+ | ⚠️ | Only the first volume can be read |
| APFS | ⚠️ | All unencrypted volumes can be read. Snapshots and Fusion Drives are not supported. |
| Other file systems | ❌ | |

[Disk images](disk-images.md#what-cannot-be-read) has the details.

## Extracting

| Feature | | Notes |
|---|---|---|
| Permissions and modification times | ✅ | Set-user-ID, set-group-ID and sticky bits are dropped |
| Symbolic links and hard links | ✅ | |
| Files compressed by HFS+ or APFS | ✅ | Extracted uncompressed |
| Owners and groups | ℹ️ | The files belong to you |
| Extended attributes and file flags | ❌ | |
| Resource forks | ⚠️ | `x` does not extract them, but `rsrc` can print them |
| Devices, FIFOs and sockets | ❌ | `x` stops with an error |

## Checks

| Check | | Notes |
|---|---|---|
| Checksums | ⚠️ | Most disk images are not checked, see [Checksums](checks.md#checksums) |
| Apple's signature of `.xip`, `.aea` and `.pkg` | ✅ | |
| Signatures of other developers | ❌ | Use [pkgutil](../../pkgutil/README.md) for packages |
| Signature of a disk image | ❌ | [Old Xcode downloads](checks.md#old-xcode-downloads) are checked against a list of known hashes |
| Revoked certificates | ❌ | Not checked, **no message** |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ✅ | |
| Windows | ⚠️ | `x` does not work |
