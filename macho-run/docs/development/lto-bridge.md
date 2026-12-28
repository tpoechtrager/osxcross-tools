# The libLTO bridge

Apple's `ld` loads `@rpath/libLTO.dylib` and calls the C interface of LLVM's libLTO, and so do `ld-classic` and the  
tools of cctools. The bridge in  
[src/lto-bridge](../../src/lto-bridge) is a small Mach-O library with these functions. It passes the calls to a  
program of the host that has loaded the host's own `libLTO.so`. [Xcode's clang and ld](../using/xcode-tools.md#link-time-optimization-with-another-clang)  
describes how to use it.

| File | Contents |
|---|---|
| `bridge.c` | `libLTO.dylib`, runs in the linker |
| `helper.cpp` | `lto-helper`, a normal Linux program next to the library |
| `protocol.h` | the messages between them |

They are two processes because glibc, which `libLTO.so` needs, and the C library of the runtime cannot share one.

## Processes and connections

The first call that needs libLTO starts the helper. A link without bitcode does not start it. The helper reads  
`MACHO_RUN_LIBLTO`, loads the library and reports success or an error message.

The first socket only gives out connections. Each call uses one, and calls that run at the same time use different  
ones, so a long optimization does not block another thread. The helper has a thread per connection.

The helper ends as soon as the first socket is closed, also in the middle of an optimization. The kernel closes it when  
the linker ends for any reason, SIGKILL included. For this, the helper closes all other descriptors it inherited:  
the linker's end of the socket could be among them.

## Data

- **Handles** are numbers. The helper ends with an error for a number it does not know.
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

The functions of ThinLTO and the setters return nothing. If one of them fails, the bridge prints the message and ends  
the linker with status 1. With an empty result, `ld` could write a program with parts missing. LLVM does the same when  
such a call fails in the process of the linker.

## Tests

[tests/lto-bridge/run.sh](../../tests/lto-bridge/run.sh) needs none of Apple's tools. A client links the same bitcode with  
`libLTO.so` and with the bridge and compares the objects. The bridge also builds as a Linux library, so protocol errors  
and errors of macho-run can be told apart.

`LTO_TEST_ARCHS=arm64` runs the `arm64` slice on an `x86_64` host, in dynarmic or Unicorn.
