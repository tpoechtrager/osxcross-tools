# csreq

`csreq` checks and converts code requirements, the rules that describe which signature a program  
must have. It takes the same options as Apple's `csreq` and runs on Linux, \*BSD and macOS.

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Converting a requirement](#converting-a-requirement)
- [Options](#options)
- [Differences from Apple's csreq](#differences-from-apples-csreq)
- [Building and testing](#building-and-testing)
- [License](#license)

## Converting a requirement

[Build](../README.md#building) `csreq`, then write a requirement in its binary form:

```sh
./csreq -r='identifier "com.example.app" and anchor apple generic' -b app.csreq
```

To show a binary requirement as text:

```sh
./csreq -r app.csreq -t
```

```text
identifier "com.example.app" and anchor apple generic
```

The language is Apple's  
[Code Signing Requirement Language](https://developer.apple.com/library/archive/documentation/Security/Conceptual/CodeSigningGuide/RequirementLang/RequirementLang.html).

## Options

| Option | What it does |
|---|---|
| `-r <input>` | The requirement: `=<text>`, a file, or `-` for the standard input. A file and the input hold text or the binary form. |
| `-t` | Write the requirement as text to the standard output. |
| `-b <file>` | Write the binary form to a file. With `-t`, only the text is written, as by Apple's tool. |
| `-v` | Without `-t` and `-b`, print `valid` for a good requirement. |
| `--version` | (extension) Show the version of the build. |

The exit status is 0 on success, 1 if the requirement cannot be read or written and 2 for wrong arguments.

## Differences from Apple's csreq

- **Syntax errors:** `csreq` prints the first message of Apple's tool, with its line and column.  
  Apple's tool sometimes prints more messages after it.
- **Damaged binary requirements:** `csreq` refuses a truncated one, an unknown operation and an  
  unknown kind of requirement. Apple's tool crashes on the first and prints something for the others.

## Building and testing

See [Building](../README.md#building) for the dependencies. To build only `csreq`, run `make` in  
its directory. Run the tests and the style check with

```sh
make check
./check_coding_style.sh
```

For Windows, `make CXX=x86_64-w64-mingw32-g++` builds `csreq.exe`.

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
