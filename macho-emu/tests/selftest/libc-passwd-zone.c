// getpwuid, getpwnam and their _r variants (the entry of root and of the current user, an unknown name, a buffer that
// is too small), and malloc zones created by the program (SQLite's allocator). The exit code is the number of the
// first failed check.
#include <errno.h>
#include <malloc/malloc.h>
#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(n, c) do { if (!(c)) return n; } while (0)

int main(void) {
  struct passwd* r = getpwuid(0);
  struct passwd pw, *out;
  char buf[1024];

  CHECK(1, r && !strcmp(r->pw_name, "root") && r->pw_uid == 0 && r->pw_gid == 0);
  CHECK(2, r->pw_dir && r->pw_dir[0] == '/' && r->pw_shell && r->pw_gecos && r->pw_class);
  r = getpwnam("root");
  CHECK(3, r && r->pw_uid == 0);
  r = getpwuid(getuid());
  CHECK(4, r && r->pw_uid == getuid());
  char name[256];
  strncpy(name, r->pw_name, sizeof name - 1);
  name[sizeof name - 1] = 0;
  r = getpwnam(name);
  CHECK(5, r && r->pw_uid == getuid());

  CHECK(6, getpwuid_r(0, &pw, buf, sizeof buf, &out) == 0 && out == &pw && !strcmp(pw.pw_name, "root"));
  CHECK(7, getpwnam_r("root", &pw, buf, sizeof buf, &out) == 0 && out == &pw && pw.pw_uid == 0);
  CHECK(8, getpwnam_r("no-such-user-xyz", &pw, buf, sizeof buf, &out) == 0 && out == NULL);
  CHECK(9, getpwnam("no-such-user-xyz") == NULL);
  CHECK(10, getpwnam_r("root", &pw, buf, 4, &out) == ERANGE);

  malloc_zone_t* z = malloc_create_zone(4096, 0);
  CHECK(11, z != NULL);
  malloc_set_zone_name(z, "test zone");
  void* p = malloc_zone_malloc(z, 100);
  CHECK(12, p && malloc_size(p) >= 100);
  p = malloc_zone_realloc(z, p, 1000);
  CHECK(13, p && malloc_size(p) >= 1000);
  malloc_zone_free(z, p);
  void* q = z->malloc(z, 64);
  CHECK(14, q && z->size(z, q) >= 64);
  z->free(z, q);
  malloc_zone_t* d = malloc_default_zone();
  q = d->malloc(d, 64);
  CHECK(15, q && d->size(d, q) >= 64);
  d->free(d, q);
  malloc_destroy_zone(z);
  return 0;
}
