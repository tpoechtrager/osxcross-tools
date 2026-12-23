# productsign

Signs an installer package (`.pkg`, a XAR archive) with an installer identity, as Apple's  
`productsign` does. It writes a new archive with a new table of contents, an RSA and a CMS  
signature of the table and, by default, a time-stamp, and copies the members unchanged. It needs no  
macOS: the identity comes from files.

## Build

```sh
make                  # ./productsign
make check            # the tests (needs Python 3 and the openssl tool)
./check_coding_style.sh
```

The build needs a C++11 compiler, GNU make and a C compiler (for libdeflate). See  
[../common/README.md](../common/README.md#variables-of-the-formats-library) for the variables of  
the libraries.

The MinGW build compiles (checked) and is not run; it should work, as it needs no directory  
functions.

## Command line

```
productsign [options] --sign <identity> <input-product-path> <output-product-path>
```

| Option | Meaning |
|---|---|
| `--sign <identity>` | The installer identity: the SHA-1 of its certificate (40 hexadecimal digits) or a part of its common name, ignoring case, or a file with one identity. Only certificates with the extended key usage of installer signing (1.2.840.113635.100.4.13 or 100.4.9) are considered, so "Developer ID Application" never matches. The certificates of all issuers up to the self-signed root are needed, too; Apple's Developer ID and Worldwide Developer Relations intermediates and roots are [built in](../common/formats/third_party/apple-roots/README.md). |
| `--keychain <path>` | A keychain: a file or a directory of files (PEM, PKCS#12, DER certificates; see [codesign](../codesign/README.md#signing-with-a-certificate)). May be given more than once. Default: `~/.config/osxcross/keychains`. |
| `--timestamp[=none]` | `--timestamp` is the default: the CMS signature gets a time-stamp token from Apple's authority, which needs the network. `--timestamp=none` leaves it out. Other values fail, as in Apple's tool. |
| `--cert <name>` | Accepted and refused with an error: it is not implemented. |
| `--signature-size <bytes>` | Refused with an error: it is not implemented. |
| `--tool-version` | Refused with an error: it is not implemented. |

Options may be abbreviated as `getopt_long()` does. The options are those of Apple's productsign,  
so abbreviations are ambiguous as with Apple's: `--s`, `--si` and `--sig` (`--sign`,  
`--signature-size`) and `--t` (`--timestamp`, `--tool-version`). The messages and the exit status  
(0, or 1 for every error) follow Apple's productsign on macOS 26, with the typographic  
quotes of its identity message.

| Variable | Meaning |
|---|---|
| `OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD_FILE=<path>` (extension) | The password of a PKCS#12 file, from a file. |
| `OSXCROSS_TOOLS_PRODUCTSIGN_PASSWORD=<password>` (extension) | The same, from the environment. |
| `OSXCROSS_TOOLS_PRODUCTSIGN_TIMESTAMP_URL=<url>` (extension) | Another time-stamp authority (plain HTTP). |
| `SOURCE_DATE_EPOCH=<seconds>` | The signing time, for output that does not change from run to run (with `--timestamp=none`). |

## What it writes

The layout was measured with Apple's productsign on macOS 26 and with synthetic identities:

- The table of contents is written again in libxml2's layout (one space per level), with the  
  signing time as `<creation-time>`; the signature elements come first, then the old elements in  
  their order with their attributes. Unknown elements and attributes stay. Comments and  
  processing instructions of the old table, and heap data that no element refers to, are dropped.
- The heap starts with the SHA-1 of the compressed table (20 bytes), the RSA signature (the size  
  of the key), and the CMS signature in a slot of 6144 bytes (9216 with a time-stamp), filled up  
  with zeros. The members follow in their old order with their old bytes.
- An existing signature is replaced.

The compressed bytes of the table differ from Apple's, because the deflate code differs, and the  
base64 of the certificates is wrapped with LF where Apple's tool writes CR LF. Apple's tool also  
writes each `<name>` twice, which this one does not. macOS's `pkgutil --check-signature` accepts  
the output (measured with a test root that the system trusts). The output is not byte for byte  
the same as Apple's.

The signing is refused, with nothing written, for members that share or overlap a range of the  
heap, a range outside of the archive, an element other than `<data>` and `<ea>` that refers to the  
heap, and a CMS signature that does not fit its slot. The output file is written under a temporary  
name and renamed when it is complete; an existing output is replaced (Apple's tool does the same,  
also for a read-only file or a symbolic link). The input is never the output, also through links,  
and a directory is not taken as the output.

## Not supported

`--cert`; revocation and the trust settings of macOS (the identity is not checked for trust); RSA  
keys only (Apple's installer certificates are RSA).
