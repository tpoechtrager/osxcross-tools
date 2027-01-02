/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// A Metal device that says it is none: it has a name and a registry ID, supports no family or feature, has no memory
// for resources, and everything that would create an object fails. Methods with an NSError set it, and completion
// handlers get it. Without this a program ends with an unknown selector at its first use of the device.
//
// The methods are those of MTLDevice. The file does without the headers of Metal, which not every SDK has: objects are
// id, and only what the calling convention needs is declared here.
#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#include <objc/NSObjCRuntime.h>
#include <string.h>

#include "metal-device.h"

typedef struct {
  NSUInteger width, height, depth;
} MTLSize;

typedef struct {
  NSUInteger size, align;
} MTLSizeAndAlign;

typedef struct {
  NSUInteger structure, buildScratch, refitScratch;
} MTLAccelerationStructureSizes;

typedef struct {
  float x, y;
} MTLSamplePosition;

enum { REGION_SIZE = 6 * sizeof(NSUInteger) };  // MTLRegion: an origin and a size

@class NSError;

// Each domain has its own error codes. 5 is "unsupported" for a dynamic library, 1 for a library and for the device.
// Errors of other parts of Metal that have no such code are errors of the device.
#define LIBRARY_ERROR CFSTR("MTLLibraryErrorDomain")
#define DYNAMIC_LIBRARY_ERROR CFSTR("MTLDynamicLibraryDomain")
#define DEVICE_ERROR CFSTR("MTLDeviceErrorDomain")

// Returns an autoreleased error. NSError and CFError are the same objects.
static NSError* noGpuError(CFStringRef domain) {
  const void* key = kCFErrorLocalizedDescriptionKey;
  const void* text = CFSTR("macho-run (no GPU): there is no GPU");
  CFDictionaryRef info =
      CFDictionaryCreate(NULL, &key, &text, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  const CFIndex code = CFEqual(domain, DYNAMIC_LIBRARY_ERROR) ? 5 : 1;
  CFErrorRef error = CFErrorCreate(NULL, domain, code, info);
  CFRelease(info);
  return (NSError*)CFAutorelease(error);
}

static id fail(NSError** error, CFStringRef domain) {
  if (error) {
    *error = noGpuError(domain);
  }

  return nil;
}

// Metal calls completion handlers later and on another thread.
#define COMPLETE(domain, ...)                                        \
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{ \
    NSError* error = noGpuError(domain);                             \
    handler(__VA_ARGS__);                                            \
  })

typedef void (^Handler)(id object, NSError* error);
typedef void (^ReflectionHandler)(id state, id reflection, NSError* error);

@protocol MTLDevice <NSObject>
@end

@interface MRunNoGPUDevice : NSObject <MTLDevice>
@end

@implementation MRunNoGPUDevice

// Identity

- (id)name {
  return (id)CFSTR("macho-run (no GPU)");
}
- (uint64_t)registryID {
  return 1;
}
- (id)architecture {
  return nil;
}
- (NSUInteger)location {
  return 0;
}
- (NSUInteger)locationNumber {
  return 0;
}
- (BOOL)isLowPower {
  return NO;
}
- (BOOL)isHeadless {
  return YES;
}
- (BOOL)isRemovable {
  return NO;
}
- (BOOL)hasUnifiedMemory {
  return YES;
}
- (uint64_t)peerGroupID {
  return 0;
}
- (uint32_t)peerIndex {
  return 0;
}
- (uint32_t)peerCount {
  return 0;
}

// Features: none

