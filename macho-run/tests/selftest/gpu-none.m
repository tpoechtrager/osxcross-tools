// OpenCL, Metal and Metal Performance Shaders without a GPU: a program links, finds no platform and no device, and the
// other functions fail. A Mac has devices, so the .expected file is what macho-run documents.
#include <CoreFoundation/CoreFoundation.h>
#include <OpenCL/opencl.h>
#include <objc/NSObject.h>
#include <objc/runtime.h>
#include <stdio.h>

extern id MTLCreateSystemDefaultDevice(void);
extern id MTLCopyAllDevices(void);
extern BOOL MPSSupportsMTLDevice(id device);

@class MTLCompileOptions, MPSMatrix, MPSGraph, MPSGraphTensorData;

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

  printf("default Metal device: %d\n", MTLCreateSystemDefaultDevice() != nil);
  CFArrayRef devices = (CFArrayRef)MTLCopyAllDevices();
  printf("Metal devices: %ld\n", devices ? (long)CFArrayGetCount(devices) : -1L);
  CFRelease(devices);
  printf("Metal Performance Shaders: %d\n", MPSSupportsMTLDevice(MTLCreateSystemDefaultDevice()));

  Class classes[] = {[MTLCompileOptions class], [MPSMatrix class], [MPSGraph class], [MPSGraphTensorData class]};
  for (int i = 0; i < 4; i++) {
    id object = [[classes[i] alloc] init];
    printf("%s: %d\n", class_getName(classes[i]), object != nil);
    [object release];
  }

  return 0;
}
