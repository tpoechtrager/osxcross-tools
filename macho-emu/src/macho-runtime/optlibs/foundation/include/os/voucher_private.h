// There are no vouchers: foundation/compat.c.
#ifndef EMU_VOUCHER_PRIVATE_H
#define EMU_VOUCHER_PRIVATE_H
#include <os/object.h>
typedef struct voucher_s* voucher_t;
voucher_t voucher_copy(void);
voucher_t voucher_adopt(voucher_t voucher);
#endif
