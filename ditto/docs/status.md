# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design

Compared with `ditto` of macOS 27. A letter in the notes tells why `ditto` differs on purpose:  
(C) Apple's tool crashes or hangs, (L) it loses data or reports success after a failure, (R) its result  
has no fixed order or content, (O) others read its result wrongly.

## Copying

| Feature | | Notes |
|---|---|---|
| Files, directories, several sources | ✅ | |
| Permissions, modification times, hard links | ✅ | setuid, setgid and sticky are not kept |
| Extended attributes and the options for them | ✅ | As with `--noclone`. On Linux they are stored with `user.` in front |
| Owner and group | ✅ | If the process may set them |
| ACLs, file flags, clones, HFS+ compression, holes | ❌ | |
| Destination is the source or inside of it | ℹ️ | Error. Apple's tool recurses and exits with 0 (C) |
| A file of a source that was not copied yet would be replaced | ℹ️ | Error (L) |
| FIFO in a source | ℹ️ | Skipped with a message (C) |
| `._` files without a partner in a source | ℹ️ | Copied and archived; Apple's tool leaves them out (L) |
| A file that cannot be copied | ℹ️ | The old file at the destination stays |
| `-X` | ⚠️ | Not tested with a second file system |

## Creating archives

| Feature | | Notes |
|---|---|---|
| PKZip and CPIO, `-z`, `-j`, `--keepParent`, `--sequesterRsrc` | ✅ | |
| Order of entries | ℹ️ | By name, not in the order of the directory (R) |
| Access time in PKZip archives | ℹ️ | The modification time (R) |
| Owner and group ids above 65535 in PKZip archives | ⚠️ | Cut to 16 bits, the size of the field of Apple's format |
| UTF-8 names in PKZip archives | ℹ️ | Flagged as UTF-8 if they are not ASCII (O) |
| A real file `._f` beside `f` with attributes | ℹ️ | If the archive gets the file, it is kept and the attributes are left out, with a warning (L) |
| After an error | ℹ️ | No archive appears at the destination. To `-`, only the exit status tells (L) |
| Files of 4 GiB or more in PKZip | ✅ | Written with ZIP64. Info-ZIP's unzip 6.00 of Debian refuses such an archive with `--zlibCompressionLevel 0` as a "zip bomb", also one of Apple's tool |
| More than 65535 entries in PKZip | ⚠️ | Written with ZIP64; not compared with Apple's tool |
| Times before 1970 in PKZip and CPIO | ℹ️ | Stored as by Apple's tool, which reads them back as 2096; unzip shows 1980 for PKZip |
| `--password` | ℹ️ | Ignored, as by Apple's tool |

## Extracting archives

| Feature | | Notes |
|---|---|---|
| PKZip and CPIO, gzip and bzip2 detected, the standard input | ✅ | |
| Damaged archive, wrong CRC or size, truncated end | ℹ️ | Error, nothing of the archive is extracted (L) |
| `..` and absolute names | ℹ️ | Refused; Apple's tool removes the components (L) |
| Entries below a file or a link, two types under one name | ℹ️ | Error before anything is written |
| AppleDouble files of an entry of the archive | ✅ | Other `._` files are ordinary files |
| ACLs in archives of Apple's tool | ❌ | Not applied; the file gets an attribute `com.apple.acl.text` with the text of the ACL |
| Times in PKZip archives of Info-ZIP | ℹ️ | The time of the extended timestamp field, exact and in UTC. Apple's tool takes the DOS time, which has steps of 2 seconds and no time zone |
| Encrypted archives, other compression methods | ❌ | |

## Options

| Feature | | Notes |
|---|---|---|
| `--arch` | ✅ | A thin Mach-O file of another architecture is left out with a message; Apple's tool is silent (L). Not with `-x` |
| `--bom` | ✅ | Not with `-x` |
| `--password` with `-x`, `--segmentLargeFiles`, `--nonAtomicCopies`, `--lang`, `--outBom`, `--keepBinaries` | ❌ | Error |
| Text of some messages | ⚠️ | Own text |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ⚠️ | Cross build; archives exchanged with Apple's tool, test suite not run. `make install` in the root leaves it out |
| FreeBSD | ⚠️ | Cross build, not run |
| OpenBSD | ⚠️ | Cross build, not run. No extended attributes |
| Windows | ❌ | |
