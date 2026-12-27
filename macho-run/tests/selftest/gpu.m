// OpenCL, Metal and Metal Performance Shaders without a GPU: OpenCL has no platform and no device and its functions
// fail. Metal has a device that can do nothing, and none with MACHO_RUN_GPU=0. A Mac has a GPU, so the .expected file is
// what macho-run documents.
#include <CoreFoundation/CoreFoundation.h>
#include <Metal/Metal.h>
#include <OpenCL/opencl.h>
#include <objc/runtime.h>
#include <stdio.h>
#include <stdlib.h>

extern BOOL MPSSupportsMTLDevice(id device);

@interface MPSMatrix : NSObject
@end
@interface MPSGraph : NSObject
@end
@interface MPSGraphTensorData : NSObject
@end

// Methods of the protocol that the device does not have.
static int missing(id device, BOOL required) {
  unsigned count = 0;
  struct objc_method_description* methods =
      protocol_copyMethodDescriptionList(@protocol(MTLDevice), required, YES, &count);
  int n = 0;

  for (unsigned i = 0; i < count; i++) {
    if (![device respondsToSelector:methods[i].name]) {
      printf("missing: %s\n", sel_getName(methods[i].name));
      n++;
    }
  }

  free(methods);
  return n;
}

static void printError(const char* what, id result, NSError* error) {
  char domain[64] = "", text[96] = "";

  if (error) {
    CFStringGetCString(CFErrorGetDomain((CFErrorRef)error), domain, sizeof domain, kCFStringEncodingUTF8);
    CFStringRef description = CFErrorCopyDescription((CFErrorRef)error);
    CFStringGetCString(description, text, sizeof text, kCFStringEncodingUTF8);
    CFRelease(description);
  }

  printf("%s: %d, %s %ld, %s\n", what, result != nil, domain,
         error ? (long)CFErrorGetCode((CFErrorRef)error) : 0L, text);
}

static void useDevice(void) {
  id<MTLDevice> device = MTLCreateSystemDefaultDevice();
  printf("default Metal device: %d\n", device != nil);
  char name[64] = "";
  CFStringGetCString((CFStringRef)device.name, name, sizeof name, kCFStringEncodingUTF8);
  printf("name: %s, registry ID %llu\n", name, device.registryID);
  NSArray* all = MTLCopyAllDevices();
  printf("Metal devices: %ld, the default one %d\n", (long)CFArrayGetCount((CFArrayRef)all),
         CFArrayGetValueAtIndex((CFArrayRef)all, 0) == (void*)device);
  [all release];
  printf("Metal Performance Shaders: %d\n", MPSSupportsMTLDevice(device));
  printf("missing methods: %d\n", missing(device, YES) + missing(device, NO));
  printf("families: %d %d %d, feature set: %d, ray tracing: %d\n", [device supportsFamily:MTLGPUFamilyApple1],
         [device supportsFamily:MTLGPUFamilyMac2], [device supportsFamily:MTLGPUFamilyCommon1],
         [device supportsFeatureSet:(MTLFeatureSet)10000], device.supportsRaytracing);
  printf("limits: %lu %llu %lu, threads %lu\n", (unsigned long)device.maxBufferLength,
         device.recommendedMaxWorkingSetSize, (unsigned long)device.maxThreadgroupMemoryLength,
         (unsigned long)device.maxThreadsPerThreadgroup.width);
  char bytes[4] = {0};
  printf("queue, buffers, texture, library, event: %d %d %d %d %d %d\n", [device newCommandQueue] != nil,
         [device newBufferWithLength:16 options:0] != nil, [device newBufferWithBytes:bytes length:4 options:0] != nil,
         [device newTextureWithDescriptor:[[MTLTextureDescriptor new] autorelease]] != nil,
         [device newDefaultLibrary] != nil, [device newEvent] != nil);

  id<MTLFunction> none = nil;
  NSError* error = nil;
  id result = [device newLibraryWithSource:(NSString*)CFSTR("kernel void f() {}") options:nil error:&error];
  printError("library", result, error);
  error = nil;
  result = [device newComputePipelineStateWithFunction:none error:&error];
  printError("pipeline", result, error);
  // Each domain has its own codes.
  error = nil;
  result = [device newDynamicLibrary:(id<MTLLibrary>)none error:&error];
  printError("dynamic library", result, error);
  error = nil;
  result = [device newLogStateWithDescriptor:(MTLLogStateDescriptor*)none error:&error];
  printError("log state", result, error);
  error = nil;
  result = [device newIOCommandQueueWithDescriptor:(MTLIOCommandQueueDescriptor*)none error:&error];
  printError("IO queue", result, error);
  error = nil;
  result = [device newBinaryArchiveWithDescriptor:(MTLBinaryArchiveDescriptor*)none error:&error];
  printError("binary archive", result, error);
  printf("without a place for the error: %d\n",
         [device newLibraryWithSource:(NSString*)CFSTR("") options:nil error:NULL] != nil);

  dispatch_semaphore_t done = dispatch_semaphore_create(0);
  [device newLibraryWithSource:(NSString*)CFSTR("")
                       options:nil
             completionHandler:^(id<MTLLibrary> library, NSError* e) {
               printError("library, later", library, e);
               dispatch_semaphore_signal(done);
             }];
  dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
  [device newComputePipelineStateWithFunction:none
                                      options:0
                            completionHandler:^(id<MTLComputePipelineState> state,
                                                MTLComputePipelineReflection* reflection, NSError* e) {
                              printError("pipeline, later", state, e);
                              dispatch_semaphore_signal(done);
                            }];
  dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
  dispatch_release(done);
  [device release];
}

