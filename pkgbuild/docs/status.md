# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design

Unsigned packages were compared with those of `pkgbuild` of macOS 27.

## Contents of a package

| Feature | | Notes |
|---|---|---|
| `--root` | ✅ | |
| `--nopayload` | ✅ | |
| `--component`, `--component-plist`, `--analyze` | ✅ | |
| Bundles inside `--root` | ✅ | Listed in `PackageInfo`, sorted by their paths |
| `--scripts` | ✅ | `preinstall` and `postinstall` |
| `--identifier`, `--version`, `--install-location` | ✅ | |
| `--ownership` | ✅ | |
| `--quiet` | ✅ | |
| `--filter` | ✅ | |
| Hard links, symbolic links, set-ID and sticky bits | ✅ | |
| Extended attributes | ✅ | |
| `--prior`, `--min-os-version` | ✅ | |
| `--compression legacy` or `latest` | ⚠️ | `latest` gives pbzx from 10.10 on, also where Apple uses LZFSE (26.4 on); installed on macOS 27 |
| `--large-payload` | ✅ | Without it, a file of 8 GiB or more is refused |
| `--sign`, `--keychain`, `--cert`, `--timestamp` | ✅ | Checked on macOS 27 with test certificates; Apple's `pkgbuild` was not run with one |
| `--timestamp=<url>` | ✅ | Extension, with `http://` or `https://` |

## Differences from Apple's `pkgbuild`

| Case | Apple | Here |
|---|---|---|
| Owner of names with composed characters such as `ä` | The owner of your file (a defect) | `root:wheel` |
| Name of 255 bytes | Left out of the payload without a message | Packed, installed on macOS 27 |
| FIFO in the folder | Hangs | Error |
| Socket in the folder | Left out without a message | Left out with a warning |
| Real file whose name starts with `._` | In the `Bom`, not in the payload | In neither, with a warning |
| Owner of the files in `Scripts` | Your user | `root:wheel` |
| Modification time before 1970 or after 2106 | Cut | Error |
| `--scripts` is a file | Packed | Error |
| Component script that is missing or without `--scripts` | Written into `PackageInfo` | Error |
| `--version` with the identifier of a `--component` bundle | Ignored | Used |
| Order of the bundles in `PackageInfo` and in the list of `--analyze` | Stable, without a visible rule | Sorted by path |
| Bad `--filter` expression | Warning, nothing is left out | Error |
| Unknown option | Warning, it is ignored | Error |
| Output is a symbolic link | Followed | Error |
| Order of the files | That of the disk | Sorted by name |
| `SOURCE_DATE_EPOCH` (extension) | Ignored | Used |
| Output is a file that is read or packed | Replaced.<br>A script or a file of the payload arrives empty | Error |
| Output is the identity, keychain or password file | Not measured | Error |
| Identity, keychain or password file among the packed files | Not measured | Error |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ✅ | Files have no extended attributes there |
| Windows | ⚠️ | Only `--nopayload` without `--scripts`, as Windows has no executable bit |
