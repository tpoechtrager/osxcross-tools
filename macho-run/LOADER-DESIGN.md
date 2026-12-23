# The C++ loader

Run `make loader` from the directory containing `macho-run`. The loader uses C++14. It links  
Unicorn statically (own build) or loads the system library at the first use (see the README). The paths below are relative to [src/loader/](src/loader/).

## From the command line to the first instruction

1. `driver/options.cpp` parses the arguments up to the executable name. The remaining arguments  
   belong to the guest. Unless `--native` or `--unicorn` is given, `selectMode` in  
   `driver/mode.cpp` then reads the slice of the host and picks the native mode, or Unicorn with a  
   line that says why. `main.cpp` locates the runtime relative to the loader executable.
2. `Machine::run` in `core/machine.cpp` selects a slice, checks the CPU model and creates the  
   backend. A universal binary may contain several usable slices. Only infer another CPU model  
   if the user left it unspecified. `--arch` takes exactly the named slice (`readArchImage`).  
   Without it, the CPU model decides (`readImage`), and in the native mode the default model is  
   that of the host (`defaultCpu`), so that the host's slice runs. The checks of the CPU features  
   of the host are in `core/cpu-features.cpp`.
3. `core/program.cpp` maps the executable and any dylibs. `core/stack.cpp` lays out the initial  
   stack. A dynamic executable starts in the runtime's startup code with the stack pointer and  
   address of `main` in the first two argument registers.
4. `core/execute.cpp` runs the CPU until the guest exits, hits a limit or faults. A backend reports  
   a CPU fault through `Fault`, with the Darwin signal, `si_code` and address. When the program has a  
   handler for it, `syscalls/signals.cpp` delivers the signal and the run goes on in the handler.  
   Otherwise the machine adds the register values before throwing `Fail`.  
   `main.cpp` prints the diagnostic and returns the exit code.

With `--gdb`, `core/gdbstub.cpp` serves the debugger between two runs of the CPU (`beforeRun`, `afterRun`,
`fault`). Breakpoints are Unicorn code hooks that stop a run before the instruction (`Cpu::setBreakpoint`), and a
single step is a run of one instruction. A stop skips the scheduler and the signal points of the loop, so the
thread that stopped runs next; a run whose system call blocked the thread goes through the scheduler first.
Registers come by the names of the target description (`Cpu::debugReg`), those of another thread through
`Scheduler::withThread`.

Check `core/arch.h` before using a register value as an address. On arm64_32, registers are  
64 bits wide but pointers and Mach-O headers use the 32-bit layout. The CPU still executes  
AArch64 instructions. `takeRestart` handles instruction fetches above 4 GB when the low 32 bits  
point to mapped code.

## Loading an image

`macho/macho.cpp` reads thin and universal files. `Bytes::slice` keeps the file mapping alive  
without copying it. Use `data()` for reads. `mutableData()` makes a private copy of a mapped view  
before returning a writable pointer. `LoadCommands` advances the cursor for both static and  
dynamic images.

For a missing dylib, follow `DynLoader::candidates` in `macho/loader.cpp`. For an unresolved  
symbol, follow the import from `macho/binding.cpp` through `DynLoader::lookup` to the exports in  
`macho/image.cpp`. Positive ordinals select a dependency by load order. Flat and weak lookups  
can search all images. The loader binds lazy imports at startup.

`DynLoader::candidates` also tries `<runtime directory>/<file name>` for a dylib below `/usr/lib` or  
`/System/Library`. `build.sh` puts `libresolv.9.dylib` there, and `libc++.1.dylib`, `libc++abi.dylib` and  
`libz.1.dylib` unless `LIBCXX=0` or `ZLIB=0`. It also builds `libobjc.A.dylib` and, for the 64-bit architectures, `Foundation`,  
`CoreFoundation` and `CoreAnalytics`, the stand-ins that Xcode's ld imports (`usrlib/objc.c`,  
`foundation.c`, `coreanalytics.c`). When none is found, `loadDeps` names the directory and  
the build option. `LC_CODE_SIGNATURE` is ignored in every image. Xcode's clang is such a dynamic  
program (chained fixups, `LC_RPATH`, TLV descriptors).  

