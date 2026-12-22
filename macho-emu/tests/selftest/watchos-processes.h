// The headers of watchOS mark the functions that start processes as unavailable, but the C library has them. Include
// this file after the headers of the system.
#include <TargetConditionals.h>
#if TARGET_OS_WATCH
#include <spawn.h>
#include <sys/types.h>

pid_t test_fork(void) __asm__("_fork");
pid_t test_vfork(void) __asm__("_vfork") __attribute__((returns_twice));
int test_execve(const char*, char* const*, char* const*) __asm__("_execve");
int test_execv(const char*, char* const*) __asm__("_execv");
int test_execl(const char*, const char*, ...) __asm__("_execl");
int test_posix_spawn(pid_t*, const char*, const posix_spawn_file_actions_t*, const posix_spawnattr_t*, char* const*,
                     char* const*) __asm__("_posix_spawn");
int test_posix_spawnp(pid_t*, const char*, const posix_spawn_file_actions_t*, const posix_spawnattr_t*, char* const*,
                      char* const*) __asm__("_posix_spawnp");
int test_spawn_actions_init(posix_spawn_file_actions_t*) __asm__("_posix_spawn_file_actions_init");
int test_spawn_actions_destroy(posix_spawn_file_actions_t*) __asm__("_posix_spawn_file_actions_destroy");
int test_spawn_actions_close(posix_spawn_file_actions_t*, int) __asm__("_posix_spawn_file_actions_addclose");
int test_spawn_actions_dup2(posix_spawn_file_actions_t*, int, int) __asm__("_posix_spawn_file_actions_adddup2");
int test_spawn_actions_inherit(posix_spawn_file_actions_t*, int) __asm__("_posix_spawn_file_actions_addinherit_np");
int test_spawnattr_init(posix_spawnattr_t*) __asm__("_posix_spawnattr_init");
int test_spawnattr_destroy(posix_spawnattr_t*) __asm__("_posix_spawnattr_destroy");
int test_spawnattr_setflags(posix_spawnattr_t*, short) __asm__("_posix_spawnattr_setflags");

#define fork test_fork
#define vfork test_vfork
#define execve test_execve
#define execv test_execv
#define execl test_execl
#define posix_spawn test_posix_spawn
#define posix_spawnp test_posix_spawnp
#define posix_spawn_file_actions_init test_spawn_actions_init
#define posix_spawn_file_actions_destroy test_spawn_actions_destroy
#define posix_spawn_file_actions_addclose test_spawn_actions_close
#define posix_spawn_file_actions_adddup2 test_spawn_actions_dup2
#define posix_spawn_file_actions_addinherit_np test_spawn_actions_inherit
#define posix_spawnattr_destroy test_spawnattr_destroy
#define posix_spawnattr_init test_spawnattr_init
#define posix_spawnattr_setflags test_spawnattr_setflags
#endif
