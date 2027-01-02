/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// OpenCL.framework for a computer without a GPU: one can ask for platforms and devices, and there are none. No object can
// be created, so every other function gets a handle that is not valid and fails with the error for it. This is the core
// API of OpenCL 1.2.
#include <OpenCL/opencl.h>

#define EXPORT __attribute__((visibility("default")))

// A function that fails with ERROR.
#define FAIL(name, error, parameters) \
  EXPORT cl_int name parameters { return error; }

// A function that creates an object: no handle, and ERROR where the caller wants to know.
#define NO_OBJECT(type, name, error, parameters) \
  EXPORT type name parameters {                  \
    if (errcode_ret)                             \
      *errcode_ret = error;                      \
    return NULL;                                 \
  }

EXPORT cl_int clGetPlatformIDs(cl_uint num_entries, cl_platform_id* platforms, cl_uint* num_platforms) {
  if ((!num_entries && platforms) || (!platforms && !num_platforms))
    return CL_INVALID_VALUE;

  if (num_platforms)
    *num_platforms = 0;

  return CL_SUCCESS;
}

// A caller may pass no platform, which then is that of the system.
EXPORT cl_int clGetDeviceIDs(cl_platform_id platform, cl_device_type type, cl_uint num_entries, cl_device_id* devices,
                             cl_uint* num_devices) {
  (void)type;

  if (platform)
    return CL_INVALID_PLATFORM;

  if ((!num_entries && devices) || (!devices && !num_devices))
    return CL_INVALID_VALUE;

  if (num_devices)
    *num_devices = 0;

  return CL_DEVICE_NOT_FOUND;
}

FAIL(clGetPlatformInfo, CL_INVALID_PLATFORM,
     (cl_platform_id platform, cl_platform_info name, size_t size, void* value, size_t* size_ret))
FAIL(clUnloadPlatformCompiler, CL_INVALID_PLATFORM, (cl_platform_id platform))
FAIL(clUnloadCompiler, CL_SUCCESS, (void))
EXPORT void* clGetExtensionFunctionAddressForPlatform(cl_platform_id platform, const char* name) {
  return NULL;
}
EXPORT void* clGetExtensionFunctionAddress(const char* name) {
  return NULL;
}

FAIL(clGetDeviceInfo, CL_INVALID_DEVICE,
     (cl_device_id device, cl_device_info name, size_t size, void* value, size_t* size_ret))
FAIL(clCreateSubDevices, CL_INVALID_DEVICE,
     (cl_device_id device, const cl_device_partition_property* properties, cl_uint num_devices, cl_device_id* devices,
      cl_uint* num_devices_ret))
FAIL(clRetainDevice, CL_INVALID_DEVICE, (cl_device_id device))
FAIL(clReleaseDevice, CL_INVALID_DEVICE, (cl_device_id device))

EXPORT cl_context clCreateContext(const cl_context_properties* properties, cl_uint num_devices,
                                  const cl_device_id* devices,
                                  void(CL_CALLBACK* notify)(const char*, const void*, size_t, void*), void* user_data,
                                  cl_int* errcode_ret) {
  if (errcode_ret)
    *errcode_ret = !devices || !num_devices || (!notify && user_data) ? CL_INVALID_VALUE : CL_INVALID_DEVICE;

  return NULL;
}
NO_OBJECT(cl_context, clCreateContextFromType, CL_DEVICE_NOT_FOUND,
          (const cl_context_properties* properties, cl_device_type type,
           void(CL_CALLBACK* notify)(const char*, const void*, size_t, void*), void* user_data, cl_int* errcode_ret))
FAIL(clRetainContext, CL_INVALID_CONTEXT, (cl_context context))
FAIL(clReleaseContext, CL_INVALID_CONTEXT, (cl_context context))
FAIL(clGetContextInfo, CL_INVALID_CONTEXT,
     (cl_context context, cl_context_info name, size_t size, void* value, size_t* size_ret))

NO_OBJECT(cl_command_queue, clCreateCommandQueue, CL_INVALID_CONTEXT,
          (cl_context context, cl_device_id device, cl_command_queue_properties properties, cl_int* errcode_ret))
FAIL(clRetainCommandQueue, CL_INVALID_COMMAND_QUEUE, (cl_command_queue queue))
FAIL(clReleaseCommandQueue, CL_INVALID_COMMAND_QUEUE, (cl_command_queue queue))
FAIL(clGetCommandQueueInfo, CL_INVALID_COMMAND_QUEUE,
     (cl_command_queue queue, cl_command_queue_info name, size_t size, void* value, size_t* size_ret))
