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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_START_PROCESS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_START_PROCESS_H

// What posix_spawn and execve need to start a program.

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <cstdint>
#include <csignal>
#include <spawn.h>
#include <unistd.h>

class Children;
class DescriptorCalls;
class Descriptors;
class Machine;
struct LoaderFdLimit;

// Darwin's posix_spawn flags.
enum SpawnFlag : uint32_t {
  SPAWN_RESET_IDS = 0x1,
  SPAWN_SET_PGROUP = 0x2,
  SPAWN_SET_SIG_DEF = 0x4,
  SPAWN_SET_SIG_MASK = 0x8,
  SPAWN_SET_EXEC = 0x40,
  SPAWN_DISABLE_ASLR = 0x100, // private flag of Darwin, accepted and ignored
  SPAWN_SET_SID = 0x400,
  SPAWN_CLOEXEC_DEFAULT = 0x4000,
};

// The posix_spawn attributes, with Darwin's flag values and signal sets.
struct SpawnAttr {
  uint32_t flags = 0;
  int32_t pgroup = 0;
  // the mask of the child (POSIX_SPAWN_SETSIGMASK or the caller's)
  uint32_t sigmask = 0;
  uint32_t sigdefault = 0; // POSIX_SPAWN_SETSIGDEF
  uint32_t sigignored = 0; // the signals that the caller ignores
};

enum class ActionKind : uint32_t {
  DUP2 = 1,
  OPEN = 2,
  CLOSE = 3,
  INHERIT = 4,
  CHDIR = 5,
  FCHDIR = 6
};

struct SpawnAction {
  ActionKind kind;
  int fd;
  int arg;
  int mode;
  std::string path;
};

// The file actions and attributes of posix_spawn with POSIX_SPAWN_SETEXEC. As
// on macOS, a call that fails changes nothing in the caller: run() applies the
// actions to a view of the descriptors and the working directory, and commit()
// makes the process like that view once the program can be started. What the
// actions do to files happens in run().
class ExecActions {
public:
  ExecActions(Machine &machine, Descriptors &descriptors,
              DescriptorCalls &files);
  ~ExecActions();
  ExecActions(const ExecActions &) = delete;
  ExecActions &operator=(const ExecActions &) = delete;

  // Throws std::system_error with the errno of the host, as commit().
  void run(const std::vector<SpawnAction> &actions);

  // The working directory of the view, empty if no action changed it.
  std::string directory() const;

  // Only the first call does something.
  void commit(const SpawnAttr &attr);

private:
  // A number of the program in the view.
  struct Slot {
    int source; // the host descriptor that it gets, -1: closed
    bool closeOnExec;
    bool closed = false; // by a close action
  };

  Slot &slot(int fd);
  bool mayBeUsed(int fd) const;
  // The host descriptor with what 'fd' has in the view, which stays so until
  // commit(). 'wait' says that a later action may wait.
  int take(int fd, bool wait);
  // Keeps 'fd' as a descriptor of the loader until the object goes.
  int own(int fd);
  // 'path' of an action, with "/dev/fd/N" and "/dev/stdin", -out and -err of
  // the descriptor that the view has there.
  std::string viewPath(const std::string &path);
  int openFile(const SpawnAction &a);
  void changeDirectory(int dir, const char *path);
  // For commit().
  int enterDirectory();
  void applyDescriptors(uint32_t flags);

  Machine &machine;
  Descriptors &descriptors;
  DescriptorCalls &files;
  std::unique_ptr<LoaderFdLimit> raised;
  std::map<int, Slot> slots;
  std::set<int> named;    // by the actions, for POSIX_SPAWN_CLOEXEC_DEFAULT
  std::set<int> replaced; // numbers that get something else
  std::vector<int> owned; // descriptors of the loader
  int cwd = -1;
  uint64_t limit; // of the descriptors of the program
  bool committed = false;
};

