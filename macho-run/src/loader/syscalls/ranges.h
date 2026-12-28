// The address ranges of mmap: a first-fit allocator over [lo, hi) with a list of the free ranges that
// merges neighbours, and the list of the blocks in use (what the program has mapped).
#pragma once
#include "core/arch.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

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
  // ALIGN, a multiple of PAGE: the range starts at a multiple of it if there is such a range. A size that is up to 64 KB
  // more than a multiple of ALIGN is that of a block with a header: what follows the header is aligned then.
  bool alloc(uint64_t size, uint64_t page, uint64_t* addr, uint64_t align) {
    const uint64_t lead = size % align <= 0x10000 ? size % align : 0;

    for (uint64_t from : {floor_, (uint64_t)0}) {
      if (allocFrom(from, size, page, addr, align, lead) || allocFrom(from, size, page, addr, page, 0)) {
        return true;
      }
    }

    return false;
  }

  bool alloc(uint64_t size, uint64_t page, uint64_t* addr) {
    return alloc(size, page, addr, page);
  }

  // While ON, alloc returns a range that has been released since then only when no other fits.
  void hold(bool on) {
    held_ = on;
    floor_ = 0;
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

  // The state as words for another process, and back: load moves W to the word after it.
  void save(std::vector<uint64_t>& out) const {
    out.insert(out.end(), {lo_, hi_, free_.size(), used_.size()});

    for (auto& f : free_) {
      out.insert(out.end(), {f.first, f.second});
    }

    for (auto& u : used_) {
      out.insert(out.end(), {u.first, u.second.end, u.second.guard});
    }
  }

  void load(const uint64_t*& w) {
    lo_ = w[0];
    hi_ = w[1];
    uint64_t frees = w[2], uses = w[3];
    free_.clear();
    used_.clear();
    hold(false);

    for (w += 4; frees; frees--, w += 2) {
      free_[w[0]] = w[1];
    }

    for (; uses; uses--, w += 3) {
      used_[w[0]] = {w[1], w[2] != 0};
    }
  }

private:
  struct Used {
    uint64_t end;
    bool guard; // the page after end is reserved and stays unmapped
  };

  // The range is LEAD bytes before a multiple of ALIGN.
  bool allocFrom(uint64_t from, uint64_t size, uint64_t page, uint64_t* addr, uint64_t align, uint64_t lead) {
    for (auto it = free_.begin(); it != free_.end(); ++it) {
      const uint64_t s = it->first, e = it->second, a = roundup(std::max(s, from) + lead, align) - lead;

      if (a >= e || e - a < size + page) {
        continue;
      }

      free_.erase(it);

      if (s < a) {
        free_[s] = a;
      }

      if (a + size + page < e) {
        free_[a + size + page] = e;
      }

      used_[a] = {a + size, true};
      *addr = a;
      return true;
    }

    return false;
  }

  void put(uint64_t s, uint64_t e) {
    if (held_ && e > floor_) {
      floor_ = e;
    }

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
  uint64_t floor_ = 0; // the highest end of a range that was released while held_
  bool held_ = false;
  std::map<uint64_t, uint64_t> free_; // start -> end
  std::map<uint64_t, Used> used_;     // start -> end of the blocks in use
};
