/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// The root class NSObject, Protocol and the classes of blocks, compiled for the runtime of objc-runtime.c, which
// reads their metadata like that of any other image. Built without ARC. Foundation adds -description and the
// other methods that need strings.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if defined(__arm64__) || defined(__aarch64__) || defined(__ARM_ARCH_7K__)
typedef _Bool BOOL;
#else
typedef signed char BOOL;
#endif
#define YES ((BOOL)1)
#define NO ((BOOL)0)
#define nil ((id)0)
#define Nil ((Class)0)
typedef unsigned long NSUInteger;
typedef void (*IMP)(void);
struct _NSZone;

Class object_getClass(id obj);
const char* class_getName(Class cls);
Class class_getSuperclass(Class cls);
BOOL class_isMetaClass(Class cls);
BOOL class_respondsToSelector(Class cls, SEL sel);
BOOL class_conformsToProtocol(Class cls, id proto);
IMP class_getMethodImplementation(Class cls, SEL sel);
const char* sel_getName(SEL sel);
id _objc_rootRetain(id obj);
void _objc_rootRelease(id obj);
id _objc_rootAutorelease(id obj);
NSUInteger _objc_rootRetainCount(id obj);
void _objc_rootDealloc(id obj);
BOOL _objc_rootTryRetain(id obj);
BOOL _objc_rootIsDeallocating(id obj);
id _objc_rootAllocWithZone(Class cls, struct _NSZone* zone);
id _objc_rootAlloc(Class cls);
void* _Block_copy(const void* block);
void _Block_release(const void* block);
void _objc_fatal(const char* fmt, ...) __attribute__((noreturn));

__attribute__((objc_root_class))
@interface NSObject {
  Class isa;
}
@end

@implementation NSObject

+ (void)initialize {
}

+ (void)load {
}

+ (id)allocWithZone:(struct _NSZone*)zone {
  return _objc_rootAllocWithZone(self, zone);
}

+ (id)alloc {
  return _objc_rootAlloc(self);
}

+ (id)new {
  return [[self alloc] init];
}

- (id)init {
  return self;
}

- (void)dealloc {
  _objc_rootDealloc(self);
}

- (void)finalize {
}

- (id)retain {
  return _objc_rootRetain(self);
}

- (oneway void)release {
  _objc_rootRelease(self);
}

- (id)autorelease {
  return _objc_rootAutorelease(self);
}

- (NSUInteger)retainCount {
  return _objc_rootRetainCount(self);
}

- (BOOL)_tryRetain {
  return _objc_rootTryRetain(self);
}

- (BOOL)_isDeallocating {
  return _objc_rootIsDeallocating(self);
}

- (BOOL)allowsWeakReference {
  return ![self _isDeallocating];
}

- (BOOL)retainWeakReference {
  return [self _tryRetain];
}

+ (id)retain {
  return self;
}

+ (oneway void)release {
}

+ (id)autorelease {
  return self;
}

+ (NSUInteger)retainCount {
  return (NSUInteger)-1;
}

- (struct _NSZone*)zone {
  return 0;
}

+ (struct _NSZone*)zone {
  return 0;
}

- (id)self {
  return self;
}

+ (id)self {
  return self;
}

- (Class)class {
  return object_getClass(self);
}

+ (Class)class {
  return self;
}

- (Class)superclass {
  return class_getSuperclass(object_getClass(self));
}

+ (Class)superclass {
  return class_getSuperclass(self);
}

- (BOOL)isKindOfClass:(Class)cls {
  for (Class c = object_getClass(self); c; c = class_getSuperclass(c))
    if (c == cls)
      return YES;
  return NO;
}

+ (BOOL)isKindOfClass:(Class)cls {
  for (Class c = object_getClass(self); c; c = class_getSuperclass(c))
    if (c == cls)
      return YES;
  return NO;
}

- (BOOL)isMemberOfClass:(Class)cls {
  return object_getClass(self) == cls;
}

+ (BOOL)isMemberOfClass:(Class)cls {
  return object_getClass(self) == cls;
}

+ (BOOL)isSubclassOfClass:(Class)cls {
  for (Class c = self; c; c = class_getSuperclass(c))
    if (c == cls)
      return YES;
  return NO;
}

- (BOOL)respondsToSelector:(SEL)sel {
  return class_respondsToSelector(object_getClass(self), sel);
}

+ (BOOL)respondsToSelector:(SEL)sel {
  return class_respondsToSelector(object_getClass(self), sel);
}

+ (BOOL)instancesRespondToSelector:(SEL)sel {
  return class_respondsToSelector(self, sel);
}

- (BOOL)conformsToProtocol:(id)proto {
  for (Class c = object_getClass(self); c; c = class_getSuperclass(c))
    if (class_conformsToProtocol(c, proto))
      return YES;
  return NO;
}

