/* splu.h — sparse LU for the direct solve (design entry 41.7). */
#ifndef COZY_SPLU_H
#define COZY_SPLU_H
#include <stdint.h>

/* P A Q = L U for a square real sparse A. L and U are stored by columns
 * (CSC): L unit lower triangular with its diagonal first in each column, U
 * upper triangular with its diagonal last. Row and column k of the product
 * are row p[k] and column q[k] of A. */
typedef struct {
    uint32_t n;
    uint32_t *Lp, *Li; double *Lx;
    uint32_t *Up, *Ui; double *Ux;
    uint32_t *p, *q;
} SpLU;

/* A is n x n in CSR (rowptr, colind ascending in a row, vals). Returns 0,
 * or 1 if A is singular (no acceptable pivot in some column), or 2 if
 * memory could not be had. On a nonzero return F holds nothing. */
int  splu_factor(uint32_t n, const uint32_t *rowptr, const uint32_t *colind, const double *vals, SpLU *F);
/* Solve A x = b in place: b (n entries) becomes x; work has n entries. */
void splu_solve(const SpLU *F, double *b, double *work);
/* A' y = b, in place: the transposed system from the same factors (0.2.5, for the
 * estimate of the inverse's norm). */
void splu_solve_t(const SpLU *F, double *b, double *work);
void splu_free(SpLU *F);

#endif
