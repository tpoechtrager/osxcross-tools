// The thread specific data keys that are reserved for frameworks. foundation/compat.c maps them to ordinary keys.
#ifndef EMU_TSD_PRIVATE_H
#define EMU_TSD_PRIVATE_H
#include <pthread.h>
#define __PTK_FRAMEWORK_COREFOUNDATION_KEY5 55
void* _pthread_getspecific_direct(unsigned long key);
int _pthread_setspecific_direct(unsigned long key, void* value);
#endif
