// The Carbon types of CFURL.c. There is no Carbon File Manager.
#include <MacTypes.h>
// CFURL.c only passes pointers on. The open SDK's MacTypes.h lacks them.
typedef struct FSRef FSRef;
typedef FSRef *FSRefPtr;
