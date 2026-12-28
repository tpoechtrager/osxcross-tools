# Options

- [Commands](#commands)
- [Signing](#signing)
- [Checking](#checking)
- [Showing](#showing)
- [Architectures](#architectures)
- [Other options](#other-options)
- [File list](#file-list)
- [Environment variables](#environment-variables)
- [Exit statuses](#exit-statuses)

Long options can be shortened, for example `--ent` for `--entitlements`.  
You can pass several files or apps. `codesign` stops at the first one that fails, unless you add `--continue`.  
With `-v`, a requirement that is not satisfied does not stop it.  
The exit status is that of the error that ends the run. With `--continue`, it is that of the first error.

## Commands

| Option | Effect |
|---|---|
| `-s`, `--sign <identity>` | Sign with this [certificate](identities.md#choosing-a-certificate), or ad hoc with `-`. |
| `-v`, `--verify` | [Check](verifying.md) a signature. |
| `-d`, `--display` | [Show](verifying.md#showing-a-signature) a signature. |
| `--remove-signature` | Remove a signature. |
| `--validate-constraint` | Check a file with a [launch or library constraint](constraints.md). |

## Signing

| Option | Effect |
|---|---|
| `-f`, `--force` | Replace an existing signature. |
| `--deep` | Also sign frameworks, plug-ins and other code in an app. |
| `--keychain <path>` | Take the certificate from this file or directory. You can repeat this option. |
| `--entitlements <file>` | Add these [entitlements](apps.md#entitlements). |
| `-o`, `--options <flags>` | Set flags, separated by commas: `runtime`, `library`, `hard`, `kill`, `expires`, `restrict`, `enforcement`, `host`, `linker-signed` or a number.<br>Names can be shortened: `run` is `runtime`, `r` is `restrict` and `l` is `library`.<br>A `linker-signed` signature is replaced without `-f`, and nothing of it is preserved. As with Apple's tool, a guest requirement does not set `host`. |
| `-i`, `--identifier <name>` | Set the [identifier](apps.md#the-identifier). |
| `--prefix <text>` | Put this text in front of a derived identifier that has no dot, also if it comes from `CFBundleIdentifier`. |
| `-r`, `--requirements <file>` | Set the requirements. Text needs a `=` in front: `-r='designated => ...'`.<br>`-r-` reads them from the standard input.<br>`$self.identifier` in the text stands for the identifier. |
| `--timestamp[=<url>]` | Request a [timestamp](identities.md#timestamps). |
| `--preserve-metadata[=<list>]` | Keep parts of the [old signature](apps.md#signing-again). |
| `-D`, `--detached <file>` | Write a [detached signature](detached-signatures.md). |
| `--dryrun` | Do not change any file. |
| `--strip-disallowed-xattrs` | Remove Finder information and resource forks from the files of an app. |
| `--no-strict` | Sign an app with an unusual layout. |
| `--runtime-version <version>` | Set the version of the hardened runtime, for example `14.0`. |
| `--digest-algorithm <list>` | Choose the hashes: `sha1`, `sha256`, `sha256_truncated` or `sha384`, separated by commas. As with Apple's tool, `sha1` alone is refused. |
| `-P`, `--pagesize <bytes>` | Set the page size of the hashes. It must be a power of two, or `0` for one hash of the whole file. |
| `--force-library-entitlements` | Allow entitlements for libraries and disk images. |
| `--launch-constraint-self`, `--launch-constraint-parent`, `--launch-constraint-responsible`, `--library-constraint <file>` | Add a [constraint](constraints.md). |
| `--enforce-constraint-validity` | Fail if a constraint has unknown keys. |

## Checking

| Option | Effect |
|---|---|
| `--deep` | Check frameworks and plug-ins completely. |
| `--strict[=all\|symlinks\|sideband\|none]`, `--no-strict` | Choose the [additional checks](verifying.md#checking-an-app) for apps. |
| `--ignore-resources` | Check only the main program and `Info.plist`. |
| `--check-profiles` | Also check the [provisioning profiles](verifying.md#checking-provisioning-profiles) of an app (extension). |
| `-R`, `--test-requirement <file>` | Check a [requirement](verifying.md#checking-who-signed-it). Text needs a `=` in front; `-R-` reads it from the standard input. |
| `-a`, `--architecture <name>` | Check only this [architecture](#architectures). |
| `-D`, `--detached <file>` | Use this detached signature. |

## Showing

| Option | Effect |
|---|---|
| `--deep` | List the [nested code](verifying.md#showing-a-signature) of an app. |
| `--entitlements <file>` | Write the entitlements to a file, or to the terminal with `-`. |
| `--xml`, `--der` | Write the entitlements as XML or in the binary DER format. `--der` wins and also converts XML. |
| `-r <file>` | Write the requirements to a file, or to the terminal with `-r-`. |
| `--extract-certificates[=<prefix>]` | Write the certificates to files. The default prefix is `codesign`. |
| `-a <name>`, `--all-architectures` | Show this [architecture](#architectures) or all of them. |
| `-D`, `--detached <file>` | Show this detached signature. |

## Architectures

`-a` takes a name, such as `x86_64` or `arm64e`, or the numbers of the CPU type and subtype.  
`-a 16777228` is `arm64`, and `-a 16777228,2` is `arm64e`. Numbers can be hexadecimal, as in `0x0100000c`.

With numbers, one architecture of the CPU type is chosen. If the subtype is missing or the file does  
not have it, `codesign` takes the one for all CPUs of the type, such as `arm64` before `arm64e`.

## Other options

| Option | Effect |
|---|---|
| `--verbose[=<n>]` | Print more. `--verbose=2` is the same as adding `vv`. |
| `--bundle-version <version>` | Use this version of a framework. |
| `--file-list <file>` | When signing or showing, append the names of the [files with the signature](#file-list). |
| `--continue` | Go on with the next file after an error. |
| `--version` | Print the commit and the build date (extension). |

## File list

For an app, `--file-list` names the main program and `_CodeSignature/CodeResources`.  
An app without a main program has its `Info.plist` and the files in `_CodeSignature/` instead.

It does not name every file that changes. With `--deep`, the files of nested code are missing,  
as are a detached signature and files that `--strip-disallowed-xattrs` cleaned. Apple's tool  
behaves the same way, although its man page says that files which are not listed did not change.

## Environment variables

| Variable | Effect |
|---|---|
| `OSXCROSS_CODESIGN_PASSWORD_FILE=<path>` (extension) | Read the password of a `.p12` file from this file. |
| `OSXCROSS_CODESIGN_PASSWORD=<password>` (extension) | Password of a `.p12` file. |
| `SOURCE_DATE_EPOCH=<seconds>` (extension) | Use this [time of signing](identities.md#reproducible-signatures). |
| `OSXCROSS_TOOLS_CRYPTO=openssl\|builtin` (extension) | Choose the [crypto library](building.md#openssl). |
| `http_proxy=<url>`, `https_proxy=<url>`, `no_proxy=<list>` (extension) | Proxy for [timestamp services](identities.md#timestamps). |
| `SSL_CERT_FILE=<path>` (extension) | Root certificates for timestamp services with `https`. |

## Exit statuses

| Status | Meaning |
|---|---|
| 0 | Success |
| 1 | An error, or the signature is not valid |
| 2 | Unknown or unsupported option, or a wrong value of most options |
| 3 | The program does not satisfy a requirement |

As with Apple's tool, a wrong value of `--strict` and an empty path for a constraint end with status 1.
