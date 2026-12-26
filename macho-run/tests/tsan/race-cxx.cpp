// A std::atomic flag with relaxed order does not protect the message that it announces.
#include <atomic>
#include <cstdio>
#include <thread>

struct Message {
  int value = 0;

  void set(int v) {
    value = v;
  }

  int get() const {
    return value;
  }
};

static std::atomic<bool> ready{false};
static Message message;

int main() {
  std::thread writer([] {
    message.set(42);
    ready.store(true, std::memory_order_relaxed);
  });
  while (!ready.load(std::memory_order_relaxed))
    std::this_thread::yield();
  std::printf("%d\n", message.get());
  writer.join();
  return 0;
}
