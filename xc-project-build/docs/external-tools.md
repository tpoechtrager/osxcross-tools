# Interface files

`xc-project-build` cannot compile `.xib` and `.storyboard` files itself. It can call an `ibtool`  
that has the command line of Apple's. This is off unless you turn it on, on every host, also on macOS.

No `ibtool` is shipped with it, and none of the free replacements has been tried with it.  
On a Mac, the `ibtool` of Xcode 27.3 gave the same files as in a build with `xcodebuild`,  
for a small macOS app and a small iOS app.

- [Turning it on](#turning-it-on)
- [Where the program is found](#where-the-program-is-found)
- [What is checked](#what-is-checked)
- [Which files](#which-files)

## Turning it on

```sh
xc-project-build OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS=YES
export OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS=YES
xc-project-build IBC_EXEC=/opt/tools/ibtool
```

| Setting or environment variable | Effect |
|---|---|
| `OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS=YES` (extension) | Use an installed `ibtool`. |
| `OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS=NO` (extension) | Use none, also with `IBC_EXEC`. |
| `IBC_EXEC=<path or name>` on the command line | Use this program. A relative path is relative to `SRCROOT`. |

The switch is read from the command line, else from the environment. `yes`, `y`, `true`, `t` and  
numbers other than 0 turn it on, `no`, `n`, `false`, `f` and 0 turn it off, in any case of letters.  
Any other value turns it off with a warning.

A project or `.xcconfig` file cannot turn external programs on. It can turn them off, unless the  
command line turns them on. An `IBC_EXEC` of the project counts only if they are on.

Without them, the files are copied as they are, with a warning. The warning names an `ibtool` that  
is in `PATH`.

A path or name in `IBC_EXEC` that is not a program, or a compiler that fails, ends the build with  
exit status 65. No file is copied in its place.

## Where the program is found

Unless `IBC_EXEC` is a path:

1. What `xcrun --sdk <SDKROOT> -f ibtool` prints.
2. `PATH`.

The log shows a warning that the program is external.

A program is not used if it, or the file that it links to, is in `SRCROOT`, the directory of the  
project or workspace, `SYMROOT`, `OBJROOT`, `CONFIGURATION_BUILD_DIR`, `BUILT_PRODUCTS_DIR` or  
`DSTROOT`, or if it comes from a relative or empty entry of `PATH`.  
The same applies to `xcrun`, and the program gets a `PATH` without such entries.  
This keeps a program from being picked up by accident. It does not protect against a hostile project,  
whose script phases run anyway.

`-dry-run` looks the program up as a build does, so it runs `xcrun -f` too. `clean` looks for none.

## Build settings

`IBC_` settings are for `.xib` files, `IBSC_` settings for storyboards. These are passed on:

| Setting | Option of `ibtool` |
|---|---|
| `IBC_ERRORS`, `IBC_WARNINGS`, `IBC_NOTICES` | `NO` leaves out `--errors`, `--warnings`, `--notices` |
| `IBC_MODULE=<name>` | `--module`, in place of `PRODUCT_MODULE_NAME` |
| `IBC_OTHER_FLAGS=<flags>` | the flags |
| `IBC_FLATTEN_NIBS=NO` | `--flatten NO` |
| `IBC_COMPILER_AUTO_ACTIVATE_CUSTOM_FONTS=NO` | leaves out `--auto-activate-custom-fonts` |

Other `IBC_` and `IBSC_` settings, such as `IBC_PLUGINS`, are not passed on. A warning names them.

## What is checked

The program writes into a directory below `TARGET_TEMP_DIR`. Its results are copied into the product  
if all of these hold:

- Every expected file is there, is not empty and is not a link or reached through one.
- A `.nib` starts like a NIB file (`NIBArchive` or a binary property list), also each one in a `.nib` folder or a storyboard.  
  A `designable.nib`, which `--flatten NO` keeps, is not looked at.
- A compiled storyboard has an `Info.plist` with a dictionary.
- The partial `Info.plist` of each file is a dictionary. It is required, also if it is empty.
- The strings of each other language were written (see below).

Nothing can tell whether a program left out a property of the interface.

In the product, only files that an earlier run wrote are removed. A folder or a link in the place of a  
result stops the build.

## Which files

- Files in *Copy Bundle Resources*, for macOS, Mac Catalyst, iOS and the iOS simulator.  
  For other platforms, and in *Compile Sources*, they are treated as without a program.
- A build rule for such a file runs as before, and the file is not compiled.
- A file in `Base.lproj` is compiled with `--companion-strings-file` for the `.strings` of the other languages of its group.  
  The program writes them, so that they are not copied too. A language with a file of its own is compiled from that file.
- All storyboards of a target are linked in one `LinkStoryboards` step after their *Copy Bundle Resources* phases.  
  A script phase between two such phases is an error.
- Two files with one result, such as `a/Main.xib` and `b/Main.xib`, are an error before anything runs.
- A key that a partial `Info.plist` shares with the `Info.plist` of the project, or with another partial one, must have the same value.  
  Xcode 27.3 does not stop there: it merges arrays and dictionaries, and a later string or number  
  replaces an earlier one.

A step runs again if the source, a strings file or the program (path, size or time) changed, or if a result is missing.  
A wrapper script does not show that the program behind it changed.