Static programs link `libc.a`, and dyld-linked programs get the image `libsystem` in place of  
libSystem, linked from the whole of it. `macho-runtime/build.sh` compiles each file of  
`macho-runtime/libc/` into one member of the archive. The exceptions are the files that it passes to  
`tools/split-libc.py`, which gives one member per global function.  

`dlopen` and friends (`macho-runtime/dyld/dlfcn.c`) ask the loader through the call `Dyld`  
(`syscalls/dyld.cpp`). The `DynLoader` of the launch stays alive in `Machine::dyld`; `macho/dlfcn.cpp`  
loads and binds with the same `find`, `loadDeps` and `fix`, undoes a failed `dlopen`, and writes new  
entries into `emu_images` and `emu_tls_info`. The initializers and terminators run in the guest: the  
loader returns their ranges. `dlclose` is two calls, so that the image stays mapped while its  
terminators run. Dylibs with `__interpose` are fixed up first; `lookup` then replaces the functions  
they name for all other images.

`macho/rebase.cpp` handles classic rebase opcodes. Chained fixups interleave rebases and binds,  
so both operations share a walk in `macho/binding.cpp`. Once addresses are final,  
`macho/runtime.cpp` publishes image, initializer, unwind and thread-local storage information.  
The runtime tables have 256 slots. The loader warns if it cannot publish every entry.

## CPU backends and memory

`cpu/cpu.h` names registers by role. For example, `R_NUM` identifies the system call number in  
x16, r12 or rax. Both backends implement `Memory` so the loader and system calls can access  
guest addresses without knowing which backend owns the mapping.

`mmap` and `munmap` (`syscalls/memory.cpp`) use a first-fit allocator over a range of addresses, which merges
free neighbours (`syscalls/ranges.h`). 64-bit guests get 16 GB to 252 GB (`HEAP64_BASE`, above the dylibs and
below the helper area of the native runner), 32-bit guests 0x20000000 to 0x60000000. Each block is followed
by an unmapped guard page. A `MAP_FIXED` mapping that crosses the end of the range takes its part of it, and the rest
goes to `farMaps`. `munmap` unmaps the pages, which the native runner frees on the host. Everything that
must lie below 4 GB asks for it with `emu_map_low` (the stacks of the threads: the table `owner` of
`emu_tself` covers only the first 4 GB); in a 32-bit guest it is the same call as `mmap`.

- `cpu/unicorn/unicorn.cpp` maps host memory with `uc_mem_map_ptr`. A hook that catches a  
  `Fail` stops emulation and saves the exception for `run` to rethrow. ARM instruction decoding  
  for `--check-align` lives in `cpu/unicorn/alignment.cpp`. `cpu/unicorn/unicorn-api.cpp` holds the table  
  of the Unicorn functions that `unicorn.cpp` calls (`ucf->mem_map_ptr` and so on). It is filled  
  with `dlsym` the first time Unicorn is needed, or from the linked symbols in a static build.
- `cpu/native/native.cpp` exchanges registers and mapping requests with the Linux helper. Each  
  request contains four words. Map requests also pass a descriptor via `SCM_RIGHTS`. For a  
  private file mapping the protection occupies the low byte of the fourth word and the page  
  offset occupies the remaining bits. Three more requests save a thread's context into a helper  
  slot, load it from a slot and set the time slice. The register block has the general  
  registers and the flags; the helper saves the rest (segment registers, FP and SIMD state) from the signal  
  context. Its timer signal reports the  
  end of a slice like a system call, with the kind of the message after the registers. The loader  
  sends the same signal to interrupt the program for a guest signal (`kick`). A fault of the program  
  (SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP) is a message of its own, with the signal, `si_code` and  
  `si_addr` after the kind. The loader's `contextSave` and `contextRestore` copy the register block and  
  name the slot.
