# Extracting files

- [Choosing files](#choosing-files)
- [Replacing files](#replacing-files)
- [What is extracted](#what-is-extracted)
- [Archives from unknown sources](#archives-from-unknown-sources)
- [If an error occurs](#if-an-error-occurs)
- [Speed](#speed)

## Choosing files

Add the paths of files or directories to extract only these. A directory includes everything below it:

```sh
./xc-unpack x Example.pkg -C output Payload/usr/local
```

The files keep their whole path, so this creates `output/Payload/usr/local/`.  
Only you can open the directories above it (mode 700). Change this with `chmod` if necessary.

Wildcards such as `*.txt` do not work. A path that does not exist is an error.

`-C` creates the directory if necessary, but not its parent directory.

## Replacing files

You can extract into a directory that already contains files. If a file exists, `x` stops with an error:

```text
cannot extract: 'Scripts/postinstall' exists; use -f to replace it
```

With `-f`, `x` replaces existing files and symbolic links. The old file stays until the new one is complete.  
`-f` never replaces a directory with a file or a file with a directory.

## What is extracted

| Item | Result |
|---|---|
| Permissions | Extracted, except for setuid, setgid and sticky bits. Your umask applies. |
| Modification times | Extracted, if the archive contains them. |
| Hard links | Extracted as hard links. If the file system does not support them, you get copies. |
| Symbolic links | Extracted as they are. |
| Compressed files on HFS+ and APFS | Extracted uncompressed. |
| Owners and groups | Not extracted. The files belong to you. |
| Extended attributes, resource forks and file flags | Not extracted. [`rsrc`](disk-images.md#resource-forks) prints a resource fork. |
| Devices, FIFOs and sockets | `x` stops with an error. Choose the other files by their paths. |

An existing directory keeps its permissions and time.

## Archives from unknown sources

`x` only writes below the target directory:

- **Paths:** absolute paths and paths with `..` are errors.
- **Existing links:** if a path leads through a symbolic link below the target directory, `x` stops with an error.
- **Size:** `x` stops after 64 GiB of file data. Change the limit with `--max-size <bytes>`.

A symbolic link in the archive can still point to any place, such as `/etc`.  
Look at the links before you use other programs on the extracted files.

Do not change the target directory while `x` runs.

## If an error occurs

`x` ends with status 1. Files that are already complete stay in the target directory, but links may be missing.  
Delete the directory and extract the archive again.

**A name exists twice:** some file systems treat `File` and `file` as the same name, for example on macOS.  
If an archive contains both, `x` stops with an error that contains the word `collides`.  
Extract it on a file system that distinguishes them.

## Speed

`x` uses up to 8 threads for `.xip` and `.aea` files, pbzx files and disk images. Change this with `-j <n>`.  
The result does not depend on the number of threads.

To extract a single file from an `.xip`, the whole archive has to be read.