+ (BOOL)conformsToProtocol:(id)proto {
  for (Class c = self; c; c = class_getSuperclass(c))
    if (class_conformsToProtocol(c, proto))
      return YES;
  return NO;
}

- (IMP)methodForSelector:(SEL)sel {
  return class_getMethodImplementation(object_getClass(self), sel);
}

+ (IMP)methodForSelector:(SEL)sel {
  return class_getMethodImplementation(object_getClass(self), sel);
}

+ (IMP)instanceMethodForSelector:(SEL)sel {
  return class_getMethodImplementation(self, sel);
}

- (NSUInteger)hash {
  return (NSUInteger)self;
}

+ (NSUInteger)hash {
  return (NSUInteger)self;
}

- (BOOL)isEqual:(id)obj {
  return obj == self;
}

+ (BOOL)isEqual:(id)obj {
  return obj == (id)self;
}

- (BOOL)isProxy {
  return NO;
}

+ (BOOL)isProxy {
  return NO;
}

- (id)performSelector:(SEL)sel {
  return ((id(*)(id, SEL))[self methodForSelector:sel])(self, sel);
}

- (id)performSelector:(SEL)sel withObject:(id)obj {
  return ((id(*)(id, SEL, id))[self methodForSelector:sel])(self, sel, obj);
}

- (id)performSelector:(SEL)sel withObject:(id)a withObject:(id)b {
  return ((id(*)(id, SEL, id, id))[self methodForSelector:sel])(self, sel, a, b);
}

+ (id)performSelector:(SEL)sel {
  return ((id(*)(id, SEL))[self methodForSelector:sel])((id)self, sel);
}

- (id)copy {
  return [(id)self copyWithZone:0];
}

- (id)mutableCopy {
  return [(id)self mutableCopyWithZone:0];
}

+ (id)copy {
  return self;
}

+ (id)copyWithZone:(struct _NSZone*)zone {
  return self;
}

+ (id)mutableCopy {
  return self;
}

+ (id)mutableCopyWithZone:(struct _NSZone*)zone {
  return self;
}

- (id)forwardingTargetForSelector:(SEL)sel {
  return nil;
}

+ (id)forwardingTargetForSelector:(SEL)sel {
  return nil;
}

+ (BOOL)resolveClassMethod:(SEL)sel {
  return NO;
}

+ (BOOL)resolveInstanceMethod:(SEL)sel {
  return NO;
}

- (void)doesNotRecognizeSelector:(SEL)sel {
  _objc_fatal("-[%s %s]: unrecognized selector sent to instance %p", class_getName(object_getClass(self)),
              sel_getName(sel), (void*)self);
}

+ (void)doesNotRecognizeSelector:(SEL)sel {
  _objc_fatal("+[%s %s]: unrecognized selector sent to instance %p", class_getName(self), sel_getName(sel),
              (void*)self);
}

@end

@interface Protocol : NSObject
@end

@implementation Protocol
@end

// The classes of blocks (objc-runtime.c copies them into _NSConcreteStackBlock and the other two). A message to a
// block goes to these methods; the retain and release of ARC (objc_retain) go there too, since they override
// NSObject's.
@interface NSBlock : NSObject
@end

@implementation NSBlock
- (id)copy {
  return (id)_Block_copy(self);
}
- (id)copyWithZone:(struct _NSZone*)zone {
  return (id)_Block_copy(self);
}
- (id)retain {
  return (id)_Block_copy(self);
}
- (oneway void)release {
  _Block_release(self);
}
- (id)autorelease {
  return _objc_rootAutorelease(self);
}
- (NSUInteger)retainCount {
  return 1;
}
- (void)invoke {
  struct {
    void* isa;
    int flags, reserved;
    void (*invoke)(void*);
  }* b = (void*)self;
  b->invoke(b);
}
@end

@interface __NSStackBlock : NSBlock
@end
@implementation __NSStackBlock
- (id)retain {
  return self;
}
- (oneway void)release {
}
- (id)autorelease {
  return self;
}
@end

@interface __NSStackBlock__ : __NSStackBlock
@end
@implementation __NSStackBlock__
@end

@interface __NSMallocBlock : NSBlock
@end
@implementation __NSMallocBlock
@end

@interface __NSMallocBlock__ : __NSMallocBlock
@end
@implementation __NSMallocBlock__
@end

@interface __NSGlobalBlock : NSBlock
@end
@implementation __NSGlobalBlock
- (id)copy {
  return self;
}
- (id)retain {
  return self;
}
- (oneway void)release {
}
- (id)autorelease {
  return self;
}
@end

@interface __NSGlobalBlock__ : __NSGlobalBlock
@end
@implementation __NSGlobalBlock__
@end
