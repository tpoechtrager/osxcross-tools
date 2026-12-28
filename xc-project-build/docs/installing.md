# Installing and archiving

- [installsrc](#installsrc)
- [install](#install)
- [installhdrs](#installhdrs)
- [archive](#archive)
- [Differences from Xcode](#differences-from-xcode)

## installsrc

```sh
./xc-project-build -project MyTool.xcodeproj installsrc SRCROOT=/tmp/source
```

`installsrc` copies the folder that holds the project to `SRCROOT`, which only the command line  
can set. It leaves out `.git`, `.hg`, `.svn`, `CVS`, `.DS_Store` and files whose names start with  
`._`. Links stay links, and files keep their modes and times. Files that are already at the  
destination are replaced, and other files there remain.

It takes no scheme. Unlike Xcode, it refuses a destination inside the project folder before it  
copies anything, and it does not copy extended attributes.

## install

```sh
./xc-project-build -project MyTool.xcodeproj -alltargets install DSTROOT=/tmp/root
```

Every product goes to `DSTROOT` followed by its `INSTALL_PATH`, such as  
`/tmp/root/usr/local/bin/mytool`. Without `DSTROOT`, it is `/tmp/<project>.dst`.  
The products are stripped (`STRIP_INSTALLED_PRODUCT`, `STRIP_STYLE`) and then signed.  
The build directory contains links to them.

A target with `SKIP_INSTALL=YES` or an empty `INSTALL_PATH` is not installed. Its product is in  
`UninstalledProducts/` in the directory of the intermediate files.

The files get the permissions in `INSTALL_MODE_FLAG`, and the owner and group in `INSTALL_OWNER`  
and `INSTALL_GROUP`. These are your own user and group by default. Only `root` can give files to  
another user: with `INSTALL_OWNER=root`, the install of a normal user fails, as with Xcode.

`clean` does not delete anything in `DSTROOT`.

`DEPLOYMENT_LOCATION=YES` with the `build` action puts the products in the same places,  
but does not strip them or set permissions.

## installhdrs

```sh
./xc-project-build -project MyLibrary.xcodeproj -alltargets installhdrs DSTROOT=/tmp/root
```

Copies the headers and module maps to `DSTROOT` without compiling anything.

## archive

```sh
./xc-project-build -project MyApp.xcodeproj -scheme MyApp -archivePath MyApp archive
```

Installs the targets of the scheme for all their architectures, with the archive configuration of  
the scheme, and writes `MyApp.xcarchive` with these files:

| Path | Content |
|---|---|
| `Products/` | what was installed |
| `dSYMs/` | the `.dSYM` directories of the targets |
| `Info.plist` | name, date and, if the products are one app, its identifier and version |

`xc-project-build` replaces an existing archive at this path. A directory that is not an archive  
stays, and the build fails.

## Differences from Xcode

- `archive` needs `-archivePath`. Nothing is added to the archives of Xcode.
- `-exportArchive` makes fewer kinds of output, see [Exporting](exporting.md#differences-from-xcode).
- There is no validation of the installed app.
