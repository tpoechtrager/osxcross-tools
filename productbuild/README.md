# productbuild

`productbuild` builds macOS product archives (`.pkg`) without a Mac: one installer for one or more  
component packages. It takes the options of Apple's `productbuild` and runs on Linux, \*BSD and  
macOS.

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Building a product](#building-a-product)
- [From a program to a signed installer](#from-a-program-to-a-signed-installer)
- [Distributions and requirements](#distributions-and-requirements)
- [Your own Distribution](#your-own-distribution)
- [Signing](#signing)
- [License](#license)

## Building a product

[Build](../README.md#building) `productbuild`, then put packages of  
[pkgbuild](../pkgbuild/README.md) into a product:

```sh
./productbuild --package Tool.pkg --package Data.pkg /opt/data Installer.pkg
```

A path behind a package is where its files are installed.  
`--identifier <id>` and `--version <version>` name the product.

An application or a folder goes into a product without a package of its own. `--component` takes a  
bundle, which is installed where the path behind it says, else into the folder that holds it now.  
The product then takes its identifier, version and title from the first such bundle, and  
`LSMinimumSystemVersion` as the oldest system it installs on:

```sh
./productbuild --component Tool.app /Applications Installer.pkg
```

`--root` packs a folder like `pkgbuild --root`, under the name of the folder:

```sh
./productbuild --root staging / Installer.pkg
```

`--content` packs a folder as in-app content, which has no install location:

```sh
./productbuild --content Level2 Level2.pkg
```

`--large-payload` allows files of 8 GiB and more in what `productbuild` packs.  
Such a product needs macOS 12 or later.

`--component-compression auto` packs these with pbzx if that system is macOS 10.10 or newer.  
Packing a folder does not work on Windows.

## From a program to a signed installer

This puts a command line program into `/usr/local/bin`. It needs  
[OSXCross](https://github.com/tpoechtrager/osxcross) for the compiler, [codesign](../codesign/README.md)  
and [pkgbuild](../pkgbuild/README.md), and two Developer ID identities: "Application" for the  
program and "Installer" for the package.

```sh
mkdir -p root/usr/local/bin
arm64-apple-darwin25-clang hello.c -o root/usr/local/bin/hello
codesign --sign "Developer ID Application" --keychain application.p12 \
  --options runtime --timestamp root/usr/local/bin/hello
pkgbuild --root root --identifier org.example.hello --version 1.0 hello.pkg
productbuild --package hello.pkg --identifier org.example.hello --version 1.0 \
  --sign "Developer ID Installer" --keychain installer.p12 Hello-installer.pkg
```

Replace `darwin25` with the version of your OSXCross SDK. macOS asks for a notarization by Apple  
before it opens a downloaded installer without a warning; no tool here submits it yet.

## Distributions and requirements

The `Distribution` of a product tells the installer what to install and on which systems.  
`--synthesize` writes the one that a product of these packages would get:

```sh
./productbuild --synthesize --package Tool.pkg Distribution.xml
```

`--product <plist>` adds requirements with the keys of Apple's `productbuild`: `os`, `arch`, `ram`,  
`home`, `bundle`, `all-bundles`, `gl-renderer`, `cl-device`, `metal-device`,  
`single-graphics-device` and `sysctl-requirements`:

```xml
<plist version="1.0">
<dict>
  <key>os</key><array><string>12.0</string></array>
  <key>arch</key><array><string>arm64</string></array>
</dict>
</plist>
```

```sh
./productbuild --product requirements.plist --package Tool.pkg Installer.pkg
```

## Your own Distribution

`--distribution <file>` builds the product that a `Distribution` describes: its title, choices,  
scripts and checks. The packages that its `pkg-ref` elements name are looked up by their file name  
in the folders of `--package-path` and then in the current one. `--resources <folder>` holds the  
files that `welcome`, `license`, `readme`, `conclusion` and `background` name, also translated ones  
in `.lproj` folders:

```sh
./productbuild --synthesize --package Tool.pkg Distribution.xml
# add <title>, <license file="license.txt"/> and so on
./productbuild --distribution Distribution.xml --package-path . --resources resources \
  Installer.pkg
```

The text of the file stays as it is; only the references to the packages, their versions, sizes and  
bundle lists are added, and `<product>` with `--identifier` or `--version`. `--scripts <folder>`  
adds the scripts of the product, which the `Distribution` can run.

## Signing

`--sign` signs the product with a "Developer ID Installer" identity, as  
[productsign](../productsign/README.md) does, which describes how to get the identity and where  
`--keychain` looks for it:

```sh
./productbuild --package Tool.pkg --sign "Developer ID Installer" --keychain identity.p12 \
  Installer.pkg
```

The password of the file is asked for, or comes from `OSXCROSS_TOOLS_PRODUCTBUILD_PASSWORD` or  
`OSXCROSS_TOOLS_PRODUCTBUILD_PASSWORD_FILE` (extension).  
The signature gets a time stamp from Apple unless `--timestamp=none` is given.  
`--timestamp=<url>` or `OSXCROSS_TOOLS_PRODUCTBUILD_TIMESTAMP_URL` names another server  
(extension). With `SOURCE_DATE_EPOCH` set (extension), the same input gives the same product.  
The URL starts with `http://` or `https://`. For `https`, the same rules apply  
[as for codesign](../codesign/docs/identities.md#timestamps).

A downloaded installer that is not signed with a Developer ID certificate and notarized is  
blocked by macOS at first.

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
