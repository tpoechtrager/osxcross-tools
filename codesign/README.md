# osxcross-codesign

`codesign` signs, inspects and verifies Mach-O binaries, apps, frameworks and disk images.  
Use an ad hoc signature to detect changes or a certificate to identify the signer.

## Contents

- [Signing a binary](#signing-a-binary)
- [Signing an app](#signing-an-app)
- [Signing with a certificate](#signing-with-a-certificate)
- [Inspecting and verifying signatures](#inspecting-and-verifying-signatures)
- [Limitations](#limitations)
- [Documentation](#documentation)
- [License](#license)

## Signing a binary

Start with a copy of an unsigned Mach-O executable named `program`.  
Signing modifies it in place.  
The dash after `-s` selects ad hoc signing, so you can try this without a certificate.

```sh
./codesign -s - program
```

If the linker already signed the file, use `./codesign -f -s - program` to replace its signature.

To sign a script or static archive, see [signatures for single files](docs/compatibility.md#scripts-and-other-single-files).

## Signing an app

Pass the app directory to include its resources.  
Use `--deep` to sign and check nested code, such as frameworks and plug-ins.

```sh
./codesign --deep -s - Example.app
./codesign --deep -vv Example.app
```

## Signing with a certificate

Use a file or directory as your keychain.  
For example, to sign an unsigned app with an
identity exported as a PKCS#12 file, select the certificate by name.

```sh
./codesign --keychain identity.p12 -s "Apple Development" Example.app
```

## Inspecting and verifying signatures

```sh
./codesign -dvvv program
./codesign -vv program
```

Look for `Signature=adhoc` in the output of `-dvvv`.  
The last command should print `program: valid on disk`.  
For scripts, use `-v` to verify silently and check the exit status.  
Zero means verification succeeded.

## Limitations

Identities come from files.  
The tool cannot notarize software.  
See the
[compatibility notes](docs/compatibility.md#compatibility-and-limitations) for unsupported options.

## Documentation

### Signing and verification

| Guide | Covers |
|---|---|
| [docs/apps.md](docs/apps.md) | Nested code, resources, dry runs and recovery after a failed signing operation. |
| [docs/identities.md](docs/identities.md) | Keychains, passwords, timestamps and trust. |
| [docs/detached-signatures.md](docs/detached-signatures.md) | Storing a signature separately from the signed file. |
| [docs/constraints.md](docs/constraints.md) | Launch and library constraints. |
| [docs/compatibility.md](docs/compatibility.md) | Bundles, disk images, `PowerPC` and unsupported Apple options. |

### Building and development

| Guide | Covers |
|---|---|
| [docs/building.md](docs/building.md) | Crypto backends and Windows builds. |
| [docs/development.md](docs/development.md) | Source layout and tests. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