- On aarch64, `on_undefined_insn` in `native-runner/helper.c` handles `SIGILL` before the loader hears of it.  
  `emulate_insn` ([emulate-aarch64.c](src/native-runner/emulate-aarch64.c)) executes the instructions of LSE, RCpc,  
  RCpc2, SHA3, DotProd and RDM on the registers of the signal frame and knows nothing about signals or the loader.  
  JSCVT and FCMA are in `emulate-float-aarch64.c`, half precision (FP16, FHM and FCMA) is in  
  `emulate-half-aarch64.c`. C code of the helper cannot use the FPU. Half precision is computed exactly with  
  integers and rounded once; single and double precision use the FPU in  
  [float-aarch64.S](src/native-runner/float-aarch64.S) with the FPCR of the program.  
  All its accesses to the memory of the program are in  
  [access-aarch64.S](src/native-runner/access-aarch64.S). When one faults, `on_fault` records the fault and  
  continues at `access_failed`, so that `emulate_insn` returns without having changed a register. The loader  
  then gets the fault with the registers of the program and the pc at the instruction. An atomic operation is  
  one loop of `ldaxr` and `stlxr` with the computation in between, so it is atomic towards the same loops in the  
  runtime. `SIGALRM` stays blocked until the loop has succeeded. On an RK3399, a Cortex-A53 waited up to 90 ms for  
  one operation while a Cortex-A72 changed the same word without a pause. The same loop in the program itself  
  waited as long (93 ms).  
  A `SIGILL` that was sent with `kill` goes to the loader, whatever the instruction at the pc is.  
  [insn-aarch64.h](src/native-runner/insn-aarch64.h) decodes the instructions. To emulate another  
  feature, add it there, in `emulate_insn` and in `missingArm64Features` (`core/cpu-features.cpp`).
- `cpu/native/memory.cpp` keeps writable pages in shared memfds. Read-only file pages can stay  
  privately mapped in both processes until the loader writes to them or grants write access.  
  `promote` then copies those pages to shared memory so both processes see the change.

## Pointer authentication (arm64e)

`Machine::prepareProgram` decides whether signatures are checked: before the images are mapped (`checkPointers`) and  
again after that, when all of them have to be arm64e. Only then does the loader write pointers, through  
`Memory::writeAuthPointers`, which signs them if the backend checks signatures. The slots come from the chained  
fixups and the threaded opcodes (`macho/binding.cpp`, `Arm64eSlot`) and, in static images such as `libsystem`, from  
the chains that `__TEXT,__thread_starts` lists (`fixStaticPointers`). The first word of a thread-local descriptor  
and some initializers and terminators have no signature in the file; `signFunctionTables` signs all of them once, at  
load, so that the runtime authenticates them at the call.

`cpu/unicorn/ptrauth.cpp` switches the checks on. QEMU traps the instructions unless `HCR_EL2` and `SCR_EL3` have  
the bits API and APK, and `HCR_EL2` counts only in the non-secure state (`SCR_EL3.NS`). The keys, the enable bits of  
`SCTLR_EL1` and the address width in `TCR_EL1` complete the setup, all through `UC_ARM64_REG_CP_REG`.  
`PointerSigner` runs the signing instructions in a second engine with the same keys, so that `dlopen` can sign while  
the engine of the program is inside a system call. A failed authentication leaves an error code in the pointer, and  
its use faults; `pointerFailure` in `core/execute.cpp` turns the address into the message.

Signal frames and `thread_get_state` show lr without its signature. `keepSignature` puts the signed one back when the  
program returns the same address.

An address that comes from the program may be signed: use `Memory::stripPointer` before you compare it or set the pc.  
In the runtime, `include/emu-ptrauth.h` has the macros for function pointers that come from an address (`dlsym`,  
initializers) and the qualifiers of the signed fields in blocks and Objective-C metadata.

With `--native`, the helper switches the keys of its thread off (`PtrauthOff`, `ptrauth_off` in `helper.c`), and new  
threads and forks inherit that. It runs before the program, so `dlopen` cannot ask for it later  
(`DynLoader::allowArm64e`).

## System calls and threads

