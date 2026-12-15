/* tensor.c — see tensor.h. Each function walks the destination (or the
 * selection) with an odometer and keeps the matching offset in the other
 * buffer by addition: no index is multiplied out per element. */
#include "tensor.h"

static void strides(const uint32_t *dims, uint32_t rank, size_t *s)
{
    size_t acc = 1;
    for (uint32_t k = rank; k-- > 0; ) { s[k] = acc; acc *= dims[k]; }
}

void ten_permute(const double *src, const uint32_t *dims, uint32_t rank, const uint32_t *perm, double *dst)
{
    size_t s[TEN_MAX_RANK] = { 0 }, step[TEN_MAX_RANK] = { 0 }, n = 1;
    uint32_t ext[TEN_MAX_RANK] = { 0 }, at[TEN_MAX_RANK] = { 0 };
    strides(dims, rank, s);
    for (uint32_t k = 0; k < rank; k++) { ext[k] = dims[perm[k]]; step[k] = s[perm[k]]; n *= dims[k]; }
    size_t off = 0;
    for (size_t i = 0; i < n; i++) {
        dst[i] = src[off];
        for (uint32_t k = rank; k-- > 0; ) {           /* advance the destination's index, last axis first */
            if (++at[k] < ext[k]) { off += step[k]; break; }
            off -= (size_t)(ext[k] - 1) * step[k];
            at[k] = 0;
        }
    }
}

void ten_trace(const double *src, const uint32_t *dims, uint32_t rank, uint32_t a, uint32_t b, double *dst)
{
    size_t s[TEN_MAX_RANK] = { 0 }, step[TEN_MAX_RANK] = { 0 }, n = 1;
    uint32_t ext[TEN_MAX_RANK] = { 0 }, at[TEN_MAX_RANK] = { 0 }, m = 0;
    strides(dims, rank, s);
    for (uint32_t k = 0; k < rank; k++)
        if (k != a && k != b) { ext[m] = dims[k]; step[m] = s[k]; n *= dims[k]; m++; }
    size_t diag = s[a] + s[b], off = 0;
    for (size_t i = 0; i < n; i++) {
        double sum = 0.0;
        for (uint32_t d = 0; d < dims[a]; d++) sum += src[off + d * diag];
        dst[i] = sum;
        for (uint32_t k = m; k-- > 0; ) {
            if (++at[k] < ext[k]) { off += step[k]; break; }
            off -= (size_t)(ext[k] - 1) * step[k];
            at[k] = 0;
        }
    }
}

/* the offset of the selection's current element, from its index */
static size_t sel_off(const size_t *s, uint32_t rank, const int64_t *const *sel, const size_t *at)
{
    size_t off = 0;
    for (uint32_t k = 0; k < rank; k++) off += (size_t)sel[k][at[k]] * s[k];
    return off;
}

void ten_gather(const double *src, const uint32_t *dims, uint32_t rank,
                const int64_t *const *sel, const size_t *cnt, double *dst)
{
    size_t s[TEN_MAX_RANK] = { 0 }, at[TEN_MAX_RANK] = { 0 }, n = 1;
    strides(dims, rank, s);
    for (uint32_t k = 0; k < rank; k++) n *= cnt[k];
    for (size_t i = 0; i < n; i++) {
        dst[i] = src[sel_off(s, rank, sel, at)];
        for (uint32_t k = rank; k-- > 0; ) { if (++at[k] < cnt[k]) break; at[k] = 0; }
    }
}

void ten_scatter(double *dst, const uint32_t *dims, uint32_t rank,
                 const int64_t *const *sel, const size_t *cnt, const double *src, bool one)
{
    size_t s[TEN_MAX_RANK] = { 0 }, at[TEN_MAX_RANK] = { 0 }, n = 1;
    strides(dims, rank, s);
    for (uint32_t k = 0; k < rank; k++) n *= cnt[k];
    for (size_t i = 0; i < n; i++) {
        dst[sel_off(s, rank, sel, at)] = one ? *src : src[i];
        for (uint32_t k = rank; k-- > 0; ) { if (++at[k] < cnt[k]) break; at[k] = 0; }
    }
}
