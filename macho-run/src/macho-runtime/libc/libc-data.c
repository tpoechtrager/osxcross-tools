/* The variables that the units of the C library share, in one unit (libc_data.o). */
#include "libc-shared.h"

#include <mrun-fork.h>
volatile int heap_lock, atexit_lock, env_lock;
MRUN_FORK_LOCK(heap_lock, MRUN_RANK_HEAP);
MRUN_FORK_LOCK(atexit_lock, MRUN_RANK_LIST);
MRUN_FORK_LOCK(env_lock, MRUN_RANK_ENV);
struct blk *heap_bins[HEAP_NBINS], *heap_tails[HEAP_NBINS], *heap_lists[HEAP_CACHE_BINS];
char *heap_cur, *heap_end;
struct heap_cache heap_caches[HEAP_CACHES];
#ifdef __x86_64__
int heap_owned;
volatile int heap_closed;
#endif
size_t heap_blocks, heap_in_use, heap_in_use_max, heap_in_caches, heap_cached, heap_dirty, heap_large, heap_peak[2];
struct big_list heap_ages[2];
unsigned long long heap_period;
HEAP_TEST(void (*heap_test_held)(void); void (*heap_test_closed)(void); int heap_test_no_memory, heap_test_forked;
          size_t heap_test_blocks, heap_test_lost, heap_test_locked;)
uintptr_t heap_lo, heap_hi;
void (*atexit_fn[MAXATEXIT])(void);
int atexit_n;
char** environ;
char** env_owned;
size_t env_owned_count, env_owned_room;
char** env_array;
_RuneLocale _DefaultRuneLocale;
int the_errno;
uintptr_t __stack_chk_guard = 0x2a3b4c00;
