# Format of a signed package

This page is for developers. It describes what `productsign` writes and how it differs from Apple's tool.  
The format was measured with Apple's `productsign` on macOS 26 and test certificates.

A package is a XAR archive. It consists of a header, a compressed table of contents and the heap with the data.

## Table of contents

- The table is written again, with one space per level as libxml2 does it.
- `<creation-time>` is the time of signing.
- The signature elements come first. The old elements follow in the old order with their attributes.
- Unknown elements and attributes stay. Comments and processing instructions are dropped.

## Heap

| Data | Size |
|---|---|
| SHA-1 of the compressed table | 20 bytes |
| RSA signature | the size of the key |
| CMS signature, filled up with zeros | 6144 bytes, or 9216 with a timestamp |
| The members, unchanged and in the old order | |

An existing signature is replaced, and data that no element refers to is dropped.

A notarization ticket that `stapler` appended to the package is dropped too, with a warning.  
It belongs to the old signature, so notarize the signed package again.

## Input that is refused

`productsign` writes nothing if

- members share or overlap a part of the heap, or lie outside of the archive
- an element other than `<data>` and `<ea>` refers to the heap
- the CMS signature does not fit into its space

## Output file

- The package is written under a temporary name and renamed when it is complete.
- An existing file is replaced, also if it is read-only or a symbolic link. Apple's tool does the same.
- The input cannot be the output, not even through a link. A directory is refused as the output.

## Differences from Apple's tool

- The compressed table has other bytes, because the compression code differs.
- The lines of the certificates in base64 end with LF. Apple's tool writes CR LF.
- Apple's tool writes each `<name>` twice.

The packages are therefore not identical, but `pkgutil --check-signature` on macOS accepts them.  
This was measured with a test root that the system trusts.

Certificates are selected by their extended key usage: `1.2.840.113635.100.4.13` (Developer ID Installer)  
or `1.2.840.113635.100.4.9` (Mac App Store installer).

The options, messages and exit statuses are those of Apple's tool on macOS 26.  
Long options can be shortened. `--s`, `--si`, `--sig` and `--t` are ambiguous, as in Apple's tool.
