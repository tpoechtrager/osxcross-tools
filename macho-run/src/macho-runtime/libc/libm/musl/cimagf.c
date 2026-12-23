#include "complex_impl.h"

float (cimagf)(float complex z)
{
	return __imag__ z;
}
