# Status

✅ works · ⚠️ works partly · ❌ does not work · ℹ️ by design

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
| `--content`, `--large-payload` | ✅ | |
| `--plugins` | ❌ | |

## Differences from Apple's `productbuild`

| Case | Apple | Here |
|---|---|---|
| Two packages with one file name | Only the first goes in, and both `pkg-ref` entries name it | Error |
| A `--component` and a `--package` with one identifier | Both `pkg-ref` entries name the file of the package | Each names its own file |
| Entries of a folder in the payload | In the order of the file system | Sorted by name |
| Two output paths | The last one | Usage error |
| Package with a damaged `Bom`, `Payload` or `Scripts` | Goes into the product as it is | Error |
| `--distribution` | Writes the document anew | Keeps the text and changes only what the product needs |
| Package of a Distribution not found, or an absolute package URL | Warning, product without it | Error |
| A product archive as package of a Distribution | Warning, goes in | Error |
| Absolute resource path | The file is copied | Error |
| Two resources with one name | One of them wins | Error |
| A missing resource file or resource folder, or a path with `..` | Ignored | Error |
| A link that leads out of the resource or package folder | Followed | Error |
| `pkg-ref` with another `packageIdentifier` | Warning | Error |
| External or parameter entities and external DTDs | Entities are expanded, also from other files.<br>A DTD is not read | Error |
| Encodings other than UTF-8 and Latin-1 | Accepted, such as UTF-16 and Windows-1252 | Error |
| Output is a file that is read or packed | Hangs if it is a component package, and leaves it empty.<br>A script arrives empty | Error |
| Output is the identity, keychain or password file | Not measured | Error |
| Identity, keychain or password file among the packed files | Not measured | Error |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ✅ | |
| FreeBSD | ✅ | |
| OpenBSD | ✅ | |
| Windows | ⚠️ | Finished packages only, no `--component`, `--root` or `--scripts` |
