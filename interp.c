/* interp.c — one-dimensional interpolation (0.1.79, design entry 41.4).
 *
 * Six rules through the same points. Three are steps: the nearest knot (a
 * tie goes to the later one, as in Octave), the previous one, the next
 * one. One is the broken line. Two are piecewise cubics with a continuous
 * first derivative, and differ only in the slopes they take at the knots:
 *
 *   pchip   the Fritsch-Carlson slopes: a weighted harmonic mean of the two
 *           neighbouring secants where they agree in sign, zero where they
 *           do not. The curve has no extremum the data do not have.
 *   spline  the slopes that make the second derivative continuous too, with
 *           the not-a-knot end condition (the first two pieces are one
 *           cubic, and the last two): what Octave's spline and scipy's
 *           CubicSpline give. Smoother, and it overshoots at a jump.
 *
 * Both are then evaluated the same way, as a cubic in s = q - x[i] with
 * coefficients from y[i], y[i+1] and the two slopes. A query that IS a knot
 * returns that knot's y, exactly, under every rule. */
#include <math.h>
#include <stdlib.h>
#include "interp.h"

/* The piece a query belongs to: the largest i with x[i] <= q, kept inside
 * [0, n-2] so that queries beyond the ends use the end pieces. */
static size_t piece(const double *x, size_t n, double q)
{
    size_t lo = 0, hi = n - 1;                      /* x[lo] <= q < x[hi], when q is in range */
    while (hi - lo > 1) {
        size_t mid = lo + (hi - lo) / 2;
        if (x[mid] <= q) lo = mid; else hi = mid;
    }
    return lo;
}

static double sgn(double v) { return (v > 0) - (v < 0); }

/* One-sided three-point slope at an end, limited so that the shape is kept
 * (Fritsch-Carlson, as in Moler's pchip and scipy's). */
static double pchip_end(double h0, double h1, double m0, double m1)
{
    double d = ((2 * h0 + h1) * m0 - h0 * m1) / (h0 + h1);
    if (sgn(d) != sgn(m0)) return 0;
    if (sgn(m0) != sgn(m1) && fabs(d) > 3 * fabs(m0)) return 3 * m0;
    return d;
}

static void pchip_slopes(const double *x, const double *y, size_t n, size_t ys, double *d)
{
    if (n == 2) { d[0] = d[1] = (y[ys] - y[0]) / (x[1] - x[0]); return; }
    for (size_t k = 1; k + 1 < n; k++) {
        double h0 = x[k] - x[k - 1], h1 = x[k + 1] - x[k];
        double m0 = (y[k * ys] - y[(k - 1) * ys]) / h0, m1 = (y[(k + 1) * ys] - y[k * ys]) / h1;
        if (m0 != m0 || m1 != m1) { d[k] = (double)NAN; continue; }
        if (sgn(m0) * sgn(m1) <= 0) { d[k] = 0; continue; }
        double w1 = 2 * h1 + h0, w2 = h1 + 2 * h0;
        d[k] = (w1 + w2) / (w1 / m0 + w2 / m1);
    }
    double h0 = x[1] - x[0], h1 = x[2] - x[1];
    d[0] = pchip_end(h0, h1, (y[ys] - y[0]) / h0, (y[2 * ys] - y[ys]) / h1);
    h0 = x[n - 1] - x[n - 2]; h1 = x[n - 2] - x[n - 3];
    d[n - 1] = pchip_end(h0, h1, (y[(n - 1) * ys] - y[(n - 2) * ys]) / h0, (y[(n - 2) * ys] - y[(n - 3) * ys]) / h1);
}

/* A tridiagonal system by elimination with row exchanges (the not-a-knot
 * rows are not diagonally dominant, so the plain Thomas recurrence is not
 * safe). dl below, dg on, du above the diagonal; b becomes the solution.
 * du2 is the second superdiagonal that the exchanges fill in. */
static void tridiag(double *dl, double *dg, double *du, double *du2, double *b, size_t n)
{
    for (size_t k = 0; k + 1 < n; k++) du2[k] = 0;
    for (size_t k = 0; k + 1 < n; k++) {
        if (fabs(dl[k]) > fabs(dg[k])) {                   /* exchange rows k and k+1 */
            double t;
            t = dg[k]; dg[k] = dl[k]; dl[k] = t;
            t = du[k]; du[k] = dg[k + 1]; dg[k + 1] = t;
            if (k + 2 < n) { du2[k] = du[k + 1]; du[k + 1] = 0; }
            t = b[k]; b[k] = b[k + 1]; b[k + 1] = t;
        }
        double f = dl[k] / dg[k];
        dg[k + 1] -= f * du[k];
        if (k + 2 < n) du[k + 1] -= f * du2[k];
        b[k + 1] -= f * b[k];
    }
    b[n - 1] /= dg[n - 1];
    if (n >= 2) b[n - 2] = (b[n - 2] - du[n - 2] * b[n - 1]) / dg[n - 2];
    for (size_t k = n - 2; k-- > 0; ) b[k] = (b[k] - du[k] * b[k + 1] - du2[k] * b[k + 2]) / dg[k];
}

