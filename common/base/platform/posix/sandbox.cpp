/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/


#include "common/base/platform/sandbox.h"

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))

#include <algorithm>
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <dirent.h>
#include <fcntl.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <linux/audit.h>
#include <linux/capability.h>
#include <linux/filter.h>
#include <linux/seccomp.h>

namespace platform {

namespace {

// The numbers from 424 on are the same on all architectures. Older kernel
// headers do not have all of them.
enum {
  SYS_NUMBER_PIDFD_SEND_SIGNAL = 424,
  SYS_NUMBER_IO_URING_SETUP = 425,
  SYS_NUMBER_IO_URING_REGISTER = 427,
  SYS_NUMBER_OPEN_TREE = 428,
  SYS_NUMBER_FSPICK = 433,
  SYS_NUMBER_CLONE3 = 435,
  SYS_NUMBER_MOUNT_SETATTR = 442
};

// struct mount_attr of <linux/mount.h>, which conflicts with <sys/mount.h>.
struct MountAttributes {
  uint64_t set;
  uint64_t clear;
  uint64_t propagation;
  uint64_t userNamespace;
};

const uint64_t AttributeReadOnly = 0x1;
const uint64_t AttributeNoSetUID = 0x2;
const uint64_t AttributeNoDevices = 0x4;
const unsigned Recursive = 0x8000; // AT_RECURSIVE

// The old root while the new one is made.
const char *const OldRoot = "/old";
const char *const NewRoot = "/new";

const char *const SystemPaths[] = {
    "/usr",       "/bin",       "/sbin",          "/lib",
    "/lib32",     "/lib64",     "/libx32",        "/nix/store",
    "/gnu/store", "/etc/ld.so.cache", "/etc/ld.so.conf", "/etc/ld.so.conf.d",
    "/etc/alternatives", "/etc/localtime"};

const char *const Devices[] = {"/dev/null", "/dev/zero", "/dev/full",
                               "/dev/random", "/dev/urandom"};

struct Mount {
  std::string path; // without symbolic links
  bool writable;
};

bool fail(std::string &error, const std::string &what) {
  error = what + ": " + strerror(errno);
  return false;
}

bool isWithin(const std::string &path, const std::string &dir) {
  return dir == "/" || path == dir ||
         path.compare(0, dir.size() + 1, dir + "/") == 0;
}

bool resolve(const std::string &path, std::string &resolved) {
  char *result = realpath(path.c_str(), nullptr);

  if (!result)
    return false;

  resolved = result;
  free(result);
  return true;
}

bool writeText(const char *path, const std::string &text) {
  const int fd = open(path, O_WRONLY | O_CLOEXEC);

  if (fd < 0)
    return false;

  const bool ok = write(fd, text.data(), text.size()) ==
                  static_cast<ssize_t>(text.size());
  const int saved = errno;
  close(fd);
  errno = saved;
  return ok;
}

bool makeParents(const std::string &path) {
  for (size_t at = path.find('/', 1); at != std::string::npos;
       at = path.find('/', at + 1)) {
    if (mkdir(path.substr(0, at).c_str(), 0755) != 0 && errno != EEXIST)
      return false;
  }

  return true;
}

// Makes a path of the old root visible at the same place of the new one.
bool bindPath(const std::string &path, bool writable, bool device) {
  const std::string source = OldRoot + path;
  const std::string target = NewRoot + path;
  struct stat info;

  if (stat(source.c_str(), &info) != 0 || !makeParents(target))
    return false;

  if (S_ISDIR(info.st_mode)) {
    if (mkdir(target.c_str(), 0755) != 0 && errno != EEXIST)
      return false;
  } else {
    const int fd =
        open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);

    if (fd < 0 && errno != EEXIST)
      return false;

    if (fd >= 0)
      close(fd);
  }

  if (mount(source.c_str(), target.c_str(), nullptr, MS_BIND | MS_REC,
            nullptr) != 0)
    return false;

  MountAttributes attributes = {AttributeNoSetUID, 0, 0, 0};

  if (!writable)
    attributes.set |= AttributeReadOnly;

  if (!device)
    attributes.set |= AttributeNoDevices;

