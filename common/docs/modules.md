# Modules

- [base](#base)
- [crypto](#crypto)
- [tls](#tls)
- [codesign](#codesign)
- [formats](#formats)
- [resources](#resources)
- [Other directories](#other-directories)
- [Dependencies](#dependencies)

The comments in the headers describe the functions.

## base

| Path | Contents |
|---|---|
| `platform/platform.h` | Files, environment, terminal and threads. See [Platform](platform.md). |
| `platform/directory.h` | `Directory`, which writes the files of untrusted archives |
| `platform/tree.h` | Walks through a directory with owners, times and link targets |
| `platform/platform.h`: `overwriteFile()` | Replaces the content of a file in place |
| `platform/process.h` | Runs programs and collects their output, also from several at once |
| `platform/sandbox.h` | Runs a program that is not trusted, on Linux only |
| `platform/lock.h` | Locks a directory against other processes |
| `platform/net.h` | Network connections |
| `plist/plist.h` | Reads and writes XML and binary property lists |
| `plist/openstep.h` | Reads property lists in the OpenStep format |
| `plist/load.h` | Reads any property list format as CoreFoundation does |
| `plist/convert.h` | Reads JSON as a property list and writes numbers as CoreFoundation |
| `json/json.h` | Reads and writes JSON |
| `xml/scanner.h` | Splits XML into tokens. The property list reader uses it. |
| `xml/element.h` | Reads XML into a tree, with limits and a few rules in `Settings` |
| `xml/writer.h` | Writes XML in the layout of libxml2 |
| `http/http.h` | HTTP requests with a time limit, optionally through a proxy |
| `http/response.h` | Parser for HTTP responses |
| `http/date.h` | Reads the dates in HTTP headers |
| `http/stream.h` | Interfaces for the connection. The module `tls` implements them for `https`. |
| `macho/` | Reads and edits Mach-O files, also universal ones |
| `hmap/hmap.h` | Reads and writes header maps (`.hmap`) |
| `udif/trailer.h` | Trailer of a disk image. The readers for disk images are in `formats/image/`. |

The helpers are in `util/`:

| Header | Contents |
|---|---|
| `bytes.h` | Byte buffers, byte order and hexadecimal text |
| `text.h` | Base64, UTF-8, trimming, prefixes and escaping of control characters |
| `format.h` | Sizes, times and plurals for messages |
| `file.h` | Reading and writing whole files, paths, directories, links, times and modes |
| `standard-output.h` | Turns a failed write to the standard output into an error at the end of a program |
| `output-file.h` | `OutputFile`, a file that only appears under its name when it is complete |
| `publisher.h` | `Publisher`, which writes all outputs of a run, files and folders, or none, and removes the old ones of a failed run |
| `signing-time.h` | The current time, or `SOURCE_DATE_EPOCH` |
| `civil-time.h` | Dates and times |
| `glob.h` | Shell patterns for file names |
| `long-options.h` | Reads a command line of long options as `getopt_long()` does |
| `cksum.h` | The checksum of POSIX `cksum` |
| `regex.h` | POSIX regular expressions that behave as on macOS |
| `ordered-pool.h` | [Parallel jobs with ordered results](ordered-pool.md) |
| `worker-pool.h` | `WorkerPool`, a queue of jobs with limits |
| `thread-budget.h` | `ThreadBudget`, a common limit for the busy threads of several pools |

Programs that use one of the pools need `THREAD_FLAGS` when they are linked.

## crypto

`crypto.h` is the interface for hashes, RSA, ECDSA, ciphers and key derivation. It has two implementations:

- `openssl/` uses OpenSSL or LibreSSL.
- `builtin/` needs no library. On x86 CPUs with SHA extensions, it uses them for SHA-1 and SHA-256.  
  `OSXCROSS_TOOLS_SHA=generic` selects the C++ code instead.

The other parts use this interface:

| Path | Contents |
|---|---|
| `md5.h` | MD5 |
| `auth/` | Logins to web services: JSON Web Tokens with ES256, and Signature Version 4 of Amazon S3 |
| `der/` | DER |
| `x509/` | Certificates, private keys, PEM and PKCS#12 |
| `keychain/` | Reads keychain files and the identities in them |
| `identity/` | Finds signing identities, also those of installer packages (`installer.h`), and adds missing certificates of Apple |
| `cms/` | CMS signatures and timestamps |
| `trust/` | Checks a certificate chain up to a fixed root, for one purpose and at a given time. It does not check revocation. |

## tls

`tls.h` has a `Connector` for `http/http.h`, which then can use `https`:

```cpp
http::send(request, &tls::getConnector(), deadline, response, error);
```

The certificate and the host name are always checked, and TLS 1.2 is the oldest version.  
Redirects are not followed. The caller gets the response with its status.

| Path | Contents |
|---|---|
| `openssl/`, `mbedtls/` | The [two implementations](building.md#variables-of-the-tls-library), each with the program that tests the library during the build |
| `trust.cpp` | Finds the root certificates |
| `tls-choose.sh`, `tls-check.sh`, `fetch-mbedtls.sh` | Choose the library during the build |

Only the tools that need `https` use this module, because it links `libssl` or downloads Mbed TLS.

## codesign

| Path | Contents |
|---|---|
| `blob/` | Reads and writes the blobs that signatures consist of |
| `signature/` | Embedded and detached signatures, CodeDirectory, entitlements and launch constraints |
| `requirements/` | Compiles, decompiles and evaluates code requirements |
| `verify/` | Checks signatures, and selects the architectures and the CodeDirectory to show |
| `bundle/` | Reads the layout of apps and frameworks, and checks their signature with all resources and nested code |
| `distribution/` | Checks software for macOS against Apple's rules for Developer ID and notarization, and returns the findings |
| `dmg/` | Reads the trailer of a UDIF disk image and the signature that it names |
| `ticket/` | Reads the tickets of Apple's notary service and checks their signature. `verify/notarization.h` checks which code a ticket names |

The signing process and the options are in the tool `codesign`.

## formats

**`compress/`** decodes zlib, gzip, xz, bzip2, ADC, LZVN, LZBITMAP and LZFSE, and writes zlib, gzip and xz.  
`sink.h` is the interface for the output.

**`archive/`** reads archives. `source.h` is the interface for the input, and `file-source.h` implements it for files.

| Header | Contents |
|---|---|
| `xar.h`, `xar-member.h` | XAR archives, checks of their members and hard links |
| `xar-signature.h` | Checks signatures of Apple and of installer packages (`inspectXarSignature()`, `getInstallerTrust()`) |
| `xar-data.h` | Checks the heap data of an existing archive and moves it into a new one |
| `xar-sign.h` | Signs a XAR archive as Apple's `productsign` does (`signXar()`) |
| `xar-writer.h` | Writes XAR archives, also signed, from a prepared table and data ranges (`XarWriter`) |
| `bom.h` | Writes the Bom files of installer packages (`writeBom`) |
| `bom-reader.h` | Reads them, for `lsbom` (`BomReader`) |
| `bom-store.h` | The container of Bom files and compiled asset catalogs: blocks, variables and trees (`BomStoreWriter`, `BomStoreReader`) |
| `xar-ticket.h` | Finds and writes the ticket of Apple's notary service at the end of a package |
| `pkg.h` | Finds the payloads of an installer package and reads their cpio archives |
| `cpio.h`, `gzip-cpio.h`, `stream-cpio.h`, `cpio-links.h` | cpio archives, also compressed ones, and their hard links |
| `pbzx.h`, `aar.h`, `macbinary.h` | pbzx (reads and writes), Apple Archive and MacBinary |
| `aea.h`, `aea-signature.h` | AEA archives and their signature |
| `chunks.h` | `decodeChunks()`, which decodes chunks with several threads and returns them in order |
| `hashing-source.h` | `HashingSource`, an input that computes a hash of everything that is read |
| `tar.h` | Writes tar archives |
| `apple-roots.h` | Apple's root certificates, built in from `third_party/apple-roots/` |
| `known-archives.h` | Known Xcode downloads without a signature, built in from `known-archives/` |

**`image/`** reads disk images, partition tables, HFS+, HFSX  
and APFS (`apfs/`), and compressed files on them (`decmpfs.h`).  
`volume.h` is the common interface of the file systems.  
`sparse.h` gives the disk of a sparse image or sparse bundle as a source. Apple does not document  
these formats, and the reader was not tested with an image of Apple's `hdiutil`.

For writing disk images:

| Header | Contents |
|---|---|
| `hfs-names.h` | The names of HFS+: decomposition, case folding and order |
| `hfs-btree-writer.h` | Builds the B-trees of an HFS+ volume |
| `hfsplus-writer.h` | Writes an HFS+ volume from entries and sources in memory |
| `disk-volume.h` | What a file system and a disk give to the writers of disks and images |
| `metadata-limit.h` | The limit for the memory of the metadata of a volume |
| `gpt-writer.h` | The disk around a volume: a GUID partition table or none |
| `udif-writer.h` | Writes a UDIF disk image of a disk, compressing in several threads |
| `udif-checksum.h` | The checksums of a UDIF image |
| `disk-copy.h` | The disk of an existing disk image or raw disk, to write it again |
| `raw-writer.h` | Writes the sectors of a disk without a container |
| `hfs-format.h` | Values of HFS+ that the reader and the writer share |

For compiled asset catalogs (`Assets.car`):

| Header | Contents |
|---|---|
| `car.h` | `CarWriter`, which writes catalogs with colors, bitmaps, data and icons for macOS, iOS and Mac Catalyst |
| `car-reader.h` | `CarReader`, which reads and checks catalogs, and `dumpCar()`, which describes one as text |
| `car-format.h` | The numbers and sizes of the format that the writer and the reader share |
| `car-names.h` | The normalization and the identifiers of asset names |

For the images that catalogs are made of:

| Header | Contents |
|---|---|
| `bitmap.h` | `Bitmap`, the decoded pixels, and the limits of images |
| `png.h` | PNG decoder for every color type, depth and interlacing, and an 8-bit encoder |
| `jpeg-info.h` | Size, components, orientation and profile of a JPEG file, without decoding it |
| `exif.h` | The orientation in Exif data |
| `color-profile.h` | ICC matrix profiles and the PNG color chunks, converted to sRGB |
| `bitmap-ops.h` | Scaling down, gray to color and premultiplied 8-bit pixels |

**`extract/`** writes the files of an archive into a directory:

- `Extractor` checks names, existing files, links and limits. It does not know the format of the archive.
- `TreeWriter` creates directories and writes files in parallel.
- `CpioExtraction` extracts a cpio archive in two passes, also into a subdirectory such as `Payload`.

**`diskimage/`** makes disk images, above the formats. `hdiutil` and `diskutil` use it; it knows nothing of a command line.

| Header | Contents |
|---|---|
| `create.h` | An image of source folders or of an empty volume (`create()`) |
| `convert.h` | The disk of a UDIF image or raw disk written again (`convert()`) |
| `collector.h` | What source folders and files put into a volume |
| `collected-file.h` | Reads a file of a source, which must not change meanwhile |
| `attribute-source.h` | Reads large extended attributes when they are written |
| `image-output.h` | The image that is written to a temporary file and renamed, with the signals held back; how it is written and checked |

**`package/`** is what an installer package is, one job per file:

| Header | Contents |
|---|---|
| `component-package.h` | Makes the members of a component package and adds them to an XAR archive |
| `direct-component.h` | Prepares the component package of one bundle or folder that productbuild packs |
| `component-import.h` | Checks an existing component package and copies its members into an XAR archive |
| `component.h` | What a component package gives to an archive, packed now or imported |
| `package-info.h` | Reads and writes `PackageInfo` |
| `distribution.h` | Writes the Distribution of a product |
| `distribution-edit.h` | Reads a Distribution that was written elsewhere and changes only what a product needs |
| `predicate.h` | Writes hardware requirement predicates as NSPredicate formats them |
| `package-search.h` | Finds the package that a URL of a Distribution names |
| `resources.h` | Finds the files that a Distribution names in the resource folder |
| `requirements.h` | Reads a product definition and gives the ranges of macOS versions that it allows |
| `bundles.h` | Finds the bundles among the entries of a package |
| `component-properties.h` | The component property list and the bundle lists of `PackageInfo` |
| `tree.h` | Collects the entries of a folder that goes into a package |
| `cpio-entries.h` | Writes collected entries into a cpio archive, checking that the files did not change |
| `payload.h` | The cpio payload of a folder, and what the Bom and `PackageInfo` say of it |
| `scripts.h` | The `Scripts` member of a package |
| `signing.h` | Identity and time stamp of the signature of an installer |
| `product-archive.h` | Puts the Distribution and the components into the archive of a product |
| `file-list.h` | Device and file numbers: the files a run has read, and those that must not be packed |
| `output.h` | Temporary files of members and the package that appears only when complete |
| `paths.h` | Checks the folders a package is made from and its output path |

**`third_party/`** contains the versions and build rules of liblzma, libdeflate, libbz2 and LZFSE,  
and the list of Apple's certificates. See its [README](../formats/third_party/README.md).

**`known-archives/`** contains the list of known Xcode downloads and its scripts.  
See its [README](../formats/known-archives/README.md).

## resources

The code is in `formats/resources/`. It is a library of its own, so that a tool that needs no archives  
does not build the compression libraries.

| Header | Contents |
|---|---|
| `string-catalog.h` | Compiles string catalogs (`.xcstrings`) into the tables of `.strings` and `.stringsdict` files |
| `asset-catalog.h` | Reads asset catalogs (`.xcassets`) into their sets and reports what it does not read |
| `app-icon.h` | Reads app icon sets of asset catalogs and chooses the images of a platform |
| `icns.h` | Writes `.icns` files and reads the size of a PNG file |
| `nib-archive.h` | Reads and writes the NIBArchive container of compiled Interface Builder files (`.nib`) |
| `object-graph.h` | Objects as `NSCoder` sees them: typed values, references, lists, dictionaries, strings, numbers and data, with the keys of each class from a table of class rules |
| `nib-encoder.h` | Turns an object graph into a NIB archive: the order and the numbers of the objects, equal objects and the encodings |

## Other directories

| Path | Contents |
|---|---|
| `pch/` | [Precompiled header](building.md#precompiled-header) |
| `tools/shasum.cpp` | A small `shasum`. `build-shasum.sh` builds it for `third_party/fetch.sh` and macho-run if the system has no checksum tool. |
| `fuzz/` | [Fuzz targets](../fuzz/README.md) |
| `tests/` | [Tests](testing.md) |

## Dependencies

The [coding style](../../CODING_STYLE.md#layers-and-includes) has the complete rules. In short:

- `base`: the directories `platform`, `plist`, `json`, `xml`, `http` and `util` form the lowest layer.  
  `macho`, `hmap` and `udif` can use them. `xml` only uses `util`.
- `tls`: only uses `platform`, `http` and `util`.
- `codesign`: `requirements` can use `blob`, `signature` can use both, `dmg` can use these three, `verify` can use these four and `ticket`, `bundle` can use all of these, and `distribution` also `bundle`. `ticket` uses none of them.
- `formats`: `archive` can use `compress`. `image` can use both. `extract` can use `compress` and `archive`. `package` (installer packages) can use `compress` and `archive`, and they do not use it. `diskimage` can use `compress`, `archive` and `image`, and none of them uses it.

Only one place includes the headers of an external library:

| Header | Included by |
|---|---|
| OpenSSL | `crypto/openssl/`, `tls/openssl/` |
| Mbed TLS | `tls/mbedtls/` |
| `lzma.h` | `formats/compress/xz.cpp` |
| `bzlib.h` | `formats/compress/bzip2.cpp` |
| `lzfse.h` | `formats/compress/lzfse.cpp` |
| `libdeflate.h` | `gzip.cpp`, `gzip-reference.cpp` and `zlib.cpp` in `formats/compress/` |