FAIL(clSetCommandQueueProperty, CL_INVALID_COMMAND_QUEUE,
     (cl_command_queue queue, cl_command_queue_properties properties, cl_bool enable, cl_command_queue_properties* old))
FAIL(clFlush, CL_INVALID_COMMAND_QUEUE, (cl_command_queue queue))
FAIL(clFinish, CL_INVALID_COMMAND_QUEUE, (cl_command_queue queue))

NO_OBJECT(cl_mem, clCreateBuffer, CL_INVALID_CONTEXT,
          (cl_context context, cl_mem_flags flags, size_t size, void* host_ptr, cl_int* errcode_ret))
NO_OBJECT(cl_mem, clCreateSubBuffer, CL_INVALID_MEM_OBJECT,
          (cl_mem buffer, cl_mem_flags flags, cl_buffer_create_type type, const void* info, cl_int* errcode_ret))
NO_OBJECT(cl_mem, clCreateImage, CL_INVALID_CONTEXT,
          (cl_context context, cl_mem_flags flags, const cl_image_format* format, const cl_image_desc* desc,
           void* host_ptr, cl_int* errcode_ret))
NO_OBJECT(cl_mem, clCreateImage2D, CL_INVALID_CONTEXT,
          (cl_context context, cl_mem_flags flags, const cl_image_format* format, size_t width, size_t height,
           size_t row_pitch, void* host_ptr, cl_int* errcode_ret))
NO_OBJECT(cl_mem, clCreateImage3D, CL_INVALID_CONTEXT,
          (cl_context context, cl_mem_flags flags, const cl_image_format* format, size_t width, size_t height,
           size_t depth, size_t row_pitch, size_t slice_pitch, void* host_ptr, cl_int* errcode_ret))
FAIL(clRetainMemObject, CL_INVALID_MEM_OBJECT, (cl_mem object))
FAIL(clReleaseMemObject, CL_INVALID_MEM_OBJECT, (cl_mem object))
FAIL(clGetMemObjectInfo, CL_INVALID_MEM_OBJECT,
     (cl_mem object, cl_mem_info name, size_t size, void* value, size_t* size_ret))
FAIL(clGetImageInfo, CL_INVALID_MEM_OBJECT,
     (cl_mem image, cl_image_info name, size_t size, void* value, size_t* size_ret))
FAIL(clGetSupportedImageFormats, CL_INVALID_CONTEXT,
     (cl_context context, cl_mem_flags flags, cl_mem_object_type type, cl_uint num_entries, cl_image_format* formats,
      cl_uint* num_formats))
FAIL(clSetMemObjectDestructorCallback, CL_INVALID_MEM_OBJECT,
     (cl_mem object, void(CL_CALLBACK* notify)(cl_mem, void*), void* user_data))

NO_OBJECT(cl_sampler, clCreateSampler, CL_INVALID_CONTEXT,
          (cl_context context, cl_bool normalized, cl_addressing_mode addressing, cl_filter_mode filter,
           cl_int* errcode_ret))
FAIL(clRetainSampler, CL_INVALID_SAMPLER, (cl_sampler sampler))
FAIL(clReleaseSampler, CL_INVALID_SAMPLER, (cl_sampler sampler))
FAIL(clGetSamplerInfo, CL_INVALID_SAMPLER,
     (cl_sampler sampler, cl_sampler_info name, size_t size, void* value, size_t* size_ret))

NO_OBJECT(cl_program, clCreateProgramWithSource, CL_INVALID_CONTEXT,
          (cl_context context, cl_uint count, const char** strings, const size_t* lengths, cl_int* errcode_ret))
NO_OBJECT(cl_program, clCreateProgramWithBinary, CL_INVALID_CONTEXT,
          (cl_context context, cl_uint num_devices, const cl_device_id* devices, const size_t* lengths,
           const unsigned char** binaries, cl_int* binary_status, cl_int* errcode_ret))
NO_OBJECT(cl_program, clCreateProgramWithBuiltInKernels, CL_INVALID_CONTEXT,
          (cl_context context, cl_uint num_devices, const cl_device_id* devices, const char* names,
           cl_int* errcode_ret))