  // Also for the file systems below the directory.
  return syscall(SYS_NUMBER_MOUNT_SETATTR, AT_FDCWD, target.c_str(), Recursive,
                 &attributes, sizeof(attributes)) == 0;
}

bool addSystemPath(const std::string &path) {
  const std::string source = OldRoot + path;
  struct stat info;

  if (lstat(source.c_str(), &info) != 0)
    return errno == ENOENT || errno == ENOTDIR;

  if (!S_ISLNK(info.st_mode))
    return bindPath(path, /*writable=*/false, /*device=*/false);

  // /bin is a link to /usr/bin on many systems.
  char link[PATH_MAX];
  const ssize_t size = readlink(source.c_str(), link, sizeof(link) - 1);

  if (size < 0)
    return false;

  link[size] = '\0';
  const std::string target = NewRoot + path;
  return makeParents(target) && symlink(link, target.c_str()) == 0;
}

bool mountTemporary(const std::string &path, const char *options) {
  return (mkdir(path.c_str(), 0755) == 0 || errno == EEXIST) &&
         mount("tmpfs", path.c_str(), "tmpfs", MS_NOSUID | MS_NODEV,
               options) == 0;
}

bool makeRoot(const std::vector<Mount> &mounts, std::string &error) {
  // Nothing that is mounted here may reach the namespace outside.
  if (mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0 ||
      mount("tmpfs", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV, "mode=755") != 0)
    return fail(error, "cannot mount file systems in a user namespace");

  if (mkdir("/tmp/old", 0755) != 0 || mkdir("/tmp/new", 0755) != 0 ||
      chdir("/tmp") != 0 || syscall(SYS_pivot_root, ".", "old") != 0 ||
      chdir("/") != 0 || !mountTemporary(NewRoot, "mode=755"))
    return fail(error, "cannot make a new root directory");

  for (const char *path : SystemPaths) {
    if (!addSystemPath(path))
      return fail(error, std::string("cannot make ") + path + " visible");
  }

  for (const char *path : Devices) {
    if (!bindPath(path, /*writable=*/true, /*device=*/true))
      return fail(error, std::string("cannot make ") + path + " visible");
  }

  if (symlink("/proc/self/fd", "/new/dev/fd") != 0 ||
      !mountTemporary("/new/dev/shm", "mode=1777") ||
      !mountTemporary("/new/tmp", "mode=1777"))
    return fail(error, "cannot make temporary directories");

  // Only the processes of the new PID namespace.
  if (mkdir("/new/proc", 0755) != 0 ||
      mount("proc", "/new/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC,
            nullptr) != 0)
    return fail(error, "cannot mount /proc");

  for (const Mount &entry : mounts) {
    if (!bindPath(entry.path, entry.writable, /*device=*/false))
      return fail(error, "cannot make " + entry.path + " visible");
  }

  if (umount2(OldRoot, MNT_DETACH) != 0 || chdir(NewRoot) != 0 ||
      syscall(SYS_pivot_root, ".", ".") != 0 ||
      umount2(".", MNT_DETACH) != 0 || chdir("/") != 0 ||
      mount(nullptr, "/", nullptr,
            MS_REMOUNT | MS_BIND | MS_RDONLY | MS_NOSUID | MS_NODEV,
            nullptr) != 0)
    return fail(error, "cannot enter the new root directory");

  return true;
}

bool dropCapabilities() {
  for (int capability = 0; capability < 64; ++capability) {
    // EINVAL: the kernel does not know it.
    if (prctl(PR_CAPBSET_DROP, capability, 0, 0, 0) != 0 && errno != EINVAL)
      return false;
  }

  __user_cap_header_struct header;
  __user_cap_data_struct data[2];
  memset(&header, 0, sizeof(header));
  memset(data, 0, sizeof(data));
  header.version = _LINUX_CAPABILITY_VERSION_3;
  return syscall(SYS_capset, &header, data) == 0;
}

class Filter {
public:
  void add(unsigned code, uint32_t value, unsigned ifTrue = 0,
           unsigned ifFalse = 0) {
    sock_filter instruction;
    instruction.code = static_cast<uint16_t>(code);
    instruction.jt = static_cast<uint8_t>(ifTrue);
    instruction.jf = static_cast<uint8_t>(ifFalse);
    instruction.k = value;
    program.push_back(instruction);
  }

  void load(size_t offset) {
    add(BPF_LD | BPF_W | BPF_ABS, static_cast<uint32_t>(offset));
  }