`core/interrupt.cpp` distinguishes ARM supervisor calls from CPU exceptions. The x86_64  
`syscall` hook enters the same dispatcher in `syscalls/syscalls.cpp`. When adding a call, check  
`syscalls/abi.h` against the stubs in `src/macho-runtime/syscalls/`. File, process and virtual  
memory operations live in separate files. Check the return convention before translating  
an error. Some calls return a Darwin errno, others its negative or a Mach kernel result.

With `--trace`, the dispatcher sends each call through `syscalls/trace.cpp`, which writes one line
with the guest thread, the call name, its arguments and the result. It has its own table of the
return conventions, so a new call needs a row there. Without `--trace` the cost is one branch.

`core/scheduler.cpp` (Unicorn and `--native --green-threads`) saves and restores the contexts of the CPU backend. A thread in the runtime's  
`__emulibc` section can finish a non-reentrant operation before another thread runs. When no  
thread is runnable, the scheduler advances virtual time to the earliest deadline or reports  
deadlock if there is none. A thread that waits for a word in shared memory (`Memory::isShared`) can  
be waiting for another process, whose `emu_fwake` does not reach this scheduler. The scheduler then  
looks at the word every 0.5 ms and does not advance the time.

`Syscalls::startProcess` in `syscalls/process.cpp` starts the programs of the guest. A Mach-O file runs  
through `macho-run` again (`isMachO`; on a macOS host only the program of the run), anything else through  
the host's `posix_spawn` or `execve`, with the guest's environment and file actions. The arguments  
of the new `macho-run` carry what it must not decide again: `--native` or `--unicorn` if asked for,  
and in `--unicorn-noted` and `--cpu-warned` that the messages were printed. It gets `--clean-env` and  
the guest environment as `--env`, so no variable of the loader reaches the program. Directory listing is  
`FileOp::ListDir` in `syscalls/files.cpp`: the loader reads the whole directory and the C library keeps  
the list in its `DIR` (`libc/file/file-extra.c`).  
The operations with a directory descriptor, `fcntl`, locks, `statfs` and the full `struct stat` are  
`FileOp` operations from 32 on and `FileInfo::StatAt` (`syscalls/files-at.cpp`, `libc/file/file-fs.c`). The  
stubs of `read`, `write`, `close`, `unlink` and `lseek` return the negative Darwin errno, which  
`libc/file/file-fs.c` turns into `errno`.  

Wait and wake are one pair of calls, `emu_fwait(address, value, microseconds)` and  
`emu_fwake(address, n)`, with the meaning of `futex(2)`: the scheduler blocks a thread only if the  
word still has the value, and `emu_texit(tid)` clears a word and wakes its waiters when the  
thread has ended. The C library builds its mutexes, condition variables, once controls and  
rwlocks on them with atomic operations. A wake call is skipped when no thread of the process waits  
(`nwaiters`), except for objects with `PTHREAD_PROCESS_SHARED`. The owner of such a mutex or rwlock contains the  
process id next to the thread number (`struct holder`). The running thread is found from the stack pointer  
(`emu_tself` in `libc/thread/pthread-stubs.c`: the runtime allocates the thread stacks, aligned to  
64 KB, 512 KB in 64-bit programs, and keeps a table with the thread number for every such block).  
An address outside of these stacks is on the stack of the main thread or on one that the program  
allocated (`sigaltstack`, `makecontext`). A register then tells the thread: `%gs` on x86, which points  
to the thread data as on Darwin, and `TPIDR_EL0` or `TPIDRURW` on ARM with the thread number above  
12 zero bits. The thread sets it when it starts; until then only the table is right. With green  
threads the helper switches the register together with the others (`ctx_save`, `ctx_restore`).

### Real threads (`--native` without `--green-threads`)

`NativeCpu` then starts the helper in a mode in which every guest thread is a thread of the  
helper process (`clone` with `CLONE_VM`, `CLONE_FILES`, `CLONE_SIGHAND` and `CLONE_THREAD`, in  
`spawn` in `native-runner/helper.c`). The seccomp filter is inherited. A thread has its own  
state in a 64 KB block of the helper (its signal stack, the registers of the message in progress,  
its channel), found from the stack pointer in the signal handler.

