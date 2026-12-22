// dlopen_preflight: true for what dlopen could load, without running initializers or keeping anything loaded. The
// directory of the dylibs is that of the program. The exit code is the number of the first check that fails.
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(int argc, char** argv) {
  char path[1024], *slash;
  uint32_t size = sizeof path, images;

  strlcpy(path, argv[0], sizeof path);
  slash = strrchr(path, '/');
  CHECK(slash && (size_t)(slash - path) < sizeof path - 64);
  images = _dyld_image_count();
  strcpy(slash + 1, "libpreflight.dylib");
  CHECK(dlopen_preflight(path));
  CHECK(_dyld_image_count() == images);
  CHECK(!dlopen_preflight("/nonexistent/lib.dylib"));
  CHECK(dlerror() != 0);
  CHECK(!dlopen_preflight(argv[0] + strlen(argv[0]))); // ""
  strcpy(slash + 1, "libpreflight-broken.dylib");  // its dependency does not exist
  CHECK(!dlopen_preflight(path));
  CHECK(_dyld_image_count() == images);
  CHECK(dlopen_preflight("/usr/lib/libSystem.B.dylib"));
  // Now the initializer runs, once.
  strcpy(slash + 1, "libpreflight.dylib");
  CHECK(!getenv("PREFLIGHT_RAN"));
  void* h = dlopen(path, RTLD_NOW);
  CHECK(h && getenv("PREFLIGHT_RAN"));
  CHECK(dlopen_preflight(path));
  CHECK(_dyld_image_count() == images + 1);
  CHECK(dlclose(h) == 0);
  return 0;
}