NO_OBJECT(cl_program, clLinkProgram, CL_INVALID_CONTEXT,
          (cl_context context, cl_uint num_devices, const cl_device_id* devices, const char* options,
           cl_uint num_programs, const cl_program* programs, void(CL_CALLBACK* notify)(cl_program, void*),
           void* user_data, cl_int* errcode_ret))
FAIL(clRetainProgram, CL_INVALID_PROGRAM, (cl_program program))
FAIL(clReleaseProgram, CL_INVALID_PROGRAM, (cl_program program))
FAIL(clBuildProgram, CL_INVALID_PROGRAM,
     (cl_program program, cl_uint num_devices, const cl_device_id* devices, const char* options,
      void(CL_CALLBACK* notify)(cl_program, void*), void* user_data))
FAIL(clCompileProgram, CL_INVALID_PROGRAM,
     (cl_program program, cl_uint num_devices, const cl_device_id* devices, const char* options, cl_uint num_headers,
      const cl_program* headers, const char** header_names, void(CL_CALLBACK* notify)(cl_program, void*),
      void* user_data))
FAIL(clGetProgramInfo, CL_INVALID_PROGRAM,
     (cl_program program, cl_program_info name, size_t size, void* value, size_t* size_ret))
FAIL(clGetProgramBuildInfo, CL_INVALID_PROGRAM,
     (cl_program program, cl_device_id device, cl_program_build_info name, size_t size, void* value, size_t* size_ret))

NO_OBJECT(cl_kernel, clCreateKernel, CL_INVALID_PROGRAM,
          (cl_program program, const char* name, cl_int* errcode_ret))
FAIL(clCreateKernelsInProgram, CL_INVALID_PROGRAM,
     (cl_program program, cl_uint num_kernels, cl_kernel* kernels, cl_uint* num_kernels_ret))
FAIL(clRetainKernel, CL_INVALID_KERNEL, (cl_kernel kernel))
FAIL(clReleaseKernel, CL_INVALID_KERNEL, (cl_kernel kernel))
FAIL(clSetKernelArg, CL_INVALID_KERNEL, (cl_kernel kernel, cl_uint index, size_t size, const void* value))
FAIL(clGetKernelInfo, CL_INVALID_KERNEL,
     (cl_kernel kernel, cl_kernel_info name, size_t size, void* value, size_t* size_ret))
FAIL(clGetKernelArgInfo, CL_INVALID_KERNEL,
     (cl_kernel kernel, cl_uint index, cl_kernel_arg_info name, size_t size, void* value, size_t* size_ret))
FAIL(clGetKernelWorkGroupInfo, CL_INVALID_KERNEL,
     (cl_kernel kernel, cl_device_id device, cl_kernel_work_group_info name, size_t size, void* value,
      size_t* size_ret))

NO_OBJECT(cl_event, clCreateUserEvent, CL_INVALID_CONTEXT, (cl_context context, cl_int* errcode_ret))
FAIL(clWaitForEvents, num_events && event_list ? CL_INVALID_EVENT : CL_INVALID_VALUE,
     (cl_uint num_events, const cl_event* event_list))
FAIL(clGetEventInfo, CL_INVALID_EVENT,
     (cl_event event, cl_event_info name, size_t size, void* value, size_t* size_ret))
FAIL(clGetEventProfilingInfo, CL_INVALID_EVENT,
     (cl_event event, cl_profiling_info name, size_t size, void* value, size_t* size_ret))
FAIL(clRetainEvent, CL_INVALID_EVENT, (cl_event event))
FAIL(clReleaseEvent, CL_INVALID_EVENT, (cl_event event))
FAIL(clSetUserEventStatus, CL_INVALID_EVENT, (cl_event event, cl_int status))
FAIL(clSetEventCallback, CL_INVALID_EVENT,
     (cl_event event, cl_int type, void(CL_CALLBACK* notify)(cl_event, cl_int, void*), void* user_data))

// The functions that put a command into a queue.
#define ENQUEUE(name, ...) FAIL(name, CL_INVALID_COMMAND_QUEUE, (cl_command_queue queue, __VA_ARGS__))
#define WAIT_LIST cl_uint num_events, const cl_event *event_list, cl_event *event

ENQUEUE(clEnqueueReadBuffer, cl_mem buffer, cl_bool blocking, size_t offset, size_t size, void* ptr, WAIT_LIST)
ENQUEUE(clEnqueueReadBufferRect, cl_mem buffer, cl_bool blocking, const size_t* buffer_origin,
        const size_t* host_origin, const size_t* region, size_t buffer_row_pitch, size_t buffer_slice_pitch,
        size_t host_row_pitch, size_t host_slice_pitch, void* ptr, WAIT_LIST)