- Each thread has a socket pair to the loader (the loader's end is served by a thread of the  
  loader, `NativeCpu::serve`). The loader sends the child's end with `SCM_RIGHTS` in the  
  `Spawn` request (the registers of the new thread follow in `SpawnArgs`).
- One lock protects the loader state (`NativeCpu::lock`). A thread holds it while it handles  
  a call and while it sends the reply, and lets go while it waits for the helper and around  
  host calls that block (`Machine::HostWait`: read, write, wait4).
- Requests that change the mappings carry a sequence number, and the helper applies them in  
  that order, whichever thread receives them.
- `emu_fwait`, `emu_fwake`, `emu_tyield` and `emu_texit` never leave the helper: the SIGSYS handler  
  calls `futex` (the shared kind, because the kernel wakes the tid word of an ended thread that way)  
  and `sched_yield`. The thread that ends clears its tid word, tells the loader and exits.  
  A new thread starts with an empty signal mask, as it inherits the one of the handler.
- `emu_fwait` keeps the signals blocked: the C library uses it for its own locks, and a handler could find another one  
  held. `emu_fwait_sig` lets a signal end the wait. It is for the waits of the program (`emu_lock_user`,  
  `pthread_cond_wait`, `DISPATCH_EMU_FUTEX_SIGNALS` in libdispatch), whose caller waits again after the handler. During  
  the first 100 us the helper leaves SIGALRM blocked and then looks whether one is pending, because most waits for a  
  mutex are shorter and changing the mask costs two system calls.
- `thread_suspend` (`NativeCpu::suspendThread`) counts in the channel of the thread and returns when the thread has  
  stopped. A thread whose message the loader has is stopped already: `serve` answers it only after the last  
  `thread_resume` (`park`), and delivers signals after that. A thread that runs is interrupted with SIGALRM, every  
  millisecond until it reports, because the helper drops a signal that arrives in its own code. A thread in  
  `emu_fwait` stays in the futex, so that no wake is lost: it publishes its registers in a table in shared memory  
  (`struct shared` in the helper) and asks the loader after the wait if it has to stop. The caller waits without the  
  lock of the loader, so a thread that needs the lock to come to a stop gets it. `thread_get_state` of a thread that is  
  not suspended holds it for that moment.
- The program ends when a thread calls `exit` or `abort`, faults, the time limit passes, or the last  
  thread ends. The thread of the loader that notices it kills the helper and ends the process itself  
  (`NativeCpu::finish`, `Machine::endProcess`). It keeps the loader lock until `_exit`, so no other  
  thread of the loader goes on, and it does not wait for them: they may be in host calls that only the end  
  of the process ends.
- The timer thread (`Signals::watch`) interrupts a thread of the program for a signal: in its code with SIGALRM, in a  
  host call of the loader (`Machine::blockingCall`) with a signal of the loader's own. It repeats that every one or  
  two milliseconds until the thread has taken the signal. When a thread ends, `Signals::threadGone` forgets its mask  
  and its signals.
- Inside the C library a thread takes no signal, because the handler could find its locks held (`Signals::asyncOk`).  
  The signal waits, and the loader notes that in the record of the thread (`Cpu::holdSignal`). The timer thread then  
  sends SIGALRM every 50 us, and `on_alarm` in the helper returns at once while the thread is still inside the  
  library, so such a try costs a few microseconds. After the next new signal every thread reports to the loader once  
  more (`Cpu::newSignal`), because another thread may be able to take that one. The signals of `setitimer` leave the  
  program some time after each interruption (`Signals::interrupted`), so that a fast timer cannot stop it.
- The threads share the descriptor table with the loader. A descriptor of the loader may have a low number only while  
  the loader lock is held, as `dup2` of the program runs with it; `loaderFd` moves it away before that. The resolver of  
  the host opens files and sockets while the lock is free, so `runWithOwnFiles` calls it in a thread with a descriptor  
  table of its own (`CLOSE_RANGE_UNSHARE`) when the program has more than one thread.
