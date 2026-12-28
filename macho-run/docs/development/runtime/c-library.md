# C library

The C library takes the place of Apple's libSystem.  
It is compiled with the headers of the SDK, so types and structures have the layout that programs expect.

A runtime contains it twice.  
`libsystem` is a Mach-O image that the loader maps for every dynamically linked program.  
`libc.a` is for statically linked programs.

- [Sources](#sources)
- [One function per file](#one-function-per-file)
- [Code that green threads cannot interrupt](#code-that-green-threads-cannot-interrupt)
- [Locks](#locks)
- [Heap](#heap)
- [Random numbers](#random-numbers)
- [Differences between platforms](#differences-between-platforms)
- [Code from other projects](#code-from-other-projects)

## Sources

Everything is in [src/macho-runtime](../../../src/macho-runtime).

| Directory | Content |
|---|---|
| `libc/` | the C library, sorted by subject (`file/`, `process/`, `stdio/`, ...) |
| `syscalls/` | the [system call](../loader/system-calls.md) stubs |
| `crt/`, `dyld/` | startup code, `dlopen`, functions about loaded images |
| `dispatch/` | [libdispatch](libdispatch.md) |
| `tls/`, `unwind/`, `blocks/`, `cxx/` | thread-local variables, exceptions, blocks, basic C++ functions |
| `include/` | internal headers |

[build.sh](../../../src/macho-runtime/build.sh) builds one runtime variant and lists every source file.  
[Making changes](../making-changes.md#adding-a-c-library-function) describes how to add a function.

## One function per file

A static program may define a function that is also in the C library, for example its own `strcpy`.  
The linker takes whole object files from `libc.a`.  
If the object with `strlen` also contained `strcpy`, the program would get two definitions and fail to link.

Functions that programs often replace therefore need an object file each.  
Some of them have their own source file, such as those in `libc/string/`.  
Other files contain many functions, and [split-libc.py](../../../src/macho-runtime/tools/split-libc.py) cuts them up  
during the build, for example `malloc.c`, `stdlib.c` and `printf.c`.  
`build.sh` passes these files to the script.

Some rules apply to files that are split:

- They include `libc-shared.h`, which declares what the functions share.
- Shared variables are defined in [libc-data.c](../../../src/macho-runtime/libc/libc-data.c), not in the file itself.
- `#else` may only be used inside a function.

## Code that green threads cannot interrupt

Most of the C library is compiled with [mrunlibc.h](../../../src/macho-runtime/include/mrunlibc.h).  
This puts the code into the section `__TEXT,__mrunlibc`.  
The [scheduler](../loader/threads.md#green-threads) does not switch green threads there,  
and [signal handlers](../loader/signals.md#signals-during-c-library-calls) wait until the thread has left it.

This only helps with green threads and signals.  
With real threads, several threads run this code at the same time.  
Shared data therefore always needs a lock or atomic operations.

Code that can run for a long time or that calls functions of the program is compiled without this header.  
This applies to the math functions, regular expressions, CommonCrypto and libdispatch.

## Locks

`mrun_lock` and `mrun_unlock` protect the data of the C library. A lock is an `int` that starts with 0:

```c
static volatile int cache_lock;
MRUN_FORK_LOCK(cache_lock, MRUN_RANK_VALUE);
```

- Hold a lock only for a short time.
- Do not call functions of the program while you hold one.
- Register every lock for `fork` with the [right rank](../loader/processes.md#locks-in-the-c-library).

## Heap

The heap is in [malloc.c](../../../src/macho-runtime/libc/malloc/malloc.c).

- **Blocks up to 1 KB** are rounded up to a multiple of 16 bytes, larger ones to coarser steps.  
  There is a list of free blocks for each size.  
  64 caches in front of the heap keep threads from waiting for each other. They hold blocks of up to 128 KB.  
  A thread selects its cache by its number and uses the heap directly if the cache is busy.  
  With real threads on x86_64, there are 64 more caches: the threads with the numbers 1 to 63 have one for themselves.  
  `malloc` and `free` need no atomic instruction then, and [fork](../loader/processes.md#caches-of-the-heap) closes the  
  caches. Without `membarrier` on the host, all threads share the first 64.  
  A cache keeps at most 2 MB (`HEAP_KEEP`). If a block does not fit, half of the blocks go back to the heap first.
- **Between the heap and the caches**, the blocks move in lists of up to 256 blocks and 64 KB (`HEAP_BATCH`).  
  A cache gives back and takes a whole list, so the lock of the heap is held for only a few instructions.  
  While a program uses at most 16 MB, a cache takes at most 64 new blocks and 16 KB at a time.  
  With `--native`, a thread on x86_64 spins for some microseconds before it sleeps on the lock.
- **Blocks above 32 KB and up to 1 GB** on 64-bit targets have a power of two as their capacity, while  
  `malloc_size` reports whole pages as on macOS. `realloc` leaves a block where it is until the capacity is used up.  
  It moves a block of `posix_memalign` that has a header of its own for the alignment and outgrows its `malloc_size`.
- **Blocks above 128 KB** get their own mapping.  
  The heap keeps them after `free`, because mapping memory again and the page faults are slow.  
  Free blocks keep their pages as long as they and the blocks in use have at most 1.25 times the memory that was in  
  use at most in the last one or two seconds (`heap_limit`). 64 MB are always allowed, and never more than 2 GB  
  (256 MB in 32 bits). Above the limit, `free` gives back the pages of the blocks that have been free for the  
  longest time. Up to 4 GB (256 MB) of free blocks stay mapped.  
  Only calls of `free` do this. A program that waits keeps what it had then.
- **Chunks:** blocks up to 128 KB are cut from mappings of 1 MB, or of 4 MB in a 64-bit program that uses more than  
  16 MB, so that the host can use huge pages (see [Memory](../loader/memory.md#allocating-addresses)).
- **Blocks above 1 GB** are always mapped and unmapped.

The memory of small blocks stays with the program and never goes back to the host.

Programs can come to depend on some details of Apple's `malloc`, so the heap follows them.  
`free` clears blocks of up to 1008 bytes, and `malloc_size` returns the sizes of macOS on 64-bit targets.  
A second `free` of the same block ends the program with `SIGABRT`.

[malloc-zone.c](../../../src/macho-runtime/libc/malloc/malloc-zone.c) contains the zones. All zones of the C library use the one heap.  
A program can register a zone with its own functions, as AddressSanitizer does.

`build.sh` also compiles the heap with extra checks (`HEAP_CHECK`) into `heapcheck/` of the runtime directory.  
Some self-tests are linked with these files. `malloc_zone_statistics` then checks all lists of the heap.

## Random numbers

`arc4random`, `arc4random_buf` and `arc4random_uniform` take their numbers from a generator in the program,  
[arc4random.c](../../../src/macho-runtime/libc/stdlib/arc4random.c). A system call for each number would be slow.  
It uses the ChaCha20 block function of RFC 8439.

- There are 64 generators. A thread selects one by its number and never waits: if several are busy, it asks the host.
- A generator takes a new seed from the host after 1 MB, and after `fork`, so the child never gets the numbers of the  
  parent.
- The key changes with every 512 bytes, and numbers are erased when the program gets them.

`getentropy` always asks the host.

## Differences between platforms

The same sources are built for all SDKs, from iPhoneOS 4.2 to the current macOS.

- [mrun-old-sdk.h](../../../src/macho-runtime/include/mrun-old-sdk.h) defines what the headers of old SDKs lack.
- i386 macOS has several versions of some functions, with names such as `fopen$UNIX2003`.  
  [symbol-variants.py](../../../src/macho-runtime/tools/symbol-variants.py) creates them from the SDK.
- Code for a single architecture is in `libc/arch/`.
- arm64e needs [signed pointers](../loader/pointer-authentication.md#signing-pointers) in some places.

## Code from other projects

| Part | Origin |
|---|---|
| math functions (`libc/libm/`) | musl |
| regular expressions (`libc/regex/`) | TRE, from musl |
| `glob`, `fts`, `strfmon` and others (`libc/file/`, `libc/bsd/`) | FreeBSD, NetBSD |
| Berkeley DB (`libc/db/`) | FreeBSD |
| libdispatch | Swift project |
| C++ exceptions | LLVM's libunwind, downloaded by the build |

See [Licenses](../licenses.md) before you add or update code from another project.
