/* splu.c — sparse LU with partial pivoting (0.1.82, design entry 41.7).
 *
 * The method of Gilbert and Peierls, as in Davis's CSparse: the factors are
 * built a column at a time, and column k costs time proportional to the
 * arithmetic it does, because the nonzero pattern of the triangular solve
 * L x = A(:, k) is found first (a depth-first search of L's graph from the
 * nonzeros of A(:, k)) and only those entries are touched.
 *
 * Two choices decide how much the factors fill in.
 *   The column order q is reverse Cuthill-McKee on the pattern of A + A':
 *   a breadth-first numbering that keeps the nonzeros near the diagonal, so
 *   that fill stays inside the band. It is not the best ordering known
 *   (minimum degree and nested dissection fill less on two- and
 *   three-dimensional grids), but it is seventy lines and never bad.
 *   The pivot in column k is the diagonal entry of the reordered matrix if
 *   it is at least a tenth of the largest candidate (threshold pivoting),
 *   else the largest: this keeps the symmetric ordering where it is
 *   numerically safe and gives it up where it is not.
 *
 * Real matrices only. No dependency. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "splu.h"

#define PIVOT_TOL 0.1

/* ---- reverse Cuthill-McKee on the pattern of A + A' ------------------------ */
static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}
/* The neighbours of each node in the symmetrized pattern, without the node
 * itself and without repeats: adjp (n + 1), adj. Returns 0 on no memory. */
static int sym_pattern(uint32_t n, const uint32_t *rp, const uint32_t *ci, uint32_t **adjp_out, uint32_t **adj_out)
{
    size_t nnz = rp[n];
    uint32_t *cnt = calloc((size_t)n + 1, sizeof *cnt);
    uint32_t *adjp = malloc(((size_t)n + 1) * sizeof *adjp);
    uint32_t *adj = malloc((2 * nnz + 1) * sizeof *adj);
    if (!cnt || !adjp || !adj) { free(cnt); free(adjp); free(adj); return 0; }
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t p = rp[i]; p < rp[i + 1]; p++)
            if (ci[p] != i) { cnt[i]++; cnt[ci[p]]++; }
    adjp[0] = 0;
    for (uint32_t i = 0; i < n; i++) adjp[i + 1] = adjp[i] + cnt[i];
    for (uint32_t i = 0; i < n; i++) cnt[i] = adjp[i];
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t p = rp[i]; p < rp[i + 1]; p++)
            if (ci[p] != i) { adj[cnt[i]++] = ci[p]; adj[cnt[ci[p]]++] = i; }
    /* sort each list and drop the repeats (an entry present in A and in A') */
    uint32_t w = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t a = adjp[i], b = adjp[i + 1];
        qsort(adj + a, b - a, sizeof *adj, cmp_u32);
        adjp[i] = w;
        for (uint32_t p = a; p < b; p++)
            if (p == a || adj[p] != adj[p - 1]) adj[w++] = adj[p];
    }
    adjp[n] = w;
    free(cnt);
    *adjp_out = adjp; *adj_out = adj;
    return 1;
}
/* q[k] = the node numbered k. Each connected component starts from a node
 * of least degree, moved to the far end of the component by two sweeps (a
 * cheap pseudo-peripheral node); neighbours are taken in order of degree;
 * the whole numbering is reversed at the end. */
static int rcm(uint32_t n, const uint32_t *rp, const uint32_t *ci, uint32_t *q)
{
    uint32_t *adjp, *adj;
    if (!sym_pattern(n, rp, ci, &adjp, &adj)) return 0;
    uint32_t *deg = malloc(((size_t)n + 1) * sizeof *deg), *level = malloc(((size_t)n + 1) * sizeof *level);
    uint8_t *seen = calloc((size_t)n + 1, 1);
    if (!deg || !level || !seen) { free(adjp); free(adj); free(deg); free(level); free(seen); return 0; }
    for (uint32_t i = 0; i < n; i++) deg[i] = adjp[i + 1] - adjp[i];
    uint32_t done = 0;
    for (uint32_t s0 = 0; s0 < n; s0++) {
        if (seen[s0]) continue;
        uint32_t start = s0;
        for (int sweep = 0; sweep < 2; sweep++) {             /* walk to the far end, twice */
            uint32_t head = done, tail = done;
            q[tail++] = start; level[start] = 0;
            for (uint32_t k = done; k < tail; k++) seen[q[k]] = 2;
            while (head < tail) {
                uint32_t u = q[head++];
                for (uint32_t p = adjp[u]; p < adjp[u + 1]; p++)
                    if (!seen[adj[p]]) { seen[adj[p]] = 2; level[adj[p]] = level[u] + 1; q[tail++] = adj[p]; }
            }
            uint32_t far = q[tail - 1];
            for (uint32_t k = done; k < tail; k++)            /* among the last level, the least degree */
                if (level[q[k]] == level[far] && deg[q[k]] < deg[far]) far = q[k];
            for (uint32_t k = done; k < tail; k++) seen[q[k]] = 0;
            start = far;
        }
        uint32_t head = done, tail = done;                     /* the numbering itself */
        q[tail++] = start; seen[start] = 1;
        while (head < tail) {
            uint32_t u = q[head++], first = tail;
            for (uint32_t p = adjp[u]; p < adjp[u + 1]; p++)
                if (!seen[adj[p]]) { seen[adj[p]] = 1; q[tail++] = adj[p]; }
            for (uint32_t a = first + 1; a < tail; a++) {      /* insertion sort of the new ones by degree */
                uint32_t v = q[a], b = a;
                while (b > first && deg[q[b - 1]] > deg[v]) { q[b] = q[b - 1]; b--; }
                q[b] = v;
            }
        }
        done = tail;
    }
    for (uint32_t a = 0, b = n ? n - 1 : 0; a < b; a++, b--) { uint32_t t = q[a]; q[a] = q[b]; q[b] = t; }
    free(adjp); free(adj); free(deg); free(level); free(seen);
    return 1;
}

