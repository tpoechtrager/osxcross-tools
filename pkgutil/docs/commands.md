# Commands

- [Listing files](#listing-files)
- [Unpacking](#unpacking)
- [Extended attributes](#extended-attributes)
- [Building a package from a directory](#building-a-package-from-a-directory)
- [Building a package from a full expansion](#building-a-package-from-a-full-expansion)
- [Extracting the bill of materials](#extracting-the-bill-of-materials)
- [Commands for installed packages](#commands-for-installed-packages)
- [Exit statuses](#exit-statuses)

| Command | Effect |
|---|---|
| `--payload-files <package>` | [List the files](#listing-files) that a package installs. |
| `--expand <package> <directory>` | [Unpack](#unpacking) a package, but keep the installed files packed. |
| `--expand-full <package> <directory>` | [Unpack](#unpacking) a package completely. |
| `--flatten <directory> <package>` | [Build a package](#building-a-package-from-a-directory) from a directory. |
| `--flatten-full <directory> <package>` | [Build a package](#building-a-package-from-a-full-expansion) from the result of `--expand-full`. |
| `--check-signature <package>` | [Check the signature](signatures.md). |
| `--bom <package>` | [Extract the bill of materials](#extracting-the-bill-of-materials). |

One call can have several commands, such as `--check-signature a.pkg --payload-files b.pkg`.  
They run in the order given, also after a failure, and the exit status is 1 if one of them failed.  
Apple's `pkgutil` takes an option that follows `--expand` or `--flatten` for the destination.  
This `pkgutil` runs it as a command.

`--verbose` and `--force` are accepted, but have no effect on these commands.  
`--version` (extension) prints the commit and the build date.

## Listing files

```sh
./pkgutil --payload-files Example.pkg
```

If the package consists of several others, their files are listed one after the other.  
A package that only runs scripts prints nothing.

## Unpacking

```sh
./pkgutil --expand Example.pkg expanded
./pkgutil --expand-full Example.pkg contents
```

The directory must not exist. Usually, a package contains:

| Name | Contents |
|---|---|
| `Payload` | The files to install. With `--expand`, this is a packed file, with `--expand-full`, a directory. |
| `Scripts/` | Scripts that run before and after the installation. |
| `PackageInfo` | Identifier, version and install location. |
| `Bom` | List of the installed files (bill of materials). |
| `Distribution`, `Resources/` | Texts and rules of the installer, if the package consists of several others. |

Before it writes anything, `pkgutil` checks the checksums and names in the package.  
It never writes outside of the directory. If an error occurs later, the files written so far remain.

## Extended attributes

`--flatten` stores the extended attributes of files and symbolic links, `--expand` and `--expand-full` restore them.  
`--expand-full` also sets the attributes that the `._` files of a payload hold, and removes these files.  
As in Apple's `pkgutil`, `--flatten` stores none for directories or for what is in a `Scripts` directory.

On Linux, an attribute `<name>` is stored as `user.<name>`, and other Linux attributes are not stored.  
If a host or file system cannot take an attribute, one warning names the first. This also happens on Linux  
for the attributes of a symbolic link. A `._` file whose attributes could not be set stays.

## Building a package from a directory

```sh
./pkgutil --flatten expanded Changed.pkg
```

The package must be outside of the directory. An existing package is replaced.  
A `Payload` directory, as `--expand-full` writes it, is refused. Use `--flatten-full` for that.

- **Size:** the files are stored without compression, so the package can be larger than the original.  
  `Payload` stays compressed as `--expand` leaves it.
- **Scripts:** each `Scripts` directory is compressed again. It can hold up to 1 GiB of files.
- **Names** must be valid UTF-8 and must not contain control characters, except for tabs and line breaks.
- **Special files:** a FIFO, socket or device in the directory is refused, with its name.
- **Limits:** a package can have about 100,000 files, 64 GiB of data and 253 levels of directories.  
  The files in `Payload` do not count.
- **Hard links** become copies, except in a `Scripts` directory. Apple's `pkgutil` cannot unpack a package with links.

Set `SOURCE_DATE_EPOCH=<seconds>` (extension) to use a fixed creation time.

## Building a package from a full expansion

```sh
./pkgutil --expand-full Example.pkg contents
# Change a file below contents/Payload/.
./pkgutil --flatten-full contents Changed.pkg
```

A component is the directory itself if it has a `PackageInfo`. Otherwise, each directory whose name  
ends with `.pkg` is a component. For each component, `--flatten-full` packs the `Payload` directory  
again, makes a new `Bom` and writes the number and size of the files into `PackageInfo`. The  
`Distribution` of a product archive stays as it is. The other rules of `--flatten` apply.

Only `PackageInfo`, `Payload`, `Bom` and `Scripts` of a component go into the package, as with  
Apple's tool. A warning names each file that is left out.

### Owners, modes and compression

The files get the owners and modes that they have in the directory. `--expand-full` does not set  
setuid, setgid and sticky bits, so a new package has none unless you set them again. Files of the  
user who runs `--flatten-full` are owned by root on the installed system. Apple's `pkgutil` keeps  
the user there instead. Files of other users keep their owner.

`--expand-full` records the compression of each payload in an extended attribute of the component  
directory. `--flatten-full` uses it for a plain cpio archive, gzip and pbzx. It uses gzip for other  
compressions, with a warning, and if the attribute is missing. A `LargeSegmentedPayload` is written  
with gzip. A single file of 8 GiB or more cannot be packed.

## Extracting the bill of materials

```sh
./pkgutil --bom Example.pkg
```

This writes the `Bom` files to a new directory in `/tmp` and prints their paths:

```text
/tmp/Example.pkg.boms.eibUv7/Bom
```

You have to delete the directory yourself. `lsbom`, which is built with `pkgutil`, lists such a file:

```sh
./lsbom /tmp/Example.pkg.boms.eibUv7/Bom
```

Each line has the path, the mode, the owner and group, and for files and links the size and checksum.  
It takes the options of Apple's `lsbom`, such as `-s` for the paths only; `--help` lists them.  
Unlike Apple's tool, it ends with status 1 for a file that it cannot read.

## Commands for installed packages

Commands such as `--pkgs`, `--files`, `--pkg-info` and `--forget` work with the list of installed packages on a Mac.  
This `pkgutil` does not support them, not even on macOS.

## Exit statuses

| Status | Meaning |
|---|---|
| 0 | Success, or `--help`, `-h` and `--version`. With `--check-signature`, the signature is valid and trusted. |
| 1 | An error, a wrong option, or a signature that is missing, not valid or not trusted |
| 2 | A command for installed packages, and no other command failed |
