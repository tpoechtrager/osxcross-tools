/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_SYSCALLS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_SYSCALLS_H

#include <atomic>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <cstdint>
#include "syscalls/ranges.h"
#include "syscalls/kqueue.h"

class Signals;
class Machine;
struct rusage;

class Syscalls {
public:
  explicit Syscalls(Machine &machine) : machine(machine) { adoptInherited(); }

  void dispatch();

  // The child of a vfork (syscalls/vfork.cpp, CpuHandler::callOfChild): run its
  // call here; the state of its mappings.
  void callOfChild(int fd);
  std::vector<uint64_t> saveRanges() const;
  void loadRanges(const std::vector<uint64_t> &words);

  // The posix_spawn attributes, with Darwin's flag values and signal sets.
  struct SpawnAttr {
    uint32_t flags = 0;
    int32_t pgroup = 0;
    // the mask of the child (POSIX_SPAWN_SETSIGMASK or the caller's)
    uint32_t sigmask = 0;
    uint32_t sigdefault = 0; // POSIX_SPAWN_SETSIGDEF
    uint32_t sigignored = 0; // the signals that the caller ignores
  };
  // Green threads: the current system call starts again on a worker
  // (HostCalls), because it would stop all threads. It must not have changed
  // anything that the second attempt does not expect.
  struct Deferred {};
  [[noreturn]] void defer() { throw Deferred(); }
  // Before a wait in the host: defers the call, unless willNotBlock says that
  // it does not block.
  void beforeWait() {
    if (!willNotBlock && cooperative())
      defer();
  }
  bool willNotBlock = false; // of the current system call
  // Before a transfer of N bytes on a socket, pipe or terminal: sets
  // willNotBlock, or defers the call. ALL: a read waits for all bytes.
  void beforeTransfer(int fd, bool forWrite, size_t n, bool all = false);
  void waitMaskBegin(uint32_t mask); // see Signals
  void waitMaskEnd();
  // A write failed with EPIPE: SIGPIPE for the thread, unless the socket FD has
  // SO_NOSIGPIPE.
  void brokenPipe(int fd);
  // green threads: a blocking host call of this thread would stop all of them
  bool cooperative() const;
  // Whether a child process that the guest started has not ended yet.
  Signals &signals(); // of the machine
  bool childRunning() const;
  // the program has a parent here or has started a process
  bool otherProcesses() const;
  // the children that the pid of wait4 means
  std::vector<int> selectedChildren(int pid) const;
  // children that are gone without a wait of the program
  void forgetReaped();
  // for any child, in the host
  bool waitingForChildren() const { return childWaits > 0; }
  // At the end of this process, for the parent that reaps it: the CPU time that
  // the kernel does not give it.
  void reportTimes();
  // A 64-bit program for iOS and the other devices: the address space ends
  // where it ends on such a device (vm-region.cpp), and mmap stays below that.
  bool deviceLayout = false;
  // The program may replace and unmap [a, e), which the loader has mapped
  // outside the areas of mmap (memory.cpp).
  void ownMapping(uint64_t a, uint64_t e) { farMaps[a] = e; }

private:
  friend class Kqueues;
  static const int NoChildFile = -2;
  Machine &machine;
  std::set<uint64_t> vmPages; // page numbers of vm_allocate and vm_remap
  // mmap below 4 GB, and for 64-bit guests above it (memory.cpp)
  AddrRanges lowMap, highMap;
  bool mapsReady = false;
  // MAP_FIXED outside the areas of mmap (start, end; vm-region.cpp)
  std::map<uint64_t, uint64_t> farMaps;

  struct FileMap {
    uint64_t end;
    bool writable; // the descriptor was open for writing
  };

  // the MAP_SHARED mappings of files, by start
  std::map<uint64_t, FileMap> fileMaps;

  struct PrivateMap {
    uint64_t end;
    dev_t dev;
    ino_t ino;
  };

  // A private mapping up to this size keeps its contents when the program
  // itself changes the file.
  static const uint64_t KeptMax = 1 << 20;
  // those of Memory::mapPrivateFile, by start
  std::map<uint64_t, PrivateMap> privateMaps;
  // the sizes of the attached System V segments, by address
  std::map<uint64_t, uint64_t> shmMaps;
  std::map<uint64_t, int> shmIds; // and their ids
  // host descriptors the program opened
  std::set<int> files;
  // guest descriptors with FD_CLOEXEC; on the host every descriptor above 2 has
  // it
  std::set<int> cloexec;
  // processes that the guest started and did not reap yet
  std::set<int> children;
  bool startedChild = false;
  int starting = 0; // fork and posix_spawn calls that run now
  // children that another thread reaped before the call that started them knew
  // them
  std::set<int> earlyReaped;
  // threads that wait for any child in the host
  int childWaits = 0;
  std::atomic<bool> childless{false}; // no child is left for them

  struct Starting { // around a call that starts a process
    explicit Starting(Syscalls &c);
    ~Starting();
    Syscalls &c;
  };