int main(void) {
  cl_uint count = 9;
  cl_int r = clGetPlatformIDs(0, NULL, &count);
  printf("platforms: %d, %u\n", r, count);
  printf("no result wanted: %d\n", clGetPlatformIDs(0, NULL, NULL));
  cl_device_id device = NULL;
  count = 9;
  r = clGetDeviceIDs(NULL, CL_DEVICE_TYPE_ALL, 1, &device, &count);
  printf("devices: %d, %u, %d\n", r, count, device != NULL);

  cl_int error = 0;
  cl_context context = clCreateContext(NULL, 1, &device, NULL, NULL, &error);
  printf("context: %d, %d\n", context != NULL, error);
  cl_command_queue queue = clCreateCommandQueue(context, device, 0, &error);
  printf("queue: %d, %d\n", queue != NULL, error);
  cl_mem buffer = clCreateBuffer(context, CL_MEM_READ_WRITE, 16, NULL, &error);
  printf("buffer: %d, %d\n", buffer != NULL, error);
  printf("program without a place for the error: %d\n", clCreateProgramWithSource(context, 0, NULL, NULL, NULL) != NULL);
  printf("kernel argument, finish, read, release: %d %d %d %d\n", clSetKernelArg(NULL, 0, 4, &count), clFinish(queue),
         clEnqueueReadBuffer(queue, buffer, CL_TRUE, 0, 4, &count, 0, NULL, NULL), clReleaseContext(context));
  void* mapped = clEnqueueMapBuffer(queue, buffer, CL_TRUE, CL_MAP_READ, 0, 4, 0, NULL, NULL, &error);
  printf("map: %d, %d\n", mapped != NULL, error);

  setenv("MACHO_RUN_GPU", "0", 1);
  printf("default Metal device: %d\n", MTLCreateSystemDefaultDevice() != nil);
  CFArrayRef devices = (CFArrayRef)MTLCopyAllDevices();
  printf("Metal devices: %ld\n", devices ? (long)CFArrayGetCount(devices) : -1L);
  CFRelease(devices);
  printf("Metal Performance Shaders: %d\n", MPSSupportsMTLDevice(MTLCreateSystemDefaultDevice()));

  unsetenv("MACHO_RUN_GPU");
  useDevice();

  Class classes[] = {[MTLCompileOptions class], [MPSMatrix class], [MPSGraph class], [MPSGraphTensorData class]};
  for (int i = 0; i < 4; i++) {
    id object = [[classes[i] alloc] init];
    printf("%s: %d\n", class_getName(classes[i]), object != nil);
    [object release];
  }

  return 0;
}
