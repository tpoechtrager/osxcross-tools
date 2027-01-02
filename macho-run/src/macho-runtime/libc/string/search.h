/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Finding a needle in a span of memory: memmem and strstr. */
#ifndef MRUN_STRING_SEARCH_H
#define MRUN_STRING_SEARCH_H

#include "compare.h"
#include "find.h"

/* Critical factorization for the Two-Way matching algorithm. The split is one past the maximal suffix index, so no
   negative index is needed. */
static size_t factor(const byte* p, size_t m, int reverse, size_t* period) {
  size_t split = 0, j = 0, k = 1, step = 1;

  while (k < m - j) {
    byte a = p[split + (k - 1)], b = p[j + k];

    if (a == b) {
      if (k == step) {
        j += step;
        k = 1;
      } else {
        ++k;
      }
    } else if (reverse ? a < b : a > b) {
      j += k;
      k = 1;
      step = j - split + 1;
    } else {
      split = ++j;
      step = k = 1;
    }
  }
  *period = step;
  return split;
}

/* Linear time in the worst case with constant space. After a successful right half, remember the prefix already
   matched at the next period. */
static const byte* two_way(const byte* h, size_t n, const byte* p, size_t m) {
  size_t period, other;
  size_t split = factor(p, m, 0, &period);
  size_t alt = factor(p, m, 1, &other);

  if (alt > split) {
    split = alt;
    period = other;
  }

  size_t keep = 0;

  while (keep < split && keep < m - period && p[keep] == p[period + keep])
    ++keep;
  if (keep == split) {
    keep = m - period;
  } else {
    size_t right = m - split;

    period = split > right ? split : right + 1;
    keep = 0;
  }

  size_t pos = 0, known = 0;

  while (pos <= n - m) {
    size_t i = split > known ? split : known;

    while (i < m && p[i] == h[pos + i])
      ++i;
    if (i < m) {
      pos += i - split + 1;
      known = 0;
    } else {
      i = split;
      while (i > known && p[i - 1] == h[pos + i - 1])
        --i;
      if (i <= known)
        return h + pos;
      pos += period;
      known = keep;
    }
  }
  return NULL;
}

/* Whether the M bytes at A and B, whose first and last bytes are equal, are equal. */
INLINE int candidate_equal(const byte* a, const byte* b, size_t m) {
  if (m > 16)
    return !compare_bytes(a, b, m);
#ifdef SIMD
  if (m >= 8)
    return GET(u64, a) == GET(u64, b) && GET(u64, a + m - 8) == GET(u64, b + m - 8);
  if (m >= 4)
    return GET(u32, a) == GET(u32, b) && GET(u32, a + m - 4) == GET(u32, b + m - 4);
#endif
  for (size_t j = 1; j + 1 < m; ++j)
    if (a[j] != b[j])
      return 0;
  return 1;
}

/* The first occurrence of the M bytes at P in the N bytes at H, or NULL. */
static const byte* search_span(const byte* h, size_t n, const byte* p, size_t m) {
  if (!m)
    return h;
  if (m > n)
    return NULL;
  if (m == 1)
    return find_byte(h, *p, n);

  /* Each lane stands for a complete candidate, including its last byte. Candidates whose first and last byte fit are
     compared. If m > 16 and the comparisons have read more than 1024 bytes and 2 for each byte of progress, Two-Way
     finishes the search, so the time stays linear. */
  size_t count = n - m + 1;
  size_t work = 0, budget = 1024;
#ifdef SIMD
  vec first = splat(p[0]), last = splat(p[m - 1]);

  while (count >= 16) {
    vec a = GET(vec, h), b = GET(vec, h + m - 1);
    lanes mask = lane_mask((vec)((a == first) & (b == last)));

    while (mask) {
      unsigned k = first_lane(mask);

      if (candidate_equal(h + k, p, m))
        return h + k;
      mask = drop_lane(mask, k);
      work += m;
    }
    if (m > 16 && work > budget)
      return two_way(h, count + m - 1, p, m);
    budget += 16 * 2;
    h += 16;
    count -= 16;
  }
#endif
  for (size_t i = 0; i < count; ++i) {
    if (h[i] != p[0] || h[i + m - 1] != p[m - 1])
      continue;
    if (candidate_equal(h + i, p, m))
      return h + i;
    work += m;
    if (m > 16 && work > budget + 2 * i)
      return two_way(h + i, count - i + m - 1, p, m);
  }
  return NULL;
}

#endif