  void childStarted(int pid);
  void childReaped(int pid);
  void waitsChanged();
  // of reaped children, in addition to what the kernel counts
  uint64_t childUserUs = 0, childSystemUs = 0;
  void prepareChildTimes();
  void takeChildTimes(int pid, uint64_t &user, uint64_t &system);
  std::set<int> sockets; // the ones of them that are sockets
  // sockets with SO_NOSIGPIPE set (SIGPIPE is ignored anyway; for getsockopt)
  std::map<int, int> noSigpipe;
  // sockets that shutdown() was called on: 1 read side, 2 write side
  std::map<int, int> shutSides;
  Kqueues kqueues{machine, *this};

  struct Listing {
    std::vector<uint8_t> packed; // the entries
    // the offset of the record that the last call started with
    size_t last = 0;
  };

  // of getattrlistbulk, by descriptor; the descriptor's offset is the position
  std::map<int, Listing> listings;

  enum class Action : uint32_t {
    DUP2 = 1,
    OPEN = 2,
    CLOSE = 3,
    INHERIT = 4,
    CHDIR = 5,
    FCHDIR = 6
  };

  struct SpawnAction {
    Action kind;
    int fd;
    int arg;
    int mode;
    std::string path;
  };

  void sysFork(bool share);
  bool parentRuns(uint64_t num);
  void shareMemory(int more);
  // children of vfork that use the memory of this process now
  int sharing = 0;
  // while there are any: vm_allocate starts at this page
  uint64_t vmFloor = 0;
  // while a call of the child of a vfork runs: the file to map, or -1
  int childFile = NoChildFile;
  void dispatchCall();
  void serveCall(uint64_t num);
  void dispatchTraced();
  void memoryCall(uint64_t num, uint64_t r0, uint64_t r1, uint64_t r2);
  int64_t mmapCall(uint64_t addr, uint64_t len, int prot, int flags, int fd,
                   uint64_t off, bool low);
  void unmapRange(uint64_t a, uint64_t e);
  void releaseVm(uint64_t a, uint64_t e);
  bool inFar(uint64_t a) const;
  void initMaps();
  int64_t shmAttach(int id, uint64_t addr, int flags);
  void sysIpc(uint64_t op, uint64_t block);
  void forgetFileMaps(uint64_t a, uint64_t e);
  bool fileMapped(uint64_t a, uint64_t e, bool readOnlyOnly);
  void beforeCut(const struct stat &st, uint64_t size);
  void beforeWriting(const struct stat &st);
  bool mayWrite(const struct stat &st) const;
  ssize_t readForCopy(int fd, uint8_t *buf, size_t n, uint64_t off,
                      bool unlock);
  bool mapPrivate(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off,
                  uint64_t filebytes, const struct stat &st, bool reserved);
  // vm-region.cpp: the address space as the Mach VM calls of Darwin see it
  uint64_t darwinMax();
  uint64_t addressLimit();
  bool vmRegion(uint64_t addr, uint64_t *start, uint64_t *end, int *prot);
  bool farFree(uint64_t a, uint64_t e);
  void releaseFar(uint64_t a, uint64_t e);
  void sysVmQuery(uint64_t what, uint64_t addr, uint64_t block);
  std::vector<std::string> pointerVector(uint64_t addr);
  std::vector<std::string> processEnv(uint64_t addr);
  int startProcess(bool exec, std::string path, std::vector<std::string> argv,
                   std::vector<std::string> env,
                   const std::vector<SpawnAction> *actions,
                   const SpawnAttr *attr = nullptr);
  void adoptInherited();
  void inheritForExec(bool on);
  void applyActions(const std::vector<SpawnAction> &actions,
                    const SpawnAttr *attr);
  void sysWait(uint64_t r0, uint64_t r1, uint64_t r2);
  void sysProcess(uint64_t op, uint64_t a, uint64_t b);
  void writeUsage(uint64_t addr, const struct rusage &ru);
  void sysStat(uint64_t r0, uint64_t r1, uint64_t r2);
  void sysFileops(uint64_t r0);
  void sysFileAt(uint64_t r0, int64_t *b);
  void preallocate(int fd, uint64_t store, bool &ok);
  void fcntlCall(int fd, int cmd, int64_t arg, int64_t &result, bool &ok,
                 int64_t &interrupted);
  bool hostFd(int64_t fd, int &out);
  int openHost(int dirfd, const char *path, uint64_t flags, uint64_t mode);
  void sysSpawn(uint64_t r0);
  void sysSpawnLegacy(uint64_t r0, uint64_t r1, uint64_t r2);
  void sysClock(uint64_t kind);
  void sysHostInfo(uint64_t what);
  void sysTerminalInfo(uint64_t fd);
  void sysExtras(uint64_t op, uint64_t block);
  // a pseudo terminal that the program opened (extras.cpp)
  bool ownPty(int fd);
  // a descriptor of the program that is a terminal (extras.cpp)
  bool guestTerminal(int fd);
  void sysNet(uint64_t op, uint64_t block);
  void sysDyld(uint64_t req);
  void sysSysInfo(uint64_t what, uint64_t buf, uint64_t size);
  void sysSemOpen(uint64_t name, uint64_t oflag, uint64_t mode, uint64_t value);
  void sysSem(uint64_t op, uint64_t arg);

  // the host's sem_t of the guest's named semaphores, by number (null: closed)
  std::vector<void *> sems;
  void sysMachSession(uint64_t buf, uint64_t size);
  void sysRenameFlags(uint64_t block);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSCALLS_H
