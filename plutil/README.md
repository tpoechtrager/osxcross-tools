# plutil

`plutil` checks, converts and edits property lists, the settings files of Apple's platforms such as  
`Info.plist`. It takes the same options as Apple's `plutil` and runs on Linux, \*BSD, macOS and Windows.

## Status

See the [status page](docs/status.md) for what is supported.

## Contents

- [Converting and editing](#converting-and-editing)
- [Commands and options](#commands-and-options)
- [Differences from Apple's plutil](#differences-from-apples-plutil)
- [Building and testing](#building-and-testing)
- [License](#license)

## Converting and editing

[Build](../README.md#building) `plutil`, then convert a JSON file to an XML property list. The file is rewritten:

```sh
./plutil -convert xml1 Info.plist
```

Change one value and print the file:

```sh
./plutil -replace CFBundleVersion -string 2 Info.plist
./plutil -p Info.plist
```

```text
{
  "CFBundleIdentifier" => "com.example.app"
  "CFBundleVersion" => "2"
}
```

`-o <file>` writes another file and leaves the input as it is, `-o -` writes to the standard output.

## Commands and options

The command comes first. Without one, `plutil` checks the files (`-lint`).

| Command | What it does |
|---|---|
| `-help` | Show the commands. |
| `-lint` | Check the syntax. |
| `-convert <format>` | Rewrite as `xml1`, `binary1`, `json`, `raw`, `swift` or `objc`. |
| `-create <format>` | Write an empty property list. |
| `-insert <path> <type> [<value>]` | Add a value. |
| `-replace <path> <type> [<value>]` | Add or change a value. |
| `-remove <path>` | Remove a value. |
| `-extract <path> <format>` | Write the value at the path. With `xml1`, `binary1` or `json` and without `-o`, it **replaces the input file**, as with Apple's tool. |
| `-type <path>` | Print the type of the value. |
| `-p` | Print the files for people. |
| `--version` | (extension) Show the version of the build. |

The types are `-bool`, `-integer`, `-float`, `-string`, `-date`, `-data`, `-xml`, `-json`, `-array` and `-dictionary`;  
the last two take no value. A path is made of keys and array indexes separated by dots, such as  
`CFBundleURLTypes.0.CFBundleURLName`. `\.` is a dot in a key.

| Option | What it does |
|---|---|
| `-o <file>` | Write to this file; `-` is the standard output. |
| `-e <extension>` | Write next to the input, with this extension. |
| `-r` | Write JSON with line breaks and sorted keys. |
| `-n` | No line break after raw output. |
| `-s` | Print nothing on success. |
| `-append` | With `-insert`, add at the end of the array at the path. |
| `-expect <type>` | With `-extract` and `-type`, fail if the value has another type. |
| `-header` | With `-convert objc`, write the header file too. |
| `--` | Only file names follow. |

The exit status is 0 on success and 1 otherwise.

## Differences from Apple's plutil

- **Order of keys:** compact JSON and binary files have the keys in the order of the input, new keys last.  
  Apple's tool writes them in an order of its own.
- **Invalid dates:** `-date` with a value that is not a date is an error. Apple's tool crashes.
- **Swift and Objective-C:** line breaks and backslashes in strings are escaped, and a real number keeps  
  its value. In Swift, tabs and other ASCII control characters are escaped too.  
  Apple's tool can write source that does not compile, or a changed number.
- **Header files:** `-header` fails if the header would replace the source file that was just written.
- **Lost changes:** `-insert` into an empty array under a name is an error. Apple's tool does nothing and  
  exits with 0.
- **Parse errors:** the messages have the form of Apple's but their own text.

## Building and testing

See [Building](../README.md#building) for the dependencies. To build only `plutil`, run `make` in  
its directory. Run the tests and the style check with

```sh
make check
./check_coding_style.sh
```

For Windows, `make CXX=x86_64-w64-mingw32-g++` builds `plutil.exe`.

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).
