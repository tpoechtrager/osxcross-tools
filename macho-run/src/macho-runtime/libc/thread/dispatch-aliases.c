/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The names that <dispatch/queue.h> gives these functions since the SDKs of 2023 (DISPATCH_ALIAS_V2). Declared here
   without the header, which would rename the calls too. */
extern void dispatch_assert_queue(void* queue);
extern void dispatch_assert_queue_not(void* queue);
extern void* dispatch_queue_create_with_target(const char* label, void* attr, void* target);

void mrun_dispatch_assert_queue_v2(void* queue) __asm("_dispatch_assert_queue$V2");
void mrun_dispatch_assert_queue_not_v2(void* queue) __asm("_dispatch_assert_queue_not$V2");
void* mrun_dispatch_queue_create_with_target_v2(const char* label, void* attr,
                                                void* target) __asm("_dispatch_queue_create_with_target$V2");

void mrun_dispatch_assert_queue_v2(void* queue) {
  dispatch_assert_queue(queue);
}

void mrun_dispatch_assert_queue_not_v2(void* queue) {
  dispatch_assert_queue_not(queue);
}

void* mrun_dispatch_queue_create_with_target_v2(const char* label, void* attr, void* target) {
  return dispatch_queue_create_with_target(label, attr, target);
}
