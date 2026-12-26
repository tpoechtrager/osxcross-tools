# codesign

`codesign` signs Mach-O programs, apps, frameworks and disk images without a Mac.  
It also shows and checks existing signatures.

It takes the options of Apple's `codesign`, except for [some](docs/limits.md), and runs on Linux, \*BSD,  
macOS and Windows.

## Contents

- [Signing a program](#signing-a-program)
- [Signing an app](#signing-an-app)
- [Signing with a certificate](#signing-with-a-certificate)
- [Checking a signature](#checking-a-signature)
- [Limits](#limits)
- [Documentation](#documentation)
- [License](#license)

## Signing a program

[Build](../README.md#building) `codesign`, then sign a program:

```sh
./codesign -s - program
```

`-s -` creates an ad hoc signature, which needs no certificate.  
It is enough to run a program on your own Mac. It does not say who signed the program.

The linker already signs `arm64` programs for macOS this way.  
If a program has another signature, `codesign` refuses to sign it again. Use `-f` to replace the signature:

```sh
./codesign -f -s - program
```

## Signing an app

Pass the directory of the app. `--deep` also signs the frameworks and plug-ins in it.  
Apple has deprecated `--deep` for signing, as [Signing apps](docs/apps.md#signing-everything-at-once) explains.

```sh
./codesign --deep -s - Example.app
```

See [Signing apps](docs/apps.md) for entitlements and for signing the parts of an app one by one.

## Signing with a certificate

Export your certificate with its private key as a `.p12` file, for example from Keychain Access.  
Pass the file with `--keychain`, and a part of the certificate's name with `-s`:

```sh
./codesign --keychain identity.p12 -s "Apple Development" program
```

`codesign` asks for the password of the file.  
See [Signing with a certificate](docs/identities.md) for automated builds and timestamps.

## Checking a signature

```sh
./codesign -vv program
```

```text
program: valid on disk
program: satisfies its Designated Requirement
```

Add `--deep` to check the frameworks and plug-ins of an app completely.  
In a script, use `-v`. It prints only errors, and the exit status is 0 if the signature is valid.

`-dvv` shows who signed the program and how:

```sh
./codesign -dvv program
```

For a program with an ad hoc signature, the output contains `Signature=adhoc`.

## Limits

- **Keychains:** `codesign` reads certificates and keys from files, not from the keychains of macOS.
- **Notarization:** `codesign` cannot notarize software.
- **Trust:** a valid signature does not mean that macOS trusts the signer or lets the program run.

See [Known limits](docs/limits.md) for the options of Apple's tool that are missing.

## Documentation

### Using codesign

| Guide | Covers |
|---|---|
| [docs/apps.md](docs/apps.md) | Signing apps and frameworks, entitlements and signing again. |
| [docs/identities.md](docs/identities.md) | Certificates, passwords and timestamps. |
| [docs/verifying.md](docs/verifying.md) | Checking and showing signatures. |
| [docs/file-types.md](docs/file-types.md) | Disk images, scripts, static libraries and `PowerPC` programs. |
| [docs/detached-signatures.md](docs/detached-signatures.md) | Storing a signature in a separate file. |
| [docs/constraints.md](docs/constraints.md) | Restricting how a program starts and which libraries it loads. |
| [docs/options.md](docs/options.md) | All options, environment variables and exit statuses. |
| [docs/limits.md](docs/limits.md) | What does not work, and what differs from Apple's tool. |

### Building and development

| Guide | Covers |
|---|---|
| [docs/building.md](docs/building.md) | OpenSSL, offline builds and Windows. |
| [docs/development.md](docs/development.md) | Source layout, tests and a detailed comparison with Apple's tool. |

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
