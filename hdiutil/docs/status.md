# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work

Images were checked on macOS 27 with `hdiutil verify`, `fsck_hfs` and `fsck_apfs`, and mounted there.

## Making images

| Feature | | Notes |
|---|---|---|
| `create -srcfolder` with folders, bundles, files and several sources | ✅ | |
| `UDZO`, `UDRO`, `ULMO` | ✅ | |
| `ULFO` | ⚠️ | only in a build with LZFSE (`LZFSE=1`) |
| `UDBZ` | ✅ | Apple calls the format deprecated |
| `UDRW` | ⚠️ | the raw disk; not yet checked on macOS |
| Other formats | ❌ | |
| Permissions, owners, modification times, symbolic links, hidden files | ✅ | |
| Hard links | ✅ | hard linked symbolic links become separate links, as with Apple's |
| Extended attributes, Finder information, resource forks | ✅ | |
| APFS and case-sensitive APFS | ✅ | one volume; no snapshots, clones, sparse files or compression |
| Empty images (`-size` without `-srcfolder`) | ⚠️ | HFS+ and APFS; not yet mounted on macOS |
| Sparse images, `-srcdevice`, `-attach` | ❌ | |
| Encryption | ❌ | |

## Other verbs

| Feature | | Notes |
|---|---|---|
| `verify` | ✅ | CRC-32 checksums only; all of the contents must have one |
| `convert` of a UDIF image to `UDRO`, `UDZO`, `ULMO`, `UDBZ`, `UDRW` | ⚠️ | checked on macOS only from HFS+ to `UDBZ` and `ULMO` |
| `convert` of a raw disk | ⚠️ | not yet working on macOS as far as checked: an HFS+ disk with GPT was not attached; the change that should fix it is not checked |
| `convert` to `ULFO` | ⚠️ | only in a build with LZFSE (`LZFSE=1`) |
| `convert` of signed images | ⚠️ | the new image is not signed |
| `convert` of encrypted, segmented or sparse images | ❌ | |
| `attach`, `detach`, `makehybrid`, `unflatten` | ❌ | nothing is mounted |

Tools that arrange the window of a mounted image (create-dmg, the DragNDrop generator of CPack,  
electron-builder) do not work with this `hdiutil`. A direct `create` from a prepared folder does.

## Differences to Apple's hdiutil

| Case | Apple | Here |
|---|---|---|
| File system | APFS by default with a folder | HFS+ by default, APFS with `-fs` |
| `-fs HFS+J`, `JHFS+` | journaled | written without journal, with a warning |
| setuid and sticky bits in an APFS volume | dropped | kept |
| Size of the volume | with much free space | HFS+: only what the contents need; APFS: a tenth free, at least 10 MiB; `-size` for more |
| `-uid`, `-gid` | ask for authentication | written without a question |
| Creation date of an HFS+ volume | local time | local time; UTC with `SOURCE_DATE_EPOCH` |
| `._name` files | the tested ones were left out | copied as ordinary files |
| `convert` of an image without partition map | adds one (man page) | none is added |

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
- A file that changes while the image is made is an error. The image is no snapshot: files can  
  change between each other.

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ⚠️ | no extended attributes, Finder information or resource forks |
| Windows | ⚠️ | only `verify` |
