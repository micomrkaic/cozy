/* tensor.h — the kernels of the tensor kind (design entries 6 and 41.9).
 *
 * A tensor is doubles in row-major order (the last index runs fastest) and
 * a list of extents. These functions work on raw buffers: no Interp, no
 * Value, nothing that can fail. eval.c validates, allocates and marshals.
 * Contraction between two operands is not here: it is two calls of
 * ten_permute and one matrix product, and the matrix product is linalg's. */
#ifndef COZY_TENSOR_H
#define COZY_TENSOR_H
#include <stddef.h>
#include <stdint.h>

#ifndef TEN_MAX_RANK
#define TEN_MAX_RANK 8
#endif

/* dst = src with its axes reordered: axis k of dst is axis perm[k] of src */
void ten_permute(const double *src, const uint32_t *dims, uint32_t rank, const uint32_t *perm, double *dst);
/* dst = src summed over the diagonal of axes a and b (a != b, equal extents); the other axes remain, in order */
void ten_trace(const double *src, const uint32_t *dims, uint32_t rank, uint32_t a, uint32_t b, double *dst);
/* dst = the elements of src at sel[k][0..cnt[k]) on each axis k (positions from 0), row-major */
void ten_gather(const double *src, const uint32_t *dims, uint32_t rank,
                const int64_t *const *sel, const size_t *cnt, double *dst);
/* the reverse: those elements of dst are set from src in turn, or all to *src when one is true */
void ten_scatter(double *dst, const uint32_t *dims, uint32_t rank,
                 const int64_t *const *sel, const size_t *cnt, const double *src, bool one);
#endif
