/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// MetalPerformanceShaders.framework for a computer without a GPU: no device supports it. The classes are there for
// programs that link them; they have no methods of their own.
#include <objc/NSObject.h>

#define EXPORT __attribute__((visibility("default")))
#define EMPTY_CLASS(name)     \
  EXPORT                      \
  @interface name : NSObject  \
  @end                        \
  @implementation name        \
  @end

EXPORT BOOL MPSSupportsMTLDevice(id device) {
  return NO;
}

EMPTY_CLASS(MPSImageConvolution)
EMPTY_CLASS(MPSImageGaussianBlur)
EMPTY_CLASS(MPSMatrix)
EMPTY_CLASS(MPSMatrixDescriptor)
EMPTY_CLASS(MPSMatrixMultiplication)
