/* fft.c — the discrete Fourier transform, any length (0.1.78, design entry
 * 41.3). No dependency: the language runs in the browser and builds on a
 * bare machine, so this is ours, as the linear algebra of tier0 is.
 *
 * Two algorithms. A power of two goes through the iterative radix-2
 * Cooley-Tukey transform: bit-reversal permutation, then log2(n) passes of
 * butterflies. Its twiddle factors exp(-2 pi i k / n) are each computed
 * from cos and sin directly, not by repeated multiplication, which would
 * lose a bit per step.
 *
 * Any other length goes through Bluestein's identity,
 *       j k = (j^2 + k^2 - (k - j)^2) / 2,
 * which turns the transform into a convolution of a[j] w[j] with conj(w),
 * w[k] = exp(-i pi k^2 / n), times w[k] outside: three power-of-two
 * transforms of length m >= 2n - 1. The phase of w[k] is taken from k^2
 * mod 2n, an exact integer, so that the angle handed to cos and sin is in
 * [0, 2 pi) whatever k is; k^2 itself would lose all its low digits at
 * n ~ 1e8. A prime length therefore costs about six times a power of two
 * of its size, and is as accurate.
 *
 * A third, for short lengths that are not powers of two (under 128): the
 * defining sum, n^2 terms, which is exact where the answer is (see below). */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "fft.h"

static const double TWO_PI = 6.283185307179586476925286766559;
#define DIRECT_BELOW 128        /* lengths under this that are not powers of two are summed directly */

/* exp(sign * 2 pi i k / n). The four roots on the axes are written exactly:
 * cos(pi / 2) is 6e-17 in floating point, not 0, and by how much depends on
 * the machine's libm; with them exact, the transform of integers at lengths
 * 2 and 4 is exact, and nothing the mathematics makes zero comes out as
 * dust that differs between x86, ARM and the browser. */
static Cplx root_of_unity(size_t k, size_t n, int sign)
{
    if (k == 0)     return (Cplx){  1.0, 0.0 };
    if (4 * k == n) return (Cplx){  0.0, (double)sign };
    if (2 * k == n) return (Cplx){ -1.0, 0.0 };
    if (4 * k == 3 * n) return (Cplx){ 0.0, -(double)sign };
    double ang = TWO_PI * (double)k / (double)n;
    return (Cplx){ cos(ang), sign * sin(ang) };
}

/* w[k] = exp(sign * 2 pi i k / n), k = 0 .. n/2 - 1 */
static Cplx *twiddles(size_t n, int sign)
{
    size_t h = n / 2;
    Cplx *w = malloc((h ? h : 1) * sizeof *w);
    if (!w) return nullptr;
    for (size_t k = 0; k < h; k++) w[k] = root_of_unity(k, n, sign);
    return w;
}

/* in place, n a power of two, with the n/2 twiddles of that n and sign */
static void fft_pow2(Cplx *a, size_t n, const Cplx *w)
{
    for (size_t i = 1, j = 0; i < n; i++) {             /* bit reversal */
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { Cplx t = a[i]; a[i] = a[j]; a[j] = t; }
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        size_t half = len >> 1, step = n / len;
        for (size_t i = 0; i < n; i += len)
            for (size_t j = 0; j < half; j++) {
                Cplx u = a[i + j], x = a[i + j + half], t = w[j * step];
                Cplx v = { x.re * t.re - x.im * t.im, x.re * t.im + x.im * t.re };
                a[i + j]        = (Cplx){ u.re + v.re, u.im + v.im };
                a[i + j + half] = (Cplx){ u.re - v.re, u.im - v.im };
            }
    }
}

bool cozy_fft(Cplx *a, size_t n, bool inverse)
{
    if (n <= 1) return true;
    int sign = inverse ? 1 : -1;
    if ((n & (n - 1)) == 0) {
        Cplx *w = twiddles(n, sign);
        if (!w) return false;
        fft_pow2(a, n, w);
        free(w);
    } else if (n < DIRECT_BELOW) {
        /* A short length that is not a power of two: the sum as written,
         * n^2 terms. The index j k is reduced mod n before it becomes an
         * angle, so entry 0 is the plain sum of the data (fft([1, 2, 3])[1]
         * is 6, not 6 + 1e-16 i as the convolution would leave it) and
         * the angles are exact multiples of 2 pi / n. */
        Cplx *root = malloc(n * sizeof *root), *out = malloc(n * sizeof *out);
        if (!root || !out) { free(root); free(out); return false; }
        for (size_t k = 0; k < n; k++) root[k] = root_of_unity(k, n, sign);
        for (size_t k = 0; k < n; k++) {
            double re = 0, im = 0;
            for (size_t j = 0, idx = 0; j < n; j++) {     /* idx = j k mod n */
                Cplx t = root[idx];
                re += a[j].re * t.re - a[j].im * t.im;
                im += a[j].re * t.im + a[j].im * t.re;
                idx += k; if (idx >= n) idx -= n;
            }
            out[k] = (Cplx){ re, im };
        }
        memcpy(a, out, n * sizeof *a);
        free(root); free(out);
    } else {
        size_t m = 1;
        while (m < 2 * n - 1) m <<= 1;
        Cplx *chirp = malloc(n * sizeof *chirp);
        Cplx *A = calloc(m, sizeof *A), *B = calloc(m, sizeof *B);
        Cplx *wf = twiddles(m, -1), *wi = twiddles(m, 1);
        if (!chirp || !A || !B || !wf || !wi) { free(chirp); free(A); free(B); free(wf); free(wi); return false; }
        for (size_t k = 0; k < n; k++) {
            uint64_t k2 = ((uint64_t)k * (uint64_t)k) % (2 * (uint64_t)n);   /* exact */
            double ang = TWO_PI * 0.5 * (double)k2 / (double)n;             /* pi k^2 / n, in [0, 2 pi) */
            chirp[k] = (Cplx){ cos(ang), sign * sin(ang) };
        }
        for (size_t k = 0; k < n; k++) {
            Cplx c = chirp[k];
            A[k] = (Cplx){ a[k].re * c.re - a[k].im * c.im, a[k].re * c.im + a[k].im * c.re };
            B[k] = (Cplx){ c.re, -c.im };
            if (k) B[m - k] = B[k];
        }
        fft_pow2(A, m, wf); fft_pow2(B, m, wf);
        for (size_t k = 0; k < m; k++) {
            Cplx x = A[k], y = B[k];
            A[k] = (Cplx){ x.re * y.re - x.im * y.im, x.re * y.im + x.im * y.re };
        }
        fft_pow2(A, m, wi);
        double s = 1.0 / (double)m;
        for (size_t k = 0; k < n; k++) {
            Cplx x = { A[k].re * s, A[k].im * s }, c = chirp[k];
            a[k] = (Cplx){ x.re * c.re - x.im * c.im, x.re * c.im + x.im * c.re };
        }
        free(chirp); free(A); free(B); free(wf); free(wi);
    }
    if (inverse) {
        double s = 1.0 / (double)n;
        for (size_t k = 0; k < n; k++) { a[k].re *= s; a[k].im *= s; }
    }
    return true;
}
