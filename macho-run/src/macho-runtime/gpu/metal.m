// Metal.framework for a computer without a GPU: there is no default device and the list of devices is empty, as Metal
// documents for such a computer. The classes are there for programs that link them; they have no methods of their own.
#include <CoreFoundation/CoreFoundation.h>
#include <objc/NSObject.h>

#define EXPORT __attribute__((visibility("default")))
#define EMPTY_CLASS(name)     \
  EXPORT                      \
  @interface name : NSObject  \
  @end                        \
  @implementation name        \
  @end

EXPORT id MTLCreateSystemDefaultDevice(void) {
  return nil;
}

// The caller owns the array.
EXPORT id MTLCopyAllDevices(void) {
  return (id)CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks);
}

EMPTY_CLASS(MTLCompileOptions)
EMPTY_CLASS(MTLComputePipelineDescriptor)
EMPTY_CLASS(MTLFunctionConstantValues)
EMPTY_CLASS(MTLIndirectCommandBufferDescriptor)
EMPTY_CLASS(MTLTextureDescriptor)
