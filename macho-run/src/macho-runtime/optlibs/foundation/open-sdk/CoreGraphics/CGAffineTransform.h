/* For an SDK without this header: the type only, as Foundation's NSValue needs it. */
#ifndef MRUN_CGAFFINETRANSFORM_H
#define MRUN_CGAFFINETRANSFORM_H
#include <CoreGraphics/CGGeometry.h>
typedef struct CGAffineTransform {
  CGFloat a, b, c, d;
  CGFloat tx, ty;
} CGAffineTransform;
#endif
