# Tested programs

These macOS programs have been tested with `macho-run` in December 2026.  
They are official releases or Homebrew packages, run without changes.

- [Working](#working)
- [Working with restrictions](#working-with-restrictions)
- [Not working](#not-working)
- [How they were tested](#how-they-were-tested)
- [Xcode and GCC](#xcode-and-gcc)

## Working

| Program | Version | Written in | What was tested |
|---|---|---|---|
| bat | 0.27.0 | Rust | print a file with colors |
| clang-format | 23.1.0 | C++ | format a file |
| cmake | 4.5.2 | C++ | run a script, build a project with Ninja, CTest |
| fd | 10.5.2 | Rust | search files, run a command for each file |
| fzf | 0.76.0 | Go | filter a list |
| go, gofmt | 1.27.5 | Go | build, test and vet a module, format a file |
| git | 2.55.0 | C | clone over HTTPS, commit, `gc` |
| hyperfine | 2.0.0 | Rust | measure a command |
| jq | 1.8.2 | C | query a JSON file |
| just | 1.60.0 | Rust | run a recipe |
| lua | 5.5.1 | C | run a script that starts a program |
| ninja | 1.13.2 | C++ | build a small project |
| node | 26.15.1 | C++ | threads, child processes, HTTPS client and server |
| perl | 5.44.0 | C | modules, `fork` |
| protoc | 37.1 | C++ | generate C++ code |
| python | 3.13.18 | C | threads, processes, `ctypes`, `venv`, `pip install`, HTTPS |
| ripgrep | 16.0.0 | Rust | search files |
| rsync | 3.5.0 | C | copy a directory |
| ruby | 3.4.5 | C | threads, child processes, HTTPS |
| sqlite3 | 3.53.4 | C | create and query a database with 1 million rows |
| tree | | C | list a directory |
| upx | 5.2.0 | C++ | compress a program |
| wget | 1.25.0 | C | HTTPS |
| xz, zstd | 5.8.3, 1.5.7 | C | compress and unpack with several threads |
| yq | 4.55.1 | Go | query a file |

Homebrew programs that are not installed in the Homebrew directory look for some files there:  
wget needs `--ca-certificate`, and git needs `GIT_EXEC_PATH` to find its HTTPS helper.

A macOS program that another program starts through `/bin/sh`, such as `cmake` in a Ninja rule,  
needs [binfmt_misc](binfmt.md), because `/bin/sh` is the shell of the host.

## Working with restrictions

| Program | Version | Restriction |
|---|---|---|
| gh | 2.108.0 | Only commands that need no login have been tested. |
| htop | 3.5.3 | Only `htop --version` has been tested. |

## Not working

| Program | Reason |
|---|---|
| curl from Homebrew | needs ICU, Kerberos and LDAP libraries, which the runtime does not have |
| deno | needs functions that the runtime does not have |
| ffmpeg | needs AudioToolbox, VideoToolbox and other media frameworks |
| shellcheck | reserves 1 TiB of address space at the start, which `macho-run` does not support |
| starship, tag, trash | need classes of Foundation or AppKit that the runtime does not have |
| swiftformat, swiftlint, xcbeautify | need the Swift runtime |

## How they were tested

The `x86_64` versions ran natively on an `x86_64` Linux host, with the runtime for macOS and all  
[optional libraries](../development/runtime/dylibs.md#optional-libraries). Each program ran a few short commands.  
The user interfaces of programs such as fzf and htop have not been tested.

The `arm64` versions of ripgrep, fd, bat, just, fzf, yq, jq, node, go and python also passed natively on  
an `arm64` Linux host.

## Xcode and GCC

- [Xcode's clang and ld](xcode-tools.md) and other tools from Xcode work too.
- Programs built with [GCC](../development/gcc-tests.md) run in `macho-run` as part of GCC's test suites.
