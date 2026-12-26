// The private interface of objc4 that the Darling sources use. The runtime has the functions that they import.
#ifndef MRUN_OBJC_INTERNAL_H
#define MRUN_OBJC_INTERNAL_H
#include <objc/message.h>
#include <objc/runtime.h>
#include <objc/NSObjCRuntime.h>
__BEGIN_DECLS
id _objc_rootRetain(id obj);
bool _objc_rootReleaseWasZero(id obj);
void _objc_rootRelease(id obj);
id _objc_rootAutorelease(id obj);
NSUInteger _objc_rootRetainCount(id obj);
bool _objc_rootTryRetain(id obj);
bool _objc_rootIsDeallocating(id obj);
void _objc_rootDealloc(id obj);
uintptr_t _objc_rootHash(id obj);
id _objc_rootAlloc(Class cls);
id _objc_rootAllocWithZone(Class cls, struct _NSZone* zone);
struct _NSZone* _objc_rootZone(id obj);
void* objc_autoreleasePoolPush(void);
void objc_autoreleasePoolPop(void* pool);
void* _objc_autoreleasePoolPush(void);
void _objc_autoreleasePoolPop(void* pool);
void _objc_autoreleasePoolPrint(void);
void _objc_setClassLoader(BOOL (*loader)(const char*));
bool _class_isFutureClass(Class cls);
void objc_clear_deallocating(id obj);
bool objc_isAuto(void);
id objc_loadWeakRetained(id* location);
void instrumentObjcMessageSends(BOOL flag);
id objc_storeWeakOrNil(id* location, id obj);
__END_DECLS
#endif
