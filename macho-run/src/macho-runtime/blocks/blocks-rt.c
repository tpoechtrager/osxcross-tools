/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* A small blocks runtime for the emulator (malloc based).
   It follows Block_private.h of the blocks runtime: the flags, the layout of
   the descriptor and of the byref structure.  The C library of the emulator
   has no blocks runtime, so a test that uses blocks links this file.  */
#include <mrun-objc.h>
#include <mrun-ptrauth.h>
#include <stdlib.h>
#include <string.h>

void *_NSConcreteStackBlock[32];
void *_NSConcreteGlobalBlock[32];
void *_NSConcreteMallocBlock[32];

const struct mrun_objc_hooks *mrun_objc_hooks;

enum
{
  BLOCK_REFCOUNT_MASK = 0xffff,
  BLOCK_NEEDS_FREE = 1 << 24,
  BLOCK_HAS_COPY_DISPOSE = 1 << 25,
  BLOCK_IS_GLOBAL = 1 << 28
};
enum
{
  FIELD_IS_OBJECT = 3,
  FIELD_IS_BLOCK = 7,
  FIELD_IS_BYREF = 8,
  FIELD_IS_WEAK = 16,
  BYREF_CALLER = 128
};

struct descriptor
{
  unsigned long reserved;
  unsigned long size;
  void (*MRUN_BLOCK_FUNCTION copy) (void *, const void *);
  void (*MRUN_BLOCK_FUNCTION dispose) (const void *);
};

struct layout
{
  void *MRUN_ISA isa;
  int flags;
  int reserved;
  void (*MRUN_BLOCK_FUNCTION invoke) (void);
  struct descriptor *descriptor;
};

struct byref
{
  void *isa;
  struct byref *forwarding;
  int flags;
  unsigned size;
  void (*MRUN_BLOCK_FUNCTION keep) (struct byref *, struct byref *);
  void (*MRUN_BLOCK_FUNCTION destroy) (struct byref *);
};

/* Threads share the blocks and the __block variables on the heap, so the
   reference count in the low bits of FLAGS changes atomically.  The other bits
   are constant once the object is on the heap.  As in libclosure, a count that
   has reached its maximum stays there, and the object is never freed.  */
static int
on_heap (const int *flags)
{
  return __atomic_load_n (flags, __ATOMIC_RELAXED) & BLOCK_NEEDS_FREE;
}

static void
add_reference (int *flags)
{
  int old = __atomic_load_n (flags, __ATOMIC_RELAXED);

  while ((old & BLOCK_REFCOUNT_MASK) != BLOCK_REFCOUNT_MASK
	 && !__atomic_compare_exchange_n (flags, &old, old + 1, 1,
					  __ATOMIC_RELAXED, __ATOMIC_RELAXED))
    ;
}

/* Nonzero if this was the last reference.  */
static int
drop_reference (int *flags)
{
  int old = __atomic_load_n (flags, __ATOMIC_RELAXED);

  while ((old & BLOCK_REFCOUNT_MASK) != BLOCK_REFCOUNT_MASK)
    if (__atomic_compare_exchange_n (flags, &old, old - 1, 1,
				     __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
      return !((old - 1) & BLOCK_REFCOUNT_MASK);
  return 0;
}

void *
_Block_copy (const void *arg)
{
  struct layout *b = (struct layout *) arg;
  if (!b)
    return 0;
  if (on_heap (&b->flags))
    {
      add_reference (&b->flags);
      return b;
    }
  if (b->flags & BLOCK_IS_GLOBAL)
    return b;
  struct layout *r = malloc (b->descriptor->size);
  if (!r)
    return 0;
  memmove ((void *) r, b, b->descriptor->size);
#ifdef __arm64e__
  r->invoke = b->invoke; /* signed for the new address */
#endif
  r->flags = (r->flags & ~BLOCK_REFCOUNT_MASK) | BLOCK_NEEDS_FREE | 1;
  r->isa = _NSConcreteMallocBlock;
  if (r->flags & BLOCK_HAS_COPY_DISPOSE)
    r->descriptor->copy (r, b);
  return r;
}

void
_Block_release (const void *arg)
{
  struct layout *b = (struct layout *) arg;
  if (!b || !on_heap (&b->flags))
    return;
  if (drop_reference (&b->flags))
    {
      if (b->flags & BLOCK_HAS_COPY_DISPOSE)
	b->descriptor->dispose (b);
      free (b);
    }
}

void
_Block_object_assign (void *dest, const void *object, const int flags)
{
  /* As in libclosure, an object or a block in a __block variable is copied as
     a plain pointer.  This is what manual reference counting expects; the code
     of ARC does not call this function for its variables.  */
  switch (flags & BYREF_CALLER ? BYREF_CALLER : flags & ~FIELD_IS_WEAK)
    {
    case FIELD_IS_OBJECT:
      {
	const struct mrun_objc_hooks *objc = __atomic_load_n (&mrun_objc_hooks, __ATOMIC_ACQUIRE);
	if (objc)
	  objc->retain ((void *) object);
	*(const void **) dest = object;
	break;
      }
    case FIELD_IS_BYREF:
      {
	struct byref *src = ((struct byref *) object)->forwarding;
	if (!on_heap (&src->flags))
	  {
	    struct byref *c = malloc (src->size);
	    memmove ((void *) c, src, src->size);
#ifdef __arm64e__
	    if (src->flags & BLOCK_HAS_COPY_DISPOSE)
	      {
		c->keep = src->keep;
		c->destroy = src->destroy;
	      }
#endif
	    /* One reference for the variable, one for the block.  */
	    c->flags = (src->flags & ~BLOCK_REFCOUNT_MASK) | BLOCK_NEEDS_FREE | 2;
	    c->forwarding = c;
	    src->forwarding = c;
	    if (src->flags & BLOCK_HAS_COPY_DISPOSE)
	      src->keep (c, src);
	    *(void **) dest = c;
	  }
	else
	  {
	    add_reference (&src->flags);
	    *(void **) dest = src;
	  }
	break;
      }
    case FIELD_IS_BLOCK:
      *(void **) dest = _Block_copy (object);
      break;
    default:
      *(const void **) dest = object;
      break;
    }
}

void
_Block_object_dispose (const void *object, const int flags)
{
  switch (flags & BYREF_CALLER ? BYREF_CALLER : flags & ~FIELD_IS_WEAK)
    {
    case FIELD_IS_OBJECT:
      {
	const struct mrun_objc_hooks *objc = __atomic_load_n (&mrun_objc_hooks, __ATOMIC_ACQUIRE);
	if (objc)
	  objc->release ((void *) object);
	break;
      }
    case FIELD_IS_BYREF:
      {
	struct byref *src = ((struct byref *) object)->forwarding;
	if (!on_heap (&src->flags))
	  break;
	if (drop_reference (&src->flags))
	  {
	    if (src->flags & BLOCK_HAS_COPY_DISPOSE)
	      src->destroy (src);
	    free (src);
	  }
	break;
      }
    case FIELD_IS_BLOCK:
      _Block_release (object);
      break;
    default:
      break;
    }
}

/* The size of a block, as libclosure's Block_size. */
size_t
Block_size (const void *arg)
{
  const struct layout *b = (const struct layout *) arg;
  return b ? b->descriptor->size : 0;
}
