// What Foundation's sources use from the files that are not built (see foundation.sh).
// Without Foundation's headers, which declare these classes with other superclasses.
#include <objc/NSObject.h>
#include <objc/runtime.h>
#include <spawn.h>
#include <xpc/xpc.h>
#include <Block.h>
#include <compression.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <objc/objc-internal.h>

// Classes of GPL files, XPC and CFNetwork that other classes test for with isKindOfClass: or make on request. They
// are empty here: no method of them works.
#define MRUN_EMPTY_CLASS(name) \
  @interface name : NSObject   \
  @end                         \
  @implementation name         \
  @end

MRUN_EMPTY_CLASS(NSCalendarDate)
MRUN_EMPTY_CLASS(NSConnection)
MRUN_EMPTY_CLASS(NSDateInterval)
MRUN_EMPTY_CLASS(NSDistantObject)
MRUN_EMPTY_CLASS(NSHTTPURLResponse)
MRUN_EMPTY_CLASS(NSMeasurement)
MRUN_EMPTY_CLASS(NSURLConnection)
MRUN_EMPTY_CLASS(NSURLRequest)
MRUN_EMPTY_CLASS(NSUnitInformationStorage)
MRUN_EMPTY_CLASS(NSUnitTemperature)
MRUN_EMPTY_CLASS(NSUnitVolume)
MRUN_EMPTY_CLASS(NSUnkeyedPortCoder)
MRUN_EMPTY_CLASS(NSXPCCoder)

__attribute__((visibility("hidden"))) BOOL NSDOLoggingEnabled;

__attribute__((visibility("hidden"))) BOOL _NSUndoGroupIsDiscardable(id group) {
  return NO;
}

__attribute__((visibility("hidden"))) void _NSUndoGroupFoldIntoParent(id child, id parent) {
}

__attribute__((visibility("hidden"))) void instrumentObjcMessageSends(BOOL flag) {
}

// NSData's compression: there is no libcompression, so both directions fail.
__attribute__((visibility("hidden"))) size_t compression_encode_buffer(uint8_t* dst, size_t dstSize, const uint8_t* src,
                                                                       size_t srcSize, void* scratch,
                                                                       compression_algorithm algorithm) {
  return 0;
}

__attribute__((visibility("hidden"))) size_t compression_decode_buffer(uint8_t* dst, size_t dstSize, const uint8_t* src,
                                                                       size_t srcSize, void* scratch,
                                                                       compression_algorithm algorithm) {
  return 0;
}

// XPC: there is no launchd and no other services. foundation.sh does not export these names.
#define MRUN_HIDDEN __attribute__((visibility("hidden")))

const struct _xpc_type_s {
  long unused;
} _xpc_type_error;

void xpc_array_append_value(xpc_object_t array, xpc_object_t value) {
}

// Fails: there are no arrays, and no element reaches the applier.
bool xpc_array_apply(xpc_object_t array, xpc_array_applier_t applier) {
  return false;
}

size_t xpc_array_get_count(xpc_object_t array) {
  return 0;
}

xpc_connection_t xpc_connection_create_mach_service(const char* name, dispatch_queue_t queue,
                                                              uint64_t flags) {
  return NULL;
}

// Every request ends with the error that there is no connection.
void xpc_connection_send_message_with_reply(xpc_connection_t connection, xpc_object_t message,
                                                       dispatch_queue_t queue, xpc_handler_t handler) {
  xpc_handler_t reply = Block_copy(handler);
  dispatch_async(queue ? queue : dispatch_get_global_queue(0, 0), ^{
    reply((xpc_object_t)XPC_ERROR_CONNECTION_INVALID);
    Block_release(reply);
  });
}

xpc_object_t xpc_connection_send_message_with_reply_sync(xpc_connection_t connection, xpc_object_t message) {
  return (xpc_object_t)XPC_ERROR_CONNECTION_INVALID;
}

char* xpc_copy_description(xpc_object_t object) {
  return strdup("(XPC is not available)");
}

xpc_object_t xpc_dictionary_create_reply(xpc_object_t original) {
  return NULL;
}

uint64_t xpc_dictionary_get_uint64(xpc_object_t dictionary, const char* key) {
  return 0;
}

xpc_object_t xpc_dictionary_get_value(xpc_object_t dictionary, const char* key) {
  return NULL;
}

void xpc_dictionary_set_uint64(xpc_object_t dictionary, const char* key, uint64_t value) {
}

xpc_object_t xpc_retain(xpc_object_t object) {
  return object;
}

// The SDK version that the program was built with, in the encoding of LC_BUILD_VERSION: the newest, so that no
// compatibility behavior for old programs applies.
MRUN_HIDDEN uint32_t dyld_get_program_sdk_version(void) {
  return 0xffff0000;
}

// There are no launch requirements: a launch that asks for one fails (NSTask reports the error).
MRUN_HIDDEN int posix_spawnattr_setmacpolicyinfo_np(const posix_spawnattr_t* attr, const char* name, void* data,
                                                    size_t size) {
  return data && size ? ENOTSUP : 0;
}
