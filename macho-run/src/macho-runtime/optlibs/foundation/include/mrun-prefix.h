/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Included before every file of the Darling sources: what they take from private headers of Darling's SDK.
#ifndef MRUN_PREFIX_H
#define MRUN_PREFIX_H
#include <stdint.h>
#include <math.h>
// Apple's SDK has them through other headers, the open SDK does not.
#include <mach/mach_error.h>
#include <mach/vm_param.h>
#define DISPATCH_QUEUE_OVERCOMMIT 2
typedef void* marg_list;
// The CFCGTypes.h of the SDK uses them; the older CFBase.h of Darling has neither.
#ifndef CF_SWIFT_SENDABLE
#define CF_SWIFT_SENDABLE
#endif
#ifndef CF_SWIFT_NAME
#define CF_SWIFT_NAME(x)
#endif
#endif
