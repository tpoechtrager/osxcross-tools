// std::atomic of a struct that no atomic instruction holds: libc++ calls the __atomic_* functions for any size
// (libc/thread/atomic.c).
#include <atomic>
#include <pthread.h>
#include <stdio.h>

struct Fields {
  long f[5];
  bool consistent() const {
    for (long v : f)
      if (v != f[0])
        return false;
    return true;
  }
  static Fields of(long v) { return Fields{{v, v, v, v, v}}; }
};

static std::atomic<Fields> shared{Fields::of(0)};
static std::atomic<bool> torn{false};

static void* add(void*) {
  for (int i = 0; i < 2000; i++) {
    Fields seen = shared.load();
    do {
      if (!seen.consistent())
        torn = true;
    } while (!shared.compare_exchange_weak(seen, Fields::of(seen.f[0] + 1)));
  }
  return nullptr;
}

int main() {
  pthread_t t[4];

  for (pthread_t& id : t)
    if (pthread_create(&id, nullptr, add, nullptr) != 0)
      return 1;
  for (pthread_t& id : t)
    pthread_join(id, nullptr);

  const Fields last = shared.exchange(Fields::of(-1));
  shared.store(Fields::of(last.f[0] + shared.load().f[0]));
  if (torn || !last.consistent() || last.f[0] != 8000 || shared.load().f[4] != 7999) {
    puts("atomic-library-cxx: FAIL");
    return 1;
  }
  puts("atomic-library-cxx: ok");
  return 0;
}