/* The slopes of the not-a-knot cubic spline: n = 2 is the line, n = 3 the
 * parabola through the three points, and from four points on the system
 *     h[i] s[i-1] + 2 (h[i-1] + h[i]) s[i] + h[i-1] s[i+1]
 *                                 = 3 (h[i] m[i-1] + h[i-1] m[i])
 * with the two end rows that make the third derivative continuous at the
 * second and the last-but-one knot. */
static bool spline_slopes(const double *x, const double *y, size_t n, size_t ys, double *s)
{
    if (n == 2) { s[0] = s[1] = (y[ys] - y[0]) / (x[1] - x[0]); return true; }
    double *w = malloc(5 * n * sizeof *w);
    if (!w) return false;
    double *dl = w, *dg = w + n, *du = w + 2 * n, *du2 = w + 3 * n, *m = w + 4 * n;
    for (size_t k = 0; k + 1 < n; k++) m[k] = (y[(k + 1) * ys] - y[k * ys]) / (x[k + 1] - x[k]);
    for (size_t k = 1; k + 1 < n; k++) {
        double h0 = x[k] - x[k - 1], h1 = x[k + 1] - x[k];
        dl[k - 1] = h1; dg[k] = 2 * (h0 + h1); du[k] = h0;
        s[k] = 3 * (h1 * m[k - 1] + h0 * m[k]);
    }
    if (n == 3) {
        dg[0] = 1; du[0] = 1; s[0] = 2 * m[0];
        dl[1] = 1; dg[2] = 1; s[2] = 2 * m[1];
    } else {
        double h0 = x[1] - x[0], h1 = x[2] - x[1], t = x[2] - x[0];
        dg[0] = h1; du[0] = t;
        s[0] = ((h0 + 2 * t) * h1 * m[0] + h0 * h0 * m[1]) / t;
        h0 = x[n - 1] - x[n - 2]; h1 = x[n - 2] - x[n - 3]; t = x[n - 1] - x[n - 3];
        dg[n - 1] = h1; dl[n - 2] = t;
        s[n - 1] = (h0 * h0 * m[n - 3] + (2 * t + h0) * h1 * m[n - 2]) / t;
    }
    tridiag(dl, dg, du, du2, s, n);
    free(w);
    return true;
}

bool cozy_interp1(const double *x, const double *y, size_t n, size_t ys,
                  const double *q, size_t nq, double *out, size_t os,
                  InterpMethod m, bool extrap, double fill)
{
    double *d = NULL;
    if (m == IM_PCHIP || m == IM_SPLINE) {
        d = malloc(n * sizeof *d);
        if (!d) return false;
        if (m == IM_PCHIP) pchip_slopes(x, y, n, ys, d);
        else if (!spline_slopes(x, y, n, ys, d)) { free(d); return false; }
    }
    for (size_t k = 0; k < nq; k++) {
        double v = q[k], r;
        bool below = v < x[0], above = v > x[n - 1];
        if (v != v) { out[k * os] = (double)NAN; continue; }
        if ((below || above) && !extrap) { out[k * os] = fill; continue; }
        size_t i = piece(x, n, v);
        if (!below && !above && v == x[i])     { out[k * os] = y[i * ys]; continue; }
        if (!below && !above && v == x[i + 1]) { out[k * os] = y[(i + 1) * ys]; continue; }
        double h = x[i + 1] - x[i], y0 = y[i * ys], y1 = y[(i + 1) * ys], s = v - x[i];
        switch (m) {
        case IM_NEAREST:  r = below ? y[0] : above ? y1 : (v - x[i] < x[i + 1] - v ? y0 : y1); break;
        case IM_PREVIOUS: r = below ? (double)NAN : above ? y1 : y0; break;
        case IM_NEXT:     r = above ? (double)NAN : below ? y0 : y1; break;
        case IM_LINEAR:   r = y0 + s * ((y1 - y0) / h); break;
        default: {
            double sec = (y1 - y0) / h;
            double c0 = (d[i] + d[i + 1] - 2 * sec) / (h * h), c1 = (3 * sec - 2 * d[i] - d[i + 1]) / h;
            r = ((c0 * s + c1) * s + d[i]) * s + y0;
        } }
        out[k * os] = r;
    }
    free(d);
    return true;
}
