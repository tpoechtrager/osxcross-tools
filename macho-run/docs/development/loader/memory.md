# Memory

This page describes the address space of a program and how the loader manages its mappings.

- [Address space](#address-space)
- [Allocating addresses](#allocating-addresses)
- [Accessing memory from the loader](#accessing-memory-from-the-loader)
- [Native mode](#native-mode)
- [Unicorn](#unicorn)
- [What the program sees](#what-the-program-sees)

## Address space

The layout is fixed and defined in [address-space.h](../../../src/loader/guest/address-space.h).

64-bit programs:

| Address | Content |
|---|---|
| `0x60000000` to `0x68000000` | `vm_allocate` |
| up to `0x70000000` | main stack, 8 MB by default |
| as linked, usually `0x100000000` | the program |
| from `0x200000000` | C library |
| from `0x300000000` | dylibs |
| `0x400000000` to `0x3f00000000` | `mmap`, 236 GB |
| from `0x4000000000` | native helper |

32-bit programs:

| Address | Content |
|---|---|
| as linked, usually `0x1000` or `0x4000` | the program |
| from `0x10000000` | C library |
| `0x20000000` to `0x60000000` | `mmap`, 1 GB |
| `0x60000000` to `0x68000000` | `vm_allocate` |
| up to `0x70000000` | main stack, 8 MB by default |
| from `0x78000000` | dylibs |
| from `0xa0000000` | native helper |

Programs for iOS, tvOS, watchOS and visionOS devices are different.  
Their address space ends at 63 GB, as for an app with the entitlement for extended virtual addressing.  
Without it, a device offers 15 GB or less, which is too little for this layout.

## Allocating addresses

[AddrRanges](../../../src/loader/syscalls/memory/address-ranges.h) gives out the addresses for `mmap`.  
It uses the lowest free range that is large enough and leaves one page unmapped behind it,  
so that a write beyond the end of a block causes a fault.

Anonymous mappings of 2 MB and more in a 64-bit program start at a multiple of 2 MB if there is room, so that the host  
can use huge pages for them. If such a mapping has up to 64 KB more than a multiple of 2 MB, as a large block of `malloc`  
with its header has, the part after these bytes starts there instead. Smaller mappings fill the gaps.

`vm_allocate` uses its own range first. What does not fit there gets addresses of the `mmap` range.

`mmap` ignores the address hint. `MAP_FIXED` works in two places:

- Inside the `mmap` range, it replaces what is mapped there.
- Outside of it, it works where no other mapping lies.  
  AddressSanitizer places its shadow memory this way, which has 16 TB on x86_64.

The page size is Darwin's: 16 KB for arm64 and arm64_32, 4 KB for all others.

The system calls are in [memory-calls.cpp](../../../src/loader/syscalls/memory/memory-calls.cpp), and the record of the  
mappings is [AddressSpace](../../../src/loader/syscalls/memory/address-space.h).

## Accessing memory from the loader

Both CPU backends implement the `Memory` interface in [cpu/memory.h](../../../src/loader/cpu/memory.h).  
An address of the program is a `uint64_t`, never a pointer.

- `read` and `write` copy data and return false for an invalid address.
- `cstring` reads a string.
- `mustRead` ends the program if the address is invalid. The loader uses it for its own structures.
- `HostBuffer` gives a system call of the host direct access to a buffer of the program,  
  for example for a large `read`.

None of these functions checks whether the program may write to the page.

## Number of mappings

Linux allows a process `vm.max_map_count` mappings. In native mode, the helper needs one for every range of pages  
with its own protection. With dynarmic it is the loader itself, which could then not allocate memory any more.  
Both keep 500 in reserve (`hasRoom`): `mmap` and `mprotect` fail with `ENOMEM` before the limit.  
`munmap` does not fail. The pages stay mapped without contents until another mapping replaces them.

## Mappings of files

A mapping can reach behind the end of its file, and the file can grow or get shorter later.  
Databases such as LMDB map more than the file on purpose. The host maps the whole range from the file,  
so that new pages of the file appear by themselves.

- **Pages behind the end:** an access raises `SIGBUS`, also in the loader.  
  The loader copies from and to such memory with a [guard](../../../src/loader/support/bus-guard.h).  
  Afterwards the system call of the program fails with `EFAULT`.
- **The last page:** macOS shows zeros behind the end of the file up to the next page border.  
  A page of an `arm64` program has 16 KB, but one of the host often has 4 KB. `Memory::coverTail` maps zeros over  
  the pages of the host in between, and `checkTails` removes them when the file has grown.
- **`MAP_PRIVATE`:** the program gets a copy of a file up to 16 KB. A larger one is mapped,  
  and a page is copied when something writes to it.  
  Before the program itself cuts the file, `keepContents` copies the rest.  
  A mapping up to 1 MB is also copied when the program opens the file for writing (`beforeWriting`),  
  and at once if the program can already write to the file or if the mapping is writable.

Unicorn cannot leave an access that raises `SIGBUS`, so it only gets the pages that the file has.  
If another process cuts the file later, the access goes on with zeros. The program gets the signal a few  
instructions later.

## Native mode

Writable memory comes from memfds that the loader and the native helper both map.  
Many mappings share one large sparse memfd, because each separate one needs a descriptor.  
With real threads, new mappings take turns between up to 16 of them (`arenas`), because the kernel locks a memfd  
for each page that is written the first time. The loader opens the next one when its turn comes, and uses fewer  
with a low limit for descriptors.

The kernel can only use a huge page where the address and the offset in the memfd have the same place within 2 MB.  
`allocate` chooses the offset of a mapping of 2 MB and more in this way.  
The loader does not ask for huge pages. The host uses them if  
`/sys/kernel/mm/transparent_hugepage/shmem_enabled` is `always` or `within_size`.  
There are fewer page faults then, but a program that writes only a part of 2 MB needs more memory.

Read-only file mappings, such as the code of dylibs, come directly from the file.  
`promote` copies a page into shared memory when something is about to write to it.  
The helper maps a private file mapping of the program without write access, even if the program may write to it.  
At the first write, `fixFault` lets the loader copy 64 KB, and the instruction runs again.

Untouched pages need no memory, and freed pages go back to the host.

## Unicorn

The loader keeps the list of the mappings and their memory, and registers them with Unicorn as regions.  
Unicorn can have about 1000 regions for ARM and 4000 for x86, and ends the process when it gets more.  
The loader therefore uses at most 600. When there are more mappings, it removes the older half of the regions  
and registers a mapping again when the program uses it. This takes about 0.3 ms each time.

A region of which a part changes goes as a whole, because Unicorn needs about 1 ms to make several regions of it.

Unicorn also needs a lot of time to split or unmap a very large region.  
A mapping of 4 GB or more is therefore registered in pieces of 64 MB when the program first uses them.

## What the program sees

[vm-region.cpp](../../../src/loader/syscalls/memory/vm-region.cpp) lists the mappings for `vm_region` and similar calls.  
In native mode, it uses the list that Linux keeps for the helper.  
The memory of the helper itself appears as regions without access.

The end of the address space is the lower one of the host's limit and Darwin's.  
On aarch64, Linux often offers 512 GB only.  
The rest up to Darwin's limit appears as one region without access.

arm64 programs for macOS also see the free parts between 64 GB and 448 GB as a region without access.  
macOS reserves this range for the GPU. Without these regions, the AddressSanitizer runtime of GCC  
would put its shadow memory where the native helper lies.
