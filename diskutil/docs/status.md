# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design

Images and output were compared with Apple's `diskutil` of macOS 27.3.1.

## Commands

| Feature | | Notes |
|---|---|---|
| `image create from` a folder | ✅ | APFS |
| `image create from` a UDIF image or raw disk | ✅ | |
| `image create blank` | ✅ | `RAW` with `--fs APFS` or `None` |
| `--format UDZO`, `UDRO`, `ULMO`, `RAW` | ✅ | |
| `--format ULFO` | ✅ | Needs a build with LZFSE (`LZFSE=1`) |
| `--format ASIF`, `UDSB`; `.asif` and `.sparsebundle` images | ❌ | |
| Encryption, passphrases, `--shadow` | ❌ | |
| Devices as the source | ❌ | |
| `--fs ExFAT`, `MS-DOS` | ❌ | |
| `image info` | ✅ | UDIF images and raw disks; not encrypted, segmented or sparse images |
| `image attach`, `resize`, `chpass`, other commands | ℹ️ | Passed on to Apple's tool on macOS |

## Differences to Apple's diskutil

| Case | Apple | Here |
|---|---|---|
| Default format without LZFSE | `ULFO` | `UDZO` |
| The image is a symbolic link | Replaced or written through | Refused |
| The image exists inside the source folder | In the volume as an empty file | Refused |
| Sparse bundle or ASIF image as the source, or for `info` | Read | Refused |
| Converting in place: checksums of the source | Not compared | Must be there and valid |
| Converting in place: mode of the file | Kept | Kept |
| Converting in place: owner, group, ACL, extended attributes | Not compared | Not kept |
| Replacing another existing image: its mode | Not kept (becomes 644) | Not kept |
| Control characters in names, `info` | Written as they are, also to a property list | Escaped, or U+FFFD |
| `--size` with more than about 15 significant digits | Rounded to a floating point number | Exact |
| The image is a hard link of the source | Replaced | Refused |
| Flags of files such as `hidden` | Kept | Not kept |
| Setuid and sticky bits | Dropped | Kept |
| `--fs None` and large empty images | Sparse file | Written fully |
| Messages | In the language of the system | English; other wording where Apple's text was not measured |

## Fields of `image info` that are left out

No value is guessed. These are missing where Apple's tool prints them:

- the name of FAT, ExFAT and NTFS volumes (`volume-name`), also for a partition of such a type  
  that has no file system, where Apple prints `N/A`;
- the type of an MBR partition (`content-hint`) other than FAT16 (`0x06`), FAT32 (`0x0b`), NTFS  
  (`0x07`), Linux (`0x83`) and HFS (`0xaf`);
- comment entries in the runs of `--extra`.

A new image that replaces its source belongs to the user who runs the program. If its group is  
not that of the old file, the group gets the permissions of others.

Images of the format `UDCO` fail as they do with Apple's tool. An image with LZFSE blocks needs a  
build with LZFSE. Not compared with Apple's tool: a container with several APFS volumes, and an  
Apple partition map with free space (`Apple_Free` is not listed, as for the map that was compared).

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD, OpenBSD | ⚠️ | Not tested |
| Windows | ⚠️ | Only `image info` works |
