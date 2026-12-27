# What works and what does not

✅ works · ⚠️ works partly · ❌ does not work · ❔ still to be checked

The Distributions that it writes are compared with those of `productbuild` of macOS 27.

| Feature | | Notes |
|---|---|---|
| `--package` | ✅ | |
| `--synthesize` | ✅ | |
| `--product` | ⚠️ | predicates: comparisons, `AND`, `OR`, `NOT` and lists only |
| `--identifier`, `--version`, `--ui` | ✅ | |
| `--sign`, `--keychain`, `--cert`, `--timestamp` | ✅ | checked on macOS 27 with test certificates; Apple's `productbuild` was not run with one |
| `--timestamp=<url>` | ✅ | extension, with `http://` or `https://` |
| `--distribution`, `--package-path`, `--resources` | ✅ | |
| `--scripts` | ✅ | |
| `--component`, `--root` | ✅ | |
| `--component-compression` | ⚠️ | `none` is missing |
| `--content`, `--plugins`, `--large-payload` | ❌ | |

## Differences from Apple's `productbuild`

| Case | Apple | Here |
|---|---|---|
| Two packages with one file name | not measured | error |
| A `--component` and a `--package` with one identifier | both `pkg-ref` entries name the file of the package | each names its own file |
| Entries of a folder in the payload | in the order of the file system | sorted by name |
| Two output paths | the last one | usage error |
| Package with a damaged member | not measured | error |
| `--distribution` | writes the document anew | keeps the text and changes only what the product needs |
| Package of a Distribution not found, or an absolute package URL | warning, product without it | error |
| A product archive as package of a Distribution | warning, goes in | error |
| Absolute resource path | the file is copied | error |
| Two resources with one name | one of them wins | error |
| A missing resource file or resource folder, or a path with `..` | ignored | error |
| A link that leads out of the resource or package folder | followed | error |
| `pkg-ref` with another `packageIdentifier` | warning | error |
| External or parameter entities and external DTDs | not measured | error |
| Encodings other than UTF-8 and Latin-1 | not measured | error |
| Output is the identity, keychain, password file or another file that is read | not measured | error |
| Identity, keychain or password file among the packed files | not measured | error |

## Hosts

| Host | | Notes |
|---|---|---|
| Linux | ✅ | |
| macOS | ❔ | tests not run |
| FreeBSD | ✅ | |
| OpenBSD | ✅ | |
| Windows | ⚠️ | finished packages only, no `--component`, `--root` or `--scripts`. Run on Windows 11: `--package`, `--synthesize --product`, `--distribution` with `--resources` and `--sign` |
