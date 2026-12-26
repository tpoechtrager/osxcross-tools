// std::atomic, std::mutex, std::condition_variable, std::call_once, std::shared_ptr and std::async: no report.
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

static std::atomic<int> counter{0};
static std::atomic<std::string *> published{nullptr};
static std::mutex mutex;
static std::condition_variable changed;
static std::once_flag once;
static int turn, configured;

int main() {
  std::vector<std::thread> threads;
  auto shared = std::make_shared<std::string>("shared");

  for (int i = 0; i < 4; i++)
    threads.emplace_back([i, shared] {
      std::call_once(once, [] { configured = 1; });
      for (int k = 0; k < 1000; k++)
        counter.fetch_add(configured, std::memory_order_relaxed);
      std::unique_lock<std::mutex> l(mutex);
      changed.wait(l, [i] { return turn == i; });
      turn++;
      changed.notify_all();
    });

  threads.emplace_back([] { published.store(new std::string("published"), std::memory_order_release); });
  std::string *p;
  while (!(p = published.load(std::memory_order_acquire)))
    std::this_thread::yield();

  auto result = std::async(std::launch::async, [] { return std::string("result"); });
  std::string r = result.get();

  for (auto &t : threads)
    t.join();
  std::printf("%d %d %s %s %s\n", counter.load(), turn, p->c_str(), r.c_str(), shared->c_str());
  delete p;
  return 0;
}