/* ---- the factorization --------------------------------------------------------- */
/* Depth-first search of L's graph from row j (rows are in A's numbering
 * until the end; pinv[row] is the column of L that row pivots, or -1).
 * Finished nodes are pushed below top; the search stack is the bottom of
 * xi and pstack remembers where each node's scan paused. */
static uint32_t dfs(uint32_t j, const uint32_t *Lp, const uint32_t *Li, uint32_t top,
                    uint32_t *xi, uint32_t *pstack, const int64_t *pinv, uint32_t *mark, uint32_t stamp)
{
    int64_t head = 0;
    xi[0] = j;
    while (head >= 0) {
        j = xi[head];
        int64_t col = pinv[j];
        if (mark[j] != stamp) { mark[j] = stamp; pstack[head] = col < 0 ? 0 : Lp[col]; }
        int finished = 1;
        uint32_t end = col < 0 ? 0 : Lp[col + 1];
        for (uint32_t p = pstack[head]; p < end; p++) {
            uint32_t i = Li[p];
            if (mark[i] == stamp) continue;
            pstack[head] = p;
            xi[++head] = i;
            finished = 0;
            break;
        }
        if (finished) { head--; xi[--top] = j; }
    }
    return top;
}

void splu_free(SpLU *F)
{
    free(F->Lp); free(F->Li); free(F->Lx); free(F->Up); free(F->Ui); free(F->Ux); free(F->p); free(F->q);
    memset(F, 0, sizeof *F);
}

static int grow(uint32_t **ind, double **val, size_t *cap, size_t need)
{
    if (need <= *cap) return 1;
    size_t nc = *cap * 2 > need ? *cap * 2 : need;
    uint32_t *ni = realloc(*ind, nc * sizeof **ind);
    if (!ni) return 0;
    *ind = ni;
    double *nv = realloc(*val, nc * sizeof **val);
    if (!nv) return 0;
    *val = nv;
    *cap = nc;
    return 1;
}

