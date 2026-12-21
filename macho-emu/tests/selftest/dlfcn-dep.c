/* A dependency of dlfcn-plugin.c (@rpath/libdldep.dylib): its initializer runs before the plugin's. */
static volatile int ready; /* volatile: else Clang runs the initializer at compile time */
__attribute__((constructor)) static void init(void) { ready = ready + 1; }
int dep_ready(void) { return ready; }
int dep_value(void) { return 17; }
