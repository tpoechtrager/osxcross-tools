#include "support/build-info.h"
#include <cstdio>
#include <string>
#include "cpu/cpu.h"
#if HAVE_UNICORN
#include "cpu/unicorn/unicorn-api.h"
#endif

void printVersion() {
  printf("macho-run %s (%sbuilt %s)\n",
         *BUILD_COMMIT ? std::string(BUILD_COMMIT, 0, 8).c_str()
                       : "unknown commit",
         BUILD_MODIFIED ? "modified; " : "", BUILD_DATE);

  if (*BUILD_COMMIT) {
    printf("https://github.com/tpoechtrager/osxcross-tools/commit/%s\n",
           BUILD_COMMIT);
  }

#if HAVE_UNICORN
  const std::string unicorn = unicornVersion();

  if (unicorn.empty())
    puts("Unicorn: none (libunicorn cannot be loaded)");
  else
    printf("Unicorn %s\n", unicorn.c_str());
#else
  puts("Unicorn: none (built without it)");
#endif

#if HAVE_DYNARMIC
  printf("dynarmic %.8s\n", dynarmicCommit().c_str());
#endif
}
