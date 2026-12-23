# Selecting SDKs

## Choosing platforms

With a full Xcode download, omit `-p` to extract all available platforms.  
To select several, separate their names with commas.  
Device and simulator SDKs are separate selections.

```sh
./xc-sdk-gen -p ios,ios-simulator -o sdks Xcode_27.3.xip
```

This adds `iPhoneOS27.3.sdk.tar.gz` and `iPhoneSimulator27.3.sdk.tar.gz` to `sdks/`.  
OSXCross also needs a macOS SDK in `tarballs/` when you build for another platform.

| Platform | Device or Mac | Simulator |
|---|---|---|
| macOS | `macos` | |
| iOS | `ios` | `ios-simulator` |
| tvOS | `tvos` | `tvos-simulator` |
| watchOS | `watchos` | `watchos-simulator` |
| visionOS | `xros` | `xros-simulator` |

If a requested platform is missing from Xcode, the tool prints a warning.  
A missing macOS SDK is an error when the selection includes macOS.

## Command-line options

```text
xc-sdk-gen [options] [<input>...]
```

Each input can be a file or a directory.  
For an installed Xcode, pass `Xcode.app` or its `Contents/Developer` directory.  
You can also pass a Command Line Tools directory.

On macOS, you can omit the input.  
The tool checks `DEVELOPER_DIR`, the selection from
`xcode-select`, the newest Xcode in `/Applications` and finally the Command Line Tools, in that
order.  
On other systems, specify at least one input.

The same options apply to each input.  
Processing stops at the first error.  
Existing output files are protected unless you pass `-f`.  
Files are written under temporary names and get their final names after all checks have passed.  
If extraction fails, the tool
removes the files it started writing for that input (see [Output files](limits.md#output-files-and--f)).

| Option | Effect |
|---|---|
| `-l`, `--list` | List SDKs without writing any files. |
| `-p`, `--platform <list>` | Select platforms (default `all`). |
| `-o`, `--output-dir <dir>` | Write files to this directory (default `.`). |
| `-f`, `--force` | Overwrite existing output files. |
| `-j`, `--jobs <n>` | Set the number of workers shared by decoding and compression. |
| `--format <gz\|xz>` | Choose gzip (default) or xz. |
| `--level <n>` | Set the compression level. Use 1–12 for gzip (default 6) or 0–9 for xz (default 5). |
| `--reproducible` | Normalize ownership, permissions and timestamps. |
| `--full-index` | Read every segment of an `.aea` during indexing. |
| `--full-scan` | Decode the entire archive during extraction, including chunks outside the selected SDKs. |
| `--no-verify` | Skip the [payload checksums](supported-inputs.md#input-checks) for faster extraction. |
| `--verify-signature` | Require [Apple's signature](supported-inputs.md#signature-check) for an XIP, AEA, Xcode 6 or 7 SDKs or Command Line Tools packages. Not with `--no-verify`. |
| `-v`, `--verbose` | Show memory estimates, thread counts and SDK contents. Use `-vv` for details about decoded chunks. |
| `-q`, `--quiet` | Suppress progress messages and warnings. |
| `-h`, `--help` | Show command-line help. |
| `--version` | Print the program version. |

`--list` writes to standard output.  
Progress and diagnostics go to standard error.  
On an ANSI terminal, you can follow each SDK as it is written.  
Redirecting the log to a file or pipe disables the live display.

The exit status is `0` on success, `1` for a processing error and `2` for invalid arguments.