int splu_factor(uint32_t n, const uint32_t *rp, const uint32_t *ci, const double *av, SpLU *F)
{
    memset(F, 0, sizeof *F);
    F->n = n;
    size_t nnz = rp[n];
    /* A by columns */
    uint32_t *Ap = calloc((size_t)n + 2, sizeof *Ap), *Ai = malloc((nnz + 1) * sizeof *Ai);
    double *Ax = malloc((nnz + 1) * sizeof *Ax);
    uint32_t *xi = malloc((2 * (size_t)n + 1) * sizeof *xi), *mark = calloc((size_t)n + 1, sizeof *mark);
    int64_t *pinv = malloc(((size_t)n + 1) * sizeof *pinv);
    double *x = calloc((size_t)n + 1, sizeof *x);
    size_t lcap = 4 * nnz + n + 1, ucap = 4 * nnz + n + 1;
    F->Lp = malloc(((size_t)n + 1) * sizeof *F->Lp); F->Up = malloc(((size_t)n + 1) * sizeof *F->Up);
    F->Li = malloc(lcap * sizeof *F->Li); F->Lx = malloc(lcap * sizeof *F->Lx);
    F->Ui = malloc(ucap * sizeof *F->Ui); F->Ux = malloc(ucap * sizeof *F->Ux);
    F->p = malloc(((size_t)n + 1) * sizeof *F->p); F->q = malloc(((size_t)n + 1) * sizeof *F->q);
    int rc = 2;
    if (!Ap || !Ai || !Ax || !xi || !mark || !pinv || !x || !F->Lp || !F->Up || !F->Li || !F->Lx
        || !F->Ui || !F->Ux || !F->p || !F->q) goto out;
    for (size_t p = 0; p < nnz; p++) Ap[ci[p] + 1]++;
    for (uint32_t j = 0; j < n; j++) Ap[j + 1] += Ap[j];
    {
        uint32_t *next = xi;                                   /* borrowed as the insertion cursors */
        for (uint32_t j = 0; j < n; j++) next[j] = Ap[j];
        for (uint32_t i = 0; i < n; i++)
            for (uint32_t p = rp[i]; p < rp[i + 1]; p++) { uint32_t d = next[ci[p]]++; Ai[d] = i; Ax[d] = av[p]; }
    }
    if (!rcm(n, rp, ci, F->q)) goto out;
    for (uint32_t i = 0; i < n; i++) pinv[i] = -1;
    size_t lnz = 0, unz = 0;
    for (uint32_t k = 0; k < n; k++) {
        F->Lp[k] = (uint32_t)lnz; F->Up[k] = (uint32_t)unz;
        if (!grow(&F->Li, &F->Lx, &lcap, lnz + n + 1) || !grow(&F->Ui, &F->Ux, &ucap, unz + n + 1)) goto out;
        uint32_t col = F->q[k], top = n, stamp = k + 1;
        for (uint32_t p = Ap[col]; p < Ap[col + 1]; p++)       /* the pattern of L \ A(:, col) */
            if (mark[Ai[p]] != stamp) top = dfs(Ai[p], F->Lp, F->Li, top, xi, xi + n, pinv, mark, stamp);
        for (uint32_t p = top; p < n; p++) x[xi[p]] = 0;
        for (uint32_t p = Ap[col]; p < Ap[col + 1]; p++) x[Ai[p]] = Ax[p];
        for (uint32_t px = top; px < n; px++) {                /* its values, in topological order */
            uint32_t j = xi[px];
            int64_t J = pinv[j];
            if (J < 0) continue;
            for (uint32_t p = F->Lp[J] + 1; p < F->Lp[J + 1]; p++) x[F->Li[p]] -= F->Lx[p] * x[j];
        }
        int64_t ipiv = -1;
        double a = -1;
        for (uint32_t p = top; p < n; p++) {
            uint32_t i = xi[p];
            if (pinv[i] < 0) { double t = fabs(x[i]); if (t > a) { a = t; ipiv = i; } }
            else { F->Ui[unz] = (uint32_t)pinv[i]; F->Ux[unz++] = x[i]; }
        }
        if (ipiv < 0 || !(a > 0) || !isfinite(a)) { rc = 1; goto out; }
        if (pinv[col] < 0 && mark[col] == stamp && fabs(x[col]) >= a * PIVOT_TOL) ipiv = col;
        double pivot = x[ipiv];
        F->Ui[unz] = k; F->Ux[unz++] = pivot;
        pinv[ipiv] = k;
        F->p[k] = (uint32_t)ipiv;
        F->Li[lnz] = (uint32_t)ipiv; F->Lx[lnz++] = 1;
        for (uint32_t p = top; p < n; p++) {
            uint32_t i = xi[p];
            if (pinv[i] < 0) { F->Li[lnz] = i; F->Lx[lnz++] = x[i] / pivot; }
            x[i] = 0;
        }
    }
    F->Lp[n] = (uint32_t)lnz; F->Up[n] = (uint32_t)unz;
    for (size_t p = 0; p < lnz; p++) F->Li[p] = (uint32_t)pinv[F->Li[p]];   /* rows in pivot order */
    rc = 0;
out:
    free(Ap); free(Ai); free(Ax); free(xi); free(mark); free(pinv); free(x);
    if (rc) splu_free(F);
    return rc;
}

void splu_solve(const SpLU *F, double *b, double *w)
{
    uint32_t n = F->n;
    for (uint32_t k = 0; k < n; k++) w[k] = b[F->p[k]];
    for (uint32_t j = 0; j < n; j++)                           /* L y = P b (unit diagonal, first) */
        for (uint32_t p = F->Lp[j] + 1; p < F->Lp[j + 1]; p++) w[F->Li[p]] -= F->Lx[p] * w[j];
    for (uint32_t j = n; j-- > 0; ) {                          /* U z = y (diagonal last) */
        w[j] /= F->Ux[F->Up[j + 1] - 1];
        for (uint32_t p = F->Up[j]; p + 1 < F->Up[j + 1]; p++) w[F->Ui[p]] -= F->Ux[p] * w[j];
    }
    for (uint32_t k = 0; k < n; k++) b[F->q[k]] = w[k];
}

/* A' y = b from the factors of A. P A Q = L U, so A' = Q U' L' P: undo Q,
 * solve with U' (lower triangular; U is stored by columns with its diagonal
 * last, so column j of U is row j of U'), then with L' (upper, unit
 * diagonal first), and undo P. */
void splu_solve_t(const SpLU *F, double *b, double *w)
{
    uint32_t n = F->n;
    for (uint32_t k = 0; k < n; k++) w[k] = b[F->q[k]];
    for (uint32_t j = 0; j < n; j++) {                         /* U' s = Q' b */
        double s = w[j];
        for (uint32_t p = F->Up[j]; p + 1 < F->Up[j + 1]; p++) s -= F->Ux[p] * w[F->Ui[p]];
        w[j] = s / F->Ux[F->Up[j + 1] - 1];
    }
    for (uint32_t j = n; j-- > 0; ) {                          /* L' r = s */
        double s = w[j];
        for (uint32_t p = F->Lp[j] + 1; p < F->Lp[j + 1]; p++) s -= F->Lx[p] * w[F->Li[p]];
        w[j] = s;
    }
    for (uint32_t k = 0; k < n; k++) b[F->p[k]] = w[k];
}
