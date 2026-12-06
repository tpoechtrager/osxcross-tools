# osxcross-xcodebuild

An `xcodebuild` for Linux and BSD hosts that reads Xcode projects and builds them with the OSXCross
compilers. It is written for OSXCross in C++11.

Work in progress: it reads projects, workspaces, schemes and `.xcconfig` files, resolves build
settings, prints `-list` and `-showBuildSettings`, and with `-dry-run` the steps that would build
the selected targets. Building itself comes later.

## Building

```sh
make
./xcodebuild -list -project path/to/Foo.xcodeproj
./xcodebuild -project path/to/Foo.xcodeproj -target Foo -showBuildSettings
./xcodebuild -project path/to/Foo.xcodeproj -alltargets -dry-run
```

SDKs are found with the `xcrun` of OSXCross, which must be in `PATH`.

Tests: [tests/README.md](tests/README.md).

## Source layout

| Directory | Contents |
|---|---|
| `src/util/` | Byte order, text encodings, files, running programs. |
| `src/plist/` | Property lists: reading XML, binary and OpenStep, writing XML. |
| `src/xml/` | Reading plain XML files such as workspaces and schemes. |
| `src/project/` | The object model of `project.pbxproj`, workspaces and schemes. |
| `src/settings/` | Build settings: assignments, conditions, `.xcconfig` files, references and modifiers. |
| `src/hmap/` | Header maps (`.hmap`): writing, reading, lookup. |
| `src/json/` | Reading JSON, and JSON output in the layout of Apple's xcodebuild. |
| `src/sdk/` | SDKs and the platforms they are for. |
| `src/build/` | The build settings of a target: defaults and levels. |
| `src/graph/` | The targets to build, their dependencies, build phases and header maps. |
| `src/plan/` | The steps that build a target, in the form of Apple's build log. |
| `src/exec/` | Running the steps in parallel and only when needed, and the steps that xcodebuild does itself, such as copying files and writing Info.plist. |
| `src/program/` | The command line, the selection of targets, `-list`, `-showBuildSettings` and the actions. |

## License

GPLv2 or later, see [COPYING](COPYING).
