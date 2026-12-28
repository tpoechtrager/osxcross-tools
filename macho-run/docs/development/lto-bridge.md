# The libLTO bridge

Apple's `ld` loads `@rpath/libLTO.dylib` and calls the C interface of LLVM's libLTO, and so do `ld-classic` and the  
tools of cctools. The bridge in  
[src/lto-bridge](../../src/lto-bridge) is a small Mach-O library with these functions. It passes the calls to a  
program of the host that has loaded the host's own `libLTO.so`. [Xcode's clang and ld](../using/xcode-tools.md#link-time-optimization-with-xcodes-ld-and-a-non-xcode-clang)  
describes how to use it.

| File | Contents |
|---|---|
| `bridge.c` | `libLTO.dylib`, runs in the linker |
| `helper.cpp` | `lto-helper`, a normal Linux program next to the library |
| `protocol.h` | the messages between them |

They are two processes because glibc, which `libLTO.so` needs, and the C library of the runtime cannot share one.

## Processes and connections

The first call that needs libLTO starts the helper. A link without bitcode does not start it. The helper reads  
`MACHO_RUN_LIBLTO`, loads the library and reports success or an error message. It also makes libLTO register the targets  
of LLVM before the first call runs, because libLTO does this without a lock.

Older versions of LLVM lack some of the functions. `helper.cpp` lists them and replaces those that it can: before  
LLVM 11 it derives the Mach-O CPU type from the target triple.

The first socket only gives out connections. Each call uses one, and calls that run at the same time use different  
ones, so a long optimization does not block another thread. The helper has a thread per connection.

The helper ends as soon as the first socket is closed, also in the middle of an optimization. The kernel closes it when  
the linker ends for any reason, SIGKILL included. For this, the helper closes all other descriptors it inherited:  
the linker's end of the socket could be among them.

A child of `fork` shares the sockets with its parent, so it does not use them. Its calls fail, and functions that cannot  
report an error end it. Objects that the bridge has in memory, such as the symbols of a module, stay readable. A child  
that keeps running without `exec` also keeps the first socket open, and the helper with it.

## Data

- **Handles** are numbers. The helper ends with an error for a number it does not know.
- **Ownership:** the helper keeps what libLTO reads from as long as the object lives: bitcode, and the identifiers of  
  ThinLTO modules. `lto_codegen_set_module` moves the bitcode of the module to the code generator. The other strings  
  are copied by libLTO.
- **Code generators with their own context** are not given to `lto_codegen_dispose`, because LLVM reads freed memory  
  there. That can hang if another thread uses libLTO at the same time. Their memory is free when the helper ends.
- **Bitcode and objects** go through memory files (`memfd_create`) that the helper creates. It passes their descriptors  
  over the socket. The bridge writes bitcode into them and maps objects.
- **Modules:** the reply to the creation of a module has everything that can be asked about it: the target triple and  
  all symbols with their attributes. These functions need no further messages.
- **Names of symbols** that the linker wants to keep are collected and sent before the next other call. There can be  
  thousands, one per call.
- **Paths** of directories and output files become absolute in the bridge, because the linker can change its working  
  directory. The path of a module is only a name for messages and stays as it is.
- **Diagnostics** are messages from the helper during a call. The bridge calls the handler of the linker and answers.

Strings and objects belong to the bridge and live as long as the interface says. Error messages are never freed.

## Errors

A function that can report an error does so, and `lto_get_error_message` has the text of libLTO. When LLVM ends the  
process, for example after a fatal error, the text says how the helper ended. LLVM prints its own message to standard  
error before. The helper is not started again, because all modules are lost.

libLTO keeps the message in one global string. A module that cannot be created is therefore tried again while no other  
module is created, so that the message is that of this call. The two first attempts can still write the string at the  
same time, as they do in a linker that loads libLTO itself.

Most functions of ThinLTO and the setters return nothing. If one of them fails, the bridge prints the message and ends  
the linker with status 1. With an empty result, `ld` could write a program with parts missing. LLVM does the same when  
such a call fails in the process of the linker.

## Limits

- Before LLVM 21, `ld` is not told which symbols module-level inline assembly refers to. Before LLVM 10, it is not told  
  which functions of the C library LLVM itself can call.
- Bitcode of Apple's `clang` for `arm64` fails with "Unsupported stack probing method", because LLVM 23 does not know  
  Apple's method.
- The bridge has the functions that `ld`, `ld-classic`, `libtool` and the tools of cctools in Xcode 26.6 use for  
  bitcode. It has no disassembler, so `otool-classic -tV` needs Apple's libLTO.
- `libLTO.dylib` and `lto-helper` have to stay in one directory. Instead of setting `DYLD_LIBRARY_PATH`, you can replace  
  `lib/libLTO.dylib` in a copy of the toolchain by a symlink to the bridge.

`ld -v` prints the version of the LLVM in use.

## Tests

[tests/lto-bridge/run.sh](../../tests/lto-bridge/run.sh) needs none of Apple's tools. A client links the same bitcode with  
`libLTO.so` and with the bridge and compares the objects. The bridge also builds as a Linux library, so protocol errors  
and errors of macho-run can be told apart. [fake.c](../../tests/lto-bridge/fake.c) is a `libLTO.so` with calls that  
never return, for the tests that kill a process.

`LTO_TEST_ARCHS=arm64` runs the `arm64` slice on an `x86_64` host, in dynarmic or Unicorn.
