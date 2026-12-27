#pragma once
#include <cstdint>

// Keep these numbers in sync with macho-runtime/syscalls/*.S. The low
// numbers follow Darwin. Calls from 0x1000 on are private to the runtime.
// Use 64 bits so an unknown register value cannot alias a valid request.
namespace guest {
enum Call : uint64_t {
  Exit = 1,
  Read = 3,
  Write = 4,
  Open = 5,
  Close = 6,
  Unlink = 10,
  GetPid = 20,
  Kill = 37,
  GetPpid = 39,
  SigAction = 46, // signals (syscalls/signals.cpp): Darwin's numbers, the arguments of the runtime
  SigProcMask = 48,
  SigPending = 52,
  SigAltStack = 53,
  SetITimer = 83,
  GetITimer = 86,
  SigSuspend = 111,
  SigReturn = 184,
  Readv = 120,
  Writev = 121,
  PthreadKill = 328,
  PthreadSigMask = 329,
  Msync = 65,
  Munmap = 73,
  Mprotect = 74,
  Madvise = 75,
  Mincore = 78,
  Mmap = 197, // anonymous only: the mmap of older runtimes
  Seek = 199,
  Mlock = 203,
  Munlock = 204,
  Minherit = 250,
  Abort = 0x1000,
  VmAllocate = 0x1001,
  VmDeallocate = 0x1002,
  VmRemap = 0x1003,
  FileInfo = 0x1004,
  FileOp = 0x1005,
  OpenWithErrno = 0x1006,
  Spawn = 0x1007,
  Wait = 0x1008,
  Fork = 0x1009,
  Vfork = 0x11f0, // -ENOTSUP: the runtime copies the process with Fork
  Execve = 0x100a,
  LegacySpawn = 0x100b,
  Execv = 0x100c,
  Dup2 = 0x100d,
  Entropy = 0x100e, // mrun_entropy(buf, n <= 256): random bytes of the host
  Pipe = 0x100f,
  ThreadCreate = 0x1010,
  FutexWait = 0x1011,
  FutexWake = 0x1012,
  ThreadYield = 0x1013,
  ThreadExit = 0x1014,
  MmapLow = 0x1015,
  Clock = 0x1016,
  HostInfo = 0x1017,
  Direct = 0x1020, // mrun_direct(function): the helper answers it with real threads, 0 here
  TerminalInfo = 0x1018,
  Net = 0x1019,
  Process = 0x1030, // ids, limits, rusage (syscalls/process.cpp)
  Dyld = 0x1031, // dlopen and friends (macho/dlfcn.cpp, syscalls/dyld.cpp)
  MmapBlock = 0x1040, // mmap with its six arguments in a block (the sixth is on the stack on 32-bit ARM)
  CacheFlush = 0x1041, // sys_icache_invalidate(addr, len)
  Discard = 0x1110, // mrun_discard(addr, len): free pages of the heap, they read zeros afterwards
  SemOpen = 0x1111, // mrun_sem_open(name, oflag, mode, value): POSIX named semaphores (syscalls/semaphores.cpp)
  Sem = 0x1112,     // mrun_sem(op, number or name)
  ThreadControl = 0x1190, // suspend, resume and registers of another thread (mach.c: thread_suspend and others)
  Extras = 0x1160, // extended attributes and pseudo terminals (syscalls/extras.cpp)
  SysvIpc = 0x1130, // System V semaphores, shared memory and message queues (syscalls/ipc.cpp)
  SysInfo = 0x1090, // sysctl and Mach host queries (syscalls/sysinfo.cpp)
  SigWait = 0x1120, // sigwait(set): a pending signal of SET, 0 for none yet (syscalls/sigwait.cpp)
  ThreadPointer = 0x1070, // mrun_set_tp(base, slot): i386 and x86_64, the base of %gs of the calling thread
  Kqueue = 0x1150, // kqueue and kevent (syscalls/kqueue.cpp)
  FutexWaitSig = 0x1100, // mrun_fwait_sig: as FutexWait, and 3 when a signal of the guest ended the wait
  VmQuery = 0x10a0, // the mappings for mach_vm_region and the address limits of task_info (syscalls/memory.cpp)
  MachSession = 0x1180, // the directory of the run for Mach IPC between processes (syscalls/mach.cpp)
  RenameFlags = 0x1200, // mrun_renamex(block): renameatx_np (syscalls/files-rename.cpp)
};

} // namespace guest