  void loadNumber() { load(offsetof(seccomp_data, nr)); }

  // The low half of an argument, on a little-endian machine.
  void loadArgument(unsigned index) {
    load(offsetof(seccomp_data, args) + index * sizeof(uint64_t));
  }

  void finish(uint32_t action) { add(BPF_RET | BPF_K, action); }

  void deny(long number, int code) {
    add(BPF_JMP | BPF_JEQ | BPF_K, static_cast<uint32_t>(number), 0, 1);
    finish(SECCOMP_RET_ERRNO | static_cast<uint32_t>(code));
  }

  void denyRange(long first, long last, int code) {
    add(BPF_JMP | BPF_JGE | BPF_K, static_cast<uint32_t>(first), 0, 2);
    add(BPF_JMP | BPF_JGT | BPF_K, static_cast<uint32_t>(last), 1, 0);
    finish(SECCOMP_RET_ERRNO | static_cast<uint32_t>(code));
  }

  bool install() {
    sock_fprog filter;
    filter.len = static_cast<unsigned short>(program.size());
    filter.filter = program.data();
    return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &filter, 0, 0) == 0;
  }

private:
  std::vector<sock_filter> program;
};

// What the namespaces do not cover: AF_VSOCK (the host of a virtual machine),
// the key rings of the user, and parts of the kernel that no build needs.
bool installFilter() {
#ifdef __x86_64__
  const uint32_t architecture = AUDIT_ARCH_X86_64;
#else
  const uint32_t architecture = AUDIT_ARCH_AARCH64;
#endif
  const long denied[] = {
      SYS_unshare,         SYS_setns,          SYS_mount,
      SYS_umount2,         SYS_pivot_root,     SYS_chroot,
      SYS_add_key,         SYS_request_key,    SYS_keyctl,
      SYS_bpf,             SYS_perf_event_open, SYS_ptrace,
      SYS_process_vm_readv, SYS_process_vm_writev, SYS_userfaultfd,
      SYS_name_to_handle_at, SYS_open_by_handle_at,
      SYS_NUMBER_PIDFD_SEND_SIGNAL, SYS_NUMBER_MOUNT_SETATTR};
  Filter filter;
  filter.load(offsetof(seccomp_data, arch));
  filter.add(BPF_JMP | BPF_JEQ | BPF_K, architecture, 1, 0);
  filter.finish(SECCOMP_RET_KILL);
  filter.loadNumber();
#ifdef __x86_64__
  // The system calls of x32 have this bit and the same architecture.
  filter.add(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1);
  filter.finish(SECCOMP_RET_KILL);
#endif

  for (long number : denied)
    filter.deny(number, EPERM);

  // The arguments of clone3() are in memory, where a filter cannot see them.
  // The C libraries use clone() without it.
  filter.deny(SYS_NUMBER_CLONE3, ENOSYS);
  filter.denyRange(SYS_NUMBER_IO_URING_SETUP, SYS_NUMBER_IO_URING_REGISTER,
                   ENOSYS);
  filter.denyRange(SYS_NUMBER_OPEN_TREE, SYS_NUMBER_FSPICK, EPERM);

  // No user namespace, in which it would have capabilities again.
  filter.add(BPF_JMP | BPF_JEQ | BPF_K, SYS_clone, 0, 4);
  filter.loadArgument(0);
  filter.add(BPF_JMP | BPF_JSET | BPF_K, CLONE_NEWUSER, 0, 1);
  filter.finish(SECCOMP_RET_ERRNO | EPERM);
  filter.loadNumber();

  // Input for the terminal of the user.
  filter.add(BPF_JMP | BPF_JEQ | BPF_K, SYS_ioctl, 0, 5);
  filter.loadArgument(1);
  filter.add(BPF_JMP | BPF_JEQ | BPF_K, TIOCSTI, 1, 0);
  filter.add(BPF_JMP | BPF_JEQ | BPF_K, TIOCLINUX, 0, 1);
  filter.finish(SECCOMP_RET_ERRNO | EPERM);
  filter.loadNumber();

  filter.add(BPF_JMP | BPF_JEQ | BPF_K, SYS_socket, 0, 5);
  filter.loadArgument(0);
  filter.add(BPF_JMP | BPF_JEQ | BPF_K, AF_UNIX, 3, 0);
  filter.add(BPF_JMP | BPF_JEQ | BPF_K, AF_INET, 2, 0);
  filter.add(BPF_JMP | BPF_JEQ | BPF_K, AF_INET6, 1, 0);
  filter.finish(SECCOMP_RET_ERRNO | EAFNOSUPPORT);
  filter.finish(SECCOMP_RET_ALLOW);
  return filter.install();
}

