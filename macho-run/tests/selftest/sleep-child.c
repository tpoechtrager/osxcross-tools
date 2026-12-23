/* The parent polls for the end of a child between short sleeps, 10 s at most. The child computes for 0.3 s: with the
   virtual clock (Unicorn, green threads) the sleeps must not skip that time. */
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <TargetConditionals.h>

#if TARGET_OS_WATCH /* the watchOS SDK marks posix_spawn unavailable; the C library of the emulator has it */
extern int watch_posix_spawn(pid_t*, const char*, const posix_spawn_file_actions_t*, const posix_spawnattr_t*,
                             char* const[], char* const[]) __asm__("_posix_spawn");
#define posix_spawn watch_posix_spawn
#endif

extern char** environ;

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "child")) {
    while (clock() < 3 * CLOCKS_PER_SEC / 10)
      ;
    return 7;
  }

  char* args[] = {argv[0], "child", 0};
  pid_t pid;
  int st = 0;

  if (posix_spawn(&pid, argv[0], 0, 0, args, environ) != 0)
    return 1;

  for (int i = 0; i < 1000; i++) {
    if (waitpid(pid, &st, WNOHANG) == pid) {
      puts("reaped");
      return WIFEXITED(st) && WEXITSTATUS(st) == 7 ? 0 : 2;
    }

    usleep(10000);
  }

  puts("the child still runs after 10 s");
  return 3;
}