// One start of a program by posix_spawn or execve. A Mach-O file (Clang's own
// executable for -cc1, or another tool of the toolchain) runs through this
// loader again, with the environment of the program. Anything else, such as the
// ELF linker of the host or a script with a #! line, is started by the host as
// it is: the file actions, the environment, the working directory and the
// descriptors are the program's. The child inherits the descriptors of the
// program without FD_CLOEXEC.
//
// An object is used once: exec() or spawn(). The caller holds the lock of the
// loader. A failure is a std::system_error with the errno of the host.
class ProcessStart {
public:
  // 'actions' and 'attr' may be null.
  ProcessStart(Machine &machine, Children &children, Descriptors &descriptors,
               std::string path, std::vector<std::string> argv,
               std::vector<std::string> env,
               const std::vector<SpawnAction> *actions, const SpawnAttr *attr);
  ~ProcessStart();
  ProcessStart(const ProcessStart &) = delete;
  ProcessStart &operator=(const ProcessStart &) = delete;

  // execve: replaces this process, returns only by throwing. The program is
  // looked up in 'dir' (empty: the working directory) and checked before
  // 'commit' runs, which has to put the process into that directory.
  [[noreturn]] void exec(const std::string &dir = {},
                         const std::function<void()> &commit = {});
  // posix_spawn: returns the pid of the child.
  int spawn();

private:
  Machine &machine;
  Children &children;
  Descriptors &descriptors;
  // of the program; replaced by the command line of the loader where it runs
  std::string path;
  std::vector<std::string> argv, env;
  const std::vector<SpawnAction> *actions;
  const SpawnAttr *attr;

  std::string self;     // the loader
  std::string childDir; // the working directory that the actions set
  std::string file;     // 'path' as the child sees it
  bool loader = false;  // the child is another loader
  // An execve of another macho-run in this process hands over the terminal
  // settings; the destructor takes them back, as the execve has failed then.
  int terminalFd = -1;

  // Pointers into 'argv', 'env' and the strings below, for the host.
  std::vector<char *> av, ev;
  std::string machEnv, versionEnv;
  std::vector<std::string> patchEnv;

  // The fds that the child gets from copies: the number there and the copy.
  struct Copies {
    std::vector<std::pair<int, int>> fds;

    ~Copies() {
      for (auto &fd : fds)
        close(fd.second);
    }
  };

  struct SpawnObjects {
    posix_spawnattr_t attributes;
    posix_spawn_file_actions_t actions;

    SpawnObjects() {
      posix_spawnattr_init(&attributes);
      posix_spawn_file_actions_init(&actions);
    }

    ~SpawnObjects() {
      posix_spawn_file_actions_destroy(&actions);
      posix_spawnattr_destroy(&attributes);
    }
  };

  // ---- start-process.cpp ----

  // Finds the file and the script line and whether the loader runs it.
  void findFile();
  std::string inChild(const std::string &p) const;
  // findFile(), the command line of a new loader and the pointers.
  void prepare(bool exec);
  void traceLaunch() const;
  void buildPointers();
  void setAttributes(posix_spawnattr_t &sa, const sigset_t &mask,
                     const sigset_t &def) const;

  // ---- loader-arguments.cpp ----

  // Replaces 'path' and 'argv' by those of a new loader that runs them.
  void useLoader(bool exec);
  void addRunOptions(std::vector<std::string> &a) const;
  void addProcessOptions(std::vector<std::string> &a, bool exec);
  void addCpuOptions(std::vector<std::string> &a) const;
  void addChildren(std::vector<std::string> &a) const;
  void addProgram(std::vector<std::string> &a) const;

  // ---- file-actions.cpp ----

  // Whether posix_spawn would wait in the open of a FIFO.
  bool opensFifo() const;
  void copyDescriptors(posix_spawn_file_actions_t &fa, uint32_t flags,
                       Copies &copies) const;
  void inheritDescriptors(posix_spawn_file_actions_t &fa) const;
  void addActions(posix_spawn_file_actions_t &fa, std::set<int> &named) const;
  void closeDescriptors(posix_spawn_file_actions_t &fa, bool closeDefault,
                        bool waits, const Copies &copies,
                        const std::set<int> &named) const;
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_START_PROCESS_H
