/* Included (-include) into the files of db/: what they take from FreeBSD's libc and headers. */
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>

#define _open open
#define _close close
#define _read read
#define _write write
#define _fstat fstat
#define _fsync fsync
#define __libc_sigprocmask sigprocmask
#define rounddown2(x, y) ((x) & ~((y) - 1))
#define __PAST_END(array, offset) (((__typeof__(*(array))*)(array))[offset])
#define secure_getenv(name) (issetugid() ? 0 : getenv(name))
extern int issetugid(void);
#define _writev writev
#include <sys/uio.h>
