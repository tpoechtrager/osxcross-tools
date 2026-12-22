# pkgutil

The functions of Apple's `pkgutil` that work on package files (`.pkg`, XAR archives):  
`--check-signature`, `--payload-files`, `--bom`, `--expand`, `--expand-full` and `--flatten`. The  
commands of the receipt database of an installed macOS (`--pkgs`, `--files`, `--forget` and the  
others of its usage text) need a Mac; they exit with status 2 and a message.

## Build

```sh
make                  # ./pkgutil
make check            # the tests (needs the openssl tool)
./check_coding_style.sh
```

See [../common/README.md](../common/README.md#variables-of-the-formats-library) for the variables  
of the libraries.

The [fuzz target](fuzz/fuzz-tool.cpp) `tool` runs `--payload-files`, `--bom`, `--expand`,  
`--expand-full` and `--check-signature` on a file. A command can write up to 8 MiB into one file,  
so that a stream that expands a lot ends with a write error (`-handle_xfsz=0` keeps libFuzzer from  
reporting it). The [target](fuzz/fuzz-flatten.cpp) `flatten` makes a directory tree of the input,  
flattens it and checks the package. It works below `$TMPDIR`, or `/tmp`. Both need Clang with  
libFuzzer:

```sh
make -C fuzz -j4
make -C fuzz corpus
fuzz/obj/fuzz-tool -timeout=20 -rss_limit_mb=2048 -handle_xfsz=0 -max_total_time=300 \
  /tmp/pkgutil-corpus fuzz/obj/corpus/tool
fuzz/obj/fuzz-flatten -timeout=20 -rss_limit_mb=2048 -max_total_time=300 \
  /tmp/flatten-corpus fuzz/obj/corpus/flatten
```

## Platforms

Linux, macOS and the BSDs. The MinGW build compiles (checked) and was not run. On Windows  
`--expand`, `--expand-full` and `--flatten` fail, because the platform layer has no directory  
functions there, and `--bom` writes below `/tmp`. `--check-signature` and `--payload-files` should  
work.

## `--check-signature <package>`

Prints the status of the signature and the certificate chain, in the format of Apple's pkgutil on  
macOS 26. The output of this tool was compared byte for byte with Apple's for packages signed by  
this repository's [productsign](../productsign/README.md) with synthetic installer identities  
(trusted, not trusted, damaged CMS signature, damaged member). Apple's `productsign` output and  
Apple's Command Line Tools packages were read by this tool.

| Status line | Meaning |
|---|---|
| `signed Apple Software` | Apple's software update signer, with the roots and policies of [xc-unpack](../xc-unpack/README.md). A trusted time-stamp adds `Signed with a trusted timestamp on: <date>`. |
| `signed by a developer certificate issued by Apple for distribution` | A Developer ID Installer or 3rd Party Mac Developer Installer signer whose chain ends at one of Apple's roots. This text is not measured: no package of Apple's program was available. |
| `signed by a certificate trusted on this system` | The same, with a chain that ends at a root listed in the file named by `OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS=<file>` (extension; certificates in PEM or DER). It stands for the roots that macOS trusts for the system or the user (Apple's text is `trusted on this system` or `trusted for current user`). A file that cannot be read or has no certificate is an error that names the file and the reason, with exit status 1. |
| `signed by a certificate that has since expired` | A chain as in the rows above, without a time-stamp, in which a certificate had expired at the time that counts (see below). Exit status 1. |
| `signed by untrusted certificate` | A valid signature whose chain does not end at a root as above or was not valid yet, or whose time-stamp is not trusted. The chain is printed as far as the package has it, after the time of a trusted time-stamp, as Apple's pkgutil does. Exit status 1. |
| `invalid signature` | The signature does not match, or the CMS signature cannot be read. Exit status 1. |
| `package is invalid (checksum did not verify)` | The data of a member does not match the checksum of the table. Exit status 1. |
| `no signature` | Exit status 1. |

The checks run offline: no revocation check, and the trust settings of macOS and of the user are  
not read. Unlike Apple's tool, this one also checks the RSA signature, not only the CMS signature.  
A package without an RSA signature, such as the Command Line Tools for Xcode 27.3, passes with a  
valid CMS signature. A damaged RSA signature is an error also next to a valid CMS signature.

With a time-stamp the certificates must have been valid at its time. Without one, Apple's pkgutil on  
macOS 26 checks them at the signing time that the CMS signature claims, or now if there is none.  
This tool does the same with these exceptions, in which it accepts less:

- Certificates that are not valid yet are refused, whatever signing time the signature claims.
- If the CMS signature is the only one, its certificates must be valid at the signing time and now.  
  Apple's pkgutil accepts them after they have expired.
- A package of Apple's software update signer with only a CMS signature needs a time-stamp, as with  
  xc-unpack. Apple's pkgutil accepts it without one while the certificates are valid.

So an old package of Apple with an expired signer and no time-stamp, such as the Command Line Tools  
for OS X 10.9, has the status `signed by a certificate that has since expired`, as with Apple's  
pkgutil. `xc-unpack --verify-signature` and `xc-sdk-gen --verify-signature` accept it and name the  
expired certificate.

The installer signers are recognized by their extended key usage (1.2.840.113635.100.4.13 for  
Developer ID Installer, confirmed by Apple's Developer ID certification practice statement;  
100.4.9 for the Mac App Store installer, not confirmed) and their marker extensions.

A path that does not exist gives `Package does not exist: <path>`, a file that is not a package  
`Could not open package: <path>`, both on the error stream with exit status 1. The usage and the  
messages for unknown and ambiguous options follow Apple's tool.

## `--payload-files <package>`

Prints the paths in the cpio archive of each `Payload` member (at the top level of a component  
package, and in each `<name>.pkg` directory of a product archive), one per line in the order of the  
archive, with `.` first. A package without a payload gives no output. The Payload may be a plain  
cpio archive (odc or new format), or a gzip, xz, bzip2 or pbzx stream of one. The list comes from  
the cpio archive, not from the Bom (Apple's tool was only measured with packages whose Bom and cpio  
archive agree). A file that is not a package, or a damaged payload, gives  
`Could not open package to list files: <path>` and status 1.

## `--bom <package>`

Writes the `Bom` members (at the top level of a component package, and in each `<name>.pkg`  
directory of a product archive) into a new directory  
`/tmp/<package file name>.boms.<6 random characters>` with the directory structure of the package  
(mode 0700 for the directories, 0644 for the files) and prints the path of each file, as Apple's  
pkgutil does. The files are not parsed. A file that is not a package gives  
`Could not open package to extract Bom: <path>` and status 1. The times of the files are not set to  
those of the members.

## `--expand <package> <directory>` and `--expand-full`

Writes the members of the package into a new directory, which must not exist: `Bom`, `PackageInfo`  
and the others as files, the `Scripts` member as a directory with the tree of its cpio archive, and  
the `Payload` member as a file (the cpio archive as stored). `--expand-full` also expands `Payload`  
into a directory. The directories and files of a product archive (`Distribution`, `Resources`, a  
directory for each component) are written the same way. On macOS 26 the trees that Apple's pkgutil  
and this tool write for a pkgbuild package with scripts, a symbolic link, a hard link and an empty  
file, and for a productbuild archive of it, have the same names, modes and contents.

The whole package is checked before the directory is made: the names, the hard links, the byte  
limits and the checksums of the members. Names that lead out of the directory and links in the  
path are refused as xc-unpack does ([xc-unpack](../xc-unpack/README.md#x)). A failure while  
writing, such as a damaged cpio stream, leaves what was written.

Differences: the files of a hard link in a payload are written as copies, not as links (the link  
count differs). The messages for an existing directory are those of Apple's tool:  
`Error encountered while creating <directory>. Error 17: File exists` (`--expand`) and  
`Could not unarchive <package> (The operation couldn’t be completed. File exists)`  
(`--expand-full`).

## `--flatten <directory> <package>`

Writes the tree of the directory as a flat package. Unlike Apple's tool, this one stores the  
members without compression and reads each file twice (the SHA-1 first, then the data, which must  
still have the same SHA-1), so its memory does not depend on the size of the files. Each name is  
opened through the directory it is in and no symbolic link is followed. The package is written  
under a temporary name and replaces an existing one. A package inside the directory is refused  
(`Could not open package for creation: <package>`), a path that is not a directory gives  
`Could not open directory: <path>`.

A file name or link target that is not UTF-8, or has a control character other than tab, line feed  
and carriage return (or U+FFFE or U+FFFF), is refused with `pkgutil: ...` and its path, in which  
such bytes are written as `\xNN`, and no package is written (status 1). Apple's pkgutil on macOS 26  
writes control characters into the table as they are and cannot expand the package itself, and does  
the same with a link target that is not UTF-8. APFS takes no names that are not UTF-8, and HFS+  
stores such a name with `%XX` escapes, which Apple's tool then writes.

A tree that `--expand` could not expand again is refused in the same way: one with an entry more  
than 253 levels below the directory, one whose table of contents would be larger than 64 MiB (more  
than about 100,000 files), one whose paths have more than 256 MiB in total, or one with more than  
64 GiB of file data (each hard link counted). 253 levels are also the most that Apple's pkgutil on macOS 26 expands. Apple's  
`--flatten` silently leaves out what is deeper than about 250 levels when it runs out of file  
descriptors (the limit of macOS is 256 for a process); this tool then fails with `Could not open  
directory: <path>`. Apple's tool also writes a package inside the directory into itself, and fails  
for a symbolic link whose target does not exist, which this tool stores.

The table has the type, name, mode, mtime and, for a symbolic link, the target; it has no owner,  
group, ctime or atime (Apple's tool writes them, and also bytes of uninitialized memory in some  
`FinderCreateTime` elements). Hard links are written as Apple's tool writes them  
(`link="original"` and the id of the first link, with the device and the inode). Apple's own  
pkgutil does not expand such a package: it fails at the link, also for the package that its own  
`--flatten` wrote, so hard links are not checked. Apple's pkgutil expands the other packages of  
this tool (checked on macOS 26 for a tree with directories, an empty file, a symbolic link and  
files of 1000 and 300000 bytes).

## Comparison with Apple's pkgutil

`tests/scripts/macos-check.sh` compares this tool and productsign with Apple's pkgutil on a Mac  
(steps `input`, `prepare`, `check` and `compare`, described in the script). It signs packages with  
this productsign, lets Apple's pkgutil read them, and compares `--check-signature`,  
`--payload-files`, `--bom`, `--expand` and `--expand-full` byte by byte or tree by tree. The last  
run compared 12 packages with no difference.
