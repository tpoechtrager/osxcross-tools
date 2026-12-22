// The address ranges of mmap: a first-fit allocator over [lo, hi) with a list of the free ranges that
// merges neighbours, and the list of the blocks in use (what the program has mapped).
#pragma once
#include <cstdint>
#include <map>

class AddrRanges {
public:
  void init(uint64_t lo, uint64_t hi) {
    free_.clear();
    used_.clear();
    lo_ = lo;
    hi_ = hi;
    free_[lo] = hi;
  }

  uint64_t begin() const {
    return lo_;
  }

  uint64_t end() const {
    return hi_;
  }

  bool contains(uint64_t a, uint64_t e) const {
    return lo_ <= a && a < e && e <= hi_;
  }

  // The lowest range of SIZE bytes (a multiple of PAGE) that fits, followed by one page that
  // stays unmapped, or false. The block in use is [*addr, *addr + size).
  bool alloc(uint64_t size, uint64_t page, uint64_t* addr) {
    for (auto it = free_.begin(); it != free_.end(); ++it) {
      if (it->second - it->first < size + page) {
        continue;
      }

      uint64_t a = it->first, e = it->second;
      free_.erase(it);

      if (a + size + page < e) {
        free_[a + size + page] = e;
      }

      used_[a] = {a + size, true};
      *addr = a;
      return true;
    }

    return false;
  }

  // Give back a block that alloc returned and was not used, with its guard page.
  void cancel(uint64_t addr, uint64_t size, uint64_t page) {
    used_.erase(addr);
    put(addr, addr + size + page);
  }

  // Remove [a, e) from the blocks in use and call UNMAP for each part that was in use. The
  // guard page after the end of a block goes back with its last part.
  template <class F>
  void release(uint64_t a, uint64_t e, uint64_t page, F unmap) {
    auto it = used_.upper_bound(a);

    if (it != used_.begin()) {
      --it;
    }

    while (it != used_.end() && it->first < e) {
      uint64_t s = it->first, t = it->second.end;
      bool guard = it->second.guard;

      if (t <= a) {
        ++it;
        continue;
      }

      uint64_t cs = a > s ? a : s, ce = e < t ? e : t;
      it = used_.erase(it);

      if (s < cs) {
        used_[s] = {cs, false}; // the freed range follows it
      }

      if (ce < t) {
        used_[ce] = {t, guard};
      }

      unmap(cs, ce - cs);
      put(cs, ce == t && guard ? ce + page : ce);
    }
  }

  // MAP_FIXED: make [a, e) (inside [lo, hi)) one block in use. What was in use there is released
  // first (UNMAP is called for it); a guard page of a block that ends in the range is taken too.
  template <class F>
  void take(uint64_t a, uint64_t e, uint64_t page, F unmap) {
    release(a, e, page, unmap);

    for (auto& u : used_) {
      if (u.second.guard && a <= u.second.end && u.second.end < e) {
        u.second.guard = false;
        put(u.second.end, u.second.end + page); // part of the new block, cut out below
      }
    }

    auto it = free_.upper_bound(a);

    if (it != free_.begin()) {
      --it;
    }

    while (it != free_.end() && it->first < e) {
      uint64_t s = it->first, t = it->second;

      if (t <= a) {
        ++it;
        continue;
      }

      it = free_.erase(it);

      if (s < a) {
        free_[s] = a;
      }

      if (e < t) {
        free_[e] = t;
      }
    }

    used_[a] = {e, false};
  }

  // Every page of [a, e) is in use.
  bool covers(uint64_t a, uint64_t e) const {
    while (a < e) {
      auto it = used_.upper_bound(a);

      if (it == used_.begin()) {
        return false;
      }

      --it;

      if (it->second.end <= a) {
        return false;
      }

      a = it->second.end;
    }

    return true;
  }

private:
  struct Used {
    uint64_t end;
    bool guard; // the page after end is reserved and stays unmapped
  };

  void put(uint64_t s, uint64_t e) {
    auto n = free_.lower_bound(s);

    if (n != free_.end() && n->first == e) {
      e = n->second;
      n = free_.erase(n);
    }

    if (n != free_.begin()) {
      auto p = std::prev(n);

      if (p->second == s) {
        s = p->first;
        free_.erase(p);
      }
    }

    free_[s] = e;
  }

  uint64_t lo_ = 0, hi_ = 0;
  std::map<uint64_t, uint64_t> free_; // start -> end
  std::map<uint64_t, Used> used_;     // start -> end of the blocks in use
};
