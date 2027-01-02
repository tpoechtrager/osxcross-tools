/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Metal.framework without a GPU. Every Apple silicon Mac has a GPU and programs do not check for nil, so there is a
// default device that says it is none (metal-device.m), for both architectures. With MACHO_RUN_GPU=0 in the
// environment of the program there is no device and the list of devices is empty, as Metal documents for a computer
// without a GPU. The other classes are there for programs that link them; they have no methods of their own.
#include <CoreFoundation/CoreFoundation.h>
#include <objc/NSObject.h>
#include <stdlib.h>
#include <string.h>

#include "metal-device.h"

#define EXPORT __attribute__((visibility("default")))
#define EMPTY_CLASS(name)     \
  EXPORT                      \
  @interface name : NSObject  \
  @end                        \
  @implementation name        \
  @end

// The device with a reference for the caller, or nil.
static id copyDevice(void) {
  const char* gpu = getenv("MACHO_RUN_GPU");

  return gpu && !strcmp(gpu, "0") ? nil : mrunCopyNoGpuDevice();
}

EXPORT id MTLCreateSystemDefaultDevice(void) {
  return copyDevice();
}

// The caller owns the array.
EXPORT id MTLCopyAllDevices(void) {
  id device = copyDevice();
  CFArrayRef devices = CFArrayCreate(NULL, (const void**)&device, device ? 1 : 0, &kCFTypeArrayCallBacks);
  [device release];
  return (id)devices;
}

EMPTY_CLASS(MTLCompileOptions)
EMPTY_CLASS(MTLComputePipelineDescriptor)
EMPTY_CLASS(MTLFunctionConstantValues)
EMPTY_CLASS(MTLIndirectCommandBufferDescriptor)
EMPTY_CLASS(MTLTextureDescriptor)
