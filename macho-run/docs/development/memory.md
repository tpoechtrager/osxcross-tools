# Guest memory

- [Memory](#memory)
- [Address space](#address-space)

## Memory

`mmap` gives 64-bit programs up to 236 GB of address space (47 GB for programs of iOS and the other devices, see
[Address space](#address-space)) and 32-bit programs 1 GB.  
It uses the lowest free address, which for 64-bit programs starts at 16 GB.  
The memory of a freed block goes back to the host with `--native`.  
The calls take the flags and errno values of Darwin and work
in pages of the program: 16 KB on `arm64` and `arm64_32`, 4 KB on `x86_64` and 32-bit `ARM`.

- `mmap` honours `prot`.  
  `MAP_PRIVATE` of a file is a copy of the file.  
  `MAP_SHARED` maps the host file:
  writes reach the file, `read` and the other mappings of the file.  
  Pages past the end of the file read
  zeros instead of raising SIGBUS.  
  `MAP_FIXED` works inside the address range of `mmap` (where it
  replaces what is mapped) and in free memory outside it (see [Address space](#address-space)).  
  The
  address hint is ignored.
- `mprotect` and `vm_protect` change the protection of any mapped page.  
  W^X is not enforced, as for a
  process without the hardened runtime, and `MAP_JIT` is ignored.  
  `pthread_jit_write_protect_np` does
  nothing and `pthread_jit_write_protect_supported_np` returns 0, as on an Intel Mac.  
  `__clear_cache` and
  `sys_icache_invalidate` flush the instruction cache of the host for code that the program wrote.
- An unaligned address in `munmap`, `mprotect` or `msync` gives `EINVAL`, as in Darwin's kernel.  
  `mlock`, `minherit` and `madvise` round the address down.  
  A range that is not mapped gives `ENOMEM`
  (`EINVAL` for `madvise`).
- An access that the protection forbids goes to a handler of `SIGBUS` (`BUS_ADRERR`), as on Darwin.  
  Without
  one, the program ends with 115 under Unicorn and with 112 (SIGSEGV) with `--native`.
- `malloc` keeps free blocks of up to 1024 bytes in 64 caches, so that threads which allocate at the same time do not
  wait for the one lock of the heap.  
  The number of the thread selects the cache, and a thread uses the heap directly while
  another one is at its cache.  
  A cache keeps up to 32 blocks, and at most 16 KB, of each size: about 0.8 MB if a program
  uses all sizes.  
  Memory of small blocks never goes back to the host.
- `msync` writes shared file mappings back.  
  `mlock` and `munlock` lock nothing.  
  `minherit` changes
  nothing: `fork` copies all memory except `MAP_SHARED` mappings (also with `MAP_ANON`), which parent and child share.  
  As on macOS 26, `madvise` keeps the contents of the pages, also with
  `MADV_DONTNEED`, `MADV_FREE` and `MADV_FREE_REUSABLE`.  
  `MADV_ZERO` zeroes whole pages,
  `MADV_PAGEOUT` fails with `ENOTSUP`.  
  Read-only memory and private file mappings do not give the
  `EPERM` and `ENOTSUP` of macOS for some advice.
- System calls of the loader write into read-only pages instead of failing with `EFAULT`.

## Address space

`mach_vm_region_recurse` and `vm_region_recurse_64` list the mappings of the program in its pages: with
`--native` the mappings of the helper process as Linux lists them (the helper itself, its stack and the vdso
without access), under Unicorn those of the emulator.  
There are no submaps and no shared cache.  
`task_info(TASK_VM_INFO)` gives the lowest mapping
as `min_address` and the end of the address space as `max_address`: the smaller of the host's limit (2^47 on
`x86_64`, often 2^39 on `aarch64`) and Darwin's (`0x7fffffe00000` on `x86_64`, `0x7ffffe000000` on `arm64`).  
Where the
host has less than Darwin, the rest up to Darwin's limit is listed as one region without access.

An `arm64` program for macOS, a simulator or Mac Catalyst also sees the free parts of `0x1000000000` to `0x7000000000`
(64 GB to 448 GB) as regions without access, because xnu keeps that range from the process
(`MACH_VM_MIN_GPU_CARVEOUT_ADDRESS` in `<mach/arm/vm_param.h>`).  
Here it holds the upper part of the `mmap` area and the native helper.  
Without these regions, the ASan runtime of GCC puts its shadow memory there.

A 64-bit program for iOS, tvOS, watchOS or visionOS (its `LC_BUILD_VERSION` or `LC_VERSION_MIN_*`; not a simulator
or Mac Catalyst) ends at `0xfc0000000` (63 GB), and its `mmap` area lies between 16 GB and that end.  
On a device,
`max_address` is not `MACH_VM_MAX_ADDRESS` of the SDK (8 TB in the iOS 27 SDK) but the end of the process's map,
which xnu sets in `pmap_max_64bit_offset` to 11.375 or 15.375 GB depending on the memory of the device, or to
`MACH_VM_JUMBO_ADDRESS` (63 GB) for a process with the extended virtual addressing entitlement.  
The emulator uses the jumbo value, because its dylibs and `mmap` area need more than 15 GB.  
Static programs have no platform and keep the layout above.

`MAP_FIXED` also works outside the range of `mmap`, or across its end, if nothing but other such mappings lies
there, below the limit.  
AddressSanitizer reserves its shadow memory this way (16 TB on `x86_64`).  
Such a mapping costs no memory until the program touches its pages.  
Under Unicorn, a mapping of 4 GB or more reaches the emulated CPU in
pieces of 64 MB when the program first touches them, so `munmap`, `mprotect` and `MAP_FIXED` over a part of
it only change the pieces that exist.  
(Unicorn takes time in proportion to the size of a region to split or
unmap it, about 15 seconds per terabyte.) `__mmap` and `__munmap` are `mmap` and `munmap`.
