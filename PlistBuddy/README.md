# PlistBuddy

`PlistBuddy` reads and edits entries of property lists, such as `Info.plist`. It takes the same commands  
as Apple's `/usr/libexec/PlistBuddy` and runs on Linux, \*BSD, macOS and Windows.

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Editing a file](#editing-a-file)
- [Options and commands](#options-and-commands)
- [Differences from Apple's PlistBuddy](#differences-from-apples-plistbuddy)
- [Building and testing](#building-and-testing)
- [License](#license)

## Editing a file

[Build](../README.md#building) `PlistBuddy`, then run commands with `-c`. They are saved at the end:

```sh
./PlistBuddy -c 'Add :LSRequiresIPhoneOS bool true' -c 'Set :CFBundleVersion 3' Info.plist
./PlistBuddy -c Print Info.plist
```

```text
Dict {
    CFBundleIdentifier = com.example.app
    CFBundleVersion = 3
    LSRequiresIPhoneOS = true
}
```

Without `-c`, `PlistBuddy` reads commands from the input until `Exit`. Then only `Save` writes the file.

## Options and commands

| Option | What it does |
|---|---|
| `-c <command>` | Run the command; several run in their order. |
| `-x` | Print XML property lists. |
| `-l` | Fail if the path of the file has a symbolic link. |
| `-h` | Show the commands. |
| `--version` | (extension) Show the version of the build. |

| Command | What it does |
|---|---|
| `Help` | Show the commands. |
| `Print [<entry>]` | Print an entry, or the whole file. |
| `Set <entry> <value>` | Change the value of an entry. |
| `Add <entry> <type> [<value>]` | Add an entry. |
| `Copy <entry> <new entry>` | Copy an entry. |
| `Delete <entry>` | Remove an entry. |
| `Merge <file> [<entry>]` | Add the entries of a property list. |
| `Import <entry> <file>` | Set an entry to the content of a file. |
| `Clear [<type>]` | Remove everything. |
| `Save`, `Revert`, `Exit` | Write the file, read it again, end without saving. |

An entry is a list of names separated by colons, array elements are given by their number from 0, as in  
`:CFBundleDocumentTypes:0:CFBundleTypeName`. The types are `string`, `array`, `dict`, `bool`, `real`,  
`integer`, `date` and `data`. A file is saved as XML, also if it was binary or OpenStep.

## Differences from Apple's PlistBuddy

- **Crashes:** a negative or huge array index in `Add` and a quote without its end in a path are errors.
- **Files that cannot be read or written:** the exit status is 1 and the file is not replaced. Apple's  
  tool takes an unreadable file for a missing one and can lose its content.
- **Long lines:** interactive mode reads them completely. Apple's tool cuts them after 511 characters  
  and runs the rest as a command.
- **Order:** `Print` shows the keys in the order of the file.
- **Help and parse errors:** own texts.

The [status page](docs/status.md) lists all differences.

## Building and testing

See [Building](../README.md#building) for the dependencies. To build only `PlistBuddy`, run `make` in  
its directory. Run the tests and the style check with

```sh
make check
./check_coding_style.sh
```

For Windows, `make CXX=x86_64-w64-mingw32-g++` builds `PlistBuddy.exe`.

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
