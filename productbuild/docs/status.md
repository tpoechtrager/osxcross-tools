# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design · ❔ still to be checked

The Distributions that it writes are compared with those of `productbuild` of macOS 27.

| Feature | | Notes |
|---|---|---|
| `--package` | ✅ | |
| `--synthesize` | ✅ | |
| `--product` | ⚠️ | Predicates: comparisons, `AND`, `OR`, `NOT` and lists only |
| `--identifier`, `--version`, `--ui` | ✅ | |
| `--sign`, `--keychain`, `--cert`, `--timestamp` | ✅ | Checked on macOS 27 with test certificates; Apple's `productbuild` was not run with one |
| `--timestamp=<url>` | ✅ | Extension, with `http://` or `https://` |
| `--distribution`, `--package-path`, `--resources` | ✅ | |
| `--scripts` | ✅ | |
| `--component`, `--root` | ✅ | |
| `--component-compression` | ✅ | |
| `--content`, `--plugins`, `--large-payload` | ❌ | |

## Differences from Apple's `productbuild`

| Case | Apple | Here |
|---|---|---|
| Two packages with one file name | Not measured | Error |
| A `--component` and a `--package` with one identifier | Both `pkg-ref` entries name the file of the package | Each names its own file |
| Entries of a folder in the payload | In the order of the file system | Sorted by name |
| Two output paths | The last one | Usage error |
| Package with a damaged member | Not measured | Error |
| `--distribution` | Writes the document anew | Keeps the text and changes only what the product needs |
| Package of a Distribution not found, or an absolute package URL | Warning, product without it | Error |
| A product archive as package of a Distribution | Warning, goes in | Error |
| Absolute resource path | The file is copied | Error |
| Two resources with one name | One of them wins | Error |
| A missing resource file or resource folder, or a path with `..` | Ignored | Error |
| A link that leads out of the resource or package folder | Followed | Error |
| `pkg-ref` with another `packageIdentifier` | Warning | Error |
| External or parameter entities and external DTDs | Not measured | Error |
| Encodings other than UTF-8 and Latin-1 | Not measured | Error |
| Output is the identity, keychain, password file or another file that is read | Not measured | Error |
| Identity, keychain or password file among the packed files | Not measured | Error |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ❔ | Tests not run |
| FreeBSD | ✅ | |
| OpenBSD | ✅ | |
| Windows | ⚠️ | Finished packages only, no `--component`, `--root` or `--scripts`. Run on Windows 11: `--package`, `--synthesize --product`, `--distribution` with `--resources` and `--sign` |
