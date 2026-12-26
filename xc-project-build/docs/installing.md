# Installing

- [install](#install)
- [installhdrs](#installhdrs)

## install

```sh
./xc-project-build -project MyTool.xcodeproj -alltargets install DSTROOT=/tmp/root
```

Every product goes to `DSTROOT` followed by its `INSTALL_PATH`, such as  
`/tmp/root/usr/local/bin/mytool`. Without `DSTROOT`, it is `/tmp/<project>.dst`.  
The products are stripped (`STRIP_INSTALLED_PRODUCT`, `STRIP_STYLE`) and then signed.  
The build directory contains links to them.

With `-scheme`, `install` uses the archive configuration of the scheme and builds for all  
architectures.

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
