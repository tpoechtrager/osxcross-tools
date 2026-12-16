# common

Code that codesign and xcodebuild share:

| Path | Contents |
|---|---|
| `plist/` | Property lists: reading XML and binary, writing XML and binary. |
| `util/bytes.*` | Byte buffers, byte order, hexadecimal text. |
| `util/text.*` | Base64, UTF-8. |
| `util/file.*` | Reading and writing files, paths, directory trees, links, modification times, modes. |

The namespaces are `plist` and `util`. The tools include the headers as `"common/plist/plist.h"`  
with the root of the repository in the include path, and compile the sources listed in  
`sources.mk` into their own `obj/common/`. There is no library. A tool that needs a new function  
adds it here, so that both tools keep one copy.

## Tests

```sh
make -C common check
```

builds the tests in `common/obj/` and runs them. `V=1` prints the whole compiler commands, and  
`CXX`, `SANITIZE`, `OPTIMIZE` and `COVERAGE=1` work as in `codesign/tests/Makefile`.  
`./check_coding_style.sh` checks the sources and the tests against the  
[coding style of the tools](../codesign/CODING_STYLE.md).

The tests use the [test framework](../test-framework/). The plist tests use Python 3 for the  
test data and as a reference (`plistlib`); `make` fails without it (`PYTHON=<path>`).

## License

MIT, see [../LICENSE](../LICENSE).
