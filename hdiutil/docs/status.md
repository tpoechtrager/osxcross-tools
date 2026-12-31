# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design

Images were checked on macOS 27 with `hdiutil verify`, `fsck_hfs` and `fsck_apfs`, and mounted there.

## Making images

| Feature | | Notes |
|---|---|---|
| `create -srcfolder` with folders, bundles, files and several sources | ✅ | |
| `UDZO`, `UDRO`, `ULMO` | ✅ | |
| `ULFO` | ✅ | Needs a build with LZFSE (`LZFSE=1`) |
| `UDBZ` | ✅ | Apple calls the format deprecated |
| `UDRW` | ✅ | The raw disk; it has no checksum for `verify` |
| Other formats | ❌ | |
| Permissions, owners, modification times, symbolic links, hidden files | ✅ | |
| Hard links | ✅ | Hard linked symbolic links become separate links, as with Apple's |
| Extended attributes, Finder information, resource forks | ✅ | |
| APFS and case-sensitive APFS | ✅ | One volume; no snapshots, clones, sparse files or compression |
| Empty images (`-size` without `-srcfolder`) | ✅ | HFS+ and APFS |
| Sparse images, `-srcdevice`, `-attach` | ❌ | |
| Encryption | ❌ | |

## Other verbs

| Feature | | Notes |
|---|---|---|
| `verify` | ✅ | CRC-32 checksums only; all of the contents must have one |
| `convert` of a UDIF image to `UDRO`, `UDZO`, `ULMO`, `UDBZ`, `UDRW` | ✅ | |
| `convert` of a raw disk | ✅ | With GPT, MBR or an Apple partition map; a disk without one is not checked on macOS |
| `convert` to `ULFO` | ✅ | Needs a build with LZFSE (`LZFSE=1`) |
| `convert` of signed images | ⚠️ | The new image is not signed |
| `convert` of encrypted, segmented or sparse images | ❌ | |
| `attach`, `detach`, `makehybrid`, `unflatten` | ❌ | Nothing is mounted |

Tools that arrange the window of a mounted image (create-dmg, the DragNDrop generator of CPack,  
electron-builder) do not work with this `hdiutil`. A direct `create` from a prepared folder does.

## Differences to Apple's hdiutil

| Case | Apple | Here |
|---|---|---|
| File system | APFS by default with a folder | HFS+ by default, APFS with `-fs` |
| `-fs HFS+J`, `JHFS+` | Journaled | Written without journal, with a warning |
| Setuid and sticky bits in an APFS volume | Dropped | Kept |
| Size of the volume | With much free space | HFS+: only what the contents need; APFS: a tenth free, at least 10 MiB; `-size` for more |
| `-uid`, `-gid` | Ask for authentication | Written without a question |
| Creation date of an HFS+ volume | Local time | Local time; UTC with `SOURCE_DATE_EPOCH` |
| Image that `-ov` replaces | A new file with the usual permissions | The same |
| `._name` files | The tested ones were left out | Copied as ordinary files |
| `convert` of an image without partition map | Adds one (man page) | None is added |

## Limits

- At most 10 million files and folders, and 1 GiB of metadata, which is kept in memory.
- A file name has at most 255 UTF-16 units and must be valid UTF-8.  
  Two names in one folder that differ only in case are an error, except on case-sensitive APFS.
- APFS: the target of a symbolic link has at most 1023 bytes, an attribute name at most 127, and  
  the container at most 2 TiB. File names and the volume name cannot have code points that Unicode  
  17 does not assign. A disk image holds at most about 1 TiB of data, for any file system, as the  
  table of its blocks is limited.
- APFS: flags such as `hidden` that a source file has on macOS or BSD are not kept. A file whose  
  Finder information says invisible is hidden, as macOS takes the flag from it.
- Sockets, pipes and device files are an error.
- HFS+ dates begin in 1904 and end in February 2040. Others are set to the nearest of the two.
- A file that changes while the image is made is an error. The image is no snapshot: files can  
  change between each other.

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ✅ | Files have no extended attributes there |
| Windows | ⚠️ | Only `verify` works. `create` and `convert` do not. |
