# Reading the listing

`ls` prints one line for each entry. The columns are separated by tabs.

- [Archives and packages](#archives-and-packages)
- [Disk images](#disk-images)
- [Checksums of the files](#checksums-of-the-files)
- [Special characters](#special-characters)

## Archives and packages

| Column | Contents |
|---|---|
| 1 | Path |
| 2 | Type: `file`, `dir`, `symlink`, `hardlink` or `other` |
| 3 | Permissions as an octal number, such as `755` |
| 4 | User ID |
| 5 | Group ID |
| 6 | Modification time in seconds since 1970 |
| 7 | Size in bytes, only for files |
| 8 | Target of a symbolic link, or the other path of a hard link |

A `-` means that the archive does not contain the value.  
The paths have the order of the archive.

## Disk images

The first seven columns are the same, but the permissions include the file type, such as `100644`. Then follow:

| Column | Contents |
|---|---|
| 8 | Inode number of a hard link, otherwise `0` |
| 9 | `plain`, or how the file is compressed: `decmpfs-attr`, `decmpfs-rsrc` or `unsupported` |
| 10 | Target of a symbolic link |

The name of the volume goes to the standard error, so it does not appear in a pipe.

## Checksums of the files

`-s` adds the SHA-1 of every file in the last column. In a disk image, this is column 10.

```sh
./xc-unpack ls -s Example.pkg
```

If a file cannot be read, its line contains `ERROR` and the reason. `ls` then ends with status 2.

## Special characters

Control characters in names are printed as `\xNN` and a backslash as `\\`, so every entry stays on one line.  
`--raw` prints the names as they are.
