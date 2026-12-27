# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

Unsigned packages were compared with those of `pkgbuild` of macOS 27.

## Contents of a package

| Feature | | Notes |
|---|---|---|
| `--root` | ✅ | |
| `--nopayload` | ✅ | |
| `--component`, `--component-plist`, `--analyze` | ✅ | |
| Bundles inside `--root` | ✅ | listed in `PackageInfo`, sorted by their paths |
| `--scripts` | ✅ | `preinstall` and `postinstall` |
| `--identifier`, `--version`, `--install-location` | ✅ | |
| `--ownership` | ✅ | |
| `--quiet` | ✅ | |
| `--filter` | ✅ | |
| Hard links, symbolic links, set-ID and sticky bits | ✅ | |
| Extended attributes | ✅ | |
| `--prior`, `--min-os-version` | ✅ | |
| `--compression legacy` or `latest` | ⚠️ | `latest` gives pbzx from 10.10 on, also where Apple uses LZFSE (26.4 on); installed on macOS 27 |
| `--large-payload` | ❌ | a file of 8 GiB or more is refused |
| `--sign`, `--keychain`, `--cert`, `--timestamp` | ✅ | checked on macOS 27 with test certificates; Apple's `pkgbuild` was not run with one |
| `--timestamp=<url>` | ✅ | extension, with `http://` or `https://` |

## Differences from Apple's `pkgbuild`

| Case | Apple | Here |
|---|---|---|
| Owner of names with composed characters such as `ä` | the owner of your file (a defect) | `root:wheel` |
| Name of 255 bytes | left out of the payload without a message | packed, installed on macOS 27 |
| FIFO in the folder | hangs | error |
| Socket in the folder | left out without a message | left out with a warning |
| Real file whose name starts with `._` | in the `Bom`, not in the payload | in neither, with a warning |
| Owner of the files in `Scripts` | your user | `root:wheel` |
| Modification time before 1970 or after 2106 | cut | error |
| `--scripts` is a file | packed | error |
| Component script that is missing or without `--scripts` | written into `PackageInfo` | error |
| `--version` with the identifier of a `--component` bundle | ignored | used |
| Order of the bundles in `PackageInfo` and in the list of `--analyze` | stable, without a visible rule | sorted by path |
| Bad `--filter` expression | warning, nothing is left out | error |
| Unknown option | warning, it is ignored | error |
| Output is a symbolic link | followed | error |
| Order of the files | that of the disk | sorted by name |
| `SOURCE_DATE_EPOCH` (extension) | ignored | used |
| Output is the identity, keychain, password file or another file that is read | not measured | error |
| Identity, keychain or password file among the packed files | not measured | error |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ❔ | tests not run |
| FreeBSD | ✅ | |
| OpenBSD | ⚠️ | no extended attributes |
| Windows | ⚠️ | only `--nopayload` without `--scripts`, as Windows has no executable bit; run on Windows 11 |
