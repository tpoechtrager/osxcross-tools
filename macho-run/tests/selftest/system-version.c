/* /System/Library/CoreServices/SystemVersion.plist, which the loader provides to macOS programs: it has the version of
   kern.osproductversion, is read-only and works with every way of reading a file, also in a child process. Other
   platforms have no such file from the loader. /System/Library/Frameworks exists as well. */
#include <TargetConditionals.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/wait.h>
#include <unistd.h>

#define PATH "/System/Library/CoreServices/SystemVersion.plist"

#define CHECK(c)                                                              \
  do {                                                                        \
    if (!(c)) {                                                               \
      printf("system-version: line %d: %s (errno %d)\n", __LINE__, #c, errno); \
      return 1;                                                               \
    }                                                                         \
  } while (0)

#if TARGET_OS_OSX && !TARGET_OS_MACCATALYST
/* The string of KEY is VALUE. */
static int has(const char* text, const char* key, const char* value) {
  char want[128];

  snprintf(want, sizeof want, "<key>%s</key>\n\t<string>%s</string>", key, value);
  return strstr(text, want) != NULL;
}

static int check(const char* self) {
  char version[32], build[32], text[2048], other[2048], resolved[1024];
  size_t size = sizeof version;
  struct stat st, st2;

  CHECK(!sysctlbyname("kern.osproductversion", version, &size, NULL, 0));
  size = sizeof build;
  CHECK(!sysctlbyname("kern.osversion", build, &size, NULL, 0));

  CHECK(!stat(PATH, &st) && S_ISREG(st.st_mode) && (st.st_mode & 0777) == 0444);
  CHECK(st.st_uid == 0 && st.st_gid == 0 && st.st_nlink == 1 && st.st_size > 100 && st.st_size < (off_t)sizeof text);
  CHECK(!lstat(PATH, &st2) && st2.st_ino == st.st_ino && st2.st_mode == st.st_mode);

  int fd = open(PATH, O_RDONLY);
  CHECK(fd >= 0);
  CHECK(!fstat(fd, &st2) && st2.st_ino == st.st_ino && st2.st_dev == st.st_dev && st2.st_mode == st.st_mode &&
        st2.st_uid == 0 && st2.st_size == st.st_size);
  memset(text, 0, sizeof text);
  CHECK(read(fd, text, sizeof text - 1) == st.st_size);
  CHECK(has(text, "ProductName", "macOS") && has(text, "ProductVersion", version) &&
        has(text, "ProductUserVisibleVersion", version) && has(text, "ProductBuildVersion", build));
  CHECK(lseek(fd, 0, SEEK_SET) == 0 && read(fd, other, 5) == 5 && !memcmp(other, "<?xml", 5));
  CHECK(lseek(fd, 0, SEEK_END) == st.st_size);
  CHECK(write(fd, "x", 1) == -1 && errno == EBADF);

  char* map = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
  CHECK(map != MAP_FAILED && !memcmp(map, text, (size_t)st.st_size));
  CHECK(!munmap(map, (size_t)st.st_size) && !close(fd));

  FILE* f = fopen(PATH, "r");
  CHECK(f && fread(other, 1, sizeof other, f) == (size_t)st.st_size && !memcmp(other, text, (size_t)st.st_size));
  fclose(f);

  /* other spellings of the path, and the directory-relative call */
  fd = openat(AT_FDCWD, "//System/./Library/CoreServices/../CoreServices//SystemVersion.plist", O_RDONLY);
  CHECK(fd >= 0 && !close(fd));
  CHECK(!fstatat(AT_FDCWD, PATH, &st2, 0) && st2.st_ino == st.st_ino);
  CHECK(open("/private" PATH, O_RDONLY) == -1 && errno == ENOENT);
  CHECK(open(PATH "/", O_RDONLY) == -1 && errno == ENOTDIR);
  CHECK(open(PATH, O_RDONLY | O_DIRECTORY) == -1 && errno == ENOTDIR);
  CHECK(realpath(PATH, resolved) && !strcmp(resolved, PATH));
  CHECK(readlink(PATH, resolved, sizeof resolved) == -1 && errno == EINVAL);

  /* the directory of the frameworks */
  CHECK(!stat("/System/Library/Frameworks/", &st2) && S_ISDIR(st2.st_mode) && !access("/System/Library/Frameworks", R_OK));
  CHECK(realpath("/System/Library/Frameworks", resolved) && !strcmp(resolved, "/System/Library/Frameworks"));
  CHECK(stat("/System/Library/Frameworks/None.framework", &st2) == -1 && errno == ENOENT);

  /* read-only */
  CHECK(!access(PATH, F_OK) && !access(PATH, R_OK) && !faccessat(AT_FDCWD, PATH, R_OK, 0));
  CHECK(access(PATH, W_OK) == -1 && errno == EPERM);
  CHECK(access(PATH, X_OK) == -1 && errno == EACCES);
  CHECK(open(PATH, O_WRONLY) == -1 && errno == EPERM);
  CHECK(open(PATH, O_RDWR) == -1 && errno == EPERM);
  CHECK(open(PATH, O_RDONLY | O_TRUNC) == -1 && errno == EPERM);
  CHECK(open(PATH, O_WRONLY | O_CREAT | O_EXCL, 0644) == -1 && errno == EEXIST);
  CHECK(!fopen(PATH, "w") && !fopen(PATH, "a"));
  CHECK(!stat(PATH, &st2) && st2.st_size == st.st_size);
  (void)self;
  return 0;
}
#endif

int main(int argc, char** argv) {
#if TARGET_OS_OSX && !TARGET_OS_MACCATALYST
  if (check(argv[0]))
    return 1;

  if (argc > 1 && !strcmp(argv[1], "child")) {
    puts("system-version ok");
    return 0;
  }

  char* child_argv[] = {argv[0], (char*)"child", NULL};
  char* child_env[] = {NULL};
  pid_t pid;
  int status;

  fflush(stdout);
  CHECK(!posix_spawn(&pid, argv[0], NULL, NULL, child_argv, child_env));
  CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && !WEXITSTATUS(status));
#else
  (void)argc;
  (void)argv;
  puts("system-version ok");
#endif
  return 0;
}
