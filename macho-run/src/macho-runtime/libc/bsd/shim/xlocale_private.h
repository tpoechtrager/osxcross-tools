/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* What strfmon.c takes from FreeBSD's locale internals. */
#include <xlocale.h>

#define FIX_LOCALE(l) ((void)0) /* a null locale_t is the C locale on Darwin */
#define __get_locale() uselocale((locale_t)0)