- Order of the locks: the loader lock, `Signals::tmu` (what the timer thread uses), `Signals::wmu` (the threads in  
  host calls), `waitMu` in `kqueue.cpp` (the pipes of the threads in `kevent`), `NativeCpu::tidMu`. The timer thread  
  never takes the loader lock. A thread that ends takes `waitMu` without it, so `Signals::fork` holds all of them.
- The helper is a child of the loader, so the host never answers ECHILD to a wait for any child. When the last child  
  of the program has been reaped, the timer thread interrupts the other waits (`Syscalls::waitsChanged`).
- No pinning to one CPU (`RunnerAffinity`) in this mode. The helper asks for `SIGKILL`  
  when the loader ends. `exec` ends the helper before it replaces the loader.
- A deadlock cannot be detected: `--timeout` ends the run with 117.

### fork with `--native`

The program runs in the helper, so `fork` has to copy two processes. `NativeCpu::forkProcess`  
([cpu/native/fork.cpp](src/loader/cpu/native/fork.cpp)) does it, with real threads and with green threads:

1. It stops the other threads of the program as `thread_suspend` does (`holdOthers`).
2. It copies the private memory into new memfds. The memory of all mappings comes from one sparse memfd, so  
   `SEEK_DATA` finds the pages that exist and `sendfile` copies them. More than 16 MB go to up to four memfds with a  
   thread each, because the kernel lets only one writer at a time into a memfd. `MAP_SHARED` mappings stay shared.
3. The helper forks itself inside the system call of the program (operation `Fork`). The new helper has the registers  
   and the TLS of the calling thread and a new channel.
4. The loader forks. `Signals::fork` blocks the signals of the host and holds the locks of the timer thread meanwhile.  
   In the child, `becomeChild` drops the other threads and maps the copies over the old mappings, in the loader and in  
   the helper.

The new helper is a child of the old helper, not of the new loader. `PR_SET_PDEATHSIG` would therefore watch the wrong  
process. Instead the new loader holds the write end of a pipe (the lifeline, close-on-exec), and the helper gets `SIGKILL`  
from the kernel (`O_ASYNC`, `F_SETSIG`) when it closes. The loader sends signals through a pidfd, so a reused process id  
does no harm. `setpgid` and `setsid` of the program are repeated in the helper, so that signals of a terminal reach both.

In the child, the thread that called `fork` takes the place of the first one: it watches the time limit and the end of  
the last thread (`NativeCpu::primary`).

`fork` of the runtime ([libc/process/fork.c](src/macho-runtime/libc/process/fork.c)) takes the locks of the C library first, because  
their owners do not exist in the child. A static lock is registered with `EMU_FORK_LOCK` and a rank  
([include/emu-fork.h](src/macho-runtime/include/emu-fork.h)). Register every new lock that a child may need.  

A thread that holds a lock may only take one of a higher rank, never one of its own or a lower rank.  
`fork` takes them from the lowest rank up, so it cannot deadlock with a thread that follows this rule.

| Rank | Locks |
|---|---|
| `CALLS_OUT` (5) | `user_from_uid` names, asl. Their holders call `getpwuid`, `localtime`, `strftime` and `malloc`, which take locks of higher ranks. |
| `OUTER` (10) | `pthread_atfork` list, `__cxa_atexit` list, dispatch timers, locale state, time zone, Mach semaphores, Mach clock ports, thread policies |
| `LIST` (20) | stream list, `atexit` |
| `VALUE` (30) | POSIX semaphore slots, `rand`, `random`, `rand48`, old atomic queues, `sbrk` |
| `ENV` (40) | environment |
| `THREADS` (50) | threads and keys |
| zones | the zone list and the `force_lock` of every registered zone (`emu_zones_lock`) |
| `HEAP` (60) | heap |

The locks of `OUTER` and the ranks below may be held while `malloc` runs, so the zones come after them: a  
zone of the program (AddressSanitizer) has a lock of its own that its `malloc` takes. The clock ports are held  
across Mach port calls. Their lock is not in the list, as the child resets it (`emu_mach_after_fork`).  

