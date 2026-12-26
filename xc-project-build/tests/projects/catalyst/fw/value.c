#include <TargetConditionals.h>
#if TARGET_OS_MACCATALYST
int fwValue(void) { return 42; }
#else
int fwValue(void) { return 1; }
#endif
