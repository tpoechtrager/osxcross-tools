// fork followed by dup2, close, execve or _exit in the child, as Apple's ar (which starts ranlib) and otool (which starts
// otool-classic) use it. --native with real threads cannot copy the process: there the child runs on the stack of the
// parent until it calls execve or _exit, and the parent must find its registers, descriptors and memory as before.
// The harness passes one argument; the program starts itself without arguments as the child.
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int run_child(char** argv, char** envp, int mode, int* out) {
  int fds[2];
  if (pipe(fds)) return -1;
  // values that live in callee-saved registers across fork
  long a = 11, b = 22, c = 33, d = 44, e = 55, f = 66;
  pid_t pid = fork();
  if (pid < 0) return -2;
  if (pid == 0) {
    if (mode == 0) {  // output through a pipe, then another program
      dup2(fds[1], 1);
      close(fds[0]);
      close(fds[1]);
      char* args[] = {argv[0], 0};
      execve(argv[0], args, envp);
    } else if (mode == 1) {
      _exit(3);
    } else if (mode == 2) {  // a program that does not exist
      char* args[] = {"nonexistent", 0};
      execve("/nonexistent/program", args, envp);
      _exit(127);
    }
    _exit(99);
  }
  if (a != 11 || b != 22 || c != 33 || d != 44 || e != 55 || f != 66) return -3;
  close(fds[1]);
  char buf[64] = {0};
  ssize_t n = read(fds[0], buf, sizeof(buf) - 1);
  close(fds[0]);
  if (mode == 0 && (n <= 0 || strcmp(buf, "child\n"))) return -4;
  if (mode != 0 && n != 0) return -5;
  int status = 0;
  if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) return -6;
  *out = WEXITSTATUS(status);
  return 0;
}

int main(int argc, char** argv, char** envp) {
  if (argc == 1) {  // the program that the child starts
    write(1, "child\n", 6);
    return 0;
  }
  int st = -1;
  if (run_child(argv, envp, 0, &st) || st != 0) return 1;
  if (run_child(argv, envp, 1, &st) || st != 3) return 2;
  if (run_child(argv, envp, 2, &st) || st != 127) return 3;
  // the descriptors of the parent are as before: the standard output still works and 3 is not the pipe left over
  if (write(1, "parent ok\n", 10) != 10) return 4;
  int fd = open("/dev/null", O_RDONLY);
  if (fd < 3) return 5;
  close(fd);
  return 0;
}