// Closes everything but 0, 1, 2 and the given descriptors.
bool closeDescriptors(int keep, int keepToo) {
  DIR *dir = opendir("/proc/self/fd");

  if (!dir)
    return false;

  std::vector<int> descriptors;

  while (const dirent *entry = readdir(dir)) {
    const int fd = atoi(entry->d_name);

    if (fd > STDERR_FILENO && fd != keep && fd != keepToo && fd != dirfd(dir))
      descriptors.push_back(fd);
  }

  closedir(dir);

  for (int fd : descriptors)
    close(fd);

  return true;
}

// The program itself. Returns only with an error.
bool execProgram(const std::vector<std::string> &args, const Sandbox &sandbox,
                 int reportFD, std::string &error) {
  std::vector<char *> argv;
  std::vector<char *> environment;

  for (const std::string &arg : args)
    argv.push_back(const_cast<char *>(arg.c_str()));

  for (const std::string &entry : sandbox.environment)
    environment.push_back(const_cast<char *>(entry.c_str()));

  argv.push_back(nullptr);
  environment.push_back(nullptr);
  const int devNull = open("/dev/null", O_RDONLY | O_CLOEXEC);

  if (devNull < 0 || dup2(devNull, STDIN_FILENO) < 0 ||
      !closeDescriptors(sandbox.descriptor, reportFD))
    return fail(error, "cannot set up the descriptors");

  if (chdir(sandbox.dir.empty() ? "/tmp" : sandbox.dir.c_str()) != 0)
    return fail(error, "cannot enter " + sandbox.dir);

  const rlimit noCore = {0, 0};
  setrlimit(RLIMIT_CORE, &noCore);

  if (setsid() < 0 || !installFilter())
    return fail(error, "cannot install a seccomp filter");

  execve(argv[0], argv.data(), environment.data());
  return fail(error, "cannot run " + args[0]);
}

// Process 1 of the PID namespace. When it ends, the kernel ends the other
// processes of the namespace.
int runInit(const std::vector<std::string> &args, const Sandbox &sandbox,
            const std::vector<Mount> &mounts, int reportFD,
            std::string &error) {
  // Not dumpable: the program must not read the environment and the memory of
  // this process, which are those of the caller.
  if (prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0) != 0 ||
      !makeRoot(mounts, error)) {
    if (error.empty())
      fail(error, "prctl");
    return -1;
  }

  if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || !dropCapabilities() ||
      prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) != 0) {
    fail(error, "cannot drop the capabilities");
    return -1;
  }

  const pid_t pid = fork();

  if (pid < 0) {
    fail(error, "cannot start a process");
    return -1;
  }

  if (pid == 0) {
    // Otherwise /proc/self belongs to root, and it could not list its
    // descriptors. Its parent stays protected.
    prctl(PR_SET_DUMPABLE, 1, 0, 0, 0);
    execProgram(args, sandbox, reportFD, error);
    return -1;
  }

  close(reportFD);
  int status = 0;

  for (;;) {
    const pid_t ended = wait(&status);

    if (ended == pid)
      break;

    if (ended < 0 && errno != EINTR)
      return 127;
  }

  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

bool getMounts(const Sandbox &sandbox, std::vector<Mount> &mounts,
               std::string &error) {
  for (int i = 0; i < 2; ++i) {
    for (const std::string &path : i ? sandbox.writable : sandbox.readOnly) {
      Mount entry = {std::string(), i == 1};

      if (path.empty() || path[0] != '/' || !resolve(path, entry.path))
        return fail(error, "cannot find '" + path + "'");

      mounts.push_back(entry);
    }
  }

  // A directory before what is in it.
  std::stable_sort(mounts.begin(), mounts.end(),
                   [](const Mount &a, const Mount &b) {
                     return a.path.size() < b.path.size();
                   });

  std::vector<std::string> visible(std::begin(SystemPaths),
                                   std::end(SystemPaths));

  for (const Mount &entry : mounts)
    visible.push_back(entry.path);

  for (const std::string &path : sandbox.hidden) {
    std::string hidden;

    if (path.empty() || !resolve(path, hidden))
      continue;

    for (const std::string &entry : visible) {
      if (isWithin(hidden, entry)) {
        error = entry + (hidden == entry ? " is" : " contains") +
                " a directory that must stay hidden (" + hidden + ")";
        return false;
      }
    }
  }

  return true;
}

