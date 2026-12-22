// The headers of watchOS mark the functions that start processes as unavailable, but the C library has them. Include
// this file after the headers of the system.
#include <TargetConditionals.h>
#if TARGET_OS_WATCH
#include <spawn.h>
#include <sys/types.h>

pid_t test_fork(void) __asm__("_fork");
pid_t test_vfork(void) __asm__("_vfork") __attribute__((returns_twice));
int test_execve(const char*, char* const*, char* const*) __asm__("_execve");
int test_execl(const char*, const char*, ...) __asm__("_execl");
int test_posix_spawn(pid_t*, const char*, const posix_spawn_file_actions_t*, const posix_spawnattr_t*, char* const*,
                     char* const*) __asm__("_posix_spawn");
int test_spawn_actions_init(posix_spawn_file_actions_t*) __asm__("_posix_spawn_file_actions_init");

#define fork test_fork
#define vfork test_vfork
#define execve test_execve
#define execl test_execl
#define posix_spawn test_posix_spawn
#define posix_spawn_file_actions_init test_spawn_actions_init
#endif