- (BOOL)supportsFamily:(NSInteger)family {
  return NO;
}
- (BOOL)supportsFeatureSet:(NSUInteger)set {
  return NO;
}
- (BOOL)supportsTextureSampleCount:(NSUInteger)count {
  return NO;
}
- (BOOL)supportsVertexAmplificationCount:(NSUInteger)count {
  return NO;
}
- (BOOL)supportsCounterSampling:(NSUInteger)point {
  return NO;
}
- (BOOL)isDepth24Stencil8PixelFormatSupported {
  return NO;
}
- (BOOL)areRasterOrderGroupsSupported {
  return NO;
}
- (BOOL)supports32BitFloatFiltering {
  return NO;
}
- (BOOL)supports32BitMSAA {
  return NO;
}
- (BOOL)supportsQueryTextureLOD {
  return NO;
}
- (BOOL)supportsBCTextureCompression {
  return NO;
}
- (BOOL)supportsPullModelInterpolation {
  return NO;
}
- (BOOL)supportsShaderBarycentricCoordinates {
  return NO;
}
- (BOOL)areBarycentricCoordsSupported {
  return NO;
}
- (BOOL)areProgrammableSamplePositionsSupported {
  return NO;
}
- (BOOL)supportsDynamicLibraries {
  return NO;
}
- (BOOL)supportsRenderDynamicLibraries {
  return NO;
}
- (BOOL)supportsPlacementSparse {
  return NO;
}
- (BOOL)supportsRaytracing {
  return NO;
}
- (BOOL)supportsFunctionPointers {
  return NO;
}
- (BOOL)supportsFunctionPointersFromRender {
  return NO;
}
- (BOOL)supportsRaytracingFromRender {
  return NO;
}
- (BOOL)supportsPrimitiveMotionBlur {
  return NO;
}
- (BOOL)shouldMaximizeConcurrentCompilation {
  return NO;
}
- (void)setShouldMaximizeConcurrentCompilation:(BOOL)maximize {
}
- (NSUInteger)readWriteTextureSupport {
  return 0;
}
- (NSUInteger)argumentBuffersSupport {
  return 0;
}

// Limits: nothing fits. Sizes that programs divide by are 1.

- (MTLSize)maxThreadsPerThreadgroup {
  return (MTLSize){1, 1, 1};
}
- (uint64_t)recommendedMaxWorkingSetSize {
  return 0;
}
- (uint64_t)maxTransferRate {
  return 0;
}
- (NSUInteger)currentAllocatedSize {
  return 0;
}
- (NSUInteger)maxThreadgroupMemoryLength {
  return 0;
}
- (NSUInteger)maxArgumentBufferSamplerCount {
  return 0;
}
- (NSUInteger)maxBufferLength {
  return 0;
}
- (NSUInteger)minimumLinearTextureAlignmentForPixelFormat:(NSUInteger)format {
  return 1;
}
- (NSUInteger)minimumTextureBufferAlignmentForPixelFormat:(NSUInteger)format {
  return 1;
}
- (NSUInteger)sparseTileSizeInBytes {
  return 0;
}
- (NSUInteger)sparseTileSizeInBytesForSparsePageSize:(NSInteger)size {
  return 0;
}
- (NSUInteger)maximumConcurrentCompilationTaskCount {
  return 1;
}
- (id)counterSets {
  return nil;
}
- (uint64_t)queryTimestampFrequency {
  return 1;
}
- (NSUInteger)sizeOfCounterHeapEntry:(NSInteger)type {
  return 0;
}
- (MTLSize)sparseTileSizeWithTextureType:(NSUInteger)type pixelFormat:(NSUInteger)format sampleCount:(NSUInteger)count {
  return (MTLSize){0, 0, 0};
}
- (MTLSize)sparseTileSizeWithTextureType:(NSUInteger)type
                             pixelFormat:(NSUInteger)format
                             sampleCount:(NSUInteger)count
                          sparsePageSize:(NSInteger)size {
  return (MTLSize){0, 0, 0};
}
- (void)convertSparsePixelRegions:(const void*)pixels
                    toTileRegions:(void*)tiles
                     withTileSize:(MTLSize)tileSize
                    alignmentMode:(NSUInteger)mode
                       numRegions:(NSUInteger)count {
  memset(tiles, 0, count * REGION_SIZE);
}
- (void)convertSparseTileRegions:(const void*)tiles
                  toPixelRegions:(void*)pixels
                    withTileSize:(MTLSize)tileSize
                      numRegions:(NSUInteger)count {
  memset(pixels, 0, count * REGION_SIZE);
}
- (void)getDefaultSamplePositions:(MTLSamplePosition*)positions count:(NSUInteger)count {
  memset(positions, 0, count * sizeof *positions);
}
- (void)sampleTimestamps:(uint64_t*)cpu gpuTimestamp:(uint64_t*)gpu {
  *cpu = 0;
  *gpu = 0;
}
- (MTLSizeAndAlign)heapTextureSizeAndAlignWithDescriptor:(id)descriptor {
  return (MTLSizeAndAlign){0, 1};
}
- (MTLSizeAndAlign)heapBufferSizeAndAlignWithLength:(NSUInteger)length options:(NSUInteger)options {
  return (MTLSizeAndAlign){0, 1};
}
- (MTLSizeAndAlign)heapAccelerationStructureSizeAndAlignWithSize:(NSUInteger)size {
  return (MTLSizeAndAlign){0, 1};
}
- (MTLSizeAndAlign)heapAccelerationStructureSizeAndAlignWithDescriptor:(id)descriptor {
  return (MTLSizeAndAlign){0, 1};
}
- (MTLSizeAndAlign)tensorSizeAndAlignWithDescriptor:(id)descriptor {
  return (MTLSizeAndAlign){0, 1};
}
- (MTLAccelerationStructureSizes)accelerationStructureSizesWithDescriptor:(id)descriptor {
  return (MTLAccelerationStructureSizes){0, 0, 0};
}

