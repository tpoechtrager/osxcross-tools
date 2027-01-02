/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// MetalPerformanceShadersGraph.framework for a computer without a GPU: the classes are there for programs that link
// them; they have no methods of their own.
#include <objc/NSObject.h>

#define EXPORT __attribute__((visibility("default")))
#define EMPTY_CLASS(name)     \
  EXPORT                      \
  @interface name : NSObject  \
  @end                        \
  @implementation name        \
  @end

EMPTY_CLASS(MPSGraph)
EMPTY_CLASS(MPSGraphCompilationDescriptor)
EMPTY_CLASS(MPSGraphConvolution2DOpDescriptor)
EMPTY_CLASS(MPSGraphDepthwiseConvolution2DOpDescriptor)
EMPTY_CLASS(MPSGraphExecutionDescriptor)
EMPTY_CLASS(MPSGraphPooling2DOpDescriptor)
EMPTY_CLASS(MPSGraphTensorData)