ENQUEUE(clEnqueueWriteBuffer, cl_mem buffer, cl_bool blocking, size_t offset, size_t size, const void* ptr, WAIT_LIST)
ENQUEUE(clEnqueueWriteBufferRect, cl_mem buffer, cl_bool blocking, const size_t* buffer_origin,
        const size_t* host_origin, const size_t* region, size_t buffer_row_pitch, size_t buffer_slice_pitch,
        size_t host_row_pitch, size_t host_slice_pitch, const void* ptr, WAIT_LIST)
ENQUEUE(clEnqueueFillBuffer, cl_mem buffer, const void* pattern, size_t pattern_size, size_t offset, size_t size,
        WAIT_LIST)
ENQUEUE(clEnqueueCopyBuffer, cl_mem source, cl_mem destination, size_t source_offset, size_t destination_offset,
        size_t size, WAIT_LIST)
ENQUEUE(clEnqueueCopyBufferRect, cl_mem source, cl_mem destination, const size_t* source_origin,
        const size_t* destination_origin, const size_t* region, size_t source_row_pitch, size_t source_slice_pitch,
        size_t destination_row_pitch, size_t destination_slice_pitch, WAIT_LIST)
ENQUEUE(clEnqueueReadImage, cl_mem image, cl_bool blocking, const size_t* origin, const size_t* region,
        size_t row_pitch, size_t slice_pitch, void* ptr, WAIT_LIST)
ENQUEUE(clEnqueueWriteImage, cl_mem image, cl_bool blocking, const size_t* origin, const size_t* region,
        size_t row_pitch, size_t slice_pitch, const void* ptr, WAIT_LIST)
ENQUEUE(clEnqueueFillImage, cl_mem image, const void* color, const size_t* origin, const size_t* region, WAIT_LIST)
ENQUEUE(clEnqueueCopyImage, cl_mem source, cl_mem destination, const size_t* source_origin,
        const size_t* destination_origin, const size_t* region, WAIT_LIST)
ENQUEUE(clEnqueueCopyImageToBuffer, cl_mem image, cl_mem buffer, const size_t* origin, const size_t* region,
        size_t offset, WAIT_LIST)
ENQUEUE(clEnqueueCopyBufferToImage, cl_mem buffer, cl_mem image, size_t offset, const size_t* origin,
        const size_t* region, WAIT_LIST)
ENQUEUE(clEnqueueUnmapMemObject, cl_mem object, void* ptr, WAIT_LIST)
ENQUEUE(clEnqueueMigrateMemObjects, cl_uint num_objects, const cl_mem* objects, cl_mem_migration_flags flags,
        WAIT_LIST)
ENQUEUE(clEnqueueNDRangeKernel, cl_kernel kernel, cl_uint dimensions, const size_t* offset, const size_t* global_size,
        const size_t* local_size, WAIT_LIST)
ENQUEUE(clEnqueueTask, cl_kernel kernel, WAIT_LIST)
ENQUEUE(clEnqueueNativeKernel, void(CL_CALLBACK* function)(void*), void* args, size_t args_size, cl_uint num_objects,
        const cl_mem* objects, const void** locations, WAIT_LIST)
ENQUEUE(clEnqueueMarkerWithWaitList, WAIT_LIST)
ENQUEUE(clEnqueueBarrierWithWaitList, WAIT_LIST)
ENQUEUE(clEnqueueMarker, cl_event* event)
ENQUEUE(clEnqueueWaitForEvents, cl_uint num_events, const cl_event* event_list)
FAIL(clEnqueueBarrier, CL_INVALID_COMMAND_QUEUE, (cl_command_queue queue))

NO_OBJECT(void*, clEnqueueMapBuffer, CL_INVALID_COMMAND_QUEUE,
          (cl_command_queue queue, cl_mem buffer, cl_bool blocking, cl_map_flags flags, size_t offset, size_t size,
           WAIT_LIST, cl_int* errcode_ret))
NO_OBJECT(void*, clEnqueueMapImage, CL_INVALID_COMMAND_QUEUE,
          (cl_command_queue queue, cl_mem image, cl_bool blocking, cl_map_flags flags, const size_t* origin,
           const size_t* region, size_t* row_pitch, size_t* slice_pitch, WAIT_LIST, cl_int* errcode_ret))
