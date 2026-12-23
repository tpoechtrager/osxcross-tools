// Included before every file of the Darling sources: what they take from private headers of Darling's SDK.
#ifndef EMU_PREFIX_H
#define EMU_PREFIX_H
#include <stdint.h>
#include <math.h>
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
