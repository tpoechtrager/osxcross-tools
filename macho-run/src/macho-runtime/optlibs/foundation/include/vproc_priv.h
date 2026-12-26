// launchd's transactions. There is no launchd: foundation/compat.c.
#ifndef MRUN_VPROC_PRIV_H
#define MRUN_VPROC_PRIV_H
#include <stddef.h>
#include <stdint.h>
#include <vproc.h>
size_t _vproc_transaction_count(void);
void _vproc_transactions_enable(void);
void _vproc_transaction_begin(void);
void _vproc_transaction_end(void);
int _vproc_transaction_try_exit(int status);
#endif
