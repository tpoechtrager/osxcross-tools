/* A small blocks runtime for the emulator (single thread, malloc based).
   It follows Block_private.h of the blocks runtime: the flags, the layout of
   the descriptor and of the byref structure.  The C library of the emulator
   has no blocks runtime, so a test that uses blocks links this file.  */
#include <emu-ptrauth.h>
#include <stdlib.h>
#include <string.h>

void *_NSConcreteStackBlock[32];
void *_NSConcreteGlobalBlock[32];
void *_NSConcreteMallocBlock[32];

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
  void (*EMU_BLOCK_FUNCTION copy) (void *, const void *);
  void (*EMU_BLOCK_FUNCTION dispose) (const void *);
};

struct layout
{
  void *EMU_ISA isa;
  int flags;
  int reserved;
  void (*EMU_BLOCK_FUNCTION invoke) (void);
  struct descriptor *descriptor;
};

struct byref
{
  void *isa;
  struct byref *forwarding;
  int flags;
  unsigned size;
  void (*EMU_BLOCK_FUNCTION keep) (struct byref *, struct byref *);
  void (*EMU_BLOCK_FUNCTION destroy) (struct byref *);
};

void *
_Block_copy (const void *arg)
{
  struct layout *b = (struct layout *) arg;
  if (!b)
    return 0;
  if (b->flags & BLOCK_NEEDS_FREE)
    {
      b->flags++;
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
  if (!b || !(b->flags & BLOCK_NEEDS_FREE))
    return;
  if ((--b->flags & BLOCK_REFCOUNT_MASK) == 0)
    {
      if (b->flags & BLOCK_HAS_COPY_DISPOSE)
	b->descriptor->dispose (b);
      free (b);
    }
}

void
_Block_object_assign (void *dest, const void *object, const int flags)
{
  switch (flags & ~(FIELD_IS_WEAK | BYREF_CALLER))
    {
    case FIELD_IS_BYREF:
      {
	struct byref *src = ((struct byref *) object)->forwarding;
	if (!(src->flags & BLOCK_NEEDS_FREE))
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
	    src->flags++;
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
  switch (flags & ~(FIELD_IS_WEAK | BYREF_CALLER))
    {
    case FIELD_IS_BYREF:
      {
	struct byref *src = ((struct byref *) object)->forwarding;
	if (!(src->flags & BLOCK_NEEDS_FREE))
	  break;
	if ((--src->flags & BLOCK_REFCOUNT_MASK) == 0)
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
