# Module directory

| Path | Contents |
|---|---|
| `base/plist/` | Property lists: reading XML and binary, writing XML and binary; the OpenStep format (`openstep.*`). |
| `base/json/` | JSON reader and writer. |
| `base/xml/` | XML: a scanner (`scanner.h`: tokens, entities and character references), a tree reader (`element.h`: elements, attributes and text, with limits and a few rules set by `Settings`) and a writer (`writer.h`: the layout of libxml2's formatted output). The property list reader is built on the scanner. |
| `base/http/` | HTTP POST requests (time-stamp authorities). |
| `base/util/bytes.*` | Byte buffers, byte order, hexadecimal text. |
| `base/util/text.*` | Base64, UTF-8, and string primitives: prefix and suffix tests, trimming, ASCII lower case, escaping of control characters. |
| `base/util/output-file.*`, `signing-time.*` | `OutputFile`: a file that appears at its destination only when it is complete (temporary file, checked close, rename; the input is never the destination). `getSigningTime()`: validated `SOURCE_DATE_EPOCH` or the current time. |
| `base/util/file.*` | Reading and writing files, paths, directory trees, links, modification times, modes. |
| `base/util/format.*` | Sizes, durations and plurals as short text for messages. |
| `base/util/glob.*` | Shell patterns for file names. |
| `base/util/regex.*` | Regular expressions of POSIX with the behavior of macOS. |
| `base/util/worker-pool.*`, `base/util/thread-budget.*` | `WorkerPool`: worker threads that run queued jobs with a bound on queued and running jobs, each job while it holds a slot of a `ThreadBudget`, which limits the busy threads of several pools (needs `THREAD_FLAGS` when linking). |
| `base/util/ordered-pool.*` | A thread pool with a bounded queue that returns the results in the order of the jobs (needs `THREAD_FLAGS` when linking). |
| `pch/` | The precompiled header of the build, see [below](building.md#precompiled-header). |
| `tools/shasum.cpp` | `shasum [-a 1\|256\|384] <file>...`: prints digests like `sha256sum`. Built with `tools/shasum.mk` by `formats/third_party/fetch.sh` when the machine has no checksum tool. |
| `base/platform/` | The interface to the operating system (`platform.h`) and its implementations for POSIX systems (`posix/`) and Windows (`win32/`). `process.h` (running other programs, with the output captured or collected from several at once) and `lock.h` (a lock of a directory between processes) have only a POSIX implementation. `tree.h` walks a directory tree with the owner ids, times and link targets (Windows: an error). `directory.h` has `Directory`, an open directory whose entries are created and opened by one name at a time without following links, for writing the tree of an untrusted archive (Windows: an error). |
| `crypto/` | Hashes, RSA, ECDSA, ciphers and key derivation behind one interface (`crypto.h`), with the backends OpenSSL (`openssl/`) and builtin (`builtin/`, which has `sha.*`: SHA-1, SHA-256 and SHA-384; SHA-1 and SHA-256 use the SHA extensions of `x86` CPUs when there are any, and `OSXCROSS_TOOLS_SHA=generic` selects the C code). `md5.*` is MD5; `der/`, `x509/` (certificates, private keys, PEM, PKCS#12), `keychain/` (the files of keychains and the identities in them), `identity/` (looking up signing identities and completing Apple chains from built-in issuers), `cms/` (CMS signatures, time stamps) and `trust/` (certificate paths to fixed trust anchors for one purpose, at one time or with expired certificates allowed, without revocation) are built on the interface. |
| `codesign/` | Apple's code signature format: `blob/` (the indexed blob that signatures and requirement sets are, with its magic numbers, reader and writer), `signature/` (embedded and detached signatures, CodeDirectory, entitlements, launch constraints) and `requirements/` (compiling, decompiling and evaluating code requirements). It holds the format and its parsing only: which of several valid results codesign prefers, the option spellings and the signing flow are in the tool. |
| `formats/compress/` | Decoders and encoders: zlib, gzip (the decoder streams, with a window of 32 KiB), xz, ADC and the built-in LZBITMAP decoder. The output interface `Sink`. |
| `formats/archive/` | The Apple root certificates built in from `third_party/apple-roots/` (`apple-roots.h`), the table of known Xcode archives without a signature, built in from `formats/known-archives/` (`known-archives.h`, looked up by size and hash) and the check of signed AEA headers and segments (`aea-signature.h`), Apple's RSA and CMS signatures of XAR archives (the chain at the time of the time-stamp, or with expired certificates when there is none) and of the archived member data against the table (`xar-signature.h`); readers of XAR, pbzx, AEA, Apple Archive, cpio (also inside a gzip stream) and the MacBinary header, and a tar writer; `decodeChunks()`, which decodes independent chunks (pbzx, AEA segments) on several threads and hands them on in order; `HashingSource`, a `Source` that hashes what is read; the input interface `Source` and `FileSource`, a `Source` on a file (or a part of it). |
| `formats/archive/` (packages) | `pkg.h` finds the `Payload` members of a component or product archive and reads their cpio archives (plain, gzip, xz, bzip2, pbzx); `xar-member.h` has the checks of the members against the table and the lookups of hard links; `xar-sign.h` signs a XAR archive as Apple's productsign does (`signXar()`); `xar-signature.h` can also inspect a signature in detail (`inspectXarSignature()`) and has the policies of the installer signers (`getInstallerTrust()`). |
| `formats/extract/` | `unpack::Extractor`, which writes the entries of an archive into a directory, one name at a time through `platform::Directory`, with the checks of names, existing entries, links and limits (`extractor.h`, `names.h`), which knows nothing of the formats; `TreeWriter` creates directories and writes files in parallel; and `CpioExtraction` (`cpio-extraction.h`), which writes a cpio archive with it in two passes, also below a directory such as the `Payload` of a package. |
| `formats/image/` | UDIF disk images, partition tables, a common volume interface, decmpfs file compression, HFS+ and HFSX readers, and APFS support under `apfs/`. |
| `base/hmap/` | Header maps (`.hmap`): writing and reading, as Clang reads them. |
| `base/udif/` | The 512-byte trailer of a UDIF disk image (.dmg): the magic and the fields (`trailer.h`). The readers of the images are in `formats/image/`. |
| `base/macho/` | Reading and editing Mach-O files (thin and universal): load commands, room for a code signature. |
| `formats/third_party/` | liblzma, libdeflate and libbz2: versions, make fragments, the test of a system library, `fetch.sh`; the manifests for Apple roots and intermediate certificates (`apple-roots/`) ([README](../formats/third_party/README.md)). |
| `formats/known-archives/` | The manifest of known Xcode archives, the scripts that write it and the table for the build ([README](../formats/known-archives/README.md)). |
| `fuzz/` | libFuzzer targets of the parsers: formats, the stream decoders, DER, certificates, PKCS#12, CMS, the crypto backends against each other, requirements, regular expressions, URLs, the formats of the signature, Mach-O files, installer packages, property lists and XML (`make -C fuzz`, needs `clang`; see [fuzz/README.md](../fuzz/README.md)). |

## Including headers

Add the repository root to the include path.  
For example, include the property list reader as `"common/base/plist/plist.h"`.  
Headers define the namespaces for each component.

## Layer boundaries

[check_coding_style.sh](../check_coding_style.sh) checks the include paths against the
[layer rules](../../CODING_STYLE.md#layers-and-includes).

- The platform, property list, HTTP, JSON, XML and utility code share the bottom layer of
  `base/`.  
  XML depends only on utilities.  
  Mach-O, header maps and UDIF can use that layer
  and their own headers.
- In `codesign/`, `blob/` is independent of its siblings.  
  `requirements/` can use `blob/`.  
  `signature/` can use both.  
  All three can use `crypto/` and `base/`.
- In `formats/`, `compress/` depends on `crypto/` and `base/`.  
  Archive readers can also use
  compression.  
  Image readers and extraction code can use archives and compression.

Keep external headers in their adapters.  
Only `xz.cpp` includes `lzma.h`, `bzip2.cpp` includes `bzlib.h` and `lzfse.cpp` includes `lzfse.h`.  
The libdeflate adapters are `gzip.cpp`, `gzip-reference.cpp` and `zlib.cpp`.
