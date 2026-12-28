# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design · ❔ still to be checked

## Inputs

| Input | | Notes |
|---|---|---|
| Xcode 4.3 to at least 27.3 (`.dmg`, `.xip`, `.aea`) | ✅ | A tarball for each SDK |
| Xcode 3, and Xcode 4.1 and 4.2 for Lion | ✅ | Extracts [Apple's `.pkg` SDKs](supported-inputs.md#old-versions-of-xcode) |
| Xcode 1 and 2 (`.dmg`, `.dmg.bin`) | ✅ | A tarball for each SDK |
| Command Line Tools (CLT) for Xcode 8.2 or later | ✅ | |
| Installed Xcode or CLT | ✅ | Not on Windows |
| Disk images with LZFSE | ✅ | Needs a build with `LZFSE=1` |

Older CLT are recognized, but [they contain no SDK](supported-inputs.md#old-command-line-tools).

## SDKs

| Platform | | Notes |
|---|---|---|
| macOS | ✅ | |
| iOS, tvOS, watchOS and visionOS, with their simulators | ✅ | If the input contains them |
| Hard links in an SDK | ℹ️ | Become separate files; [xc-unpack](../../xc-unpack/README.md) keeps hard links |

## Tarballs

| Feature | | Notes |
|---|---|---|
| gzip and xz | ✅ | See [Compression](compression.md) |
| Reproducible tarballs (`--reproducible`) | ✅ | See [Reproducible tarballs](compression.md#reproducible-tarballs) |

## Checks

Checksums are always compared. `--verify-signature` also checks Apple's signature.

| Input | Checksums | Signature | Notes |
|---|---|---|---|
| Xcode 8 and later | ✅ | ✅ | |
| Xcode 6 and 7 | ❌ | ✅ | The signature covers the files of the SDKs |
| Xcode 1 to 5.1.1 | ⚠️ | ℹ️ | Too old for a signature.<br>The file is compared with a [static hash list](checks.md#which-downloads-can-be-checked) instead. |
| Command Line Tools (CLT) | ✅ | ✅ | |
| Installed Xcode or CLT | ❌ | ❌ | |

Revoked certificates are not detected. See [Checking downloads](checks.md) for the details.

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ✅ | Only the tests that depend on the system were run |
| Windows | ⚠️ | An installed Xcode or CLT cannot be used |
