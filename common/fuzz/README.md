# Fuzz targets of common

libFuzzer targets for the parsers of `common/`. They need Clang with libFuzzer and are built with  
ASan and UBSan by default (`SANITIZE=`). The targets of the tools are in  
[../../xc-unpack/fuzz/](../../xc-unpack/fuzz/) (the whole of xc-unpack),  
[../../xc-sdk-gen/fuzz/](../../xc-sdk-gen/fuzz/), [../../codesign/fuzz/](../../codesign/fuzz/) and  
[../../xc-project-build/fuzz/](../../xc-project-build/fuzz/).

```sh
make -C common/fuzz -j8            # common/fuzz/obj/fuzz-<target>
make -C common/fuzz corpus         # common/fuzz/obj/corpus/<target>/
common/fuzz/obj/fuzz-xar -timeout=10 -rss_limit_mb=2048 -max_total_time=300 \
  /tmp/xar-corpus common/fuzz/obj/corpus/xar
```

The first corpus directory gets the new inputs; keep it outside the repository. `make corpus` writes  
the start corpora from the fixtures of the tests (`tests/scripts/gen-fixtures.py`) and, with the  
`openssl` tool, from the test PKI and from [signed-xar.py](signed-xar.py). `make corpus` in  
`codesign/fuzz` and `xc-project-build/fuzz` writes more seeds for some of these targets into their  
`obj/corpus/for-common/`; copy them into the corpus of the same target.

## Targets

`fuzz.cpp` builds the targets in `TARGETS` of the [Makefile](Makefile), each with its own macro;  
the others have a file `fuzz-<target>.cpp` with a comment at the start that describes the input.

| Target | Input |
|---|---|
| `xarsign` | a XAR archive or its parts, signed again; a mode byte first. The Makefile makes the identity with `mkpki.sh` (needs `openssl`) |
| `xmlwrite` | XML: what the writer makes of a tree parses back to the same tree |
| `xcstrings`, `appicon` | a string catalog; the `Contents.json` of an app icon set |
| `catalog` | the `Contents.json` of a set of an asset catalog; a byte for the type first |
| `xz`, `adc`, `lzvn`, `lzbitmap` | a stream of the compression |
| `gzip` | a gzip stream, compared with libdeflate; a mode byte first |
| `streams` | a zlib, bzip2, xz or .lzma stream for the stream decoders that XAR members use, compared with the decoders of whole buffers; a mode byte first |
| `xar` | a XAR archive: the table, the data of every member, the signatures against the Apple roots and against anchors taken from the input |
| `pbzx` | a pbzx stream (also pbze, pbzz, pbz4, pbzb) |
| `aea`, `aar` | an Apple Encrypted Archive; an Apple Archive stream (a mode byte first) |
| `cpio` | a cpio archive (odc, newc, crc); a mode byte first |
| `macbinary` | a MacBinary file |
| `known` | a file looked up in tables of known archives made from its hashes; a mode byte first |
| `pkg` | an installer package: the members of the components, the cpio archives of the payloads, the signatures with the policies of the installer signers |
| `udif` | a UDIF image or a raw disk: the blocks, the partition table and the files of the HFS volume |
| `hfsplus`, `partitions` | an HFS+ or HFSX volume; a disk with a partition table |
| `sparse` | a `.sparseimage` |
| `zip` | a ZIP archive: its structure and the data of its entries |
| `nib` | a NIB archive, which is written again and compared |
| `ticket` | a notary ticket, a package with the records of a ticket behind it, or a disk image with its signature; a mode byte first |
| `apfs` | changes of a small APFS container whose checksums and hashes are computed again: the checkpoints, the trees, the files, their content and resource forks; a mode byte first |
| `png`, `icc`, `jpeg` | a PNG, a mode byte first, through the color conversion and scaling; an ICC profile; the markers of a JPEG file |
| `car` | changes of a small compiled asset catalog, or a whole one: its structure and the data of its renditions; a mode byte first |
| `der`, `x509`, `pkcs12`, `cms` | DER; certificates, keys and PEM; PKCS#12 files; CMS signatures and time-stamp tokens |
| `crypto` | RSA and ECDSA verification, CBC decryption and hashes on every crypto backend, compared; a header first |
| `requirements`, `blob`, `signature`, `macho`, `ar` | code requirements; super blobs; the parts of a code signature; Mach-O files; static libraries |
| `xcode` | the signature of Xcode.app in the disk images of Xcode 4.3 to 7.3.1, in parts; a header first |
| `regex`, `http`, `openstep`, `plist`, `xml` | patterns and text; URLs and responses; OpenStep and other property lists; XML |

The crypto backend of the other targets is the default one (OpenSSL if it is built in). To fuzz  
the builtin backend there, run a second instance with `OSXCROSS_TOOLS_CRYPTO=builtin`.

`make LZFSE=1` builds the targets with the LZFSE library, so that the LZFSE data of the corpora  
(`pbze`, AEA, ULFO blocks, decmpfs types 11 and 12) is decoded; without it that data ends with  
"not supported".

## Seeds from Apple's files

Files of Apple must not go into the repository, but parts of them can seed a local run. Write  
them into the corpus directory of the run, not into `obj/corpus/`, which `make corpus`  
replaces:

```sh
# The first megabyte of an .xip holds the header, the table of contents and
# the signatures.
head -c 1000000 Xcode_26.xip > /tmp/xar-corpus/xcode-prefix
# An installer package of a few hundred kilobytes, whole.
cp small.pkg /tmp/xar-corpus/
```

A prefix of a real archive keeps its valid signature, because the signatures cover the table,  
not the data. For the xc-unpack target, put its header in front (see  
[fuzz-tool.cpp](../../xc-unpack/fuzz/fuzz-tool.cpp)), for example `printf '\001\000\000'` for  
`ls -s`.
