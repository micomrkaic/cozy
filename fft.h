/* fft.h — the discrete Fourier transform, any length (design entry 41.3). */
#ifndef COZY_FFT_H
#define COZY_FFT_H
#include <stdbool.h>
#include <stddef.h>
#include "linalg.h"

/* The transform of a[0..n) in place: forward is sum_j a[j] exp(-2 pi i j k / n),
 * inverse the same with the other sign and divided by n (numpy's and
 * Octave's convention), so that inverse(forward(a)) is a. Any n: a power of
 * two by the radix-2 algorithm, any other length by Bluestein's (the
 * transform written as a convolution, done at a power of two >= 2n - 1).
 * O(n log n) either way. Returns false if memory could not be had; a is
 * then unchanged. */
bool cozy_fft(Cplx *a, size_t n, bool inverse);

#endif
