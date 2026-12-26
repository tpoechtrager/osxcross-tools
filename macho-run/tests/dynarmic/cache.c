// The program and the plugin of cache.sh. Each argument is a part that runs code of its own and prints a number that
// depends on it.
#include <dlfcn.h>
#include <libgen.h>
#include <libkern/OSCacheControl.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

// 58 functions with a loop and branches, each with constants of its own.
#define F(n)                                                                                                           \
  __attribute__((noinline)) static uint64_t PASTE(PREFIX, n)(uint64_t v) {                                             \
    for (int i = 0; i < 40; i++) {                                                                                     \
      v = v * (2 * (n) + SEED) + (v >> 7);                                                                             \
      if (v % 3 == (n) % 3) {                                                                                          \
        v ^= (uint64_t)(n) << (v % 32);                                                                                \
      } else if (v & 64) {                                                                                             \
        v += (uint64_t)sqrt((double)(v % 1000 + (n)));                                                                 \
      }                                                                                                                \
    }                                                                                                                  \
    return v;                                                                                                          \
  }
#define PASTE2(a, b) a##b
#define PASTE(a, b) PASTE2(a, b)
#define ALL(X)                                                                                                         \
  X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15) X(16) X(17) X(18) X(19) X(20)       \
  X(21) X(22) X(23) X(24) X(25) X(26) X(27) X(28) X(29) X(30) X(31) X(32) X(33) X(34) X(35) X(36) X(37) X(38) X(39)    \
  X(40) X(41) X(42) X(43) X(44) X(45) X(46) X(47) X(48) X(49) X(50) X(51) X(52) X(53) X(54) X(55) X(56) X(57) X(58)

#ifdef PLUGIN
#define PREFIX plugin
#define SEED (100 + PLUGIN)
ALL(F)
#define CALL(n) v = PASTE(PREFIX, n)(v);

uint64_t plugin(uint64_t v) {
  for (int i = 0; i < 30; i++) {
    ALL(CALL)
  }
  return v + PLUGIN;
}
#else

#ifdef CHANGED
#define SEED 5
#else
#define SEED 3
#endif
#define PREFIX work
ALL(F)
#undef PREFIX
#define PREFIX other
ALL(F)
#undef PREFIX
#define CALL_WORK(n) v = work##n(v);
#define CALL_OTHER(n) v = other##n(v + 1);

static uint64_t work(uint64_t v) {
  for (int i = 0; i < 30; i++) {
    ALL(CALL_WORK)
  }
  return v;
}

static uint64_t other(uint64_t v) {
  for (int i = 0; i < 30; i++) {
    ALL(CALL_OTHER)
  }
  return v;
}

static void* thread(void* arg) {
  return (void*)(uintptr_t)work((uintptr_t)arg);
}

typedef uint32_t (*Function)(void);

// Code in new memory, also where the plugin is in other runs.
static uint64_t jit(void) {
  uint64_t sum = 0;
  char* p = NULL;

  for (int i = 0; i < 40; i++) {
    uint32_t* c = mmap(p, 1 << 20, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_ANON | MAP_PRIVATE | MAP_JIT, -1, 0);

    for (int k = 0; k < 2000; k += 2) {
      c[k] = 0x52800000 | (uint32_t)((k * 7 + i) & 0xffff) << 5; // mov w0, #n
      c[k + 1] = 0xd65f03c0;                                      // ret
    }
    sys_icache_invalidate(c, 8000);
    for (int k = 0; k < 2000; k += 2) {
      for (int j = 0; j < 20; j++) {
        sum = sum * 3 + ((Function)(void*)&c[k])();
      }
    }
    p = (char*)c + (1 << 20);
  }
  return sum;
}

// In a segment of its own, because it cannot run while it is changed.
__attribute__((noinline, section("__PATCH,__text,regular,pure_instructions"))) static uint32_t constant(void) {
  __asm__ volatile("" ::: "memory");
  return 1111;
}

// Changes an instruction of the program itself.
static uint64_t patch(void) {
  uint64_t sum = 0;
  uint32_t (*volatile call)(void) = constant;
  uint32_t* code = (uint32_t*)(void*)constant;

  for (int i = 0; i < 100; i++) {
    sum += call();
  }
  if (mprotect((void*)((uintptr_t)code & ~16383ull), 16384, PROT_READ | PROT_WRITE)) {
    return 1;
  }
  for (int i = 0; i < 8; i++) {
    if (code[i] == (0x52800000 | 1111 << 5)) {
      code[i] = 0x52800000 | 2222 << 5;
    }
  }
  mprotect((void*)((uintptr_t)code & ~16383ull), 16384, PROT_READ | PROT_EXEC);
  sys_icache_invalidate(code, 32);
  for (int i = 0; i < 100; i++) {
    sum += call();
  }
  return sum; // 333300
}

int main(int argc, char** argv) {
  for (int i = 1; i < argc; i++) {
    uint64_t v = 0;
    char path[2048];

    if (!strcmp(argv[i], "work")) {
      pthread_t t[4];

      v = work(1);
      for (int k = 0; k < 4; k++) {
        pthread_create(&t[k], NULL, thread, (void*)(uintptr_t)k);
      }
      for (int k = 0; k < 4; k++) {
        void* r;
        pthread_join(t[k], &r);
        v += (uintptr_t)r;
      }
    } else if (!strcmp(argv[i], "other")) {
      v = other(2);
      for (int k = 0; k < 200; k++) {
        snprintf(path, sizeof path, "%.3f %-20s %a", sin(k), "x", cos(k));
        v = v * 31 + strlen(path) + (uint64_t)atof(path);
      }
    } else if (!strcmp(argv[i], "plugin")) {
      char dir[1024];

      snprintf(dir, sizeof dir, "%s", argv[0]);
      snprintf(path, sizeof path, "%s/plugin.dylib", dirname(dir));
      void* h = dlopen(path, RTLD_NOW);
      uint64_t (*f)(uint64_t) = h ? (uint64_t(*)(uint64_t))dlsym(h, "plugin") : NULL;
      if (!f) {
        puts(dlerror());
        return 1;
      }
      v = f(3);
    } else if (!strcmp(argv[i], "jit")) {
      v = jit();
    } else if (!strcmp(argv[i], "patch")) {
      v = patch();
    } else if (!strcmp(argv[i], "fork")) {
      int status = 0;
      const pid_t pid = fork();

      if (!pid) {
        printf("child: %llu\n", (unsigned long long)other(work(5)));
        exit(0);
      }
      waitpid(pid, &status, 0);
      v = (uint64_t)status;
    } else if (!strcmp(argv[i], "exec")) {
      char* args[] = {argv[0], "work", NULL};

      printf("exec\n");
      fflush(stdout);
      work(6);
      execv(argv[0], args);
    }
    printf("%s: %llu\n", argv[i], (unsigned long long)v);
  }
  return 0;
}
#endif