// Creation: fails

- (id)newLogStateWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newCommandQueue {
  return nil;
}
- (id)newCommandQueueWithMaxCommandBufferCount:(NSUInteger)maxCommandBufferCount {
  return nil;
}
- (id)newCommandQueueWithDescriptor:(id)descriptor {
  return nil;
}
- (id)newHeapWithDescriptor:(id)descriptor {
  return nil;
}
- (id)newBufferWithLength:(NSUInteger)length options:(NSUInteger)options {
  return nil;
}
- (id)newBufferWithBytes:(const void*)pointer length:(NSUInteger)length options:(NSUInteger)options {
  return nil;
}
- (id)newBufferWithBytesNoCopy:(void*)pointer
                        length:(NSUInteger)length
                       options:(NSUInteger)options
                   deallocator:(void (^)(void*, NSUInteger))deallocator {
  return nil;
}
- (id)newDepthStencilStateWithDescriptor:(id)descriptor {
  return nil;
}
- (id)newTextureWithDescriptor:(id)descriptor {
  return nil;
}
- (id)newTextureWithDescriptor:(id)descriptor iosurface:(id)iosurface plane:(NSUInteger)plane {
  return nil;
}
- (id)newSharedTextureWithDescriptor:(id)descriptor {
  return nil;
}
- (id)newSharedTextureWithHandle:(id)sharedHandle {
  return nil;
}
- (id)newSamplerStateWithDescriptor:(id)descriptor {
  return nil;
}
- (id)newDefaultLibrary {
  return nil;
}
- (id)newDefaultLibraryWithBundle:(id)bundle error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (id)newLibraryWithFile:(id)filepath error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (id)newLibraryWithURL:(id)url error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (id)newLibraryWithData:(id)data error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (id)newLibraryWithSource:(id)source options:(id)options error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (void)newLibraryWithSource:(id)source options:(id)options completionHandler:(Handler)handler {
  COMPLETE(LIBRARY_ERROR, nil, error);
}
- (id)newLibraryWithStitchedDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (void)newLibraryWithStitchedDescriptor:(id)descriptor completionHandler:(Handler)handler {
  COMPLETE(LIBRARY_ERROR, nil, error);
}
- (id)newRenderPipelineStateWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (id)newRenderPipelineStateWithDescriptor:(id)descriptor
                                   options:(NSUInteger)options
                                reflection:(id*)reflection
                                     error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (void)newRenderPipelineStateWithDescriptor:(id)descriptor completionHandler:(Handler)handler {
  COMPLETE(LIBRARY_ERROR, nil, error);
}
- (void)newRenderPipelineStateWithDescriptor:(id)descriptor
                                     options:(NSUInteger)options
                           completionHandler:(ReflectionHandler)handler {
  COMPLETE(LIBRARY_ERROR, nil, nil, error);
}
- (id)newComputePipelineStateWithFunction:(id)computeFunction error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (id)newComputePipelineStateWithFunction:(id)computeFunction
                                  options:(NSUInteger)options
                               reflection:(id*)reflection
                                    error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (void)newComputePipelineStateWithFunction:(id)computeFunction completionHandler:(Handler)handler {
  COMPLETE(LIBRARY_ERROR, nil, error);
}
- (void)newComputePipelineStateWithFunction:(id)computeFunction
                                    options:(NSUInteger)options
                          completionHandler:(ReflectionHandler)handler {
  COMPLETE(LIBRARY_ERROR, nil, nil, error);
}
- (id)newComputePipelineStateWithDescriptor:(id)descriptor
                                    options:(NSUInteger)options
                                 reflection:(id*)reflection
                                      error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (void)newComputePipelineStateWithDescriptor:(id)descriptor
                                      options:(NSUInteger)options
                            completionHandler:(ReflectionHandler)handler {
  COMPLETE(LIBRARY_ERROR, nil, nil, error);
}
- (id)newFence {
  return nil;
}
- (id)newRenderPipelineStateWithTileDescriptor:(id)descriptor
                                       options:(NSUInteger)options
                                    reflection:(id*)reflection
                                         error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (void)newRenderPipelineStateWithTileDescriptor:(id)descriptor
                                         options:(NSUInteger)options
                               completionHandler:(ReflectionHandler)handler {
  COMPLETE(LIBRARY_ERROR, nil, nil, error);
}
- (id)newRenderPipelineStateWithMeshDescriptor:(id)descriptor
                                       options:(NSUInteger)options
                                    reflection:(id*)reflection
                                         error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (void)newRenderPipelineStateWithMeshDescriptor:(id)descriptor
                                         options:(NSUInteger)options
                               completionHandler:(ReflectionHandler)handler {
  COMPLETE(LIBRARY_ERROR, nil, nil, error);
}
- (id)newArgumentEncoderWithArguments:(id)arguments {
  return nil;
}
- (BOOL)supportsRasterizationRateMapWithLayerCount:(NSUInteger)layerCount {
  return NO;
}
- (id)newRasterizationRateMapWithDescriptor:(id)descriptor {
  return nil;
}
- (id)newIndirectCommandBufferWithDescriptor:(id)descriptor
                             maxCommandCount:(NSUInteger)maxCount
                                     options:(NSUInteger)options {
  return nil;
}
- (id)newEvent {
  return nil;
}
- (id)newSharedEvent {
  return nil;
}
- (id)newSharedEventWithHandle:(id)sharedEventHandle {
  return nil;
}
- (id)newIOHandleWithURL:(id)url error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newIOCommandQueueWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newIOHandleWithURL:(id)url compressionMethod:(NSInteger)compressionMethod error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newIOFileHandleWithURL:(id)url error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newIOFileHandleWithURL:(id)url compressionMethod:(NSInteger)compressionMethod error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newCounterSampleBufferWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newArgumentEncoderWithBufferBinding:(id)bufferBinding {
  return nil;
}
- (id)newDynamicLibrary:(id)library error:(NSError**)error {
  return fail(error, DYNAMIC_LIBRARY_ERROR);
}
- (id)newDynamicLibraryWithURL:(id)url error:(NSError**)error {
  return fail(error, DYNAMIC_LIBRARY_ERROR);
}
- (id)newBinaryArchiveWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newAccelerationStructureWithSize:(NSUInteger)size {
  return nil;
}
- (id)newAccelerationStructureWithDescriptor:(id)descriptor {
  return nil;
}
- (id)newResidencySetWithDescriptor:(id)desc error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newTensorWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newTensorWithDescriptor:(id)descriptor attachments:(id)attachments error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)functionHandleWithFunction:(id)function {
  return nil;
}
- (id)newCommandAllocator {
  return nil;
}
- (id)newCommandAllocatorWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newMTL4CommandQueue {
  return nil;
}
- (id)newMTL4CommandQueueWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newCommandBuffer {
  return nil;
}
- (id)newArgumentTableWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newTextureViewPoolWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newCompilerWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, LIBRARY_ERROR);
}
- (id)newArchiveWithURL:(id)url error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)newPipelineDataSetSerializerWithDescriptor:(id)descriptor {
  return nil;
}
- (id)newBufferWithLength:(NSUInteger)length
                    options:(NSUInteger)options
    placementSparsePageSize:(NSInteger)placementSparsePageSize {
  return nil;
}
- (id)newCounterHeapWithDescriptor:(id)descriptor error:(NSError**)error {
  return fail(error, DEVICE_ERROR);
}
- (id)functionHandleWithBinaryFunction:(id)function {
  return nil;
}
@end

id mrunCopyNoGpuDevice(void) {
  static MRunNoGPUDevice* device;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    device = [MRunNoGPUDevice new];
  });
  return [device retain];
}
