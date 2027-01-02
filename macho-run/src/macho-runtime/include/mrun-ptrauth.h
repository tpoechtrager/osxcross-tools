/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Pointer authentication (arm64e). On the other architectures the macros change nothing. The keys and discriminators
   are those that Clang uses for Apple's ABI. */
#ifndef MRUN_PTRAUTH_H
#define MRUN_PTRAUTH_H
#include <stdint.h>

#if defined(__arm64e__) && __has_feature(ptrauth_calls)
#include <ptrauth.h>
/* A function pointer from the address of code. */
#define MRUN_SIGN_FUNCTION(p) ptrauth_sign_unauthenticated((void*)(p), ptrauth_key_function_pointer, 0)
/* The address of a function, or of the instruction to which a call returns. */
#define MRUN_FUNCTION_ADDRESS(p) ((uintptr_t)ptrauth_strip((void*)(p), ptrauth_key_function_pointer))
#define MRUN_RETURN_ADDRESS(p) ptrauth_strip((void*)(p), ptrauth_key_return_address)
/* The qualifiers of the function pointers in blocks, in their descriptors and in __block variables, of the isa of an
   object and of the other signed pointers in the metadata of Objective-C classes. */
#define MRUN_BLOCK_FUNCTION __ptrauth(ptrauth_key_function_pointer, 1, 0)
#define MRUN_ISA __ptrauth_objc_isa_pointer
#define MRUN_SUPERCLASS __ptrauth_objc_super_pointer
#define MRUN_CLASS_BITS void* __ptrauth(ptrauth_key_process_independent_data, 1, __ptrauth_objc_class_ro_discriminator)
#define MRUN_METHOD_LIST __ptrauth(ptrauth_key_process_independent_data, 1, 0xC310)
#define MRUN_METHOD_IMP __ptrauth_objc_method_list_imp
#else
#define MRUN_SIGN_FUNCTION(p) (p)
#define MRUN_FUNCTION_ADDRESS(p) ((uintptr_t)(p))
#define MRUN_RETURN_ADDRESS(p) (p)
#define MRUN_BLOCK_FUNCTION
#define MRUN_ISA
#define MRUN_SUPERCLASS
#define MRUN_CLASS_BITS uintptr_t
#define MRUN_METHOD_LIST
#define MRUN_METHOD_IMP
#endif
#endif
