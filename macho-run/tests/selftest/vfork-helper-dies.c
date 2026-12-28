// The child of vfork maps memory after a byte from the standard input. selftest.sh ends the helper of the parent before.
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

int main(void) {
  char c;
  int st;
  pid_t pid = vfork();
  if (pid == 0) {
    write(1, "ready\n", 6);
    read(0, &c, 1);
    _exit(mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0) == MAP_FAILED);
  }
  return waitpid(pid, &st, 0) != pid || st;
}
