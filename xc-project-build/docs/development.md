# Development

See the [test guide](../tests/README.md) for instructions on running the tests.

| Directory | Contents |
|---|---|
| `src/program/` | Command-line options, target selection and actions |
| `src/project/` | Projects, workspaces, schemes and their file formats (the XML of workspaces and schemes is read with `../common/base/xml/`) |
| `src/settings/`, `src/build/`, `src/sdk/` | Build settings, `.xcconfig` files, SDKs and platforms |
| `src/graph/` | Target dependencies, build phases and the header maps that they need (the format is in `../common/base/hmap/`) |
| `src/plan/`, `src/exec/` | Build planning, parallel execution and incremental builds |
| [`../common/`](../../common/README.md) | File handling, text encodings, byte order, property lists (also the OpenStep format of `project.pbxproj`), XML, JSON input and output and MD5, shared with the other tools |