The lock of `dlopen` is not taken either. Initializers and image callbacks run under it, and one of them may  
wait for the thread that forks. The child resets the lock when another thread held it (`emu_dyld_after_fork`),  
so it can see an image whose initializers have not run to the end. `dlsym`, `dladdr`, `dlopen_preflight` and  
`dlopen` with `RTLD_NOLOAD` run no code of an image and do not take it: an initializer may wait for a thread that  
calls them.

The caches of `malloc` are not registered: `fork` takes those that are free after all other locks and never  
waits for one (`emu_heap_fork`), because their holder may be suspended. The others stay locked in the child,  
which uses the heap instead.

The Objective-C runtime is a library of its own and takes its locks in `pthread_atfork` handlers  
([objc/objc-runtime.c](src/macho-runtime/objc/objc-runtime.c)), before the locks above. Their order is in the  
comment there. As on macOS 26, an object that another thread held with `@synchronized` is free in the child, and a  
class whose `+initialize` another thread ran at that moment ends the child with `SIGABRT` when it uses the class.

### vfork with `--native`

`vfork` of macOS 26 copies the memory, and the parent does not wait. The emulator shares the memory instead, because the  
copy is what makes `fork` slow. The system call `Vfork` in [syscalls.cpp](src/loader/syscalls/syscalls.cpp) is the only  
place that decides this. When it returns `ENOTSUP`, the runtime copies as for `fork`.

The two new processes come from the same code as for `fork` (`copyProcess`), without the copy of the memory: the program's  
memory is `MAP_SHARED` in the loader and the helper, so both new processes have it already. Everything else is a copy,  
such as descriptors, working directory and signals. The rest is in [cpu/native/vfork.cpp](src/loader/cpu/native/vfork.cpp):

- The calling thread of the parent waits without the lock of the loader (`serveVfork`), so the other threads go on. The  
  wait ends when the child's end of a socket closes, through `exec` (close-on-exec) or the end of the child's loader, and  
  its helper has ended too.
- All mappings belong to the parent. The child sends it each system call that changes mappings (`parentRuns` in  
  [syscalls/vfork.cpp](src/loader/syscalls/vfork.cpp)), with the descriptor of the file to map. The waiting thread runs  
  the call and sends the changes back, and the child repeats them in its loader and its helper. A new system call that  
  maps or unmaps memory must be added to `parentRuns`.
- Other threads of the parent can change mappings as well. A counter in shared memory tells the child, which asks for the  
  changes at its next system call and after a fault, and then repeats the instruction. Until then it would reach the old  
  memory at an address that was unmapped and given out again. `mmap` and `vm_allocate` therefore do not reuse addresses  
  that were released while such a child exists, unless no other range is free.
- When the parent has ended, the child can still call `exec` and `_exit`, but a call that changes mappings ends it with  
  an error of the loader (exit status 119).
- `fork` in the child copies the memory, and its child takes over the list of address ranges from the parent (`saveRanges`).
- The runtime does not take the locks of the C library, because their owners go on running in the parent. The stub of  
  `vfork` keeps the return address in a register, because the child overwrites the stack below its caller.

With green threads the other threads of the parent could not run while it waits, and the child could wait forever for a  
lock that one of them holds. `vfork` therefore shares only while the program has one thread.

The loader built with `-fsanitize=thread` (`make -C src/loader CXX=clang++ CXXFLAGS="-std=c++14  
-O1 -g -fsanitize=thread" OUT=...`) runs the thread and fork tests of x86_64 without a report (`TSAN_OPTIONS=die_after_fork=0`).

On ARM32 the low bit of `R_PC` selects Thumb mode. Write the PC before the CPSR because Unicorn  
resets Thumb state on a PC write. On ARM a context switch also clears the exclusive monitor.  
The scheduler runs a short CLREX stub so a store-exclusive cannot succeed using a reservation  
from before the switch. Native execution needs no stub: the return from the signal clears the  
monitor. On ARM32 the helper also keeps the Thumb bit in bit 0 of the PC it reports.