// In a child of the caller. Returns the exit code, or -1 with a message.
int runNamespaces(const std::vector<std::string> &args, const Sandbox &sandbox,
                  const std::vector<Mount> &mounts, int reportFD,
                  std::string &error) {
  const std::string uid = std::to_string(geteuid());
  const std::string gid = std::to_string(getegid());

  if (unshare(CLONE_NEWUSER | CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWNET |
              CLONE_NEWIPC | CLONE_NEWUTS) != 0) {
    fail(error, "cannot create user namespaces");
    return -1;
  }

  // The kernel wants "deny" before a user without privileges maps a group.
  if (!writeText("/proc/self/setgroups", "deny") ||
      !writeText("/proc/self/uid_map", uid + " " + uid + " 1") ||
      !writeText("/proc/self/gid_map", gid + " " + gid + " 1")) {
    fail(error, "cannot set up a user namespace");
    return -1;
  }

  const pid_t pid = fork();

  if (pid < 0) {
    fail(error, "cannot start a process");
    return -1;
  }

  if (pid == 0) {
    const int code = runInit(args, sandbox, mounts, reportFD, error);

    if (code >= 0)
      _exit(code);

    ssize_t ignored = write(reportFD, error.data(), error.size());
    (void)ignored;
    _exit(127);
  }

  close(reportFD);
  int status = 0;

  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR)
      return 127;
  }

  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

} // unnamed namespace

bool runInSandbox(const std::vector<std::string> &args, const Sandbox &sandbox,
                  int &exitCode, std::string &error) {
  exitCode = -1;
  error.clear();
  std::vector<Mount> mounts;

  if (args.empty() || args[0].empty() || args[0][0] != '/') {
    error = "no absolute path of a program";
    return false;
  }

  if (!getMounts(sandbox, mounts, error))
    return false;

  int reportFDs[2];

  if (pipe2(reportFDs, O_CLOEXEC) != 0)
    return fail(error, "cannot create a pipe");

  const pid_t pid = fork();

  if (pid < 0) {
    fail(error, "cannot start a process");
    close(reportFDs[0]);
    close(reportFDs[1]);
    return false;
  }

  if (pid == 0) {
    close(reportFDs[0]);
    prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0);
    const int code =
        runNamespaces(args, sandbox, mounts, reportFDs[1], error);

    if (code >= 0)
      _exit(code);

    ssize_t ignored = write(reportFDs[1], error.data(), error.size());
    (void)ignored;
    _exit(127);
  }

  close(reportFDs[1]);
  char buffer[1024];
  ssize_t count;

  while ((count = read(reportFDs[0], buffer, sizeof(buffer))) != 0) {
    if (count > 0)
      error.append(buffer, static_cast<size_t>(count));
    else if (errno != EINTR)
      break;
  }

  close(reportFDs[0]);
  int status = 0;

  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR)
      return fail(error, "cannot wait for " + args[0]);
  }

  if (!error.empty())
    return false;

  exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
  return true;
}

bool isSandboxAvailable(std::string &error) {
  int exitCode = 0;

  if (!runInSandbox({"/bin/sh", "-c", "exit 3"}, Sandbox(), exitCode, error))
    return false;

  if (exitCode != 3)
    error = "a program in it does not run";

  return exitCode == 3;
}

} // namespace platform

#else

namespace platform {

bool runInSandbox(const std::vector<std::string> &, const Sandbox &,
                  int &exitCode, std::string &error) {
  exitCode = -1;
  error = "this system has no sandbox that these tools support";
  return false;
}

bool isSandboxAvailable(std::string &error) {
  int exitCode = 0;
  return runInSandbox({}, Sandbox(), exitCode, error);
}

} // namespace platform

#endif
