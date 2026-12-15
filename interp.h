/* interp.h — one-dimensional interpolation (design entry 41.4). */
#ifndef COZY_INTERP_H
#define COZY_INTERP_H
#include <stdbool.h>
#include <stddef.h>

typedef enum { IM_LINEAR, IM_NEAREST, IM_PREVIOUS, IM_NEXT, IM_PCHIP, IM_SPLINE } InterpMethod;

/* The interpolant through (x[k], y[k * ystride]), k < n, evaluated at
 * q[0..nq) into out[k * ostride]. x must be finite and strictly increasing
 * and n >= 2: the caller checks. A query outside [x[0], x[n-1]] gets fill,
 * or with extrap the end piece continued (the step methods give the end
 * value on the side where one exists). A nan query gives nan.
 * Returns false if memory could not be had. */
bool cozy_interp1(const double *x, const double *y, size_t n, size_t ystride,
                  const double *q, size_t nq, double *out, size_t ostride,
                  InterpMethod m, bool extrap, double fill);

#endif
