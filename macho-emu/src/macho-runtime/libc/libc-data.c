/* The variables that the units of the C library share, in one unit (libc_data.o). */
#include "libc-shared.h"

#include <emu-fork.h>
volatile int heap_lock, atexit_lock, env_lock;
EMU_FORK_LOCK(heap_lock, EMU_RANK_HEAP);
EMU_FORK_LOCK(atexit_lock, EMU_RANK_LIST);
EMU_FORK_LOCK(env_lock, EMU_RANK_ENV);
struct blk *heap_bins[HEAP_NBINS], *heap_tails[HEAP_NBINS];
char *heap_cur, *heap_end;
size_t heap_in_use, heap_in_use_max, heap_cached, heap_dirty;
unsigned heap_threads;
uintptr_t heap_lo, heap_hi;
unsigned heap_blocks;
void (*atexit_fn[MAXATEXIT])(void);
int atexit_n;
char** environ;
char** env_owned;
size_t env_owned_count, env_owned_room;
char** env_array;
_RuneLocale _DefaultRuneLocale;
int the_errno;
uintptr_t __stack_chk_guard = 0x2a3b4c00;
