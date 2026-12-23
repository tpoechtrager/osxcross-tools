/* mach_wait_until() sleeps until the deadline of mach_absolute_time(). The output is that of macOS 26. */
#include <mach/mach_time.h>
#include <stdint.h>
#include <stdio.h>

int main(void) {
  mach_timebase_info_data_t tb;
  mach_timebase_info(&tb);
  uint64_t tick_100ms = 100000000ull * tb.denom / tb.numer;
  uint64_t start = mach_absolute_time();
  int r = mach_wait_until(start + tick_100ms);
  uint64_t end = mach_absolute_time();
  printf("future: %d, reached %d, late by less than 10 s %d\n", r, end >= start + tick_100ms,
         end < start + 100 * tick_100ms);
  printf("past: %d\n", mach_wait_until(start));
  return 0;
}
