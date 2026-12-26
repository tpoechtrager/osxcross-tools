# The check

- [Rules](#rules)
- [What is checked](#what-is-checked)
- [What is not checked](#what-is-not-checked)
- [JSON](#json)
- [Development](#development)

## Rules

The rules come from Apple's documentation, such as  
[Resolving common notarization issues](https://developer.apple.com/documentation/security/resolving-common-notarization-issues).  
The identifiers do not change, so that scripts can use them.

### Errors

| Identifier | Problem |
|---|---|
| `unsigned` | The file has no signature. |
| `ad-hoc` | The signature has no certificate. |
| `linker-signed` | Only the linker has signed the file. |
| `invalid-signature` | The file was changed after signing, or the signature is damaged. |
| `broken-seal` | Files of the bundle were added, changed or removed after signing, or nested code does not fit the bundle. |
| `wrong-certificate` | The certificate is not one for *Developer ID Application* from Apple. |
| `certificate-expired` | The certificate was not valid at the time of the timestamp. |
| `no-timestamp` | The signature has no timestamp. |
| `timestamp-authority` | The timestamp is not from Apple's service. |
| `no-hardened-runtime` | A program does not enable the hardened runtime. Libraries do not need it. |
| `get-task-allow` | A program has the entitlement `com.apple.security.get-task-allow`. |
| `entitlements-format` | The entitlements are not plain XML in ASCII. A byte order mark and text after the end are not allowed. |
| `old-sdk` | The program or library was built with a macOS SDK older than 10.9. |

A file without a certificate has only this one error. The missing timestamp and runtime are not listed on top.

### Warnings

| Identifier | Problem |
|---|---|
| `get-task-allow-plugins` | The program has `com.apple.security.get-task-allow` and disables library validation. Apple makes an exception for programs that load plug-ins. |
| `file-in-macos` | A file in `Contents/MacOS` is no program. |
| `damaged-file` | A file begins like a Mach-O file, but cannot be read. |

## What is checked

`check` looks at every file below the path and recognizes programs and libraries by their content.  
All architectures are checked. The permissions of a file do not matter. Symbolic links are not followed.

Bundles are found in every directory. Their signature is checked like `codesign --verify --deep --strict` does it.  
If a bundle is not valid, each nested bundle is also checked for itself, so that one run names all of them.

- **Links:** a link to a file below `/System` or `/Library` counts as good, even if the file only exists on a Mac.
- **Bundles without a program:** a bundle whose main program is a script does not need a signature.  
  Apple has accepted such a bundle in PowerShell 7.
- **AppleDouble files:** files such as `._name`, which some tools write when they unpack on another system  
  than macOS, count as added files of a bundle. Check a copy without them.

## What is not checked

These files are counted, and the first three of each kind are named. `--json` names all of them.

| Identifier | Files |
|---|---|
| `script` | Files that begin with `#!`. |
| `static-library` | Static libraries. |
| `object-file` | Object files, also those with LLVM bitcode. |
| `debug-information` | `.dSYM` directories and the files in them. |
| `archive` | Archives such as `.jar`, `.zip` and `.whl`, disk images and packages. |
| `runtime` | Dynamic linkers, kernel extensions, and programs for other platforms than macOS. It is not known whether they need the hardened runtime. |
| `unknown-sdk` | Files that do not say with which SDK they were built. |

Apple's service also looks into archives. Unpack them and check the content.

The check does not notice that Apple has revoked a certificate, because it does not use the network.  
It also finds no malicious code.

## JSON

`--json` prints one object:

| Key | Content |
|---|---|
| `knownProblems` | `true` if the exit status is 1. |
| `errors`, `warnings`, `notChecked` | The number of findings. |
| `machOFiles`, `bundles` | The number of programs, libraries and bundles that were checked. |
| `findings` | A list with one object for each file and problem. |

A finding has these keys:

| Key | Content |
|---|---|
| `level` | `error`, `warning` or `not checked`. |
| `id` | The identifier of the rule. |
| `path` | The file or bundle. Bytes that are not UTF-8 are written as `\\xNN`. |
| `architectures` | The architectures with this problem. The list is empty if it concerns the whole file. |
| `details` | More about the problem, such as the changed files of a bundle. |
| `message`, `advice` | The texts that are shown without `--json`. |

If the exit status is 2, there is no JSON, only a message on the standard error output.

## Development

The rules are in [`common/codesign/distribution`](../../common/codesign/distribution/report.h).  
The program only reads the options and prints the result.

The tests sign programs with their own certificates, which have the same marks as Apple's.  
The program accepts only Apple's root certificates.
