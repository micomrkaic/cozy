/* eval.c — Cozy evaluator and builtin library. */
#define _XOPEN_SOURCE 700         /* open_memstream + jn/yn Bessel (superset of POSIX.1-2008) */
#define _DARWIN_C_SOURCE 1        /* macOS: _XOPEN_SOURCE alone HIDES extension fields like
                                     rusage.ru_maxrss (Darwin clamps visibility to the requested
                                     standard); this re-widens it. Inert on other platforms. */
#include <errno.h>
#include <float.h>
#include <sys/resource.h>
#include <time.h>
#include "eval.h"
#include "parser.h"
#include "vm.h"
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <sys/wait.h>
#include "nrt.h"
#include "chunk.h"
#include "fft.h"
#include "interp.h"
#include "splu.h"
#include "tensor.h"
#include "linalg.h"
#include "sparse.h"
#include "kalman.h"
#include <unistd.h>                 /* readlink, access — load_resolve */
#ifdef __EMSCRIPTEN__
#include <emscripten.h>             /* EM_ASM — save's browser download */
#endif
#include <termios.h>                /* packeur's raw mode */
#if defined(__APPLE__)
#include <mach-o/dyld.h>            /* _NSGetExecutablePath — exe_dir */
#endif

/* ------------------------------------------------------------------ */
/* errors                                                              */
/* ------------------------------------------------------------------ */
[[noreturn]] void runtime_error(Interp *I, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int n2 = vsnprintf(I->err, sizeof I->err, fmt, ap);
    va_end(ap);
    /* backtrace (QoL arc): captured HERE, before any unwinding, so the
     * frames are still live; trampolines that re-raise keep the text. */
    if (n2 > 0 && (size_t)n2 < sizeof I->err)
        vm_backtrace(I, I->err + n2, sizeof I->err - (size_t)n2);
    I->had_error = true;
    longjmp(I->jmp, 1);
}

#define DIM_MAX 100000000LL                               /* 1e8 elements per array */
/* A text of so many bytes: refused before it is built. */
static void check_text(Interp *I, double bytes, const char *who)
{
    if (bytes > (double)value_text_limit()) runtime_error(I, "%s: the text would be too long (%.0f bytes)", who, bytes);
}

static bool parse_iso_date(const char *p, uint32_t len, double *out);
static void civil_from_days(double dd, int64_t *Y, int64_t *M, int64_t *D, double *frac);
static void  save_shelves(FILE *f);                       /* defined with g_lg */
static bool  save_is_shelf_member(const char *nm, uint32_t len);
static const char *save_pkg_label(const EnvObj *home);

static const char *type_name(ValueKind k)
{
    switch (k) {
    case VAL_NULL:    return "Null";
    case VAL_DATE:    return "Date";
    case VAL_BOOL:    return "Bool";
    case VAL_INT:     return "Int";
    case VAL_FLOAT:   return "Float";
    case VAL_COMPLEX: return "Complex";
    case VAL_STRING:  return "String";
    case VAL_ARRAY:   return "Array";
    case VAL_SPARSE:  return "Sparse";
    case VAL_TENSOR:  return "Tensor";
    case VAL_DUAL:    return "Dual";
    case VAL_HDUAL:   return "HDual";
    case VAL_RECORD:  return "Record";
    case VAL_CLOSURE: return "Closure";
    case VAL_BUILTIN: return "Builtin";
    }
    return "?";
}

static const char *elt_name(EltType e)
{
    switch (e) {
    case ELT_BOOL:    return "Bool";
    case ELT_INT:     return "Int";
    case ELT_FLOAT:   return "Float";
    case ELT_DATE:    return "Date";
    case ELT_COMPLEX: return "Complex";
    case ELT_STRING:  return "String";
    case ELT_DUAL:    return "Dual";
    case ELT_HDUAL:   return "HDual";
    }
    return "?";
}

static bool is_num(Value v)   { return v.kind == VAL_INT || v.kind == VAL_FLOAT || v.kind == VAL_COMPLEX
                                    || v.kind == VAL_DUAL || v.kind == VAL_HDUAL; }
static bool is_array(Value v) { return v.kind == VAL_ARRAY; }

/* ------------------------------------------------------------------ */
/* numeric tower — scalar arithmetic                                   */
/* ------------------------------------------------------------------ */
typedef enum { AR_ADD, AR_SUB, AR_MUL, AR_DIV, AR_POW, AR_LDIV } Arith;

static int    num_rank(Value v) { return v.kind == VAL_INT ? 0 : v.kind == VAL_FLOAT ? 1
                                       : v.kind == VAL_COMPLEX ? 2 : v.kind == VAL_DUAL ? 3 : 4; }
                                       /* 3 = dual, 4 = hyper-dual */
/* TOTAL since 0.1.72 (entry 39). The last arm used to be "else the complex's
 * real part", which for a Bool read its one byte as the low byte of a double
 * (true was 4.94066e-324) and for a string or a record read a pointer. A
 * Bool is 1 or 0 — what the reductions and the matrix product already took
 * it for — and a kind with no number in it is nan, so a caller that forgets
 * its gate gets a defined wrong answer, never memory. */
static double as_double(Value v)
{
    switch (v.kind) {
    case VAL_INT:     return (double)v.as.i;
    case VAL_FLOAT:   return v.as.f;
    case VAL_DATE:    return v.as.f;
    case VAL_BOOL:    return v.as.b ? 1.0 : 0.0;
    case VAL_DUAL:    return v.as.d.v;
    case VAL_HDUAL:   return v.as.h.v;
    case VAL_COMPLEX: return v.as.z.re;
    default:
#ifdef COZY_KIND_TRAP      /* the sanitizer build: say so, loudly (tests/run_kinds.py) */
        fprintf(stderr, "KINDTRAP as_double: a %s read as a number\n", type_name(v.kind));
        abort();
#else
        return (double)NAN;
#endif
    }
}
/* TOTAL since 0.1.79, as as_double is: both ended "else the Int member", so
 * as_hdual of a Dual read the bits of its value as an integer (4.6e18 for
 * 3.0), and either of a String read a pointer. Every other kind now goes
 * through as_double: its value part, with no derivative. */
static Dual   as_dual(Value v)  { return v.kind == VAL_DUAL  ? v.as.d : (Dual){ as_double(v), 0.0 }; }
static HDual  as_hdual(Value v) { return v.kind == VAL_HDUAL ? v.as.h : (HDual){ as_double(v), 0, 0, 0 }; }
/* the hyper-dual algebra: eps1^2 = eps2^2 = 0, eps1*eps2 survives once */
static HDual  hd_mul(HDual a, HDual b)
{
    return (HDual){ a.v * b.v,
                    a.v * b.e1 + a.e1 * b.v,
                    a.v * b.e2 + a.e2 * b.v,
                    a.v * b.e12 + a.e1 * b.e2 + a.e2 * b.e1 + a.e12 * b.v };
}
static HDual  hd_inv(HDual b)
{
    double iv = 1.0 / b.v, iv2 = iv * iv;
    return (HDual){ iv, -b.e1 * iv2, -b.e2 * iv2,
                    2.0 * b.e1 * b.e2 * iv2 * iv - b.e12 * iv2 };
}
/* one chain rule serves every unary kernel: f(v+beta), beta^2 = 2 e1 e2 eps1eps2 */
static HDual  hd_chain(HDual x, double f, double d1, double d2)
{
    return (HDual){ f, d1 * x.e1, d1 * x.e2, d1 * x.e12 + d2 * x.e1 * x.e2 };
}
/* the dual algebra: eps^2 = 0 exactly. Stated once, here: the scalar path and
 * the array loops (0.1.69) both call these, so they cannot drift apart. */
static inline Dual d_mul(Dual x, Dual y) { return (Dual){ x.v * y.v, x.v * y.e + x.e * y.v }; }
static inline Dual d_div(Dual x, Dual y) { return (Dual){ x.v / y.v, (x.e * y.v - x.v * y.e) / (y.v * y.v) }; }
/* x^y. An integer exponent carrying no eps takes the exact power rule, for a
 * base of any sign; otherwise a^b = exp(b log a) needs a > 0. False: the
 * result would be complex (the caller raises). */
static inline bool d_pow(Dual x, Dual y, Dual *r)
{
    if (y.e == 0.0 && y.v == floor(y.v)) {
        double n2 = y.v;
        *r = (Dual){ pow(x.v, n2), n2 * pow(x.v, n2 - 1.0) * x.e };
        return true;
    }
    if (x.v <= 0.0) return false;
    double pv = pow(x.v, y.v);
    *r = (Dual){ pv, pv * (y.e * log(x.v) + y.v * x.e / x.v) };
    return true;
}
static inline bool hd_pow(HDual x, HDual y, HDual *r)
{
    if (y.e1 == 0.0 && y.e2 == 0.0 && y.e12 == 0.0 && y.v == floor(y.v)) {
        double n2 = y.v, f = pow(x.v, n2);
        double d1 = n2 * pow(x.v, n2 - 1.0);
        double d2 = n2 * (n2 - 1.0) * pow(x.v, n2 - 2.0);
        *r = hd_chain(x, f, d1, d2);
        return true;
    }
    if (x.v <= 0.0) return false;
    HDual la = hd_chain(x, log(x.v), 1.0 / x.v, -1.0 / (x.v * x.v));
    HDual e = hd_mul(y, la);
    *r = hd_chain(e, exp(e.v), exp(e.v), exp(e.v));
    return true;
}
/* TOTAL since 0.1.76. The last arm used to be "else the Int member", so a
 * String came back as its pointer and a Date as the bits of its double:
 * svd(["a", "b"]).S was [1.3e14]. as_double and arr_set were made total at
 * 0.1.72 (entry 39); this was the third reader of a Value's bytes, and the
 * decompositions all read through it. It asks as_double now, and so has
 * as_double's floor (nan) and its trap in the sanitizer build. */
static Cplx   as_cplx(Value v)  { return v.kind == VAL_COMPLEX ? v.as.z : (Cplx){ as_double(v), 0.0 }; }

/* ---- the power operator's share of the complex tower ----------------------
 * A negative real raised to a fractional power has no real value, and C's
 * pow answers nan. The tower's answer is the principal value, the one
 * exp(y log x) gives with log's cut along the negative axis: (-8)^(1/3) is
 * 1+1.73205i, the cube root of smallest argument, as sqrt(-4) is 2i and
 * not -2i. (The real cube root is cbrt.) */

/* cos and sin of pi*t, exact where the answer is 0 or +-1, so that
 * (-4)^0.5 is 2i and not 1.2e-16+2i. */
static void cos_sin_pi(double t, double *c, double *sn)
{
    double r = fmod(t, 2.0);                     /* period 2; exact */
    if (r < 0) r += 2.0;
    if      (r == 0.0) { *c = 1.0;  *sn = 0.0; }
    else if (r == 0.5) { *c = 0.0;  *sn = 1.0; }
    else if (r == 1.0) { *c = -1.0; *sn = 0.0; }
    else if (r == 1.5) { *c = 0.0;  *sn = -1.0; }
    else { const double pi = 3.14159265358979323846; *c = cos(pi * r); *sn = sin(pi * r); }
}

/* x^y for a negative finite real x and a finite non-integer y. */
static Cplx negreal_pow(double x, double y)
{
    double mag = pow(-x, y), c, sn;
    cos_sin_pi(y, &c, &sn);
    return (Cplx){ mag * c, mag * sn };
}

/* z^w, principal value. An integer exponent of modest size is done by
 * repeated multiplication, which is exact for Gaussian integers ((1i)^2 is
 * -1+0i with no rounding in the zero) and has no trouble with z = 0. */
static Cplx c_powz(Cplx z, Cplx w)
{
    if (w.im == 0.0 && w.re == floor(w.re) && fabs(w.re) <= 1024.0) {
        long n = (long)w.re, m = n < 0 ? -n : n;
        Cplx r = { 1.0, 0.0 }, b = z;
        while (m > 0) { if (m & 1) r = c_mul(r, b); m >>= 1; if (m) b = c_mul(b, b); }
        return n < 0 ? c_div((Cplx){ 1.0, 0.0 }, r) : r;
    }
    if (z.re == 0.0 && z.im == 0.0)              /* 0^w: 0 if Re w > 0, else no value */
        return w.re > 0.0 ? (Cplx){ 0.0, 0.0 } : (Cplx){ nan(""), nan("") };
    if (z.im == 0.0 && w.im == 0.0 && isfinite(z.re) && isfinite(w.re))
        return z.re > 0.0 ? (Cplx){ pow(z.re, w.re), 0.0 } : negreal_pow(z.re, w.re);
    double lr = log(hypot(z.re, z.im)), th = atan2(z.im, z.re);     /* log z = lr + i th */
    double a = w.re * lr - w.im * th, b = w.re * th + w.im * lr;    /* w log z */
    double m = exp(a);
    return (Cplx){ m * cos(b), m * sin(b) };
}

/* Wrapping integer power by squaring: O(log e) even for huge exponents, and
 * On overflow the result PROMOTES to float (0.1.5, owner's ruling after
 * 3^84 wrapped to a misleadingly-signed integer while fzero, entering
 * through floats, saw the truth): ints are exact within +-2^63 and
 * become mathematics beyond it — the wrap footgun inherited from
 * Neutrino is retired. ok=false signals the caller to take the float
 * path. */
static bool ipow_checked(int64_t base, int64_t e, int64_t *out)
{
    int64_t r = 1, b = base;
    while (e > 0) {
        if (e & 1 && __builtin_mul_overflow(r, b, &r)) return false;
        e >>= 1;
        if (e > 0 && __builtin_mul_overflow(b, b, &b)) return false;
    }
    *out = r;
    return true;
}

/* ---- PRNG: xoshiro256** seeded by splitmix64 (deterministic, reseed via rng()) ---- */
static uint64_t splitmix64(uint64_t *x)
{
    uint64_t z = (*x += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}
static void rng_seed(Interp *I, uint64_t seed)
{
    uint64_t sm = seed;
    for (int i = 0; i < 4; i++) I->rng_s[i] = splitmix64(&sm);
}
static inline uint64_t rotl64(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
static uint64_t rng_next_u64(Interp *I)
{
    uint64_t *s = I->rng_s;
    uint64_t result = rotl64(s[1] * 5, 7) * 9;
    uint64_t t = s[1] << 17;
    s[2] ^= s[0]; s[3] ^= s[1]; s[1] ^= s[2]; s[0] ^= s[3];
    s[2] ^= t; s[3] = rotl64(s[3], 45);
    return result;
}
static double rng_uniform(Interp *I)                      /* [0, 1) with 53 bits */
{
    return (double)(rng_next_u64(I) >> 11) * 0x1.0p-53;
}
static void rng_normal_pair(Interp *I, double *z0, double *z1)   /* Box-Muller */
{
    double u1 = rng_uniform(I), u2 = rng_uniform(I);
    if (u1 < 1e-300) u1 = 1e-300;                         /* guard log(0) */
    double r = sqrt(-2.0 * log(u1)), th = 6.283185307179586 * u2;   /* 2*pi */
    *z0 = r * cos(th); *z1 = r * sin(th);
}

/* x^y on reals. A square is a multiplication: x * x is the correctly
 * rounded square, which pow() only nearly is, and it is what the scalar
 * and the array paths must both do to agree. */
static inline double real_pow(double x, double y) { return y == 2.0 ? x * x : pow(x, y); }

static Arith arith_of(enum TokenKind op)
{
    switch (op) {
    case TOK_PLUS:                          return AR_ADD;
    case TOK_MINUS:                         return AR_SUB;
    case TOK_STAR:  case TOK_DOT_STAR:      return AR_MUL;
    case TOK_SLASH: case TOK_DOT_SLASH:     return AR_DIV;
    case TOK_CARET: case TOK_DOT_CARET:     return AR_POW;
    case TOK_BACKSLASH: case TOK_DOT_BACKSLASH: return AR_LDIV;
    default:                                return AR_ADD;   /* unreachable */
    }
}

/* ---- the tape (0.1.85; design entries 37 and 41.10): reverse mode ----------
 * The eps part of a dual number is a linear functional of the inputs.
 * Forward mode keeps its VALUE on one direction: a number, one pass for each
 * input. While a tape is recording, the eps part is instead the NAME of a
 * node, and every operation on duals records how its result's functional is
 * made of its operands': a weight and a node for each. Played backwards from
 * the result, the tape gives the derivative by every input at once.
 *
 * Nothing in the dual algebra is restated for this. The weights are asked of
 * the algebra itself: the operation is run on its operands' values with a
 * unit seed in each place in turn, in forward mode, and what comes out is
 * the weight (tape_binary, tape_unary). So every operation that
 * differentiates forward differentiates on the tape, to the same rule.
 *
 * And nothing depends on every operation having been taught about the tape.
 * A name is a number of a form arithmetic does not produce (node + TAPE_TAG):
 * code that combines eps parts as numbers, which is right in forward mode,
 * makes of two names something that is not a name, and the next recorded
 * operation refuses it. The gradient is then the forward pass's to compute
 * (autodiff.cz's grad falls back). A missed case costs time, not an answer. */
#define TAPE_TAG 0.41421356237309503
#define TAPE_MAX 60000000u                 /* nodes: 1.4 GB of them */
typedef struct { uint32_t p1, p2; double w1, w2; } TapeNode;
typedef struct { uint32_t z0, m, k, n; Value a, b; } TapeBlock;      /* a matrix product, recorded whole */
typedef struct Tape {
    TapeNode *node; uint32_t count, cap;   /* node 0: no dependence on the inputs */
    TapeBlock *blk; uint32_t nblk, capblk;
    bool bad;                              /* a weight or a value that is not finite: forward mode decides those */
} Tape;
static Tape *g_tape;                       /* the tape that is recording, or null */

static inline double tape_name(uint32_t id) { return id ? (double)id + TAPE_TAG : 0.0; }
/* the node an eps part names; raises if it is not a name on this tape */
static uint32_t tape_id(Interp *I, const Tape *t, double e)
{
    if (e == 0.0) return 0;
    double f = floor(e);
    if (f >= 1.0 && f < (double)t->count && e == f + TAPE_TAG) return (uint32_t)f;
    runtime_error(I, "reverse mode: an operation on these values is not recorded on the tape");
}
static uint32_t tape_grow(Interp *I, Tape *t, uint32_t more)      /* room for `more` nodes; the first of them */
{
    if (more > TAPE_MAX || t->count > TAPE_MAX - more) runtime_error(I, "reverse mode: the tape is full (%u operations)", TAPE_MAX);
    if (t->count + more > t->cap) {
        uint32_t nc = t->cap;
        while (nc < t->count + more) nc = nc < 1u << 30 ? nc * 2 : TAPE_MAX + 1;
        t->node = realloc(t->node, (size_t)nc * sizeof *t->node);
        if (!t->node) abort();
        t->cap = nc;
    }
    uint32_t first = t->count;
    t->count += more;
    return first;
}
/* the functional w1 * e1 + w2 * e2, as a node; a combination of constants is a constant */
static double tape_lin2(Interp *I, Tape *t, double w1, double e1, double w2, double e2)
{
    uint32_t p1 = tape_id(I, t, e1), p2 = tape_id(I, t, e2);
    if (!p1 && !p2) return 0.0;
    if ((p1 && !isfinite(w1)) || (p2 && !isfinite(w2))) t->bad = true;
    uint32_t id = tape_grow(I, t, 1);
    t->node[id] = (TapeNode){ p1, p2, p1 ? w1 : 0.0, p2 ? w2 : 0.0 };
    return tape_name(id);
}
static void tape_free(Tape *t)
{
    for (uint32_t b = 0; b < t->nblk; b++) { value_release(t->blk[b].a); value_release(t->blk[b].b); }
    free(t->blk); free(t->node); free(t);
}

static Value scalar_arith_k(Interp *I, Arith kind, Value a, Value b);
/* a (op) b with a dual among them, while recording. The value and the two
 * weights are the dual algebra's: the same operation, forward, with the seed
 * in one operand and then the other. (The tape is put aside meanwhile. A
 * raise in there leaves it aside, and the gradient that owns it notices.) */
static Value tape_binary(Interp *I, Arith kind, Value a, Value b)
{
    Tape *t = g_tape;
    Dual x = as_dual(a), y = as_dual(b);
    uint32_t px = tape_id(I, t, x.e), py = tape_id(I, t, y.e);
    g_tape = nullptr;
    double v, wx = 0.0, wy = 0.0;
    if (!px && !py) {                                  /* constants: no node, and the answer is forward mode's */
        Value r = scalar_arith_k(I, kind, val_dual(x.v, 0.0), val_dual(y.v, 0.0));
        g_tape = t;
        return r;
    }
    Value r1 = scalar_arith_k(I, kind, val_dual(x.v, px ? 1.0 : 0.0), val_dual(y.v, 0.0));
    if (r1.kind != VAL_DUAL) { g_tape = t; return r1; }
    v = r1.as.d.v; wx = r1.as.d.e;
    if (py) { Value r2 = scalar_arith_k(I, kind, val_dual(x.v, 0.0), val_dual(y.v, 1.0)); wy = r2.as.d.e; }
    g_tape = t;
    if (!isfinite(v)) t->bad = true;
    return val_dual(v, tape_lin2(I, t, wx, x.e, wy, y.e));
}
/* f(v) for a function of one number, while recording: f of the value with a unit seed is the weight */
static Value tape_unary(Interp *I, Value (*f)(Interp *, Value), Value v)
{
    Tape *t = g_tape;
    uint32_t p = tape_id(I, t, v.as.d.e);
    g_tape = nullptr;
    Value r = f(I, val_dual(v.as.d.v, p ? 1.0 : 0.0));
    g_tape = t;
    if (r.kind != VAL_DUAL) return r;                  /* no derivative comes out of it forward either (floor, sign) */
    if (!isfinite(r.as.d.v)) t->bad = true;
    return val_dual(r.as.d.v, tape_lin2(I, t, r.as.d.e, v.as.d.e, 0.0, 0.0));
}

static Value scalar_arith_k(Interp *I, Arith kind, Value a, Value b)
{
    /* entry 16: dates carry units. Date +- number -> Date; number + Date
     * -> Date; Date - Date -> Float days; anything else with a Date is a
     * caught mistake, in the strictness-doctrine tradition. */
    if (a.kind == VAL_DATE || b.kind == VAL_DATE) {
        bool an = a.kind == VAL_INT || a.kind == VAL_FLOAT;
        bool bn = b.kind == VAL_INT || b.kind == VAL_FLOAT;
        double av = a.kind == VAL_INT ? (double)a.as.i : a.as.f;
        double bv = b.kind == VAL_INT ? (double)b.as.i : b.as.f;
        if (a.kind == VAL_DATE && b.kind == VAL_DATE) {
            if (kind == AR_SUB) return val_float(av - bv);
            runtime_error(I, "dates: only date - date is defined between two dates (giving days)");
        }
        if (a.kind == VAL_DATE && bn && (kind == AR_ADD || kind == AR_SUB))
            return val_date(kind == AR_ADD ? av + bv : av - bv);
        if (an && b.kind == VAL_DATE && kind == AR_ADD) return val_date(av + bv);
        runtime_error(I, "dates: only date +- number, number + date, and date - date are defined");
    }
    if (a.kind == VAL_STRING && b.kind == VAL_STRING) {
        if (kind != AR_ADD)
            runtime_error(I, "string arithmetic supports only + (concatenation)");
        StrObj *x = as_str(a), *y = as_str(b);
        check_text(I, (double)x->len + y->len, "+");
        char *buf = malloc((size_t)x->len + y->len + 1);
        if (!buf) runtime_error(I, "out of memory");
        memcpy(buf, x->data, x->len);
        memcpy(buf + x->len, y->data, y->len);
        Value r = val_string(buf, x->len + y->len);
        free(buf);
        return r;
    }
    if (!is_num(a) || !is_num(b))
        runtime_error(I, "arithmetic on non-numbers (%s, %s)%s", type_name(a.kind), type_name(b.kind),
                      (a.kind == VAL_BOOL || b.kind == VAL_BOOL) && (a.kind == VAL_BOOL || is_num(a)) &&
                      (b.kind == VAL_BOOL || is_num(b)) ? ": float(x) makes numbers of a mask" : "");

    if (kind == AR_LDIV) { Value t = a; a = b; b = t; kind = AR_DIV; }   /* a\b == b/a */

    /* The dual promotion law, stated once: int and float lift into dual
     * (eps = 0); dual and complex do not mix (recorded rejection — duals
     * replace complex-step differentiation, nesting them has no user). */
    if ((a.kind == VAL_DUAL && b.kind == VAL_COMPLEX) ||
        (a.kind == VAL_COMPLEX && b.kind == VAL_DUAL))
        runtime_error(I, "dual and complex do not mix — dualval(x) to take the value part first");
    if (a.kind == VAL_HDUAL || b.kind == VAL_HDUAL) {
        ValueKind o = a.kind == VAL_HDUAL ? b.kind : a.kind;
        if (o == VAL_COMPLEX)
            runtime_error(I, "hyper-dual and complex do not mix — hdualval(x) to take the value part first");
        if (o == VAL_DUAL)
            runtime_error(I, "dual and hyper-dual do not mix — seed one kind: hdual(x, s1, s2) carries both directions");
    }

    int rank = num_rank(a) > num_rank(b) ? num_rank(a) : num_rank(b);
    if (kind == AR_DIV && rank < 1) rank = 1;                            /* int/int -> float */
    if (kind == AR_POW) {
        if (rank == 0 && b.as.i < 0) rank = 1;                          /* (dual: rank 3 handles all) */                          /* int^negint -> float */
    }

    switch (rank) {
    case 0: {
        int64_t x = a.as.i, y = b.as.i;
        switch (kind) {
        /* exact within int64; overflow promotes to float (0.1.5) */
        case AR_ADD: { int64_t r; if (!__builtin_add_overflow(x, y, &r))
                           return val_int(r);
                       return val_float((double)x + (double)y); }
        case AR_SUB: { int64_t r; if (!__builtin_sub_overflow(x, y, &r))
                           return val_int(r);
                       return val_float((double)x - (double)y); }
        case AR_MUL: { int64_t r; if (!__builtin_mul_overflow(x, y, &r))
                           return val_int(r);
                       return val_float((double)x * (double)y); }
        case AR_POW: { int64_t r; if (y >= 0 && ipow_checked(x, y, &r))
                           return val_int(r);
                       return val_float(pow((double)x, (double)y)); }
        default:     break;
        }
        break;
    }
    case 1: {
        double x = as_double(a), y = as_double(b);
        switch (kind) {
        case AR_ADD: return val_float(x + y);
        case AR_SUB: return val_float(x - y);
        case AR_MUL: return val_float(x * y);
        case AR_DIV: return val_float(x / y);
        case AR_POW:
            /* the tower: a negative base with a fractional exponent has no
             * real value and goes complex (nan and inf stay with pow) */
            if (x < 0.0 && isfinite(x) && isfinite(y) && y != floor(y)) {
                Cplx r = negreal_pow(x, y); return val_complex(r.re, r.im);
            }
            return val_float(real_pow(x, y));
        default:     break;
        }
        break;
    }
    case 2: {
        Cplx x = as_cplx(a), y = as_cplx(b);
        switch (kind) {
        case AR_ADD: { Cplx r = c_add(x, y); return val_complex(r.re, r.im); }
        case AR_SUB: { Cplx r = c_sub(x, y); return val_complex(r.re, r.im); }
        case AR_MUL: { Cplx r = c_mul(x, y); return val_complex(r.re, r.im); }
        case AR_DIV: { Cplx r = c_div(x, y); return val_complex(r.re, r.im); }
        case AR_POW: { Cplx r = c_powz(x, y); return val_complex(r.re, r.im); }
        default:     break;
        }
        break;
    }
    case 3: {                                        /* dual: eps^2 = 0 exactly */
        if (g_tape) return tape_binary(I, kind, a, b);
        Dual x = as_dual(a), y = as_dual(b);
        switch (kind) {
        case AR_ADD: return val_dual(x.v + y.v, x.e + y.e);
        case AR_SUB: return val_dual(x.v - y.v, x.e - y.e);
        case AR_MUL: { Dual r = d_mul(x, y); return val_dual(r.v, r.e); }
        case AR_DIV: { Dual r = d_div(x, y); return val_dual(r.v, r.e); }
        case AR_POW: {
            Dual r;
            if (!d_pow(x, y, &r))
                runtime_error(I, "dual power: base must be positive for a non-integer "
                                 "or dual exponent (the result would be complex)");
            return val_dual(r.v, r.e);
        }
        default:     break;
        }
        break;
    }
    case 4: {                                        /* hyper-dual */
        HDual x = as_hdual(a), y = as_hdual(b);
        switch (kind) {
        case AR_ADD: return val_hdual(x.v + y.v, x.e1 + y.e1, x.e2 + y.e2, x.e12 + y.e12);
        case AR_SUB: return val_hdual(x.v - y.v, x.e1 - y.e1, x.e2 - y.e2, x.e12 - y.e12);
        case AR_MUL: { HDual r = hd_mul(x, y); return val_hdual(r.v, r.e1, r.e2, r.e12); }
        case AR_DIV: { HDual r = hd_mul(x, hd_inv(y)); return val_hdual(r.v, r.e1, r.e2, r.e12); }
        case AR_POW: {
            HDual r;
            if (!hd_pow(x, y, &r))
                runtime_error(I, "hyper-dual power: base must be positive for a non-integer "
                                 "or seeded exponent (the result would be complex)");
            return val_hdual(r.v, r.e1, r.e2, r.e12);
        }
        default:     break;
        }
        break;
    }
    }
    runtime_error(I, "unsupported arithmetic");
}

static Value scalar_cmp(Interp *I, enum TokenKind op, Value a, Value b)
{
    if (a.kind == VAL_DATE || b.kind == VAL_DATE) {
        if (a.kind != b.kind)
            runtime_error(I, "dates compare only with dates (subtract for day counts)");
        double c2 = a.as.f - b.as.f;
        switch (op) {
        case TOK_EQ: return val_bool(c2 == 0); case TOK_NE: return val_bool(c2 != 0);
        case TOK_LT: return val_bool(c2 <  0); case TOK_LE: return val_bool(c2 <= 0);
        case TOK_GT: return val_bool(c2 >  0); case TOK_GE: return val_bool(c2 >= 0);
        default: break;
        }
    }
    if (a.kind == VAL_STRING && b.kind == VAL_STRING) {
        StrObj *x = as_str(a), *y = as_str(b);
        uint32_t m = x->len < y->len ? x->len : y->len;
        int c = memcmp(x->data, y->data, m);
        if (c == 0) c = (x->len > y->len) - (x->len < y->len);   /* prefix: shorter sorts first */
        switch (op) {
        case TOK_EQ: return val_bool(c == 0); case TOK_NE: return val_bool(c != 0);
        case TOK_LT: return val_bool(c <  0); case TOK_LE: return val_bool(c <= 0);
        case TOK_GT: return val_bool(c >  0); case TOK_GE: return val_bool(c >= 0);
        default: break;
        }
    }
    /* Two Bools are equal or they are not (0.2.10, the owner's ruling of 2026-12-18; until then
     * `true == false` was refused with the numbers' message). `!=` is the exclusive or. They have
     * no order here: `<` between Bools stays refused, and says what there is. */
    if (a.kind == VAL_BOOL && b.kind == VAL_BOOL) {
        if (op == TOK_EQ) return val_bool(a.as.b == b.as.b);
        if (op == TOK_NE) return val_bool(a.as.b != b.as.b);
        runtime_error(I, "Bools compare with == and != only");
    }
    if (!is_num(a) || !is_num(b))
        runtime_error(I, "comparison on non-numbers (%s, %s)%s", type_name(a.kind), type_name(b.kind),
                      /* the way out is named only where it is one: a Bool against a number, not against a string */
                      (a.kind == VAL_BOOL && is_num(b)) || (is_num(a) && b.kind == VAL_BOOL)
                          ? ": float(x) makes numbers of a mask" : "");

    if ((a.kind == VAL_DUAL && b.kind == VAL_COMPLEX) ||
        (a.kind == VAL_COMPLEX && b.kind == VAL_DUAL))
        runtime_error(I, "dual and complex do not mix — dualval(x) to take the value part first");
    if (a.kind == VAL_HDUAL || b.kind == VAL_HDUAL) {
        ValueKind o = a.kind == VAL_HDUAL ? b.kind : a.kind;
        if (o == VAL_COMPLEX)
            runtime_error(I, "hyper-dual and complex do not mix — hdualval(x) to take the value part first");
        if (o == VAL_DUAL)
            runtime_error(I, "dual and hyper-dual do not mix — seed one kind: hdual(x, s1, s2) carries both directions");
    }
    /* Duals compare by VALUE PART (documented law): conditionals inside a
     * differentiated function take the branch the values take, so the
     * derivative of abs at a kink is one-sided. The as_double tail below
     * reads a dual's value part. */
    if (a.kind == VAL_COMPLEX || b.kind == VAL_COMPLEX) {
        if (op != TOK_EQ && op != TOK_NE)
            runtime_error(I, "ordering comparison is undefined for Complex");
        Cplx x = as_cplx(a), y = as_cplx(b);
        bool eq = x.re == y.re && x.im == y.im;
        return val_bool(op == TOK_EQ ? eq : !eq);
    }
    if (a.kind == VAL_INT && b.kind == VAL_INT) {
        int64_t x = a.as.i, y = b.as.i;
        switch (op) {
        case TOK_EQ: return val_bool(x == y); case TOK_NE: return val_bool(x != y);
        case TOK_LT: return val_bool(x <  y); case TOK_LE: return val_bool(x <= y);
        case TOK_GT: return val_bool(x >  y); case TOK_GE: return val_bool(x >= y);
        default: break;
        }
    }
    double x = as_double(a), y = as_double(b);
    switch (op) {
    case TOK_EQ: return val_bool(x == y); case TOK_NE: return val_bool(x != y);
    case TOK_LT: return val_bool(x <  y); case TOK_LE: return val_bool(x <= y);
    case TOK_GT: return val_bool(x >  y); case TOK_GE: return val_bool(x >= y);
    default: break;
    }
    runtime_error(I, "unsupported comparison");
}

/* ------------------------------------------------------------------ */
/* array helpers                                                       */
/* ------------------------------------------------------------------ */
static EltType vk_elt(ValueKind k)
{
    return k == VAL_BOOL ? ELT_BOOL : k == VAL_INT ? ELT_INT : k == VAL_FLOAT ? ELT_FLOAT
         : k == VAL_STRING ? ELT_STRING : k == VAL_DUAL ? ELT_DUAL
         : k == VAL_HDUAL ? ELT_HDUAL : k == VAL_DATE ? ELT_DATE : ELT_COMPLEX;
}
static EltType elt_max(EltType a, EltType b) { return a > b ? a : b; }   /* numeric tower only */

/* pack n temp scalar Values (owned) into a fresh rows×cols array; releases temps.
 * An all-Bool batch yields a logical array; bools never raise the numeric tower. */
[[noreturn]] static void array_build_abort(Interp *I, Value *tmp, size_t done, jmp_buf saved);

/* ---- fast paths over real arrays ----------------------------------------
 * The elementwise loops further down are written for the whole numeric
 * tower: each element is boxed into a Value, sent through scalar_arith_k
 * (or a scalar kernel), and the results are scanned again to choose the
 * array's element type. That is the definition of these operations, and
 * for complex, dual, string and mixed arrays it is also how they are
 * computed.
 *
 * For the case that carries nearly all numerical work -- Int and Float
 * arrays and scalars -- the type of the answer is known before the loop
 * starts, and the loop can run over the doubles (or the int64s)
 * themselves. Every fast path here computes what the general path
 * computes: the same operations on the same operands in the same order,
 * so the result is the same to the last bit. Where an element would leave
 * the path's type -- an Int overflow, which promotes to Float; a negative
 * base with a fractional exponent, or a square root of a negative number,
 * which go complex -- the fast path declines and the general path decides.
 * tests/80_fastpaths.test holds the two against each other. */

typedef struct {
    const double  *d;       /* a Float array's data, or the converted copy of an Int array's */
    const int64_t *i;       /* an Int array's data */
    double sd; int64_t si;  /* a scalar's value, both ways */
    bool arr, isint;
    double *own;            /* the converted copy, to free */
} RealArg;

static bool real_arg(Value v, RealArg *r)
{
    *r = (RealArg){ 0 };
    if (v.kind == VAL_FLOAT) { r->sd = v.as.f; return true; }
    if (v.kind == VAL_INT)   { r->si = v.as.i; r->sd = (double)v.as.i; r->isint = true; return true; }
    if (v.kind != VAL_ARRAY) return false;
    const ArrObj *a = as_arr(v);
    if (a->elt == ELT_FLOAT) { r->d = (const double *)a->data;  r->arr = true; return true; }
    if (a->elt == ELT_INT)   { r->i = (const int64_t *)a->data; r->arr = true; r->isint = true; return true; }
    return false;
}

/* an Int array as doubles (as_double of each element), made when a Float is across from it */
static bool real_arg_doubles(RealArg *r, size_t n)
{
    if (!r->arr || !r->isint || r->d) return true;
    r->own = malloc(n * sizeof(double));
    if (!r->own) return false;
    for (size_t k = 0; k < n; k++) r->own[k] = (double)r->i[k];
    r->d = r->own;
    return true;
}

/* one loop for each shape of operands, so that none tests the shape per element */
#define REAL_LOOP(OUT, EXPR)                                                          \
    do {                                                                              \
        if (pa && pb) for (size_t k = 0; k < n; k++) { double u = pa[k], v = pb[k]; (OUT)[k] = (EXPR); } \
        else if (pa)  for (size_t k = 0; k < n; k++) { double u = pa[k], v = sb;    (OUT)[k] = (EXPR); } \
        else          for (size_t k = 0; k < n; k++) { double u = sa,    v = pb[k]; (OUT)[k] = (EXPR); } \
    } while (0)

/* The three fast paths below are called at the top of functions that go on
 * to call setjmp (the general path guards its partial result). Inlined
 * there, their loop variables become locals of a function that calls
 * setjmp, and GCC 14 reports the first of them as "might be clobbered by
 * longjmp" -- wrongly, since they are dead before setjmp is reached, but
 * with -Werror that stops the build (0.1.38 to 0.1.40 did not compile
 * with GCC 14; CI ran GCC 13, which inlines differently). Kept out of
 * line, the question cannot arise: a setjmp function holds only what it
 * needs across the jump. The call is once per array operation. */
#define FAST_PATH [[gnu::noinline]] static bool

/* a (op) b elementwise, for Int and Float operands of which at least one is an array */
FAST_PATH ew_fast(Arith kind, Value a, Value b, uint32_t rows, uint32_t cols, Value *out)
{
    size_t n = (size_t)rows * cols;
    RealArg x, y;
    if (n == 0 || !real_arg(a, &x) || !real_arg(b, &y)) return false;
    if (kind == AR_LDIV) { RealArg t = x; x = y; y = t; kind = AR_DIV; }      /* a \ b is b / a */

    if (x.isint && y.isint && kind != AR_DIV) {        /* Int with Int stays Int while it fits */
        Value r = val_array(ELT_INT, rows, cols);
        int64_t *o = (int64_t *)as_arr(r)->data;
        bool ok = true;
        for (size_t k = 0; k < n && ok; k++) {
            int64_t u = x.arr ? x.i[k] : x.si, v = y.arr ? y.i[k] : y.si;
            switch (kind) {
            case AR_ADD: ok = !__builtin_add_overflow(u, v, &o[k]); break;
            case AR_SUB: ok = !__builtin_sub_overflow(u, v, &o[k]); break;
            case AR_MUL: ok = !__builtin_mul_overflow(u, v, &o[k]); break;
            case AR_POW: ok = v >= 0 && ipow_checked(u, v, &o[k]); break;
            default:     ok = false; break;
            }
        }
        if (!ok) { value_release(r); return false; }   /* an element promotes to Float: not here */
        *out = r;
        return true;
    }

    if (!real_arg_doubles(&x, n) || !real_arg_doubles(&y, n)) { free(x.own); free(y.own); return false; }
    const double *pa = x.arr ? x.d : nullptr, *pb = y.arr ? y.d : nullptr;
    double sa = x.sd, sb = y.sd;
    if (kind == AR_POW) {                              /* the tower: these elements are complex */
        bool complex_result = false;
        if (pa && pb) for (size_t k = 0; k < n && !complex_result; k++)
            complex_result = pa[k] < 0.0 && isfinite(pa[k]) && isfinite(pb[k]) && pb[k] != floor(pb[k]);
        else if (pa) { if (isfinite(sb) && sb != floor(sb))
            for (size_t k = 0; k < n && !complex_result; k++) complex_result = pa[k] < 0.0 && isfinite(pa[k]); }
        else if (sa < 0.0 && isfinite(sa))
            for (size_t k = 0; k < n && !complex_result; k++) complex_result = isfinite(pb[k]) && pb[k] != floor(pb[k]);
        if (complex_result) { free(x.own); free(y.own); return false; }
    }
    Value r = val_array(ELT_FLOAT, rows, cols);
    double *o = (double *)as_arr(r)->data;
    switch (kind) {
    case AR_ADD: REAL_LOOP(o, u + v); break;
    case AR_SUB: REAL_LOOP(o, u - v); break;
    case AR_MUL: REAL_LOOP(o, u * v); break;
    case AR_DIV: REAL_LOOP(o, u / v); break;
    case AR_POW:
        if (pa && !pb && sb == 2.0) for (size_t k = 0; k < n; k++) o[k] = pa[k] * pa[k];
        else REAL_LOOP(o, real_pow(u, v));
        break;
    default:
        value_release(r); free(x.own); free(y.own);
        return false;
    }
    free(x.own); free(y.own);
    *out = r;
    return true;
}

/* a (cmp) b elementwise: Int with Int compares as integers, anything with a Float as doubles */
FAST_PATH cmp_fast(enum TokenKind op, Value a, Value b, uint32_t rows, uint32_t cols, Value *out)
{
    size_t n = (size_t)rows * cols;
    RealArg x, y;
    if (n == 0 || !real_arg(a, &x) || !real_arg(b, &y)) return false;
    if (op != TOK_EQ && op != TOK_NE && op != TOK_LT && op != TOK_LE && op != TOK_GT && op != TOK_GE) return false;
    Value r = val_array(ELT_BOOL, rows, cols);
    unsigned char *o = (unsigned char *)as_arr(r)->data;
    if (x.isint && y.isint) {
        for (size_t k = 0; k < n; k++) {
            int64_t u = x.arr ? x.i[k] : x.si, v = y.arr ? y.i[k] : y.si;
            o[k] = op == TOK_EQ ? u == v : op == TOK_NE ? u != v : op == TOK_LT ? u < v
                 : op == TOK_LE ? u <= v : op == TOK_GT ? u > v : u >= v;
        }
        *out = r;
        return true;
    }
    if (!real_arg_doubles(&x, n) || !real_arg_doubles(&y, n)) { free(x.own); free(y.own); value_release(r); return false; }
    const double *pa = x.arr ? x.d : nullptr, *pb = y.arr ? y.d : nullptr;
    double sa = x.sd, sb = y.sd;
    switch (op) {
    case TOK_EQ: REAL_LOOP(o, u == v); break;
    case TOK_NE: REAL_LOOP(o, u != v); break;
    case TOK_LT: REAL_LOOP(o, u <  v); break;
    case TOK_LE: REAL_LOOP(o, u <= v); break;
    case TOK_GT: REAL_LOOP(o, u >  v); break;
    default:     REAL_LOOP(o, u >= v); break;
    }
    free(x.own); free(y.own);
    *out = r;
    return true;
}

/* a & b, a | b on masks: both sides Bool (an array of them, or one) */
FAST_PATH logical_fast(enum TokenKind op, Value a, Value b, uint32_t rows, uint32_t cols, Value *out)
{
    size_t n = (size_t)rows * cols;
    bool aa = is_array(a), ba = is_array(b);
    if (n == 0 || !(aa ? as_arr(a)->elt == ELT_BOOL : a.kind == VAL_BOOL)
               || !(ba ? as_arr(b)->elt == ELT_BOOL : b.kind == VAL_BOOL)) return false;
    Value r = val_array(ELT_BOOL, rows, cols);
    unsigned char *o = (unsigned char *)as_arr(r)->data;
    const unsigned char *pa = aa ? (const unsigned char *)as_arr(a)->data : nullptr;
    const unsigned char *pb = ba ? (const unsigned char *)as_arr(b)->data : nullptr;
    bool sa = !aa && a.as.b, sb = !ba && b.as.b;
    if (op == TOK_AMP) for (size_t k = 0; k < n; k++) o[k] = ((pa ? pa[k] != 0 : sa) && (pb ? pb[k] != 0 : sb));
    else               for (size_t k = 0; k < n; k++) o[k] = ((pa ? pa[k] != 0 : sa) || (pb ? pb[k] != 0 : sb));
    *out = r;
    return true;
}

/* ---- arrays of duals: the same arithmetic without the boxes (0.1.69) -------
 * Until here an operation on an array of duals took the general path: every
 * element boxed into a Value, sent through scalar_arith_k, and the results
 * packed back into an array. That costs about thirty times what the Float
 * loops cost, and a gradient by duals is one whole pass per parameter. The
 * loops below read and write the Dual and HDual cells in place.
 *
 * The law they keep: THE SAME NUMBERS. Each loop calls the same d_mul, d_div,
 * d_pow, hd_mul, hd_inv, hd_pow and hd_chain that the scalar path calls, on
 * operands lifted the same way (a real is a dual with zero derivative parts),
 * so the result is the general path's bit for bit — including what a NaN or
 * an infinity does. Whatever a loop does not take (a Bool or String across
 * from a dual, dual with hyper-dual, a power that would be complex) it hands
 * back by returning false, and the general path gives its answer or its error. */
static_assert(sizeof(Dual) == 2 * sizeof(double), "a dual cell is a plain run of doubles");
static_assert(sizeof(HDual) == 4 * sizeof(double), "a hyper-dual cell is a plain run of doubles");

/* One operand seen as nc streams of doubles (value, then derivative parts):
 * an array of duals steps through its cells; a real array steps through its
 * values and stands on a zero for the rest; a scalar stands still. */
typedef struct { const double *p[4]; size_t s[4]; double sc[4]; double *own; } DualArg;
static const double DUAL_ZERO = 0.0;

static bool dual_arg(Value v, int nc, size_t n, DualArg *r)
{
    r->own = nullptr;
    for (int c = 0; c < 4; c++) { r->p[c] = &DUAL_ZERO; r->s[c] = 0; r->sc[c] = 0.0; }
    if (v.kind == VAL_ARRAY) {
        const ArrObj *a = as_arr(v);
        if (a->elt == (nc == 2 ? ELT_DUAL : ELT_HDUAL)) {
            for (int c = 0; c < nc; c++) { r->p[c] = (const double *)a->data + c; r->s[c] = (size_t)nc; }
            return true;
        }
        if (a->elt == ELT_FLOAT) { r->p[0] = (const double *)a->data; r->s[0] = 1; return true; }
        if (a->elt == ELT_INT) {
            r->own = malloc(n * sizeof(double));
            if (!r->own) return false;
            for (size_t k = 0; k < n; k++) r->own[k] = (double)((const int64_t *)a->data)[k];
            r->p[0] = r->own; r->s[0] = 1;
            return true;
        }
        return false;
    }
    if (nc == 2 && v.kind == VAL_DUAL)  { r->sc[0] = v.as.d.v; r->sc[1] = v.as.d.e; }
    else if (nc == 4 && v.kind == VAL_HDUAL) { r->sc[0] = v.as.h.v; r->sc[1] = v.as.h.e1; r->sc[2] = v.as.h.e2; r->sc[3] = v.as.h.e12; }
    else if (v.kind == VAL_FLOAT) r->sc[0] = v.as.f;
    else if (v.kind == VAL_INT)   r->sc[0] = (double)v.as.i;
    else return false;
    for (int c = 0; c < nc; c++) r->p[c] = &r->sc[c];
    return true;
}

/* 2: a dual is in the operation; 4: a hyper-dual; 0: neither, or both (which is an error, raised by the general path) */
static int dual_width(Value a, Value b)
{
    bool d = a.kind == VAL_DUAL  || b.kind == VAL_DUAL  || (is_array(a) && as_arr(a)->elt == ELT_DUAL)
                                                         || (is_array(b) && as_arr(b)->elt == ELT_DUAL);
    bool h = a.kind == VAL_HDUAL || b.kind == VAL_HDUAL || (is_array(a) && as_arr(a)->elt == ELT_HDUAL)
                                                         || (is_array(b) && as_arr(b)->elt == ELT_HDUAL);
    return d == h ? 0 : d ? 2 : 4;
}

#define DUAL_AT(A, k)  ((Dual){ (A).p[0][(k) * (A).s[0]], (A).p[1][(k) * (A).s[1]] })
#define HDUAL_AT(A, k) ((HDual){ (A).p[0][(k) * (A).s[0]], (A).p[1][(k) * (A).s[1]], \
                                 (A).p[2][(k) * (A).s[2]], (A).p[3][(k) * (A).s[3]] })

/* a (op) b elementwise where a dual or a hyper-dual is in it and the rest is Int or Float */
FAST_PATH dual_ew_fast(Arith kind, Value a, Value b, uint32_t rows, uint32_t cols, Value *out)
{
    size_t n = (size_t)rows * cols;
    int nc = dual_width(a, b);
    if (n == 0 || nc == 0) return false;
    if (g_tape && nc == 2) return false;               /* recording: an element at a time, by the general path */
    if (kind == AR_LDIV) { Value t = a; a = b; b = t; kind = AR_DIV; }        /* a \ b is b / a */
    DualArg x, y;
    if (!dual_arg(a, nc, n, &x)) return false;
    if (!dual_arg(b, nc, n, &y)) { free(x.own); return false; }
    Value r = val_array(nc == 2 ? ELT_DUAL : ELT_HDUAL, rows, cols);
    bool ok = true;
    if (nc == 2) {
        Dual *o = (Dual *)as_arr(r)->data;
        switch (kind) {
        case AR_ADD: for (size_t k = 0; k < n; k++) { Dual u = DUAL_AT(x, k), v = DUAL_AT(y, k); o[k] = (Dual){ u.v + v.v, u.e + v.e }; } break;
        case AR_SUB: for (size_t k = 0; k < n; k++) { Dual u = DUAL_AT(x, k), v = DUAL_AT(y, k); o[k] = (Dual){ u.v - v.v, u.e - v.e }; } break;
        case AR_MUL: for (size_t k = 0; k < n; k++) o[k] = d_mul(DUAL_AT(x, k), DUAL_AT(y, k)); break;
        case AR_DIV: for (size_t k = 0; k < n; k++) o[k] = d_div(DUAL_AT(x, k), DUAL_AT(y, k)); break;
        case AR_POW: for (size_t k = 0; k < n && ok; k++) ok = d_pow(DUAL_AT(x, k), DUAL_AT(y, k), &o[k]); break;
        default:     ok = false; break;
        }
    } else {
        HDual *o = (HDual *)as_arr(r)->data;
        switch (kind) {
        case AR_ADD: for (size_t k = 0; k < n; k++) { HDual u = HDUAL_AT(x, k), v = HDUAL_AT(y, k);
                         o[k] = (HDual){ u.v + v.v, u.e1 + v.e1, u.e2 + v.e2, u.e12 + v.e12 }; } break;
        case AR_SUB: for (size_t k = 0; k < n; k++) { HDual u = HDUAL_AT(x, k), v = HDUAL_AT(y, k);
                         o[k] = (HDual){ u.v - v.v, u.e1 - v.e1, u.e2 - v.e2, u.e12 - v.e12 }; } break;
        case AR_MUL: for (size_t k = 0; k < n; k++) o[k] = hd_mul(HDUAL_AT(x, k), HDUAL_AT(y, k)); break;
        case AR_DIV: for (size_t k = 0; k < n; k++) o[k] = hd_mul(HDUAL_AT(x, k), hd_inv(HDUAL_AT(y, k))); break;
        case AR_POW: for (size_t k = 0; k < n && ok; k++) ok = hd_pow(HDUAL_AT(x, k), HDUAL_AT(y, k), &o[k]); break;
        default:     ok = false; break;
        }
    }
    free(x.own); free(y.own);
    if (!ok) { value_release(r); return false; }       /* a complex power: the general path names it */
    *out = r;
    return true;
}

/* the sum of every cell of an array of duals: the same additions in the same order, from zero */
static bool dual_sum(const ArrObj *a, Value *out)
{
    size_t n = (size_t)a->rows * a->cols;
    if (n == 0) return false;
    if (g_tape && a->elt == ELT_DUAL) return false;
    if (a->elt == ELT_DUAL) {
        const Dual *d = (const Dual *)a->data;
        Dual s = { 0.0, 0.0 };
        for (size_t k = 0; k < n; k++) { s.v += d[k].v; s.e += d[k].e; }
        *out = val_dual(s.v, s.e);
        return true;
    }
    if (a->elt == ELT_HDUAL) {
        const HDual *d = (const HDual *)a->data;
        HDual s = { 0.0, 0.0, 0.0, 0.0 };
        for (size_t k = 0; k < n; k++) { s.v += d[k].v; s.e1 += d[k].e1; s.e2 += d[k].e2; s.e12 += d[k].e12; }
        *out = val_hdual(s.v, s.e1, s.e2, s.e12);
        return true;
    }
    return false;
}

/* A function of one variable over an array of duals: the kernel applies the
 * chain rule to each cell (the expression the scalar function uses). It
 * returns false for an element outside the real domain, and may raise (the
 * functions whose derivative has a pole, or no second derivative yet). */
typedef bool (*DualKernel)(Interp *I, const Dual *in, Dual *out, size_t n);
typedef bool (*HDualKernel)(Interp *I, const HDual *in, HDual *out, size_t n);

[[gnu::noinline]] static bool map_dual(Interp *I, const ArrObj *a, DualKernel dk, HDualKernel hk, Value *res)
{
    size_t nn = (size_t)a->rows * a->cols;
    if (nn == 0 || (a->elt == ELT_DUAL ? dk == nullptr : hk == nullptr)) return false;
    if (g_tape && a->elt == ELT_DUAL) return false;
    Value out = val_array(a->elt, a->rows, a->cols);  /* pre-setjmp: the handler releases it */
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) { value_release(out);
        memcpy(I->jmp, saved, sizeof(jmp_buf)); longjmp(I->jmp, 1); }
    bool ok = a->elt == ELT_DUAL ? dk(I, (const Dual *)a->data, (Dual *)as_arr(out)->data, nn)
                                 : hk(I, (const HDual *)a->data, (HDual *)as_arr(out)->data, nn);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    if (!ok) { value_release(out); return false; }
    *res = out;
    return true;
}

/* A function of one real variable over a real array. The kernel writes
 * f(in[k]) to out[k] and returns false if an element's result is not a real
 * number (the general path then builds the complex array); in and out may
 * be the same. `ints`: an Int array is read as doubles (false for the
 * functions that return an Int for an Int, which the general path does). */
typedef bool (*RealKernel)(const double *in, double *out, size_t n);
static Value map_unary(Interp *I, Value v, Value (*f)(Interp *, Value));

static Value map_real(Interp *I, Value v, Value (*f)(Interp *, Value), RealKernel kernel, bool ints,
                      DualKernel dk, HDualKernel hk)
{
    if (is_array(v)) {
        const ArrObj *a = as_arr(v);
        size_t nn = (size_t)a->rows * a->cols;
        Value dres;
        if ((a->elt == ELT_DUAL || a->elt == ELT_HDUAL) && map_dual(I, a, dk, hk, &dres)) return dres;
        if (nn > 0 && (a->elt == ELT_FLOAT || (ints && a->elt == ELT_INT))) {
            Value out = val_array(ELT_FLOAT, a->rows, a->cols);
            double *o = (double *)as_arr(out)->data;
            const double *in = (const double *)a->data;
            if (a->elt == ELT_INT) {
                for (size_t k = 0; k < nn; k++) o[k] = (double)((const int64_t *)a->data)[k];
                in = o;
            }
            if (kernel(in, o, nn)) return out;
            value_release(out);
        }
    }
    return map_unary(I, v, f);
}

static Value pack_array(Value *tmp, size_t n, uint32_t rows, uint32_t cols)
{
    EltType e = ELT_INT;
    bool all_bool = n > 0;
    for (size_t k = 0; k < n; k++) {
        if (tmp[k].kind == VAL_BOOL) continue;
        all_bool = false;
        e = elt_max(e, vk_elt(tmp[k].kind));
    }
    Value arr = val_array(all_bool ? ELT_BOOL : e, rows, cols);
    for (size_t k = 0; k < n; k++) { arr_set(as_arr(arr), k, tmp[k]); value_release(tmp[k]); }
    return arr;
}

/* The one shape error a textbook formula walks into: u' * u is a 1x1 ARRAY, and
   only true scalars broadcast. Every mismatch with a 1x1 side names the way out. */
/* the Bool rule (0.2.9): see THE BOOL RULE above call_value */
static bool is_mask(Value v)
{
    return v.kind == VAL_BOOL || (is_array(v) && as_arr(v)->elt == ELT_BOOL);
}
[[noreturn]] static void mask_refused(Interp *I, const char *who)
{
    runtime_error(I, "%s: expected numbers, got Bool (float(x) makes numbers of a mask)", who);
}
static const char *hint_1x1(uint32_t r1, uint32_t c1, uint32_t r2, uint32_t c2)
{
    return ((r1 == 1 && c1 == 1) || (r2 == 1 && c2 == 1))
        ? " — a 1x1 array is not a scalar: wrap it in scalar()" : "";
}

/* Elementwise mismatches have a second teachable case: a row as wide as the
   matrix, or a column as tall — what other languages broadcast, and tile() stretches. */
static const char *hint_ew(uint32_t r1, uint32_t c1, uint32_t r2, uint32_t c2)
{
    const char *h = hint_1x1(r1, c1, r2, c2);
    if (*h) return h;
    bool fits = (r1 == 1 && c1 == c2) || (c1 == 1 && r1 == r2) || (r2 == 1 && c2 == c1) || (c2 == 1 && r2 == r1);
    return fits ? " — only scalars broadcast: stretch the row or column with tile(v, A)" : "";
}

static Value elementwise(Interp *I, Arith kind, Value a, Value b)
{
    bool aa = is_array(a), ba = is_array(b);
    uint32_t rows, cols;
    if (aa && ba) {
        if (as_arr(a)->rows != as_arr(b)->rows || as_arr(a)->cols != as_arr(b)->cols)
            runtime_error(I, "shape mismatch: %ux%u vs %ux%u%s",
                          as_arr(a)->rows, as_arr(a)->cols, as_arr(b)->rows, as_arr(b)->cols,
                          hint_ew(as_arr(a)->rows, as_arr(a)->cols, as_arr(b)->rows, as_arr(b)->cols));
        rows = as_arr(a)->rows; cols = as_arr(a)->cols;
    } else if (aa) { rows = as_arr(a)->rows; cols = as_arr(a)->cols; }
    else           { rows = as_arr(b)->rows; cols = as_arr(b)->cols; }

    Value fast;
    if (ew_fast(kind, a, b, rows, cols, &fast)) return fast;
    if (dual_ew_fast(kind, a, b, rows, cols, &fast)) return fast;
    size_t n = (size_t)rows * cols;
    Value *volatile tmp = n ? malloc(n * sizeof *tmp) : nullptr;
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    volatile size_t done = 0;
    if (setjmp(I->jmp)) array_build_abort(I, tmp, done, saved);   /* mixed-kind element raises */
    for (size_t k = 0; k < n; k++) {
        Value av = aa ? arr_get(as_arr(a), k) : a;
        Value bv = ba ? arr_get(as_arr(b), k) : b;
        tmp[k] = scalar_arith_k(I, kind, av, bv);
        done = k + 1;
    }
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    Value r = pack_array(tmp, n, rows, cols);
    free(tmp);
    return r;
}

/* broadcast shape for elementwise ops: array∘array (equal shapes) or array∘scalar */
static void ew_dims(Interp *I, Value a, Value b, bool *aa, bool *ba, uint32_t *rows, uint32_t *cols)
{
    *aa = is_array(a); *ba = is_array(b);
    if (*aa && *ba) {
        if (as_arr(a)->rows != as_arr(b)->rows || as_arr(a)->cols != as_arr(b)->cols)
            runtime_error(I, "shape mismatch: %ux%u vs %ux%u%s",
                          as_arr(a)->rows, as_arr(a)->cols, as_arr(b)->rows, as_arr(b)->cols,
                          hint_ew(as_arr(a)->rows, as_arr(a)->cols, as_arr(b)->rows, as_arr(b)->cols));
        *rows = as_arr(a)->rows; *cols = as_arr(a)->cols;
    } else if (*aa) { *rows = as_arr(a)->rows; *cols = as_arr(a)->cols; }
    else            { *rows = as_arr(b)->rows; *cols = as_arr(b)->cols; }
}

/* elementwise comparison -> logical (Bool) array */
static Value elementwise_cmp(Interp *I, enum TokenKind op, Value a, Value b)
{
    bool aa, ba; uint32_t rows, cols;
    ew_dims(I, a, b, &aa, &ba, &rows, &cols);
    Value fast;
    if (cmp_fast(op, a, b, rows, cols, &fast)) return fast;
    Value out = val_array(ELT_BOOL, rows, cols);    /* pre-setjmp: handler may release it */
    ArrObj *o = as_arr(out);
    size_t n = (size_t)rows * cols;
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) { value_release(out);
        memcpy(I->jmp, saved, sizeof(jmp_buf)); longjmp(I->jmp, 1); }
    for (size_t k = 0; k < n; k++) {
        Value av = aa ? arr_get(as_arr(a), k) : a;
        Value bv = ba ? arr_get(as_arr(b), k) : b;
        arr_set(o, k, scalar_cmp(I, op, av, bv));
    }
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    return out;
}

/* elementwise & | on logical arrays -> logical array */
static Value elementwise_logical(Interp *I, enum TokenKind op, Value a, Value b)
{
    bool aa, ba; uint32_t rows, cols;
    ew_dims(I, a, b, &aa, &ba, &rows, &cols);
    Value fast;
    if (logical_fast(op, a, b, rows, cols, &fast)) return fast;
    Value out = val_array(ELT_BOOL, rows, cols);
    ArrObj *o = as_arr(out);
    size_t n = (size_t)rows * cols;
    for (size_t k = 0; k < n; k++) {
        Value av = aa ? arr_get(as_arr(a), k) : a;
        Value bv = ba ? arr_get(as_arr(b), k) : b;
        if (av.kind != VAL_BOOL || bv.kind != VAL_BOOL) {
            value_release(out);
            runtime_error(I, "'%s' requires Bool operands", op == TOK_AMP ? "&" : "|");
        }
        arr_set(o, k, val_bool(op == TOK_AMP ? (av.as.b && bv.as.b) : (av.as.b || bv.as.b)));
    }
    return out;
}

static int64_t as_int_raw(const ArrObj *a, size_t q)
{
    if (a->elt == ELT_INT)  return ((const int64_t *)a->data)[q];
    return ((const unsigned char *)a->data)[q] ? 1 : 0;   /* ELT_BOOL */
}
/* C = A (m x k) * B (k x n) on doubles, row-major: the backend's gemm, or the plain loops */
static void gemm_real(const double *A, const double *B, double *C, uint32_t m, uint32_t k, uint32_t n)
{
    if (cozy_linalg()->gemm_d) { cozy_linalg()->gemm_d(A, B, C, m, k, n); return; }
    for (uint32_t i = 0; i < m; i++)
        for (uint32_t j = 0; j < n; j++) {
            double acc = 0.0;
            for (uint32_t t = 0; t < k; t++) acc += A[(size_t)i*k + t] * B[(size_t)t*n + j];
            C[(size_t)i*n + j] = acc;
        }
}

/* A real matrix as doubles. A Float matrix is read where it lies; Int and
 * Bool are converted into *own (a Bool is 1 or 0), which the caller frees. */
static const double *real_plane(const ArrObj *a, size_t n, double **own)
{
    *own = nullptr;
    if (a->elt == ELT_FLOAT) return (const double *)a->data;
    *own = malloc((n ? n : 1) * sizeof(double));
    if (!*own) abort();
    if (a->elt == ELT_INT) for (size_t q = 0; q < n; q++) (*own)[q] = (double)((const int64_t *)a->data)[q];
    else                   for (size_t q = 0; q < n; q++) (*own)[q] = ((const unsigned char *)a->data)[q] ? 1.0 : 0.0;
    return *own;
}

/* A matrix product with duals in it, as real matrix products (0.1.69).
 * A matrix of duals is its value plane plus eps times its derivative plane,
 * and eps^2 = 0, so
 *     (Av + eps Ae)(Bv + eps Be) = Av Bv + eps (Av Be + Ae Bv),
 * each term a real product for gemm. A real matrix has no derivative plane
 * and its terms are skipped. Hyper-duals have four planes (v, e1, e2, e12):
 * numbering them 0..3, plane i times plane j lands in plane i|j and vanishes
 * when i & j != 0 (that is eps1^2 = eps2^2 = 0).
 *
 * Unlike the elementwise loops this is NOT the general path's arithmetic to
 * the bit: gemm sums in its own order, and a skipped term is a zero the
 * general path would have multiplied. So the answer is checked: if any cell
 * of it is not finite, it is thrown away and the general path computes the
 * product (0 * inf is NaN there, and stays so). Finite answers agree with
 * the general path to rounding, as the Float product already does. */
[[gnu::noinline]] static bool matmul_dual(const ArrObj *x, const ArrObj *y, Value *res)
{
    bool xr = x->elt == ELT_INT || x->elt == ELT_FLOAT, yr = y->elt == ELT_INT || y->elt == ELT_FLOAT;
    bool xd = x->elt == ELT_DUAL, yd = y->elt == ELT_DUAL, xh = x->elt == ELT_HDUAL, yh = y->elt == ELT_HDUAL;
    int nc = (xd || yd) && !(xh || yh) ? 2 : (xh || yh) && !(xd || yd) ? 4 : 0;
    if (nc == 0 || !(xr || xd || xh) || !(yr || yd || yh)) return false;
    if (g_tape && nc == 2) return false;               /* recording: planes of names are not planes of numbers */
    uint32_t m = x->rows, k = x->cols, nn = y->cols;
    size_t na = (size_t)m * k, nb = (size_t)k * nn, cells = (size_t)m * nn;
    if (cells == 0 || k == 0) return false;
    int ncx = xr ? 1 : nc, ncy = yr ? 1 : nc;

    /* the planes of each side: a real matrix as it lies, a dual one unzipped */
    double *ownx = nullptr, *owny = nullptr;
    const double *A[4] = { 0 }, *B[4] = { 0 };
    if (xr) A[0] = real_plane(x, na, &ownx);
    else {
        ownx = malloc(na * (size_t)nc * sizeof(double));
        if (!ownx) abort();
        const double *d = (const double *)x->data;
        for (int c = 0; c < nc; c++) { double *pl = ownx + (size_t)c * na; A[c] = pl;
            for (size_t q = 0; q < na; q++) pl[q] = d[q * (size_t)nc + (size_t)c]; }
    }
    if (yr) B[0] = real_plane(y, nb, &owny);
    else {
        owny = malloc(nb * (size_t)nc * sizeof(double));
        if (!owny) abort();
        const double *d = (const double *)y->data;
        for (int c = 0; c < nc; c++) { double *pl = owny + (size_t)c * nb; B[c] = pl;
            for (size_t q = 0; q < nb; q++) pl[q] = d[q * (size_t)nc + (size_t)c]; }
    }

    double *C = calloc(cells * (size_t)nc, sizeof(double));     /* the result's planes */
    double *T = malloc(cells * sizeof(double));                 /* one term */
    if (!C || !T) abort();
    for (int i = 0; i < ncx; i++)
        for (int j = 0; j < ncy; j++) {
            if (i & j) continue;
            gemm_real(A[i], B[j], T, m, k, nn);
            double *pl = C + (size_t)(i | j) * cells;
            for (size_t q = 0; q < cells; q++) pl[q] += T[q];
        }
    free(T); free(ownx); free(owny);

    bool finite = true;
    for (size_t q = 0; q < cells * (size_t)nc && finite; q++) finite = isfinite(C[q]);
    if (!finite) { free(C); return false; }

    Value out = val_array(nc == 2 ? ELT_DUAL : ELT_HDUAL, m, nn);
    double *o = (double *)as_arr(out)->data;
    for (int c = 0; c < nc; c++) { const double *pl = C + (size_t)c * cells;
        for (size_t q = 0; q < cells; q++) o[q * (size_t)nc + (size_t)c] = pl[q]; }
    free(C);
    *res = out;
    return true;
}

/* The general product: one boxed scalar operation per multiply and per add.
 * It is the definition, and what computes the products the typed paths hand
 * back; it is also where a mixture that has no product raises (dual with
 * complex, a Bool across from a dual), so the cells built so far are released
 * on the way out. (Until 0.1.69 they were not: the error leaked them.) Kept
 * out of line so that matmul itself holds nothing across a setjmp. */
[[gnu::noinline]] static Value matmul_boxed(Interp *I, const ArrObj *x, const ArrObj *y)
{
    uint32_t m = x->rows, k = x->cols, nn = y->cols;
    size_t cells = (size_t)m * nn;
    Value *volatile tmp = cells ? malloc(cells * sizeof *tmp) : nullptr;
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    volatile size_t done = 0;
    if (setjmp(I->jmp)) array_build_abort(I, tmp, done, saved);   /* a product raised */
    for (uint32_t i = 0; i < m; i++)
        for (uint32_t j = 0; j < nn; j++) {
            Value acc = val_int(0);
            for (uint32_t t = 0; t < k; t++) {
                Value aik = arr_get(x, (size_t)i * k + t);
                Value bkj = arr_get(y, (size_t)t * nn + j);
                Value prod = scalar_arith_k(I, AR_MUL, aik, bkj);
                Value sum  = scalar_arith_k(I, AR_ADD, acc, prod);
                acc = sum;
            }
            tmp[(size_t)i * nn + j] = acc;
            done = (size_t)i * nn + j + 1;
        }
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    Value r = pack_array(tmp, cells, m, nn);
    free(tmp);
    return r;
}

Value call_value(Interp *I, Value callee, Value *args, uint32_t n);
/* ---- the tape, continued: the matrix product as one record, the backward
 * pass, and tapegrad ---------------------------------------------------- */

/* the value plane of a real or dual matrix (*own is to be freed) */
static const double *tape_plane(const ArrObj *a, size_t n, double **own)
{
    *own = nullptr;
    if (a->elt == ELT_FLOAT) return (const double *)a->data;
    *own = malloc((n ? n : 1) * sizeof(double));
    if (!*own) abort();
    if (a->elt == ELT_INT) for (size_t q = 0; q < n; q++) (*own)[q] = (double)((const int64_t *)a->data)[q];
    else                   for (size_t q = 0; q < n; q++) (*own)[q] = ((const Dual *)a->data)[q].v;
    return *own;
}
/* A * B while recording, a dual matrix among them: the product of the
 * values by the real kernel, m x n new nodes in a row, and one record that
 * keeps the operands. The backward pass does Abar = Zbar B' and Bbar = A'
 * Zbar, two more real products, where an element at a time would have put
 * 2 m k n nodes on the tape. False: not this shape; the general path takes it. */
static bool tape_matmul(Interp *I, Value a, Value b, Value *res)
{
    Tape *t = g_tape;
    const ArrObj *x = as_arr(a), *y = as_arr(b);
    bool xr = x->elt == ELT_INT || x->elt == ELT_FLOAT, yr = y->elt == ELT_INT || y->elt == ELT_FLOAT;
    bool xd = x->elt == ELT_DUAL, yd = y->elt == ELT_DUAL;
    if (!(xd || yd) || !(xr || xd) || !(yr || yd)) return false;
    uint32_t m = x->rows, k = x->cols, n = y->cols;
    size_t na = (size_t)m * k, nb = (size_t)k * n, cells = (size_t)m * n;
    if (cells == 0 || k == 0 || cells > TAPE_MAX) return false;
    if (xd) for (size_t q = 0; q < na; q++) (void)tape_id(I, t, ((const Dual *)x->data)[q].e);
    if (yd) for (size_t q = 0; q < nb; q++) (void)tape_id(I, t, ((const Dual *)y->data)[q].e);
    uint32_t z0 = tape_grow(I, t, (uint32_t)cells);    /* (the last thing here that can raise) */
    memset(t->node + z0, 0, cells * sizeof *t->node);
    double *ownx, *owny;
    const double *A = tape_plane(x, na, &ownx), *B = tape_plane(y, nb, &owny);
    Value out = val_array(ELT_DUAL, m, n);
    Dual *o = (Dual *)as_arr(out)->data;
    double *C = malloc(cells * sizeof *C);
    if (!C) abort();
    gemm_real(A, B, C, m, k, n);
    for (size_t q = 0; q < cells; q++) {
        if (!isfinite(C[q])) t->bad = true;
        o[q] = (Dual){ C[q], tape_name(z0 + (uint32_t)q) };
    }
    free(C); free(ownx); free(owny);
    if (t->nblk == t->capblk) {
        t->capblk = t->capblk ? t->capblk * 2 : 8;
        t->blk = realloc(t->blk, t->capblk * sizeof *t->blk);
        if (!t->blk) abort();
    }
    t->blk[t->nblk++] = (TapeBlock){ z0, m, k, n, value_retain(a), value_retain(b) };
    *res = out;
    return true;
}
static void tape_block_back(const TapeBlock *B, double *adj)
{
    const ArrObj *x = as_arr(B->a), *y = as_arr(B->b);
    uint32_t m = B->m, k = B->k, n = B->n;
    size_t na = (size_t)m * k, nb = (size_t)k * n;
    const double *zbar = adj + B->z0;
    double *ownx, *owny;
    const double *Av = tape_plane(x, na, &ownx), *Bv = tape_plane(y, nb, &owny);
    if (x->elt == ELT_DUAL) {                          /* Abar = Zbar B' */
        double *bt = malloc(nb * sizeof *bt), *abar = malloc(na * sizeof *abar);
        if (!bt || !abar) abort();
        for (uint32_t i = 0; i < k; i++) for (uint32_t j = 0; j < n; j++) bt[(size_t)j * k + i] = Bv[(size_t)i * n + j];
        gemm_real(zbar, bt, abar, m, n, k);
        const Dual *d = (const Dual *)x->data;
        for (size_t q = 0; q < na; q++) if (d[q].e != 0.0) adj[(uint32_t)d[q].e] += abar[q];
        free(bt); free(abar);
    }
    if (y->elt == ELT_DUAL) {                          /* Bbar = A' Zbar */
        double *at = malloc(na * sizeof *at), *bbar = malloc(nb * sizeof *bbar);
        if (!at || !bbar) abort();
        for (uint32_t i = 0; i < m; i++) for (uint32_t j = 0; j < k; j++) at[(size_t)j * m + i] = Av[(size_t)i * k + j];
        gemm_real(at, zbar, bbar, k, m, n);
        const Dual *d = (const Dual *)y->data;
        for (size_t q = 0; q < nb; q++) if (d[q].e != 0.0) adj[(uint32_t)d[q].e] += bbar[q];
        free(at); free(bbar);
    }
    free(ownx); free(owny);
}
/* adj[i] becomes the derivative of node `result` by node i, for every i */
static void tape_back(const Tape *t, uint32_t result, double *adj)
{
    adj[result] = 1.0;
    uint32_t bi = t->nblk;                             /* blocks lie in the order of their nodes */
    for (uint32_t i = t->count; i-- > 1; ) {
        if (bi && i == t->blk[bi - 1].z0 + t->blk[bi - 1].m * t->blk[bi - 1].n - 1) {
            const TapeBlock *B = &t->blk[--bi];
            tape_block_back(B, adj);
            i = B->z0;                                 /* (the loop steps below it) */
            continue;
        }
        double a = adj[i];
        const TapeNode *nd = &t->node[i];
        if (nd->p1) adj[nd->p1] += nd->w1 * a;
        if (nd->p2) adj[nd->p2] += nd->w2 * a;
    }
}
/* the call of f, guarded: whatever it raises, the tape is put away first */
static Value tape_call(Interp *I, Value f, Value *x, Tape *t)
{
    jmp_buf saved;
    memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        g_tape = nullptr;
        tape_free(t);
        value_release(*x);
        longjmp(I->jmp, 1);
    }
    g_tape = t;
    Value r = call_value(I, f, x, 1);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    return r;
}
/* tapegrad(f, x): the gradient of f: R^n -> R at x by one recorded evaluation
 * of f and one pass back over the record, whatever n is. A column, as
 * grad's. It raises where reverse mode cannot answer (a derivative that is
 * not finite, an operation the tape does not reach, a tape already
 * recording): the forward pass can, and autodiff.cz's grad turns to it. */
static Value bi_tapegrad(Interp *I, Value *args, uint32_t nargs)
{
    (void)nargs;
    Value f = args[0], x0 = args[1];
    if (f.kind != VAL_CLOSURE && f.kind != VAL_BUILTIN)
        runtime_error(I, "tapegrad: the first argument is a function of x, got %s", type_name(f.kind));
    bool num = x0.kind == VAL_INT || x0.kind == VAL_FLOAT;
    if (!num && !(is_array(x0) && (as_arr(x0)->elt == ELT_INT || as_arr(x0)->elt == ELT_FLOAT)))
        runtime_error(I, "tapegrad: x must be a real number or a real array, got %s%s",
                      is_array(x0) ? "an array of " : "", is_array(x0) ? elt_name(as_arr(x0)->elt) : type_name(x0.kind));
    size_t n = num ? 1 : (size_t)as_arr(x0)->rows * as_arr(x0)->cols;
    if (n == 0) runtime_error(I, "tapegrad: x is empty");
    if (n >= TAPE_MAX) runtime_error(I, "tapegrad: x has too many elements");
    if (g_tape) runtime_error(I, "reverse mode: a tape is already recording");
    Tape *t = calloc(1, sizeof *t);
    if (!t) abort();
    t->cap = (uint32_t)(n + 1) * 4 > 4096 ? (uint32_t)(n + 1) * 4 : 4096;
    t->node = calloc(t->cap, sizeof *t->node);
    if (!t->node) abort();
    t->count = (uint32_t)n + 1;                        /* nodes 1..n are the elements of x */
    Value x;
    if (num) x = val_dual(as_double(x0), tape_name(1));
    else {
        const ArrObj *a = as_arr(x0);
        x = val_array(ELT_DUAL, a->rows, a->cols);
        for (size_t q = 0; q < n; q++)
            ((Dual *)as_arr(x)->data)[q] = (Dual){ as_double(arr_get(a, q)), tape_name((uint32_t)q + 1) };
    }
    Value r = tape_call(I, f, &x, t);
    value_release(x);
    const char *why = nullptr;
    uint32_t result = 0;
    char whybuf[160];
    if (g_tape != t) why = "reverse mode: the recording was interrupted by an error caught inside the function";
    g_tape = nullptr;
    if (!why) {
        if (r.kind == VAL_DUAL) {
            double f0 = floor(r.as.d.e);
            if (r.as.d.e == 0.0) result = 0;
            else if (f0 >= 1.0 && f0 < (double)t->count && r.as.d.e == f0 + TAPE_TAG) result = (uint32_t)f0;
            else why = "reverse mode: an operation on these values is not recorded on the tape";
        } else if (r.kind != VAL_INT && r.kind != VAL_FLOAT) {
            snprintf(whybuf, sizeof whybuf, "tapegrad: the function must return a number, got %s", type_name(r.kind));
            why = whybuf;
        }
        if (!why && t->bad) why = "reverse mode: a value or a derivative along the way is not finite";
    }
    value_release(r);
    Value out = val_null();
    if (!why) {
        out = val_array(ELT_FLOAT, (uint32_t)n, 1);
        double *g = (double *)as_arr(out)->data;
        if (result) {
            double *adj = calloc(t->count, sizeof *adj);
            if (!adj) abort();
            tape_back(t, result, adj);
            for (size_t q = 0; q < n; q++) { g[q] = adj[q + 1]; if (!isfinite(g[q])) why = "reverse mode: the gradient is not finite"; }
            free(adj);
        }
    }
    tape_free(t);
    if (why) { value_release(out); runtime_error(I, "%s", why); }
    if (num) { double d = ((const double *)as_arr(out)->data)[0]; value_release(out); return val_float(d); }
    return out;
}

static Value matmul(Interp *I, Value a, Value b)
{
    ArrObj *x = as_arr(a), *y = as_arr(b);
    if (x->elt == ELT_BOOL || y->elt == ELT_BOOL) mask_refused(I, "matrix product");
    if (x->cols != y->rows)
        runtime_error(I, "matmul inner dimensions disagree: %ux%u * %ux%u%s",
                      x->rows, x->cols, y->rows, y->cols, hint_1x1(x->rows, x->cols, y->rows, y->cols));
    uint32_t m = x->rows, k = x->cols, nn = y->cols;
    /* entry 10 phase 3 (the owner's 12-second A*A): the boxed loop below
     * runs one refcounted scalar_arith per multiply — typed paths first.
     * Int stays int with the documented wrap semantics. Duals and
     * hyper-duals kept the boxed loop until 0.1.69; they are now real
     * products of their planes (matmul_dual), and the boxed loop is what
     * remains for whatever that hands back. */
    bool xa_num = x->elt == ELT_BOOL || x->elt == ELT_INT || x->elt == ELT_FLOAT;
    bool ya_num = y->elt == ELT_BOOL || y->elt == ELT_INT || y->elt == ELT_FLOAT;
    bool xa_int = x->elt == ELT_BOOL || x->elt == ELT_INT;
    bool ya_int = y->elt == ELT_BOOL || y->elt == ELT_INT;
    if (xa_int && ya_int) {                          /* exact; overflow -> float */
        Value out = val_array(ELT_INT, m, nn);
        int64_t *C = (int64_t *)as_arr(out)->data;
        bool over = false;
        for (uint32_t i = 0; i < m && !over; i++)
            for (uint32_t j = 0; j < nn && !over; j++) {
                int64_t acc = 0;
                for (uint32_t t = 0; t < k; t++) {
                    int64_t p;
                    if (__builtin_mul_overflow(as_int_raw(x, (size_t)i*k + t),
                                               as_int_raw(y, (size_t)t*nn + j), &p) ||
                        __builtin_add_overflow(acc, p, &acc)) { over = true; break; }
                }
                C[(size_t)i*nn + j] = acc;
            }
        if (!over) return out;
        value_release(out);                          /* redo in mathematics */
    }
    if (xa_num && ya_num) {                          /* real: doubles, gemm if present */
        double *ownA, *ownB;                         /* a Float matrix is read where it lies */
        const double *Ad = real_plane(x, (size_t)m * k, &ownA);
        const double *Bd = real_plane(y, (size_t)k * nn, &ownB);
        Value out = val_array(ELT_FLOAT, m, nn);
        gemm_real(Ad, Bd, (double *)as_arr(out)->data, m, k, nn);
        free(ownA); free(ownB);
        return out;
    }
    Value dres;
    if (g_tape && tape_matmul(I, a, b, &dres)) return dres;
    if (matmul_dual(x, y, &dres)) return dres;
    if ((xa_num || x->elt == ELT_COMPLEX) && (ya_num || y->elt == ELT_COMPLEX)) {
        Cplx *Az = malloc((((size_t)m * k) != 0 ? (size_t)m * k : 1) * sizeof *Az);
        Cplx *Bz = malloc((((size_t)k * nn) != 0 ? (size_t)k * nn : 1) * sizeof *Bz);
        Value out = val_array(ELT_COMPLEX, m, nn);
        Cplx *C = (Cplx *)as_arr(out)->data;
        if (!Az || !Bz) abort();
        for (size_t q = 0; q < (size_t)m * k; q++)  Az[q] = as_cplx(arr_get(x, q));
        for (size_t q = 0; q < (size_t)k * nn; q++) Bz[q] = as_cplx(arr_get(y, q));
        if (cozy_linalg()->gemm_z)
            cozy_linalg()->gemm_z(Az, Bz, C, m, k, nn);
        else
            for (uint32_t i = 0; i < m; i++)
                for (uint32_t j = 0; j < nn; j++) {
                    Cplx acc = { 0, 0 };
                    for (uint32_t t = 0; t < k; t++) {
                        Cplx p = c_mul(Az[(size_t)i*k + t], Bz[(size_t)t*nn + j]);
                        acc.re += p.re; acc.im += p.im;
                    }
                    C[(size_t)i*nn + j] = acc;
                }
        free(Az); free(Bz);
        return out;
    }
    return matmul_boxed(I, x, y);
}

static Value mldivide(Interp *I, Value A, Value B);
static Value sp_solve(Interp *I, SpObj *S, Value B);
static Value sp_lu_record(Interp *I, SpObj *S);
static Value mrdivide(Interp *I, Value num, Value den);
static Value mpow(Interp *I, Value base, Value e);
static Value lstsq(Interp *I, Value A, Value B);   /* non-square \ : least squares via QR */
static Value ad_solve(Interp *I, Value A, Value B);  /* A \ B with derivative parts (entry 43) */
static inline bool elt_is_ad(EltType e) { return e == ELT_DUAL || e == ELT_HDUAL; }
/* B / A is solved as A' \ B': while that runs, a refusal by lstsq speaks of
 * right division and of the rows of A where it would say columns. */
static bool g_rdiv = false;
static bool g_inv = false;        /* the solve in hand is inv(A): refusals say so */

/* The sparse promotion law (design entry 1), stated once. Zero-preserving
 * ops stay sparse; zero-breaking ops gate with a teaching error naming the
 * way through; the founding kernel is matvec. Dims and messages live here,
 * above sparse.c, exactly as the linalg seam does it. */
static Value sparse_empty_like(SpObj *s) { return sp_from_triplets(s->elt, s->rows, s->cols, 0, NULL, NULL, NULL); }

static Value sparse_binop(Interp *I, enum TokenKind op, Value a, Value b)
{
    if (a.kind == VAL_DUAL || b.kind == VAL_DUAL || a.kind == VAL_HDUAL || b.kind == VAL_HDUAL ||
        (is_array(a) && (as_arr(a)->elt == ELT_DUAL || as_arr(a)->elt == ELT_HDUAL)) ||
        (is_array(b) && (as_arr(b)->elt == ELT_DUAL || as_arr(b)->elt == ELT_HDUAL)))
        runtime_error(I, "sparse and dual do not mix — dense(S) if intended");
    bool sa = is_sparse(a), sb = is_sparse(b);
    switch (op) {
    case TOK_PLUS: case TOK_MINUS: {
        double sign = op == TOK_PLUS ? 1.0 : -1.0;
        if (sa && sb) {
            SpObj *x = as_sp(a), *y = as_sp(b);
            if (x->rows != y->rows || x->cols != y->cols)
                runtime_error(I, "sparse %s: dimensions disagree (%ux%u vs %ux%u)",
                              op == TOK_PLUS ? "+" : "-", x->rows, x->cols, y->rows, y->cols);
            return sp_add(x, y, sign);
        }
        if (is_num(sa ? b : a))
            runtime_error(I, "sparse %s scalar would densify — wrap in dense(S) if intended",
                          op == TOK_PLUS ? "+" : "-");
        runtime_error(I, "mixed sparse and dense %s would densify — wrap in dense(S) if intended",
                      op == TOK_PLUS ? "+" : "-");
    }
    case TOK_STAR: case TOK_DOT_STAR: {
        if (sa && is_num(b) && !(op == TOK_STAR && false)) {
            Cplx k = as_cplx(b);
            if (k.re == 0.0 && k.im == 0.0) return sparse_empty_like(as_sp(a));
            return sp_scale(as_sp(a), k, b.kind != VAL_COMPLEX);
        }
        if (sb && is_num(a)) {
            Cplx k = as_cplx(a);
            if (k.re == 0.0 && k.im == 0.0) return sparse_empty_like(as_sp(b));
            return sp_scale(as_sp(b), k, a.kind != VAL_COMPLEX);
        }
        if (op == TOK_DOT_STAR && sa && sb) {
            SpObj *x = as_sp(a), *y = as_sp(b);
            if (x->rows != y->rows || x->cols != y->cols)
                runtime_error(I, "sparse .*: dimensions disagree (%ux%u vs %ux%u)",
                              x->rows, x->cols, y->rows, y->cols);
            return sp_hadamard(x, y);
        }
        if (op == TOK_STAR && sa && sb)
            runtime_error(I, "sparse * sparse is not in the founding kernel set — dense(A) * dense(B) if intended");
        if (op == TOK_STAR && sa && is_array(b)) {
            SpObj *x = as_sp(a); ArrObj *v = as_arr(b);
            if (v->elt == ELT_BOOL || v->elt == ELT_STRING)
                runtime_error(I, "sparse * %s array is not supported", elt_name(v->elt));
            if (v->cols != 1)
                runtime_error(I, "sparse * dense: the founding kernel is matrix * column vector "
                                 "(got %ux%u on the right) — dense(S) if intended", v->rows, v->cols);
            if (v->rows != x->cols)
                runtime_error(I, "sparse * vector: inner dimensions disagree (%ux%u * %ux1)",
                              x->rows, x->cols, v->rows);
            return sp_matvec(x, v);
        }
        runtime_error(I, "this sparse %s form is not supported — dense(S) if intended",
                      op == TOK_STAR ? "*" : ".*");
    }
    case TOK_SLASH: {
        if (sa && is_num(b)) {
            Cplx k = as_cplx(b);
            if (k.re == 0.0 && k.im == 0.0)
                runtime_error(I, "sparse / 0 would densify (NaN everywhere) — dense(S) / 0 if intended");
            double d2 = k.re * k.re + k.im * k.im;
            Cplx inv = { k.re / d2, -k.im / d2 };
            return sp_scale(as_sp(a), inv, b.kind != VAL_COMPLEX);
        }
        runtime_error(I, "this sparse / form is not supported — dense(S) if intended");
    }
    case TOK_BACKSLASH:
        if (sa && is_array(b)) return sp_solve(I, as_sp(a), b);      /* 0.1.82: the direct solve */
        runtime_error(I, "sparse \\ solves S x = b for a dense b (a column, or a matrix of right-hand sides)%s",
                      sa ? "" : " — the sparse matrix goes on the left");
    default:
        runtime_error(I, "this operation on sparse is not supported — dense(S) if intended");
    }
}

static Value array_binop(Interp *I, enum TokenKind op, Value a, Value b)
{
    if (is_sparse(a) || is_sparse(b)) return sparse_binop(I, op, a, b);
    switch (op) {
    case TOK_STAR:
        if (is_array(a) && is_array(b)) return matmul(I, a, b);
        return elementwise(I, AR_MUL, a, b);                 /* scalar × array */
    case TOK_DOT_STAR:      return elementwise(I, AR_MUL, a, b);

    case TOK_BACKSLASH:                                       /* mldivide: solve A x = b */
        if (is_array(a) && is_array(b)) return mldivide(I, a, b);
        if (!is_array(a))               return elementwise(I, AR_LDIV, a, b);  /* scalar \ array */
        runtime_error(I, "left division: array \\ scalar is not conformable (use .\\ for elementwise)");
    case TOK_DOT_BACKSLASH: return elementwise(I, AR_LDIV, a, b);

    case TOK_SLASH:                                           /* mrdivide: solve x A = b */
        if (is_array(a) && is_array(b)) return mrdivide(I, a, b);
        if (!is_array(b))               return elementwise(I, AR_DIV, a, b);   /* array / scalar */
        runtime_error(I, "right division: scalar / array is not conformable (use ./ for elementwise)");
    case TOK_DOT_SLASH:     return elementwise(I, AR_DIV, a, b);

    case TOK_CARET:
        if (is_array(a)) return mpow(I, a, b);
        runtime_error(I, "'^' needs a matrix base; scalar ^ matrix is not supported");
    case TOK_DOT_CARET:     return elementwise(I, AR_POW, a, b);

    case TOK_EQ: case TOK_NE: case TOK_LT: case TOK_LE: case TOK_GT: case TOK_GE:
        return elementwise_cmp(I, op, a, b);
    case TOK_AMP: case TOK_PIPE:
        return elementwise_logical(I, op, a, b);

    default:                                                 /* + and - */
        return elementwise(I, arith_of(op), a, b);
    }
}

Value transpose(Interp *I, Value v, bool conj)
{
    if (is_sparse(v)) return sp_transpose(as_sp(v), conj);
    if (v.kind == VAL_TENSOR)                   /* (which pair of axes? it has more than two) */
        runtime_error(I, "a tensor has no transpose: permute(T, p) reorders its axes, as in permute(T, [2, 1, 3])");
    if (!is_array(v)) return value_retain(v);   /* transpose of a scalar is itself */
    ArrObj *a = as_arr(v);
    Value out = val_array(a->elt, a->cols, a->rows);
    ArrObj *o = as_arr(out);
    for (uint32_t i = 0; i < a->rows; i++)
        for (uint32_t j = 0; j < a->cols; j++) {
            Value e = arr_get(a, (size_t)i * a->cols + j);
            if (conj && e.kind == VAL_COMPLEX) e.as.z.im = -e.as.z.im;
            arr_set(o, (size_t)j * a->rows + i, e);
        }
    return out;
}

/* ---- singular to working precision (design entry 45) ----------------------
 * A kernel refuses a matrix when a pivot is exactly zero. A matrix that is
 * singular before rounding (rank-deficient in exact arithmetic, then rounded
 * when it was formed or while it was eliminated) leaves a pivot of 1e-17
 * instead, on one backend or on both, and the "solution" is numbers of size
 * 1e15. Owner's ruling (2026-12-16): refuse it, on every backend.
 *
 * The test has two stages. The first is nearly free: three extra right-hand
 * sides ride along in the same solve (solve_probe), and the size of their
 * solutions bounds the norm of the inverse from below. A system whose bound
 * leaves it above SOLVE_ZONE times the line is answered with nothing more
 * done.
 *
 * Below that, the second stage decides (solve_singular). It scales the rows
 * and then the columns of A by powers of two so that the largest entry of
 * each is in [1/2, 1) (exact: a power of two changes no digit), and refuses
 * when 1 / ||inverse of that matrix||_F is at most 16 eps. The inverse is
 * taken through a QR of our own, not through the kernel: a matrix refused
 * on one backend is then refused on all, in the same words. Scaling
 * first is what lets [1, 1; 1e-20, 2e-20] and the X'X of regressors in
 * different units through: they are badly scaled, not singular. Measured
 * (design entry 45; tests/ref_singular.py runs the check on every build):
 * matrices singular before rounding sit at or below 2.4 eps, regular ones
 * with a condition number of 1e14 at 33 eps or more; the line falls at a
 * condition number between 1e15 and 1e16.
 *
 * Neither the pivots nor a QR diagonal can do this: both were measured, and
 * both have a long tail (a singular matrix whose leading block is itself
 * badly conditioned leaves a last pivot far above the noise). The norm of
 * the inverse has none, because the factorization is backward stable: what
 * it inverts is within rounding of A, and so is at least as nearly singular
 * as rounding allows. */
#define SOLVE_PROBES 3
#define SOLVE_ZONE   1e4

/* Probe right-hand sides: fixed, generic reals of size 1/2 to 3/2 with mixed
 * signs. Generic, because a column of +-1 is exactly orthogonal to a null
 * vector such as (1, -1, 0, ...) half the time, and then it sees nothing.
 * The first SOLVE_TAB rows are kept in a table, so that a small solve in a
 * loop does not hash thirty numbers each time round. */
#define SOLVE_TAB 64
static double solve_probe_hash(uint32_t i, uint32_t j)
{
    uint64_t h = ((uint64_t)i + 1) * 0x9E3779B97F4A7C15ull ^ ((uint64_t)j + 1) * 0xC2B2AE3D27D4EB4Full;
    h ^= h >> 29; h *= 0xBF58476D1CE4E5B9ull; h ^= h >> 32;
    double u = (double)(h >> 11) * 0x1.0p-53;                 /* [0, 1) */
    return (h & 1 ? -1.0 : 1.0) * (0.5 + u);
}
static double solve_probe(uint32_t i, uint32_t j)
{
    static double tab[SOLVE_TAB][SOLVE_PROBES];
    static bool ready = false;
    if (!ready) {
        for (uint32_t r = 0; r < SOLVE_TAB; r++)
            for (uint32_t c = 0; c < SOLVE_PROBES; c++) tab[r][c] = solve_probe_hash(r, c);
        ready = true;
    }
    return i < SOLVE_TAB ? tab[i][j] : solve_probe_hash(i, j);
}

/* The line: 1 / ||inverse of the scaled matrix||_F at or below this is
 * singular. That number is how far the scaled matrix, whose entries are of
 * size 1, is from the nearest singular one. It does not grow with n: over
 * 97,712 matrices singular before rounding, of sizes 2 to 600, it was at
 * most 2.4 eps, reached at n = 5 and again at n = 600. (A line of 4 n eps, the
 * convention for rank, was the first draft. At n = 100 it refused nine in
 * ten regular matrices with a condition number of 1e14.) */
#define SOLVE_LINE (16.0 * DBL_EPSILON)

/* The power of two just above x (frexp's exponent, as a number): what a row
 * or a column is divided by. Read from the bits, so that nothing on the
 * path of a small solve calls into libm. false for a number whose power is
 * not an ordinary double (zero, subnormal, the top binade, not finite),
 * which the caller treats as "do not scale here". */
static bool solve_pow2(double x, double *p2)
{
    uint64_t bits; memcpy(&bits, &x, sizeof bits);
    uint64_t e = (bits >> 52) & 0x7ff;
    if (e == 0 || e >= 0x7fe) return false;
    bits = (e + 1) << 52;
    memcpy(p2, &bits, sizeof bits);
    return true;
}

/* Stage one works on the scaled matrix S = R A C too, without forming it. R
 * and C are the powers of two that stage two will use (rows, then columns,
 * largest entry into [1/2, 1)). A right-hand side R^-1 p gives A^-1 R^-1 p,
 * and C^-1 times that is S^-1 p: so ||C^-1 z|| / ||p|| is a lower bound on
 * ||inv(S)||, and stage one is the same question as stage two, asked
 * cheaply. (Asked of A itself, as it first was, every badly scaled system
 * looked suspect and was sent to stage two: 27.8 ms for a 300 x 300 system
 * that takes 2.7.) rinv[i] = 2^(row exponent i) scales a probe on its way
 * in, cinv[j] = 2^(column exponent j) a solution on its way out. */
typedef struct { double best; } SolveSeen;   /* the largest ||S^-1 p|| / ||p|| seen so far */

/* One right-hand side's evidence: ymax * sqrt(ysum2) is ||C^-1 z||, p2 is ||p||^2. */
static void solve_see(SolveSeen *seen, double ymax, double ysum2, double p2)
{
    if (!(p2 > 0.0) || !isfinite(p2)) return;                 /* a zero or unreadable right-hand side says nothing */
    if (!isfinite(ymax) || !isfinite(ysum2)) { seen->best = INFINITY; return; }
    double r = ymax * sqrt(ysum2 / p2);
    if (r > seen->best) seen->best = r;
}

/* The caller's own right-hand sides are probes too, and free: column j of
 * the answer over column j of B is one more lower bound. They are what
 * makes the screen safe where it matters: a null direction that all three
 * fixed probes happen to miss is seen by b unless b misses it too. For inv,
 * where B is the identity, they are the columns of the inverse. At most
 * SOLVE_OWN columns are read (6 microseconds each at n = 300); a column
 * that is zero or not finite on either side says nothing. Exactly one of Xd
 * and Xc is given. */
#define SOLVE_OWN 8
static void solve_own(SolveSeen *seen, uint32_t n, uint32_t m, ArrObj *b, const double *Xd, const Cplx *Xc, uint32_t mp,
                      const double *rinv, const double *cinv)
{
    bool breal = b->elt != ELT_COMPLEX;
    for (uint32_t j = 0; j < m && j < SOLVE_OWN; j++) {
        double bmax = 0.0, ymax = 0.0, b2 = 0.0, y2 = 0.0;
        bool bad = false;
        for (int pass = 0; pass < 2 && !bad; pass++) {        /* the largest of each, then the sums of scaled squares */
            for (uint32_t i = 0; i < n; i++) {
                double bm, ym;
                if (breal) bm = fabs(as_double(arr_get(b, (size_t)i * m + j)));
                else { Cplx z = as_cplx(arr_get(b, (size_t)i * m + j)); bm = hypot(z.re, z.im); }
                if (Xd) ym = fabs(Xd[(size_t)i * mp + j]);
                else    ym = hypot(Xc[(size_t)i * mp + j].re, Xc[(size_t)i * mp + j].im);
                bm /= rinv[i];                                /* R b */
                ym *= cinv[i];                                /* C^-1 x */
                if (!isfinite(bm) || !isfinite(ym)) { bad = true; break; }
                if (pass == 0) {
                    if (bm > bmax) bmax = bm;
                    if (ym > ymax) ymax = ym;
                } else {
                    b2 += (bm / bmax) * (bm / bmax);
                    y2 += (ym / ymax) * (ym / ymax);
                }
            }
            if (!(bmax > 0.0) || !(ymax > 0.0)) bad = true;
        }
        if (!bad) solve_see(seen, ymax / bmax, y2, b2);
    }
}

/* ||inv(R)||_F for an upper triangular R (the upper triangle of an n x n
 * block, row-major, `stride` entries from one row to the next), and in
 * *bigrow the row of the inverse with the largest norm. Infinite when a
 * diagonal entry is zero or the inverse is not finite. One column of the
 * inverse at a time, by back substitution: n numbers of working space. */
static double upper_inverse_norm(const Cplx *R, uint32_t n, size_t stride, uint32_t *bigrow)
{
    *bigrow = 0;
    Cplx   *x    = malloc((size_t)(n ? n : 1) * sizeof *x);
    double *row2 = calloc(n ? n : 1, sizeof *row2);
    if (!x || !row2) abort();
    bool finite = true;
    for (uint32_t k = 0; k < n && finite; k++)
        if (c_abs(R[(size_t)k * stride + k]) == 0.0) { finite = false; *bigrow = k; }
    for (uint32_t j = 0; j < n && finite; j++) {              /* column j of the inverse: R x = e_j */
        for (int64_t ii = (int64_t)j; ii >= 0; ii--) {
            uint32_t i = (uint32_t)ii;
            Cplx acc = i == j ? (Cplx){ 1.0, 0.0 } : (Cplx){ 0.0, 0.0 };
            for (uint32_t k = i + 1; k <= j; k++) acc = c_sub(acc, c_mul(R[(size_t)i * stride + k], x[k]));
            x[i] = c_div(acc, R[(size_t)i * stride + i]);
            double m = c_abs(x[i]);
            if (!isfinite(m)) { finite = false; break; }
            row2[i] += m * m;
        }
    }
    double sum2 = 0.0, best = -1.0;
    if (finite)
        for (uint32_t i = 0; i < n; i++) {
            sum2 += row2[i];
            if (row2[i] > best) { best = row2[i]; *bigrow = i; }
        }
    free(x); free(row2);
    return finite && isfinite(sum2) ? sqrt(sum2) : INFINITY;
}

/* Householder QR of the n x n matrix S, in place: on return its upper
 * triangle is R. What was below the diagonal is not kept (Q is not wanted:
 * it is unitary, and ||inv(S)||_F is ||inv(R)||_F without it). */
static void square_qr(Cplx *S, uint32_t n)
{
    Cplx *v = malloc((size_t)(n ? n : 1) * sizeof *v);
    if (!v) abort();
    for (uint32_t k = 0; k < n; k++) {
        double nrm = 0.0;
        for (uint32_t i = k; i < n; i++) { double m = c_abs(S[(size_t)i * n + k]); nrm += m * m; }
        nrm = sqrt(nrm);
        if (nrm == 0.0) continue;                             /* nothing left of this column: r_kk = 0 */
        Cplx xk = S[(size_t)k * n + k]; double axk = c_abs(xk);
        Cplx alpha = axk > 0 ? c_scale(-nrm / axk, xk) : (Cplx){ -nrm, 0.0 };
        double vn2 = 0.0;
        for (uint32_t i = k; i < n; i++) v[i] = S[(size_t)i * n + k];
        v[k] = c_sub(v[k], alpha);
        for (uint32_t i = k; i < n; i++) { double m = c_abs(v[i]); vn2 += m * m; }
        if (vn2 > 0.0)
            for (uint32_t j = k + 1; j < n; j++) {
                Cplx w = { 0.0, 0.0 };
                for (uint32_t i = k; i < n; i++) w = c_add(w, c_mul(c_conj(v[i]), S[(size_t)i * n + j]));
                w = c_scale(2.0 / vn2, w);
                for (uint32_t i = k; i < n; i++) S[(size_t)i * n + j] = c_sub(S[(size_t)i * n + j], c_mul(v[i], w));
            }
        S[(size_t)k * n + k] = alpha;
        for (uint32_t i = k + 1; i < n; i++) S[(size_t)i * n + k] = (Cplx){ 0.0, 0.0 };
    }
    free(v);
}

/* How a refused matrix is described. */
typedef enum { DEP_ZERO, DEP_BEFORE, DEP_OTHERS } DepKind;

/* Stage two, and the whole of the verdict on a matrix a kernel refused. Is
 * the n x n matrix a (numeric, finite: the caller has looked) singular to
 * working precision? This is code of our own from end to end (a scaling, a
 * QR, a back substitution), so the answer is the same on every backend. On
 * true, *which is the column to name and *how says in which words: it is
 * zero; it is the first that is a combination of the columns before it
 * (lstsq's test of the QR diagonal, on the scaled matrix); or, where no
 * single diagonal entry gives the dependency away, it is the column that
 * weighs most in it (the largest row of the inverse). Allocates and frees
 * its own; raises nothing. */
static bool solve_singular(ArrObj *a, uint32_t *which, DepKind *how)
{
    uint32_t n = a->rows;
    *which = 0; *how = DEP_OTHERS;
    Cplx   *S  = calloc((size_t)n * n, sizeof *S);
    double *cn = calloc(n, sizeof *cn);                       /* column lengths of the scaled matrix */
    if (!S || !cn) abort();
    bool singular = false, decided = false;
    for (uint32_t i = 0; i < n; i++) {                        /* rows: largest entry into [1/2, 1) */
        double big = 0.0;
        for (uint32_t j = 0; j < n; j++) {
            Cplx z = as_cplx(arr_get(a, (size_t)i * n + j));
            S[(size_t)i * n + j] = z;
            double m = c_abs(z);
            if (m > big) big = m;
        }
        if (big == 0.0) continue;                             /* a zero row: the QR will find the column it costs */
        int e; (void)frexp(big, &e);
        for (uint32_t j = 0; j < n; j++) {
            S[(size_t)i * n + j].re = ldexp(S[(size_t)i * n + j].re, -e);
            S[(size_t)i * n + j].im = ldexp(S[(size_t)i * n + j].im, -e);
        }
    }
    for (uint32_t j = 0; j < n && !decided; j++) {            /* then columns */
        double big = 0.0;
        for (uint32_t i = 0; i < n; i++) { double m = c_abs(S[(size_t)i * n + j]); if (m > big) big = m; }
        if (big == 0.0) { singular = decided = true; *which = j; *how = DEP_ZERO; break; }
        int e; (void)frexp(big, &e);
        double len2 = 0.0;
        for (uint32_t i = 0; i < n; i++) {
            S[(size_t)i * n + j].re = ldexp(S[(size_t)i * n + j].re, -e);
            S[(size_t)i * n + j].im = ldexp(S[(size_t)i * n + j].im, -e);
            double m = c_abs(S[(size_t)i * n + j]);
            len2 += m * m;
        }
        cn[j] = sqrt(len2);
    }
    if (!decided) {
        square_qr(S, n);
        uint32_t bigrow;
        double F = upper_inverse_norm(S, n, n, &bigrow);
        singular = !(1.0 / F > SOLVE_LINE);
        if (singular) {
            *which = bigrow; *how = DEP_OTHERS;
            for (uint32_t k = 0; k < n; k++)
                if (c_abs(S[(size_t)k * n + k]) <= SOLVE_LINE * cn[k]) { *which = k; *how = DEP_BEFORE; break; }
        }
    }
    free(S); free(cn);
    return singular;
}

/* The words. One refusal for a matrix that is singular, whether a pivot was
 * exactly zero or only rounding: which of the two happens is a backend's
 * business, and the message must not be. */
static void solve_refuse(Interp *I, bool known, uint32_t which, DepKind how)
{
    const char *who = g_inv ? "inv" : g_rdiv ? "right division" : "left division";
    const char *fix = g_inv ? "pinv(A) is the pseudo-inverse"
                    : g_rdiv ? "b * pinv(A) gives the minimum-norm least-squares solution"
                    :          "pinv(A) * b gives the minimum-norm least-squares solution";
    const char *col = g_rdiv ? "row" : "column";
    if (!known) runtime_error(I, "%s: matrix is singular to working precision; %s", who, fix);
    if (how == DEP_ZERO)
        runtime_error(I, "%s: matrix is singular: %s %u is zero; %s", who, col, which + 1, fix);
    if (how == DEP_BEFORE)
        runtime_error(I, "%s: matrix is singular to working precision: %s %u is a combination of the %s; %s",
                      who, col, which + 1, g_rdiv ? "rows above it" : "columns before it", fix);
    runtime_error(I, "%s: matrix is singular to working precision: %s %u is a combination of the others; %s",
                  who, col, which + 1, fix);
}

/* A \ B when A has a nan in it: nan, every entry, on every backend (owner's
 * ruling, 2026-12-16). Elimination would get there by itself on the built-in
 * kernels; LAPACK's pivot search compares with nan, finds "no pivot" and
 * reports a singular matrix, which is a different answer to the same
 * question. */
static Value solve_all_nan(bool real, uint32_t n, uint32_t m)
{
    Value out = val_array(real ? ELT_FLOAT : ELT_COMPLEX, n, m);
    ArrObj *R = as_arr(out);
    for (size_t k = 0; k < (size_t)n * m; k++) {
        if (real) ((double *)R->data)[k] = NAN;
        else      ((Cplx   *)R->data)[k] = (Cplx){ NAN, NAN };
    }
    return out;
}

/* Solve A X = B for X (A square n×n, B n×m), Gaussian elimination with partial
 * pivoting carried out in complex; returns Float when all inputs are real
 * (real arithmetic in Cplx keeps imaginary parts exactly zero), else Complex. */
static Value mldivide(Interp *I, Value A, Value B)
{
    ArrObj *a = as_arr(A), *b = as_arr(B);
    if (a->elt == ELT_BOOL || b->elt == ELT_BOOL) mask_refused(I, "matrix division");
    if (a->elt == ELT_STRING || b->elt == ELT_STRING || a->elt == ELT_DATE || b->elt == ELT_DATE)
        runtime_error(I, "matrix division: expected numeric matrices, got %s elements",
                      elt_name(a->elt == ELT_STRING || a->elt == ELT_DATE ? a->elt : b->elt));
    if (elt_is_ad(a->elt) || elt_is_ad(b->elt)) return ad_solve(I, A, B);
    uint32_t n = a->rows, m = b->cols;
    if (a->cols != n)
        return lstsq(I, A, B);          /* non-square: overdetermined least squares (QR) */
    if (b->rows != n)
        runtime_error(I, "left division dimensions disagree: %ux%u \\ %ux%u%s",
                      a->rows, a->cols, b->rows, b->cols, hint_1x1(a->rows, a->cols, b->rows, b->cols));

    bool real_in = a->elt != ELT_COMPLEX && b->elt != ELT_COMPLEX;
    if (n == 0) return val_array(real_in ? ELT_FLOAT : ELT_COMPLEX, 0, m);

    /* The matrix is read once, into the buffer the kernel will destroy, and
     * looked at there: for a nan (the answer is then nan: solve_all_nan) and
     * for the largest entry of each row, then of each column of the
     * row-scaled matrix, which give the scaling. (Looked at through arr_get
     * and hypot, three times over, this cost more than the solve: 6.3 ms
     * against 2.7 for a 300 x 300 system. `make bench` said so.) */
    uint32_t mp = m + SOLVE_PROBES;                           /* the caller's columns, then the probes */
    bool real_fast = real_in && cozy_linalg()->solve_d;
    bool has_nan = false, has_inf = false, wild = false;     /* wild: a scale that is not an ordinary double */
    /* One block for everything, and the stack for a small system: no malloc
     * on the path of a 2 x 2 solve in a loop. */
    size_t per = real_fast ? 1 : 2;                           /* doubles to an entry */
    size_t need = 2 * (size_t)n + per * ((size_t)n * n + (size_t)n * mp);
    double onstack[640];
    double *block = need <= sizeof onstack / sizeof onstack[0] ? onstack : malloc(need * sizeof *block);
    if (!block) abort();
    double *rinv = block, *cinv = block + n;
    double *LUd = real_fast ? block + 2 * (size_t)n : nullptr;
    double *Xd  = real_fast ? LUd + (size_t)n * n : nullptr;
    Cplx   *LU  = real_fast ? nullptr : (Cplx *)(block + 2 * (size_t)n);
    Cplx   *X   = real_fast ? nullptr : LU + (size_t)n * n;
#define SOLVE_FREE() do { if (block != onstack) free(block); } while (0)
    bool raw = real_fast && a->elt == ELT_FLOAT;              /* doubles already: copy them, do not ask for each */
    if (raw) memcpy(LUd, a->data, (size_t)n * n * sizeof *LUd);
    for (uint32_t i = 0; i < n; i++) {                        /* rows */
        double big = 0.0;
        if (raw) {
            const double *row = LUd + (size_t)i * n;
            double sum = 0.0;                                 /* nan + anything is nan: one test a row, not one an entry */
            for (uint32_t j = 0; j < n; j++) { double v = fabs(row[j]); sum += v; if (v > big) big = v; }
            if (sum != sum) {                                 /* a nan, or inf and nothing else that is wrong */
                for (uint32_t j = 0; j < n; j++) if (row[j] != row[j]) has_nan = true;
            }
        } else
            for (uint32_t j = 0; j < n; j++) {
                double v;
                if (real_fast) {                              /* integers or logicals: no nan to look for */
                    v = as_double(arr_get(a, (size_t)i * n + j));
                    LUd[(size_t)i * n + j] = v;
                    v = fabs(v);
                } else {
                    Cplx z = as_cplx(arr_get(a, (size_t)i * n + j));
                    LU[(size_t)i * n + j] = z;
                    if (z.re != z.re || z.im != z.im) has_nan = true;
                    v = fabs(z.re) > fabs(z.im) ? fabs(z.re) : fabs(z.im);   /* a scale, not a modulus */
                }
                if (v > big) big = v;
            }
        rinv[i] = 1.0;
        if (!isfinite(big)) has_inf = true;
        else if (big > 0.0 && !solve_pow2(big, &rinv[i])) wild = true;   /* let stage two do it, with ldexp */
    }
    /* nan in A: every entry of the answer is nan (ruled at 0.1.92). inf in A: the same (ruled at 0.2.6).
     * What elimination makes of an inf depended on the kernel: OpenBLAS gave LAPACK's answer, the built-in
     * kernels that or nan throughout, one time in ten (tests/ref_singular.py part 8, design entry 50), and
     * LAPACK's own answer depends on the BLAS once a nan has arisen in it. One answer on every machine. */
    if (has_nan || has_inf) { SOLVE_FREE(); return solve_all_nan(real_in, n, m); }
    for (uint32_t j = 0; j < n; j++) cinv[j] = 0.0;           /* columns of the row-scaled matrix: largest entries first */
    if (!wild)
        for (uint32_t i = 0; i < n; i++) {
            double r = 1.0 / rinv[i];
            if (real_fast)
                for (uint32_t j = 0; j < n; j++) { double v = fabs(LUd[(size_t)i * n + j]) * r; if (v > cinv[j]) cinv[j] = v; }
            else
                for (uint32_t j = 0; j < n; j++) {
                    Cplx z = LU[(size_t)i * n + j];
                    double v = (fabs(z.re) > fabs(z.im) ? fabs(z.re) : fabs(z.im)) * r;
                    if (v > cinv[j]) cinv[j] = v;
                }
        }
    for (uint32_t j = 0; j < n; j++) {
        double big = cinv[j];
        cinv[j] = 1.0;
        if (big > 0.0 && !solve_pow2(big, &cinv[j])) wild = true;
    }
    double pnorm2[SOLVE_PROBES] = { 0 };
    for (uint32_t i = 0; i < n; i++) {                        /* right-hand sides: the caller's, then R^-1 times each probe */
        for (uint32_t j = 0; j < m; j++) {
            if (real_fast) Xd[(size_t)i * mp + j] = as_double(arr_get(b, (size_t)i * m + j));
            else           X[(size_t)i * mp + j]  = as_cplx(arr_get(b, (size_t)i * m + j));
        }
        for (uint32_t j = 0; j < SOLVE_PROBES; j++) {
            double pr = solve_probe(i, j);
            pnorm2[j] += pr * pr;
            if (real_fast) Xd[(size_t)i * mp + m + j] = pr * rinv[i];
            else           X[(size_t)i * mp + m + j]  = (Cplx){ pr * rinv[i], 0.0 };
        }
    }
    if ((real_fast ? cozy_linalg()->solve_d(LUd, Xd, n, mp) : cozy_linalg()->solve(LU, X, n, mp)) != 0) {
        SOLVE_FREE();
        uint32_t which = 0; DepKind how = DEP_OTHERS;         /* an exactly zero pivot: say which column */
        bool known = solve_singular(a, &which, &how);
        solve_refuse(I, known, which, how);
    }
    SolveSeen seen = { 0.0 };
    for (uint32_t j = 0; j < SOLVE_PROBES; j++) {
        double ymax = 0.0, y2 = 0.0;
        bool bad = false;
        for (int pass = 0; pass < 2 && !bad; pass++)
            for (uint32_t i = 0; i < n; i++) {
                double ym = real_fast ? fabs(Xd[(size_t)i * mp + m + j])
                                      : hypot(X[(size_t)i * mp + m + j].re, X[(size_t)i * mp + m + j].im);
                ym *= cinv[i];
                if (!isfinite(ym)) { bad = true; break; }
                if (pass == 0) { if (ym > ymax) ymax = ym; }
                else if (ymax > 0.0) y2 += (ym / ymax) * (ym / ymax);
            }
        solve_see(&seen, bad ? INFINITY : ymax, bad ? INFINITY : y2, pnorm2[j]);
    }
    solve_own(&seen, n, m, b, Xd, X, mp, rinv, cinv);
    /* 1 / seen.best can only overestimate 1 / ||inv(S)||. Well above the line: answered. */
    bool suspect = wild || !(1.0 / seen.best > SOLVE_ZONE * SOLVE_LINE);

    Value out = val_array(real_in ? ELT_FLOAT : ELT_COMPLEX, n, m);
    ArrObj *R = as_arr(out);
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t j = 0; j < m; j++) {
            if (real_fast)    ((double *)R->data)[(size_t)i * m + j] = Xd[(size_t)i * mp + j];
            else if (real_in) ((double *)R->data)[(size_t)i * m + j] = X[(size_t)i * mp + j].re;
            else              ((Cplx   *)R->data)[(size_t)i * m + j] = X[(size_t)i * mp + j];
        }
    SOLVE_FREE();
#undef SOLVE_FREE
    if (suspect) {
        uint32_t which; DepKind how;
        if (solve_singular(a, &which, &how)) { value_release(out); solve_refuse(I, true, which, how); }
    }
    return out;
}

/* B / A solves X A = B, i.e. X = (A' \ B')' with plain transposes. */
static Value mrdivide(Interp *I, Value num, Value den)
{
    Value At = transpose(I, den, false);   /* pre-setjmp: handler releases them */
    Value Bt = transpose(I, num, false);
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) { value_release(At); value_release(Bt); g_rdiv = false;
        memcpy(I->jmp, saved, sizeof(jmp_buf)); longjmp(I->jmp, 1); }
    g_rdiv = true;
    Value Xt = mldivide(I, At, Bt);        /* may raise: shape mismatch, singular */
    g_rdiv = false;
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    Value X  = transpose(I, Xt, false);
    value_release(At); value_release(Bt); value_release(Xt);
    return X;
}

static Value identity(uint32_t n)
{
    Value m = val_array(ELT_INT, n, n);
    int64_t *d = (int64_t *)as_arr(m)->data;
    for (uint32_t i = 0; i < n; i++) d[(size_t)i * n + i] = 1;
    return m;
}

/* A^p for square A and integer p: exponentiation by squaring; p<0 inverts first
 * (A^-1 = A \ I), p==0 is the identity. */
static Value identity(uint32_t n);
static Value mldivide(Interp *I, Value A, Value B);

/* A^-1 as A \ I with the identity released even when mldivide raises. */
static Value inv_via_solve(Interp *I, Value A, uint32_t n)
{
    Value id = identity(n);
    bool was = g_inv;                      /* inv inside a division inside an inv: put back what was there */
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) { value_release(id); g_inv = was;
        memcpy(I->jmp, saved, sizeof(jmp_buf)); longjmp(I->jmp, 1); }
    g_inv = true;
    Value r = mldivide(I, A, id);
    g_inv = was;
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    value_release(id);
    return r;
}

static Value mpow(Interp *I, Value base, Value e)
{
    if (!is_array(base)) runtime_error(I, "matrix power: base must be a matrix");
    ArrObj *b = as_arr(base);
    if (b->rows != b->cols)
        runtime_error(I, "matrix power requires a square matrix (got %ux%u)", b->rows, b->cols);
    if (e.kind != VAL_INT)
        runtime_error(I, "matrix power exponent must be an integer");
    /* the products below refuse strings and dates; refuse them here, before
     * the accumulator and the identity exist (0.1.73: both were left behind) */
    if (b->elt == ELT_STRING || b->elt == ELT_DATE)
        runtime_error(I, "matrix power: expected a numeric matrix, got %s elements", elt_name(b->elt));
    if (b->elt == ELT_BOOL) mask_refused(I, "matrix power");
    uint32_t n = b->rows;
    int64_t p = e.as.i;

    Value acc;
    if (p < 0) { acc = inv_via_solve(I, base, n); p = -p; }
    else       acc = value_retain(base);

    Value result = identity(n);
    while (p > 0) {
        if (p & 1) { Value t = matmul(I, result, acc); value_release(result); result = t; }
        p >>= 1;
        if (p > 0) { Value t = matmul(I, acc, acc); value_release(acc); acc = t; }
    }
    value_release(acc);
    return result;
}

/* ------------------------------------------------------------------ */
/* literal decoding                                                    */
/* ------------------------------------------------------------------ */
int64_t parse_int_lit(const char *s, uint32_t len)
{
    if (len > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        int64_t v = 0;
        for (uint32_t k = 2; k < len; k++) {
            char c = s[k]; if (c == '_') continue;
            int d = (c <= '9') ? c - '0' : (c | 0x20) - 'a' + 10;
            v = v * 16 + d;
        }
        return v;
    }
    if (len > 2 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) {
        int64_t v = 0;
        for (uint32_t k = 2; k < len; k++) { if (s[k] == '_') continue; v = v * 2 + (s[k] - '0'); }
        return v;
    }
    int64_t v = 0;
    for (uint32_t k = 0; k < len; k++) { if (s[k] == '_') continue; v = v * 10 + (s[k] - '0'); }
    return v;
}

double parse_float_lit(const char *s, uint32_t len)
{
    char buf[64]; uint32_t j = 0;
    for (uint32_t k = 0; k < len && j < sizeof buf - 1; k++)
        if (s[k] != '_') buf[j++] = s[k];
    buf[j] = '\0';
    return strtod(buf, nullptr);
}

Value decode_string(const char *s, uint32_t len)
{
    /* s includes the surrounding quotes */
    char *buf = malloc(len);                 /* decoded is never longer than raw */
    uint32_t j = 0;
    if (s[0] == '"') {
        for (uint32_t k = 1; k < len - 1; k++) {
            if (s[k] == '\\' && k + 1 < len - 1) {
                char e = s[++k];
                switch (e) {
                case 'n': buf[j++] = '\n'; break;  case 't': buf[j++] = '\t'; break;
                case 'r': buf[j++] = '\r'; break;  case '0': buf[j++] = '\0'; break;
                case '\\': buf[j++] = '\\'; break; case '"': buf[j++] = '"';  break;
                default:  buf[j++] = e;    break;
                }
            } else buf[j++] = s[k];
        }
    } else {                                  /* single-quoted raw, '' -> ' */
        for (uint32_t k = 1; k < len - 1; k++) {
            if (s[k] == '\'' && k + 1 < len - 1 && s[k+1] == '\'') { buf[j++] = '\''; k++; }
            else buf[j++] = s[k];
        }
    }
    Value v = val_string(buf, j);
    free(buf);
    return v;
}

/* ------------------------------------------------------------------ */
/* evaluator                                                           */
/* ------------------------------------------------------------------ */

/* THE BOOL RULE (0.2.9, design entry 54; the owner's ruling of 2026-12-17).
 * A mask is counted by sum, mean and cumsum, and is a mask to whatever
 * returns masks or positions (any, all, find, nnz, sort, order, argmax,
 * min and max of a mask by itself, pick, indexing). Everything else that
 * wants numbers refuses it and says how to make numbers: float(mask).
 * Until 0.2.9 thirty-one builtins and the matrix product, power and divisions
 * took a Bool as 1 or 0, most of them since the floor of 0.1.72 and by no
 * decision.
 *
 * The builtins that refuse are a list (NO_MASK below), checked where every
 * builtin is called; the operators refuse in their own functions. What holds
 * the list complete is tests/bool_census.py, in make test: it calls every
 * builtin and operator form with a mask and fails if one outside the three
 * reads it as numbers. */
static const char *const NO_MASK[] = {
    "var", "std", "median", "quantile", "cov", "corr", "prod", "cumprod", "sumsq", "diff",
    "norm", "det", "inv", "diag", "kron", "eig", "svd", "lu", "qr", "schur", "chol", "expm", "pinv", "rank",
    "rcond", "nullspace", "fft", "ifft", "match", "hdual", "dual", "trace", "dot",
};

Value call_value(Interp *I, Value callee, Value *args, uint32_t n)
{
    if (callee.kind == VAL_CLOSURE)
        return vm_run_closure(I, callee, args, n);   /* all closures are compiled */
    if (callee.kind == VAL_BUILTIN) {
        BuiltinObj *b = as_blt(callee);
        if (n < b->min_arity || n > b->max_arity)
            runtime_error(I, "%s: wrong number of arguments (%u)", b->name, n);
        if (b->no_mask)
            for (uint32_t k = 0; k < n; k++)
                if (is_mask(args[k])) mask_refused(I, b->name);
        return b->fn(I, args, n);
    }
    runtime_error(I, "value of type %s is not callable", type_name(callee.kind));
}

/* Where an Int is demanded and a Float arrived, the error names the way out
 * (entry 35's third part, applied to entry 39): floor, round and / give
 * Floats, and int() is the one crossing. Empty for every other kind. */
static const char *int_hint(ValueKind k)
{
    return k == VAL_FLOAT ? " — int(x) makes an Int of a whole Float" : "";
}

static int64_t want_index(Interp *I, Value v, const char *which)
{
    if (v.kind != VAL_INT)
        runtime_error(I, "%s index must be an Int, got %s%s", which, type_name(v.kind), int_hint(v.kind));
    return v.as.i;
}

/* non-consuming: target and idx[0..argc) stay owned by the caller. Result +1. */
/* Resolve one index argument to a list of 0-based positions within [0,dim).
 * colon -> the whole dimension; scalar Int -> one position (sets *scalar);
 * Int range/vector -> gather; logical vector -> the true positions. The result
 * is malloc'd (caller frees). No malloc happens before a possible raise, so a
 * failure here leaks nothing of its own. */
static int64_t *resolve_index_dim(Interp *I, Value idx, bool colon, int64_t dim,
                                  size_t *count, bool *scalar, const char *what)
{
    *scalar = false;
    if (colon) {
        int64_t *p = malloc(((size_t)(dim > 0 ? dim : 1)) * sizeof *p);
        for (int64_t k = 0; k < dim; k++) p[k] = k;
        *count = (size_t)dim;
        return p;
    }
    if (is_array(idx)) {
        ArrObj *ix = as_arr(idx);
        size_t n = (size_t)ix->rows * ix->cols;
        if (ix->elt == ELT_BOOL) {
            if ((int64_t)n != dim)
                runtime_error(I, "logical %s index has %zu element(s) but dimension is %lld",
                              what, n, (long long)dim);
            size_t cnt = 0;
            for (size_t k = 0; k < n; k++) if (((unsigned char *)ix->data)[k]) cnt++;
            int64_t *p = malloc((cnt ? cnt : 1) * sizeof *p);
            size_t w = 0;
            for (size_t k = 0; k < n; k++) if (((unsigned char *)ix->data)[k]) p[w++] = (int64_t)k;
            *count = cnt;
            return p;
        }
        if (ix->elt != ELT_INT)
            runtime_error(I, "%s index array must be Int or logical, got %s%s",
                          what, ix->elt == ELT_FLOAT ? "Float" : "Complex",
                          ix->elt == ELT_FLOAT ? int_hint(VAL_FLOAT) : "");
        const int64_t *src = (const int64_t *)ix->data;
        int64_t *p = malloc((n ? n : 1) * sizeof *p);
        for (size_t k = 0; k < n; k++) {
            int64_t v = src[k];
            if (v < 1 || v > dim) { free(p);
                runtime_error(I, "%s index %lld out of bounds (1..%lld)", what, (long long)v, (long long)dim); }
            p[k] = v - 1;
        }
        *count = n;
        return p;
    }
    int64_t v = want_index(I, idx, what);          /* scalar Int (may raise; nothing malloc'd yet) */
    if (v < 1 || v > dim)
        runtime_error(I, "%s index %lld out of bounds (1..%lld)", what, (long long)v, (long long)dim);
    int64_t *p = malloc(sizeof *p);
    p[0] = v - 1; *count = 1; *scalar = true;
    return p;
}

/* Fast path for a plain scalar Int index: 0-based offset with bounds check,
 * no allocation. Caller guarantees the index is neither a colon nor an array. */
static int64_t scalar_ix(Interp *I, Value v, int64_t dim, const char *what)
{
    int64_t i = want_index(I, v, what);            /* raises on non-Int */
    if (i < 1 || i > dim)
        runtime_error(I, "%s index %lld out of bounds (1..%lld)", what, (long long)i, (long long)dim);
    return i - 1;
}

static int64_t as_count(Interp *I, Value v, const char *who);

/* ---- tensors (0.1.84; design entries 6 and 41.9) --------------------------
 * A separate kind with a deliberately small algebra: make one, index and
 * slice it (down to a matrix, a column or a number, which then are ordinary
 * values), add two of a shape, scale by a number, permute the axes, take the
 * outer product, and CONTRACT. Nothing here broadcasts.
 *
 * The rule that keeps the kind small: a tensor has three axes or more.
 * Whatever an operation leaves with two axes or fewer is handed back as a
 * matrix, a column or a number, and every builtin there is then applies.
 * So no builtin needed a tensor case, and every one refuses a tensor by
 * type. The kernels are tensor.c; this is validation and marshalling. */
#define TEN_LIMIT 100000000u              /* elements, as for a range */
static const char *const ten_axis_name[TEN_MAX_RANK] =
    { "axis 1", "axis 2", "axis 3", "axis 4", "axis 5", "axis 6", "axis 7", "axis 8" };
static const char ten_refusal[] =
    "this operation on a tensor is not supported — a tensor adds to one of its own shape, is scaled by a number, "
    "and contracts (help(contract)); a slice of it (T[1, :, :]) is a matrix";

static const char *ten_shape(char *buf, size_t cap, uint32_t rank, const uint32_t *dims)
{
    size_t at = 0;
    buf[0] = '\0';
    for (uint32_t k = 0; k < rank && at < cap; k++)
        at += (size_t)snprintf(buf + at, cap - at, "%s%u", k ? "x" : "", dims[k]);
    return buf;
}

/* An operand of the tensor operations -- a tensor, a real matrix, a real row
 * or column (one axis), or a real number (none) -- as axes and doubles. */
typedef struct { uint32_t rank; uint32_t dims[TEN_MAX_RANK]; size_t n; const double *data; double *own; } TenView;

/* Describe v, or raise. Nothing is allocated: an Int array's doubles are
 * made by ten_view_data, after every operand has been found acceptable. */
static void ten_view(Interp *I, Value v, TenView *t, const char *who, const char *what)
{
    memset(t, 0, sizeof *t);
    if (is_tensor(v)) {
        const TenObj *x = as_ten(v);
        t->rank = x->rank; t->n = x->n; t->data = x->data;
        memcpy(t->dims, x->dims, sizeof t->dims);
        return;
    }
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT) { t->n = 1; return; }
    if (is_array(v)) {
        const ArrObj *a = as_arr(v);
        if (a->elt != ELT_INT && a->elt != ELT_FLOAT)
            runtime_error(I, "%s: %s must be real, got an array of %s", who, what, elt_name(a->elt));
        t->n = (size_t)a->rows * a->cols;
        if (!t->n) runtime_error(I, "%s: %s is empty", who, what);
        if (a->rows == 1 || a->cols == 1) { t->rank = 1; t->dims[0] = (uint32_t)t->n; }
        else { t->rank = 2; t->dims[0] = a->rows; t->dims[1] = a->cols; }
        if (a->elt == ELT_FLOAT) t->data = a->data;
        return;
    }
    runtime_error(I, "%s: %s must be a tensor, a matrix, a vector or a number, got %s", who, what, type_name(v.kind));
}
/* A row or a column is a vector to these functions: one axis. It is also a
 * matrix, and where the caller names its second axis (or wants a trace) that
 * is the reading taken. The difference shows only at an extent of 1: a result
 * with two axes, one of them of extent 1, comes back as an array that the
 * next call would otherwise read as a vector. */
static void ten_as_matrix(TenView *t, Value v)
{
    if (!is_array(v)) return;
    t->rank = 2; t->dims[0] = as_arr(v)->rows; t->dims[1] = as_arr(v)->cols;
}
static void ten_view_data(TenView *t, Value v)
{
    if (t->data) return;
    t->own = malloc(t->n * sizeof *t->own);
    if (!t->own) abort();
    if (is_array(v)) for (size_t k = 0; k < t->n; k++) t->own[k] = (double)((const int64_t *)as_arr(v)->data)[k];
    else t->own[0] = v.kind == VAL_INT ? (double)v.as.i : v.as.f;
    t->data = t->own;
}

/* The value that has these axes: a tensor from three up, and below that what
 * the language already has -- a matrix, a column, a number. *datap is where
 * its numbers go; ten_done makes the number of a result with no axes. */
static Value ten_make(uint32_t rank, const uint32_t *dims, double **datap)
{
    if (rank >= 3) { Value v = val_tensor(rank, dims); *datap = as_ten(v)->data; return v; }
    Value v = val_array(ELT_FLOAT, rank >= 1 ? dims[0] : 1, rank == 2 ? dims[1] : 1);
    *datap = as_arr(v)->data;
    return v;
}
static Value ten_done(Value v, uint32_t rank)
{
    if (rank) return v;
    double x = ((const double *)as_arr(v)->data)[0];
    value_release(v);
    return val_float(x);
}

/* an Int, or a row or column of Ints, as a list (at most cap of them) */
static uint32_t ten_int_list(Interp *I, Value v, int64_t *out, uint32_t cap, const char *who, const char *what)
{
    if (v.kind == VAL_INT) { out[0] = v.as.i; return 1; }
    if (!is_array(v)) runtime_error(I, "%s: %s must be an Int or a vector of Ints, got %s%s", who, what, type_name(v.kind), int_hint(v.kind));
    if (as_arr(v)->elt != ELT_INT)
        runtime_error(I, "%s: %s must be an Int or a vector of Ints, got an array of %s%s", who, what, elt_name(as_arr(v)->elt),
                      as_arr(v)->elt == ELT_FLOAT ? " — int(x) makes Ints of whole Floats" : "");
    if (as_arr(v)->rows != 1 && as_arr(v)->cols != 1)
        runtime_error(I, "%s: %s must be an Int or a vector of Ints, got a %ux%u matrix", who, what, as_arr(v)->rows, as_arr(v)->cols);
    size_t n = (size_t)as_arr(v)->rows * as_arr(v)->cols;
    if (n == 0 || n > cap) runtime_error(I, "%s: %s lists %zu axes; a tensor has 3 to %d", who, what, n, TEN_MAX_RANK);
    for (size_t k = 0; k < n; k++) out[k] = ((const int64_t *)as_arr(v)->data)[k];
    return (uint32_t)n;
}

/* tensor(dims): zeros.  tensor(dims, values): the values (a real array or a
 * tensor with as many elements, taken in row-major order, or one number for
 * every element). */
static Value bi_tensor(Interp *I, Value *args, uint32_t n)
{
    int64_t d[TEN_MAX_RANK + 1];
    uint32_t dims[TEN_MAX_RANK];
    if (!is_array(args[0]))
        runtime_error(I, "tensor: the first argument is the extents, a vector of Ints such as [2, 3, 4], got %s", type_name(args[0].kind));
    size_t given = (size_t)as_arr(args[0])->rows * as_arr(args[0])->cols;
    bool vector = as_arr(args[0])->rows == 1 || as_arr(args[0])->cols == 1;
    if (vector && as_arr(args[0])->elt == ELT_INT && (given < 3 || given > TEN_MAX_RANK))
        runtime_error(I, "tensor: a tensor has 3 to %d axes, got %zu extents%s", TEN_MAX_RANK, given,
                      given == 2 ? " — with two it is a matrix: zeros(m, n), or reshape(A, m, n)" : "");
    uint32_t rank = ten_int_list(I, args[0], d, TEN_MAX_RANK, "tensor", "the extents");
    size_t total = 1;
    for (uint32_t k = 0; k < rank; k++) {
        if (d[k] < 1) runtime_error(I, "tensor: every extent must be at least 1, got %lld", (long long)d[k]);
        if (d[k] > TEN_LIMIT || total * (size_t)d[k] > TEN_LIMIT)
            runtime_error(I, "tensor: more than %u elements", TEN_LIMIT);
        dims[k] = (uint32_t)d[k]; total *= (size_t)d[k];
    }
    if (n == 1) return val_tensor(rank, dims);
    TenView v;
    ten_view(I, args[1], &v, "tensor", "the values");
    if (v.rank && v.n != total) {
        char sb[96];
        runtime_error(I, "tensor: %zu values for a %s tensor, which has %zu elements", v.n, ten_shape(sb, sizeof sb, rank, dims), total);
    }
    ten_view_data(&v, args[1]);
    Value out = val_tensor(rank, dims);
    double *o = as_ten(out)->data;
    if (v.rank) memcpy(o, v.data, total * sizeof *o);
    else for (size_t k = 0; k < total; k++) o[k] = v.data[0];
    free(v.own);
    return out;
}

/* the index lists of one indexing, held where the handler of a raise finds them */
typedef struct { int64_t *sel[TEN_MAX_RANK]; double *buf; } TenSel;
static void ten_sel_free(TenSel *S)
{
    for (uint32_t k = 0; k < TEN_MAX_RANK; k++) free(S->sel[k]);
    free(S->buf); free(S);
}
static uint32_t ten_resolve(Interp *I, const TenObj *t, Value *idx, uint8_t colonmask, TenSel *S, size_t *cnt, uint32_t *kept)
{
    uint32_t m = 0;
    for (uint32_t k = 0; k < t->rank; k++) {
        bool one = false;
        S->sel[k] = resolve_index_dim(I, idx[k], (colonmask >> k) & 1, t->dims[k], &cnt[k], &one, ten_axis_name[k]);
        if (!cnt[k]) runtime_error(I, "tensor index selects nothing on axis %u", k + 1);
        if (!one) kept[m++] = (uint32_t)cnt[k];
    }
    return m;
}
static Value ten_index_body(Interp *I, const TenObj *t, Value *idx, uint8_t colonmask, TenSel *S)
{
    size_t cnt[TEN_MAX_RANK]; uint32_t kept[TEN_MAX_RANK];
    uint32_t m = ten_resolve(I, t, idx, colonmask, S, cnt, kept);
    double *dst;
    Value out = ten_make(m, kept, &dst);
    ten_gather(t->data, t->dims, t->rank, (const int64_t *const *)S->sel, cnt, dst);
    return ten_done(out, m);
}
/* T[i, j, k, ...]: one index for each axis. An Int takes one position and
 * the axis is gone; a colon, a range, a vector of Ints or a mask keeps the
 * axis with what it selected. What is left with two axes is a matrix, with
 * one a column, with none a number. */
static Value ten_index(Interp *I, Value target, Value *idx, uint32_t argc, uint8_t colonmask)
{
    const TenObj *t = as_ten(target);
    if (argc != t->rank)
        runtime_error(I, "a tensor of %u axes takes %u indices, got %u", t->rank, t->rank, argc);
    bool all_one = true;
    for (uint32_t k = 0; k < argc; k++) if (((colonmask >> k) & 1) || idx[k].kind != VAL_INT) all_one = false;
    if (all_one) {
        size_t off = 0;
        for (uint32_t k = 0; k < argc; k++) {
            int64_t i = idx[k].as.i;
            if (i < 1 || i > (int64_t)t->dims[k])
                runtime_error(I, "%s index %lld out of bounds (1..%u)", ten_axis_name[k], (long long)i, t->dims[k]);
            off = off * t->dims[k] + (size_t)(i - 1);
        }
        return val_float(t->data[off]);
    }
    TenSel *S = calloc(1, sizeof *S);
    if (!S) abort();
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) { ten_sel_free(S); memcpy(I->jmp, saved, sizeof(jmp_buf)); longjmp(I->jmp, 1); }
    Value out = ten_index_body(I, t, idx, colonmask, S);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    ten_sel_free(S);
    return out;
}
static Value ten_index_set_body(Interp *I, Value target, Value *idx, uint8_t colonmask, Value value, TenSel *S)
{
    TenObj *t = as_ten(target);
    size_t cnt[TEN_MAX_RANK], total = 1; uint32_t kept[TEN_MAX_RANK];
    uint32_t m = ten_resolve(I, t, idx, colonmask, S, cnt, kept);
    for (uint32_t k = 0; k < t->rank; k++) total *= cnt[k];
    const double *src = nullptr; double one = 0.0;
    bool fill = value.kind == VAL_INT || value.kind == VAL_FLOAT;
    char sb[96], vb[96];
    if (fill) one = value.kind == VAL_INT ? (double)value.as.i : value.as.f;
    else if (is_tensor(value)) {
        const TenObj *v = as_ten(value);
        if (v->rank != m || memcmp(v->dims, kept, m * sizeof kept[0]))
            runtime_error(I, "cannot assign a %s tensor into a %s selection of a tensor",
                          ten_shape(vb, sizeof vb, v->rank, v->dims), ten_shape(sb, sizeof sb, m, kept));
        src = v->data;
    } else {
        const ArrObj *v = as_arr(value);
        size_t vn = (size_t)v->rows * v->cols;
        bool fits = vn == total && (m == 2 ? (v->rows == kept[0] && v->cols == kept[1])
                                   : m <= 1 ? (v->rows == 1 || v->cols == 1) : false);
        if (!fits)
            runtime_error(I, "cannot assign a %ux%u array into a %s selection of a tensor%s", v->rows, v->cols,
                          m ? ten_shape(sb, sizeof sb, m, kept) : "single-element",
                          m >= 3 ? " — a selection of three axes or more takes a tensor" : "");
        if (v->elt == ELT_FLOAT) src = v->data;
        else {
            S->buf = malloc(vn * sizeof *S->buf);
            if (!S->buf) abort();
            for (size_t k = 0; k < vn; k++) S->buf[k] = (double)((const int64_t *)v->data)[k];
            src = S->buf;
        }
    }
    /* in place when the name holds the only reference (its binding and the
     * operand stack's, as for an array); otherwise a copy, so that an alias
     * (let S = T; S[1, 1, 1] = 9) leaves the other untouched */
    Value result;
    if (t->obj.rc == 2) result = value_retain(target);
    else {
        result = val_tensor(t->rank, t->dims);
        memcpy(as_ten(result)->data, t->data, t->n * sizeof *t->data);
    }
    ten_scatter(as_ten(result)->data, t->dims, t->rank, (const int64_t *const *)S->sel, cnt, fill ? &one : src, fill);
    return result;
}
/* T[i, j, k, ...] = value: a number (to every selected element), or a matrix,
 * a vector or a tensor of exactly the shape the same indexing would return. */
static Value ten_index_set(Interp *I, Value target, Value *idx, uint32_t argc, uint8_t colonmask, Value value)
{
    const TenObj *t = as_ten(target);
    if (argc != t->rank)
        runtime_error(I, "a tensor of %u axes takes %u indices, got %u", t->rank, t->rank, argc);
    bool ok = value.kind == VAL_INT || value.kind == VAL_FLOAT || is_tensor(value)
              || (is_array(value) && (as_arr(value)->elt == ELT_INT || as_arr(value)->elt == ELT_FLOAT));
    if (!ok)
        runtime_error(I, "cannot assign %s%s into a tensor: its elements are real numbers",
                      is_array(value) ? "an array of " : "a value of type ",
                      is_array(value) ? elt_name(as_arr(value)->elt) : type_name(value.kind));
    TenSel *S = calloc(1, sizeof *S);
    if (!S) abort();
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) { ten_sel_free(S); memcpy(I->jmp, saved, sizeof(jmp_buf)); longjmp(I->jmp, 1); }
    Value out = ten_index_set_body(I, target, idx, colonmask, value, S);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    ten_sel_free(S);
    return out;
}

/* T + S and T - S for one shape; T + x, x + T, T - x, x - T, T * x, x * T, T / x for a real number x */
static Value tensor_binop(Interp *I, enum TokenKind op, Value a, Value b)
{
    bool ta = is_tensor(a), tb = is_tensor(b);
    if (ta && tb) {
        const TenObj *x = as_ten(a), *y = as_ten(b);
        if (op != TOK_PLUS && op != TOK_MINUS) runtime_error(I, "%s", ten_refusal);
        if (x->rank != y->rank || memcmp(x->dims, y->dims, x->rank * sizeof x->dims[0])) {
            char xb[96], yb[96];
            runtime_error(I, "tensors of different shapes do not add: %s and %s",
                          ten_shape(xb, sizeof xb, x->rank, x->dims), ten_shape(yb, sizeof yb, y->rank, y->dims));
        }
        Value out = val_tensor(x->rank, x->dims);
        double *o = as_ten(out)->data;
        if (op == TOK_PLUS) for (size_t k = 0; k < x->n; k++) o[k] = x->data[k] + y->data[k];
        else                for (size_t k = 0; k < x->n; k++) o[k] = x->data[k] - y->data[k];
        return out;
    }
    Value s = ta ? b : a;
    const TenObj *t = as_ten(ta ? a : b);
    if (s.kind != VAL_INT && s.kind != VAL_FLOAT) {
        if (is_array(s) && (op == TOK_STAR || op == TOK_DOT_STAR || op == TOK_PLUS || op == TOK_MINUS))
            runtime_error(I, "a tensor and an array do not combine by an operator — contract(T, A, i, j) sums over "
                             "an axis of each, outer(T, A) multiplies them out, and a slice of T is an array");
        runtime_error(I, "%s", ten_refusal);
    }
    double x = s.kind == VAL_INT ? (double)s.as.i : s.as.f;
    if (!(op == TOK_PLUS || op == TOK_MINUS || op == TOK_STAR || op == TOK_DOT_STAR
          || ((op == TOK_SLASH || op == TOK_DOT_SLASH) && ta)))
        runtime_error(I, "%s", ten_refusal);
    Value out = val_tensor(t->rank, t->dims);
    double *o = as_ten(out)->data;
    switch (op) {
    case TOK_PLUS:  for (size_t k = 0; k < t->n; k++) o[k] = t->data[k] + x; break;
    case TOK_MINUS: if (ta) for (size_t k = 0; k < t->n; k++) o[k] = t->data[k] - x;
                    else    for (size_t k = 0; k < t->n; k++) o[k] = x - t->data[k];
                    break;
    case TOK_STAR: case TOK_DOT_STAR: for (size_t k = 0; k < t->n; k++) o[k] = t->data[k] * x; break;
    default:        for (size_t k = 0; k < t->n; k++) o[k] = t->data[k] / x; break;
    }
    return out;
}
static Value tensor_neg(const TenObj *t)
{
    Value out = val_tensor(t->rank, t->dims);
    for (size_t k = 0; k < t->n; k++) as_ten(out)->data[k] = -t->data[k];
    return out;
}

/* outer(a, b, ...): every product of one element from each, on the axes of
 * all of them in turn. outer(u, v) of two vectors is the matrix u v';
 * outer(x, x, x) the three-axis tensor of a third moment. */
static bool any_cplx(Value v) { return v.kind == VAL_COMPLEX || (is_array(v) && as_arr(v)->elt == ELT_COMPLEX); }
/* ... with complex numbers among the arguments (0.2.24). A tensor is real, so
 * the result has two axes at most. A product is a product: nothing is conjugated. */
static Value outer_cplx(Interp *I, Value *args, uint32_t n)
{
    uint32_t rank = 0, dims[2] = { 1, 1 };
    size_t total = 1;
    for (uint32_t k = 0; k < n; k++) {
        TenView v = { .n = 1 };
        if (args[k].kind == VAL_COMPLEX) continue;
        if (any_cplx(args[k])) {
            const ArrObj *a = as_arr(args[k]);
            v.n = (size_t)a->rows * a->cols;
            if (!v.n) runtime_error(I, "outer: an argument is empty");
            ten_as_matrix(&v, args[k]);
            if (a->rows == 1 || a->cols == 1) { v.rank = 1; v.dims[0] = (uint32_t)v.n; }
        } else ten_view(I, args[k], &v, "outer", "an argument");
        if (rank + v.rank > 2)
            runtime_error(I, "outer: a tensor holds real numbers — with complex ones the result has at most two axes");
        if (total > TEN_LIMIT / v.n) runtime_error(I, "outer: more than %u elements", TEN_LIMIT);
        memcpy(dims + rank, v.dims, v.rank * sizeof dims[0]);
        rank += v.rank; total *= v.n;
    }
    Value out = val_array(ELT_COMPLEX, dims[0], dims[1]);
    Cplx *o = (Cplx *)as_arr(out)->data;
    size_t have = 0;
    for (uint32_t k = 0; k < n; k++) {
        const ArrObj *a = is_array(args[k]) ? as_arr(args[k]) : nullptr;
        size_t m = a ? (size_t)a->rows * a->cols : 1;
        if (!have) {
            for (size_t j = 0; j < m; j++) o[j] = as_cplx(a ? arr_get((ArrObj *)a, j) : args[k]);
            have = m;
            continue;
        }
        for (size_t i = have; i-- > 0; ) {             /* from the end, in place: o[i] is read before it is written over */
            Cplx x = o[i];
            for (size_t j = 0; j < m; j++) {
                Cplx y = as_cplx(a ? arr_get((ArrObj *)a, j) : args[k]);
                o[i * m + j] = (Cplx){ x.re * y.re - x.im * y.im, x.re * y.im + x.im * y.re };
            }
        }
        have *= m;
    }
    if (rank) return out;
    Cplx z = o[0];
    value_release(out);
    return val_complex(z.re, z.im);
}
static Value bi_outer(Interp *I, Value *args, uint32_t n)
{
    for (uint32_t k = 0; k < n; k++) if (any_cplx(args[k])) return outer_cplx(I, args, n);
    TenView v[TEN_MAX_RANK];
    uint32_t rank = 0, dims[TEN_MAX_RANK] = { 0 };
    size_t total = 1;
    for (uint32_t k = 0; k < n; k++) {
        ten_view(I, args[k], &v[k], "outer", "an argument");
        if (rank + v[k].rank > TEN_MAX_RANK)
            runtime_error(I, "outer: the result would have %u axes; a tensor has at most %d", rank + v[k].rank, TEN_MAX_RANK);
        if (total > TEN_LIMIT / v[k].n) runtime_error(I, "outer: more than %u elements", TEN_LIMIT);
        memcpy(dims + rank, v[k].dims, v[k].rank * sizeof dims[0]);
        rank += v[k].rank; total *= v[k].n;
    }
    for (uint32_t k = 0; k < n; k++) ten_view_data(&v[k], args[k]);
    double *dst;
    Value out = ten_make(rank, dims, &dst);
    /* grown from the right, in place: the block for arguments k..n-1 sits at
     * the end of dst and is spread out by the elements of argument k-1 */
    size_t have = v[n - 1].n;
    memcpy(dst + total - have, v[n - 1].data, have * sizeof *dst);
    for (uint32_t k = n - 1; k-- > 0; ) {
        const double *blk = dst + total - have;
        size_t next = have * v[k].n;
        double *to = dst + total - next;
        for (size_t i = 0; i < v[k].n; i++) {          /* ascending: block i lies below blk, and the last one is blk itself */
            double x = v[k].data[i];
            for (size_t j = 0; j < have; j++) to[i * have + j] = x * blk[j];
        }
        have = next;
    }
    for (uint32_t k = 0; k < n; k++) free(v[k].own);
    return ten_done(out, rank);
}

/* contract(T, i, j): the trace of one tensor (or matrix) over two of its axes.
 * contract(A, B, i, j): the sum over axis i of A against axis j of B -- with
 * vectors of Ints for i and j, over several pairs at once. The result's axes
 * are A's remaining ones, then B's. A matrix product is contract(A, B, 2, 1);
 * w' * M3 contracted twice more with w is a portfolio's third moment. */
static Value bi_contract(Interp *I, Value *args, uint32_t n)
{
    TenView a, b;
    char sb[96];
    ten_view(I, args[0], &a, "contract", "the first argument");
    if (n == 3) {
        if (args[1].kind != VAL_INT || args[2].kind != VAL_INT)
            runtime_error(I, "contract: contract(T, i, j) takes two axes of T, as Ints%s — contract(A, B, i, j) pairs "
                             "an axis of A with one of B", int_hint(args[1].kind != VAL_INT ? args[1].kind : args[2].kind));
        int64_t i = args[1].as.i, j = args[2].as.i;
        ten_as_matrix(&a, args[0]);
        if (a.rank < 2) runtime_error(I, "contract: a trace needs two axes; a number has none");
        if (i < 1 || j < 1 || i > a.rank || j > a.rank || i == j)
            runtime_error(I, "contract: axes %lld and %lld of a %s operand — two different axes from 1 to %u",
                          (long long)i, (long long)j, ten_shape(sb, sizeof sb, a.rank, a.dims), a.rank);
        if (a.dims[i - 1] != a.dims[j - 1])
            runtime_error(I, "contract: axes %lld and %lld have extents %u and %u; a trace is over two of one extent",
                          (long long)i, (long long)j, a.dims[i - 1], a.dims[j - 1]);
        uint32_t dims[TEN_MAX_RANK], m = 0;
        for (uint32_t k = 0; k < a.rank; k++) if (k != i - 1 && k != j - 1) dims[m++] = a.dims[k];
        ten_view_data(&a, args[0]);
        double *dst;
        Value out = ten_make(m, dims, &dst);
        ten_trace(a.data, a.dims, a.rank, (uint32_t)(i - 1), (uint32_t)(j - 1), dst);
        free(a.own);
        return ten_done(out, m);
    }
    ten_view(I, args[1], &b, "contract", "the second argument");
    int64_t ia[TEN_MAX_RANK], ib[TEN_MAX_RANK];
    uint32_t na = ten_int_list(I, args[2], ia, TEN_MAX_RANK, "contract", "the axes of the first argument");
    uint32_t nb = ten_int_list(I, args[3], ib, TEN_MAX_RANK, "contract", "the axes of the second argument");
    if (na != nb) runtime_error(I, "contract: %u axes of the first argument against %u of the second; they pair off", na, nb);
    if (!a.rank || !b.rank) runtime_error(I, "contract: a number has no axis to sum over — multiply by it");
    for (uint32_t q = 0; q < na; q++) {                /* axis 2 of a row or column: it is meant as the matrix it is */
        if (ia[q] == 2 && a.rank == 1) ten_as_matrix(&a, args[0]);
        if (ib[q] == 2 && b.rank == 1) ten_as_matrix(&b, args[1]);
    }
    bool useda[TEN_MAX_RANK] = { false }, usedb[TEN_MAX_RANK] = { false };
    size_t C = 1;
    for (uint32_t q = 0; q < na; q++) {
        if (ia[q] < 1 || ia[q] > a.rank || ib[q] < 1 || ib[q] > b.rank) {
            bool first = ia[q] < 1 || ia[q] > a.rank;
            uint32_t has = first ? a.rank : b.rank;
            runtime_error(I, "contract: axis %lld of the %s argument, which has %u ax%s (they count from 1)",
                          (long long)(first ? ia[q] : ib[q]), first ? "first" : "second", has, has == 1 ? "is" : "es");
        }
        if (useda[ia[q] - 1] || usedb[ib[q] - 1]) runtime_error(I, "contract: an axis is named twice");
        useda[ia[q] - 1] = usedb[ib[q] - 1] = true;
        if (a.dims[ia[q] - 1] != b.dims[ib[q] - 1])
            runtime_error(I, "contract: axis %lld of the first argument has extent %u and axis %lld of the second %u%s",
                          (long long)ia[q], a.dims[ia[q] - 1], (long long)ib[q], b.dims[ib[q] - 1],
                          (is_array(args[0]) && a.rank == 1) || (is_array(args[1]) && b.rank == 1)
                              ? " — a row or a column is a vector here, with one axis; name its axis 2 to have it taken as a matrix" : "");
        C *= a.dims[ia[q] - 1];
    }
    uint32_t pa[TEN_MAX_RANK], pb[TEN_MAX_RANK], dims[2 * TEN_MAX_RANK], m = 0, ka = 0, kb = 0;
    size_t Fa = 1, Fb = 1;
    for (uint32_t k = 0; k < a.rank; k++) if (!useda[k]) { pa[ka++] = k; dims[m++] = a.dims[k]; Fa *= a.dims[k]; }
    for (uint32_t q = 0; q < na; q++) pa[ka++] = (uint32_t)(ia[q] - 1);
    for (uint32_t q = 0; q < na; q++) pb[kb++] = (uint32_t)(ib[q] - 1);
    for (uint32_t k = 0; k < b.rank; k++) if (!usedb[k]) { pb[kb++] = k; dims[m++] = b.dims[k]; Fb *= b.dims[k]; }
    if (m > TEN_MAX_RANK) runtime_error(I, "contract: the result would have %u axes; a tensor has at most %d", m, TEN_MAX_RANK);
    if (Fa > TEN_LIMIT / Fb) runtime_error(I, "contract: more than %u elements", TEN_LIMIT);
    ten_view_data(&a, args[0]); ten_view_data(&b, args[1]);
    /* (free axes of A) x (summed axes), times (summed axes) x (free axes of B): one matrix product */
    Value am = val_array(ELT_FLOAT, (uint32_t)Fa, (uint32_t)C), bm = val_array(ELT_FLOAT, (uint32_t)C, (uint32_t)Fb);
    ten_permute(a.data, a.dims, a.rank, pa, as_arr(am)->data);
    ten_permute(b.data, b.dims, b.rank, pb, as_arr(bm)->data);
    free(a.own); free(b.own);
    Value p = matmul(I, am, bm);
    value_release(am); value_release(bm);
    double *dst;
    Value out = ten_make(m, dims, &dst);
    memcpy(dst, as_arr(p)->data, Fa * Fb * sizeof *dst);
    value_release(p);
    return ten_done(out, m);
}

/* permute(T, p): the axes reordered -- axis k of the result is axis p[k] of T */
static Value bi_permute(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (is_array(args[0])) runtime_error(I, "permute: a matrix has two axes, and A' exchanges them");
    if (!is_tensor(args[0])) runtime_error(I, "permute: the first argument must be a tensor, got %s", type_name(args[0].kind));
    const TenObj *t = as_ten(args[0]);
    int64_t p[TEN_MAX_RANK];
    uint32_t np = ten_int_list(I, args[1], p, TEN_MAX_RANK, "permute", "the order of the axes"), perm[TEN_MAX_RANK], dims[TEN_MAX_RANK];
    bool seen[TEN_MAX_RANK] = { false };
    bool ok = np == t->rank;
    for (uint32_t k = 0; ok && k < np; k++) {
        if (p[k] < 1 || p[k] > t->rank || seen[p[k] - 1]) ok = false;
        else { seen[p[k] - 1] = true; perm[k] = (uint32_t)(p[k] - 1); dims[k] = t->dims[perm[k]]; }
    }
    if (!ok) runtime_error(I, "permute: the order must name each of the %u axes once, as in [%s]", t->rank,
                           t->rank == 3 ? "3, 1, 2" : "2, 1, 3, ...");
    Value out = val_tensor(t->rank, dims);
    ten_permute(t->data, t->dims, t->rank, perm, as_ten(out)->data);
    return out;
}

/* coskew(X), cokurt(X): the third and fourth central co-moments of the
 * columns of X (rows are observations), as tensors of three and four axes:
 *     coskew(X)[i, j, k]    = mean of z_i z_j z_k,      z = X less its column means
 *     cokurt(X)[i, j, k, l] = mean of z_i z_j z_k z_l
 * The workload design entry 6 named as the trigger for the kind. Moments,
 * so divided by the number of rows (cov, an estimate, divides by one fewer).
 * Each distinct product is summed once (i <= j <= k <= l) and copied to the
 * positions that are permutations of it. */
static Value ten_comoment(Interp *I, Value x, uint32_t order, const char *who)
{
    if (!is_array(x) || (as_arr(x)->elt != ELT_INT && as_arr(x)->elt != ELT_FLOAT))
        runtime_error(I, "%s: expected a real matrix, one observation in each row, got %s%s", who,
                      is_array(x) ? "an array of " : "", is_array(x) ? elt_name(as_arr(x)->elt) : type_name(x.kind));
    const ArrObj *a = as_arr(x);
    size_t T = a->rows, n = a->cols;
    if (!T || !n) runtime_error(I, "%s: the matrix is empty", who);
    size_t total = 1;
    for (uint32_t q = 0; q < order; q++) {
        if (total > TEN_LIMIT / n) runtime_error(I, "%s: %zu columns make a tensor of more than %u elements", who, n, TEN_LIMIT);
        total *= n;
    }
    double *z = malloc(T * n * sizeof *z);
    if (!z) abort();
    for (size_t j = 0; j < n; j++) {                   /* centered, a column at a time */
        double mu = 0.0;
        for (size_t t = 0; t < T; t++) {
            double v = a->elt == ELT_INT ? (double)((const int64_t *)a->data)[t * n + j] : ((const double *)a->data)[t * n + j];
            z[t * n + j] = v; mu += v;
        }
        mu /= (double)T;
        for (size_t t = 0; t < T; t++) z[t * n + j] -= mu;
    }
    uint32_t dims[4] = { (uint32_t)n, (uint32_t)n, (uint32_t)n, (uint32_t)n };
    Value out = val_tensor(order, dims);
    double *o = as_ten(out)->data;
    size_t n2 = n * n, n3 = n2 * n;
    for (size_t i = 0; i < n; i++)
        for (size_t j = i; j < n; j++)
            for (size_t k = j; k < n; k++) {
                if (order == 3) {
                    double s = 0.0;
                    for (size_t t = 0; t < T; t++) s += z[t * n + i] * z[t * n + j] * z[t * n + k];
                    o[i * n2 + j * n + k] = s / (double)T;
                } else for (size_t l = k; l < n; l++) {
                    double s = 0.0;
                    for (size_t t = 0; t < T; t++) s += z[t * n + i] * z[t * n + j] * z[t * n + k] * z[t * n + l];
                    o[i * n3 + j * n2 + k * n + l] = s / (double)T;
                }
            }
    free(z);
    /* every position, from the sorted one that holds its value */
    size_t ix[4] = { 0, 0, 0, 0 };
    for (size_t p = 0; p < total; p++) {
        size_t s4[4], q = p;
        for (uint32_t d = order; d-- > 0; ) { ix[d] = q % n; q /= n; }
        memcpy(s4, ix, sizeof s4);
        for (uint32_t u = 1; u < order; u++)           /* insertion sort of at most four */
            for (uint32_t w = u; w > 0 && s4[w - 1] > s4[w]; w--) { size_t tmp = s4[w]; s4[w] = s4[w - 1]; s4[w - 1] = tmp; }
        size_t from = 0;
        for (uint32_t d = 0; d < order; d++) from = from * n + s4[d];
        if (from != p) o[p] = o[from];
    }
    return out;
}
static Value bi_coskew(Interp *I, Value *args, uint32_t n) { (void)n; return ten_comoment(I, args[0], 3, "coskew"); }
static Value bi_cokurt(Interp *I, Value *args, uint32_t n) { (void)n; return ten_comoment(I, args[0], 4, "cokurt"); }

/* ndims(x): how many axes -- 3 to 8 for a tensor, 2 for an array or a sparse matrix, 0 for anything else */
static Value bi_ndims(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)n;
    if (is_tensor(args[0])) return val_int(as_ten(args[0])->rank);
    return val_int(is_array(args[0]) || is_sparse(args[0]) ? 2 : 0);
}

/* kind(x), elt(x): the two questions generic code asks before an operator
 * refuses (design entry 42). Both answer with the names the error messages
 * use, both answer for every value and neither raises. */
static Value bi_kind(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)n;
    const char *s = type_name(args[0].kind);
    return val_string(s, (uint32_t)strlen(s));
}

static Value bi_elt(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)n;
    Value x = args[0];
    const char *s = is_array(x)  ? elt_name(as_arr(x)->elt)
                  : is_sparse(x) ? elt_name(as_sp(x)->elt)
                  : is_tensor(x) ? "Float"
                  :                type_name(x.kind);
    return val_string(s, (uint32_t)strlen(s));
}

Value do_index(Interp *I, Value target, Value *idx, uint32_t argc, uint8_t colonmask)
{
    if (is_tensor(target)) return ten_index(I, target, idx, argc, colonmask);
    if (is_sparse(target)) {
        SpObj *s = as_sp(target);
        if (argc != 2 || colonmask)
            runtime_error(I, "sparse indexing is scalar-only for now: S[i, j] — dense(S) for slices");
        int64_t i = as_count(I, idx[0], "sparse index");
        int64_t j = as_count(I, idx[1], "sparse index");
        if (i < 1 || i > (int64_t)s->rows || j < 1 || j > (int64_t)s->cols)
            runtime_error(I, "sparse index (%lld, %lld) out of bounds for %ux%u",
                          (long long)i, (long long)j, s->rows, s->cols);
        Cplx z = sp_get(s, (uint32_t)(i - 1), (uint32_t)(j - 1));
        return s->elt == ELT_COMPLEX ? val_complex(z.re, z.im) : val_float(z.re);
    }
    if (target.kind == VAL_STRING) {                       /* byte indexing, array semantics */
        StrObj *sv = as_str(target);
        if (argc != 1)
            runtime_error(I, "strings take one index (s[i] or s[a:b])");
        if (colonmask & 1) return value_retain(target);    /* s[:] is the whole string */
        size_t count = 0; bool scalar_ix = false;
        int64_t *sel = resolve_index_dim(I, idx[0], false, (int64_t)sv->len, &count, &scalar_ix, "string");
        char *buf = malloc(count ? count : 1);
        if (!buf) { free(sel); runtime_error(I, "out of memory"); }
        for (size_t k = 0; k < count; k++) buf[k] = sv->data[sel[k]];
        free(sel);
        Value r = val_string(buf, (uint32_t)count);
        free(buf);
        return r;
    }
    if (!is_array(target))
        runtime_error(I, "value of type %s is not indexable", type_name(target.kind));
    ArrObj *a = as_arr(target);

    /* volatile: assigned after setjmp, read in the handler — without it -O2
     * register-caches them and the handler frees stale values (found by LSan) */
    int64_t *volatile sel0 = nullptr; int64_t *volatile sel1 = nullptr;
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) { free(sel0); free(sel1);
        memcpy(I->jmp, saved, sizeof(jmp_buf)); longjmp(I->jmp, 1); }

    Value result;
    if (argc == 1) {
        int64_t numel = (int64_t)a->rows * a->cols;
        if (!(colonmask & 1) && !is_array(idx[0])) {          /* fast path: a[i] */
            result = value_retain(arr_get(a, (size_t)scalar_ix(I, idx[0], numel, "")));
        } else {
        size_t cnt; bool scalar;
        sel0 = resolve_index_dim(I, idx[0], colonmask & 1, numel, &cnt, &scalar, "");
        if (scalar) { result = value_retain(arr_get(a, (size_t)sel0[0])); }
        else {
            uint32_t orows, ocols;
            if (colonmask & 1)                         { orows = (uint32_t)cnt; ocols = cnt ? 1 : 0; }      /* a[:] -> column */
            else if (is_array(idx[0]) && as_arr(idx[0])->elt == ELT_BOOL)                                   /* mask -> follow target */
                { orows = a->rows == 1 ? (cnt ? 1 : 0) : (uint32_t)cnt; ocols = a->rows == 1 ? (uint32_t)cnt : (cnt ? 1 : 0); }
            else if (is_array(idx[0]))                 { orows = as_arr(idx[0])->rows; ocols = as_arr(idx[0])->cols; } /* gather -> index shape */
            else                                       { orows = 1; ocols = (uint32_t)cnt; }
            result = val_array(a->elt, orows, ocols);
            for (size_t k = 0; k < cnt; k++) arr_set(as_arr(result), k, arr_get(a, (size_t)sel0[k]));
        }
        }
    } else if (argc == 2) {
        if (!(colonmask & 1) && !is_array(idx[0]) && !(colonmask & 2) && !is_array(idx[1])) {   /* fast path: a[i, j] */
            int64_t r0 = scalar_ix(I, idx[0], a->rows, "row");
            int64_t c0 = scalar_ix(I, idx[1], a->cols, "column");
            result = value_retain(arr_get(a, (size_t)r0 * a->cols + (size_t)c0));
        } else {
        size_t rc, cc; bool rs = false, cs = false;
        sel0 = resolve_index_dim(I, idx[0], colonmask & 1, a->rows, &rc, &rs, "row");
        sel1 = resolve_index_dim(I, idx[1], colonmask & 2, a->cols, &cc, &cs, "column");
        if (rs && cs) { result = value_retain(arr_get(a, (size_t)sel0[0] * a->cols + (size_t)sel1[0])); }
        else {
            result = val_array(a->elt, (uint32_t)rc, (uint32_t)cc);
            for (size_t r = 0; r < rc; r++)
                for (size_t cl = 0; cl < cc; cl++)
                    arr_set(as_arr(result), r * cc + cl, arr_get(a, (size_t)sel0[r] * a->cols + (size_t)sel1[cl]));
        }
        }
    } else {
        runtime_error(I, "arrays take 1 or 2 indices, got %u", argc);
    }

    memcpy(I->jmp, saved, sizeof(jmp_buf));
    free(sel0); free(sel1);
    return result;
}

static int elt_rank(EltType e)
{
    switch (e) { case ELT_BOOL: return 0; case ELT_INT: return 1;
                 case ELT_FLOAT: return 2; case ELT_COMPLEX: return 3;
                 case ELT_DUAL: return 3;  /* above float; incomparable with complex (gated) */
                 case ELT_HDUAL: return 3; /* likewise; all cross-mixes gated explicitly */
                 case ELT_STRING: return 4; /* never promotes with numerics */
                 case ELT_DATE: return 5;   /* dates never promote: their algebra is
                                               gated element-wise in scalar_arith */ }
    return 0;
}

/* The classes of element that assignment keeps apart: 0 numeric (Int, Float,
 * Complex and the duals, which promote among themselves), 1 String, 2 Bool,
 * 3 Date. */
static int assign_class(EltType e)
{
    return e == ELT_STRING ? 1 : e == ELT_BOOL ? 2 : e == ELT_DATE ? 3 : 0;
}

static EltType scalar_elt(Interp *I, Value v)
{
    switch (v.kind) {
    case VAL_BOOL:    return ELT_BOOL;
    case VAL_INT:     return ELT_INT;
    case VAL_FLOAT:   return ELT_FLOAT;
    case VAL_COMPLEX: return ELT_COMPLEX;
    case VAL_DUAL:    return ELT_DUAL;
    case VAL_HDUAL:   return ELT_HDUAL;
    case VAL_STRING:  return ELT_STRING;
    case VAL_DATE:    return ELT_DATE;
    default: runtime_error(I, "cannot assign a value of type %s into an array", type_name(v.kind));
    }
}

/* a[idx] = value, with copy-on-write. The result is the updated array. If the
 * target array is uniquely owned (rc == 2: its name binding plus the operand-
 * stack reference) and no element-type promotion is needed, it is mutated in
 * place; otherwise a fresh array is built so aliases (b = a; b[i] = x) are
 * unaffected. value may be a scalar (broadcast) or an array (element-wise). */
Value do_index_set(Interp *I, Value target, Value *idx, uint32_t argc,
                   uint8_t colonmask, Value value)
{
    if (is_tensor(target)) return ten_index_set(I, target, idx, argc, colonmask, value);
    if (!is_array(target))
        runtime_error(I, "value of type %s is not indexable", type_name(target.kind));
    ArrObj *a = as_arr(target);

    /* volatile: assigned after setjmp, read in the handler — without it -O2
     * register-caches them and the handler frees stale values (found by LSan) */
    int64_t *volatile sel0 = nullptr; int64_t *volatile sel1 = nullptr;
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) { free(sel0); free(sel1);
        memcpy(I->jmp, saved, sizeof(jmp_buf)); longjmp(I->jmp, 1); }

    bool rhs_arr = is_array(value);
    ArrObj *vr   = rhs_arr ? as_arr(value) : nullptr;
    size_t  vcnt = rhs_arr ? (size_t)vr->rows * vr->cols : 1;
    EltType velt = rhs_arr ? vr->elt : scalar_elt(I, value);
    /* Strings, Bools and Dates each mix with nothing else — the matrix
     * literal's law (build_matrix), which assignment did not keep until
     * 0.1.72: a Bool went into a numeric array as its BYTES read as a number
     * (true became 4.94066e-324 in a Float array, 0 in an Int one), a number
     * turned a Bool array numeric and mangled the Bools already in it, and a
     * Date and a number crossed the same way. */
    if (assign_class(a->elt) != assign_class(velt)) {
        static const char *const cls[] = { "numeric", "String", "Bool", "Date" };
        int from = assign_class(velt), into = assign_class(a->elt);
        runtime_error(I, "cannot assign %s elements into a %s array%s",
                      cls[from], cls[into],
                      from == 2 && into == 0 ? " — float(b) or int(b) makes the number"
                    : from == 0 && into == 2 ? " — a comparison (x != 0) makes the Bool"
                    : "");
    }

    /* resolve selectors and count the addressed positions */
    size_t rc, cc; bool rs = false, cs = false;   /* cs unread in the 1-index
        branch — but (void)cs was still a LOAD of an indeterminate bool;
        clang's UBSan on the owner's Mac flagged the 143 it found there */
    if (argc == 1) {
        sel0 = resolve_index_dim(I, idx[0], colonmask & 1, (int64_t)a->rows * a->cols, &rc, &rs, "");
        cc = 1; (void)cs;
    } else if (argc == 2) {
        sel0 = resolve_index_dim(I, idx[0], colonmask & 1, a->rows, &rc, &rs, "row");
        sel1 = resolve_index_dim(I, idx[1], colonmask & 2, a->cols, &cc, &cs, "column");
    } else {
        runtime_error(I, "arrays take 1 or 2 indices, got %u", argc);
    }
    size_t ntarget = (argc == 1) ? rc : rc * cc;

    if (rhs_arr && vcnt != ntarget)
        runtime_error(I, "assignment size mismatch: %zu position(s) but %zu value(s)", ntarget, vcnt);

    if ((velt == ELT_DUAL) != (a->elt == ELT_DUAL) &&
        (velt == ELT_COMPLEX || a->elt == ELT_COMPLEX))
        runtime_error(I, "dual and complex do not mix — dualval(x) to take the value part first");
    if ((velt == ELT_HDUAL) != (a->elt == ELT_HDUAL) &&
        (velt == ELT_COMPLEX || a->elt == ELT_COMPLEX || velt == ELT_DUAL || a->elt == ELT_DUAL))
        runtime_error(I, "hyper-dual mixes with neither complex nor dual — hdualval(x) for the value part");
    /* element type of the result; promotion forces a fresh array */
    EltType relt = elt_rank(velt) > elt_rank(a->elt) ? velt : a->elt;
    bool unique  = (a->obj.rc == 2);

    Value result; ArrObj *dst;
    if (unique && relt == a->elt) {
        result = value_retain(target);
        dst = a;
    } else {
        result = val_array(relt, a->rows, a->cols);
        dst = as_arr(result);
        size_t tot = (size_t)a->rows * a->cols;
        for (size_t k = 0; k < tot; k++) arr_set(dst, k, arr_get(a, k));   /* copy (coerced to relt) */
    }

    if (argc == 1) {
        for (size_t k = 0; k < rc; k++)
            arr_set(dst, (size_t)sel0[k], rhs_arr ? arr_get(vr, k) : value);
    } else {
        size_t k = 0;
        for (size_t r = 0; r < rc; r++)
            for (size_t cl = 0; cl < cc; cl++, k++)
                arr_set(dst, (size_t)sel0[r] * a->cols + (size_t)sel1[cl],
                        rhs_arr ? arr_get(vr, k) : value);
    }

    memcpy(I->jmp, saved, sizeof(jmp_buf));
    free(sel0); free(sel1);
    return result;
}

static uint32_t elem_rows(Value v) { return is_array(v) ? as_arr(v)->rows : 1; }
static uint32_t elem_cols(Value v) { return is_array(v) ? as_arr(v)->cols : 1; }
static Value    elem_at(Value v, uint32_t i, uint32_t j)
{
    if (is_array(v)) return arr_get(as_arr(v), (size_t)i * as_arr(v)->cols + j);
    return v;   /* scalar occupies (0,0) */
}

/* non-consuming: ev[0..sum(rowcounts)) stay owned by the caller; nrows rows,
 * rowcounts[r] elements in row r (row-major in ev). Result +1. Frees its own C
 * scratch before any raise and never touches ev. */
Value build_matrix(Interp *I, Value *ev, uint32_t nrows, const int64_t *rowcounts)
{
    if (nrows == 0) return val_array(ELT_INT, 0, 0);

    uint32_t ntot = 0;
    for (uint32_t r = 0; r < nrows; r++) ntot += (uint32_t)rowcounts[r];

    bool saw_bool = false, saw_num = false, saw_str = false, saw_date = false;
    bool saw_cplx = false, saw_dual = false, saw_hd = false;
    EltType numelt = ELT_INT;
    for (uint32_t k = 0; k < ntot; k++) {
        Value e = ev[k];
        if (!is_num(e) && e.kind != VAL_BOOL && e.kind != VAL_STRING &&
            e.kind != VAL_DATE && !is_array(e))
            runtime_error(I, "matrix elements must be numbers, strings, or matrices, got %s", type_name(e.kind));
        EltType ee = is_array(e) ? as_arr(e)->elt : vk_elt(e.kind);
        if      (ee == ELT_BOOL)   saw_bool = true;
        else if (ee == ELT_STRING) saw_str = true;
        else if (ee == ELT_DATE)   saw_date = true;
        else { saw_num = true; numelt = elt_max(numelt, ee);
               if (ee == ELT_COMPLEX) saw_cplx = true;
               if (ee == ELT_DUAL)    saw_dual = true;
               if (ee == ELT_HDUAL)   saw_hd = true; }
    }
    if (saw_cplx && saw_dual)
        runtime_error(I, "cannot mix complex and dual elements in a matrix "
                         "— dual and complex do not mix");
    if (saw_hd && (saw_cplx || saw_dual))
        runtime_error(I, "cannot mix hyper-dual elements with complex or dual in a matrix");
    if (saw_str && (saw_num || saw_bool))
        runtime_error(I, "cannot mix strings with numbers in a matrix");
    if (saw_bool && saw_num)
        runtime_error(I, "cannot mix Bool and numeric elements in a matrix");
    if (saw_date && (saw_num || saw_bool || saw_str))
        runtime_error(I, "cannot mix dates with other element types in a matrix");
    EltType elt = saw_date ? ELT_DATE
                : saw_str ? ELT_STRING : saw_bool ? ELT_BOOL : numelt;

    uint32_t *rowh = malloc(nrows * sizeof *rowh);
    if (!rowh) abort();
    /* In 64 bits: copies of one large array can add up past 32, and the block
     * made for the wrapped size was written past its end until 0.2.23. */
    uint64_t out_h = 0, out_w = 0;
    uint32_t idx = 0;
    bool have_w = false;
    for (uint32_t r = 0; r < nrows; r++) {
        uint32_t nc = (uint32_t)rowcounts[r];
        uint32_t rh = 0;
        uint64_t rw = 0;
        for (uint32_t c = 0; c < nc; c++) {
            Value e = ev[idx + c];
            uint32_t er = elem_rows(e), ec = elem_cols(e);
            if (c == 0) rh = er;
            else if (er != rh) {
                free(rowh);
                runtime_error(I, "row %u: elements have mismatched heights (%u vs %u)", r + 1, rh, er);
            }
            rw += ec;
        }
        rowh[r] = rh;
        if (nc != 0) {
            if (!have_w) { out_w = rw; have_w = true; }
            else if (rw != out_w) {
                free(rowh);
                runtime_error(I, "row %u has width %llu, expected %llu", r + 1, (unsigned long long)rw, (unsigned long long)out_w);
            }
        }
        out_h += rh;
        idx += nc;
    }

    if (out_h > (uint64_t)DIM_MAX || out_w > (uint64_t)DIM_MAX) {
        free(rowh);
        runtime_error(I, "matrix too large (%llu x %llu, limit %lld a side)", (unsigned long long)out_h,
                      (unsigned long long)out_w, (long long)DIM_MAX);
    }
    Value result = val_array(elt, (uint32_t)out_h, (uint32_t)out_w);
    ArrObj *R = as_arr(result);
    idx = 0;
    uint32_t out_row = 0;
    for (uint32_t r = 0; r < nrows; r++) {
        uint32_t nc = (uint32_t)rowcounts[r];
        uint32_t out_col = 0;
        for (uint32_t c = 0; c < nc; c++) {
            Value e = ev[idx + c];
            uint32_t er = elem_rows(e), ec = elem_cols(e);
            for (uint32_t i = 0; i < er; i++)
                for (uint32_t j = 0; j < ec; j++)
                    arr_set(R, (size_t)(out_row + i) * out_w + (out_col + j), elem_at(e, i, j));
            out_col += ec;
        }
        out_row += rowh[r];
        idx += nc;
    }
    free(rowh);
    return result;
}

/* An Int range s : st : e -- how many elements (the k-th is int_range_at,
 * nrt.h). make_range fills an array with them; a Collect over a range hands
 * them out one at a time without making the array. One definition for both. */
static uint64_t int_range_count(Interp *I, int64_t s, int64_t st, int64_t e)
{
    const int64_t RANGE_MAX = 100000000;               /* 1e8 elements, ~800 MB */
    if (st == 0) runtime_error(I, "range step cannot be zero");
    uint64_t count = 0;
    /* span and count stay in uint64 throughout: extreme bounds overflow int64 */
    if (st > 0 && e >= s)      count = ((uint64_t)e - (uint64_t)s) / (uint64_t)st + 1;
    else if (st < 0 && e <= s) count = ((uint64_t)s - (uint64_t)e) / (uint64_t)-st + 1;
    if (count > (uint64_t)RANGE_MAX)
        runtime_error(I, "range too large: %llu elements (limit %lld)",
                      (unsigned long long)count, (long long)RANGE_MAX);
    return count;
}
Value make_range(Interp *I, Value sv, Value ev, Value stv)   /* non-consuming; result is +1 */
{
    /* Date ranges (entry 16's design, honored): date : step-days : date
     * samples the calendar — d0 : 7 : d1 is weekly. Both bounds must be
     * dates, the step a plain number of days. */
    if (sv.kind == VAL_DATE || ev.kind == VAL_DATE) {
        if (sv.kind != VAL_DATE || ev.kind != VAL_DATE)
            runtime_error(I, "range: both bounds must be dates (mixing a date with a number)");
        if (!is_num(stv) || stv.kind == VAL_COMPLEX)
            runtime_error(I, "range: the step of a date range is a number of days");
        double s = sv.as.f, e = ev.as.f, st = as_double(stv);
        if (st == 0.0) runtime_error(I, "range step cannot be zero");
        int64_t count = 0;
        double span = (e - s) / st;
        if (span >= 0) {
            if (span > 100000000.0)
                runtime_error(I, "range too large: about %.3g elements", span);
            count = (int64_t)(span + 1e-9) + 1;
        }
        Value out2 = val_array(ELT_DATE, 1, (uint32_t)count);
        for (int64_t k = 0; k < count; k++)
            ((double *)as_arr(out2)->data)[k] = s + (double)k * st;
        return out2;
    }
    if (!is_num(sv) || !is_num(ev) || !is_num(stv))
        runtime_error(I, "range bounds must be numbers");

    bool all_int = sv.kind == VAL_INT && ev.kind == VAL_INT && stv.kind == VAL_INT;
    Value out;
    const int64_t RANGE_MAX = 100000000;               /* 1e8 elements, ~800 MB */
    if (all_int) {
        int64_t s = sv.as.i, st = stv.as.i;
        uint64_t count = int_range_count(I, s, st, ev.as.i);
        out = val_array(ELT_INT, 1, (uint32_t)count);
        for (uint64_t k = 0; k < count; k++) ((int64_t *)as_arr(out)->data)[k] = int_range_at(s, st, k);
    } else {
        double s = as_double(sv), st = as_double(stv), e = as_double(ev);
        if (st == 0.0) runtime_error(I, "range step cannot be zero");
        int64_t count = 0;
        double span = (e - s) / st;
        if (span >= 0) {                               /* NaN span -> empty range */
            if (span > (double)RANGE_MAX)              /* check before the cast: double->int64 */
                runtime_error(I, "range too large: about %.3g elements (limit %lld)",   /* out of range is UB */
                              span, (long long)RANGE_MAX);
            count = (int64_t)(span + 1e-9) + 1;
        }
        out = val_array(ELT_FLOAT, 1, (uint32_t)count);
        for (int64_t k = 0; k < count; k++) ((double *)as_arr(out)->data)[k] = s + (double)k * st;
    }
    return out;
}

Value apply_binop(Interp *I, enum TokenKind op, Value a, Value b)
{
    /* two plain numbers: binop_numbers (eval.h), which the VM also asks
     * directly; every other kind goes the general way below */
    Value fast;
    if (binop_numbers(op, &a, &b, &fast)) return fast;
    if (is_tensor(a) || is_tensor(b)) return tensor_binop(I, op, a, b);
    if (is_sparse(a) || is_sparse(b)) return sparse_binop(I, op, a, b);
    if (is_array(a) || is_array(b)) return array_binop(I, op, a, b);
    switch (op) {
    case TOK_EQ: case TOK_NE: case TOK_LT: case TOK_LE: case TOK_GT: case TOK_GE:
        return scalar_cmp(I, op, a, b);
    case TOK_AMP: case TOK_PIPE:
        if (a.kind != VAL_BOOL || b.kind != VAL_BOOL)
            runtime_error(I, "'%s' requires Bool operands", op == TOK_AMP ? "&" : "|");
        return val_bool(op == TOK_AMP ? (a.as.b && b.as.b) : (a.as.b || b.as.b));
    default:
        return scalar_arith_k(I, arith_of(op), a, b);
    }
}

Value apply_unary(Interp *I, enum TokenKind op, Value v)   /* non-consuming; result is +1 */
{
    switch (op) {
    case TOK_PLUS:
        if (!is_num(v) && !is_array(v) && !is_tensor(v)) runtime_error(I, "unary '+' on %s", type_name(v.kind));
        return value_retain(v);   /* already owned by caller; hand back a fresh ref */
    case TOK_MINUS:
        if (is_sparse(v)) return sp_neg(as_sp(v));
        if (is_tensor(v)) return tensor_neg(as_ten(v));
        {
        Value z = val_int(0);
        if (is_array(v)) return elementwise(I, AR_SUB, z, v);
        if (is_num(v))   return scalar_arith_k(I, AR_SUB, z, v);
        runtime_error(I, "unary '-' on %s", type_name(v.kind));
    }
    case TOK_BANG: case TOK_TILDE:
        if (v.kind == VAL_BOOL) return val_bool(!v.as.b);
        if (is_array(v) && as_arr(v)->elt == ELT_BOOL) {
            ArrObj *a = as_arr(v);
            Value out = val_array(ELT_BOOL, a->rows, a->cols);
            ArrObj *o = as_arr(out);
            size_t nn = (size_t)a->rows * a->cols;
            for (size_t k = 0; k < nn; k++)
                ((unsigned char *)o->data)[k] = !((unsigned char *)a->data)[k];
            return out;
        }
        runtime_error(I, "logical-not requires Bool, got %s",
                      is_array(v) ? "a numeric array" : type_name(v.kind));
    default:
        runtime_error(I, "bad unary operator");
    }
}

/* Does this subtree reference '@'? Used to decide pipe semantics. Stops at a
 * nested '|>' RHS, which rebinds '@' to its own scope. */
/* x |> rhs : evaluate rhs with '@' bound to x.
 *   - bare callable (x |> f, x |> fn..)  ==>  f(x)
 *   - rhs mentions '@'                    ==>  '@' is x wherever it appears
 *   - rhs ignores '@'                     ==>  error (the piped value is dropped) */
/* ------------------------------------------------------------------ */
/* builtins                                                            */
/* ------------------------------------------------------------------ */
/* Shared error-path cleanup for builders holding a malloc'd Value scratch
 * array: on unwind, release the `done` already-built elements, free the
 * buffer, restore the saved jmp target, and re-raise. Never returns. */
[[noreturn]] static void array_build_abort(Interp *I, Value *tmp, size_t done, jmp_buf saved)
{
    for (size_t k = 0; k < done; k++) value_release(tmp[k]);
    free(tmp);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    longjmp(I->jmp, 1);
}

static Value map_unary(Interp *I, Value v, Value (*f)(Interp *, Value))
{
    if (is_array(v)) {
        ArrObj *a = as_arr(v);
        size_t nn = (size_t)a->rows * a->cols;
        Value *volatile tmp = nn ? malloc(nn * sizeof *tmp) : nullptr;
        jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
        volatile size_t done = 0;
        if (setjmp(I->jmp)) array_build_abort(I, tmp, done, saved);   /* an element raised */
        for (size_t k = 0; k < nn; k++) {
            Value e = arr_get(a, k);
            tmp[k] = g_tape && e.kind == VAL_DUAL ? tape_unary(I, f, e) : f(I, e);
            done = k + 1;
        }
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        Value r = pack_array(tmp, nn, a->rows, a->cols);
        free(tmp);
        return r;
    }
    return g_tape && v.kind == VAL_DUAL ? tape_unary(I, f, v) : f(I, v);
}

static void print_raw(Value v)
{
    if (v.kind == VAL_STRING) { StrObj *s = as_str(v); fwrite(s->data, 1, s->len, vout()); }
    else value_print(vout(), v);
}
static void print_raw_to(FILE *f, Value v)
{
    if (v.kind == VAL_STRING) { StrObj *s = as_str(v); fwrite(s->data, 1, s->len, f); }
    else value_print(f, v);
}

/* A placeholder spec: {:[-][width][.prec][f|e|g]} — all parts optional. */
typedef struct { int width; bool left; int prec; char conv; } HoleSpec;
enum { HOLE_MAX = 10000 };                /* the widest, and the most digits */

/* If t[i..] starts a placeholder, parse it: fill *hs, return its total length.
 * Return 0 if not a placeholder, -1 if it opens like one but is malformed. */
static int parse_hole(const char *t, uint32_t len, uint32_t i, HoleSpec *hs)
{
    if (t[i] != '{') return 0;
    if (i + 1 < len && t[i+1] == '{') return 0;            /* '{{' escape, not a hole */
    uint32_t j = i + 1;
    *hs = (HoleSpec){ .width = 0, .left = false, .prec = -1, .conv = 0 };
    if (j < len && t[j] == '}') return 2;                  /* plain {} */
    if (j >= len || t[j] != ':') return -1;                /* '{x' — not a valid hole */
    j++;
    if (j < len && t[j] == '-') { hs->left = true; j++; }
    while (j < len && t[j] >= '0' && t[j] <= '9') { hs->width = hs->width * 10 + (t[j] - '0'); if (hs->width > HOLE_MAX) return -1; j++; }
    if (j < len && t[j] == '.') {
        j++; hs->prec = 0;
        while (j < len && t[j] >= '0' && t[j] <= '9') { hs->prec = hs->prec * 10 + (t[j] - '0'); if (hs->prec > HOLE_MAX) return -1; j++; }
    }
    if (j < len && (t[j] == 'f' || t[j] == 'e' || t[j] == 'g')) { hs->conv = t[j]; j++; }
    if (j < len && t[j] == '}') return (int)(j - i + 1);
    return -1;
}

/* Emit one value under a spec: temporary format override, optional width pad. */
static void print_hole(Interp *I, Value v, const HoleSpec *hs)
{
    NumFmtStyle ss; int sp; bool st;
    value_format_get(&ss, &sp, &st);
    if (hs->conv || hs->prec >= 0) {
        NumFmtStyle style = hs->conv == 'f' ? NFMT_F : hs->conv == 'e' ? NFMT_E
                          : hs->conv == 'g' ? NFMT_G : ss;
        value_format_set(style, hs->prec >= 0 ? hs->prec : sp);   /* trailing on */
    }
    if (hs->width > 0) {                                   /* render, then justify */
        char *buf = nullptr; size_t sz = 0;
        FILE *ms = open_memstream(&buf, &sz);
        if (!ms) { value_format_restore(ss, sp, st); runtime_error(I, "print: out of memory"); }
        print_raw_to(ms, v);
        fclose(ms);
        fprintf(vout(), "%*s", hs->left ? -hs->width : hs->width, buf ? buf : "");
        free(buf);
    } else {
        print_raw(v);
    }
    value_format_restore(ss, sp, st);
}

static Value bi_print(Interp *I, Value *args, uint32_t n)
{
    if (n >= 1 && args[0].kind == VAL_STRING && memchr(as_str(args[0])->data, '{', as_str(args[0])->len)) {
        StrObj *t = as_str(args[0]);                    /* template mode: "a {} b {:.3f}" */
        uint32_t holes = 0;                             /* validate before any output */
        HoleSpec hs;
        for (uint32_t i = 0; i < t->len; i++) {
            if (t->data[i] == '{' && i + 1 < t->len && t->data[i+1] == '{') { i++; continue; }
            if (t->data[i] == '}' && i + 1 < t->len && t->data[i+1] == '}') { i++; continue; }
            int hl = parse_hole(t->data, t->len, i, &hs);
            if (hl < 0) runtime_error(I, "print: malformed placeholder (use {}, {:.3f}, {:8}, {:e}, ...; widths and digits up to 10000)");
            if (hl > 0) { holes++; i += (uint32_t)hl - 1; }
        }
        if (holes > n - 1) runtime_error(I, "print: %u {} placeholder(s) but only %u argument(s)", holes, n - 1);
        if (holes < n - 1) runtime_error(I, "print: %u argument(s) without a {} placeholder", (n - 1) - holes);
        uint32_t next = 1;
        for (uint32_t i = 0; i < t->len; i++) {
            char ch = t->data[i];
            if (ch == '{' && i + 1 < t->len && t->data[i+1] == '{') { fputc('{', vout()); i++; continue; }
            if (ch == '}' && i + 1 < t->len && t->data[i+1] == '}') { fputc('}', vout()); i++; continue; }
            int hl = parse_hole(t->data, t->len, i, &hs);
            if (hl > 0) { print_hole(I, args[next++], &hs); i += (uint32_t)hl - 1; continue; }
            fputc(ch, vout());
        }
        fputc('\n', vout());
        return val_null();
    }
    for (uint32_t i = 0; i < n; i++) { if (i) fputc(' ', vout()); print_raw(args[i]); }
    fputc('\n', vout());
    return val_null();
}

/* ---- axis-aware reductions (sum/prod/mean/any/all/min/max with a dim) ---- */
static Value sc_min(Interp *I, Value a, Value b);   /* defined later */
static Value sc_max(Interp *I, Value a, Value b);
static Value numify(Value e);
static bool  elt_nonzero(Value e);
static int64_t as_count(Interp *I, Value v, const char *name);
static int64_t as_dim(Interp *I, Value v, const char *name);
static void check_cells(Interp *I, int64_t r, int64_t c, const char *name);

static Value fold_add(Interp *I, Value a, Value x) { return scalar_arith_k(I, AR_ADD, a, numify(x)); }
static Value fold_mul(Interp *I, Value a, Value x) { return scalar_arith_k(I, AR_MUL, a, numify(x)); }
static Value fold_min(Interp *I, Value a, Value x) { return sc_min(I, a, numify(x)); }
static Value fold_max(Interp *I, Value a, Value x) { return sc_max(I, a, numify(x)); }
static Value fold_any(Interp *I, Value a, Value x) { (void)I; return val_bool(a.as.b || elt_nonzero(x)); }
static Value fold_all(Interp *I, Value a, Value x) { (void)I; return val_bool(a.as.b && elt_nonzero(x)); }

/* Reduce `a` along dim (1 = down columns -> 1xC, 2 = across rows -> Rx1).
 * If `init` is Null, each strip is seeded from its first element (for min/max). */
static Value reduce_dim(Interp *I, ArrObj *a, int dim, Value init,
                        Value (*fold)(Interp *, Value, Value))
{
    if (a->elt == ELT_STRING) runtime_error(I, "reduction along a dimension is undefined for strings");
    uint32_t R = a->rows, C = a->cols;
    bool seed = init.kind == VAL_NULL;
    if (seed && ((dim == 1 && R == 0) || (dim == 2 && C == 0)))
        runtime_error(I, "reduction over an empty dimension");
    uint32_t outn = (dim == 1) ? C : R;
    Value *volatile tmp = malloc(sizeof(Value) * (outn ? outn : 1));
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    volatile size_t done = 0;
    if (setjmp(I->jmp)) array_build_abort(I, tmp, done, saved);   /* a fold raised */
    if (dim == 1) {                                   /* one result per column */
        for (uint32_t c = 0; c < C; c++) {
            Value acc; uint32_t r0 = 0;
            if (seed) { acc = numify(arr_get(a, c)); r0 = 1; } else acc = init;
            for (uint32_t r = r0; r < R; r++) acc = fold(I, acc, arr_get(a, (size_t)r * C + c));
            tmp[c] = acc; done = c + 1;
        }
    } else {                                          /* one result per row */
        for (uint32_t r = 0; r < R; r++) {
            Value acc; uint32_t c0 = 0;
            if (seed) { acc = numify(arr_get(a, (size_t)r * C)); c0 = 1; } else acc = init;
            for (uint32_t c = c0; c < C; c++) acc = fold(I, acc, arr_get(a, (size_t)r * C + c));
            tmp[r] = acc; done = r + 1;
        }
    }
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    Value out = (dim == 1) ? pack_array(tmp, C, 1, C) : pack_array(tmp, R, R, 1);
    free(tmp);
    return out;
}

static int dim_arg(Interp *I, Value v, const char *name)
{
    int64_t d = as_count(I, v, name);
    if (d != 1 && d != 2) runtime_error(I, "%s: dim must be 1 (columns) or 2 (rows)", name);
    return (int)d;
}

/* a complex number is missing when either part is, as isnan has it */
static bool cplx_nan(Cplx z) { return isnan(z.re) || isnan(z.im); }

/* the "omit" option: filter NaN once, then reduce as before */
static Value omit_missing(Value v)
{
    if (is_array(v) && as_arr(v)->elt == ELT_COMPLEX) {        /* until 0.2.24 left as it was: "omit" did nothing */
        ArrObj *a = as_arr(v);
        size_t c = (size_t)a->rows * a->cols, kept = 0;
        const Cplx *d = (const Cplx *)a->data;
        for (size_t k = 0; k < c; k++) kept += !cplx_nan(d[k]);
        Value out = val_array(ELT_COMPLEX, a->cols == 1 ? (uint32_t)kept : 1, a->cols == 1 ? 1 : (uint32_t)kept);
        Cplx *o = (Cplx *)as_arr(out)->data;
        for (size_t k = 0, w = 0; k < c; k++) if (!cplx_nan(d[k])) o[w++] = d[k];
        return out;
    }
    if (!is_array(v) || as_arr(v)->elt != ELT_FLOAT) return value_retain(v);
    ArrObj *a = as_arr(v);
    size_t c = (size_t)a->rows * a->cols, kept = 0;
    const double *d = (const double *)a->data;
    for (size_t k = 0; k < c; k++) kept += !isnan(d[k]);
    Value out = val_array(ELT_FLOAT, a->cols == 1 ? (uint32_t)kept : 1,
                          a->cols == 1 ? 1 : (uint32_t)kept);
    double *o = (double *)as_arr(out)->data;
    size_t w = 0;
    for (size_t k = 0; k < c; k++) if (!isnan(d[k])) o[w++] = d[k];
    return out;
}
static bool is_omit(Value v)
{
    return v.kind == VAL_STRING && as_str(v)->len == 4 && !memcmp(as_str(v)->data, "omit", 4);
}
/* Reduce the filtered copy and release it whichever way the reduction ends:
 * if it raises (nothing left after omitting, a bad argument), the copy is
 * released before the error goes on to whoever was listening. */
static Value omit_call(Interp *I, BuiltinFn self, Value *args, uint32_t n)
{
    Value filtered = omit_missing(args[0]);
    Value a2[3] = { filtered, val_null(), val_null() };
    for (uint32_t q = 1; q + 1 < n; q++) a2[q] = args[q];
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        value_release(filtered);
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        longjmp(I->jmp, 1);
    }
    Value r0 = self(I, a2, n - 1);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    value_release(filtered);
    return r0;
}
#define OMIT_HOOK(fn_self)                                                     \
    if (n >= 2 && is_omit(args[n-1])) return omit_call(I, fn_self, args, n);

static Value bi_sum(Interp *I, Value *args, uint32_t n);
static Value bi_mean(Interp *I, Value *args, uint32_t n);
static Value bi_var(Interp *I, Value *args, uint32_t n);
static Value bi_std(Interp *I, Value *args, uint32_t n);

/* "omit" together with a dimension: f(A, ..., dim, "omit"). Each column (dim 1)
 * or row (dim 2) is reduced on its own, without its missing values, by the
 * function's own all-elements form — so the answer for a strip is by
 * construction what f(strip, "omit") gives. A strip with nothing left is
 * missing itself: nan (a sum of nothing is 0, as everywhere).
 *   dimpos   where dim sits in args (1 for sum/mean/median, 2 for var/std/min/max)
 *   nextra   how many of the arguments between A and dim the strip form takes
 *            (var and std pass their w; min and max's [] is only a placeholder) */
/* one strip's reduction; if it raises, the strip and the half-built result go first */
static Value strip_reduce(Interp *I, BuiltinFn self, Value *a2, uint32_t n2, Value out)
{
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        value_release(a2[0]); value_release(out);
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        longjmp(I->jmp, 1);
    }
    Value r = self(I, a2, n2);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    return r;
}

/* the same for a complex array: a sum or a mean is complex, a var or a std real */
static Value omit_dim_cplx(Interp *I, BuiltinFn self, Value *args, uint32_t n, int dim, uint32_t nextra)
{
    bool spread = self == bi_var || self == bi_std;
    if (!spread && self != bi_sum && self != bi_mean) return self(I, args, n);     /* it says why not */
    ArrObj *a = as_arr(args[0]);
    uint32_t R = a->rows, C = a->cols, outn = (dim == 1) ? C : R, len = (dim == 1) ? R : C;
    const Cplx *d = (const Cplx *)a->data;
    Value out = val_array(spread ? ELT_FLOAT : ELT_COMPLEX, dim == 1 ? 1 : R, dim == 1 ? C : 1);
    for (uint32_t k = 0; k < outn; k++) {
        uint32_t kept = 0, w = 0;
        for (uint32_t j = 0; j < len; j++) kept += !cplx_nan(dim == 1 ? d[(size_t)j * C + k] : d[(size_t)k * C + j]);
        if (kept == 0) {
            arr_set(as_arr(out), k, spread ? val_float(NAN) : self == bi_sum ? val_complex(0, 0) : val_complex(NAN, NAN));
            continue;
        }
        Value strip = val_array(ELT_COMPLEX, kept, 1);
        for (uint32_t j = 0; j < len; j++) {
            Cplx z = dim == 1 ? d[(size_t)j * C + k] : d[(size_t)k * C + j];
            if (!cplx_nan(z)) ((Cplx *)as_arr(strip)->data)[w++] = z;
        }
        Value a2[2] = { strip, nextra ? args[1] : val_null() };
        Value r = strip_reduce(I, self, a2, 1 + nextra, out);
        arr_set(as_arr(out), k, r);
        value_release(strip);
    }
    return out;
}

static Value omit_dim_call(Interp *I, BuiltinFn self, Value *args, uint32_t n,
                           uint32_t dimpos, uint32_t nextra, const char *who)
{
    if (!is_array(args[0])) runtime_error(I, "%s: the dim form needs an array", who);
    int dim = dim_arg(I, args[dimpos], who);
    ArrObj *a = as_arr(args[0]);
    if (a->elt == ELT_COMPLEX) return omit_dim_cplx(I, self, args, n, dim, nextra);
    if (a->elt != ELT_FLOAT) return self(I, args, n);          /* nothing can be missing */
    uint32_t R = a->rows, C = a->cols;
    uint32_t outn = (dim == 1) ? C : R, len = (dim == 1) ? R : C;
    const double *d = (const double *)a->data;
    Value out = (dim == 1) ? val_array(ELT_FLOAT, 1, C) : val_array(ELT_FLOAT, R, 1);
    double *o = (double *)as_arr(out)->data;
    for (uint32_t k = 0; k < outn; k++) {
        uint32_t kept = 0;
        for (uint32_t j = 0; j < len; j++)
            kept += !isnan(dim == 1 ? d[(size_t)j * C + k] : d[(size_t)k * C + j]);
        if (kept == 0) { o[k] = (self == bi_sum) ? 0.0 : NAN; continue; }
        Value strip = val_array(ELT_FLOAT, kept, 1);
        double *sd = (double *)as_arr(strip)->data; uint32_t w = 0;
        for (uint32_t j = 0; j < len; j++) {
            double x = dim == 1 ? d[(size_t)j * C + k] : d[(size_t)k * C + j];
            if (!isnan(x)) sd[w++] = x;
        }
        Value a2[2] = { strip, nextra ? args[1] : val_null() };
        Value r = strip_reduce(I, self, a2, 1 + nextra, out);
        o[k] = r.kind == VAL_INT ? (double)r.as.i : r.as.f;
        value_release(r); value_release(strip);
    }
    return out;
}
#define OMIT_DIM_HOOK(fn_self, dimpos, nextra, who)                            \
    if (n == (dimpos) + 2 && is_omit(args[n-1]))                               \
        return omit_dim_call(I, fn_self, args, n - 1, dimpos, nextra, who);

static Value bi_sum(Interp *I, Value *args, uint32_t n)
{
    OMIT_DIM_HOOK(bi_sum, 1, 0, "sum")
    if (n == 3) runtime_error(I, "sum: the third argument can only be \"omit\"");
    OMIT_HOOK(bi_sum)
    Value a = args[0];
    if (n == 2) {
        if (!is_array(a)) runtime_error(I, "sum: the dim form needs an array");
        return reduce_dim(I, as_arr(a), dim_arg(I, args[1], "sum"), val_int(0), fold_add);
    }
    if (is_num(a)) return value_retain(a);
    if (a.kind == VAL_BOOL) return val_int(a.as.b ? 1 : 0);   /* a mask of one counts as a mask of many (0.2.9) */
    if (!is_array(a)) runtime_error(I, "sum: expected Array, got %s", type_name(a.kind));
    ArrObj *arr = as_arr(a);
    size_t nn = (size_t)arr->rows * arr->cols;
    if (arr->elt == ELT_BOOL) {                       /* sum of a logical array = count of trues */
        int64_t cnt = 0;
        for (size_t k = 0; k < nn; k++) cnt += ((unsigned char *)arr->data)[k] != 0;
        return val_int(cnt);
    }
    if (arr->elt == ELT_FLOAT && nn > 0) {            /* the same additions in the same order */
        const double *d = (const double *)arr->data;
        double s = 0.0;
        for (size_t k = 0; k < nn; k++) s += d[k];
        return val_float(s);
    }
    if (arr->elt == ELT_INT) {                        /* exact while it fits; else the loop below promotes */
        const int64_t *d = (const int64_t *)arr->data;
        int64_t s = 0;
        size_t k = 0;
        while (k < nn && !__builtin_add_overflow(s, d[k], &s)) k++;
        if (k == nn) return val_int(s);
    }
    Value dsum;
    if (dual_sum(arr, &dsum)) return dsum;
    Value acc = val_int(0);
    for (size_t k = 0; k < nn; k++) {
        Value e = arr_get(arr, k);
        Value s = scalar_arith_k(I, AR_ADD, acc, e);
        acc = s;
    }
    return acc;
}

static Value bi_size(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)n;
    uint32_t rows = 1, cols = 1;
    if (is_tensor(args[0])) {                          /* one extent for each axis */
        const TenObj *t = as_ten(args[0]);
        Value out = val_array(ELT_INT, 1, t->rank);
        for (uint32_t k = 0; k < t->rank; k++) ((int64_t *)as_arr(out)->data)[k] = t->dims[k];
        return out;
    }
    if (is_array(args[0])) { rows = as_arr(args[0])->rows; cols = as_arr(args[0])->cols; }
    else if (is_sparse(args[0])) { rows = as_sp(args[0])->rows; cols = as_sp(args[0])->cols; }
    Value out = val_array(ELT_INT, 1, 2);
    ((int64_t *)as_arr(out)->data)[0] = rows;
    ((int64_t *)as_arr(out)->data)[1] = cols;
    return out;
}

/* ---- sparse (design entry 1; owner-triggered) --------------------------- */

static SpObj *want_sparse(Interp *I, Value v, const char *who)
{
    if (!is_sparse(v)) runtime_error(I, "%s: expected a sparse matrix, got %s", who, type_name(v.kind));
    return as_sp(v);
}

/* sparse(A) from dense; sparse(i, j, v, m, n) from 1-based triplets
 * (duplicates summed, zeros dropped — Octave semantics). */
static Value bi_sparse(Interp *I, Value *args, uint32_t n)
{
    if (n == 1) {
        if (is_sparse(args[0])) return value_retain(args[0]);
        if (!is_array(args[0]))
            runtime_error(I, "sparse: expected a matrix or triplets (i, j, v, m, n)");
        ArrObj *a = as_arr(args[0]);
        if (a->elt == ELT_BOOL || a->elt == ELT_STRING)
            runtime_error(I, "sparse: %s arrays are not supported (float and complex only)", elt_name(a->elt));
        return sp_from_dense(a);
    }
    if (n != 5) runtime_error(I, "sparse: expected sparse(A) or sparse(i, j, v, m, n)");
    if (!is_array(args[0]) || !is_array(args[1]) || !is_array(args[2]))
        runtime_error(I, "sparse: triplet form is sparse(i, j, v, m, n) with array i, j, v");
    ArrObj *ia = as_arr(args[0]), *ja = as_arr(args[1]), *va = as_arr(args[2]);
    size_t cnt = (size_t)ia->rows * ia->cols;
    if ((size_t)ja->rows * ja->cols != cnt || (size_t)va->rows * va->cols != cnt)
        runtime_error(I, "sparse: i, j, v must have the same length");
    if (va->elt == ELT_BOOL || va->elt == ELT_STRING)
        runtime_error(I, "sparse: %s values are not supported (float and complex only)", elt_name(va->elt));
    int64_t m = as_count(I, args[3], "sparse"), nn = as_count(I, args[4], "sparse");
    if (m < 0 || nn < 0 || m > DIM_MAX || nn > DIM_MAX)
        runtime_error(I, "sparse: bad dimensions (limit %lld)", (long long)DIM_MAX);
    uint32_t *ri = malloc((cnt ? cnt : 1) * sizeof *ri);
    uint32_t *ci = malloc((cnt ? cnt : 1) * sizeof *ci);
    bool cx = va->elt == ELT_COMPLEX;
    void *vv = malloc((cnt ? cnt : 1) * (cx ? sizeof(Cplx) : sizeof(double)));
    for (size_t k = 0; k < cnt; k++) {
        int64_t r = as_count(I, arr_get(ia, k), "sparse");
        int64_t c = as_count(I, arr_get(ja, k), "sparse");
        if (r < 1 || r > m || c < 1 || c > nn) {
            free(ri); free(ci); free(vv);
            runtime_error(I, "sparse: triplet (%lld, %lld) out of bounds for %lldx%lld",
                          (long long)r, (long long)c, (long long)m, (long long)nn);
        }
        ri[k] = (uint32_t)(r - 1); ci[k] = (uint32_t)(c - 1);
        Cplx z = as_cplx(arr_get(va, k));
        if (cx) ((Cplx *)vv)[k] = z; else ((double *)vv)[k] = z.re;
    }
    Value out = sp_from_triplets(cx ? ELT_COMPLEX : ELT_FLOAT,
                                 (uint32_t)m, (uint32_t)nn, (uint32_t)cnt, ri, ci, vv);
    free(ri); free(ci); free(vv);
    return out;
}

static Value bi_dense(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (is_array(args[0]) || is_num(args[0])) return value_retain(args[0]);
    return sp_to_dense(want_sparse(I, args[0], "dense"));
}

static Value bi_nnz(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (is_sparse(args[0])) return val_int(as_sp(args[0])->nnz);
    if (is_array(args[0])) {
        ArrObj *a = as_arr(args[0]);
        if (a->elt == ELT_STRING) runtime_error(I, "nnz: string arrays are not supported");
        size_t cnt = 0, total = (size_t)a->rows * a->cols;
        for (size_t k = 0; k < total; k++) {
            Value e = arr_get(a, k);
            Cplx z = e.kind == VAL_BOOL ? (Cplx){ e.as.b ? 1.0 : 0.0, 0.0 } : as_cplx(e);
            if (z.re != 0.0 || z.im != 0.0) cnt++;
        }
        return val_int((int64_t)cnt);
    }
    runtime_error(I, "nnz: expected a matrix (sparse or dense), got %s", type_name(args[0].kind));
}

static Value bi_speye(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    int64_t N = as_count(I, args[0], "speye");
    if (N < 0 || N > DIM_MAX) runtime_error(I, "speye: bad dimension (limit %lld)", (long long)DIM_MAX);
    return sp_eye((uint32_t)N);
}

/* sprand/sprandn(m, n, d): ~d*m*n distinct positions from the session RNG
 * (reproducible by default, like rand); uniform / standard-normal values. */
static Value sprand_impl(Interp *I, Value *args, bool normal, const char *who)
{
    int64_t m = as_count(I, args[0], who), nn = as_count(I, args[1], who);
    double d = args[2].kind == VAL_FLOAT ? args[2].as.f
             : args[2].kind == VAL_INT ? (double)args[2].as.i : -1.0;
    if (m < 0 || nn < 0 || m > DIM_MAX || nn > DIM_MAX) runtime_error(I, "%s: bad dimensions (limit %lld)", who, (long long)DIM_MAX);
    if (d < 0.0 || d > 1.0) runtime_error(I, "%s: density must be in [0, 1]", who);
    if ((double)m * (double)nn > 1e12) runtime_error(I, "%s: too many cells to draw from (%lld x %lld, limit 1e12)", who, (long long)m, (long long)nn);
    size_t total = (size_t)m * (size_t)nn;
    size_t want = (size_t)(d * (double)total + 0.5);
    if (want > total) want = total;
    if (want > (size_t)DIM_MAX) runtime_error(I, "%s: too many entries (%zu, limit %lld)", who, want, (long long)DIM_MAX);
    uint8_t  *seen = calloc(total / 8 + 1, 1);
    uint32_t *ri = malloc((want ? want : 1) * sizeof *ri);
    uint32_t *ci = malloc((want ? want : 1) * sizeof *ci);
    double   *vv = malloc((want ? want : 1) * sizeof *vv);
    if (!seen || !ri || !ci || !vv) {
        free(seen); free(ri); free(ci); free(vv);
        runtime_error(I, "%s: out of memory (%lld x %lld)", who, (long long)m, (long long)nn);
    }
    size_t got = 0;
    while (got < want) {                              /* rejection on a bitset */
        size_t pos = (size_t)(rng_uniform(I) * (double)total);
        if (pos >= total) continue;
        if (seen[pos >> 3] & (1u << (pos & 7))) continue;
        seen[pos >> 3] |= (uint8_t)(1u << (pos & 7));
        ri[got] = (uint32_t)(pos / (size_t)nn);
        ci[got] = (uint32_t)(pos % (size_t)nn);
        got++;
    }
    for (size_t k = 0; k < want; k++) {
        if (normal) { double z0, z1; rng_normal_pair(I, &z0, &z1); vv[k] = z0; }
        else vv[k] = rng_uniform(I);
    }
    Value out = sp_from_triplets(ELT_FLOAT, (uint32_t)m, (uint32_t)nn,
                                 (uint32_t)want, ri, ci, vv);
    free(seen); free(ri); free(ci); free(vv);
    return out;
}
static Value bi_sprand(Interp *I, Value *args, uint32_t n)  { (void)n; return sprand_impl(I, args, false, "sprand"); }
static Value bi_sprandn(Interp *I, Value *args, uint32_t n) { (void)n; return sprand_impl(I, args, true,  "sprandn"); }

static Value map_binary(Interp *I, Value a, Value b, Value (*f)(Interp *, Value, Value));
/* ---- dual numbers (design entry 4a; gradient infrastructure for entry 3) ----
 * dual(a, b) builds a + b*eps, elementwise over arrays — dual(x, seed) with a
 * seed vector is how grad() seeds one direction. dualval/dualeps are TOTAL on
 * plain numbers (x and 0): d(f) must survive an f whose branch returns a
 * constant that never touched dual arithmetic. */
static Value sc_dual_make(Interp *I, Value a, Value b)
{
    if (a.kind == VAL_COMPLEX || b.kind == VAL_COMPLEX)
        runtime_error(I, "dual: components must be real (dual and complex do not mix)");
    if (a.kind == VAL_DUAL || b.kind == VAL_DUAL || a.kind == VAL_HDUAL || b.kind == VAL_HDUAL)
        runtime_error(I, "dual: components are already dual — jets beyond first order "
                         "are not supported yet (hdual carries second order)");
    if (!is_num(a) || !is_num(b))
        runtime_error(I, "dual: expected numbers, got (%s, %s)", type_name(a.kind), type_name(b.kind));
    return val_dual(as_double(a), as_double(b));
}
static Value bi_dual(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (g_tape) runtime_error(I, "reverse mode: dual() seeds a forward pass, and a tape is recording");
    return map_binary(I, args[0], args[1], sc_dual_make);
}
static Value sc_dualval(Interp *I, Value v)
{
    if (v.kind == VAL_DUAL) return val_float(v.as.d.v);
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT) return v;   /* total on numbers */
    runtime_error(I, "dualval: expected a dual or real number, got %s", type_name(v.kind));
}
static Value sc_dualeps(Interp *I, Value v)
{
    if (v.kind == VAL_DUAL) return val_float(v.as.d.e);
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT) return val_float(0.0);   /* constants: derivative 0 */
    runtime_error(I, "dualeps: expected a dual or real number, got %s", type_name(v.kind));
}
static Value bi_dualval(Interp *I, Value *args, uint32_t n) { (void)n; return map_unary(I, args[0], sc_dualval); }
static Value bi_dualeps(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (g_tape) runtime_error(I, "reverse mode: dualeps reads a forward pass, and a tape is recording");
    return map_unary(I, args[0], sc_dualeps);
}

/* ---- hyper-duals (entry 4a, Hessian increment) ---------------------------
 * hdual(x, s1, s2[, s12]) builds x + s1*eps1 + s2*eps2 (+ s12*eps1eps2),
 * elementwise with scalar broadcast — hdual(x, ei, ej) seeds two directions
 * at once, and hdual12 of f's result is the exact mixed partial d2f/dxi dxj.
 * hdualval/hdual12 are TOTAL on plain numbers (x and 0), for constant
 * branches, exactly as dualval/dualeps are. */
static double hd_comp(Interp *I, Value v, size_t k, const char *who)
{
    Value e = is_array(v) ? arr_get(as_arr(v), is_array(v) && as_arr(v)->rows * as_arr(v)->cols == 1 ? 0 : k) : v;
    if (e.kind == VAL_INT)   return (double)e.as.i;
    if (e.kind == VAL_FLOAT) return e.as.f;
    if (e.kind == VAL_BOOL)  return e.as.b ? 1.0 : 0.0;
    runtime_error(I, "%s: components must be real numbers, got %s "
                     "(dual, hyper-dual, and complex may not nest)", who, type_name(e.kind));
}
static Value bi_hdual(Interp *I, Value *args, uint32_t n)
{
    uint32_t rows = 0, cols = 0;
    bool any_array = false;
    for (uint32_t i = 0; i < n; i++) {
        if (is_array(args[i])) {
            ArrObj *a = as_arr(args[i]);
            any_array = true;
            /* what hd_comp would refuse of an element, said of the array
             * and said here: once the result is allocated nothing may raise
             * (0.1.73: a string or date array left it behind, and an empty
             * array was read at element 0) */
            if (a->elt != ELT_INT && a->elt != ELT_FLOAT && a->elt != ELT_BOOL)
                runtime_error(I, "hdual: components must be real numbers, got %s "
                                 "(dual, hyper-dual, and complex may not nest)", elt_name(a->elt));
            if ((size_t)a->rows * a->cols == 0) runtime_error(I, "hdual: an array argument is empty");
            if (a->rows * a->cols != 1) {
                if (rows && (rows != a->rows || cols != a->cols))
                    runtime_error(I, "hdual: array arguments must share one shape");
                rows = a->rows; cols = a->cols;
            }
        } else if (!is_num(args[i]) && args[i].kind != VAL_BOOL)
            runtime_error(I, "hdual: expected numbers or arrays, got %s", type_name(args[i].kind));
    }
    /* a 1-element ARRAY input keeps array shape (as dual does) — the n=1
     * Hessian seeded hdual(x, e1, e1) must stay indexable; found by the
     * package-docstring rite on maximize_newton over a 1-vector */
    if (!rows && any_array) { rows = 1; cols = 1; }
    if (!rows) {                                        /* all scalars */
        double s12 = n >= 4 ? hd_comp(I, args[3], 0, "hdual") : 0.0;
        return val_hdual(hd_comp(I, args[0], 0, "hdual"), hd_comp(I, args[1], 0, "hdual"),
                         hd_comp(I, args[2], 0, "hdual"), s12);
    }
    Value out = val_array(ELT_HDUAL, rows, cols);
    ArrObj *o = as_arr(out);
    for (size_t k = 0; k < (size_t)rows * cols; k++) {
        double s12 = n >= 4 ? hd_comp(I, args[3], k, "hdual") : 0.0;
        arr_set(o, k, val_hdual(hd_comp(I, args[0], k, "hdual"), hd_comp(I, args[1], k, "hdual"),
                                hd_comp(I, args[2], k, "hdual"), s12));
    }
    return out;
}
static Value sc_hdualval(Interp *I, Value v)
{
    if (v.kind == VAL_HDUAL) return val_float(v.as.h.v);
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT) return v;
    runtime_error(I, "hdualval: expected a hyper-dual or real number, got %s", type_name(v.kind));
}
static Value sc_hdual12(Interp *I, Value v)
{
    if (v.kind == VAL_HDUAL) return val_float(v.as.h.e12);
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT) return val_float(0.0);
    runtime_error(I, "hdual12: expected a hyper-dual or real number, got %s", type_name(v.kind));
}
static Value bi_hdualval(Interp *I, Value *args, uint32_t n) { (void)n; return map_unary(I, args[0], sc_hdualval); }
static Value bi_hdual12(Interp *I, Value *args, uint32_t n) { (void)n; return map_unary(I, args[0], sc_hdual12); }

/* ---- Collect (nrt.h): the results of a map, being made ------------------ */
static Value bi_sum(Interp *I, Value *args, uint32_t n);
static Value bi_prod(Interp *I, Value *args, uint32_t n);

static void collect_begin(Collect *c, Value red, int64_t *small)
{
    c->small = small;
    c->at = 0; c->done = 0;
    c->typed = true; c->floats = false;
    c->tmp = nullptr;
    c->saw_str = c->saw_bool = c->saw_other = false;
    c->saw_date = c->saw_cplx = c->saw_dual = c->saw_hd = c->saw_num = false;
    c->rows_ok = red.kind == VAL_NULL;     /* a reduction is of numbers: sum[k = 1:3] [k, 2] stays refused */
    c->saw_arr = false; c->row_len = 0;
    c->who = "map";
    BuiltinFn rfn = red.kind == VAL_BUILTIN ? as_blt(red)->fn : nullptr;
    c->small_fn = (small && (rfn == bi_sum || rfn == bi_prod) && c->nn <= COLLECT_SMALL) ? rfn : nullptr;
    c->out = c->small_fn ? val_null() : val_array(ELT_INT, c->rows, c->cols);
}
void collect_begin_range(Interp *I, Collect *c, Value red, int64_t *small,
                         int64_t start, int64_t step, int64_t stop)
{
    c->nn = (size_t)int_range_count(I, start, step, stop);
    c->arr = nullptr; c->r0 = start; c->rstep = step;
    c->rows = 1; c->cols = (uint32_t)c->nn;
    collect_begin(c, red, small);
}
void collect_begin_array(Interp *I, Collect *c, Value red, int64_t *small, Value src)
{
    if (!is_array(src)) runtime_error(I, "map: second argument must be an Array");
    c->arr = as_arr(src); c->r0 = c->rstep = 0;
    c->rows = c->arr->rows; c->cols = c->arr->cols;
    c->nn = (size_t)c->rows * c->cols;
    collect_begin(c, red, small);
}

void collect_refuse(Interp *I, const Collect *c, ValueKind kind)
{
    if (c->rows_ok)
        runtime_error(I, "%s: the function must return a number, a string, or a row or column of them for each element, got %s",
                      c->who, type_name(kind));
    runtime_error(I, "%s: the function must return a number or a string for each element, got %s", c->who, type_name(kind));
}
void collect_take_slow(Interp *I, Collect *c, Value mapped)
{
    if (c->typed) {                    /* leave the numbers: box what is there, as the kind it was stored as */
        const void *num = c->small_fn ? (const void *)c->small : as_arr(c->out)->data;
        Value *tmp = c->nn ? malloc(c->nn * sizeof *tmp) : nullptr;
        if (c->nn && !tmp) abort();
        for (size_t k = 0; k < c->done; k++)
            tmp[k] = c->floats ? val_float(((const double *)num)[k]) : val_int(((const int64_t *)num)[k]);
        c->tmp = tmp;
        c->typed = false;
        c->small_fn = nullptr;
        if (c->done) c->saw_other = c->saw_num = true;
        value_release(c->out);
        c->out = val_null();
    }
    c->tmp[c->done] = mapped;
    c->done++;
    /* The result is an array of what f returned, so each must be
     * something an array can hold. An Array, Record or function used
     * to be packed as if it were a number -- its pointer read as a
     * complex -- and printed as noise (found 0.1.39 by the generator
     * that tests scoping; `sum[k = 1:3] [k, 2]` reaches here too).
     * A null is still let through and packed as zero, as it always
     * was: `map(fn k -> print(k), x);` is somebody's for-each.
     *
     * Since 0.1.83 a plain map takes a row or a column from f and makes
     * it one row of the answer: n elements, m values each, an n x m
     * matrix. (pmap needed it -- a replication returns its estimates,
     * not one of them -- and pmap is map.) A reduction does not: the sum
     * of that matrix is one number, which is not what sum[k] v_k says. */
    EltType ee = ELT_INT;
    bool null = mapped.kind == VAL_NULL;
    if (is_array(mapped)) {
        const ArrObj *a = as_arr(mapped);
        size_t m = (size_t)a->rows * a->cols;
        if (!c->rows_ok) collect_refuse(I, c, VAL_ARRAY);
        if (m && a->rows != 1 && a->cols != 1)
            runtime_error(I, "%s: the function returned a %ux%u matrix — what it returns for an element becomes one row "
                             "of the answer, so it must be a row or a column", c->who, a->rows, a->cols);
        if (c->done > 1 && !c->saw_arr)
            runtime_error(I, "%s: the function returned an array for some elements and a single value for others", c->who);
        if (c->saw_arr && m != c->row_len)
            runtime_error(I, "%s: the function returned %zu values for one element and %zu for another — "
                             "the rows of the answer must be as long as each other", c->who, c->row_len, m);
        if (c->nn > UINT32_MAX) runtime_error(I, "%s: too many elements for the rows of a matrix", c->who);
        c->saw_arr = true; c->row_len = m;
        ee = a->elt;
    }
    else if (!(mapped.kind == VAL_STRING || mapped.kind == VAL_BOOL || is_num(mapped) || mapped.kind == VAL_DATE || null))
        collect_refuse(I, c, mapped.kind);
    else if (c->saw_arr)
        runtime_error(I, "%s: the function returned an array for some elements and a single value for others", c->who);
    else if (!null) ee = vk_elt(mapped.kind);
    if (null) c->saw_other = true;
    else switch (ee) {
    case ELT_STRING:  c->saw_str = true; break;
    case ELT_BOOL:    c->saw_bool = true; break;
    case ELT_DATE:    c->saw_date = true; break;
    case ELT_COMPLEX: c->saw_other = c->saw_num = c->saw_cplx = true; break;
    case ELT_DUAL:    c->saw_other = c->saw_num = c->saw_dual = true; break;
    case ELT_HDUAL:   c->saw_other = c->saw_num = c->saw_hd = true; break;
    default:          c->saw_other = c->saw_num = true; break;
    }
    if (c->saw_str && c->saw_other)
        runtime_error(I, "%s: the function returned strings for some elements and numbers for others", c->who);
    /* Bool with anything else: an array is logical or it is not, as in a
     * matrix literal. (Until 0.1.42 the Bools were stored as if they were
     * numbers -- true read as a Float is 4.94e-324, as an Int 0.) */
    if (c->saw_bool && (c->saw_other || c->saw_str))
        runtime_error(I, "%s: the function returned Bool for some elements and %s for others",
                      c->who, c->saw_str ? "strings" : "numbers");
    /* And the rest of the literal's rules (0.1.83): until then a date among
     * numbers made dates of the numbers, and a complex among duals was
     * stored as a dual -- 2i became 2eps. (A null among dates is still let
     * through, as it is among numbers.) */
    if (c->saw_date && (c->saw_str || c->saw_bool || c->saw_num))
        runtime_error(I, "%s: the function returned dates for some elements and %s for others",
                      c->who, c->saw_str ? "strings" : c->saw_bool ? "Bool" : "numbers");
    if (c->saw_cplx && c->saw_dual)
        runtime_error(I, "%s: the function returned complex numbers for some elements and duals for others "
                         "— dual and complex do not mix", c->who);
    if (c->saw_hd && (c->saw_cplx || c->saw_dual))
        runtime_error(I, "%s: the function returned hyper-duals for some elements and complex or dual numbers for others", c->who);
}

/* the rows a plain map was given, as a matrix: n of them, row_len long */
static Value collect_rows(const Collect *c, Value *tmp)
{
    size_t m = c->row_len;
    EltType elt = ELT_INT;
    if (c->saw_str) elt = ELT_STRING;
    else if (c->saw_bool) elt = ELT_BOOL;
    else if (c->saw_date) elt = ELT_DATE;
    else for (size_t k = 0; k < c->nn; k++) elt = elt_max(elt, as_arr(tmp[k])->elt);
    Value out = val_array(elt, (uint32_t)c->nn, (uint32_t)m);
    ArrObj *o = as_arr(out);
    size_t es = elt_size(elt);
    for (size_t k = 0; k < c->nn; k++) {
        const ArrObj *a = as_arr(tmp[k]);
        if (a->elt == elt && elt != ELT_STRING) { if (m) memcpy((char *)o->data + k * m * es, a->data, m * es); }
        else for (size_t j = 0; j < m; j++) arr_set(o, k * m + j, arr_get(a, j));
        value_release(tmp[k]);
    }
    return out;
}

bool collect_finish(Interp *I, Collect *c, Value red, Value *result)
{
    (void)red;
    if (!c->typed) {                                   /* some result was not a plain number */
        Value *tmp = c->tmp;
        c->tmp = nullptr; c->done = 0;
        *result = c->saw_arr ? collect_rows(c, tmp) : pack_array(tmp, c->nn, c->rows, c->cols);
        free(tmp);
        return false;
    }
    EltType elt = c->floats ? ELT_FLOAT : ELT_INT;     /* the numbers were written as doubles */
    if (c->small_fn) {
        /* sum or prod reads the numbers where they are, through an array
         * header that lives as long as this call does */
        ArrObj view = { .obj = { .kind = VAL_ARRAY, .rc = 1 }, .elt = elt, .rows = c->rows, .cols = c->cols,
                        .data = c->nn ? c->small : nullptr };
        Value v = { .kind = VAL_ARRAY, .as.obj = &view.obj };
        *result = c->small_fn(I, &v, 1);
        return true;
    }
    as_arr(c->out)->elt = elt;
    *result = c->out;
    c->out = val_null();
    return false;
}

void collect_abort(Collect *c)
{
    if (!c->typed) {
        for (size_t k = 0; k < c->done; k++) value_release(c->tmp[k]);
        free(c->tmp);
        c->tmp = nullptr; c->done = 0;
    }
    value_release(c->out);
    c->out = val_null();
}

/* ---- map: f over the elements, all the calls in one run of the VM
 * (vm_call_each, nrt.h), the results in a Collect ---- */
static bool map_next(Interp *I, VMEach *e, Value *args) { (void)I; return collect_next(e->ctx, &args[0]); }
static void map_take(Interp *I, VMEach *e, Value mapped) { collect_take(I, e->ctx, &mapped); }

/* The calls, guarded: on an error what the run holds is released and the
 * error goes on. Kept apart from its callers so that the function which
 * calls setjmp has no locals of its own to carry across the jump -- all it
 * needs is behind the pointers (GCC reports locals of a setjmp function as
 * "might be clobbered", and with -Werror that is a failed build). */
static void map_calls(Interp *I, Value f, Collect *c, const Value *held)
{
    VMEach each = { .argc = 1, .next = map_next, .take = map_take, .ctx = c };
    jmp_buf saved;
    memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        if (held) value_release(*held);
        collect_abort(c);
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        longjmp(I->jmp, 1);
    }
    vm_call_each(I, f, &each);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
}

static Value bi_map(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Collect c;
    Value arr;
    collect_begin_array(I, &c, val_null(), nullptr, args[1]);
    map_calls(I, args[0], &c, nullptr);
    collect_finish(I, &c, val_null(), &arr);
    return arr;
}

/* ---- pmap (0.1.83, design entry 41.8): map, in worker processes ----------
 * pmap(f, xs[, workers]) is map(f, xs) with the calls shared among worker
 * processes. fork() gives each worker the whole session as it stands (the
 * function, everything it captured, every global and package) for nothing:
 * nothing is sent to a worker, and only results come back, through a pipe.
 * They are put together by map's own Collect, so what pmap accepts and what
 * it makes of it are map's, to the word.
 *
 * Each call draws from a stream of its own, seeded from one draw of the
 * session's generator and the element's position: the answer does not
 * depend on how many workers there are, nor on whether there are any.
 *
 * Where there are no processes to fork (the browser), and inside a worker,
 * the calls are made here, one after another, each still on its own stream:
 * the same numbers, in sequence.
 *
 * The frame a worker writes for element k:
 *     uint64 k | uint8 tag | uint64 length | payload
 *     tag 0  the call raised: the message
 *     tag 1  a number, Bool, date or null: the Value itself (it holds no pointer)
 *     tag 2  a String: its bytes
 *     tag 3  an array without strings: elt, rows, cols, then the data
 *     tag 4  an array of strings: elt, rows, cols, then (uint32 length, bytes) each
 *     tag 5  something an array cannot hold: its kind, for the refusal
 *     tag 6  what the call printed (sent before its result or its raise)
 * What a call prints is caught in the worker and written here, in the order
 * of the elements: pmap prints what map prints, where map prints it -- into
 * the pager or an embedder's buffer too, which a worker's own stdout is not.
 * The two ends are one program image, so the bytes need no format. */
#define PMAP_STREAM(base, k) ((base) + 0x9E3779B97F4A7C15ULL * (uint64_t)(k))    /* k from 1 */
typedef struct { bool in_call; uint64_t rng[4]; } PmapSeq;

/* The calls, here and in sequence. A raise from a call is reported with its
 * element; one from Collect (a result that cannot share the array) is
 * already in map's words and goes on as it is. The function that calls
 * setjmp keeps nothing of its own across the jump (see map_calls). */
static void pmap_seq_loop(Interp *I, Value f, Collect *c, uint64_t base, PmapSeq *st)
{
    Value arg;
    while (collect_next(c, &arg)) {
        rng_seed(I, PMAP_STREAM(base, c->at));
        st->in_call = true;
        Value r = call_value(I, f, &arg, 1);
        st->in_call = false;
        collect_take(I, c, &r);
    }
}
static void pmap_seq(Interp *I, Value f, Collect *c, uint64_t base, PmapSeq *st)
{
    jmp_buf saved;
    memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        memcpy(I->rng_s, st->rng, sizeof st->rng);
        size_t at = c->at;
        collect_abort(c);
        if (!st->in_call || !strncmp(I->err, "interrupted", 11)) longjmp(I->jmp, 1);
        char msg[600];
        const char *nl = strchr(I->err, '\n');
        snprintf(msg, sizeof msg, "%.*s", (int)(nl ? nl - I->err : (ptrdiff_t)strlen(I->err)), I->err);
        I->had_error = false; I->err[0] = '\0';
        runtime_error(I, "pmap: element %zu: %s", at, msg);
    }
    pmap_seq_loop(I, f, c, base, st);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    memcpy(I->rng_s, st->rng, sizeof st->rng);
}

#ifndef __EMSCRIPTEN__
#include <poll.h>
#include <signal.h>
#include <fcntl.h>
#ifdef COZY_OPENBLAS
extern void openblas_set_num_threads(int);
#endif

typedef struct { uint8_t *d; size_t len, cap, at; } PBuf;
static void pbuf_put(PBuf *b, const void *p, size_t n)
{
    if (b->len + n > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 4096;
        while (nc < b->len + n) nc *= 2;
        b->d = realloc(b->d, nc);
        if (!b->d) abort();
        b->cap = nc;
    }
    if (n) memcpy(b->d + b->len, p, n);
    b->len += n;
}
static void pbuf_head(PBuf *b, uint64_t k, uint8_t tag, uint64_t len)
{
    pbuf_put(b, &k, sizeof k); pbuf_put(b, &tag, 1); pbuf_put(b, &len, sizeof len);
}
static bool write_all(int fd, const uint8_t *p, size_t n)
{
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0) { if (errno == EINTR) continue; return false; }
        p += w; n -= (size_t)w;
    }
    return true;
}
static bool g_pmap_worker;                /* true in a worker: its own pmaps run in sequence */
static size_t g_pmap_k;                   /* the element a worker is on, for its report of a raise */
static int g_pmap_fd;
static FILE *g_pmap_ms; static char *g_pmap_obuf; static size_t g_pmap_osz;   /* what its call is printing */

/* a worker: end the capture of the call's output and send it */
static void pmap_send_output(void)
{
    if (!g_pmap_ms) return;
    value_set_out(nullptr);
    fclose(g_pmap_ms); g_pmap_ms = nullptr;
    if (g_pmap_osz) {
        PBuf o = { 0 };
        pbuf_head(&o, g_pmap_k, 6, g_pmap_osz); pbuf_put(&o, g_pmap_obuf, g_pmap_osz);
        if (!write_all(g_pmap_fd, o.d, o.len)) _exit(1);
        free(o.d);
    }
    free(g_pmap_obuf); g_pmap_obuf = nullptr; g_pmap_osz = 0;
}

/* one result, as a frame */
static void pmap_frame(PBuf *b, uint64_t k, Value r)
{
    if (r.kind == VAL_STRING) { pbuf_head(b, k, 2, as_str(r)->len); pbuf_put(b, as_str(r)->data, as_str(r)->len); }
    else if (is_array(r)) {
        const ArrObj *a = as_arr(r);
        size_t cells = (size_t)a->rows * a->cols;
        uint32_t hdr[3] = { (uint32_t)a->elt, a->rows, a->cols };
        if (a->elt != ELT_STRING) {
            size_t bytes = cells * elt_size(a->elt);
            pbuf_head(b, k, 3, sizeof hdr + bytes);
            pbuf_put(b, hdr, sizeof hdr); pbuf_put(b, a->data, bytes);
        } else {
            uint64_t len = sizeof hdr;
            for (size_t j = 0; j < cells; j++) len += 4 + as_str(arr_get(a, j))->len;
            pbuf_head(b, k, 4, len);
            pbuf_put(b, hdr, sizeof hdr);
            for (size_t j = 0; j < cells; j++) {
                const StrObj *s = as_str(arr_get(a, j));
                pbuf_put(b, &s->len, 4); pbuf_put(b, s->data, s->len);
            }
        }
    }
    else if (is_num(r) || r.kind == VAL_BOOL || r.kind == VAL_DATE || r.kind == VAL_NULL) {
        pbuf_head(b, k, 1, sizeof r); pbuf_put(b, &r, sizeof r);
    }
    else { uint32_t kind = (uint32_t)r.kind; pbuf_head(b, k, 5, sizeof kind); pbuf_put(b, &kind, sizeof kind); }
}
/* A worker: elements w, w + W, w + 2W, ... It ends at the first call that
 * raises, having said which and why. Never returns. */
[[noreturn]] static void pmap_work(Interp *I, Value f, const ArrObj *xs, size_t W, size_t w, uint64_t base)
{
    size_t n = (size_t)xs->rows * xs->cols;
    PBuf b = { 0 };
    for (size_t k = w; k < n; k += W) {
        g_pmap_k = k;
        rng_seed(I, PMAP_STREAM(base, k + 1));
        Value arg = arr_get(xs, k);
        g_pmap_ms = open_memstream(&g_pmap_obuf, &g_pmap_osz);
        if (g_pmap_ms) value_set_out(g_pmap_ms);
        Value r = call_value(I, f, &arg, 1);
        pmap_send_output();
        b.len = 0;
        pmap_frame(&b, k, r);
        value_release(r);
        if (!write_all(g_pmap_fd, b.d, b.len)) _exit(1);
    }
    fflush(stdout); fflush(stderr);
    _exit(0);
}
[[noreturn]] static void pmap_worker(Interp *I, Value f, const ArrObj *xs, size_t W, size_t w, uint64_t base)
{
    if (setjmp(I->jmp)) {
        pmap_send_output();
        PBuf e = { 0 };
        const char *nl = strchr(I->err, '\n');
        size_t ml = nl ? (size_t)(nl - I->err) : strlen(I->err);
        pbuf_head(&e, g_pmap_k, 0, ml); pbuf_put(&e, I->err, ml);
        write_all(g_pmap_fd, e.d, e.len);
        fflush(stdout); fflush(stderr);
        _exit(0);
    }
    pmap_work(I, f, xs, W, w, base);
}

/* What the parent keeps of the run. */
typedef struct {
    size_t n; int W, started;
    pid_t *pids; int *fds; PBuf *acc; bool *alive;
    size_t *next;                          /* per worker: the element it has not yet answered for */
    Value *res; uint8_t *have;             /* per element: 0 nothing, 1 a value, 2 a kind an array cannot hold */
    uint32_t *badkind;
    char **otext; size_t *olen;            /* per element: what its call printed */
    size_t err_k; char err_msg[600];       /* the first element (in order) whose call raised */
    Collect *c;                            /* where the results go, in order, as they become complete in order */
    size_t taken;                          /* how many it has (those are its own now) */
    bool at_err;                           /* every element before err_k was taken: the raise is the answer */
    bool refused;                          /* Collect refused a result: its error is in I->err, to be raised again */
    bool interrupted; int died;            /* a worker ended by a signal that was not ours */
    bool lost;                             /* a worker ended with its share unfinished and no raise to show for it */
    int failed_errno;
} PmapRun;

static void pmap_run_free(PmapRun *R)
{
    for (size_t k = R->taken; k < R->n; k++) if (R->have[k] == 1) value_release(R->res[k]);
    for (int j = 0; j < R->started; j++) free(R->acc[j].d);
    for (size_t k = 0; k < R->n; k++) free(R->otext[k]);
    free(R->pids); free(R->fds); free(R->acc); free(R->alive); free(R->next);
    free(R->res); free(R->have); free(R->badkind); free(R->otext); free(R->olen);
}
/* the complete frames in a worker's buffer */
static void pmap_parse(PmapRun *R, int j)
{
    PBuf *b = &R->acc[j];
    while (b->len - b->at >= 17) {
        uint64_t k, len; uint8_t tag;
        memcpy(&k, b->d + b->at, 8); tag = b->d[b->at + 8]; memcpy(&len, b->d + b->at + 9, 8);
        if (len > b->len - b->at - 17) return;                 /* the rest has not come yet */
        const uint8_t *pl = b->d + b->at + 17;
        b->at += 17 + len;
        if (k >= R->n || R->have[k]) continue;
        if (tag == 6) {
            if (!R->otext[k] && len) { R->otext[k] = malloc(len); if (!R->otext[k]) abort(); memcpy(R->otext[k], pl, len); R->olen[k] = len; }
            continue;
        }
        R->next[j] = k + (size_t)R->W;
        if (tag == 0) {
            if (k < R->err_k) { R->err_k = k; snprintf(R->err_msg, sizeof R->err_msg, "%.*s", (int)(len < 590 ? len : 590), (const char *)pl); }
            R->next[j] = R->n;                                  /* it has stopped */
        }
        else if (tag == 1 && len == sizeof(Value)) { memcpy(&R->res[k], pl, sizeof(Value)); R->have[k] = 1; }
        else if (tag == 2) { R->res[k] = val_string((const char *)pl, (uint32_t)len); R->have[k] = 1; }
        else if ((tag == 3 || tag == 4) && len >= 12) {
            uint32_t hdr[3]; memcpy(hdr, pl, sizeof hdr);
            R->res[k] = val_array((EltType)hdr[0], hdr[1], hdr[2]);
            ArrObj *a = as_arr(R->res[k]);
            size_t cells = (size_t)hdr[1] * hdr[2];
            if (tag == 3) { if (len > 12) memcpy(a->data, pl + 12, len - 12); }
            else {
                const uint8_t *p = pl + 12;
                for (size_t c = 0; c < cells; c++) {
                    uint32_t sl; memcpy(&sl, p, 4);
                    Value s = val_string((const char *)p + 4, sl);
                    arr_set(a, c, s); value_release(s);
                    p += 4 + sl;
                }
            }
            R->have[k] = 1;
        }
        else if (tag == 5 && len == 4) { memcpy(&R->badkind[k], pl, 4); R->have[k] = 2; }
    }
}
/* As far as the elements are complete in order: write what each call
 * printed, then give its result to the Collect -- the order in which map
 * does the two, so that what is seen before a refusal or a raise is what
 * map would have shown. A refusal (a result that cannot share the array)
 * is caught here, since there are workers to see out first; the caller
 * raises it again. */
static void pmap_advance_loop(Interp *I, PmapRun *R)
{
    Collect *c = R->c;
    Value arg;
    while (R->taken < R->n && (R->have[R->taken] || R->taken == R->err_k)) {
        size_t k = R->taken;
        if (R->otext[k]) { fwrite(R->otext[k], 1, R->olen[k], vout()); fflush(vout()); free(R->otext[k]); R->otext[k] = nullptr; }
        if (k == R->err_k) { R->at_err = true; return; }
        collect_next(c, &arg);
        if (R->have[k] == 2) collect_refuse(I, c, (ValueKind)R->badkind[k]);
        R->taken = k + 1;                              /* (it is the Collect's from here, raise or not) */
        collect_take(I, c, &R->res[k]);
    }
}
static void pmap_advance(Interp *I, PmapRun *R)
{
    if (R->refused || R->at_err) return;
    jmp_buf saved;
    memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        R->refused = true;
        collect_abort(R->c);
        return;
    }
    pmap_advance_loop(I, R);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
}
/* Start the workers, gather what they send, and see them all out. Raises
 * nothing: what went wrong is left in R for the caller to say. */
static void pmap_gather(Interp *I, Value f, const ArrObj *xs, uint64_t base, PmapRun *R, sigset_t *oldp)
{
    /* Ctrl-C: the workers take it and die; here it waits until they are
     * gathered up, and so finds nothing half-built */
    sigset_t block, old, pend;
    sigemptyset(&block); sigaddset(&block, SIGINT);
    sigprocmask(SIG_BLOCK, &block, &old);
    *oldp = old;                                       /* restored by the caller, when the house is clean */
    fflush(nullptr);
    for (int w = 0; w < R->W; w++) {
        int p[2];
        if (pipe(p) != 0) { R->failed_errno = errno; break; }
        pid_t pid = fork();
        if (pid < 0) { R->failed_errno = errno; close(p[0]); close(p[1]); break; }
        if (pid == 0) {
            struct sigaction sa;
            if (sigaction(SIGINT, nullptr, &sa) == 0 && sa.sa_handler != SIG_IGN) signal(SIGINT, SIG_DFL);
            sigprocmask(SIG_SETMASK, &old, nullptr);
            close(p[0]);
            for (int j = 0; j < R->started; j++) close(R->fds[j]);
            fcntl(p[1], F_SETFD, FD_CLOEXEC);          /* its results are its own: not for the commands it runs */
#ifdef COZY_OPENBLAS
            openblas_set_num_threads(1);               /* the workers are the threads */
#endif
            g_pmap_worker = true; g_pmap_fd = p[1];
            pmap_worker(I, f, xs, (size_t)R->W, (size_t)w, base);
        }
        close(p[1]);
        R->fds[R->started] = p[0]; R->pids[R->started] = pid; R->alive[R->started] = true;
        R->next[R->started] = (size_t)w;
        R->started++;
    }
    struct pollfd *pf = malloc((size_t)(R->started ? R->started : 1) * sizeof *pf);
    bool *ours = calloc((size_t)(R->started ? R->started : 1), 1);          /* workers this end stopped */
    if (!pf || !ours) abort();
    int open_fds = R->started;
    for (int j = 0; j < R->started; j++) { pf[j].fd = R->fds[j]; pf[j].events = POLLIN; }
    static uint8_t chunk[65536];
    bool stop_all = R->failed_errno != 0;
    while (open_fds > 0) {
        if (!stop_all && sigpending(&pend) == 0 && sigismember(&pend, SIGINT)) { R->interrupted = true; stop_all = true; }
        if (!stop_all && cozy_break_pending()) { atomic_store(&cozy_break, 0); R->interrupted = true; stop_all = true; }   /* a host's Break */
        if (R->refused) stop_all = true;
        for (int j = 0; j < R->started; j++)            /* past the first raise there is nothing to wait for */
            if (R->alive[j] && !ours[j] && (stop_all || (R->err_k < R->n && R->next[j] > R->err_k))) {
                kill(R->pids[j], SIGKILL); ours[j] = true;
                /* and its pipe is not read to the end: something it started (a system() command) may still hold it open */
                close(pf[j].fd); pf[j].fd = -1; R->alive[j] = false; open_fds--;
            }
        if (open_fds == 0) break;
        int got_any = poll(pf, (nfds_t)R->started, 100);
        if (got_any < 0) { if (errno == EINTR) continue; break; }
        for (int j = 0; j < R->started; j++) {
            if (pf[j].fd < 0 || !(pf[j].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            ssize_t got = read(pf[j].fd, chunk, sizeof chunk);
            if (got > 0) { pbuf_put(&R->acc[j], chunk, (size_t)got); pmap_parse(R, j); pmap_advance(I, R); }
            else if (got == 0 || errno != EINTR) {
                close(pf[j].fd); pf[j].fd = -1; R->alive[j] = false; open_fds--;
                if (R->next[j] < R->n && !ours[j]) { R->lost = true; stop_all = true; }    /* it died: no use waiting for the rest */
            }
        }
    }
    for (int j = 0; j < R->started; j++) {
        if (pf[j].fd >= 0) close(pf[j].fd);
        int st = 0;
        while (waitpid(R->pids[j], &st, 0) < 0 && errno == EINTR) { }
        if (ours[j]) continue;
        if (WIFSIGNALED(st)) { if (WTERMSIG(st) == SIGINT) R->interrupted = true; else R->died = WTERMSIG(st); }
        else if (WIFEXITED(st) && WEXITSTATUS(st) != 0 && !R->died) R->died = -1;
    }
    free(pf); free(ours);
    if (sigpending(&pend) == 0 && sigismember(&pend, SIGINT)) R->interrupted = true;
}
#endif

static Value bi_pmap(Interp *I, Value *args, uint32_t nargs)
{
    Value f = args[0];
    if (f.kind != VAL_CLOSURE && f.kind != VAL_BUILTIN)
        runtime_error(I, "pmap: the first argument is a function of one element, got %s", type_name(f.kind));
    if (!is_array(args[1])) runtime_error(I, "pmap: the second argument must be an Array, got %s", type_name(args[1].kind));
    const ArrObj *xs = as_arr(args[1]);
    size_t n = (size_t)xs->rows * xs->cols;
    int64_t W = 0;
    if (nargs == 3) {
        if (args[2].kind != VAL_INT) runtime_error(I, "pmap: the number of workers must be an Int%s", int_hint(args[2].kind));
        W = args[2].as.i;
        if (W < 1 || W > 256) runtime_error(I, "pmap: the number of workers must be from 1 to 256, got %lld", (long long)W);
    }
    if (g_tape) runtime_error(I, "reverse mode: pmap's workers would record on tapes of their own");
    Collect c;
    Value out;
    collect_begin_array(I, &c, val_null(), nullptr, args[1]);
    c.who = "pmap";
    uint64_t base = rng_next_u64(I);                   /* one draw; every element's stream comes from it */
#ifndef __EMSCRIPTEN__
    if (!g_pmap_worker && n > 0) {
        if (!W) { long cores = sysconf(_SC_NPROCESSORS_ONLN); W = cores > 0 ? cores : 1; if (W > 256) W = 256; }
        if ((size_t)W > n) W = (int64_t)n;
        PmapRun R = { .n = n, .W = (int)W, .err_k = n, .c = &c };
        R.pids = malloc((size_t)W * sizeof *R.pids); R.fds = malloc((size_t)W * sizeof *R.fds);
        R.acc = calloc((size_t)W, sizeof *R.acc);    R.alive = calloc((size_t)W, sizeof *R.alive);
        R.next = calloc((size_t)W, sizeof *R.next);
        R.res = calloc(n, sizeof *R.res); R.have = calloc(n, 1); R.badkind = calloc(n, sizeof *R.badkind);
        R.otext = calloc(n, sizeof *R.otext); R.olen = calloc(n, sizeof *R.olen);
        if (!R.pids || !R.fds || !R.acc || !R.alive || !R.next || !R.res || !R.have || !R.badkind || !R.otext || !R.olen) abort();
        sigset_t old;
        pmap_gather(I, f, xs, base, &R, &old);
        /* What to say, in the order map would have met it: a refusal or a
         * raise is of the first element that has one; a worker that died
         * left no element to name. */
        char why[700] = "";
        bool done = R.taken == n && !R.refused;
        if (R.interrupted) snprintf(why, sizeof why, "interrupted");
        else if (R.refused || done) { }
        else if (R.failed_errno) snprintf(why, sizeof why, "pmap: could not start a worker process (%s)", strerror(R.failed_errno));
        else if (R.at_err) snprintf(why, sizeof why, "pmap: element %zu: %s", R.err_k + 1, R.err_msg);
        else if (R.died > 0) snprintf(why, sizeof why, "pmap: a worker process was killed (signal %d) before it finished", R.died);
        else snprintf(why, sizeof why, "pmap: a worker process ended without finishing its share");
        bool refused = R.refused && !R.interrupted;
        if (!R.refused && !done) collect_abort(&c);     /* (a refusal has aborted it already) */
        if (R.refused && R.interrupted) { I->had_error = false; I->err[0] = '\0'; }
        pmap_run_free(&R);
        sigprocmask(SIG_SETMASK, &old, nullptr);       /* a Ctrl-C that came meanwhile is delivered here, with nothing held */
        if (refused) longjmp(I->jmp, 1);               /* Collect's own words, as it raised them */
        if (why[0]) runtime_error(I, "%s", why);
        collect_finish(I, &c, val_null(), &out);
        return out;
    }
#else
    (void)W;
#endif
    PmapSeq st = { .in_call = false };
    memcpy(st.rng, I->rng_s, sizeof st.rng);
    pmap_seq(I, f, &c, base, &st);
    collect_finish(I, &c, val_null(), &out);
    return out;
}

/* Call fn(I, &arg, 1), or callee(arg); release `arg` whichever way that ends. */
static Value call_and_release(Interp *I, BuiltinFn fn, Value callee, Value arg)
{
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        value_release(arg);
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        longjmp(I->jmp, 1);
    }
    Value r = fn ? fn(I, &arg, 1) : call_value(I, callee, &arg, 1);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    value_release(arg);
    return r;
}

/* (x ~> f) |> r as one call: what the compiler emits for that shape when it
 * cannot run f's body inline (0.1.43; see compile.c for when it can, 0.1.44).
 *   args: r, f, x                   the source is an array
 *         r, f, start, step, stop   the source was written as a range
 * The definition is r(map(f, x)), and that is what is computed: the results
 * are collected by map's own run, and r is called on them. What is left out
 * is what nothing reads: an Int range is counted through and not made into
 * an array. (The numbers of a short sum or prod are kept off the heap only
 * when the body runs inline, where the VM has a buffer to lend.)
 *
 * A pass that reduced as it went, with no record of the results, was built
 * and measured first (0.1.43). It was slower for Int results (54 against 47
 * ms per million): folding element by element costs more than a tight
 * reduction afterwards, and the numbers had to be kept anyway, because a
 * result of another kind arriving late must be able to hand the whole array
 * to the general path. So nothing about the arithmetic is new: sum and prod
 * add and multiply exactly the numbers map would have put in its array.
 *
 * Errors come in the order they did: the range's, then the function's as
 * the elements are reached, then the reducer's. */
static Value bi_map_reduce(Interp *I, Value *args, uint32_t n)
{
    Value red = args[0], f = args[1];
    Collect c;
    Value held = val_null();                           /* a source array made here */
    if (n == 5 && args[2].kind == VAL_INT && args[3].kind == VAL_INT && args[4].kind == VAL_INT)
        collect_begin_range(I, &c, red, nullptr, args[2].as.i, args[3].as.i, args[4].as.i);
    else if (n == 5) {
        held = make_range(I, args[2], args[4], args[3]);
        collect_begin_array(I, &c, red, nullptr, held);    /* (a range is an array: cannot raise) */
    } else
        collect_begin_array(I, &c, red, nullptr, args[2]);
    map_calls(I, f, &c, &held);
    value_release(held);
    Value r;
    if (collect_finish(I, &c, red, &r)) return r;
    return call_and_release(I, nullptr, red, r);
}

static Value abs_scalar(Interp *I, Value v)
{
    switch (v.kind) {
    case VAL_INT:     return v.as.i == INT64_MIN ? val_float(0x1p63) : val_int(v.as.i < 0 ? -v.as.i : v.as.i);
    case VAL_FLOAT:   return val_float(fabs(v.as.f));
    case VAL_COMPLEX: return val_float(hypot(v.as.z.re, v.as.z.im));
    case VAL_DUAL: {  /* d|x| = sign(x), one-sided at the kink; sign(0) = 0 */
        double x = v.as.d.v, s = (x > 0) - (x < 0);
        return val_dual(fabs(x), v.as.d.e * s);
    }
    case VAL_HDUAL: {
        double x = v.as.h.v, s = (x > 0) - (x < 0);
        HDual r = hd_chain(v.as.h, fabs(x), s, 0.0);
        return val_hdual(r.v, r.e1, r.e2, r.e12);
    }
    default:          runtime_error(I, "abs: expected a number, got %s", type_name(v.kind));
    }
}

static Value sqrt_scalar(Interp *I, Value v)
{
    if (v.kind == VAL_DUAL) {
        double x = v.as.d.v, dx = v.as.d.e;
        if (x < 0.0)
            runtime_error(I, "sqrt: dual input is negative (the result would be complex, "
                             "and dual and complex do not mix)");
        double r = sqrt(x);
        return val_dual(r, dx / (2.0 * r));   /* natural formula: inf at the origin */
    }
    if (v.kind == VAL_HDUAL) {
        double x = v.as.h.v;
        if (x < 0.0)
            runtime_error(I, "sqrt: dual input is negative (the result would be complex, "
                             "and dual and complex do not mix)");
        double r0 = sqrt(x);
        HDual r = hd_chain(v.as.h, r0, 0.5 / r0, -0.25 / (r0 * x));
        return val_hdual(r.v, r.e1, r.e2, r.e12);
    }
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT) {
        double d = as_double(v);
        if (!(d < 0)) return val_float(sqrt(d));  /* NaN stays a real NaN (missing data, entry 15) */
        return val_complex(0.0, sqrt(-d));        /* tower: sqrt of a negative real is complex */
    }
    if (v.kind == VAL_COMPLEX) {
        double x = v.as.z.re, y = v.as.z.im, m = hypot(x, y);
        double re = sqrt((m + x) / 2.0);
        double im = sqrt((m - x) / 2.0);
        if (y < 0) im = -im;
        return val_complex(re, im);
    }
    runtime_error(I, "sqrt: expected a number, got %s", type_name(v.kind));
}

static bool rk_abs(const double *in, double *o, size_t n)
{
    for (size_t k = 0; k < n; k++) o[k] = fabs(in[k]);
    return true;
}
static bool rk_sqrt(const double *in, double *o, size_t n)
{
    for (size_t k = 0; k < n; k++) {
        if (in[k] < 0) return false;                  /* the tower: complex, by the general path */
        o[k] = sqrt(in[k]);
    }
    return true;
}
static bool dk_abs(Interp *I, const Dual *in, Dual *o, size_t n)
{
    (void)I;
    for (size_t k = 0; k < n; k++) { double x = in[k].v, s = (x > 0) - (x < 0); o[k] = (Dual){ fabs(x), in[k].e * s }; }
    return true;
}
static bool hk_abs(Interp *I, const HDual *in, HDual *o, size_t n)
{
    (void)I;
    for (size_t k = 0; k < n; k++) { double x = in[k].v, s = (x > 0) - (x < 0); o[k] = hd_chain(in[k], fabs(x), s, 0.0); }
    return true;
}
static bool dk_sqrt(Interp *I, const Dual *in, Dual *o, size_t n)
{
    (void)I;
    for (size_t k = 0; k < n; k++) {
        double x = in[k].v;
        if (x < 0.0) return false;                    /* the general path raises, naming it */
        double r = sqrt(x);
        o[k] = (Dual){ r, in[k].e / (2.0 * r) };
    }
    return true;
}
static bool hk_sqrt(Interp *I, const HDual *in, HDual *o, size_t n)
{
    (void)I;
    for (size_t k = 0; k < n; k++) {
        double x = in[k].v;
        if (x < 0.0) return false;
        double r0 = sqrt(x);
        o[k] = hd_chain(in[k], r0, 0.5 / r0, -0.25 / (r0 * x));
    }
    return true;
}
static Value bi_abs(Interp *I, Value *args, uint32_t n)  { (void)n; return map_real(I, args[0], abs_scalar, rk_abs, false, dk_abs, hk_abs); }
static Value bi_sqrt(Interp *I, Value *args, uint32_t n) { (void)n; return map_real(I, args[0], sqrt_scalar, rk_sqrt, true, dk_sqrt, hk_sqrt); }

static Value fill_array(Interp *I, Value *args, double fill)
{
    if (args[0].kind != VAL_INT || args[1].kind != VAL_INT)
        runtime_error(I, "dimensions must be Int%s",
                      int_hint(args[0].kind != VAL_INT ? args[0].kind : args[1].kind));
    int64_t r = args[0].as.i, c = args[1].as.i;
    if (r < 0 || c < 0) runtime_error(I, "dimensions must be non-negative");
    if (r > DIM_MAX || c > DIM_MAX) runtime_error(I, "dimension too large (limit %lld)", (long long)DIM_MAX);
    check_cells(I, r, c, "zeros/ones");
    Value out = val_array(ELT_FLOAT, (uint32_t)r, (uint32_t)c);
    size_t nn = (size_t)r * c;
    for (size_t k = 0; k < nn; k++) ((double *)as_arr(out)->data)[k] = fill;
    return out;
}

static Value bi_zeros(Interp *I, Value *args, uint32_t n) { (void)n; return fill_array(I, args, 0.0); }
static Value bi_ones(Interp *I, Value *args, uint32_t n)  { (void)n; return fill_array(I, args, 1.0); }

static Value bi_any(Interp *I, Value *args, uint32_t n)
{
    Value a = args[0];
    if (n == 2) {
        if (!is_array(a)) runtime_error(I, "any: the dim form needs an array");
        return reduce_dim(I, as_arr(a), dim_arg(I, args[1], "any"), val_bool(false), fold_any);
    }
    if (a.kind == VAL_BOOL) return val_bool(a.as.b);
    if (is_array(a) && as_arr(a)->elt == ELT_BOOL) {
        ArrObj *x = as_arr(a); size_t t = (size_t)x->rows * x->cols;
        for (size_t k = 0; k < t; k++) if (((unsigned char *)x->data)[k]) return val_bool(true);
        return val_bool(false);
    }
    runtime_error(I, "any: expected a Bool or logical array, got %s", type_name(a.kind));
}

static Value bi_all(Interp *I, Value *args, uint32_t n)
{
    Value a = args[0];
    if (n == 2) {
        if (!is_array(a)) runtime_error(I, "all: the dim form needs an array");
        return reduce_dim(I, as_arr(a), dim_arg(I, args[1], "all"), val_bool(true), fold_all);
    }
    if (a.kind == VAL_BOOL) return val_bool(a.as.b);
    if (is_array(a) && as_arr(a)->elt == ELT_BOOL) {
        ArrObj *x = as_arr(a); size_t t = (size_t)x->rows * x->cols;
        for (size_t k = 0; k < t; k++) if (!((unsigned char *)x->data)[k]) return val_bool(false);
        return val_bool(true);
    }
    runtime_error(I, "all: expected a Bool or logical array, got %s", type_name(a.kind));
}

typedef struct { const char *name, *sig, *desc, *cat, *ex; } BuiltinDoc;

static const BuiltinDoc builtin_docs[] = {
    /* core ------------------------------------------------------------ */
    #include "doc_table.inc"   /* GENERATED from doc/builtins.tsv */
    };
static const size_t n_builtin_docs = sizeof builtin_docs / sizeof *builtin_docs;

static const BuiltinDoc *builtin_info(const char *name)
{
    for (size_t i = 0; i < n_builtin_docs; i++)
        if (strcmp(builtin_docs[i].name, name) == 0) return &builtin_docs[i];
    return nullptr;
}

static Value bi_format(Interp *I, Value *args, uint32_t n)
{
    if (n == 0) { fprintf(vout(), "format: %s\n", value_format_desc()); return val_null(); }
    Value a = args[0];
    if (a.kind == VAL_STRING) {
        StrObj *s = as_str(a);
        char name[32];
        if (s->len >= sizeof name)
            runtime_error(I, "format: unknown mode");
        memcpy(name, s->data, s->len); name[s->len] = '\0';
        if (n == 2) {
            /* format("fixed"|"sci"|"auto", digits): the systematic form */
            if (args[1].kind != VAL_INT)
                runtime_error(I, "format: digits must be an integer");
            int64_t d = args[1].as.i;
            if (d < 0 || d > 17) runtime_error(I, "format: digits must be 0..17");
            NumFmtStyle st;
            if      (strcmp(name, "fixed") == 0) st = NFMT_F;
            else if (strcmp(name, "sci") == 0 || strcmp(name, "scientific") == 0) st = NFMT_E;
            else if (strcmp(name, "auto") == 0 || strcmp(name, "sig") == 0) st = NFMT_G;
            else runtime_error(I, "format: two-argument form takes \"fixed\", \"sci\", or \"auto\"");
            value_format_set(st, (int)d);
            return val_null();
        }
        if (!value_format_by_name(name))
            runtime_error(I, "format: unknown mode (try fixed/sci/auto with digits; or short, long, short f, long f, short e, long e, default)");
    } else if (a.kind == VAL_INT) {
        if (n == 2) runtime_error(I, "format: mode comes first — format(\"fixed\", 2)");
        if (a.as.i < 1 || a.as.i > 17) runtime_error(I, "format: digit count must be 1..17");
        value_format_set(NFMT_G, (int)a.as.i);
    } else {
        runtime_error(I, "format: expected a mode string or a digit count, got %s", type_name(a.kind));
    }
    return val_null();
}

static Value bi_dis(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value v = args[0];
    if (v.kind == VAL_BUILTIN) { fprintf(vout(), "<builtin %s: native code, no bytecode>\n", as_blt(v)->name); return val_null(); }
    if (v.kind != VAL_CLOSURE) runtime_error(I, "dis: expected a function, got %s", type_name(v.kind));
    chunk_disassemble(vout(), as_clo(v)->chunk, "fn");
    return val_null();
}

/* ------------------------------------------------------------------ */
/* load("file.cz"): run a file of definitions in the current session   */
/* ------------------------------------------------------------------ */

/* Loaded (arena, source) pairs must outlive the call: identifiers in the
 * globals point into the loaded source text. Session lifetime, freed at
 * exit (atexit) so sanitizer runs stay clean. */
static struct { Arena **arenas; char **srcs; size_t len, cap; } g_loaded;
static int g_load_depth;

static void load_keep_free(void)
{
    for (size_t i = 0; i < g_loaded.len; i++) {
        arena_free(g_loaded.arenas[i]);
        free(g_loaded.srcs[i]);
    }
    free(g_loaded.arenas); free(g_loaded.srcs);
    g_loaded.arenas = nullptr; g_loaded.srcs = nullptr;
    g_loaded.len = g_loaded.cap = 0;
}

static void load_keep_push(Arena *a, char *src)
{
    if (g_loaded.len == 0 && g_loaded.cap == 0) atexit(load_keep_free);
    if (g_loaded.len == g_loaded.cap) {
        g_loaded.cap = g_loaded.cap ? g_loaded.cap * 2 : 8;
        g_loaded.arenas = realloc(g_loaded.arenas, g_loaded.cap * sizeof *g_loaded.arenas);
        g_loaded.srcs   = realloc(g_loaded.srcs,   g_loaded.cap * sizeof *g_loaded.srcs);
        if (!g_loaded.arenas || !g_loaded.srcs) abort();
    }
    g_loaded.arenas[g_loaded.len] = a; g_loaded.srcs[g_loaded.len] = src; g_loaded.len++;
}

Value vm_eval_program(Interp *I, AstNode *block, EnvObj *globals, bool echo);

/* body(f): print the source text of a user-defined function. */
static Value bi_body(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value f = args[0];
    if (f.kind == VAL_BUILTIN)
        runtime_error(I, "body: '%s' is a builtin (see help(%s))",
                      as_blt(f)->name, as_blt(f)->name);
    if (f.kind != VAL_CLOSURE)
        runtime_error(I, "body: expected a function, got %s", type_name(f.kind));
    CloObj *c = as_clo(f);
    if (!c->chunk->src)
        runtime_error(I, "body: no source recorded for this function (a pipe section?)");
    fprintf(vout(), "%.*s\n", (int)c->chunk->srclen, c->chunk->src);
    return val_null();
}

/* ---- ast(f): quotation (design entry 4b) — a closure's body as a
 * symb.cz-style record tree, so symbolic work differentiates what you
 * TYPED. Reparses the retained source (no AST lifetime games); v1 covers
 * the symb expression subset — numbers, variables, + - * / ^ (constant
 * exponents, symb's {op="pow", l, n} shape), unary minus (emitted as
 * mul by -1 for symb compatibility), and single-argument named calls
 * ({op=<name>, l=...}). Everything else gates with a teaching error;
 * the residue trigger is the first non-subset quotation need. */
static Value ast_rec(Interp *I, uint32_t n2, ...);
static Value ast_str(const char *s, uint32_t len)
{
    return val_string(s, len);
}
static Value ast_rec(Interp *I, uint32_t n2, ...)
{
    (void)I;
    va_list ap; va_start(ap, n2);
    Value r = val_record(n2);
    RecObj *rc = as_rec(r);
    rc->owns_keys = true;
    for (uint32_t i = 0; i < n2; i++) {
        const char *k = va_arg(ap, const char *);
        Value v = va_arg(ap, Value);
        rc->keys[i] = strdup(k); rc->keylens[i] = (uint32_t)strlen(k);
        rc->vals[i] = v;                      /* takes the reference */
    }
    va_end(ap);
    return r;
}
static void ast_check(Interp *I, const AstNode *e)
{
    (void)I; (void)e;   /* quotation is total since 0.0.31; kept as the seam
                           for any future node kind that cannot be quoted */
}
static Value ast_quote(Interp *I, const AstNode *e);
static Value ast_list(Interp *I, const char *cntkey, AstList l, uint32_t extra, ...)
{
    /* {<extra pairs...>, <cntkey> = N, a1 = ..., a2 = ...} */
    Value r = val_record(extra + 1 + l.count);
    RecObj *rc = as_rec(r); rc->owns_keys = true;
    uint32_t k = 0;
    va_list ap; va_start(ap, extra);
    for (uint32_t i = 0; i < extra; i++) {
        const char *key = va_arg(ap, const char *); Value v = va_arg(ap, Value);
        rc->keys[k] = strdup(key); rc->keylens[k] = (uint32_t)strlen(key); rc->vals[k] = v; k++;
    }
    va_end(ap);
    rc->keys[k] = strdup(cntkey); rc->keylens[k] = (uint32_t)strlen(cntkey);
    rc->vals[k] = val_int((long long)l.count); k++;
    for (uint32_t i = 0; i < l.count; i++) {
        char kb[16]; snprintf(kb, sizeof kb, "a%u", i + 1);
        rc->keys[k] = strdup(kb); rc->keylens[k] = (uint32_t)strlen(kb);
        rc->vals[k] = ast_quote(I, l.items[i]); k++;
    }
    return r;
}
static const char *ast_binop_name(enum TokenKind op)
{
    switch (op) {
    case TOK_PLUS: return "add";   case TOK_MINUS: return "sub";
    case TOK_STAR: return "mul";   case TOK_SLASH: return "div";
    case TOK_BACKSLASH: return "ldiv";
    case TOK_DOT_STAR: return "emul"; case TOK_DOT_SLASH: return "ediv";
    case TOK_DOT_CARET: return "epow"; case TOK_DOT_BACKSLASH: return "eldiv";
    case TOK_EQ: return "eq"; case TOK_NE: return "ne";
    case TOK_LT: return "lt"; case TOK_LE: return "le";
    case TOK_GT: return "gt"; case TOK_GE: return "ge";
    case TOK_AND: case TOK_AMP: return "and";
    case TOK_OR:  case TOK_PIPE: return "or";
    case TOK_PIPE_GT: return "pipe"; case TOK_TILDE_GT: return "mappipe";
    case TOK_PIPE_GTGT: return "teepipe";
    default: return NULL;
    }
}
static Value ast_quote(Interp *I, const AstNode *e)
{
    switch (e->kind) {
    case AST_INT:
        return ast_rec(I, 2, "op", ast_str("const", 5),
                       "v", val_int(strtoll(e->as.lit.text, NULL, 10)));
    case AST_FLOAT:
        return ast_rec(I, 2, "op", ast_str("const", 5), "v", val_float(strtod(e->as.lit.text, NULL)));
    case AST_IMAG:
        return ast_rec(I, 2, "op", ast_str("const", 5),
                       "v", val_complex(0.0, strtod(e->as.lit.text, NULL)));
    case AST_STRING:
        return ast_rec(I, 2, "op", ast_str("const", 5), "v", ast_str(e->as.lit.text, e->as.lit.len));
    case AST_BOOL:
        return ast_rec(I, 2, "op", ast_str("const", 5), "v", val_bool(e->as.boolean));
    case AST_NULL:
        return ast_rec(I, 2, "op", ast_str("const", 5), "v", val_null());
    case AST_IDENT:
        return ast_rec(I, 2, "op", ast_str("var", 3), "name", ast_str(e->as.lit.text, e->as.lit.len));
    case AST_UNARY:
        if (e->as.unary.op == TOK_MINUS)
            return ast_rec(I, 3, "op", ast_str("mul", 3),
                           "l", ast_rec(I, 2, "op", ast_str("const", 5), "v", val_int(-1)),
                           "r", ast_quote(I, e->as.unary.operand));
        if (e->as.unary.op == TOK_PLUS)
            return ast_quote(I, e->as.unary.operand);
        return ast_rec(I, 2, "op", ast_str(e->as.unary.op == TOK_BANG ? "not" : "bnot", e->as.unary.op == TOK_BANG ? 3 : 4),
                       "l", ast_quote(I, e->as.unary.operand));
    case AST_POSTFIX:
        return ast_rec(I, 2, "op",
                       e->as.unary.op == TOK_CTRANSPOSE ? ast_str("ctrans", 6) : ast_str("trans", 5),
                       "l", ast_quote(I, e->as.unary.operand));
    case AST_BINARY: {
        if (e->as.binary.op == TOK_CARET) {
            const AstNode *r = e->as.binary.rhs;
            if (r->kind == AST_INT || r->kind == AST_FLOAT)   /* symb's shape */
                return ast_rec(I, 3, "op", ast_str("pow", 3),
                               "l", ast_quote(I, e->as.binary.lhs),
                               "n", val_float(r->kind == AST_INT
                                              ? (double)strtoll(r->as.lit.text, NULL, 10)
                                              : strtod(r->as.lit.text, NULL)));
            return ast_rec(I, 3, "op", ast_str("pow", 3),
                           "l", ast_quote(I, e->as.binary.lhs), "r", ast_quote(I, e->as.binary.rhs));
        }
        const char *op = ast_binop_name(e->as.binary.op);
        if (!op) runtime_error(I, "ast: unquotable binary operator");
        return ast_rec(I, 3, "op", ast_str(op, (uint32_t)strlen(op)),
                       "l", ast_quote(I, e->as.binary.lhs), "r", ast_quote(I, e->as.binary.rhs));
    }
    case AST_RANGE:
        if (e->as.range.step)
            return ast_rec(I, 4, "op", ast_str("range", 5), "start", ast_quote(I, e->as.range.start),
                           "step", ast_quote(I, e->as.range.step), "stop", ast_quote(I, e->as.range.stop));
        return ast_rec(I, 3, "op", ast_str("range", 5), "start", ast_quote(I, e->as.range.start),
                       "stop", ast_quote(I, e->as.range.stop));
    case AST_CALL:
        if (e->as.call.callee->kind == AST_IDENT && e->as.call.args.count == 1)
            return ast_rec(I, 2, "op",   /* symb's single-arg shape */
                           ast_str(e->as.call.callee->as.lit.text, e->as.call.callee->as.lit.len),
                           "l", ast_quote(I, e->as.call.args.items[0]));
        return ast_list(I, "argc", e->as.call.args, 2,
                        "op", ast_str("call", 4), "f", ast_quote(I, e->as.call.callee));
    case AST_INDEX:
        return ast_list(I, "argc", e->as.call.args, 2,
                        "op", ast_str("index", 5), "l", ast_quote(I, e->as.call.callee));
    case AST_FIELD:
        return ast_rec(I, 3, "op", ast_str("field", 5), "l", ast_quote(I, e->as.field.target),
                       "name", ast_str(e->as.field.name, e->as.field.namelen));
    case AST_ROW:
        return ast_list(I, "n", e->as.list, 1, "op", ast_str("row", 3));
    case AST_MATRIX:
        return ast_list(I, "n", e->as.list, 1, "op", ast_str("matrix", 6));
    case AST_LAMBDA: {
        uint32_t np = e->as.lambda.params.count;
        Value params = val_array(ELT_STRING, 1, np ? np : 1);
        if (!np) as_arr(params)->cols = 0;
        for (uint32_t i = 0; i < np; i++) {
            Value ps = ast_str(e->as.lambda.params.items[i]->as.lit.text,
                               e->as.lambda.params.items[i]->as.lit.len);
            arr_set(as_arr(params), i, ps); value_release(ps);
        }
        return ast_rec(I, 3, "op", ast_str("fn", 2), "params", params,
                       "body", ast_quote(I, e->as.lambda.body));
    }
    case AST_IF:
        if (e->as.iff.else_e)
            return ast_rec(I, 4, "op", ast_str("if", 2), "cond", ast_quote(I, e->as.iff.cond),
                           "then", ast_quote(I, e->as.iff.then_e), "els", ast_quote(I, e->as.iff.else_e));
        return ast_rec(I, 3, "op", ast_str("if", 2), "cond", ast_quote(I, e->as.iff.cond),
                       "then", ast_quote(I, e->as.iff.then_e));
    case AST_RECORD:
        return ast_list(I, "n", e->as.list, 1, "op", ast_str("record", 6));
    case AST_RECORD_FIELD:
        return ast_rec(I, 3, "op", ast_str("setf", 4),
                       "name", ast_str(e->as.recfield.name, e->as.recfield.namelen),
                       "value", ast_quote(I, e->as.recfield.value));
    case AST_LET:
        if (e->as.let.body)
            return ast_rec(I, 4, "op", ast_str("let", 3), "name", ast_str(e->as.let.name, e->as.let.namelen),
                           "value", ast_quote(I, e->as.let.value), "body", ast_quote(I, e->as.let.body));
        return ast_rec(I, 3, "op", ast_str("let", 3), "name", ast_str(e->as.let.name, e->as.let.namelen),
                       "value", ast_quote(I, e->as.let.value));
    case AST_ASSIGN:
        return ast_rec(I, 3, "op", ast_str("assign", 6),
                       "l", ast_quote(I, e->as.binary.lhs), "r", ast_quote(I, e->as.binary.rhs));
    case AST_BLOCK: case AST_BLOCK_EXPR:
        return ast_list(I, "n", e->as.list, 1, "op", ast_str("block", 5));
    case AST_COLON: return ast_rec(I, 1, "op", ast_str("colon", 5));
    case AST_END:   return ast_rec(I, 1, "op", ast_str("end", 3));
    case AST_BREAK: return ast_rec(I, 1, "op", ast_str("break", 5));
    case AST_CONTINUE: return ast_rec(I, 1, "op", ast_str("continue", 8));
    case AST_RETURN:
        if (e->as.unary.operand)
            return ast_rec(I, 2, "op", ast_str("return", 6), "l", ast_quote(I, e->as.unary.operand));
        return ast_rec(I, 1, "op", ast_str("return", 6));
    case AST_WHILE:
        return ast_rec(I, 3, "op", ast_str("while", 5), "cond", ast_quote(I, e->as.whileloop.cond),
                       "body", ast_quote(I, e->as.whileloop.body));
    case AST_FOR:
        return ast_rec(I, 4, "op", ast_str("for", 3), "var", ast_str(e->as.forloop.var, e->as.forloop.varlen),
                       "iter", ast_quote(I, e->as.forloop.iter), "body", ast_quote(I, e->as.forloop.body));
    default:
        runtime_error(I, "ast: this construct is not quotable yet");
    }
}
static Value bi_ast(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value f = args[0];
    if (f.kind == VAL_BUILTIN)
        runtime_error(I, "ast: '%s' is a builtin — no Cozy body to quote", as_blt(f)->name);
    if (f.kind != VAL_CLOSURE)
        runtime_error(I, "ast: expected a function, got %s", type_name(f.kind));
    CloObj *c = as_clo(f);
    if (!c->chunk->src)
        runtime_error(I, "ast: no source recorded for this function");
    char *src = strndup(c->chunk->src, c->chunk->srclen);
    Arena *a = arena_new();
    Parser p;
    parser_init(&p, src, a);
    AstNode *prog = parser_parse(&p);
    if (p.had_error) { arena_free(a); free(src); runtime_error(I, "ast: reparse failed"); }
    /* the program is one statement: the lambda */
    AstNode *lam = prog->as.list.items[0];
    if (lam->kind != AST_LAMBDA) { arena_free(a); free(src); runtime_error(I, "ast: not a lambda"); }
    uint32_t np = lam->as.lambda.params.count;
    Value params = val_array(ELT_STRING, 1, np ? np : 1);
    if (!np) as_arr(params)->cols = 0;
    for (uint32_t i = 0; i < np; i++) {
        AstNode *pm = lam->as.lambda.params.items[i];
        Value ps = ast_str(pm->as.lit.text, pm->as.lit.len);
        arr_set(as_arr(params), i, ps);          /* arr_set retains */
        value_release(ps);
    }
    {   /* validate first (allocation-free), freeing the arena on a raise */
        jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
        if (setjmp(I->jmp)) {
            arena_free(a); free(src); value_release(params);
            memcpy(I->jmp, saved, sizeof(jmp_buf));
            longjmp(I->jmp, 1);
        }
        ast_check(I, lam->as.lambda.body);
        memcpy(I->jmp, saved, sizeof(jmp_buf));
    }
    Value body = ast_quote(I, lam->as.lambda.body);   /* cannot fail: validated */
    Value out = ast_rec(I, 2, "params", params, "body", body);
    arena_free(a); free(src);
    return out;
}

/* ---- save("file.cz"): serialize user globals as reloadable source ---- */

static bool ident_ok(const char *s, uint32_t len)
{
    if (len == 0 || (!((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z') || s[0] == '_')))
        return false;
    for (uint32_t i = 1; i < len; i++) {
        char ch = s[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_'))
            return false;
    }
    return true;
}

static void save_double(FILE *f, double d)
{
    if (isnan(d))          fputs("(0/0)", f);
    else if (isinf(d))     fputs(d > 0 ? "(1/0)" : "(-1/0)", f);
    else                   fprintf(f, "%.17g", d);
}

static void save_value(Interp *I, FILE *f, Value v, const char *name)
{
    switch (v.kind) {
    case VAL_NULL:  fputs("null", f); return;
    case VAL_BOOL:  fputs(v.as.b ? "true" : "false", f); return;
    case VAL_INT:   fprintf(f, "%lld", (long long)v.as.i); return;
    case VAL_FLOAT: save_double(f, v.as.f); return;
    case VAL_COMPLEX:
        fputc('(', f); save_double(f, v.as.z.re);
        fputs(" + ", f); save_double(f, v.as.z.im); fputs(" * 1i)", f);
        return;
    case VAL_DUAL:
        fputs("dual(", f); save_double(f, v.as.d.v);
        fputs(", ", f); save_double(f, v.as.d.e); fputc(')', f);
        return;
    case VAL_HDUAL:
        fputs("hdual(", f); save_double(f, v.as.h.v);
        fputs(", ", f); save_double(f, v.as.h.e1);
        fputs(", ", f); save_double(f, v.as.h.e2);
        fputs(", ", f); save_double(f, v.as.h.e12); fputc(')', f);
        return;
    case VAL_TENSOR: {                    /* the call that makes it */
        const TenObj *t = as_ten(v);
        fputs("tensor([", f);
        for (uint32_t k = 0; k < t->rank; k++) fprintf(f, "%s%u", k ? ", " : "", t->dims[k]);
        fputs("], [", f);
        for (size_t k = 0; k < t->n; k++) { if (k) fputs(", ", f); save_double(f, t->data[k]); }
        fputs("])", f);
        return;
    }
    case VAL_DATE: {                      /* date("YYYY-MM-DD[ HH:MM:SS]") —
                                             round-trips to the second */
        int64_t Y2, M2, D2; double fr;
        civil_from_days(v.as.f, &Y2, &M2, &D2, &fr);
        if (fr > 1e-9) {
            int s2 = (int)(fr * 86400.0 + 0.5);
            fprintf(f, "date(\"%04lld-%02lld-%02lld %02d:%02d:%02d\")",
                    (long long)Y2, (long long)M2, (long long)D2,
                    s2/3600, (s2/60)%60, s2%60);
        } else
            fprintf(f, "date(\"%04lld-%02lld-%02lld\")",
                    (long long)Y2, (long long)M2, (long long)D2);
        return;
    }
    case VAL_STRING: {
        StrObj *s = as_str(v);
        fputc('"', f);
        for (uint32_t i = 0; i < s->len; i++) {
            char c = s->data[i];
            if (c == '"' || c == '\\') { fputc('\\', f); fputc(c, f); }
            else if (c == '\n') fputs("\\n", f);
            else if (c == '\t') fputs("\\t", f);
            else fputc(c, f);
        }
        fputc('"', f);
        return;
    }
    case VAL_ARRAY: {
        ArrObj *a = as_arr(v);
        if ((size_t)a->rows * a->cols == 0) { fprintf(f, "zeros(%u, %u)", a->rows, a->cols); return; }
        fputc('[', f);
        for (uint32_t r = 0; r < a->rows; r++) {
            if (r) fputs("; ", f);
            for (uint32_t c = 0; c < a->cols; c++) {
                if (c) fputs(", ", f);
                save_value(I, f, arr_get(a, (size_t)r * a->cols + c), name);
            }
        }
        fputc(']', f);
        return;
    }
    case VAL_RECORD: {
        RecObj *r = as_rec(v);
        fputc('{', f);
        for (uint32_t i = 0; i < r->count; i++) {
            if (!ident_ok(r->keys[i], r->keylens[i]))
                runtime_error(I, "save: '%s' has a record key that is not an identifier", name);
            if (i) fputs(", ", f);
            fprintf(f, "%.*s = ", (int)r->keylens[i], r->keys[i]);
            save_value(I, f, r->vals[i], name);
        }
        fputc('}', f);
        return;
    }
    case VAL_CLOSURE: {
        CloObj *c = as_clo(v);
        if (c->chunk->home) {
            /* A package's function: its text reads names the workspace does
             * not have, so it is saved as where to fetch it again (entry 40) */
            const char *lbl = save_pkg_label(c->chunk->home);
            Value held = val_null();
            bool top = lbl && c->chunk->fnamelen &&
                       env_lookup(c->chunk->home, c->chunk->fname, c->chunk->fnamelen, &held) &&
                       held.kind == VAL_CLOSURE && as_clo(held) == c;
            value_release(held);
            if (!top)
                runtime_error(I, "save: '%s' holds a function made inside a package; save cannot write it "
                                 "(clear it, or make it again after loading)", name);
            fprintf(f, "eval(\"%.*s\", \"%s\")", (int)c->chunk->fnamelen, c->chunk->fname, lbl);
            return;
        }
        if (c->nupvalues > 0)
            runtime_error(I, "save: '%s' captures variables; rebind it without captures (or clear it) before saving", name);
        if (!c->chunk->src)
            runtime_error(I, "save: '%s' has no recorded source (a pipe section?); rebind it as an explicit fn", name);
        fprintf(f, "%.*s", (int)c->chunk->srclen, c->chunk->src);
        return;
    }
    default:
        runtime_error(I, "save: cannot serialize '%s' (%s)", name, type_name(v.kind));
    }
}

#ifdef __EMSCRIPTEN__
/* The browser is the primary surface: a save also hands the viewer the
 * file as a download (MEMFS is unreachable otherwise). EM_JS, not
 * EM_ASM: clang refuses EM_ASM in (or inlined into) any function that
 * also holds a setjmp, and bi_save guards serialization with one. */
EM_JS(void, save_browser_download, (const char *path), {
    try {
        var p = UTF8ToString(path);
        var data = FS.readFile(p);
        var blob = new Blob([data], { type: "text/plain" });
        var a = document.createElement("a");
        a.href = URL.createObjectURL(blob);
        a.download = p.split("/").pop();
        a.click();
        setTimeout(function(){ URL.revokeObjectURL(a.href); }, 5000);
    } catch (e) {}
})
#endif

static Value bi_save(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (args[0].kind != VAL_STRING)
        runtime_error(I, "save: expected a file name string, e.g. save(\"ws.cz\")");
    StrObj *ps = as_str(args[0]);
    char path[1024];
    if (ps->len >= sizeof path) runtime_error(I, "save: file name too long");
    memcpy(path, ps->data, ps->len); path[ps->len] = '\0';

    /* Serialize into memory first: an error mid-save must not leave a
     * truncated workspace file on disk (or clobber a good one). */
    char *buf = nullptr; size_t buflen = 0;
    FILE *f = open_memstream(&buf, &buflen);
    if (!f) runtime_error(I, "save: out of memory");
    jmp_buf jsaved; memcpy(jsaved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {                          /* serialization error: free, re-raise */
        fclose(f); free(buf);
        memcpy(I->jmp, jsaved, sizeof(jmp_buf)); longjmp(I->jmp, 1);
    }
    fputs("# cozy workspace (reload with load)\n", f);
    /* shelf-aware (the save design ruling): a loaded package's bindings
     * are reproduced by reloading the package, not by dumping its source
     * — one load line per shelf, members skipped; the file stays small
     * and the packages stay current. */
    save_shelves(f);
    EnvObj *g = I->globals;
    uint32_t saved = 0;
    for (uint32_t i = g ? g->n_protected : 0; g && i < g->count; i++) {
        if (save_is_shelf_member(g->names[i], g->namelens[i])) continue;
        fprintf(f, "let %.*s = ", (int)g->namelens[i], g->names[i]);
        char nm[128];
        snprintf(nm, sizeof nm, "%.*s", (int)g->namelens[i], g->names[i]);
        save_value(I, f, g->vals[i], nm);
        fputc('\n', f);
        saved++;
    }
    memcpy(I->jmp, jsaved, sizeof(jmp_buf));
    fclose(f);                                     /* finalizes buf */
    FILE *out = fopen(path, "w");
    if (!out) { free(buf); runtime_error(I, "save: cannot write '%s'", path); }
    fwrite(buf, 1, buflen, out);
    fclose(out); free(buf);
#ifdef __EMSCRIPTEN__
    save_browser_download(path);
#endif
    (void)saved;                                   /* silent on success, like clear */
    return val_null();
}

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

/* eval("code"): parse and run a string in the current session; the value
 * of the last statement is returned. The parsed program's arena and
 * source are retained for the session (function values may reference
 * them), exactly as load does. */
static Value record4(const char *k1, Value v1, const char *k2, Value v2,
                     const char *k3, Value v3, const char *k4, Value v4);
/* try(f): call f(), and if it raises, answer instead of unwinding.
 *
 *   try(f)            {ok, value, error, trace}: ok says which happened;
 *                     value is what f returned (null if it raised), error
 *                     the message ("" if it did not), trace the frames the
 *                     error passed through, as error reports print them.
 *   try(f, default)   what f returned, or default if it raised.
 *
 * So a loop of a thousand fits survives the three that fail. f takes no
 * arguments: the call to protect is written inside it, try(fn -> fit(d)).
 * No grammar is involved (design entry 41.2: a builtin, because the syntax
 * is inherited by contract and a function of a function says it all).
 *
 * How it is safe: an error is a longjmp to I->jmp, and every run of the VM
 * between here and the raise has its own landing that releases its stack
 * and re-raises to the one before (vm_run), as do the builtins that hold
 * buffers across a callback. By the time control lands here everything
 * below has been unwound exactly as if the error were going to the prompt.
 *
 * What it does not catch: an interrupt. Ctrl-C in the browser arrives as
 * the error "interrupted" (natively it is a signal and never comes this
 * way); a loop of try() that swallowed it could not be stopped. */
static Value bi_try(Interp *I, Value *args, uint32_t n)
{
    Value f = args[0];
    if (f.kind != VAL_CLOSURE && f.kind != VAL_BUILTIN)
        runtime_error(I, "try: expected a function of no arguments, got %s — wrap the call: try(fn -> f(x))",
                      type_name(f.kind));
    if (f.kind == VAL_CLOSURE && as_clo(f)->chunk->nparams > as_clo(f)->chunk->ndefaults)
        runtime_error(I, "try: the function takes %u argument(s); try calls it with none — wrap the call: try(fn -> f(x))",
                      as_clo(f)->chunk->nparams - as_clo(f)->chunk->ndefaults);
    if (f.kind == VAL_BUILTIN && as_blt(f)->min_arity > 0)
        runtime_error(I, "try: %s takes arguments; try calls its function with none — wrap the call: try(fn -> %s(x))",
                      as_blt(f)->name, as_blt(f)->name);
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        if (!strncmp(I->err, "interrupted", 11)) longjmp(I->jmp, 1);    /* not ours to swallow */
        const char *nl = strchr(I->err, '\n');
        size_t ml = nl ? (size_t)(nl - I->err) : strlen(I->err);
        Value msg = val_string(I->err, (uint32_t)ml);
        const char *tr = nl ? nl + 1 : "";
        Value trace = val_string(tr, (uint32_t)strlen(tr));
        I->had_error = false; I->err[0] = '\0';
        if (n == 2) { value_release(msg); value_release(trace); return value_retain(args[1]); }
        return record4("ok", val_bool(false), "value", val_null(), "error", msg, "trace", trace);
    }
    Value r = call_value(I, f, nullptr, 0);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    if (n == 2) return r;
    return record4("ok", val_bool(true), "value", r, "error", val_string("", 0), "trace", val_string("", 0));
}

static EnvObj *pkg_env_named(const char *sel, uint32_t slen);
static Value bi_eval_str(Interp *I, Value *args, uint32_t n)
{
    if (args[0].kind != VAL_STRING)
        runtime_error(I, "eval: expected a code string");
    /* eval(code, "pkg"): the door into a loaded package -- the string reads
     * and assigns that package's own names, helpers included (entry 40).
     * For looking inside and for testing a helper; it adds no names. */
    EnvObj *door = nullptr;
    if (n == 2) {
        if (args[1].kind != VAL_STRING)
            runtime_error(I, "eval: the second argument names a loaded package, e.g. eval(\"dist_pi\", \"dist\")");
        door = pkg_env_named(as_str(args[1])->data, as_str(args[1])->len);
        if (!door)
            runtime_error(I, "eval: no loaded package '%.*s' with names of its own (who lists the loaded packages)",
                          (int)as_str(args[1])->len, as_str(args[1])->data);
    }
    StrObj *ps = as_str(args[0]);
    char *src = malloc((size_t)ps->len + 1);
    if (!src) runtime_error(I, "eval: out of memory");
    memcpy(src, ps->data, ps->len); src[ps->len] = '\0';

    Arena *a = arena_new();
    Parser p;
    parser_init(&p, src, a);
    AstNode *prog = parser_parse(&p);
    if (p.had_error) {
        char msg[256];
        snprintf(msg, sizeof msg, "%s", p.err_msg);
        uint32_t el = p.err_tok.line, ec = p.err_tok.col;
        arena_free(a); free(src);
        runtime_error(I, "eval: parse error at %u:%u: %s", el, ec, msg);
    }
    load_keep_push(a, src);
    EnvObj *saved_home = I->compile_home;         /* the string reads the names its caller reads (entry 40) */
    I->compile_home = door ? door : vm_running_home(I);
    Value r = vm_eval_program(I, prog, I->globals, /*echo=*/false);
    I->compile_home = saved_home;
    if (I->had_error) {
        char saved[1024];
        snprintf(saved, sizeof saved, "%s", I->err);
        value_release(r);
        runtime_error(I, "eval: %s", saved);
    }
    return r;
}

/* names() / names("vars") / names("funcs"): the user region's names as a
 * sorted string column — the programmatic sibling of the who family,
 * whose printed tables stay exactly as they are. */
static int names_cmp(const void *pa, const void *pb)
{
    const char *const *x = pa; const char *const *y = pb;
    return strcmp(*x, *y);
}
static Value bi_names(Interp *I, Value *args, uint32_t n)
{
    int want = 0;                                  /* 0 all, 1 vars, 2 funcs */
    if (n == 1) {
        if (args[0].kind != VAL_STRING)
            runtime_error(I, "names: expected \"vars\", \"funcs\", or no argument");
        StrObj *s0 = as_str(args[0]);
        if (s0->len == 4 && memcmp(s0->data, "vars", 4) == 0) want = 1;
        else if (s0->len == 5 && memcmp(s0->data, "funcs", 5) == 0) want = 2;
        else if (s0->len == 3 && memcmp(s0->data, "all", 3) == 0) want = 0;
        else runtime_error(I, "names: unknown selector (use \"vars\", \"funcs\", or \"all\")");
    }
    EnvObj *g = I->globals;
    uint32_t cnt = 0;
    char *tmp[4096];
    for (uint32_t i = g->n_protected; i < g->count && cnt < 4096; i++) {
        bool is_fn = (g->vals[i].kind == VAL_CLOSURE || g->vals[i].kind == VAL_BUILTIN);
        if ((want == 1 && is_fn) || (want == 2 && !is_fn)) continue;
        char *nm = malloc(g->namelens[i] + 1);
        memcpy(nm, g->names[i], g->namelens[i]); nm[g->namelens[i]] = '\0';
        tmp[cnt++] = nm;
    }
    qsort(tmp, cnt, sizeof tmp[0], names_cmp);
    Value out = val_array(ELT_STRING, cnt, cnt ? 1 : 0);
    for (uint32_t i = 0; i < cnt; i++) {
        Value sv = val_string(tmp[i], (uint32_t)strlen(tmp[i]));
        arr_set(as_arr(out), i, sv);
        value_release(sv);
        free(tmp[i]);
    }
    return out;
}

/* input("prompt"): print the prompt, read one line from the keyboard,
 * return it as a string (newline stripped). In the browser the question is
 * asked in the page's terminal (wasm_api.c). */
bool cozy_stdin_ok = true;   /* the workbench server clears this: a one-shot
    HTTP eval must never block on the SERVER's stdin (owner's demo() hang) */
/* The interactive REPL — at a terminal, or in the browser's — sets these to
 * its line editor (lineedit.c), so input() and pause() are edited like the
 * prompt; elsewhere (vmtest, pipes, the embedding library, the API pages)
 * they stay null. input's hook returns a malloc'd answer, or null when the
 * question was abandoned with Ctrl-C; pause's returns false then. Either way
 * Ctrl-C interrupts the computation, as SIGINT does natively. */
char *(*cozy_input_hook)(const char *prompt) = nullptr;
bool  (*cozy_pause_hook)(const char *msg) = nullptr;

/* who's listing as text, for the browser REPL's workspace pane */
static Value bi_who(Interp *I, Value *args, uint32_t n);
void cozy_who_text(Interp *I, FILE *out)
{
    FILE *prev = vout();
    value_set_out(out);
    bi_who(I, nullptr, 0);
    value_set_out(prev == stdout ? nullptr : prev);
}

static Value bi_input(Interp *I, Value *args, uint32_t n)
{
    const char *prompt = ""; uint32_t plen = 0;
    if (n == 1) {
        if (args[0].kind != VAL_STRING) runtime_error(I, "input: expected a prompt string");
        StrObj *s0 = as_str(args[0]); prompt = s0->data; plen = s0->len;
    }
    extern bool cozy_stdin_ok;
    if (!cozy_stdin_ok) return val_string("", 0);   /* workbench: never block */
    if (cozy_input_hook) {                          /* the REPL's editor */
        char pbuf[512];
        snprintf(pbuf, sizeof pbuf, "%.*s", (int)plen, prompt);
        fflush(vout());
        char *ans = cozy_input_hook(pbuf);
        if (!ans) runtime_error(I, "interrupted");
        Value v = val_string(ans, (uint32_t)strlen(ans));
        free(ans);
        return v;
    }
#ifdef __EMSCRIPTEN__
    /* asked in the page's terminal (wasm_api.c nu_wasm_input) */
    extern char *nu_wasm_input(const char *, uint32_t);
    char *ans = nu_wasm_input(prompt, plen);
    Value v = val_string(ans, (uint32_t)strlen(ans));
    free(ans);
    return v;
#else
    if (plen) { fwrite(prompt, 1, plen, stdout); fflush(stdout); }
    char *line = NULL; size_t cap = 0;
    ssize_t got = getline(&line, &cap, stdin);
    if (got < 0) { free(line); return val_string("", 0); }
    while (got > 0 && (line[got - 1] == '\n' || line[got - 1] == '\r')) got--;
    Value v = val_string(line, (uint32_t)got);
    free(line);
    return v;
#endif
}

/* pause() / pause("message"): wait for the user before continuing. */
static Value bi_pause(Interp *I, Value *args, uint32_t n)
{
    (void)I;
    const char *msg = "pause: press Enter to continue..."; uint32_t mlen = (uint32_t)strlen(msg);
    if (n == 1 && args[0].kind == VAL_STRING) {
        StrObj *s0 = as_str(args[0]); msg = s0->data; mlen = s0->len;
    }
    extern bool cozy_stdin_ok;
    if (!cozy_stdin_ok) return val_null();          /* workbench: never block */
    if (cozy_pause_hook) {                          /* the REPL's editor: Enter continues */
        char mbuf[512];
        snprintf(mbuf, sizeof mbuf, "%.*s", (int)mlen, msg);
        fflush(vout());
        if (!cozy_pause_hook(mbuf)) runtime_error(I, "interrupted");
        return val_null();
    }
#ifdef __EMSCRIPTEN__
    /* Real waiting in the browser: wasm_api streams pending output to the
     * page (so the terminal paints), then Asyncify-yields until the page's
     * Enter latch fires. See nu_wasm_pause. */
    extern void nu_wasm_pause(const char *, uint32_t);
    nu_wasm_pause(msg, mlen);
#else
    fwrite(msg, 1, mlen, stdout); fflush(stdout);
    int c;
    while ((c = getchar()) != EOF && c != '\n') { }
#endif
    return val_null();
}

/* ---- load groups: which names each load()ed file defined -------------
 * who collapses each package to one summary line so the workspace stays
 * readable (108 lines after the demo tour, measured); who("finance")
 * opens a shelf. Registered by bi_load via snapshot-diff; nested loads
 * claim their own names first, so the outer file gets only its own. */
typedef struct { char *path; char *shortn; char **names; uint32_t *lens; size_t n; } LoadGroup;
static LoadGroup g_lg[64];
static size_t    g_nlg;

static bool lg_has(const LoadGroup *g, const char *nm, uint32_t len)
{
    for (size_t i = 0; i < g->n; i++)
        if (g->lens[i] == len && !memcmp(g->names[i], nm, len)) return true;
    return false;
}

static void save_shelves(FILE *f)
{
    for (size_t gi = 0; gi < g_nlg; gi++)
        fprintf(f, "load(\"%s\")\n", g_lg[gi].path);
}
static bool save_is_shelf_member(const char *nm, uint32_t len)
{
    for (size_t gi = 0; gi < g_nlg; gi++)
        if (lg_has(&g_lg[gi], nm, len)) return true;
    return false;
}
static bool lg_claimed_from(size_t from, const char *nm, uint32_t len)
{
    for (size_t gi = from; gi < g_nlg; gi++)
        if (lg_has(&g_lg[gi], nm, len)) return true;
    return false;
}
static int lg_find(const char *sel, uint32_t slen)
{
    for (size_t gi = 0; gi < g_nlg; gi++) {
        if (strlen(g_lg[gi].path)   == slen && !memcmp(g_lg[gi].path,   sel, slen)) return (int)gi;
        if (strlen(g_lg[gi].shortn) == slen && !memcmp(g_lg[gi].shortn, sel, slen)) return (int)gi;
    }
    return -1;
}
static void lg_free(LoadGroup *g)
{
    for (size_t i = 0; i < g->n; i++) free(g->names[i]);
    free(g->names); free(g->lens); free(g->path); free(g->shortn);
}
/* The label of a file's group: its path, less the directory of the binary
 * when it was found beside it (v2.32.2: tidy labels). */
static const char *lg_label(const char *path)
{
    const char *ed2 = exe_dir();
    size_t edl = strlen(ed2);
    if (edl && !strncmp(path, ed2, edl) && path[edl] == '/') return path + edl + 1;
    return path;
}
/* Shelve a group whose names are filled in; it is freed if there is no room. */
static void lg_adopt(LoadGroup *ng, const char *path)
{
    ng->path = strdup(lg_label(path));
    const char *slash = strrchr(path, '/');
    const char *base = slash ? slash + 1 : path;
    size_t bl = strlen(base);
    if (bl > 3 && !strcmp(base + bl - 3, ".cz")) bl -= 3;
    ng->shortn = malloc(bl + 1);
    if (ng->path && ng->shortn && g_nlg < 64) {
        memcpy(ng->shortn, base, bl); ng->shortn[bl] = '\0';
        g_lg[g_nlg++] = *ng;
    } else { lg_free(ng); }
}
static size_t lg_live(Interp *I, const LoadGroup *g)   /* members still bound */
{
    EnvObj *e = I->globals; size_t live = 0;
    for (uint32_t i = e->n_protected; i < e->count; i++)
        if (lg_has(g, e->names[i], e->namelens[i])) live++;
    return live;
}

/* ---- load search path (ported from Neutrino v2.32.0-v2.32.2) ----------
 * exe_dir(): directory of the running binary, cached; empty in wasm. */
const char *exe_dir(void)
{
    static char dir[1024];
    static bool cached = false;
    if (cached) return dir;
    cached = true;
    dir[0] = '\0';
#if defined(__EMSCRIPTEN__)
    /* no meaningful exe path in the browser */
#elif defined(__APPLE__)
    char tmp[1024]; uint32_t sz = sizeof tmp;
    if (_NSGetExecutablePath(tmp, &sz) == 0) {
        char real[1024];
        if (realpath(tmp, real)) {
            char *slash = strrchr(real, '/');
            if (slash) { *slash = '\0'; snprintf(dir, sizeof dir, "%s", real); }
        }
    }
#else
    char tmp[1024];
    ssize_t got2 = readlink("/proc/self/exe", tmp, sizeof tmp - 1);
    if (got2 > 0) {
        tmp[got2] = '\0';
        char *slash = strrchr(tmp, '/');
        if (slash) { *slash = '\0'; snprintf(dir, sizeof dir, "%s", tmp); }
    }
#endif
    return dir;
}

static char g_load_home[1024];
void load_set_home(const char *dir)
{
    snprintf(g_load_home, sizeof g_load_home, "%s", dir ? dir : "");
    size_t n = strlen(g_load_home);
    while (n > 1 && g_load_home[n - 1] == '/') g_load_home[--n] = '\0';
}

/* Resolve a load name. Order: (a) the literal path as given; (b) bare
 * names (no '/'): packages/NAME, then packages/NAME.cz, then NAME.cz in
 * the CWD — a name already ending .cz (exactly what ls hands out) is
 * tried as-is and never double-suffixed; (c) each colon-dir D in
 * $COZY_PATH: D/NAME, D/NAME.cz; (d) beside the binary: E/given and
 * E/packages/NAME(.cz) — with (e), a host's home from load_set_home, just
 * before (d). On a miss the error names every place searched. */
#define LR_TRY(...) do { \
    snprintf(cand, sizeof cand, __VA_ARGS__); \
    if (tries < 16) snprintf(tried[tries++], 1024, "%.1000s", cand); \
    if (access(cand, R_OK) == 0) { snprintf(out, outsz, "%s", cand); return true; } \
} while (0)
static bool load_resolve(const char *given, char *out, size_t outsz,
                         char tried[][1024], int *ntried)
{
    char cand[1200];
    int tries = 0;
    bool bare = strchr(given, '/') == NULL;
    size_t gl = strlen(given);
    bool has_cz = gl > 3 && !strcmp(given + gl - 3, ".cz");
    LR_TRY("%s", given);
    if (bare) {
        LR_TRY("packages/%s", given);
        if (!has_cz) {
            LR_TRY("packages/%s.cz", given);
            LR_TRY("%s.cz", given);
        }
        const char *pathenv = getenv("COZY_PATH");
        if (pathenv && *pathenv) {
            char buf[2048];
            snprintf(buf, sizeof buf, "%s", pathenv);
            for (char *tok = strtok(buf, ":"); tok; tok = strtok(NULL, ":")) {
                LR_TRY("%s/%s", tok, given);
                if (!has_cz) LR_TRY("%s/%s.cz", tok, given);
            }
        }
    }
    /* (e) a host program's Cozy home (cozy_set_home in the embedding API):
     * the program's binary is not Cozy's, so the exe-relative places below
     * miss the packages, and a package's own load("packages/x.cz") must
     * resolve whatever the host's working directory is. */
    if (g_load_home[0]) {
        LR_TRY("%s/%s", g_load_home, given);
        if (bare) {
            LR_TRY("%s/packages/%s", g_load_home, given);
            if (!has_cz) LR_TRY("%s/packages/%s.cz", g_load_home, given);
        }
    }
    const char *ed = exe_dir();
    if (ed[0]) {
        LR_TRY("%s/%s", ed, given);
        if (bare) {
            LR_TRY("%s/packages/%s", ed, given);
            if (!has_cz) LR_TRY("%s/packages/%s.cz", ed, given);
        }
        /* installed layout (make install): bin/cozy with assets in
         * ../share/cozy — the dev tree keeps winning when present,
         * because the exe-beside candidates are tried first. */
        LR_TRY("%s/../share/cozy/%s", ed, given);
        if (bare) {
            LR_TRY("%s/../share/cozy/packages/%s", ed, given);
            if (!has_cz) LR_TRY("%s/../share/cozy/packages/%s.cz", ed, given);
        }
    }
    *ntried = tries;
    return false;
}

/* Open a read-only data/doc asset: the path as given, then beside the
 * binary, then in the installed share dir. Writes never use this —
 * they stay literal. */
FILE *fopen_asset(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f || path[0] == '/' || !exe_dir()[0]) return f;
    char alt[1400];
    snprintf(alt, sizeof alt, "%.600s/%.700s", exe_dir(), path);
    f = fopen(alt, "rb");
    if (f) return f;
    snprintf(alt, sizeof alt, "%.600s/../share/cozy/%.700s", exe_dir(), path);
    return fopen(alt, "rb");
}
#undef LR_TRY

/* Two verbs run a file in the current session, and they differ in two ways.
 *   load("name")   a package or a library of definitions: found by searching
 *                  (as given, packages/, $COZY_PATH, beside the binary), run
 *                  QUIETLY, and its names are grouped under it in who.
 *   run("file.cz") a script: the path as written, ECHOING every statement
 *                  that does not end in ';', exactly as `cozy file.cz` does
 *                  from the shell; its names are simply the workspace's.
 * Quiet is inherited downward: a script run from inside a quiet file (a
 * load, a run(..., "quiet"), `cozy --quiet`) is quiet too. */
static int g_quiet_depth;
void cozy_set_quiet(bool on) { g_quiet_depth = on ? 1 : 0; }

static bool is_quiet_opt(Value v)
{
    return v.kind == VAL_STRING && as_str(v)->len == 5 && !memcmp(as_str(v)->data, "quiet", 5);
}

/* ---- packages: a loaded file with names of its own (entry 40) ---------
 * A file that says export("a", "b", ...) at its top level is a package.
 * Its lets go into a table of its own, not into the workspace; its
 * functions read and write that table and, under it, the standard library
 * (chunk.h: home; vm.c: OP_GET_VAR). When the file has run, the exported
 * names -- and only those -- are copied into the workspace, and they are
 * what who lists as the package.
 *
 * So the helpers of a package are no longer the user's globals: a variable
 * of the same name does not change what the package computes, clear and
 * keep cannot take a helper away from under a face that survives, and two
 * packages may each have a helper called the same.
 *
 * A file without export is loaded as it always was.
 *
 * Lifetime: a chunk points at its home without owning it, so a package's
 * table lives until exit, also after a re-load has made a newer one (the
 * functions of the older one may still be held in a variable). */
typedef struct {
    char *path; EnvObj *env;
    char **exp; uint32_t *explen; size_t nexp, cexp;
    bool loading;      /* its file is running: export may be called */
    bool live;         /* the newest loaded table of this path */
} Pkg;
static Pkg  **g_pkgs;
static size_t g_npkg, g_cpkg;
static EnvObj *g_builtins_env;

static void pkg_free_all(void)
{
    for (size_t i = 0; i < g_npkg; i++) {
        Pkg *p = g_pkgs[i];
        env_clear(p->env); env_release(p->env);
        for (size_t k = 0; k < p->nexp; k++) free(p->exp[k]);
        free(p->exp); free(p->explen); free(p->path); free(p);
    }
    free(g_pkgs); g_pkgs = nullptr; g_npkg = g_cpkg = 0;
    if (g_builtins_env) { env_clear(g_builtins_env); env_release(g_builtins_env); g_builtins_env = nullptr; }
}

/* The standard library alone, in a table that is never added to: what a
 * package sees under its own names. A copy of the protected slots of the
 * session's names, made when the first package loads. */
static void builtins_env_need(Interp *I)
{
    if (I->builtins) return;
    if (!g_builtins_env) {
        EnvObj *g = I->globals;
        g_builtins_env = env_new(nullptr);
        for (uint32_t i = 0; i < g->n_protected && i < g->count; i++)
            env_define(g_builtins_env, g->names[i], g->namelens[i], g->vals[i]);
        atexit(pkg_free_all);
    }
    I->builtins = g_builtins_env;
}

static Pkg *pkg_of_env(const EnvObj *e)
{
    for (size_t i = 0; e && i < g_npkg; i++) if (g_pkgs[i]->env == e) return g_pkgs[i];
    return nullptr;
}
/* The name a package's function is called by from outside: the export
 * that holds it, or the path to it through an exported record
 * (norm.pdf, mcmc.metropolis). False if the package exports it nowhere. */
static bool pkg_public_in(Value v, const Chunk *c, char *buf, size_t cap, size_t len, int depth)
{
    if (v.kind == VAL_CLOSURE) return as_clo(v)->chunk == c;
    if (v.kind != VAL_RECORD || depth > 3) return false;
    RecObj *r = as_rec(v);
    for (uint32_t i = 0; i < r->count; i++) {
        int w = snprintf(buf + len, cap - len, ".%.*s", (int)r->keylens[i], r->keys[i]);
        if (w < 0 || (size_t)w >= cap - len) continue;
        if (pkg_public_in(r->vals[i], c, buf, cap, len + (size_t)w, depth + 1)) return true;
    }
    buf[len] = '\0';
    return false;
}
static bool pkg_public_name(const Chunk *c, char *buf, size_t cap)
{
    Pkg *p = pkg_of_env(c->home);
    for (size_t k = 0; p && k < p->nexp; k++) {
        Value v;
        if (!env_lookup(p->env, p->exp[k], p->explen[k], &v)) continue;
        int w = snprintf(buf, cap, "%.*s", (int)p->explen[k], p->exp[k]);
        bool hit = w > 0 && (size_t)w < cap && pkg_public_in(v, c, buf, cap, (size_t)w, 0);
        value_release(v);
        if (hit) return true;
    }
    return false;
}

const char *pkg_frame_name(const Chunk *c, char *buf, size_t cap)
{
    Pkg *p = c->home ? pkg_of_env(c->home) : nullptr;
    if (!p) return nullptr;
    if (!pkg_public_name(c, buf, cap))
        snprintf(buf, cap, "%.*s", c->fnamelen ? (int)(c->fnamelen > 80 ? 80 : c->fnamelen) : 4,
                 c->fnamelen ? c->fname : "<fn>");
    return lg_label(p->path);
}

static Pkg *pkg_live(const char *path)
{
    for (size_t i = 0; i < g_npkg; i++)
        if (g_pkgs[i]->live && !strcmp(g_pkgs[i]->path, path)) return g_pkgs[i];
    return nullptr;
}

static const char *save_pkg_label(const EnvObj *home)
{
    Pkg *p = pkg_of_env(home);
    return p ? lg_label(p->path) : nullptr;
}

/* A live package by its path or by its short name ("dist"). */
static EnvObj *pkg_env_named(const char *sel, uint32_t slen)
{
    for (size_t i = g_npkg; i-- > 0; ) {
        Pkg *p = g_pkgs[i];
        if (!p->live) continue;
        const char *lbl = lg_label(p->path);
        if (strlen(lbl) == slen && !memcmp(lbl, sel, slen)) return p->env;
        const char *slash = strrchr(p->path, '/');
        const char *base = slash ? slash + 1 : p->path;
        size_t bl = strlen(base);
        if (bl > 3 && !strcmp(base + bl - 3, ".cz")) bl -= 3;
        if (bl == slen && !memcmp(base, sel, slen)) return p->env;
    }
    return nullptr;
}

/* Is this parsed file a package: is one of its top-level statements a
 * call of export? Asked before anything runs, because it decides where the
 * file's first let goes. */
static bool file_is_package(const AstNode *prog)
{
    const AstNode *single = prog;
    AstNode *const *items = (AstNode *const *)&single; uint32_t count = 1;
    if (prog->kind == AST_BLOCK) { items = prog->as.list.items; count = prog->as.list.count; }
    for (uint32_t i = 0; i < count; i++) {
        const AstNode *s = items[i];
        if (s->kind == AST_CALL && s->as.call.callee->kind == AST_IDENT &&
            s->as.call.callee->as.lit.len == 6 && !memcmp(s->as.call.callee->as.lit.text, "export", 6))
            return true;
    }
    return false;
}

/* export("name", ...): at the top level of a package's file, name what the
 * workspace gets. May be called more than once; the names add up. */
static Value bi_export(Interp *I, Value *args, uint32_t n)
{
    Pkg *p = pkg_of_env(vm_running_home(I));
    if (!p || !p->loading)
        runtime_error(I, "export: belongs at the top level of a file that load() reads — "
                         "it names what the workspace gets from that file");
    for (uint32_t i = 0; i < n; i++) {
        if (args[i].kind != VAL_STRING)
            runtime_error(I, "export: expected names as strings, e.g. export(\"norm\", \"binom\")");
        StrObj *s = as_str(args[i]);
        bool dup = false;
        for (size_t k = 0; k < p->nexp; k++)
            if (p->explen[k] == s->len && !memcmp(p->exp[k], s->data, s->len)) dup = true;
        if (dup) continue;
        if (p->nexp == p->cexp) {
            p->cexp = p->cexp ? p->cexp * 2 : 16;
            p->exp    = realloc(p->exp,    p->cexp * sizeof *p->exp);
            p->explen = realloc(p->explen, p->cexp * sizeof *p->explen);
            if (!p->exp || !p->explen) abort();
        }
        p->exp[p->nexp] = strndup(s->data, s->len);
        if (!p->exp[p->nexp]) abort();
        p->explen[p->nexp++] = s->len;
    }
    return val_null();
}

/* Put a loaded package's faces where they are wanted: in the workspace,
 * and in the package whose file asked for the load (its imports). The
 * faces are the package's group for who. */
static void pkg_publish(Interp *I, Pkg *p, EnvObj *importer)
{
    for (size_t k = 0; k < p->nexp; k++) {
        Value v;
        if (!env_lookup(p->env, p->exp[k], p->explen[k], &v)) continue;   /* (checked at load) */
        env_define(I->globals, p->exp[k], p->explen[k], v);
        if (importer) env_define(importer, p->exp[k], p->explen[k], v);
        value_release(v);
    }
    const char *lbl = lg_label(p->path);
    for (size_t gi = 0; gi < g_nlg; gi++)
        if (!strcmp(g_lg[gi].path, lbl)) {
            lg_free(&g_lg[gi]);
            memmove(&g_lg[gi], &g_lg[gi + 1], (g_nlg - gi - 1) * sizeof g_lg[0]);
            g_nlg--; break;
        }
    LoadGroup ng = {0};
    ng.names = malloc((p->nexp + 1) * sizeof *ng.names);
    ng.lens  = malloc((p->nexp + 1) * sizeof *ng.lens);
    if (!ng.names || !ng.lens) { free(ng.names); free(ng.lens); return; }
    for (size_t k = 0; k < p->nexp; k++) {
        ng.names[ng.n] = strndup(p->exp[k], p->explen[k]);
        if (!ng.names[ng.n]) continue;
        ng.lens[ng.n++] = p->explen[k];
    }
    lg_adopt(&ng, p->path);
}

/* The link check. When a package's file has run, every name its functions
 * read or assign as a global must be the package's own or the standard
 * library's. Asked of every function reachable from the package's names
 * (and of the functions written inside those), so that a name the package
 * does not have is an error at load, with the function named, and not an
 * error on the day somebody calls the one function that reads it. The
 * top-level statements need no check: they have just run. */
static bool pkg_link_chunk(Interp *I, const Pkg *p, const Chunk *c, const Chunk **bad, uint32_t *which)
{
    if (c->home != p->env) return true;              /* an imported face: its own package checked it */
    for (uint32_t k = 0; k < c->nname; k++) {
        if (!c->name_global[k]) continue;
        Value v;
        if (env_lookup(p->env, c->names[k], c->namelens[k], &v) ||
            env_lookup(I->builtins, c->names[k], c->namelens[k], &v)) { value_release(v); continue; }
        *bad = c; *which = k;
        return false;
    }
    for (uint32_t i = 0; i < c->nproto; i++)
        if (!pkg_link_chunk(I, p, c->protos[i], bad, which)) return false;
    return true;
}
static bool pkg_link_value(Interp *I, const Pkg *p, Value v, int depth, const Chunk **bad, uint32_t *which)
{
    if (depth > 16) return true;
    if (v.kind == VAL_CLOSURE) {
        CloObj *c = as_clo(v);
        if (!pkg_link_chunk(I, p, c->chunk, bad, which)) return false;
        for (uint32_t i = 0; i < c->nupvalues; i++)
            if (!pkg_link_value(I, p, c->upvalues[i], depth + 1, bad, which)) return false;
    } else if (v.kind == VAL_RECORD) {
        RecObj *r = as_rec(v);
        for (uint32_t i = 0; i < r->count; i++)
            if (!pkg_link_value(I, p, r->vals[i], depth + 1, bad, which)) return false;
    }
    return true;
}

/* The home a load inside running code hands faces to: the package whose
 * file is running, while it is still loading. (A load in a function of a
 * sealed package gives the workspace its faces and the package nothing:
 * its names are fixed.) */
static EnvObj *pkg_importer(Interp *I)
{
    EnvObj *h = vm_running_home(I);
    return h && !h->sealed ? h : nullptr;
}

static Value load_package(Interp *I, const char *path, AstNode *prog)
{
    EnvObj *importer = pkg_importer(I);
    builtins_env_need(I);
    Pkg *p = calloc(1, sizeof *p);
    if (!p) abort();
    p->path = strdup(path); p->env = env_new(nullptr); p->loading = true;
    if (g_npkg == g_cpkg) {
        g_cpkg = g_cpkg ? g_cpkg * 2 : 8;
        g_pkgs = realloc(g_pkgs, g_cpkg * sizeof *g_pkgs);
        if (!g_pkgs) abort();
    }
    g_pkgs[g_npkg++] = p;

    EnvObj *saved_home = I->compile_home;
    I->compile_home = p->env;
    g_load_depth++; g_quiet_depth++;
    Value r = vm_eval_program(I, prog, I->globals, /*echo=*/false);
    g_quiet_depth--; g_load_depth--;
    I->compile_home = saved_home;
    value_release(r);
    p->loading = false;
    if (I->had_error) {                           /* nothing of a package that failed reaches the workspace */
        char saved[1024];
        snprintf(saved, sizeof saved, "%s", I->err);
        if (!strncmp(saved, "load:", 5) || !strncmp(saved, "run:", 4))
            runtime_error(I, "%s", saved);
        runtime_error(I, "load: error in '%s': %s", path, saved);
    }
    if (p->nexp == 0)
        runtime_error(I, "load: '%s' exports nothing — export(\"name\", ...) names what the workspace gets", path);
    for (size_t k = 0; k < p->nexp; k++) {
        Value v;
        if (!env_lookup(p->env, p->exp[k], p->explen[k], &v))
            runtime_error(I, "load: '%s' exports '%s', which it never defines", path, p->exp[k]);
        value_release(v);
    }
    for (uint32_t i = 0; i < p->env->count; i++) {
        const Chunk *bad = nullptr; uint32_t which = 0;
        if (pkg_link_value(I, p, p->env->vals[i], 0, &bad, &which)) continue;
        Value held; bool ws = env_lookup(I->globals, bad->names[which], bad->namelens[which], &held);
        if (ws) value_release(held);
        char fn[160];
        if (bad->fnamelen) snprintf(fn, sizeof fn, "%.*s", (int)bad->fnamelen, bad->fname);
        else snprintf(fn, sizeof fn, "the function at line %u", bad->code_len ? bad->lines[0] : 0);
        runtime_error(I, "load: '%s': %s uses '%.*s', which is neither the package's own name nor the standard library's%s",
                      path, fn, (int)bad->namelens[which], bad->names[which],
                      ws ? " (the workspace has one: a package does not read the workspace — load what defines it in the package's file, or take it as an argument)" : "");
    }
    p->env->sealed = true;
    Pkg *old = pkg_live(path);
    if (old) old->live = false;
    p->live = true;
    pkg_publish(I, p, importer);
    return val_null();
}

static Value run_file(Interp *I, Value namev, bool as_script, bool quiet)
{
    const char *who = as_script ? "run" : "load";
    if (namev.kind != VAL_STRING)
        runtime_error(I, as_script ? "run: expected a file name string, e.g. run(\"estimate.cz\")"
                                   : "load: expected a file name string, e.g. load(\"stats.cz\")");
    StrObj *ps = as_str(namev);
    char given[1024], path[1200];
    if (ps->len >= sizeof given) runtime_error(I, "%s: file name too long", who);
    memcpy(given, ps->data, ps->len); given[ps->len] = '\0';

    if (g_load_depth >= 16)
        runtime_error(I, "%s: nesting too deep (a file that runs itself?)", who);

    char tried[16][1024]; int ntried = 0;
    if (as_script) {                              /* the path as written, and nothing else */
        FILE *probe = fopen(given, "rb");
        if (probe) { fclose(probe); snprintf(path, sizeof path, "%s", given); }
        else if (load_resolve(given, path, sizeof path, tried, &ntried))
            runtime_error(I, "run: no file '%s' here, but there is a package of that name — load(\"%s\")",
                          given, given);
        else
            runtime_error(I, "run: cannot find '%s' — run takes the path as written (pwd and cd say where you are)",
                          given);
    } else if (!load_resolve(given, path, sizeof path, tried, &ntried)) {
        char places[4200]; size_t off = 0;
        for (int k = 0; k < ntried && off + 2 < sizeof places; k++)
            off += (size_t)snprintf(places + off, sizeof places - off,
                                    "%s%s", k ? ", " : "", tried[k]);
        runtime_error(I, "load: cannot find '%s' — searched: %s", given, places);
    }

    /* a package asked for by another package's file, and already loaded:
     * its faces again, without running it twice */
    if (!as_script && pkg_importer(I)) {
        Pkg *have = pkg_live(path);
        if (have) { pkg_publish(I, have, pkg_importer(I)); return val_null(); }
    }

    FILE *f = fopen(path, "rb");
    if (!f) runtime_error(I, "%s: cannot open '%s'", who, path);
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); runtime_error(I, "%s: cannot read '%s'", who, path); }
    char *src = malloc((size_t)sz + 1);
    if (!src) { fclose(f); runtime_error(I, "%s: out of memory", who); }
    size_t got = fread(src, 1, (size_t)sz, f);
    fclose(f);
    src[got] = '\0';

    Arena *a = arena_new();
    Parser p;
    parser_init(&p, src, a);
    AstNode *prog = parser_parse(&p);
    if (p.had_error) {
        char msg[256];
        snprintf(msg, sizeof msg, "%s", p.err_msg);
        uint32_t el = p.err_tok.line, ec = p.err_tok.col;
        arena_free(a); free(src);
        runtime_error(I, "%s: parse error in '%s' at %u:%u: %s", who, path, el, ec, msg);
    }

    load_keep_push(a, src);                       /* owns them from here on */

    if (file_is_package(prog)) {
        if (as_script)                            /* before a single let of it lands in the workspace */
            runtime_error(I, "run: '%s' is a package (it has an export line) — load(\"%s\")", path, given);
        return load_package(I, path, prog);
    }
    if (!as_script && pkg_importer(I))            /* its names would go where the asking package cannot see them */
        runtime_error(I, "load: '%s' has no export line — a package's file can load only packages", path);

    /* a script, or a file of plain definitions: its names are the
     * workspace's, also when a package's file is what runs it */
    EnvObj *saved_home = I->compile_home;
    I->compile_home = nullptr;

    if (as_script) {                              /* a script's names are the workspace's: no group */
        bool echo = !quiet && g_quiet_depth == 0;
        g_load_depth++; if (!echo) g_quiet_depth++;
        Value r = vm_eval_program(I, prog, I->globals, echo);
        if (!echo) g_quiet_depth--;
        g_load_depth--;
        I->compile_home = saved_home;
        value_release(r);
        if (I->had_error) {
            char saved[1024];
            snprintf(saved, sizeof saved, "%s", I->err);
            if (!strncmp(saved, "load:", 5) || !strncmp(saved, "run:", 4))
                runtime_error(I, "%s", saved);    /* a nested file already said where */
            runtime_error(I, "run: error in '%s': %s", path, saved);
        }
        return val_null();
    }

    /* who's load groups: snapshot the workspace, remember any prior group
     * for this same path (its names count as "new again" on re-load), and
     * note how many groups exist so nested loads keep their own names. */
    LoadGroup reclaim = {0};
    for (size_t gi = 0; gi < g_nlg; gi++)
        if (!strcmp(g_lg[gi].path, path)) {
            reclaim = g_lg[gi];
            memmove(&g_lg[gi], &g_lg[gi + 1], (g_nlg - gi - 1) * sizeof g_lg[0]);
            g_nlg--; break;
        }
    size_t pre_groups = g_nlg;
    EnvObj *ge = I->globals;
    size_t   pre_n = 0;
    const char **pre_nm = malloc((ge->count + 1) * sizeof *pre_nm);
    uint32_t *pre_ln = malloc((ge->count + 1) * sizeof *pre_ln);
    if (pre_nm && pre_ln)
        for (uint32_t i = ge->n_protected; i < ge->count; i++) {
            if (reclaim.n && lg_has(&reclaim, ge->names[i], ge->namelens[i]))
                continue;                       /* re-load: claim them anew */
            pre_nm[pre_n] = ge->names[i]; pre_ln[pre_n] = ge->namelens[i]; pre_n++;
        }

    g_load_depth++; g_quiet_depth++;
    Value r = vm_eval_program(I, prog, I->globals, /*echo=*/false);
    g_quiet_depth--; g_load_depth--;
    I->compile_home = saved_home;

    if (pre_nm && pre_ln && g_nlg < 64) {
        LoadGroup ng = {0};
        ng.names = malloc(ge->count * sizeof *ng.names);
        ng.lens  = malloc(ge->count * sizeof *ng.lens);
        if (ng.names && ng.lens) {
            for (uint32_t i = ge->n_protected; i < ge->count; i++) {
                bool was = false;
                for (size_t k = 0; k < pre_n; k++)
                    if (pre_ln[k] == ge->namelens[i] &&
                        !memcmp(pre_nm[k], ge->names[i], ge->namelens[i])) { was = true; break; }
                if (was) continue;
                if (lg_claimed_from(pre_groups, ge->names[i], ge->namelens[i]))
                    continue;                   /* an inner load's name */
                ng.names[ng.n] = malloc(ge->namelens[i] + 1);
                if (!ng.names[ng.n]) continue;
                memcpy(ng.names[ng.n], ge->names[i], ge->namelens[i]);
                ng.names[ng.n][ge->namelens[i]] = '\0';
                ng.lens[ng.n] = ge->namelens[i]; ng.n++;
            }
            if (ng.n) lg_adopt(&ng, path);
            else { free(ng.names); free(ng.lens); }
        }
    }
    free(pre_nm); free(pre_ln);
    if (reclaim.n) lg_free(&reclaim);
    value_release(r);
    if (I->had_error) {                           /* re-raise into the outer program */
        char saved[1024];
        snprintf(saved, sizeof saved, "%s", I->err);
        if (!strncmp(saved, "load:", 5) || !strncmp(saved, "run:", 4))   /* a nested file already said where */
            runtime_error(I, "%s", saved);
        runtime_error(I, "load: error in '%s': %s", path, saved);
    }
    return val_null();
}

static Value bi_load(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    return run_file(I, args[0], /*as_script=*/false, /*quiet=*/true);
}

/* run("file.cz") | run("file.cz", "quiet") */
static Value bi_run(Interp *I, Value *args, uint32_t n)
{
    if (n == 2 && !is_quiet_opt(args[1]))
        runtime_error(I, "run: the second argument can only be \"quiet\"");
    return run_file(I, args[0], /*as_script=*/true, n == 2);
}

/* ------------------------------------------------------------------ */
/* solvers: fzero, fminbnd, integral (call back into the language)     */
/* ------------------------------------------------------------------ */

Value call_value(Interp *I, Value callee, Value *args, uint32_t n);
static double want_real(Interp *I, Value v, const char *who);   /* defined in the special-functions section */
static Value record2(const char *k1, Value v1, const char *k2, Value v2);
static Value record3(const char *k1, Value v1, const char *k2, Value v2, const char *k3, Value v3);
static Value record4(const char *k1, Value v1, const char *k2, Value v2,
                     const char *k3, Value v3, const char *k4, Value v4);

/* Evaluate a user function at x; require a real scalar back. */
static double call_f1(Interp *I, Value f, double x, const char *who)
{
    Value arg = val_float(x);
    Value r = call_value(I, f, &arg, 1);
    if (r.kind == VAL_INT)   return (double)r.as.i;
    if (r.kind == VAL_FLOAT) return r.as.f;
    ValueKind k = r.kind;
    value_release(r);
    runtime_error(I, "%s: f(x) must return a real scalar, got %s", who, type_name(k));
}

static void want_callable(Interp *I, Value f, const char *who)
{
    if (f.kind != VAL_CLOSURE && f.kind != VAL_BUILTIN)
        runtime_error(I, "%s: expected a function, got %s", who, type_name(f.kind));
}

/* Brent's zeroin: root of f in [a, b], f(a) and f(b) of opposite sign. */
static Value bi_fzero(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value f = args[0];
    want_callable(I, f, "fzero");
    double a = want_real(I, args[1], "fzero"), b = want_real(I, args[2], "fzero");
    if (!(a < b)) runtime_error(I, "fzero: needs a < b");
    double fa = call_f1(I, f, a, "fzero"), fb = call_f1(I, f, b, "fzero");
    if (fa == 0.0) return val_float(a);
    if (fb == 0.0) return val_float(b);
    if ((fa > 0) == (fb > 0))
        runtime_error(I, "fzero: f(a) and f(b) must have opposite signs (f(%g) = %g, f(%g) = %g)", a, fa, b, fb);
    double c = a, fc = fa, d = b - a, e = d;
    for (int iter = 0; iter < 200; iter++) {
        if (fabs(fc) < fabs(fb)) { a = b; b = c; c = a; fa = fb; fb = fc; fc = fa; }
        double tol = 2.0 * DBL_EPSILON * fabs(b) + 1e-14;
        double m = 0.5 * (c - b);
        if (fabs(m) <= tol || fb == 0.0) return val_float(b);
        if (fabs(e) < tol || fabs(fa) <= fabs(fb)) { d = m; e = m; }
        else {
            double p, q, r_, s_ = fb / fa;
            if (a == c) { p = 2.0 * m * s_; q = 1.0 - s_; }
            else {
                q = fa / fc; r_ = fb / fc;
                p = s_ * (2.0 * m * q * (q - r_) - (b - a) * (r_ - 1.0));
                q = (q - 1.0) * (r_ - 1.0) * (s_ - 1.0);
            }
            if (p > 0) q = -q; else p = -p;
            if (2.0 * p < 3.0 * m * q - fabs(tol * q) && p < fabs(0.5 * e * q)) { e = d; d = p / q; }
            else { d = m; e = m; }
        }
        a = b; fa = fb;
        b += (fabs(d) > tol) ? d : (m > 0 ? tol : -tol);
        fb = call_f1(I, f, b, "fzero");
        if ((fb > 0) == (fc > 0)) { c = a; fc = fa; d = b - a; e = d; }
    }
    runtime_error(I, "fzero: did not converge in 200 iterations");
}

/* Brent's localmin: minimum of f on [a, b]; returns {x, fx}. */
static Value bi_fminbnd(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value f = args[0];
    want_callable(I, f, "fminbnd");
    double a = want_real(I, args[1], "fminbnd"), b = want_real(I, args[2], "fminbnd");
    if (!(a < b)) runtime_error(I, "fminbnd: needs a < b");
    const double gold = 0.5 * (3.0 - sqrt(5.0));
    double x = a + gold * (b - a), w = x, v = x;
    double fx = call_f1(I, f, x, "fminbnd"), fw = fx, fv = fx;
    double d = 0.0, e = 0.0;
    for (int iter = 0; iter < 500; iter++) {
        double m = 0.5 * (a + b);
        double tol = sqrt(DBL_EPSILON) * fabs(x) + 1e-12, t2 = 2.0 * tol;
        if (fabs(x - m) <= t2 - 0.5 * (b - a))
            return record2("x", val_float(x), "fx", val_float(fx));
        double p = 0, q = 0, r_ = 0;
        if (fabs(e) > tol) {                          /* try parabolic */
            r_ = (x - w) * (fx - fv);
            q = (x - v) * (fx - fw);
            p = (x - v) * q - (x - w) * r_;
            q = 2.0 * (q - r_);
            if (q > 0) p = -p; else q = -q;
            r_ = e; e = d;
        }
        if (fabs(p) < fabs(0.5 * q * r_) && p > q * (a - x) && p < q * (b - x)) {
            d = p / q;
            double u = x + d;
            if (u - a < t2 || b - u < t2) d = (x < m) ? tol : -tol;
        } else {
            e = (x < m) ? b - x : a - x;
            d = gold * e;
        }
        double u = (fabs(d) >= tol) ? x + d : x + ((d > 0) ? tol : -tol);
        double fu = call_f1(I, f, u, "fminbnd");
        if (fu <= fx) {
            if (u < x) b = x; else a = x;
            v = w; fv = fw; w = x; fw = fx; x = u; fx = fu;
        } else {
            if (u < x) a = u; else b = u;
            if (fu <= fw || w == x)           { v = w; fv = fw; w = u; fw = fu; }
            else if (fu <= fv || v == x || v == w) { v = u; fv = fu; }
        }
    }
    runtime_error(I, "fminbnd: did not converge in 500 iterations");
}

/* The integrand may be complex (0.2.24); *cplx says that it was, somewhere. */
static Cplx call_fz(Interp *I, Value f, double x, bool *cplx)
{
    Value arg = val_float(x);
    Value r = call_value(I, f, &arg, 1);
    if (r.kind == VAL_INT || r.kind == VAL_FLOAT || r.kind == VAL_COMPLEX) {
        if (r.kind == VAL_COMPLEX) *cplx = true;
        return as_cplx(r);
    }
    ValueKind k = r.kind;
    value_release(r);
    runtime_error(I, "integral: f(x) must return a real or complex scalar, got %s", type_name(k));
}
/* Simpson's rule on an interval of length h, one part at a time */
static double simpson1(double h, double l, double m, double r) { return h / 6.0 * (l + 4.0 * m + r); }
static Cplx simpson(double h, Cplx l, Cplx m, Cplx r)
{
    return (Cplx){ simpson1(h, l.re, m.re, r.re), simpson1(h, l.im, m.im, r.im) };
}

/* Adaptive Simpson with Richardson error estimate (|S2 - S1| / 15). */
static Cplx simpson_rec(Interp *I, Value f, double a, Cplx fa2, double m, Cplx fm,
                        double b, Cplx fb2, Cplx whole, double tol, int depth, bool *cplx)
{
    if (depth > 60)
        runtime_error(I, "integral: failed to converge (singular or wildly oscillatory integrand?)");
    double lm = 0.5 * (a + m), rm = 0.5 * (m + b);
    Cplx flm = call_fz(I, f, lm, cplx), frm = call_fz(I, f, rm, cplx);
    Cplx left = simpson(m - a, fa2, flm, fm), right = simpson(b - m, fm, frm, fb2);
    Cplx delta = { left.re + right.re - whole.re, left.im + right.im - whole.im };
    if (hypot(delta.re, delta.im) <= 15.0 * tol)
        return (Cplx){ left.re + right.re + delta.re / 15.0, left.im + right.im + delta.im / 15.0 };
    Cplx l = simpson_rec(I, f, a, fa2, lm, flm, m, fm, left,  0.5 * tol, depth + 1, cplx);
    Cplx r = simpson_rec(I, f, m, fm, rm, frm, b, fb2, right, 0.5 * tol, depth + 1, cplx);
    return (Cplx){ l.re + r.re, l.im + r.im };
}

/* integral(f, a, b[, tol]) — finite limits; default abstol 1e-10. */
static Value bi_integral(Interp *I, Value *args, uint32_t n)
{
    Value f = args[0];
    want_callable(I, f, "integral");
    double a = want_real(I, args[1], "integral"), b = want_real(I, args[2], "integral");
    if (isinf(a) || isinf(b) || isnan(a) || isnan(b))
        runtime_error(I, "integral: limits must be finite (transform an infinite domain first)");
    double tol = 1e-10;
    if (n >= 4) {
        tol = want_real(I, args[3], "integral");
        if (!(tol > 0)) runtime_error(I, "integral: tol must be positive");
    }
    if (a == b) return val_float(0.0);
    double sgn = 1.0;
    if (a > b) { double t = a; a = b; b = t; sgn = -1.0; }
    bool cplx = false;
    Cplx fa2 = call_fz(I, f, a, &cplx), fb2 = call_fz(I, f, b, &cplx);
    /* Launch from a golden-section split, not the midpoint: a symmetric
     * integrand whose zeros sit at a, m, b and the quarter points (e.g.
     * x sin 2x on [-pi, pi]) makes the classic midpoint launch see 0 = 0
     * and converge on garbage. No simple symmetry survives 1/phi. */
    double c  = a + (b - a) * 0.6180339887498949;
    Cplx fc = call_fz(I, f, c, &cplx);
    double m1 = 0.5 * (a + c), m2 = 0.5 * (c + b);
    Cplx fm1 = call_fz(I, f, m1, &cplx), fm2 = call_fz(I, f, m2, &cplx);
    Cplx w1 = simpson(c - a, fa2, fm1, fc), w2 = simpson(b - c, fc, fm2, fb2);
    Cplx s1 = simpson_rec(I, f, a, fa2, m1, fm1, c, fc, w1, 0.5 * tol, 0, &cplx);
    Cplx s2 = simpson_rec(I, f, c, fc, m2, fm2, b, fb2, w2, 0.5 * tol, 0, &cplx);
    double re = sgn * (s1.re + s2.re), im = sgn * (s1.im + s2.im);
    return cplx ? val_complex(re, im) : val_float(re);
}

/* ------------------------------------------------------------------ */
/* data file I/O: readcsv / writecsv / readtable                       */
/* ------------------------------------------------------------------ */

static Value rec_field(RecObj *r, const char *name);   /* defined with plotting */

static const char *want_str(Interp *I, Value v, const char *who)
{
    if (v.kind != VAL_STRING) runtime_error(I, "%s: expected a filename string, got %s", who, type_name(v.kind));
    return as_str(v)->data;   /* StrObj data is NUL-terminated */
}

/* Split one CSV line in place; returns field count, fields[] point into line. */
/* Split one CSV line in place. Quote-aware (RFC-4180-lite): a cell starting
 * with '"' runs to its closing quote; delimiters inside are literal and ""
 * is a literal quote. Quoted cells are rewritten in place without the
 * surrounding quotes and with doubled quotes collapsed. */
static uint32_t csv_split(char *line, char delim, char **fields, uint32_t max)
{
    uint32_t n = 0;
    char *p = line;
    while (n < max) {
        if (*p == '"') {                              /* quoted cell */
            char *w = p;                              /* rewrite window start */
            fields[n++] = w;
            p++;                                      /* past opening quote */
            while (*p) {
                if (*p == '"' && p[1] == '"') { *w++ = '"'; p += 2; }
                else if (*p == '"')           { p++; break; }
                else                          *w++ = *p++;
            }
            bool more = (*p == delim);
            *w = '\0';
            if (!more) break;
            p++;                                      /* past the delimiter */
        } else {
            fields[n++] = p;
            while (*p && *p != delim) p++;
            if (*p != delim) break;
            *p++ = '\0';
        }
    }
    return n;
}

/* Parse one cell: empty/whitespace -> nan; else full strtod or error. */
static double csv_cell(Interp *I, const char *cell, size_t row, uint32_t col, const char *who)
{
    const char *p = cell;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0') return NAN;                       /* missing value */
    if ((p[0] == 'N' || p[0] == 'n') &&               /* NA / NaN / nan cells */
        ((p[1] == 'A' && (p[2] == '\0' || p[2] == ' ')) ||
         ((p[1] == 'a' || p[1] == 'A') && (p[2] == 'N' || p[2] == 'n') &&
          (p[3] == '\0' || p[3] == ' '))))
        return NAN;                                   /* entry 15: holes read as NaN */
    char *end;
    double v = strtod(p, &end);
    while (*end == ' ' || *end == '\t') end++;
    if (*end != '\0')
        runtime_error(I, "%s: row %zu, column %u: '%s' is not numeric", who, row, col, cell);
    return v;
}

typedef struct { char **lines; size_t n; char *buf; } CsvLines;

/* Read the whole file into NUL-terminated lines, CRLF-tolerant, blank lines
 * skipped. Caller frees lines[0] (one block) and lines. */
static CsvLines csv_read_lines(Interp *I, const char *path, const char *who)
{
    FILE *f = fopen_asset(path);                 /* cwd, exe dir, installed share */
    if (!f) runtime_error(I, "%s: cannot open '%s': %s", who, path, strerror(errno));
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz < 0) { fclose(f); runtime_error(I, "%s: cannot read '%s'", who, path); }
    if (sz > (1L << 30)) { fclose(f); runtime_error(I, "%s: '%s' is larger than 1 GiB", who, path); }
    rewind(f);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) abort();
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[got] = '\0';
    size_t cap = 256, n = 0;
    char **lines = malloc(cap * sizeof *lines);
    if (!lines) abort();
    char *p = buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        char *endp = nl ? nl : p + strlen(p);
        if (endp > p && endp[-1] == '\r') endp[-1] = '\0';
        if (nl) *nl = '\0';
        if (*p != '\0') {                              /* skip blank lines */
            if (n == cap) { cap *= 2; lines = realloc(lines, cap * sizeof *lines); if (!lines) abort(); }
            lines[n++] = p;
        }
        p = nl ? nl + 1 : endp;
    }
    if (n == 0) { free(buf); free(lines); runtime_error(I, "%s: '%s' is empty", who, path); }
    return (CsvLines){ lines, n, buf };
}

static void csv_free(CsvLines *c) { free(c->buf); free(c->lines); }

/* Shared option extraction: {delim = ";", skip = n}. */
static void csv_opts(Interp *I, Value opts, char *delim, int64_t *skip, const char *who)
{
    *delim = ','; *skip = 0;
    if (opts.kind == VAL_NULL) return;
    if (opts.kind != VAL_RECORD) runtime_error(I, "%s: options must be a record", who);
    RecObj *o = as_rec(opts);
    Value v;
    if ((v = rec_field(o, "delim")).kind != VAL_NULL) {
        if (v.kind != VAL_STRING || as_str(v)->len != 1)
            runtime_error(I, "%s: delim must be a single-character string", who);
        *delim = as_str(v)->data[0];
    }
    if ((v = rec_field(o, "skip")).kind != VAL_NULL) {
        if (v.kind != VAL_INT || v.as.i < 0) runtime_error(I, "%s: skip must be a non-negative integer", who);
        *skip = v.as.i;
    }
}

#define CSV_MAX_COLS 100000

/* readcsv(file[, opts]) -> Float matrix; empty cells are nan. */
static Value bi_readcsv(Interp *I, Value *args, uint32_t n)
{
    const char *path = want_str(I, args[0], "readcsv");
    char delim; int64_t skip;
    csv_opts(I, n >= 2 ? args[1] : val_null(), &delim, &skip, "readcsv");
    CsvLines c = csv_read_lines(I, path, "readcsv");
    static_assert(sizeof(Value) <= 40, "Value copied in setjmp handler (40: the hyper-dual immediate is four doubles — boxing it would put refcount churn in every arithmetic op, the worse trade; the volatile-memcpy pattern is size-safe)");
    volatile Value out_v = { 0 };                      /* volatile: written after setjmp */
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        Value o; memcpy(&o, (const void *)&out_v, sizeof o);
        if (o.kind != VAL_NULL) value_release(o);
        csv_free(&c); memcpy(I->jmp, saved, sizeof(jmp_buf)); longjmp(I->jmp, 1);
    }
    if ((size_t)skip >= c.n) runtime_error(I, "readcsv: skip = %lld leaves no data", (long long)skip);
    size_t first = (size_t)skip, rows = c.n - first;
    static char *fields[CSV_MAX_COLS];
    uint32_t cols = csv_split(c.lines[first], delim, fields, CSV_MAX_COLS);
    if ((double)rows * cols > 1e8) runtime_error(I, "readcsv: '%s' is too large (%zu x %u)", path, rows, cols);
    Value out = val_array(ELT_FLOAT, (uint32_t)rows, cols);
    memcpy((void *)&out_v, &out, sizeof out);
    double *od = (double *)as_arr(out)->data;
    for (uint32_t j = 0; j < cols; j++) od[j] = csv_cell(I, fields[j], first + 1, j + 1, "readcsv");
    for (size_t r = 1; r < rows; r++) {
        uint32_t k = csv_split(c.lines[first + r], delim, fields, CSV_MAX_COLS);
        if (k != cols)
            runtime_error(I, "readcsv: row %zu has %u fields, expected %u", first + r + 1, k, cols);
        for (uint32_t j = 0; j < cols; j++)
            od[r * cols + j] = csv_cell(I, fields[j], first + r + 1, j + 1, "readcsv");
    }
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    csv_free(&c);
    return out;
}

/* Sanitize a header cell into a record key: lowercase, [a-z0-9_], leading
 * digit prefixed, empty -> cN. Returns strdup'd string. */
static char *csv_key(const char *cell, uint32_t idx)
{
    while (*cell == ' ' || *cell == '\t' || *cell == '"') cell++;
    size_t len = strlen(cell);
    while (len && (cell[len-1] == ' ' || cell[len-1] == '\t' || cell[len-1] == '"')) len--;
    char *k = malloc(len + 8);
    if (!k) abort();
    size_t w = 0;
    for (size_t i = 0; i < len; i++) {
        char ch = cell[i];
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) k[w++] = ch;
        else if (w && k[w-1] != '_') k[w++] = '_';
    }
    while (w && k[w-1] == '_') w--;
    if (w == 0) { snprintf(k, len + 8, "c%u", idx + 1); return k; }
    if (k[0] >= '0' && k[0] <= '9') { memmove(k + 1, k, w); k[0] = 'c'; w++; }
    k[w] = '\0';
    return k;
}

/* readtable(file[, opts]) -> record of column vectors, keys from the header. */
static Value bi_readtable(Interp *I, Value *args, uint32_t n)
{
    const char *path = want_str(I, args[0], "readtable");
    char delim; int64_t skip;
    csv_opts(I, n >= 2 ? args[1] : val_null(), &delim, &skip, "readtable");
    CsvLines c = csv_read_lines(I, path, "readtable");
    /* volatile: these are written after setjmp and read in the handler —
     * without it -O2 register-caches them and longjmp restores garbage */
    char **volatile keys = nullptr;
    volatile uint32_t cols = 0;
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        char **k = keys;
        if (k) { for (uint32_t j = 0; j < cols; j++) free(k[j]); free(k); }
        csv_free(&c); memcpy(I->jmp, saved, sizeof(jmp_buf)); longjmp(I->jmp, 1);
    }
    if ((size_t)skip + 1 >= c.n + (c.n ? 0 : 1) && (size_t)skip + 1 > c.n)
        runtime_error(I, "readtable: skip = %lld leaves no header", (long long)skip);
    size_t hline = (size_t)skip;
    if (hline + 1 > c.n) runtime_error(I, "readtable: no data rows after the header");
    static char *fields[CSV_MAX_COLS];
    cols = csv_split(c.lines[hline], delim, fields, CSV_MAX_COLS);
    size_t rows = c.n - hline - 1;
    if (rows == 0) runtime_error(I, "readtable: no data rows after the header");
    if ((double)rows * cols > 1e8) runtime_error(I, "readtable: '%s' is too large", path);
    keys = calloc(cols, sizeof *keys);
    if (!keys) abort();
    for (uint32_t j = 0; j < cols; j++) {
        keys[j] = csv_key(fields[j], j);
        for (uint32_t i = 0; i < j; i++)              /* dedupe: append _2, _3, ... */
            if (strcmp(keys[i], keys[j]) == 0) {
                char *nk = malloc(strlen(keys[j]) + 12);
                if (!nk) abort();
                snprintf(nk, strlen(keys[j]) + 12, "%s_%u", keys[j], j + 1);
                free(keys[j]); keys[j] = nk;
                break;
            }
    }
    /* Pass 1: classify each column. Any non-empty cell that does not parse
     * fully as a number makes the whole column a String column. Because the
     * split lines are consumed by csv_split in place, classification works on
     * a scratch copy of each line. */
    bool *is_str = calloc(cols, sizeof *is_str);
    bool *is_date = calloc(cols, sizeof *is_date);
    bool *seen_num = calloc(cols, sizeof *seen_num);
    if (!is_date || !seen_num) abort();
    if (!is_str) abort();
    for (size_t r = 0; r < rows; r++) {
        char *scratch = strdup(c.lines[hline + 1 + r]);
        if (!scratch) abort();
        uint32_t k = csv_split(scratch, delim, fields, CSV_MAX_COLS);
        if (k != cols) {
            free(scratch); free(is_str);
            runtime_error(I, "readtable: row %zu has %u fields, expected %u", hline + r + 2, k, cols);
        }
        for (uint32_t j = 0; j < cols; j++) {
            if (is_str[j]) continue;
            const char *p = fields[j];
            while (*p == ' ' || *p == '\t') p++;
            if (*p == '\0') continue;                 /* empty: nan for numeric, "" for string */
            double dv;
            if (parse_iso_date(p, (uint32_t)strlen(p), &dv)) {
                if (!is_date[j] && seen_num[j]) is_str[j] = true;   /* mixed column */
                else is_date[j] = true;
                continue;
            }
            if (is_date[j]) { is_str[j] = true; continue; }
            char *end;
            strtod(p, &end);
            while (*end == ' ' || *end == '\t') end++;
            if (*end != '\0') is_str[j] = true;
            else seen_num[j] = true;
        }
        free(scratch);
    }
    /* Pass 2: allocate typed columns and fill. */
    Value *colv = calloc(cols, sizeof *colv);
    if (!colv) abort();
    for (uint32_t j = 0; j < cols; j++)
        colv[j] = val_array(is_str[j] ? ELT_STRING :
                            is_date[j] ? ELT_DATE : ELT_FLOAT, (uint32_t)rows, 1);
    for (size_t r = 0; r < rows; r++) {
        csv_split(c.lines[hline + 1 + r], delim, fields, CSV_MAX_COLS);
        for (uint32_t j = 0; j < cols; j++) {
            const char *cell = fields[j];
            if (is_str[j]) {
                Value sv = val_string(cell, (uint32_t)strlen(cell));
                arr_set(as_arr(colv[j]), r, sv);       /* arr_set retains */
                value_release(sv);
            } else {
                const char *p = cell;
                while (*p == ' ' || *p == '\t') p++;
                double v;
                if (*p == '\0') v = NAN;
                else if (is_date[j]) {
                    if (!parse_iso_date(p, (uint32_t)strlen(p), &v)) v = NAN;
                } else v = csv_cell(I, cell, r + 1, j + 1, "readtable");
                ((double *)as_arr(colv[j])->data)[r] = v;
            }
        }
    }
    free(is_str); free(is_date); free(seen_num);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    Value rec = val_record(cols);
    RecObj *o = as_rec(rec);
    o->owns_keys = true;
    for (uint32_t j = 0; j < cols; j++) {
        o->keys[j] = keys[j];
        o->keylens[j] = (uint32_t)strlen(keys[j]);
        o->vals[j] = colv[j];
    }
    free(keys); free(colv);
    csv_free(&c);
    return rec;
}

/* writecsv(file, A[, opts]) -> null; full-precision %.17g, Int stays integral. */
static Value bi_writecsv(Interp *I, Value *args, uint32_t n)
{
    const char *path = want_str(I, args[0], "writecsv");
    Value av = args[1];
    char delim; int64_t skip;
    csv_opts(I, n >= 3 ? args[2] : val_null(), &delim, &skip, "writecsv");
    if (!is_array(av) && !is_num(av)) runtime_error(I, "writecsv: expected a matrix, got %s", type_name(av.kind));
    if (is_num(av)) runtime_error(I, "writecsv: expected a matrix (wrap a scalar as [x])");
    ArrObj *a = as_arr(av);
    if (a->elt == ELT_COMPLEX) runtime_error(I, "writecsv: complex matrices are not CSV-representable");

    FILE *f = fopen(path, "wb");
    if (!f) runtime_error(I, "writecsv: cannot open '%s': %s", path, strerror(errno));
    for (uint32_t r = 0; r < a->rows; r++) {
        for (uint32_t col = 0; col < a->cols; col++) {
            if (col) fputc(delim, f);
            Value e = arr_get(a, (size_t)r * a->cols + col);
            if (e.kind == VAL_INT)       fprintf(f, "%lld", (long long)e.as.i);
            else if (e.kind == VAL_BOOL) fprintf(f, "%d", e.as.b ? 1 : 0);
            else if (e.kind == VAL_STRING) {
                StrObj *sv = as_str(e);
                bool q = memchr(sv->data, delim, sv->len) || memchr(sv->data, '"', sv->len)
                      || memchr(sv->data, '\n', sv->len);
                if (q) {
                    fputc('"', f);
                    for (uint32_t i2 = 0; i2 < sv->len; i2++) {
                        if (sv->data[i2] == '"') fputc('"', f);   /* CSV doubles quotes */
                        fputc(sv->data[i2], f);
                    }
                    fputc('"', f);
                } else fwrite(sv->data, 1, sv->len, f);
            }
            else                         fprintf(f, "%.17g", e.as.f);
        }
        fputc('\n', f);
    }
    if (fclose(f) != 0) runtime_error(I, "writecsv: write to '%s' failed: %s", path, strerror(errno));
    return val_null();
}

/* ------------------------------------------------------------------ */
/* plotting (gnuplot, out of process)                                  */
/* ------------------------------------------------------------------ */

/* Look up a record field; null Value if absent. */
static Value rec_field(RecObj *r, const char *name)
{
    size_t len = strlen(name);
    for (uint32_t i = 0; i < r->count; i++)
        if (r->keylens[i] == len && memcmp(r->keys[i], name, len) == 0)
            return r->vals[i];
    return val_null();
}

/* Write s into gnuplot double quotes, escaping " and backslash. */
static void gp_qstr(FILE *g, const char *s, uint32_t len)
{
    fputc('"', g);
    for (uint32_t i = 0; i < len; i++) {
        char c = s[i];
        if (c == '"' || c == '\\') fputc('\\', g);
        if ((unsigned char)c >= 0x20 || c == '\t') fputc(c, g);
    }
    fputc('"', g);
}

/* ------------------------------------------------------------------ */
/* ASCII plotting: the terminal backend, selected natively by           */
/* COZY_PLOT_TERM=ascii (a missing gnuplot is an error, not a       */
/* silent fallback); in the browser it is reachable only if the page    */
/* sets a non-svg COZY_PLOT_TERM (the browser DEFAULT is the SVG    */
/* backend below — dispatch tries svg first). Renders into vout().      */

static Value gp_label(RecObj *o, uint32_t k);

static bool plot_is_ascii(void)
{
#ifdef __EMSCRIPTEN__
    return true;                                  /* no subprocesses in the browser */
#else
    const char *t = getenv("COZY_PLOT_TERM");
    return t && strcmp(t, "ascii") == 0;
#endif
}

/* Optional string field for titles/labels; returns nullptr if absent. */
static const char *ascii_optstr(Value opts, const char *key, uint32_t *len)
{
    if (opts.kind != VAL_RECORD) return nullptr;
    Value v = rec_field(as_rec(opts), key);
    if (v.kind != VAL_STRING) return nullptr;
    *len = as_str(v)->len;
    return as_str(v)->data;
}

#define ASCII_W 64
#define ASCII_H 18

/* Line/scatter plot. get(series, k) yields the k-th y of a series. */
/* ------------------------------------------------------------------ */
/* SVG plot backend. Selected by COZY_PLOT_TERM=svg natively and by */
/* default in the browser, where a JS hook (Module.cozyPlot) shows  */
/* each written file. Structure borrowed from tea's graph.c.            */
/* ------------------------------------------------------------------ */
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

static bool plot_is_svg(void)
{
#ifdef __EMSCRIPTEN__
    const char *t = getenv("COZY_PLOT_TERM");
    return !t || strcmp(t, "svg") == 0;           /* browser default */
#else
    const char *t = getenv("COZY_PLOT_TERM");
    return t && strcmp(t, "svg") == 0;
#endif
}

static int g_svg_plot_no;

/* a host that shows plots itself (cozy-qt) is told of each file written */
void (*cozy_plot_hook)(const char *fname) = nullptr;

static void svg_announce(const char *fname)
{
    fprintf(vout(), "(plot written: %s)\n", fname);
    if (cozy_plot_hook) cozy_plot_hook(fname);
#ifdef __EMSCRIPTEN__
    EM_ASM({ if (Module.cozyPlot) Module.cozyPlot(UTF8ToString($0)); }, fname);
#endif
}

static void svg_esc(FILE *o, const char *s, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        switch (s[i]) {
        case '&': fputs("&amp;", o); break;
        case '<': fputs("&lt;", o); break;
        case '>': fputs("&gt;", o); break;
        default:  fputc(s[i], o);
        }
}

/* 1-2-5 "nice" tick step for a span */
static double svg_nice_step(double span, int target)
{
    double raw = span / (target > 0 ? target : 5);
    double mag = pow(10, floor(log10(raw)));
    double r = raw / mag;
    return (r < 1.5 ? 1 : r < 3.5 ? 2 : r < 7.5 ? 5 : 10) * mag;
}

static const char *svg_palette(uint32_t s)
{
    static const char *pal[] = { "#58a6ff", "#ff7b72", "#3fb950", "#bc8cff",
                                 "#ff7f0e", "#8c564b", "#17becf", "#7f7f7f" };
    return pal[s % 8];
}

#define SVG_W 720
#define SVG_H 440
#define SVG_ML 62
#define SVG_MR 18
#define SVG_MT 40
#define SVG_MB 52

/* One x-axis tick label: plain %g, or — on a Date axis (entry 16's
 * residue) — a calendar form whose grain follows the span: years past
 * ~3y, year-month past ~4 months, full dates below. */
static void plot_xtick(char *b, size_t cap, double v, bool xdate, double span)
{
    if (!xdate) { snprintf(b, cap, "%g", v); return; }
    int64_t Y2, M2, D2;
    civil_from_days(v, &Y2, &M2, &D2, NULL);
    if (span > 1100.0)     snprintf(b, cap, "%04lld", (long long)Y2);
    else if (span > 120.0) snprintf(b, cap, "%04lld-%02lld", (long long)Y2, (long long)M2);
    else                   snprintf(b, cap, "%04lld-%02lld-%02lld",
                                    (long long)Y2, (long long)M2, (long long)D2);
}

static void svg_frame(FILE *o, double xmin, double xmax, double ymin, double ymax,
                      const char *title, uint32_t tlen,
                      const char *xl, uint32_t xllen, const char *yl, uint32_t yllen,
                      bool xdate)
{
    const int PW = SVG_W - SVG_ML - SVG_MR, PH = SVG_H - SVG_MT - SVG_MB;
    fprintf(o, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\" "
               "viewBox=\"0 0 %d %d\" font-family=\"Helvetica,Arial,sans-serif\">\n",
            SVG_W, SVG_H, SVG_W, SVG_H);
    fprintf(o, "<rect width=\"%d\" height=\"%d\" fill=\"#0d1117\"/>\n", SVG_W, SVG_H);
    fprintf(o, "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" fill=\"none\" "
               "stroke=\"#8b98a9\" stroke-width=\"1\"/>\n", SVG_ML, SVG_MT, PW, PH);
    double xs = svg_nice_step(xmax - xmin, 6), ys = svg_nice_step(ymax - ymin, 5);
    for (double v = ceil(xmin / xs) * xs; v <= xmax + 1e-12 * xs; v += xs) {
        double X = SVG_ML + (v - xmin) / (xmax - xmin) * PW;
        fprintf(o, "<line x1=\"%.2f\" y1=\"%d\" x2=\"%.2f\" y2=\"%d\" stroke=\"#1e2633\"/>\n",
                X, SVG_MT, X, SVG_MT + PH);
        char tl[32]; plot_xtick(tl, sizeof tl, v, xdate, xmax - xmin);
        fprintf(o, "<text x=\"%.2f\" y=\"%d\" text-anchor=\"middle\" font-size=\"12\" fill=\"#c6cdd8\">%s</text>\n",
                X, SVG_MT + PH + 18, tl);
    }
    for (double v = ceil(ymin / ys) * ys; v <= ymax + 1e-12 * ys; v += ys) {
        double Y = SVG_MT + PH - (v - ymin) / (ymax - ymin) * PH;
        fprintf(o, "<line x1=\"%d\" y1=\"%.2f\" x2=\"%d\" y2=\"%.2f\" stroke=\"#1e2633\"/>\n",
                SVG_ML, Y, SVG_ML + PW, Y);
        fprintf(o, "<text x=\"%d\" y=\"%.2f\" text-anchor=\"end\" dominant-baseline=\"middle\" fill=\"#c6cdd8\" "
                   "font-size=\"12\">%g</text>\n", SVG_ML - 8, Y, v);
    }
    if (title) {
        fprintf(o, "<text x=\"%d\" y=\"24\" text-anchor=\"middle\" font-size=\"15\" font-weight=\"bold\" fill=\"#e6edf3\">",
                SVG_W / 2);
        svg_esc(o, title, tlen); fputs("</text>\n", o);
    }
    if (xl) {
        fprintf(o, "<text x=\"%d\" y=\"%d\" text-anchor=\"middle\" font-size=\"13\" fill=\"#c6cdd8\">",
                SVG_ML + PW / 2, SVG_H - 12);
        svg_esc(o, xl, xllen); fputs("</text>\n", o);
    }
    if (yl) {
        fprintf(o, "<text x=\"16\" y=\"%d\" text-anchor=\"middle\" font-size=\"13\" "
                   "transform=\"rotate(-90 16 %d)\">", SVG_MT + PH / 2, SVG_MT + PH / 2);
        svg_esc(o, yl, yllen); fputs("</text>\n", o);
    }
}

static void svg_plot_render(Interp *I, ArrObj *X, ArrObj *Y, bool yvec,
                            uint32_t npts, uint32_t nser, Value opts)
{
    double ymin = HUGE_VAL, ymax = -HUGE_VAL, xmin = HUGE_VAL, xmax = -HUGE_VAL;
    for (uint32_t s = 0; s < nser; s++)
        for (uint32_t k = 0; k < npts; k++) {
            double x = X ? as_double(arr_get(X, k)) : (double)(k + 1);
            double y = yvec ? as_double(arr_get(Y, k))
                            : as_double(arr_get(Y, (size_t)k * Y->cols + s));
            if (isfinite(y)) { if (y < ymin) ymin = y; if (y > ymax) ymax = y; }
            if (isfinite(x)) { if (x < xmin) xmin = x; if (x > xmax) xmax = x; }
        }
    if (!isfinite(ymin) || !isfinite(ymax)) runtime_error(I, "plot: no finite data to plot");
    if (ymax == ymin) { ymax += 0.5; ymin -= 0.5; }
    if (xmax == xmin) { xmax += 0.5; xmin -= 0.5; }
    double pad = (ymax - ymin) * 0.05; ymin -= pad; ymax += pad;

    char fname[64];
    snprintf(fname, sizeof fname,
#ifdef __EMSCRIPTEN__
             "/plot_%d.svg",
#else
             "plot_%d.svg",
#endif
             ++g_svg_plot_no);
    FILE *o = fopen(fname, "w");
    if (!o) { g_svg_plot_no--; runtime_error(I, "plot: cannot write %s", fname); }

    uint32_t tlen = 0, xllen = 0, yllen = 0, stlen = 0;
    const char *title = ascii_optstr(opts, "title", &tlen);
    const char *xl = ascii_optstr(opts, "xlabel", &xllen);
    const char *yl = ascii_optstr(opts, "ylabel", &yllen);
    const char *style = ascii_optstr(opts, "style", &stlen);
    /* Marker-family styles render as points in the svg/ascii backends.
     * gnuplot accepts a whole family (points, circles, dots) plus
     * abbreviations; match by substring so "circle" means the same thing
     * on every backend instead of silently becoming a line. */
    bool points_only = false;
    if (style)
        for (uint32_t si = 0; si + 2 < stlen && !points_only; si++)
            points_only = (stlen - si >= 5 && memcmp(style + si, "point", 5) == 0)
                       || (stlen - si >= 6 && memcmp(style + si, "circle", 6) == 0)
                       || (stlen - si >= 3 && memcmp(style + si, "dot", 3) == 0);

    svg_frame(o, xmin, xmax, ymin, ymax, title, tlen, xl, xllen, yl, yllen,
              X && X->elt == ELT_DATE);
    const int PW = SVG_W - SVG_ML - SVG_MR, PH = SVG_H - SVG_MT - SVG_MB;
    for (uint32_t s = 0; s < nser; s++) {
        const char *col = svg_palette(s);
        if (!points_only) {
            fprintf(o, "<polyline fill=\"none\" stroke=\"%s\" stroke-width=\"1.8\" points=\"", col);
            for (uint32_t k = 0; k < npts; k++) {
                double x = X ? as_double(arr_get(X, k)) : (double)(k + 1);
                double y = yvec ? as_double(arr_get(Y, k))
                                : as_double(arr_get(Y, (size_t)k * Y->cols + s));
                if (!isfinite(x) || !isfinite(y)) continue;
                fprintf(o, "%.2f,%.2f ",
                        SVG_ML + (x - xmin) / (xmax - xmin) * PW,
                        SVG_MT + PH - (y - ymin) / (ymax - ymin) * PH);
            }
            fputs("\"/>\n", o);
        } else {
            for (uint32_t k = 0; k < npts; k++) {
                double x = X ? as_double(arr_get(X, k)) : (double)(k + 1);
                double y = yvec ? as_double(arr_get(Y, k))
                                : as_double(arr_get(Y, (size_t)k * Y->cols + s));
                if (!isfinite(x) || !isfinite(y)) continue;
                fprintf(o, "<circle cx=\"%.2f\" cy=\"%.2f\" r=\"3\" fill=\"%s\"/>\n",
                        SVG_ML + (x - xmin) / (xmax - xmin) * PW,
                        SVG_MT + PH - (y - ymin) / (ymax - ymin) * PH, col);
            }
        }
        /* legend entry */
        Value lv = (opts.kind == VAL_RECORD) ? gp_label(as_rec(opts), s + 1) : val_null();
        double lx = SVG_ML + PW - 132, ly = SVG_MT + 16 + 18 * s;
        fprintf(o, "<line x1=\"%.1f\" y1=\"%.1f\" x2=\"%.1f\" y2=\"%.1f\" stroke=\"%s\" stroke-width=\"2\"/>\n",
                lx, ly - 4, lx + 22, ly - 4, col);
        fprintf(o, "<text x=\"%.1f\" y=\"%.1f\" font-size=\"12\" fill=\"#c6cdd8\">", lx + 28, ly);
        if (lv.kind == VAL_STRING) svg_esc(o, as_str(lv)->data, as_str(lv)->len);
        else fprintf(o, "series %u", s + 1);
        fputs("</text>\n", o);
    }
    fputs("</svg>\n", o);
    fclose(o);
    svg_announce(fname);
}

static void svg_hist_render(Interp *I, double lo, double w, uint32_t nb,
                            const uint64_t *cnt, Value opts)
{
    uint32_t cmax = 1;
    for (uint32_t b = 0; b < nb; b++) if (cnt[b] > cmax) cmax = cnt[b];
    char fname[64];
    snprintf(fname, sizeof fname,
#ifdef __EMSCRIPTEN__
             "/plot_%d.svg",
#else
             "plot_%d.svg",
#endif
             ++g_svg_plot_no);
    FILE *o = fopen(fname, "w");
    if (!o) { g_svg_plot_no--; runtime_error(I, "hist: cannot write %s", fname); }
    uint32_t tlen = 0, xllen = 0;
    const char *title = ascii_optstr(opts, "title", &tlen);
    const char *xl = ascii_optstr(opts, "xlabel", &xllen);
    svg_frame(o, lo, lo + w * nb, 0, (double)cmax * 1.05, title, tlen, xl, xllen, nullptr, 0, false);
    const int PW = SVG_W - SVG_ML - SVG_MR, PH = SVG_H - SVG_MT - SVG_MB;
    double xspan = w * nb, yspan = (double)cmax * 1.05;
    for (uint32_t b = 0; b < nb; b++) {
        double bx = SVG_ML + (b * w) / xspan * PW;
        double bw = w / xspan * PW;
        double bh = cnt[b] / yspan * PH;
        fprintf(o, "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" "
                   "fill=\"#58a6ff\" fill-opacity=\"0.65\" stroke=\"#79c0ff\"/>\n",
                bx + 0.5, SVG_MT + PH - bh, bw - 1.0, bh);
    }
    fputs("</svg>\n", o);
    fclose(o);
    svg_announce(fname);
}

static void ascii_plot_render(Interp *I, ArrObj *X, ArrObj *Y, bool yvec,
                              uint32_t npts, uint32_t nser, Value opts)
{
    FILE *o = vout();
    double ymin = HUGE_VAL, ymax = -HUGE_VAL, xmin = HUGE_VAL, xmax = -HUGE_VAL;
    for (uint32_t s = 0; s < nser; s++)
        for (uint32_t k = 0; k < npts; k++) {
            double x = X ? as_double(arr_get(X, k)) : (double)(k + 1);
            double y = yvec ? as_double(arr_get(Y, k))
                            : as_double(arr_get(Y, (size_t)k * Y->cols + s));
            if (isfinite(y)) { if (y < ymin) ymin = y; if (y > ymax) ymax = y; }
            if (isfinite(x)) { if (x < xmin) xmin = x; if (x > xmax) xmax = x; }
        }
    if (!isfinite(ymin) || !isfinite(ymax)) runtime_error(I, "plot: no finite data to plot");
    if (ymax == ymin) { ymax += 0.5; ymin -= 0.5; }
    if (xmax == xmin) { xmax += 0.5; xmin -= 0.5; }

    uint32_t tlen;
    const char *title = ascii_optstr(opts, "title", &tlen);
    if (title) fprintf(o, "  %.*s\n", (int)tlen, title);

    static const char marks[] = "*+x#o@%&";        /* per-series glyphs */
    char grid[ASCII_H][ASCII_W];
    for (uint32_t r = 0; r < ASCII_H; r++)
        for (uint32_t c = 0; c < ASCII_W; c++) grid[r][c] = ' ';

    for (uint32_t s = 0; s < nser; s++) {
        char m = marks[s % (sizeof marks - 1)];
        for (uint32_t k = 0; k < npts; k++) {
            double x = X ? as_double(arr_get(X, k)) : (double)(k + 1);
            double y = yvec ? as_double(arr_get(Y, k))
                            : as_double(arr_get(Y, (size_t)k * Y->cols + s));
            if (!isfinite(x) || !isfinite(y)) continue;
            uint32_t cx = (uint32_t)((x - xmin) / (xmax - xmin) * (ASCII_W - 1) + 0.5);
            uint32_t cy = (uint32_t)((y - ymin) / (ymax - ymin) * (ASCII_H - 1) + 0.5);
            if (cx >= ASCII_W) cx = ASCII_W - 1;
            if (cy >= ASCII_H) cy = ASCII_H - 1;
            grid[ASCII_H - 1 - cy][cx] = m;         /* row 0 is the top (ymax) */
        }
    }

    for (uint32_t r = 0; r < ASCII_H; r++) {
        double yv = ymax - (double)r / (ASCII_H - 1) * (ymax - ymin);
        fprintf(o, "%9.3g |", yv);                  /* y-axis tick + labels */
        for (uint32_t c = 0; c < ASCII_W; c++) fputc(grid[r][c], o);
        fputc('\n', o);
    }
    fputs("          +", o);
    for (uint32_t c = 0; c < ASCII_W; c++) fputc('-', o);
    fputc('\n', o);
    if (X && X->elt == ELT_DATE) {
        char lx[32], rx[32];
        plot_xtick(lx, sizeof lx, xmin, true, xmax - xmin);
        plot_xtick(rx, sizeof rx, xmax, true, xmax - xmin);
        fprintf(o, "           %-*s%*s\n", ASCII_W / 2, lx, ASCII_W / 2, rx);
    } else
        fprintf(o, "           %-*.4g%*.4g\n", ASCII_W / 2, xmin, ASCII_W / 2, xmax);

    if (nser > 1) {                                 /* legend for multi-series */
        for (uint32_t s = 0; s < nser; s++) {
            Value lv = gp_label(as_rec(opts), s + 1);
            fprintf(o, "  %c series %u", marks[s % (sizeof marks - 1)], s + 1);
            if (lv.kind == VAL_STRING) fprintf(o, " (%.*s)", (int)as_str(lv)->len, as_str(lv)->data);
            fputc('\n', o);
        }
    }
}

/* Horizontal-bar histogram from precomputed bin counts. */
static void ascii_hist_render(FILE *o, double lo, double w, int64_t nb,
                              const uint64_t *cnt, Value opts)
{
    uint32_t tlen;
    const char *title = ascii_optstr(opts, "title", &tlen);
    if (title) fprintf(o, "  %.*s\n", (int)tlen, title);
    uint64_t cmax = 1;
    for (int64_t b = 0; b < nb; b++) if (cnt[b] > cmax) cmax = cnt[b];
    const uint32_t BARW = 44;
    for (int64_t b = 0; b < nb; b++) {
        double centre = lo + (b + 0.5) * w;
        uint32_t len = (uint32_t)((double)cnt[b] / (double)cmax * BARW + 0.5);
        fprintf(o, "%9.3g |", centre);
        for (uint32_t i = 0; i < len; i++) fputc('#', o);
        fprintf(o, " %llu\n", (unsigned long long)cnt[b]);
    }
}

static FILE *gp_open(Interp *I)
{
    FILE *g = popen("gnuplot -persist 2>/dev/null", "w");
    if (!g) runtime_error(I, "plot: could not start gnuplot (set COZY_PLOT_TERM=ascii for a text plot)");
    const char *term = getenv("COZY_PLOT_TERM");
    if (term && *term) {
        fprintf(g, "set terminal %s\n", term);
        const char *out = getenv("COZY_PLOT_OUT");
        if (out && *out) fprintf(g, "set output '%s'\n", out);
    }
    return g;
}

static void gp_close(Interp *I, FILE *g)
{
    int rc = pclose(g);
    if (rc != 0)
        runtime_error(I, "plot: gnuplot failed (exit %d) — is gnuplot installed?",
                      rc == -1 ? -1 : WEXITSTATUS(rc));
}

/* A vector argument for plotting: any 1 x n / n x 1 real array. */
static ArrObj *want_vec(Interp *I, Value v, const char *who)
{
    if (!is_array(v)) runtime_error(I, "%s: expected a vector, got %s", who, type_name(v.kind));
    ArrObj *a = as_arr(v);
    if (a->rows != 1 && a->cols != 1) runtime_error(I, "%s: expected a vector, got %ux%u", who, a->rows, a->cols);
    if (a->elt == ELT_COMPLEX) runtime_error(I, "%s: complex data is not plottable directly (plot real/imag/abs)", who);
    if ((size_t)a->rows * a->cols == 0) runtime_error(I, "%s: empty data", who);
    return a;
}

/* Emit a "set xrange/yrange [lo:hi]" from a 2-element vector option. */
static void gp_range(Interp *I, FILE *g, const char *axis, Value v, const char *who)
{
    if (!is_array(v) || (size_t)as_arr(v)->rows * as_arr(v)->cols != 2 || as_arr(v)->elt == ELT_COMPLEX)
        runtime_error(I, "%s: %srange must be a 2-element vector [lo, hi]", who, axis);
    double lo = as_double(arr_get(as_arr(v), 0)), hi = as_double(arr_get(as_arr(v), 1));
    if (!(lo < hi)) runtime_error(I, "%s: %srange needs lo < hi", who, axis);
    fprintf(g, "set %srange [%.17g:%.17g]\n", axis, lo, hi);
}

/* Validate an options record before any gnuplot process exists, so option
 * errors cannot leak the popen stream. */
static void gp_check_range(Interp *I, Value v, const char *axis, const char *who)
{
    if (!is_array(v) || (size_t)as_arr(v)->rows * as_arr(v)->cols != 2 || as_arr(v)->elt == ELT_COMPLEX)
        runtime_error(I, "%s: %srange must be a 2-element vector [lo, hi]", who, axis);
    double lo = as_double(arr_get(as_arr(v), 0)), hi = as_double(arr_get(as_arr(v), 1));
    if (!(lo < hi)) runtime_error(I, "%s: %srange needs lo < hi", who, axis);
}
static void gp_check_opts(Interp *I, Value opts, const char *who)
{
    if (opts.kind != VAL_RECORD) return;
    RecObj *o = as_rec(opts);
    Value v;
    if ((v = rec_field(o, "xrange")).kind != VAL_NULL) gp_check_range(I, v, "x", who);
    if ((v = rec_field(o, "yrange")).kind != VAL_NULL) gp_check_range(I, v, "y", who);
    for (uint32_t i = 0; i < o->count; i++) {          /* label / label1..labelN */
        const char *k = o->keys[i];
        uint32_t kl = o->keylens[i];
        if (kl >= 5 && memcmp(k, "label", 5) == 0) {
            bool numeric_tail = true;
            for (uint32_t j = 5; j < kl; j++)
                if (k[j] < '0' || k[j] > '9') { numeric_tail = false; break; }
            if (numeric_tail && o->vals[i].kind != VAL_STRING)
                runtime_error(I, "%s: %.*s must be a string", who, (int)kl, k);
        }
    }
}

/* Legend label for series k (1-based): labelK, else label (k == 1), else null. */
static Value gp_label(RecObj *o, uint32_t k)
{
    Value la = rec_field(o, "labels");             /* {labels = ["a", "b", ...]} */
    if (la.kind == VAL_ARRAY && as_arr(la)->elt == ELT_STRING
        && k >= 1 && (size_t)k <= (size_t)as_arr(la)->rows * as_arr(la)->cols)
        return arr_get(as_arr(la), (size_t)k - 1);
    char key[16];
    snprintf(key, sizeof key, "label%u", k);
    Value v = rec_field(o, key);
    if (v.kind == VAL_STRING) return v;
    if (k == 1) {
        v = rec_field(o, "label");
        if (v.kind == VAL_STRING) return v;
    }
    return val_null();
}

/* Shared options record for plot/hist: title, xlabel, ylabel (strings);
 * logx, logy, grid (booleans); xrange, yrange ([lo, hi] vectors). */
static void gp_opts(Interp *I, FILE *g, Value opts)
{
    if (opts.kind != VAL_RECORD) return;
    RecObj *o = as_rec(opts);
    Value v;
    if ((v = rec_field(o, "title")).kind == VAL_STRING)  { fputs("set title ", g);  gp_qstr(g, as_str(v)->data, as_str(v)->len); fputc('\n', g); }
    if ((v = rec_field(o, "xlabel")).kind == VAL_STRING) { fputs("set xlabel ", g); gp_qstr(g, as_str(v)->data, as_str(v)->len); fputc('\n', g); }
    if ((v = rec_field(o, "ylabel")).kind == VAL_STRING) { fputs("set ylabel ", g); gp_qstr(g, as_str(v)->data, as_str(v)->len); fputc('\n', g); }
    if ((v = rec_field(o, "logx")).kind == VAL_BOOL && v.as.b) fputs("set logscale x\n", g);
    if ((v = rec_field(o, "logy")).kind == VAL_BOOL && v.as.b) fputs("set logscale y\n", g);
    if ((v = rec_field(o, "grid")).kind == VAL_BOOL && v.as.b) fputs("set grid\n", g);
    if ((v = rec_field(o, "xrange")).kind != VAL_NULL) gp_range(I, g, "x", v, "plot");
    if ((v = rec_field(o, "yrange")).kind != VAL_NULL) gp_range(I, g, "y", v, "plot");
}

/* plot(y) | plot(x, y) | plot(x, Y) — trailing string = style, trailing
 * record = {title, xlabel, ylabel, style, logx, logy, grid}. Y's columns
 * are separate series when Y is a matrix with matching rows. */
static Value bi_plot(Interp *I, Value *args, uint32_t n)
{
    Value opts = val_null(); const char *style = "lines"; uint32_t style_len = 5;
    if (n >= 2 && args[n-1].kind == VAL_STRING) {
        StrObj *s = as_str(args[n-1]);
        style = s->data; style_len = s->len; n--;
    } else if (n >= 2 && args[n-1].kind == VAL_RECORD) {
        opts = args[n-1]; n--;
        Value sv = rec_field(as_rec(opts), "style");
        if (sv.kind == VAL_STRING) { style = as_str(sv)->data; style_len = as_str(sv)->len; }
        else if (sv.kind != VAL_NULL) runtime_error(I, "plot: style must be a string");
    }
    if (n < 1 || n > 2) runtime_error(I, "plot: usage plot(y), plot(x, y), plot(x, Y[, style-or-opts])");

    ArrObj *X = nullptr, *Y;                      /* Y may be a matrix: columns are series */
    if (n == 2) X = want_vec(I, args[0], "plot");
    Value yv = args[n-1];
    if (!is_array(yv)) runtime_error(I, "plot: expected numeric data, got %s", type_name(yv.kind));
    Y = as_arr(yv);
    if (Y->elt == ELT_COMPLEX) runtime_error(I, "plot: complex data is not plottable directly");
    if (Y->elt == ELT_STRING) runtime_error(I, "plot: undefined for strings");
    if ((size_t)Y->rows * Y->cols == 0) runtime_error(I, "plot: empty data");

    bool yvec = (Y->rows == 1 || Y->cols == 1);
    uint32_t npts   = yvec ? Y->rows * Y->cols : Y->rows;
    uint32_t nser   = yvec ? 1 : Y->cols;
    if (X) {
        uint32_t xn = X->rows * X->cols;
        if (xn != npts) runtime_error(I, "plot: x has %u points but y has %u", xn, npts);
    }

    gp_check_opts(I, opts, "plot");
    if (plot_is_svg())   { svg_plot_render(I, X, Y, yvec, npts, nser, opts); return val_null(); }
    if (plot_is_ascii()) { ascii_plot_render(I, X, Y, yvec, npts, nser, opts); return val_null(); }
    FILE *g = gp_open(I);
    gp_opts(I, g, opts);
    if (X && X->elt == ELT_DATE) {                /* calendar xtics (entry 16) */
        double x0 = HUGE_VAL, x1 = -HUGE_VAL;
        for (uint32_t k = 0; k < npts; k++) {
            double xv = ((const double *)X->data)[k];
            if (isfinite(xv)) { if (xv < x0) x0 = xv; if (xv > x1) x1 = xv; }
        }
        if (x1 > x0) {
            fputs("set xtics (", g);
            for (int q = 0; q <= 4; q++) {
                double xv = x0 + (x1 - x0) * q / 4.0;
                char tl[32]; plot_xtick(tl, sizeof tl, xv, true, x1 - x0);
                fprintf(g, "%s\"%s\" %.17g", q ? ", " : "", tl, xv);
            }
            fputs(")\n", g);
        }
    }
    fputs("plot ", g);
    for (uint32_t s = 0; s < nser; s++) {
        if (s) fputs(", ", g);
        Value lv = (opts.kind == VAL_RECORD) ? gp_label(as_rec(opts), s + 1) : val_null();
        fprintf(g, "'-' using 1:2 with %.*s title ", (int)style_len, style);
        if (lv.kind == VAL_STRING) gp_qstr(g, as_str(lv)->data, as_str(lv)->len);
        else fprintf(g, "\"series %u\"", s + 1);
    }
    fputc('\n', g);
    for (uint32_t s = 0; s < nser; s++) {         /* one inline data block per series */
        for (uint32_t k = 0; k < npts; k++) {
            double x = X ? as_double(arr_get(X, k)) : (double)(k + 1);
            double y = yvec ? as_double(arr_get(Y, k))
                            : as_double(arr_get(Y, (size_t)k * Y->cols + s));
            fprintf(g, "%.17g %.17g\n", x, y);
        }
        fputs("e\n", g);
    }
    gp_close(I, g);
    return val_null();
}

/* hist(y[, nbins]) — histogram with boxes; default bin count by Sturges. */
static Value bi_hist(Interp *I, Value *args, uint32_t n)
{
    if (is_array(args[0]) && as_arr(args[0])->elt == ELT_STRING)
        runtime_error(I, "hist: undefined for strings");
    Value opts = val_null();
    if (n >= 2 && args[n-1].kind == VAL_RECORD) { opts = args[n-1]; n--; }
    gp_check_opts(I, opts, "hist");                    /* before any allocation */
    ArrObj *Y = want_vec(I, args[0], "hist");
    size_t nn = (size_t)Y->rows * Y->cols;
    int64_t nb = n >= 2 ? as_count(I, args[1], "hist") : (int64_t)(1.0 + log2((double)nn)) ;
    if (nb < 1 || nb > 100000) runtime_error(I, "hist: bin count out of range");
    double lo = as_double(arr_get(Y, 0)), hi = lo;
    for (size_t k = 1; k < nn; k++) {
        double v = as_double(arr_get(Y, k));
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    if (hi == lo) { lo -= 0.5; hi += 0.5; }
    double w = (hi - lo) / (double)nb;
    uint64_t *cnt = calloc((size_t)nb, sizeof *cnt);
    for (size_t k = 0; k < nn; k++) {
        double v = as_double(arr_get(Y, k));
        int64_t b = (int64_t)((v - lo) / w);
        if (b < 0) b = 0;
        if (b >= nb) b = nb - 1;
        cnt[b]++;
    }
    if (plot_is_svg())   { svg_hist_render(I, lo, w, nb, cnt, opts); free(cnt); return val_null(); }
    if (plot_is_ascii()) { ascii_hist_render(vout(), lo, w, nb, cnt, opts); free(cnt); return val_null(); }
    FILE *g = gp_open(I);
    Value hlv = (opts.kind == VAL_RECORD) ? gp_label(as_rec(opts), 1) : val_null();
    fputs("plot '-' using 1:2 with boxes title ", g);
    if (hlv.kind == VAL_STRING) gp_qstr(g, as_str(hlv)->data, as_str(hlv)->len);
    else fputs("\"hist\"", g);
    fputc('\n', g);
    for (int64_t b = 0; b < nb; b++)
        fprintf(g, "%.17g %llu\n", lo + (b + 0.5) * w, (unsigned long long)cnt[b]);
    fputs("e\n", g);
    free(cnt);
    gp_close(I, g);
    return val_null();
}

static Value bi_system(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (args[0].kind != VAL_STRING)
        runtime_error(I, "system: expected a command string, got %s", type_name(args[0].kind));
    StrObj *s = as_str(args[0]);
    char *cmd = malloc((size_t)s->len + 1);
    if (!cmd) runtime_error(I, "system: out of memory");
    memcpy(cmd, s->data, s->len);
    cmd[s->len] = '\0';
    fflush(stdout); fflush(vout()); fflush(stderr);  /* flush before the child writes to fd 1 */
    int rc = system(cmd);
    free(cmd);
    if (rc == -1) runtime_error(I, "system: could not start a shell");
    int code = WIFEXITED(rc) ? WEXITSTATUS(rc) : WIFSIGNALED(rc) ? 128 + WTERMSIG(rc) : rc;
    return val_int(code);
}

static void who_describe(FILE *out, Value v)        /* compact type + shape/value column */
{
    switch (v.kind) {
    case VAL_BOOL:    fprintf(out, "bool       = %s", v.as.b ? "true" : "false"); break;
    case VAL_INT:     fprintf(out, "int        = %lld", (long long)v.as.i); break;
    case VAL_FLOAT:   fprintf(out, "float      = %g", v.as.f); break;
    case VAL_COMPLEX: fprintf(out, "complex    = %g%+gi", v.as.z.re, v.as.z.im); break;
    case VAL_DUAL:    fprintf(out, "dual       = %g%+geps", v.as.d.v, v.as.d.e); break;
    case VAL_HDUAL:   fprintf(out, "hdual      = %g%+geps1%+geps2%+geps12",
                              v.as.h.v, v.as.h.e1, v.as.h.e2, v.as.h.e12); break;
    case VAL_STRING:  fprintf(out, "string     (%u chars)", as_str(v)->len); break;
    case VAL_ARRAY: {
        ArrObj *a = as_arr(v);
        fprintf(out, "array      %ux%u %s", a->rows, a->cols, elt_name(a->elt));
        break;
    }
    case VAL_SPARSE:
        fprintf(out, "sparse     %ux%u, nnz = %u", as_sp(v)->rows, as_sp(v)->cols, as_sp(v)->nnz);
        break;
    case VAL_TENSOR: {
        char sb[96];
        fprintf(out, "tensor     %s", ten_shape(sb, sizeof sb, as_ten(v)->rank, as_ten(v)->dims));
        break;
    }
    case VAL_RECORD:  fprintf(out, "record     (%u field%s)", as_rec(v)->count, as_rec(v)->count == 1 ? "" : "s"); break;
    case VAL_CLOSURE: fprintf(out, "function   (%u param%s)", as_clo(v)->chunk->nparams, as_clo(v)->chunk->nparams == 1 ? "" : "s"); break;
    case VAL_BUILTIN: fprintf(out, "builtin"); break;
    default:          fputs(type_name(v.kind), out); break;
    }
}

/* ------------------------------------------------------------------ */
/* string builtins (Phase 1: scalar strings; byte semantics)           */
/* ------------------------------------------------------------------ */

static StrObj *want_strobj(Interp *I, Value v, const char *who)
{
    if (v.kind != VAL_STRING) runtime_error(I, "%s: expected a string, got %s", who, type_name(v.kind));
    return as_str(v);
}

static Value bi_upper(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    StrObj *s = want_strobj(I, args[0], "upper");
    char *b = malloc(s->len ? s->len : 1);
    if (!b) runtime_error(I, "out of memory");
    for (uint32_t i = 0; i < s->len; i++)
        b[i] = (s->data[i] >= 'a' && s->data[i] <= 'z') ? s->data[i] - 32 : s->data[i];
    Value r = val_string(b, s->len); free(b); return r;
}

static Value bi_lower(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    StrObj *s = want_strobj(I, args[0], "lower");
    char *b = malloc(s->len ? s->len : 1);
    if (!b) runtime_error(I, "out of memory");
    for (uint32_t i = 0; i < s->len; i++)
        b[i] = (s->data[i] >= 'A' && s->data[i] <= 'Z') ? s->data[i] + 32 : s->data[i];
    Value r = val_string(b, s->len); free(b); return r;
}

static bool str_isspace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

static Value bi_trim(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    StrObj *s = want_strobj(I, args[0], "trim");
    uint32_t a = 0, b = s->len;
    while (a < b && str_isspace(s->data[a])) a++;
    while (b > a && str_isspace(s->data[b - 1])) b--;
    return val_string(s->data + a, b - a);
}

/* naive substring search (memmem is not portable) */
static int64_t str_find(const char *hay, uint32_t hn, const char *nee, uint32_t nn)
{
    if (nn == 0 || nn > hn) return -1;
    for (uint32_t i = 0; i + nn <= hn; i++)
        if (memcmp(hay + i, nee, nn) == 0) return (int64_t)i;
    return -1;
}

static Value bi_contains(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    StrObj *s = want_strobj(I, args[0], "contains"), *sub = want_strobj(I, args[1], "contains");
    return val_bool(str_find(s->data, s->len, sub->data, sub->len) >= 0);
}

static Value bi_startswith(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    StrObj *s = want_strobj(I, args[0], "startswith"), *p = want_strobj(I, args[1], "startswith");
    return val_bool(p->len <= s->len && memcmp(s->data, p->data, p->len) == 0);
}

static Value bi_endswith(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    StrObj *s = want_strobj(I, args[0], "endswith"), *p = want_strobj(I, args[1], "endswith");
    return val_bool(p->len <= s->len && memcmp(s->data + s->len - p->len, p->data, p->len) == 0);
}

static Value bi_strrep(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    StrObj *s = want_strobj(I, args[0], "strrep"), *from = want_strobj(I, args[1], "strrep"),
           *to = want_strobj(I, args[2], "strrep");
    if (from->len == 0) runtime_error(I, "strrep: the pattern to replace cannot be empty");
    double hits = 0;
    for (uint32_t k = 0; to->len > from->len && k + (uint64_t)from->len <= s->len; )
        if (memcmp(s->data + k, from->data, from->len) == 0) { hits++; k += from->len; } else k++;
    check_text(I, s->len + hits * ((double)to->len - from->len), "strrep");
    char *buf = nullptr; size_t blen = 0;
    FILE *ms = open_memstream(&buf, &blen);
    if (!ms) runtime_error(I, "out of memory");
    uint32_t i = 0;
    while (i < s->len) {
        if (i + from->len <= s->len && memcmp(s->data + i, from->data, from->len) == 0) {
            fwrite(to->data, 1, to->len, ms);
            i += from->len;
        } else fputc(s->data[i++], ms);
    }
    fclose(ms);
    Value r = val_string(buf, (uint32_t)blen);
    free(buf);
    return r;
}

/* str(x): the display text of any value, as a string. */
static Value bi_str(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)n;
    if (args[0].kind == VAL_STRING) return value_retain(args[0]);
    char *buf = nullptr; size_t blen = 0;
    FILE *ms = open_memstream(&buf, &blen);
    if (!ms) runtime_error(I, "out of memory");
    value_print(ms, args[0]);
    fclose(ms);
    Value r = val_string(buf, (uint32_t)blen);
    free(buf);
    return r;
}

/* num(s): parse a string as Int (preferred) or Float; whole string must parse. */
static Value bi_num(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    StrObj *s = want_strobj(I, args[0], "num");
    char tmp[64];
    uint32_t a = 0, b = s->len;
    while (a < b && str_isspace(s->data[a])) a++;
    while (b > a && str_isspace(s->data[b - 1])) b--;
    if (b - a == 0 || b - a >= sizeof tmp)
        runtime_error(I, "num: not a number: \"%.*s\"", (int)s->len, s->data);
    memcpy(tmp, s->data + a, b - a); tmp[b - a] = '\0';
    char *endp;
    errno = 0;
    long long iv = strtoll(tmp, &endp, 10);
    if (*endp == '\0' && errno == 0) return val_int((int64_t)iv);
    errno = 0;
    double dv = strtod(tmp, &endp);
    if (*endp == '\0' && errno == 0) return val_float(dv);
    runtime_error(I, "num: not a number: \"%.*s\"", (int)s->len, s->data);
}

/* fmt(template, ...): print's template engine, captured into a string. */
static Value bi_print(Interp *I, Value *args, uint32_t n);

static Value bi_fmt(Interp *I, Value *args, uint32_t n)
{
    char *buf = nullptr; size_t blen = 0;
    FILE *prev = vout();
    FILE *ms = open_memstream(&buf, &blen);
    if (!ms) runtime_error(I, "out of memory");
    value_set_out(ms);
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {                       /* bad template: restore out, free, re-raise */
        value_set_out(prev);
        fclose(ms); free(buf);
        memcpy(I->jmp, saved, sizeof(jmp_buf)); longjmp(I->jmp, 1);
    }
    Value r = bi_print(I, args, n);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    value_release(r);
    value_set_out(prev);
    fclose(ms);
    uint32_t out_len = (uint32_t)blen;
    if (out_len && buf[out_len - 1] == '\n') out_len--;   /* drop print's newline */
    Value rs = val_string(buf, out_len);
    free(buf);
    return rs;
}

/* error(msg) / error(tmpl, ...): raise a runtime error from Cozy code.
 * Uses fmt's templating, so packages validate like builtins do. */
static Value bi_error(Interp *I, Value *args, uint32_t n)
{
    Value m = bi_fmt(I, args, n);
    char buf[240];
    StrObj *sv = as_str(m);
    snprintf(buf, sizeof buf, "%.*s", (int)sv->len, sv->data);
    value_release(m);
    runtime_error(I, "%s", buf);
}

/* assert(cond) / assert(cond, tmpl, ...): error unless cond is true. */
static Value bi_assert(Interp *I, Value *args, uint32_t n)
{
    if (args[0].kind != VAL_BOOL)
        runtime_error(I, "assert: the condition must be a Bool, got %s", type_name(args[0].kind));
    if (args[0].as.b) return val_null();
    if (n > 1) return bi_error(I, args + 1, n - 1);
    runtime_error(I, "assertion failed");
}

static Value bi_strsplit(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    StrObj *sv = want_strobj(I, args[0], "strsplit"), *sep = want_strobj(I, args[1], "strsplit");
    if (sep->len == 0) runtime_error(I, "strsplit: the separator cannot be empty");
    uint32_t pieces = 1;
    for (uint32_t i = 0; i + sep->len <= sv->len; )
        if (memcmp(sv->data + i, sep->data, sep->len) == 0) { pieces++; i += sep->len; }
        else i++;
    Value out = val_array(ELT_STRING, 1, pieces);
    uint32_t start = 0, k = 0;
    for (uint32_t i = 0; i + sep->len <= sv->len; ) {
        if (memcmp(sv->data + i, sep->data, sep->len) == 0) {
            Value piece = val_string(sv->data + start, i - start);
            arr_set(as_arr(out), k++, piece); value_release(piece);
            i += sep->len; start = i;
        } else i++;
    }
    Value last = val_string(sv->data + start, sv->len - start);
    arr_set(as_arr(out), k, last); value_release(last);
    return out;
}

static Value bi_strjoin(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (args[0].kind == VAL_STRING) return value_retain(args[0]);
    if (!is_array(args[0]) || as_arr(args[0])->elt != ELT_STRING)
        runtime_error(I, "strjoin: expected a string array, got %s",
                      is_array(args[0]) ? elt_name(as_arr(args[0])->elt) : type_name(args[0].kind));
    StrObj *sep = want_strobj(I, args[1], "strjoin");
    ArrObj *a = as_arr(args[0]);
    size_t cells = (size_t)a->rows * a->cols;
    double bytes = 0;
    for (size_t k = 0; k < cells; k++) bytes += (double)sep->len + as_str(arr_get(a, k))->len;
    check_text(I, bytes, "strjoin");
    char *buf = nullptr; size_t blen = 0;
    FILE *ms = open_memstream(&buf, &blen);
    if (!ms) runtime_error(I, "out of memory");
    for (size_t k = 0; k < cells; k++) {
        if (k) fwrite(sep->data, 1, sep->len, ms);
        StrObj *e = as_str(arr_get(a, k));
        fwrite(e->data, 1, e->len, ms);
    }
    fclose(ms);
    Value r = val_string(buf, (uint32_t)blen);
    free(buf);
    return r;
}

/* fields(r): the record's field names, as a string column (composable). */
#include <unistd.h>
#include <dirent.h>
#include <glob.h>
#include <errno.h>

/* pwd(): the current working directory, as a string. */
static Value bi_pwd(Interp *I, Value *args, uint32_t n)
{
    (void)args; (void)n;
    char buf[4096];
    if (!getcwd(buf, sizeof buf))
        runtime_error(I, "pwd: %s", strerror(errno));
    return val_string(buf, (uint32_t)strlen(buf));
}

/* cd(dir) / cd(): change the working directory (persists, unlike !cd);
 * with no argument, go to $HOME. Returns the new directory. */
static Value bi_cd(Interp *I, Value *args, uint32_t n)
{
    const char *dst;
    char tmp[4096];
    if (n == 0) {
        dst = getenv("HOME");
        if (!dst) runtime_error(I, "cd: $HOME is not set");
    } else {
        StrObj *sv = want_strobj(I, args[0], "cd");
        if (sv->len >= sizeof tmp) runtime_error(I, "cd: path too long");
        memcpy(tmp, sv->data, sv->len); tmp[sv->len] = 0;
        dst = tmp;
    }
    if (chdir(dst) != 0)
        runtime_error(I, "cd: %s: %s", dst, strerror(errno));
    return bi_pwd(I, nullptr, 0);
}

static int ls_cmp(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* ls() / ls(dir) / ls(pattern): names in a directory (dotfiles skipped),
 * or glob matches if the argument contains a wildcard. A string array,
 * so the listing is a value: ls("packages") ~> load. */
static Value bi_ls(Interp *I, Value *args, uint32_t n)
{
    char pat[4096];
    const char *arg = ".";
    if (n == 1) {
        StrObj *sv = want_strobj(I, args[0], "ls");
        if (sv->len >= sizeof pat) runtime_error(I, "ls: path too long");
        memcpy(pat, sv->data, sv->len); pat[sv->len] = 0;
        arg = pat;
    }
    char **names = nullptr;
    uint32_t cnt = 0, cap = 0;
    if (strpbrk(arg, "*?[")) {
        glob_t g;
        int rc = glob(arg, 0, nullptr, &g);
        if (rc != 0 && rc != GLOB_NOMATCH)
            runtime_error(I, "ls: glob failed for %s", arg);
        for (size_t i = 0; rc == 0 && i < g.gl_pathc; i++) {
            if (cnt == cap) { cap = cap ? cap * 2 : 16; names = realloc(names, cap * sizeof *names); }
            names[cnt++] = strdup(g.gl_pathv[i]);
        }
        if (rc == 0) globfree(&g);
    } else {
        DIR *d = opendir(arg);
        if (!d && !strchr(arg, '/') && exe_dir()[0]) {   /* v2.32.1 fallback */
            char alt[1200];
            snprintf(alt, sizeof alt, "%.600s/%.500s", exe_dir(), arg);
            d = opendir(alt);
            if (!d) {                                    /* installed layout */
                snprintf(alt, sizeof alt, "%.500s/../share/cozy/%.500s", exe_dir(), arg);
                d = opendir(alt);
            }
        }
        if (!d) runtime_error(I, "ls: %s: %s", arg, strerror(errno));
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            if (cnt == cap) { cap = cap ? cap * 2 : 16; names = realloc(names, cap * sizeof *names); }
            names[cnt++] = strdup(e->d_name);
        }
        closedir(d);
    }
    qsort(names, cnt, sizeof *names, ls_cmp);
    Value out = val_array(ELT_STRING, cnt, cnt ? 1 : 0);
    for (uint32_t i = 0; i < cnt; i++) {
        Value sv = val_string(names[i], (uint32_t)strlen(names[i]));
        arr_set(as_arr(out), i, sv);
        value_release(sv);
        free(names[i]);
    }
    free(names);
    return out;
}

static Value bi_fields(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (args[0].kind != VAL_RECORD)
        runtime_error(I, "fields: expected a record, got %s", type_name(args[0].kind));
    RecObj *r = as_rec(args[0]);
    Value out = val_array(ELT_STRING, r->count, r->count ? 1 : 0);
    for (uint32_t i = 0; i < r->count; i++) {
        Value sv = val_string(r->keys[i], r->keylens[i]);
        arr_set(as_arr(out), i, sv);
        value_release(sv);
    }
    return out;
}

/* strfind(s, pat) -> 1-based start positions of every occurrence
 * (overlapping counted: strfind("aaa","aa") -> [1; 2]); [] if none or
 * the pattern is empty. The genuine string-extraction gap recorded in
 * heritage/KNOWN_LIMITATIONS.md: contains says whether, this says where. */
static Value bi_strfind(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    StrObj *s = want_strobj(I, args[0], "strfind"), *p = want_strobj(I, args[1], "strfind");
    uint32_t cnt = 0;
    if (p->len > 0 && p->len <= s->len)
        for (uint32_t i = 0; i + p->len <= s->len; i++)
            if (memcmp(s->data + i, p->data, p->len) == 0) cnt++;
    Value out = val_array(ELT_INT, cnt, cnt ? 1 : 0);
    int64_t *d = (int64_t *)as_arr(out)->data;
    uint32_t k = 0;
    if (p->len > 0 && p->len <= s->len)
        for (uint32_t i = 0; i + p->len <= s->len; i++)
            if (memcmp(s->data + i, p->data, p->len) == 0) d[k++] = (int64_t)i + 1;
    return out;
}

/* getfield(r, name) — dynamic field read; strict error on missing,
 * mirroring literal access (entry 5: the core exposes structure). */
static Value bi_getfield(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (args[0].kind != VAL_RECORD)
        runtime_error(I, "getfield: expected a record, got %s", type_name(args[0].kind));
    StrObj *name = want_strobj(I, args[1], "getfield");
    RecObj *r = as_rec(args[0]);
    for (uint32_t i = 0; i < r->count; i++)
        if (r->keylens[i] == name->len && memcmp(r->keys[i], name->data, name->len) == 0)
            return value_retain(r->vals[i]);
    runtime_error(I, "getfield: record has no field '%.*s'", (int)name->len, name->data);
}

/* setfield(r, name, v) -> a NEW record with the field replaced in place
 * (first match, like OP_FIELD) or appended; r is untouched (records stay
 * immutable values). Ownership law: a reflection-built record strdups
 * EVERY key and sets owns_keys — the name arrives as a refcounted string
 * whose bytes do not outlive it, and owns_keys is record-wide, so mixed
 * borrowed/owned keys under one flag would free source pointers. */
static Value bi_setfield(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (args[0].kind != VAL_RECORD)
        runtime_error(I, "setfield: expected a record, got %s", type_name(args[0].kind));
    StrObj *name = want_strobj(I, args[1], "setfield");
    if (name->len == 0) runtime_error(I, "setfield: field name must be non-empty");
    RecObj *r = as_rec(args[0]);
    int64_t hit = -1;
    for (uint32_t i = 0; i < r->count; i++)
        if (r->keylens[i] == name->len && memcmp(r->keys[i], name->data, name->len) == 0)
            { hit = (int64_t)i; break; }
    uint32_t cnt = r->count + (hit < 0 ? 1 : 0);
    Value out = val_record(cnt);
    RecObj *o = as_rec(out);
    o->owns_keys = true;
    for (uint32_t i = 0; i < r->count; i++) {
        char *k = malloc((size_t)r->keylens[i] + 1);
        memcpy(k, r->keys[i], r->keylens[i]); k[r->keylens[i]] = 0;
        o->keys[i] = k; o->keylens[i] = r->keylens[i];
        o->vals[i] = value_retain(hit == (int64_t)i ? args[2] : r->vals[i]);
    }
    if (hit < 0) {
        char *k = malloc((size_t)name->len + 1);
        memcpy(k, name->data, name->len); k[name->len] = 0;
        o->keys[r->count] = k; o->keylens[r->count] = name->len;
        o->vals[r->count] = value_retain(args[2]);
    }
    return out;
}

#include <time.h>
#include "version.h"

/* version(): the interpreter version as a string. */
static Value bi_version(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)args; (void)n;
    return val_string(COZY_VERSION, (uint32_t)strlen(COZY_VERSION));
}

/* Build introspection (design entry 2): a production tool whose user cannot
 * tell Accelerate from the fallback kernels is not verifiable. `backend` is
 * the linked LinalgKernels table's name; `built` embeds compile date/time,
 * so goldens assert structure, never contents. */
static Value bi_buildinfo(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)args; (void)n;
    const char *b = cozy_linalg()->name;
#ifdef COZY_NLOPT
    const char *o = "nlopt";
#else
    const char *o = "none";
#endif
    return record4("backend", val_string(b, (uint32_t)strlen(b)),
                   "version", val_string(COZY_VERSION, (uint32_t)strlen(COZY_VERSION)),
                   "built",   val_string(COZY_BUILT, (uint32_t)strlen(COZY_BUILT)),
                   "optim",   val_string(o, (uint32_t)strlen(o)));
}

#ifdef COZY_NLOPT
#include "optim_nlopt.inc"
#else
static Value bi_nlmin(Interp *I, Value *args, uint32_t n)
{
    (void)args; (void)n;
    runtime_error(I, "nlmin: this build has no optimization backend — "
                     "rebuild with OPTIM=nlopt (see the manual's backends section)");
}
#endif

/* now(): the current local date and time as {y, m, d, h, mi, s}. */
static Value bi_now(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)args; (void)n;
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_r(&t, &tmv);
    Value r = val_record(6); RecObj *o = as_rec(r);
    static const char *K[6] = { "y", "m", "d", "h", "mi", "s" };
    int64_t V[6] = { tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                     tmv.tm_hour, tmv.tm_min, tmv.tm_sec };
    for (uint32_t i = 0; i < 6; i++) {
        o->keys[i] = K[i]; o->keylens[i] = (uint32_t)strlen(K[i]);
        o->vals[i] = val_int(V[i]);
    }
    return r;
}

/* name comparator over global slots, for who("sorted") */
static EnvObj *g_who_env;
static int who_name_cmp(const void *x, const void *y)
{
    uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y;
    uint32_t la = g_who_env->namelens[a], lb = g_who_env->namelens[b];
    uint32_t m = la < lb ? la : lb;
    int c = memcmp(g_who_env->names[a], g_who_env->names[b], m);
    return c ? c : (la > lb) - (la < lb);
}

/* who | who("records"|"functions"|"vars") | who(..., "sorted") — list the
 * workspace, optionally filtered by kind and sorted by name. */
/* REPL-command stand-ins: in the interactive REPL these names are handled
 * before evaluation; as builtins they resolve for help(), the tour, and tab
 * completion, and give a useful hint when called outside the REPL. */
static Value bi_repl_hint(Interp *I, const char *what)
{
    (void)I;
    fprintf(vout(), "%s is an interactive REPL command — start ./cozy and type it at the prompt\n", what);
    return val_null();
}
/* exit() under a host (cozy-qt): the REPL is one thread of a program whose
 * other threads are drawing a window, and exit() from here would run the
 * program's destructors under them. The host ends the program its own way. */
void (*cozy_exit_hook)(int code) = nullptr;

static Value bi_exit(Interp *I, Value *args, uint32_t n)
{
    (void)I;
    int code = (n >= 1 && args[0].kind == VAL_INT) ? (int)args[0].as.i : 0;
    fflush(vout());
    if (cozy_exit_hook) cozy_exit_hook(code);       /* a host with a window to close; does not return */
    exit(code);
}

static Value bi_manual_stub(Interp *I, Value *args, uint32_t n) { (void)args; (void)n; return bi_repl_hint(I, "manual"); }
static Value bi_pretty_stub(Interp *I, Value *args, uint32_t n) { (void)args; (void)n; return bi_repl_hint(I, "pretty"); }
static Value bi_more_stub(Interp *I, Value *args, uint32_t n)   { (void)args; (void)n; return bi_repl_hint(I, "more"); }
static Value bi_tutor_stub(Interp *I, Value *args, uint32_t n)  { (void)args; (void)n; return bi_repl_hint(I, "tutor"); }

enum WhoKind { W_ALL, W_REC, W_FN, W_VAR };

static Value who_impl(Interp *I, enum WhoKind kind, bool sorted);
static Value who_impl2(Interp *I, enum WhoKind kind, bool sorted, int group);

static Value bi_who(Interp *I, Value *args, uint32_t n)
{
    enum WhoKind kind = W_ALL;
    bool sorted = false;
    int group = -1, gi;
    for (uint32_t i = 0; i < n; i++) {
        StrObj *sv = want_strobj(I, args[i], "who");
        if      (sv->len == 7  && !memcmp(sv->data, "records",   7))  kind = W_REC;
        else if (sv->len == 9  && !memcmp(sv->data, "functions", 9))  kind = W_FN;
        else if (sv->len == 4  && !memcmp(sv->data, "vars",      4))  kind = W_VAR;
        else if (sv->len == 6  && !memcmp(sv->data, "sorted",    6))  sorted = true;
        else if (sv->len == 3  && !memcmp(sv->data, "all",       3))  group = -2;
        else if ((gi = lg_find(sv->data, sv->len)) >= 0)              group = gi;
        else runtime_error(I, "who: unknown selector \"%.*s\" "
                              "(try \"records\", \"functions\", \"vars\", \"sorted\", "
                              "\"all\", or a loaded package name)",
                           (int)sv->len, sv->data);
    }
    if (kind != W_ALL && group == -1) group = -2;   /* kind filters stay flat */
    return who_impl2(I, kind, sorted, group);
}

/* whov/whof/whor: filtered who; whos: everything, sorted. Each shorthand
 * accepts an optional "sorted". */
static bool who_arg_sorted(Interp *I, Value *args, uint32_t n, const char *cmd)
{
    if (n == 0) return false;
    StrObj *sv = want_strobj(I, args[0], cmd);
    if (sv->len == 6 && !memcmp(sv->data, "sorted", 6)) return true;
    runtime_error(I, "%s: the only selector is \"sorted\"", cmd);
    return false;
}
static Value bi_whov(Interp *I, Value *args, uint32_t n) { return who_impl(I, W_VAR, who_arg_sorted(I, args, n, "whov")); }
static Value bi_whof(Interp *I, Value *args, uint32_t n) { return who_impl(I, W_FN,  who_arg_sorted(I, args, n, "whof")); }
static Value bi_whor(Interp *I, Value *args, uint32_t n) { return who_impl(I, W_REC, who_arg_sorted(I, args, n, "whor")); }
static Value bi_whos(Interp *I, Value *args, uint32_t n) { (void)args; (void)n; return who_impl(I, W_ALL, true); }

/* group: -1 = grouped default view; -2 = flat (kind filters, "all");
 * >= 0 = list only that load group's members. */
static Value who_impl2(Interp *I, enum WhoKind kind, bool sorted, int group)
{
    EnvObj *g = I->globals;
    uint32_t *sel = nullptr, nsel = 0;
    size_t ngroupline = 0;
    if (g) {
        if (group == -1)                          /* shelf summaries first */
            for (size_t gi = 0; gi < g_nlg; gi++) {
                size_t live = lg_live(I, &g_lg[gi]);
                if (!live) continue;
                fprintf(vout(), "  %-22s %3zu %s   (who(\"%s\") to list)\n",
                        g_lg[gi].path, live, live == 1 ? "name " : "names", g_lg[gi].shortn);
                ngroupline++;
            }
        sel = malloc(g->count * sizeof *sel);
        if (!sel) runtime_error(I, "out of memory");
        for (uint32_t i = 0; i < g->count; i++) {
        if (i < g->n_protected) continue;   /* standard library: not workspace */
            if (group == -1 && lg_claimed_from(0, g->names[i], g->namelens[i]))
                continue;                       /* shelved: summary covers it */
            if (group >= 0 && !lg_has(&g_lg[group], g->names[i], g->namelens[i]))
                continue;
            ValueKind k = g->vals[i].kind;
            /* a VAL_BUILTIN here is a user alias (let v = version): the
             * protected region is already skipped, so list it — under
             * functions, where it belongs (the invisible-alias bug). */
            bool take = kind == W_ALL
                     || (kind == W_REC && k == VAL_RECORD)
                     || (kind == W_FN  && (k == VAL_CLOSURE || k == VAL_BUILTIN))
                     || (kind == W_VAR && k != VAL_RECORD && k != VAL_CLOSURE && k != VAL_BUILTIN);
            if (take) sel[nsel++] = i;
        }
        if (sorted && nsel > 1) { g_who_env = g; qsort(sel, nsel, sizeof *sel, who_name_cmp); }
        for (uint32_t j = 0; j < nsel; j++) {
            uint32_t i = sel[j];
            fprintf(vout(), "  %-12.*s ", (int)g->namelens[i], g->names[i]);
            who_describe(vout(), g->vals[i]);
            fputc('\n', vout());
        }
        free(sel);
    }
    if (!nsel && !ngroupline) fputs(kind == W_ALL ? "(no variables defined)\n" : "(none match)\n", vout());
    return val_null();
}

/* The workspace as `who` lists it, a call for each line, for a host that
 * draws the listing itself (cozy-qt's workspace pane): a loaded package's
 * summary first (pkg true, name its path, desc "N names"), then every name
 * that is no package's, described as who describes it. */
void cozy_workspace_each(Interp *I, void (*row)(void *ud, const char *name, uint32_t len, bool pkg, const char *desc), void *ud)
{
    EnvObj *g = I->globals;
    if (!g) return;
    char desc[256];
    for (size_t gi = 0; gi < g_nlg; gi++) {
        size_t live = lg_live(I, &g_lg[gi]);
        if (!live) continue;
        snprintf(desc, sizeof desc, "package    %zu name%s", live, live == 1 ? "" : "s");
        row(ud, g_lg[gi].path, (uint32_t)strlen(g_lg[gi].path), true, desc);
    }
    for (uint32_t i = g->n_protected; i < g->count; i++) {
        if (lg_claimed_from(0, g->names[i], g->namelens[i])) continue;
        char *buf = nullptr; size_t sz = 0;
        FILE *m = open_memstream(&buf, &sz);
        if (!m) continue;
        who_describe(m, g->vals[i]);
        fclose(m);
        row(ud, g->names[i], g->namelens[i], false, buf ? buf : "");
        free(buf);
    }
}

/* who's description of one value, for the same host */
void cozy_describe(FILE *out, Value v) { who_describe(out, v); }
static Value who_impl(Interp *I, enum WhoKind kind, bool sorted)
{   return who_impl2(I, kind, sorted, -2); }    /* shorthands stay flat */

/* clear() removes all user variables; clear("a", "b") removes those named.
 * Builtin bindings are invisible to clear, exactly as they are to who. */
/* keep("a", "b", ...): remove every user variable EXCEPT the named ones —
 * the complement of clear, composed from the same machinery (who's
 * iteration over the user region, clear's removal). Standard-library
 * slots are untouched, exactly as with clear. */
static Value bi_keep(Interp *I, Value *args, uint32_t n)
{
    EnvObj *g = I->globals;
    for (uint32_t k = 0; k < n; k++) {              /* validate all names first */
        if (args[k].kind != VAL_STRING)
            runtime_error(I, "keep: expected variable names as strings");
        StrObj *s = as_str(args[k]);
        bool found = false;
        for (uint32_t i = g->n_protected; i < g->count; i++)
            if (g->namelens[i] == s->len && memcmp(g->names[i], s->data, s->len) == 0)
                { found = true; break; }
        if (!found)
            runtime_error(I, "keep: no such variable '%.*s'", (int)s->len, s->data);
    }
    uint32_t w = g->n_protected;
    for (uint32_t i = g->n_protected; i < g->count; i++) {
        bool kept = false;
        for (uint32_t k = 0; k < n && !kept; k++) {
            StrObj *s = as_str(args[k]);
            kept = (g->namelens[i] == s->len && memcmp(g->names[i], s->data, s->len) == 0);
        }
        if (kept) {
            g->names[w] = g->names[i]; g->namelens[w] = g->namelens[i];
            g->vals[w] = g->vals[i]; w++;
        } else { value_release(g->vals[i]); free((char *)g->names[i]); }
    }
    g->count = w;
    return val_null();
}

/* clear a shelf: remove every live member, then the shelf itself.
 * Factored from bi_clear (Neutrino v2.33.0) so packeur shares it. */
static void lg_clear_shelf(Interp *I, int gi)
{
    EnvObj *g = I->globals;
    for (size_t m = 0; m < g_lg[gi].n; m++)
        for (uint32_t i = g->n_protected; i < g->count; i++)
            if (g->namelens[i] == g_lg[gi].lens[m] &&
                !memcmp(g->names[i], g_lg[gi].names[m], g_lg[gi].lens[m])) {
                value_release(g->vals[i]); free((char *)g->names[i]);
                g->names[i]    = g->names[g->count - 1];
                g->namelens[i] = g->namelens[g->count - 1];
                g->vals[i]     = g->vals[g->count - 1];
                g->count--;
                break;
            }
    lg_free(&g_lg[gi]);
    memmove(&g_lg[gi], &g_lg[gi + 1], (g_nlg - gi - 1) * sizeof g_lg[0]);
    g_nlg--;
}

/* ---- packeur, the package picker (Neutrino v2.33.0) --------------------
 * TUI over the *.cz files beside the session: arrows/jk move, space
 * toggles, Enter applies (load newly checked, lg_clear_shelf newly
 * unchecked), q/ESC cancels. Raw termios + ANSI reverse video; no
 * ncurses. Headless (stdin or stdout not a tty): drawing skipped, keys
 * ride stdin (the pause precedent), EOF cancels. In the browser (0.1.51) it
 * draws in the page's terminal and reads its keys (wasm_api.c); an API page
 * without a terminal gets the headless path with no keys: cancelled. */
#ifdef __EMSCRIPTEN__
extern int cozy_term_active(void);
extern int cozy_term_readbyte(long timeout_ms);
static int pk_getc(void) { return cozy_term_active() ? cozy_term_readbyte(-1) : EOF; }
#else
static int pk_getc(void) { return getchar(); }
#endif
typedef struct { char name[256]; bool was; bool now; int shelf; } PkRow;

static int pk_cmp(const void *a, const void *b)
{ return strcmp(((const PkRow *)a)->name, ((const PkRow *)b)->name); }

/* The packages on offer: the *.cz files of the packages directory (the
 * working directory's, else the one beside the binary, else the installed
 * one), sorted, each with the shelf it is loaded on (-1: not loaded). The
 * directory comes back in `dir`. -1: there is no such directory.
 * A file's shelf is found by the label load gives it (lg_label of its
 * path), so that it is found wherever the directory is. (Until 0.2.13 it
 * was looked for as "packages/NAME.cz", which is its label in a build
 * tree: at an installed cozy packeur drew a loaded package's box empty,
 * and toggling it loaded the package again. tests/run_packeur.sh, 5.) */
static int pk_scan(Interp *I, PkRow *rows, int max, char *dir, size_t dcap)
{
    /* Both callers pass an array. Said aloud because the sanitizer build's
     * check on opendir's argument ("is it null?") leaves the compiler a path
     * on which it is, and on that path the snprintf below it writes to
     * nothing: a warning in that build only (0.2.13 to 0.2.15). */
    if (!dir || dcap == 0) return -1;
    snprintf(dir, dcap, "packages");
    DIR *d = opendir(dir);
    if (!d && exe_dir()[0]) {
        snprintf(dir, dcap, "%.600s/packages", exe_dir());
        d = opendir(dir);
        if (!d) {                                        /* installed layout */
            snprintf(dir, dcap, "%.500s/../share/cozy/packages", exe_dir());
            d = opendir(dir);
        }
    }
    if (!d) return -1;
    int nrows = 0;
    struct dirent *e;
    while ((e = readdir(d)) && nrows < max) {
        size_t l = strlen(e->d_name);
        if (l > 3 && !strcmp(e->d_name + l - 3, ".cz")) {
            snprintf(rows[nrows].name, sizeof rows[nrows].name, "%.250s", e->d_name);
            rows[nrows].was = rows[nrows].now = false;
            rows[nrows].shelf = -1;
            nrows++;
        }
    }
    closedir(d);
    qsort(rows, (size_t)nrows, sizeof rows[0], pk_cmp);
    for (int i = 0; i < nrows; i++) {                 /* checkbox = live shelf */
        char path[1600];
        snprintf(path, sizeof path, "%.1200s/%.250s", dir, rows[i].name);
        const char *lbl = lg_label(path);
        int gi = lg_find(lbl, (uint32_t)strlen(lbl));
        if (gi >= 0 && lg_live(I, &g_lg[gi]) > 0) { rows[i].shelf = gi; rows[i].was = rows[i].now = true; }
    }
    return nrows;
}

/* What a package is, in a line. The heading of its section of the Packages
 * book says it for a reader ("## 1. dist.cz — probability distributions
 * and MCMC"): that, where the book has the package. */
static bool pk_about_book(FILE *book, const char *name, char *out, size_t cap)
{
    char line[1024], key[300];
    snprintf(key, sizeof key, " %.250s \xe2\x80\x94 ", name);
    rewind(book);
    while (fgets(line, sizeof line, book)) {
        if (strncmp(line, "## ", 3)) continue;
        const char *at = strstr(line, key);
        if (!at) continue;
        at += strlen(key);
        size_t l = strcspn(at, "\r\n");
        while (l && at[l - 1] == ' ') l--;
        snprintf(out, cap, "%.*s", (int)l, at);
        return true;
    }
    return false;
}
/* For a package the book does not have (the user's own): the head of the
 * file's first comment, after the file's name and a dash, through to its
 * first full stop or the end of the comment's paragraph. */
static void pk_about_file(const char *dir, const char *name, char *out, size_t cap)
{
    out[0] = '\0';
    char path[1600], line[512];
    snprintf(path, sizeof path, "%.1200s/%.250s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    size_t n = 0;
    for (int k = 0; k < 6 && fgets(line, sizeof line, f); k++) {
        if (line[0] != '#' && line[0] != '%') break;
        char *t = line + 1;
        while (*t == ' ') t++;
        size_t l = strcspn(t, "\r\n");
        while (l && t[l - 1] == ' ') l--;
        if (l == 0) break;                               /* the paragraph is over */
        if (k == 0) {                                    /* past "name.cz — " */
            const char *dash = strstr(t, "\xe2\x80\x94");
            if (dash && dash < t + l) { const char *u = dash + 3; while (*u == ' ') u++; l -= (size_t)(u - t); t = (char *)u; }
        }
        if (n && n + 1 < cap) out[n++] = ' ';
        for (size_t i = 0; i < l && n + 1 < cap; i++) out[n++] = t[i];
        out[n] = '\0';
        if (n && out[n - 1] == '.') break;               /* a sentence is enough */
    }
    fclose(f);
    while (n && (out[n - 1] == '.' || out[n - 1] == ':' || out[n - 1] == ',')) out[--n] = '\0';
}

/* For a host with a list of its own (cozy-qt's Packages pane): each package
 * on offer, the label of its file (what clear() takes to unload it), whether
 * it is loaded, how many of its names are in the workspace, and what it
 * says it is. */
void cozy_packages_each(Interp *I, void (*row)(void *ud, const char *name, const char *label, bool loaded, int names, const char *about), void *ud)
{
    PkRow rows[128]; char dir[1200];
    int n = pk_scan(I, rows, 128, dir, sizeof dir);
    FILE *book = n > 0 ? fopen_asset("PACKAGES.md") : nullptr;
    for (int i = 0; i < n; i++) {
        char path[1600], about[240], nm[256];
        snprintf(path, sizeof path, "%.1200s/%.250s", dir, rows[i].name);
        if (!book || !pk_about_book(book, rows[i].name, about, sizeof about))
            pk_about_file(dir, rows[i].name, about, sizeof about);
        snprintf(nm, sizeof nm, "%.*s", (int)(strlen(rows[i].name) - 3), rows[i].name);
        row(ud, nm, lg_label(path), rows[i].was,
            rows[i].shelf >= 0 ? (int)lg_live(I, &g_lg[rows[i].shelf]) : 0, about);
    }
    if (book) fclose(book);
}

/* A host that has such a list shows it when packeur is called, in place of
 * the terminal's menu. */
void (*cozy_packeur_hook)(void) = nullptr;

static Value bi_packeur(Interp *I, Value *args, uint32_t n)
{
    (void)args; (void)n;
    if (cozy_packeur_hook) { cozy_packeur_hook(); return val_null(); }
    char dirbuf[1200];
    PkRow rows[128];
    int nrows = pk_scan(I, rows, 128, dirbuf, sizeof dirbuf);
    if (nrows < 0) runtime_error(I, "packeur: no packages directory found");
    if (!nrows) runtime_error(I, "packeur: no .cz packages in %s", dirbuf);

#ifdef __EMSCRIPTEN__
    bool tty = cozy_term_active() != 0;              /* a terminal emulator is raw already */
#else
    bool tty = isatty(0) && isatty(1);
    struct termios oldt;
    if (tty) {
        tcgetattr(0, &oldt);
        struct termios raw = oldt;
        raw.c_lflag &= (tcflag_t)~(ICANON | ECHO);
        tcsetattr(0, TCSANOW, &raw);
    }
#endif
    int cur = 0; bool apply = false, done = false;
    while (!done) {
        if (tty) {
            printf("\033[2J\033[H  packeur — space toggles, Enter applies, q cancels\r\n\r\n");
            for (int i = 0; i < nrows; i++)
                printf("  %s[%c] %s%s\r\n", i == cur ? "\033[7m" : "",
                       rows[i].now ? 'x' : ' ', rows[i].name,
                       i == cur ? "\033[0m" : "");
            fflush(stdout);
        }
        int c = pk_getc();
        if (c == EOF || c == 'q' || c == 27 || c == 3) {
            if (c == 27 && tty) {                     /* arrow keys: ESC [ A/B */
                int c2 = pk_getc();
                if (c2 == '[') {
                    int c3 = pk_getc();
                    if (c3 == 'A') { if (cur > 0) cur--; continue; }
                    if (c3 == 'B') { if (cur < nrows - 1) cur++; continue; }
                }
            }
            done = true;                              /* bare ESC / q / EOF */
        }
        else if (c == 'j') { if (cur < nrows - 1) cur++; }
        else if (c == 'k') { if (cur > 0) cur--; }
        else if (c == ' ') rows[cur].now = !rows[cur].now;
        else if (c == '\n' || c == '\r') { apply = true; done = true; }
    }
#ifdef __EMSCRIPTEN__
    if (tty) { printf("\033[2J\033[H"); fflush(stdout); }
#else
    if (tty) { tcsetattr(0, TCSANOW, &oldt); printf("\033[2J\033[H"); fflush(stdout); }
#endif

    int loaded = 0, cleared = 0;
    if (apply) {
        for (int i = 0; i < nrows; i++) {
            if (rows[i].now && !rows[i].was) {
                Value nm = val_string(rows[i].name, (uint32_t)strlen(rows[i].name));
                bi_load(I, &nm, 1);                   /* callable internally */
                value_release(nm);
                loaded++;
            } else if (!rows[i].now && rows[i].was) {
                char path[1600];                      /* (a load above may have moved the shelves: found again) */
                snprintf(path, sizeof path, "%.1200s/%.250s", dirbuf, rows[i].name);
                const char *lbl = lg_label(path);
                int gi = lg_find(lbl, (uint32_t)strlen(lbl));
                if (gi >= 0) { lg_clear_shelf(I, gi); cleared++; }
            }
        }
        printf("packeur: loaded %d; cleared %d\n", loaded, cleared);
    } else
        printf(apply || loaded || cleared ? "packeur: no changes\n" : "packeur: cancelled\n");
    return val_null();
}

static Value bi_clear(Interp *I, Value *args, uint32_t n)
{
    EnvObj *g = I->globals;
    if (!g) return val_null();
    if (n == 0) {                                       /* clear everything user-defined */
        for (uint32_t i = g->n_protected; i < g->count; i++)
            { value_release(g->vals[i]); free((char *)g->names[i]); }
        g->count = g->n_protected;                      /* shadows removed: originals resurface */
        for (size_t gi = 0; gi < g_nlg; gi++) lg_free(&g_lg[gi]);
        g_nlg = 0;                                      /* empty shelves go too */
        return val_null();
    }
    for (uint32_t a = 0; a < n; a++) {
        if (args[a].kind != VAL_STRING)
            runtime_error(I, "clear: expected variable name strings, e.g. clear(\"a\")");
        StrObj *s = as_str(args[a]);
        bool found = false;
        for (uint32_t i = g->n_protected; i < g->count; i++) {
            if (g->namelens[i] == s->len && memcmp(g->names[i], s->data, s->len) == 0) {
                value_release(g->vals[i]); free((char *)g->names[i]);
                g->names[i] = g->names[g->count - 1];   /* swap-remove */
                g->namelens[i] = g->namelens[g->count - 1];
                g->vals[i] = g->vals[g->count - 1];
                g->count--;
                found = true;
                break;
            }
        }
        if (!found) {
            int gi = lg_find(s->data, s->len);
            if (gi < 0)
                runtime_error(I, "clear: no such variable or loaded package '%.*s'",
                              (int)s->len, s->data);
            lg_clear_shelf(I, gi);
        }
    }
    return val_null();
}

/* Payload bytes of a value (arrays, strings, records, closures; scalars 0).
 * Values are trees (no mutation of fields), so plain recursion is safe. */
static size_t value_bytes(Value v)
{
    switch (v.kind) {
    case VAL_ARRAY: {
        ArrObj *a = as_arr(v);
        size_t elt = a->elt == ELT_HDUAL ? 32
                   : a->elt == ELT_COMPLEX || a->elt == ELT_DUAL ? 16 : a->elt == ELT_BOOL ? 1 : 8;
        return sizeof *a + (size_t)a->rows * a->cols * elt;
    }
    case VAL_STRING: return sizeof(StrObj) + as_str(v)->len;
    case VAL_RECORD: {
        RecObj *r = as_rec(v);
        size_t b = sizeof *r;
        for (uint32_t i = 0; i < r->count; i++) b += value_bytes(r->vals[i]);
        return b;
    }
    case VAL_CLOSURE: {
        CloObj *c = (CloObj *)v.as.obj;
        size_t b = sizeof *c;
        for (uint32_t i = 0; i < c->nupvalues; i++) b += value_bytes(c->upvalues[i]);
        return b;
    }
    default: return 0;
    }
}

static void fmt_bytes(FILE *out, double b)
{
    if (b >= 1024.0 * 1024.0 * 1024.0) fprintf(out, "%.1f GB", b / (1024.0 * 1024.0 * 1024.0));
    else if (b >= 1024.0 * 1024.0)     fprintf(out, "%.1f MB", b / (1024.0 * 1024.0));
    else if (b >= 1024.0)              fprintf(out, "%.1f KB", b / 1024.0);
    else                               fprintf(out, "%.0f B", b);
}

static Value bi_mem(Interp *I, Value *args, uint32_t n)
{
    (void)args; (void)n;
    EnvObj *g = I->globals;
    size_t ws = 0; uint32_t nvars = 0;
    if (g)
        for (uint32_t i = 0; i < g->count; i++)
            if (g->vals[i].kind != VAL_BUILTIN) { ws += value_bytes(g->vals[i]); nvars++; }
    fprintf(vout(), "  workspace: %u variable%s, ", nvars, nvars == 1 ? "" : "s");
    fmt_bytes(vout(), (double)ws);
    fputc('\n', vout());
    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) == 0) {
#ifdef __APPLE__
        double rss = (double)ru.ru_maxrss;              /* bytes on macOS */
#else
        double rss = (double)ru.ru_maxrss * 1024.0;     /* kilobytes on Linux */
#endif
        fputs("  process:   peak ", vout());
        fmt_bytes(vout(), rss);
        fputs(" resident\n", vout());
    }
    return val_null();
}

static void help_arity(FILE *out, BuiltinObj *b)
{
    if (b->max_arity == UINT32_MAX)        fprintf(out, "%u or more arguments", b->min_arity);
    else if (b->min_arity == b->max_arity) fprintf(out, "%u argument%s", b->min_arity, b->min_arity == 1 ? "" : "s");
    else                                   fprintf(out, "%u to %u arguments", b->min_arity, b->max_arity);
}

/* ---- help for user/package functions (the docstring law) ------------
 * Signature from the code (always right), description from the comment
 * block captured above the let, examples from its "e.g." lines — the
 * same shape as builtin help. Which shelf (package) a function came from
 * is looked up by name. */
static const char *help_shelf_of(const char *nm, uint32_t len)
{
    for (size_t gi = 0; gi < g_nlg; gi++)
        if (lg_has(&g_lg[gi], nm, len)) return g_lg[gi].path;
    return NULL;
}
/* strip the comment marker and one following space from a doc line */
static const char *doc_line_text(const char *s, const char *e, uint32_t *len)
{
    while (s < e && (*s == ' ' || *s == '\t')) s++;
    if (s < e && (*s == '%' || *s == '#')) s++;
    if (s < e && *s == ' ') s++;
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) e--;
    *len = (uint32_t)(e - s);
    return s;
}
static bool pkg_public_name(const Chunk *c, char *buf, size_t cap);
static void help_closure(FILE *out, CloObj *cl)
{
    const Chunk *c = cl->chunk;
    const char *nm = c->fnamelen ? c->fname : "fn";
    uint32_t nml = c->fnamelen ? c->fnamelen : 2;
    /* A package's function is shown under the name it is CALLED by
     * (norm.pdf), not the name its file gave it (dist_norm_pdf), which
     * nobody outside the package can type (entry 40). One the package does
     * not export keeps its own name, and is said to be a helper. */
    char pub[128];
    bool helper = false;
    if (c->home) {
        if (pkg_public_name(c, pub, sizeof pub)) { nm = pub; nml = (uint32_t)strlen(pub); }
        else helper = c->fnamelen > 0;             /* (a nameless one was made by a package's function) */
    }
    /* parameter text: between "fn" and the first "->" of the lambda source */
    const char *ps = NULL, *pe = NULL;
    if (c->src && c->srclen > 2) {
        const char *s = c->src, *end = c->src + c->srclen;
        if (s + 2 <= end && !strncmp(s, "fn", 2)) {
            s += 2;
            const char *arrow = NULL;
            for (const char *q = s; q + 1 < end; q++)
                if (q[0] == '-' && q[1] == '>') { arrow = q; break; }
            if (arrow) {
                while (s < arrow && (*s == ' ' || *s == '\t')) s++;
                pe = arrow;
                while (pe > s && (pe[-1] == ' ' || pe[-1] == '\t' || pe[-1] == '\n')) pe--;
                ps = s;
            }
        }
    }
    fprintf(out, "  %.*s(%.*s)\n", (int)nml, nm, ps ? (int)(pe - ps) : 0, ps ? ps : "");
    /* description lines, then the provenance line, then examples */
    bool any_desc = false;
    const char *ex[32]; uint32_t exl[32]; int nex = 0;
    if (c->doc && c->doclen) {
        const char *p = c->doc, *end = c->doc + c->doclen;
        bool first = true;
        while (p < end) {
            const char *nl = memchr(p, '\n', (size_t)(end - p));
            const char *le = nl ? nl : end;
            uint32_t L; const char *tx = doc_line_text(p, le, &L);
            if (L >= 4 && !strncmp(tx, "e.g.", 4)) {
                if (nex < 32) { const char *q = tx + 4; uint32_t ql = L - 4;
                    while (ql && *q == ' ') { q++; ql--; }
                    ex[nex] = q; exl[nex] = ql; nex++; }
            } else if (L) {
                /* a leading "name(...): " repeats the signature — drop it,
                 * under the function's own name or the one it is called by */
                if (first && ((L > nml && !strncmp(tx, nm, nml) && tx[nml] == '(') ||
                              (c->fnamelen && L > c->fnamelen && !strncmp(tx, c->fname, c->fnamelen) && tx[c->fnamelen] == '('))) {
                    const char *colon = memchr(tx, ':', L);
                    if (colon) { uint32_t skip = (uint32_t)(colon + 1 - tx);
                        while (skip < L && tx[skip] == ' ') skip++;
                        tx += skip; L -= skip; }
                }
                if (L) { fprintf(out, "      %.*s\n", (int)L, tx); any_desc = true; }
                first = false;
            }
            p = nl ? nl + 1 : end;
        }
    }
    (void)any_desc;
    const char *shelf = c->fnamelen ? help_shelf_of(c->fname, c->fnamelen) : NULL;
    if (c->home) {                                 /* a package's function says so itself (entry 40) */
        Pkg *hp = pkg_of_env(c->home);
        if (hp) shelf = lg_label(hp->path);
    }
    uint32_t np = c->nparams, nd = c->ndefaults;
    fprintf(out, "      %s, ", helper ? "package helper, not exported" : shelf ? "package function" : "your function");
    if (nd) fprintf(out, "%u to %u arguments", np - nd, np);
    else fprintf(out, "%u argument%s", np, np == 1 ? "" : "s");
    if (shelf) fprintf(out, "  (%s)", shelf);
    fputc('\n', out);
    for (int k = 0; k < nex; k++) {
        fprintf(out, "      %s", k == 0 ? "e.g.  " : "      ");
        for (uint32_t i = 0; i < exl[k]; i++) {            /* '%=' is the verifier marker */
            if (ex[k][i] == '%' && i + 1 < exl[k] && ex[k][i+1] == '=') { fputc('%', out); i++; }
            else fputc(ex[k][i], out);
        }
        fputc('\n', out);
    }
}

/* The first description line of a function's docstring (examples skipped),
 * without a leading "name(args): " — whatever name the block wrote there,
 * so "norm.pdf(x, mu, sigma): normal density" gives "normal density". */
static const char *help_doc_summary(const Chunk *c, uint32_t *len)
{
    const char *d = c->doc; uint32_t dl = c->doclen; uint32_t L = 0; const char *tx = "";
    while (d && dl) {
        const char *nl = memchr(d, '\n', dl);
        const char *le = nl ? nl : d + dl;
        tx = doc_line_text(d, le, &L);
        if (L && strncmp(tx, "e.g.", 4)) break;
        L = 0;
        if (!nl) break;
        dl -= (uint32_t)(le + 1 - d); d = le + 1;
    }
    const char *paren = memchr(tx, '(', L), *sp = memchr(tx, ' ', L);
    if (paren && paren > tx && (!sp || sp > paren)) {            /* starts "name(" */
        const char *close = memchr(paren, ')', L - (uint32_t)(paren - tx));
        if (close && close + 1 < tx + L && close[1] == ':') {
            uint32_t sk = (uint32_t)(close + 2 - tx);
            while (sk < L && tx[sk] == ' ') sk++;
            tx += sk; L -= sk;
        }
    }
    *len = L;
    return tx;
}

/* A global by name, the user's binding first: a package may shadow a builtin
 * (dist.cz's norm record over the vector norm), and help must describe the
 * one a bare name would reach. */
static Value *help_global(Interp *I, const char *nm, uint32_t len)
{
    EnvObj *g = I->globals;
    if (!g) return NULL;
    for (uint32_t i = g->count; i-- > g->n_protected; )
        if (g->namelens[i] == len && !memcmp(g->names[i], nm, len)) return &g->vals[i];
    for (uint32_t i = 0; i < g->n_protected && i < g->count; i++)
        if (g->namelens[i] == len && !memcmp(g->names[i], nm, len)) return &g->vals[i];
    return NULL;
}

/* help on a record: its fields, one line each — a function with the first
 * line of its docstring, anything else with what it is. This is the face of
 * a record namespace (dsge, norm): help(dsge) lists what dsge.* offers.
 * `name` is how the caller spelled the record; when help was handed the
 * value itself, the global that holds this very record supplies the name. */
static void help_record(Interp *I, FILE *out, RecObj *r, const char *name, uint32_t namelen)
{
    EnvObj *g = I->globals;
    if (!name)
        for (uint32_t i = 0; g && i < g->count; i++)
            if (g->vals[i].kind == VAL_RECORD && as_rec(g->vals[i]) == r)
                { name = g->names[i]; namelen = g->namelens[i]; break; }
    uint32_t nf = 0; int first = -1;
    for (uint32_t i = 0; i < r->count; i++)
        if (r->vals[i].kind == VAL_CLOSURE || r->vals[i].kind == VAL_BUILTIN) { if (first < 0) first = (int)i; nf++; }
    fputs("  ", out);
    if (name) fprintf(out, "%.*s — ", (int)namelen, name);
    if (nf == r->count && nf) fprintf(out, "a record of %u function%s\n", nf, nf == 1 ? "" : "s");
    else fprintf(out, "a record of %u field%s%s", r->count, r->count == 1 ? "" : "s", nf ? "" : "\n");
    if (nf != r->count && nf) fprintf(out, ", %u of them function%s\n", nf, nf == 1 ? "" : "s");
    for (uint32_t i = 0; i < r->count; i++) {
        char label[96];
        snprintf(label, sizeof label, "%.*s%s%.*s", name ? (int)namelen : 0, name ? name : "",
                 name ? "." : "", (int)r->keylens[i], r->keys[i]);
        Value f = r->vals[i];
        fprintf(out, "    %-16s ", label);
        if (f.kind == VAL_CLOSURE) {
            uint32_t L; const char *tx = help_doc_summary(as_clo(f)->chunk, &L);
            if (L) fprintf(out, "%.*s\n", (int)L, tx); else fputs("a function\n", out);
        } else if (f.kind == VAL_BUILTIN) {
            const BuiltinDoc *d = builtin_info(as_blt(f)->name);
            fprintf(out, "%s\n", d ? d->desc : "a builtin");
        } else if (f.kind == VAL_ARRAY) {
            ArrObj *a = as_arr(f);
            fprintf(out, "a %ux%u %s array\n", a->rows, a->cols, elt_name(a->elt));
        } else if (f.kind == VAL_RECORD) {
            fprintf(out, "a record of %u field%s\n", as_rec(f)->count, as_rec(f)->count == 1 ? "" : "s");
        } else {
            fprintf(out, "a %s value\n", type_name(f.kind));
        }
    }
    if (first >= 0 && name)
        fprintf(out, "  help(%.*s.%.*s) or help(\"%.*s.%.*s\") for any one of them\n",
                (int)namelen, name, (int)r->keylens[first], r->keys[first],
                (int)namelen, name, (int)r->keylens[first], r->keys[first]);
}

/* ---- lookfor: find a function by what it does ----------------------- */
#include <ctype.h>
#include "lookfor_index.inc"   /* GENERATED from the packages */

/* does hay contain every word of the query (case-insensitively)? */
static bool lf_has(const char *hay, const char *w, size_t wl)
{
    for (; *hay; hay++) {
        size_t k = 0;
        while (k < wl && hay[k] && tolower((unsigned char)hay[k]) == tolower((unsigned char)w[k])) k++;
        if (k == wl) return true;
    }
    return false;
}
typedef struct { const char *w[8]; size_t l[8]; int n; } LfQuery;
static bool lf_match(const LfQuery *q, const char *a, const char *b, const char *c)
{
    for (int i = 0; i < q->n; i++)
        if (!(lf_has(a, q->w[i], q->l[i]) || (b && lf_has(b, q->w[i], q->l[i])) ||
              (c && lf_has(c, q->w[i], q->l[i])))) return false;
    return true;
}
/* one result line: the name, then as much of the description as fits */
static void lf_line(FILE *o, const char *name, const char *tag, const char *desc)
{
    enum { ROOM = 84 };
    fprintf(o, "    %-14s ", name);
    size_t used = 0;
    if (tag) { fprintf(o, "[%s] ", tag); used = strlen(tag) + 3; }
    size_t dl = strlen(desc), room = ROOM > used ? ROOM - used : 20;
    if (dl <= room) { fprintf(o, "%s\n", desc); return; }
    size_t cut = room - 1;
    while (cut > room / 2 && desc[cut] != ' ') cut--;             /* break at a word */
    while (cut > 0 && ((unsigned char)desc[cut] & 0xC0) == 0x80) cut--;   /* never inside a UTF-8 character */
    fprintf(o, "%.*s…\n", (int)cut, desc);
}

/* lookfor("words"): every builtin, every package function (loaded or not) and
 * the books' headings whose name or description mentions all the words. */
static Value bi_lookfor(Interp *I, Value *args, uint32_t n)
{
    FILE *o = vout();
    if (n == 0 || args[0].kind != VAL_STRING) {
        if (n == 1 && args[0].kind != VAL_STRING)
            runtime_error(I, "lookfor: give the words in quotes, e.g. lookfor(\"standard deviation\")");
        fputs("  lookfor(\"words\") finds things by what they do: it searches the names and\n"
              "  descriptions of the builtins and of every package function, and the text of the\n"
              "  manual, the book and the packages guide, section by section. Several words must\n"
              "  all appear. At the prompt, lookfor words works too.\n", o);
        return val_null();
    }
    char buf[256]; StrObj *s = as_str(args[0]);
    size_t bl = s->len < sizeof buf - 1 ? s->len : sizeof buf - 1;
    memcpy(buf, s->data, bl); buf[bl] = '\0';
    LfQuery q = { .n = 0 };
    for (char *p = buf; *p && q.n < 8; ) {
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
        if (!*p) break;
        q.w[q.n] = p;
        while (*p && *p != ' ' && *p != '\t' && *p != ',') p++;
        q.l[q.n] = (size_t)(p - q.w[q.n]);
        q.n++;
    }
    if (q.n == 0) runtime_error(I, "lookfor: give at least one word, e.g. lookfor(\"regression\")");

    enum { CAP = 25 };
    size_t total = 0, shown, hits;

    /* builtins: those whose NAME matches first, then the rest */
    shown = hits = 0;
    for (int pass = 0; pass < 2; pass++)
        for (size_t i = 0; i < n_builtin_docs; i++) {
            const BuiltinDoc *d = &builtin_docs[i];
            bool by_name = lf_match(&q, d->name, nullptr, nullptr);
            if (by_name != (pass == 0) || !lf_match(&q, d->name, d->sig, d->desc)) continue;
            if (hits++ == 0) fputs("  builtins — help(name) for the forms and examples\n", o);
            if (shown < CAP) { lf_line(o, d->name, nullptr, d->desc); shown++; }
        }
    if (hits > shown) fprintf(o, "    … and %zu more: add a word to narrow it\n", hits - shown);
    total += hits;

    shown = hits = 0;
    size_t npk = sizeof LOOKFOR_PKG / sizeof *LOOKFOR_PKG;
    for (int pass = 0; pass < 2; pass++)
        for (size_t i = 0; i < npk; i++) {
            bool by_name = lf_match(&q, LOOKFOR_PKG[i].name, nullptr, nullptr);
            if (by_name != (pass == 0) ||
                !lf_match(&q, LOOKFOR_PKG[i].name, LOOKFOR_PKG[i].sig, LOOKFOR_PKG[i].desc)) continue;
            if (hits++ == 0) fputs("  packages — load(\"name\") first, then help(name)\n", o);
            if (shown < CAP) { lf_line(o, LOOKFOR_PKG[i].name, LOOKFOR_PKG[i].pkg, LOOKFOR_PKG[i].desc); shown++; }
        }
    if (hits > shown) fprintf(o, "    … and %zu more: add a word to narrow it\n", hits - shown);
    total += hits;

    /* the books, as text: a section is a hit when its heading and body
     * together mention every word. Headings that match by themselves first. */
    static const struct { const char *doc, *file; } books[] = {
        { "manual", "MANUAL.md" }, { "book", "BOOK.md" }, { "packages", "PACKAGES.md" },
    };
    shown = hits = 0;
    for (int pass = 0; pass < 2; pass++)
        for (size_t b = 0; b < sizeof books / sizeof *books; b++) {
            FILE *f = fopen_asset(books[b].file);
            if (!f) continue;
            char line[2048], title[200] = "";
            unsigned seen = 0, all = (1u << q.n) - 1;
            bool in_title = false, more = true;
            while (more) {
                more = fgets(line, sizeof line, f) != nullptr;
                const char *t = nullptr; size_t tl = 0;
                if (more) {                                   /* does this line open a section? */
                    if (line[0] == '#' && line[1] == '#') {
                        t = line + strspn(line, "#"); t += strspn(t, " ");
                        tl = strcspn(t, "\n");
                    } else if (b == 1 && !strncmp(line, "**Problem ", 10)) {
                        t = line + 2; tl = strcspn(t, "*\n");
                        while (tl && (t[tl - 1] == '.' || t[tl - 1] == ' ')) tl--;
                    }
                }
                if (t || !more) {                             /* close the section that was open */
                    if (title[0] && seen == all && in_title == (pass == 0)) {
                        if (hits++ == 0) fputs("  books — read with: manual, manual book, manual packages\n", o);
                        if (shown < CAP) { lf_line(o, books[b].doc, nullptr, title); shown++; }
                    }
                    if (!more) break;
                    size_t w = 0;                             /* the new title, without ` and * */
                    for (size_t k = 0; k < tl && w + 1 < sizeof title; k++)
                        if (t[k] != '`' && t[k] != '*') title[w++] = t[k];
                    title[w] = '\0';
                    seen = 0;
                    for (int i = 0; i < q.n; i++) if (lf_has(title, q.w[i], q.l[i])) seen |= 1u << i;
                    in_title = seen == all;
                    continue;
                }
                if (seen != all)
                    for (int i = 0; i < q.n; i++)
                        if (!(seen & (1u << i)) && lf_has(line, q.w[i], q.l[i])) seen |= 1u << i;
            }
            fclose(f);
        }
    if (hits > shown) fprintf(o, "    … and %zu more: add a word to narrow it\n", hits - shown);
    total += hits;

    if (total == 0)
        fprintf(o, "  nothing mentions \"%.*s\" — lookfor matches whole or part words in names,\n"
                   "  descriptions and the books; try a shorter or different word\n", (int)s->len, s->data);
    return val_null();
}

static Value bi_help(Interp *I, Value *args, uint32_t n)
{
    (void)I;
    if (n == 1) {
        Value v = args[0];
        if (v.kind == VAL_BUILTIN) {
            BuiltinObj *b = as_blt(v);
            const BuiltinDoc *d = builtin_info(b->name);
            fprintf(vout(), "  %s\n", d ? d->sig : b->name);
            if (d) fprintf(vout(), "      %s\n", d->desc);
            fprintf(vout(), "      builtin, ");
            help_arity(vout(), b);
            fputc('\n', vout());
            if (d && d->ex && d->ex[0]) {
                const char *p = d->ex;
                bool first = true;
                while (*p) {
                    const char *nl = strchr(p, '\n');
                    size_t len = nl ? (size_t)(nl - p) : strlen(p);
                    fprintf(vout(), "      %s", first ? "e.g.  " : "      ");
                    for (size_t i = 0; i < len; i++) {      /* '%=' is the verifier marker; show '%' */
                        if (p[i] == '%' && i + 1 < len && p[i+1] == '=') { fputc('%', vout()); i++; }
                        else fputc(p[i], vout());
                    }
                    fputc('\n', vout());
                    first = false;
                    p += len + (nl ? 1 : 0);
                }
            }
        } else if (v.kind == VAL_CLOSURE) {
            help_closure(vout(), as_clo(v));
        } else if (v.kind == VAL_STRING) {
            /* help("name"): a global by name — the way to ask about a zero-
             * argument function without autocalling it (help(demo) would run
             * the demo); help("pkg"): list a loaded package's functions with
             * their first doc line. */
            StrObj *s = as_str(v);
            EnvObj *g = I->globals;
            /* help("a.b"): a dotted name is a path into a record — whatever
             * help(a.b) describes, so quoted and bare forms agree. A package
             * file ("dsge.cz", "packages/dsge.cz") is not a path. */
            const char *dot = memchr(s->data, '.', s->len);
            bool is_file = memchr(s->data, '/', s->len) ||
                           (s->len > 3 && !memcmp(s->data + s->len - 3, ".cz", 3));
            if (dot && !is_file) {
                const char *p = s->data, *end = s->data + s->len;
                uint32_t hl = (uint32_t)(dot - p);
                Value *cur = help_global(I, p, hl);
                if (!cur) {
                    fprintf(vout(), "  no name called '%.*s' (who lists your names)\n", (int)hl, p);
                    return val_null();
                }
                p = dot + 1;
                for (;;) {
                    const char *nd = memchr(p, '.', (size_t)(end - p));
                    uint32_t kl = (uint32_t)((nd ? nd : end) - p);
                    Value *next = NULL;
                    if (cur->kind == VAL_RECORD) {
                        RecObj *r = as_rec(*cur);
                        for (uint32_t i = 0; i < r->count; i++)
                            if (r->keylens[i] == kl && !memcmp(r->keys[i], p, kl)) { next = &r->vals[i]; break; }
                    }
                    if (!next) {
                        fprintf(vout(), "  '%.*s' has no field '%.*s'%s\n", (int)(p - 1 - s->data), s->data, (int)kl, p,
                                cur->kind == VAL_RECORD ? " (help on the record lists its fields)" : " (it is not a record)");
                        return val_null();
                    }
                    cur = next;
                    if (!nd) break;
                    p = nd + 1;
                }
                if (cur->kind == VAL_RECORD) help_record(I, vout(), as_rec(*cur), s->data, s->len);
                else if (cur->kind == VAL_STRING) fprintf(vout(), "  %.*s: a String value\n", (int)s->len, s->data);
                else { Value a2 = *cur; bi_help(I, &a2, 1); }
                return val_null();
            }
            Value *found = help_global(I, s->data, s->len);
            int gi = -1;
            for (size_t k = 0; k < g_nlg && gi < 0; k++) {
                const char *lp = g_lg[k].path; size_t ll = strlen(lp);
                const char *base = strrchr(lp, '/'); base = base ? base + 1 : lp;
                size_t bl = strlen(base);
                if ((ll == s->len && !memcmp(lp, s->data, ll)) ||
                    (bl == s->len && !memcmp(base, s->data, bl)) ||
                    (bl == s->len + 3 && !memcmp(base, s->data, s->len) && !strcmp(base + s->len, ".cz")))
                    gi = (int)k;
            }
            if (found && found->kind == VAL_CLOSURE) help_closure(vout(), as_clo(*found));
            else if (found && found->kind == VAL_BUILTIN) { Value a2 = *found; bi_help(I, &a2, 1); }
            else if (found && found->kind == VAL_RECORD) {
                /* a record namespace: the record is the face, also when a
                 * package shares its name (dsge the record, dsge.cz the file) */
                help_record(I, vout(), as_rec(*found), s->data, s->len);
                if (gi >= 0 && g_lg[gi].n > 1)     /* (a package whose one name is this record has no more to list) */
                    fprintf(vout(), "  (also the loaded package %s: who(\"%.*s\") lists its %zu names)\n",
                            g_lg[gi].path, (int)s->len, s->data, g_lg[gi].n);
            }
            else if (gi >= 0) {
                fprintf(vout(), "  %s — %zu name%s\n", g_lg[gi].path, g_lg[gi].n, g_lg[gi].n == 1 ? "" : "s");
                int nrec = 0; char recname[96] = "";
                for (size_t m = 0; m < g_lg[gi].n; m++) {
                    /* the user's binding of the name, not a builtin it covers (dist's norm) */
                    Value *mv = help_global(I, g_lg[gi].names[m], g_lg[gi].lens[m]);
                    for (uint32_t i = 0; mv && g && i < g->count; i++) {
                        if (&g->vals[i] != mv) continue;
                        if (g->vals[i].kind == VAL_RECORD) {       /* a record: name what it holds */
                            RecObj *r = as_rec(g->vals[i]);
                            fprintf(vout(), "    %-16.*s", (int)g->namelens[i], g->names[i]);
                            if (r->count && r->vals[0].kind == VAL_CLOSURE) nrec++;
                            if (recname[0] == '\0' && r->count && r->vals[0].kind == VAL_CLOSURE)
                                snprintf(recname, sizeof recname, "%.*s.%.*s", (int)g->namelens[i], g->names[i],
                                         (int)r->keylens[0], r->keys[0]);
                            int col = 21;
                            for (uint32_t f = 0; f < r->count; f++) {
                                if (col + (int)r->keylens[f] > 76 && f + 1 < r->count) { fputs(" ...", vout()); break; }
                                fprintf(vout(), " %.*s", (int)r->keylens[f], r->keys[f]);
                                col += 1 + (int)r->keylens[f];
                            }
                            fputc('\n', vout());
                            break;
                        }
                        if (g->vals[i].kind != VAL_CLOSURE) break;
                        const Chunk *c = as_clo(g->vals[i])->chunk;
                        /* first non-example doc line, minus a leading "name(...): " */
                        const char *d = c->doc; uint32_t dl = c->doclen; uint32_t L = 0; const char *tx = "";
                        while (d && dl) {
                            const char *nl = memchr(d, '\n', dl);
                            const char *le = nl ? nl : d + dl;
                            tx = doc_line_text(d, le, &L);
                            if (L && strncmp(tx, "e.g.", 4)) break;
                            L = 0;
                            if (!nl) break;
                            dl -= (uint32_t)(le + 1 - d); d = le + 1;
                        }
                        if (L > c->fnamelen && !strncmp(tx, c->fname, c->fnamelen) && tx[c->fnamelen] == '(') {
                            const char *colon = memchr(tx, ':', L);
                            if (colon) {
                                uint32_t sk = (uint32_t)(colon + 1 - tx);
                                while (sk < L && tx[sk] == ' ') sk++;
                                tx += sk; L -= sk;
                            }
                        }
                        if (L >= 9 && !strncmp(tx, "internal", 8)) break;   /* helpers stay out */
                        fprintf(vout(), "    %-16.*s %.*s\n", (int)g->namelens[i], g->names[i], (int)L, tx);
                        break;
                    }
                }
                if (nrec && recname[0])
                    fprintf(vout(), "  help(name) for any one of them; help(%s) for one function of a record\n", recname);
                else
                    fprintf(vout(), "  help(\"name\") or help(name) for any one of them\n");
            }
            else if (found && found->kind != VAL_STRING) { Value a2 = *found; bi_help(I, &a2, 1); }   /* x = an array: its shape */
            else if (found) fprintf(vout(), "  %.*s: a %s value\n", (int)s->len, s->data, type_name(found->kind));
            else {
                /* not loaded, but a package by that name exists: say how to load it */
                char nm[256], pth[1200], tried[16][1024]; int nt = 0;
                snprintf(nm, sizeof nm, "%.*s", (int)s->len, s->data);
                size_t pl;
                if (s->len < sizeof nm && !memchr(s->data, '/', s->len) &&
                    load_resolve(nm, pth, sizeof pth, tried, &nt) &&
                    (pl = strlen(pth)) > 3 && !strcmp(pth + pl - 3, ".cz"))
                    fprintf(vout(), "  '%s' is a package that is not loaded: load(\"%s\"), then help(%s)\n", nm, nm, nm);
                else
                    fprintf(vout(), "  no name or loaded package called '%.*s' (who lists both) — "
                                    "lookfor(\"%.*s\") searches descriptions\n",
                            (int)s->len, s->data, (int)s->len, s->data);
            }
        } else if (v.kind == VAL_ARRAY) {
            ArrObj *a = as_arr(v);
            fprintf(vout(), "  a %ux%u %s array\n", a->rows, a->cols, elt_name(a->elt));
        } else if (v.kind == VAL_SPARSE) {
            SpObj *s = as_sp(v);
            fprintf(vout(), "  sparse %ux%u, nnz = %u\n", s->rows, s->cols, s->nnz);
        } else if (v.kind == VAL_TENSOR) {
            char sb[96];
            fprintf(vout(), "  a %s tensor\n", ten_shape(sb, sizeof sb, as_ten(v)->rank, as_ten(v)->dims));
        } else if (v.kind == VAL_RECORD) {
            help_record(I, vout(), as_rec(v), NULL, 0);
        } else {
            fprintf(vout(), "  a %s value\n", type_name(v.kind));
        }
        return val_null();
    }

    /* help() — grouped catalogue of builtins, then a language cheat-sheet */
    static const struct { const char *cat, *label; } groups[] = {
        { "core",    "core" },        { "make",    "constructors" }, { "reduce",  "reductions" },
        { "array",   "arrays" },      { "string",  "strings" },      { "math",    "math" },
        { "trig",    "trigonometry" },{ "complex", "complex" },      { "linalg",  "linear algebra" },
        { "solve",   "solvers" },     { "io",      "data files" },   { "plot",    "plotting" },
        { "random",  "random" },      { "test",    "predicates" },   { "hof",     "higher-order" },
        { "autodiff","autodiff" },
        { "repl",    "repl commands" },
    };
    fputs("Cozy builtins  —  help(name) for detail, e.g. help(svd)\n\n", vout());
    for (size_t gi = 0; gi < sizeof groups / sizeof *groups; gi++) {
        fprintf(vout(), "  %-15s", groups[gi].label);
        int col = 0;
        for (size_t i = 0; i < n_builtin_docs; i++) {
            if (strcmp(builtin_docs[i].cat, groups[gi].cat) != 0) continue;
            if (col && col % 8 == 0) fprintf(vout(), "\n  %-15s", "");
            fprintf(vout(), " %s", builtin_docs[i].name);
            col++;
        }
        fputc('\n', vout());
    }
    fputs("\nLanguage\n", vout());
    fputs("  let x = v              bind a variable;  x = v reassigns an existing one\n", vout());
    fputs("  fn x -> expr           a function;  call f(x),  pipe  x |> f  or  x |> f(@)\n", vout());
    fputs("  if c then a else b end   for i = 1:n do .. end   while c do .. end\n", vout());
    fputs("  break  continue  return [v]    inside loops / functions\n", vout());
    fputs("  let x = v in expr      local binding (an expression)\n", vout());
    fputs("  A[i] / A[i, j] / A[:]  indexing (1-based; 'end' is the last index)\n", vout());
    fputs("  # comment    trailing ; hides a line's result\n", vout());
    fputs("  format short|long|\"short e\"   number display     more on|off   paging (REPL)\n", vout());
    fputs("  pretty on|off   aligned multi-line matrices (REPL)\n", vout());
    fputs("  manual [doc]    page rendered docs: manual, manual packages|changelog|lessons|design (REPL)\n", vout());
    fputs("  !cmd   run a shell command (REPL)       system(\"cmd\")   run one, get its exit code\n", vout());
    return val_null();
}

/* help or lookfor, written to `out`, for a host that shows it somewhere
 * other than the console (cozy-qt's Docs pane). One word, or a dotted name,
 * is help's; several words are lookfor's. Called on the host's thread while
 * the REPL waits, with no evaluation running: a raise would have nowhere to
 * land, so it lands here and its message is the text. */
static void help_text_guarded(Interp *I, Value *s, bool words, FILE *out)
{
    Value *volatile sv = s;
    FILE  *volatile o = out;
    volatile bool   w = words;
    jmp_buf saved;
    memcpy(saved, I->jmp, sizeof(jmp_buf));
    bool had = I->had_error;
    value_set_out(o);
    if (setjmp(I->jmp) == 0) {
        if (w) bi_lookfor(I, sv, 1);
        else   bi_help(I, sv, 1);
    } else
        fprintf(o, "  %s\n", I->err);
    value_set_out(nullptr);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    I->had_error = had;
}
void cozy_help_text(Interp *I, const char *what, FILE *out)
{
    while (*what == ' ') what++;
    size_t len = strlen(what);
    while (len && what[len - 1] == ' ') len--;
    Value s = val_string(what, (uint32_t)len);
    help_text_guarded(I, &s, memchr(what, ' ', len) != nullptr, out);
    value_release(s);
}

/* ------------------------------------------------------------------ */
static void rng_seed(Interp *I, uint64_t seed);
void interp_init(Interp *I) { *I = (Interp){0}; value_refuse = vm_refuse; rng_seed(I, 0x9E3779B97F4A7C15ULL); }

/* ------------------------------------------------------------------ */
/* linear algebra                                                      */
/* ------------------------------------------------------------------ */
/* extract a real matrix into a fresh double[rows*cols]; complex errors */
/* extract any real/complex array into a fresh Cplx[rows*cols]; the algorithms
 * below all compute in Cplx, so real inputs flow through unchanged (real
 * arithmetic keeps imaginary parts exactly zero) and complex inputs just work. */
static Cplx *to_cplx(Interp *I, Value v, uint32_t *rows, uint32_t *cols, const char *who)
{
    if (is_sparse(v))
        runtime_error(I, "%s on sparse is not supported — load(\"sparselin.cz\") for cg and powerit "
                         "on S * v, or %s(dense(S)) if it fits in memory",
                      who, who);
    if (!is_array(v)) runtime_error(I, "%s: expected a matrix, got %s", who, type_name(v.kind));
    ArrObj *a = as_arr(v);
    if (a->elt == ELT_DUAL || a->elt == ELT_HDUAL)
        runtime_error(I, "%s on dual matrices is not supported — derivatives pass through elementwise "
                         "operations, products, reductions, \\, /, inv, det and chol; dualval(A) for the value part", who);
    if (a->elt == ELT_STRING || a->elt == ELT_DATE)      /* (validate, then allocate) */
        runtime_error(I, "%s: expected a numeric matrix, got %s elements", who, elt_name(a->elt));
    *rows = a->rows; *cols = a->cols;
    size_t nn = (size_t)a->rows * a->cols;
    Cplx *d = malloc((nn ? nn : 1) * sizeof *d);
    for (size_t k = 0; k < nn; k++) {
        Value e = arr_get(a, k);
        d[k] = (e.kind == VAL_BOOL) ? (Cplx){ e.as.b ? 1.0 : 0.0, 0.0 } : as_cplx(e);
    }
    return d;
}
static Value from_cplx(const Cplx *d, uint32_t rows, uint32_t cols, bool real_out)
{
    Value out = val_array(real_out ? ELT_FLOAT : ELT_COMPLEX, rows, cols);
    size_t nn = (size_t)rows * cols;
    if (real_out) { double *o = (double *)as_arr(out)->data; for (size_t k = 0; k < nn; k++) o[k] = d[k].re; }
    else          { Cplx   *o = (Cplx   *)as_arr(out)->data; for (size_t k = 0; k < nn; k++) o[k] = d[k]; }
    return out;
}
static bool   arr_real(Value v)  { return as_arr(v)->elt != ELT_COMPLEX; }
static Value record2(const char *k1, Value v1, const char *k2, Value v2)
{
    Value r = val_record(2); RecObj *o = as_rec(r);
    o->keys[0] = k1; o->keylens[0] = (uint32_t)strlen(k1); o->vals[0] = v1;
    o->keys[1] = k2; o->keylens[1] = (uint32_t)strlen(k2); o->vals[1] = v2;
    return r;
}
static Value record3(const char *k1, Value v1, const char *k2, Value v2, const char *k3, Value v3)
{
    Value r = val_record(3); RecObj *o = as_rec(r);
    o->keys[0] = k1; o->keylens[0] = (uint32_t)strlen(k1); o->vals[0] = v1;
    o->keys[1] = k2; o->keylens[1] = (uint32_t)strlen(k2); o->vals[1] = v2;
    o->keys[2] = k3; o->keylens[2] = (uint32_t)strlen(k3); o->vals[2] = v3;
    return r;
}
static Value record4(const char *k1, Value v1, const char *k2, Value v2,
                     const char *k3, Value v3, const char *k4, Value v4)
{
    Value r = val_record(4); RecObj *o = as_rec(r);
    o->keys[0] = k1; o->keylens[0] = (uint32_t)strlen(k1); o->vals[0] = v1;
    o->keys[1] = k2; o->keylens[1] = (uint32_t)strlen(k2); o->vals[1] = v2;
    o->keys[2] = k3; o->keylens[2] = (uint32_t)strlen(k3); o->vals[2] = v3;
    o->keys[3] = k4; o->keylens[3] = (uint32_t)strlen(k4); o->vals[3] = v4;
    return r;
}
static double vmag(Value v)
{
    return v.kind == VAL_COMPLEX ? hypot(v.as.z.re, v.as.z.im) : fabs(as_double(v));
}

static Value bi_eye(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (args[0].kind != VAL_INT || args[0].as.i < 0)
        runtime_error(I, "eye: size must be a non-negative Int%s", int_hint(args[0].kind));
    int64_t d = args[0].as.i;
    if (d > DIM_MAX) runtime_error(I, "eye: size %lld too large (limit %lld)", (long long)d, (long long)DIM_MAX);
    check_cells(I, d, d, "eye");
    return identity((uint32_t)d);
}

static Value bi_diag(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (!is_array(args[0])) runtime_error(I, "diag: expected an array");
    ArrObj *a = as_arr(args[0]);
    EltType et = a->elt == ELT_BOOL ? ELT_INT : a->elt;
    if (a->rows == 1 || a->cols == 1) {              /* vector -> diagonal matrix */
        uint32_t len = a->rows * a->cols;
        check_cells(I, (int64_t)len, (int64_t)len, "diag");
        Value out = val_array(et, len, len);
        for (uint32_t k = 0; k < len; k++) arr_set(as_arr(out), (size_t)k * len + k, arr_get(a, k));
        return out;
    }
    uint32_t m = a->rows < a->cols ? a->rows : a->cols;  /* matrix -> diagonal vector */
    Value out = val_array(et, m, 1);
    for (uint32_t i = 0; i < m; i++) arr_set(as_arr(out), i, arr_get(a, (size_t)i * a->cols + i));
    return out;
}

/* ---- linear algebra of dual matrices (0.1.90; design entry 43) -------------
 * A \ B, B / A, inv, det and chol of matrices that carry derivative parts:
 * dual (forward mode, and the names of a recording tape) and hyper-dual.
 *
 * Nothing is factored in dual arithmetic. Each function is computed on the
 * VALUES by the real kernel, exactly as for a real matrix, and that answer
 * is the value part of the result to the bit: A \ b does not depend on
 * whether b carries a derivative. The derivative parts are a correction:
 *
 *     solve    X <- X + A0 \ (B - A X),   from X = X0
 *
 * which is Newton's step for A X = B. Each pass is exact to one more order
 * in eps: the error after a pass is the error before it times
 * (I - inv(A0) A), which has no value part. Dual numbers have eps^2 = 0, so
 * one pass is exact; a hyper-dual has eps1 eps2, so two are. The pass is
 * made of a product, a subtraction and a solve with a REAL matrix, which is
 * linear in its right-hand side:
 *   - off the tape that solve is the real kernel's on the planes of the
 *     residual, side by side (ad_plane_solve), and the product is
 *     matmul_dual's;
 *   - while a tape records, derivative parts are names and cannot be solved
 *     for, so the solve is a product by the constant matrix inv(A0). The
 *     whole correction is then two matrix-product records and one
 *     subtraction, which the backward pass already knows how to run.
 * inv(A) is A \ I. B / A is (A' \ B')', as it always was.
 *
 * chol, with L0 the real factor, Li its inverse, and Phi keeping the lower
 * triangle and halving the diagonal:
 *     dL = L0 Phi(Li dA Li')
 * on the planes off the tape (ad_chol_planes, which also has the second
 * order), and as three recorded products on it.
 *
 * det is a number. Up to 4 x 4 it is expanded along its rows in the
 * elements' own arithmetic: a polynomial, exact where its inputs are. From
 * 5 x 5 its first derivative is the sum of G .* dA with G the cofactor
 * matrix (det(A0) inv(A0)' where A0 is regular; sigma U diag(c) V' from the
 * SVD where it is singular, c_i the product of the other singular values
 * and sigma = det(U) det(V)), computed as one product of 1 x n^2 by
 * n^2 x 1, so one record on a tape. The second derivative (hyper-duals,
 * which no tape carries) is taken on the planes. Both hold AT a singular
 * matrix, where the inverse does not exist and the derivative does.
 *
 * Temporaries live in the caller's array, which a guard releases on a raise
 * (the tape can fill, a kind can be refused, the matrix can be singular). */
#define AD_T 12
typedef Value (*AdBody)(Interp *I, Value A, Value B, Value *t);

[[gnu::noinline]] static Value ad_guarded(Interp *I, AdBody body, Value A, Value B)
{
    volatile Value keep[AD_T];
    Value *t = (Value *)keep;
    for (int i = 0; i < AD_T; i++) t[i] = val_null();
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        for (int i = 0; i < AD_T; i++) value_release(t[i]);
        longjmp(I->jmp, 1);
    }
    Value r = body(I, A, B, t);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    for (int i = 0; i < AD_T; i++) value_release(t[i]);
    return r;
}
static inline void ad_drop(Value *slot) { value_release(*slot); *slot = val_null(); }

/* the value part of a real, dual or hyper-dual matrix, as a Float matrix */
static Value ad_values(const ArrObj *a)
{
    size_t n = (size_t)a->rows * a->cols;
    Value out = val_array(ELT_FLOAT, a->rows, a->cols);
    double *o = (double *)as_arr(out)->data;
    if (a->elt == ELT_DUAL)       for (size_t q = 0; q < n; q++) o[q] = ((const Dual *)a->data)[q].v;
    else if (a->elt == ELT_HDUAL) for (size_t q = 0; q < n; q++) o[q] = ((const HDual *)a->data)[q].v;
    else if (a->elt == ELT_FLOAT) { if (n) memcpy(o, a->data, n * sizeof(double)); }
    else for (size_t q = 0; q < n; q++) { Value e = arr_get(a, q); o[q] = e.kind == VAL_BOOL ? (e.as.b ? 1.0 : 0.0) : as_double(e); }
    return out;
}
/* z, fresh from a product or a sum, gets the real answer v0 as its value part */
static void ad_set_values(Value z, Value v0)
{
    ArrObj *a = as_arr(z);
    const double *v = (const double *)as_arr(v0)->data;
    size_t n = (size_t)a->rows * a->cols;
    if (a->elt == ELT_DUAL) {
        bool fin = true;
        for (size_t q = 0; q < n; q++) { ((Dual *)a->data)[q].v = v[q]; fin = fin && isfinite(v[q]); }
        if (g_tape && !fin) g_tape->bad = true;
    } else if (a->elt == ELT_HDUAL)
        for (size_t q = 0; q < n; q++) ((HDual *)a->data)[q].v = v[q];
}
/* the same elements, read in another shape (row-major both ways) */
static Value ad_reshape(Value A, uint32_t rows, uint32_t cols)
{
    const ArrObj *a = as_arr(A);
    Value out = val_array(a->elt, rows, cols);
    size_t n = (size_t)rows * cols;
    for (size_t q = 0; q < n; q++) arr_set(as_arr(out), q, arr_get(a, q));
    return out;
}
/* the symmetric matrix whose lower triangle is A's: what chol reads */
static Value ad_lowersym(Value A)
{
    const ArrObj *a = as_arr(A);
    uint32_t n = a->rows;
    Value out = val_array(a->elt, n, n);
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t j = 0; j < n; j++)
            arr_set(as_arr(out), (size_t)i * n + j, arr_get(a, i >= j ? (size_t)i * n + j : (size_t)j * n + i));
    return out;
}
/* Phi(M) into *slot: the lower triangle of M, half its diagonal, zeros above
 * (constants: they depend on nothing). The halving is arithmetic, so on a
 * tape it is recorded. */
static void ad_phi(Interp *I, Value M, Value *slot)
{
    const ArrObj *a = as_arr(M);
    uint32_t n = a->rows;
    *slot = val_array(a->elt, n, n);
    ArrObj *o = as_arr(*slot);
    Value zero = a->elt == ELT_HDUAL ? val_hdual(0, 0, 0, 0) : a->elt == ELT_DUAL ? val_dual(0, 0) : val_float(0);
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t j = 0; j < n; j++) {
            size_t q = (size_t)i * n + j;
            if (j > i)       arr_set(o, q, zero);
            else if (j < i)  arr_set(o, q, arr_get(a, q));
            else             arr_set(o, q, scalar_arith_k(I, AR_MUL, arr_get(a, q), val_float(0.5)));
        }
}

/* A0 \ R for a real A0 and a dual or hyper-dual R, when no tape records.
 * The solve is linear in R, so R's planes (value, eps; or value, eps1, eps2,
 * eps1 eps2) are solved side by side as one real system with 2 m or 4 m
 * right-hand sides: one elimination, and no inverse formed. *slot holds the
 * planes meanwhile. */
static Value ad_plane_solve(Interp *I, Value A0, Value R, Value *slot)
{
    const ArrObj *r = as_arr(R);
    uint32_t n = r->rows, m = r->cols;
    int nc = r->elt == ELT_HDUAL ? 4 : 2;
    const double *d = (const double *)r->data;
    *slot = val_array(ELT_FLOAT, n, m * (uint32_t)nc);
    double *P = (double *)as_arr(*slot)->data;
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t j = 0; j < m; j++)
            for (int c = 0; c < nc; c++)
                P[(size_t)i * m * (size_t)nc + (size_t)c * m + j] = d[((size_t)i * m + j) * (size_t)nc + (size_t)c];
    Value X = mldivide(I, A0, *slot);
    const double *x = (const double *)as_arr(X)->data;
    Value out = val_array(r->elt, n, m);
    double *o = (double *)as_arr(out)->data;
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t j = 0; j < m; j++)
            for (int c = 0; c < nc; c++)
                o[((size_t)i * m + j) * (size_t)nc + (size_t)c] = x[(size_t)i * m * (size_t)nc + (size_t)c * m + j];
    value_release(X);
    ad_drop(slot);
    return out;
}

/* slots 0..9. A is n x n, B n x m, one of them at least dual or hyper-dual */
[[gnu::noinline]] static Value ad_solve_body(Interp *I, Value A, Value B, Value *t)
{
    const ArrObj *a = as_arr(A), *b = as_arr(B);
    int p = (a->elt == ELT_HDUAL || b->elt == ELT_HDUAL) ? 2 : 1;
    bool rec = g_tape != nullptr;                      /* recording: derivative parts are names, not numbers */
    t[0] = ad_values(a);
    t[1] = ad_values(b);
    Value Aop = elt_is_ad(a->elt) ? A : t[0];          /* a real operand enters as its values */
    Value Bop = elt_is_ad(b->elt) ? B : t[1];          /* (a Bool counts as 1 or 0, as in A \ b) */
    t[2] = mldivide(I, t[0], t[1]);                    /* X0: the real solve, with its refusals */
    /* The correction is C times a residual. On a tape that is a product by
     * the constant matrix C = inv(A0), which the backward pass can transpose.
     * Off it, it is another solve with A0, on the residual's planes. */
    if (rec) t[3] = inv_via_solve(I, t[0], a->rows);
    t[4] = value_retain(t[2]);                         /* X */
    for (int it = 1; it <= p; it++) {
        t[5] = matmul(I, Aop, t[4]);
        t[6] = elementwise(I, AR_SUB, Bop, t[5]);
        t[7] = rec ? matmul(I, t[3], t[6]) : ad_plane_solve(I, t[0], t[6], &t[9]);
        /* with one pass, X0 + C (B - A X0) differs from the correction only
         * in its value part, which is about to be replaced: the sum is skipped */
        t[8] = p == 1 ? value_retain(t[7]) : elementwise(I, AR_ADD, t[4], t[7]);
        ad_drop(&t[4]); ad_drop(&t[5]); ad_drop(&t[6]); ad_drop(&t[7]);
        t[4] = t[8]; t[8] = val_null();
    }
    ad_set_values(t[4], t[2]);
    Value out = t[4]; t[4] = val_null();
    return out;
}
static Value ad_solve(Interp *I, Value A, Value B)
{
    const ArrObj *a = as_arr(A), *b = as_arr(B);
    if (a->elt == ELT_COMPLEX || b->elt == ELT_COMPLEX)
        runtime_error(I, "dual and complex do not mix — dualval(x) to take the value part first");
    if (a->elt == ELT_BOOL && b->elt == ELT_BOOL) runtime_error(I, "left division: expected numeric matrices");
    if (a->cols != a->rows)
        runtime_error(I, "left division: least squares (A is %ux%u) does not carry derivatives — "
                         "the normal equations do: (A' * A) \\ (A' * b)", a->rows, a->cols);
    if (b->rows != a->rows)
        runtime_error(I, "left division dimensions disagree: %ux%u \\ %ux%u%s",
                      a->rows, a->cols, b->rows, b->cols, hint_1x1(a->rows, a->cols, b->rows, b->cols));
    if (a->rows == 0 || b->cols == 0)                  /* nothing to solve, and nothing to differentiate */
        return val_array(elt_is_ad(a->elt) ? a->elt : b->elt, a->rows, b->cols);
    return ad_guarded(I, ad_solve_body, A, B);
}
/* inv(A) = A \ I. slot 10 holds the identity */
static Value ad_inv_body(Interp *I, Value A, Value B, Value *t)
{
    (void)B;
    t[10] = identity(as_arr(A)->rows);
    return ad_solve_body(I, A, t[10], t);
}

static Value bi_chol(Interp *I, Value *args, uint32_t n);
/* the inverse of a lower triangular matrix (a Float matrix with a nonzero
 * diagonal: a Cholesky factor), by forward substitution on each column of
 * the identity: n^3 / 6 multiplications, where the general inverse of the
 * same matrix, by elimination, costs sixteen times that */
static Value ad_tril_inverse(Value Lv)
{
    uint32_t n = as_arr(Lv)->rows;
    const double *L = (const double *)as_arr(Lv)->data;
    Value out = val_array(ELT_FLOAT, n, n);
    double *X = (double *)as_arr(out)->data;
    memset(X, 0, (size_t)n * n * sizeof *X);
    for (uint32_t j = 0; j < n; j++) {
        X[(size_t)j * n + j] = 1.0 / L[(size_t)j * n + j];
        for (uint32_t i = j + 1; i < n; i++) {
            double acc = 0.0;
            for (uint32_t k = j; k < i; k++) acc += L[(size_t)i * n + k] * X[(size_t)k * n + j];
            X[(size_t)i * n + j] = -acc / L[(size_t)i * n + i];
        }
    }
    return out;
}
/* chol when no tape records, on the planes. With S_k the k-th derivative
 * plane of A (made symmetric from its lower triangle, which is what chol
 * reads), L0 the real factor and Li its inverse:
 *     L_k  = L0 Phi(Li S_k Li')                              k = 1, 2
 *     L_12 = L0 Phi(Li (S_12 - L_1 L_2' - L_2 L_1') Li')
 * the second being the first applied to what A = L L' leaves at order
 * eps1 eps2. Three real products for a dual, ten for a hyper-dual. */
static Value ad_chol_planes(Value A, Value L0v, Value Liv)
{
    const ArrObj *a = as_arr(A);
    uint32_t n = a->rows;
    size_t cells = (size_t)n * n;
    int nc = a->elt == ELT_HDUAL ? 4 : 2;
    const double *d = (const double *)a->data, *L0 = (const double *)as_arr(L0v)->data, *Li = (const double *)as_arr(Liv)->data;
    double *Lit = malloc(cells * sizeof *Lit), *S = malloc(cells * sizeof *S), *T = malloc(cells * sizeof *T);
    double *Lk = malloc(3 * cells * sizeof *Lk), *Q = nc == 4 ? malloc(cells * sizeof *Q) : nullptr;
    if (!Lit || !S || !T || !Lk || (nc == 4 && !Q)) abort();
    for (uint32_t i = 0; i < n; i++) for (uint32_t j = 0; j < n; j++) Lit[(size_t)i * n + j] = Li[(size_t)j * n + i];
    for (int k = 1; k < nc; k++) {
        for (uint32_t i = 0; i < n; i++)
            for (uint32_t j = 0; j < n; j++)
                S[(size_t)i * n + j] = d[(i >= j ? (size_t)i * n + j : (size_t)j * n + i) * (size_t)nc + (size_t)k];
        if (k == 3) {
            double *L1 = Lk, *L2 = Lk + cells;
            for (uint32_t i = 0; i < n; i++) for (uint32_t j = 0; j < n; j++) T[(size_t)i * n + j] = L2[(size_t)j * n + i];
            gemm_real(L1, T, Q, n, n, n);                                  /* L_1 L_2' */
            for (uint32_t i = 0; i < n; i++) for (uint32_t j = 0; j < n; j++) S[(size_t)i * n + j] -= Q[(size_t)i * n + j] + Q[(size_t)j * n + i];
        }
        gemm_real(Li, S, T, n, n, n);
        gemm_real(T, Lit, S, n, n, n);
        for (uint32_t i = 0; i < n; i++) {                                 /* Phi */
            S[(size_t)i * n + i] *= 0.5;
            for (uint32_t j = i + 1; j < n; j++) S[(size_t)i * n + j] = 0.0;
        }
        gemm_real(L0, S, Lk + (size_t)(k - 1) * cells, n, n, n);
    }
    Value out = val_array(a->elt, n, n);
    double *o = (double *)as_arr(out)->data;
    for (size_t q = 0; q < cells; q++) {
        o[q * (size_t)nc] = L0[q];
        for (int k = 1; k < nc; k++) o[q * (size_t)nc + (size_t)k] = (q % n > q / n) ? 0.0 : Lk[(size_t)(k - 1) * cells + q];
    }
    free(Lit); free(S); free(T); free(Lk); free(Q);
    return out;
}

/* slots 0..8 */
[[gnu::noinline]] static Value ad_chol_body(Interp *I, Value A, Value B, Value *t)
{
    (void)B;
    const ArrObj *a = as_arr(A);
    t[0] = ad_values(a);
    t[1] = bi_chol(I, &t[0], 1);                       /* L0, or "not positive definite" */
    t[2] = ad_tril_inverse(t[1]);                      /* Li */
    if (!g_tape || a->elt == ELT_HDUAL) return ad_chol_planes(A, t[1], t[2]);
    /* recording: L0 Phi(Li A Li'), as three recorded products. (Li A Li'
     * and Li (A - L0 L0') Li' differ by a constant, the identity: that
     * changes the value part, which is replaced below, and no derivative.) */
    t[3] = transpose(I, t[2], false);
    t[4] = ad_lowersym(A);                             /* chol reads the lower triangle: so does its derivative */
    t[5] = matmul(I, t[2], t[4]);
    t[6] = matmul(I, t[5], t[3]);
    ad_phi(I, t[6], &t[7]);
    t[8] = matmul(I, t[1], t[7]);
    ad_set_values(t[8], t[1]);
    Value out = t[8]; t[8] = val_null();
    return out;
}

/* C = inv(A) on doubles (A is kept); false if elimination meets a zero pivot */
static bool ad_inverse(const double *A, uint32_t n, double *C)
{
    size_t cells = (size_t)n * n;
    int rc;
    memset(C, 0, cells * sizeof *C);
    for (uint32_t i = 0; i < n; i++) C[(size_t)i * n + i] = 1.0;
    if (cozy_linalg()->solve_d) {
        double *LU = malloc(cells * sizeof *LU);
        if (!LU) abort();
        memcpy(LU, A, cells * sizeof *LU);
        rc = cozy_linalg()->solve_d(LU, C, n, n);
        free(LU);
    } else {
        Cplx *LU = malloc(cells * sizeof *LU), *X = malloc(cells * sizeof *X);
        if (!LU || !X) abort();
        for (size_t q = 0; q < cells; q++) { LU[q] = (Cplx){ A[q], 0 }; X[q] = (Cplx){ C[q], 0 }; }
        rc = cozy_linalg()->solve(LU, X, n, n);
        for (size_t q = 0; q < cells; q++) C[q] = X[q].re;
        free(LU); free(X);
    }
    if (rc != 0) return false;
    for (size_t q = 0; q < cells; q++) if (!isfinite(C[q])) return false;
    return true;
}
/* det of a real matrix on doubles (A is kept). A nan among the entries is
 * a nan determinant, decided here and not by the kernel: LAPACK's pivot
 * search steps over a nan, can then meet a zero pivot, and reports a
 * singular matrix, which made det([nan, 2; 2, 4]) exactly 0 on OpenBLAS
 * (found at 0.1.90; the built-in kernel carried the nan through). */
static double ad_rdet(const double *A, uint32_t n)
{
    size_t cells = (size_t)n * n;
    double d;
    for (size_t q = 0; q < cells; q++) if (isnan(A[q])) return NAN;
    if (cozy_linalg()->det_d) {
        double *M = malloc(cells * sizeof *M);
        if (!M) abort();
        memcpy(M, A, cells * sizeof *M);
        cozy_linalg()->det_d(M, n, &d);
        free(M);
    } else {
        Cplx *M = malloc(cells * sizeof *M), z;
        if (!M) abort();
        for (size_t q = 0; q < cells; q++) M[q] = (Cplx){ A[q], 0 };
        cozy_linalg()->det(M, n, &z);
        free(M);
        d = z.re;
    }
    return d;
}
static void svd_thin(const Cplx *Araw, uint32_t m, uint32_t nc, bool ro, Cplx *U, double *s, Cplx *V);
/* A = U diag(s) V' for a square real matrix, on doubles; sigma = det(U) det(V), +1 or -1 */
static double ad_svd(const double *A, uint32_t n, double *U, double *s, double *V)
{
    size_t cells = (size_t)n * n;
    Cplx *Az = malloc(cells * sizeof *Az), *Uz = malloc(cells * sizeof *Uz), *Vz = malloc(cells * sizeof *Vz);
    if (!Az || !Uz || !Vz) abort();
    for (size_t q = 0; q < cells; q++) Az[q] = (Cplx){ A[q], 0 };
    svd_thin(Az, n, n, true, Uz, s, Vz);
    for (size_t q = 0; q < cells; q++) { U[q] = Uz[q].re; V[q] = Vz[q].re; }
    free(Az); free(Uz); free(Vz);
    return ad_rdet(U, n) * ad_rdet(V, n) < 0 ? -1.0 : 1.0;
}
/* The products of singular values that the derivatives of det need: with
 * *all the product of the ones that are not zero and *nz how many are zero,
 * c_i (every one but s_i) and p_ij (every one but s_i and s_j) follow
 * without multiplying through a zero or dividing by one. */
static double ad_but1(const double *s, double all, uint32_t nz, uint32_t i)
{
    if (nz == 0) return all / s[i];
    return nz == 1 && s[i] == 0.0 ? all : 0.0;
}
static double ad_but2(const double *s, double all, uint32_t nz, uint32_t i, uint32_t j)
{
    uint32_t in = (s[i] == 0.0) + (s[j] == 0.0);
    if (in != nz) return 0.0;                          /* a zero stays in the product */
    double r = all;
    if (s[i] != 0.0) r /= s[i];
    if (s[j] != 0.0) r /= s[j];
    return r;
}

/* det by expansion along the rows, in the arithmetic of whatever the
 * elements are: the determinant of rows row..n-1 and the columns listed.
 * For the sizes a person checks by hand. It is det as a polynomial, so an
 * entry that does not enter a derivative contributes an exact 0 to it,
 * where the matrix formulas below leave 1e-16; and since it is ordinary
 * scalar arithmetic, hyper-duals and the tape need nothing said. */
static Value ad_det_expand(Interp *I, const ArrObj *a, uint32_t row, const uint32_t *cols, uint32_t nc)
{
    uint32_t n = a->rows;
    if (nc == 1) return arr_get(a, (size_t)row * n + cols[0]);
    Value acc = val_int(0);
    uint32_t sub[4];
    for (uint32_t j = 0; j < nc; j++) {
        uint32_t k = 0;
        for (uint32_t q = 0; q < nc; q++) if (q != j) sub[k++] = cols[q];
        Value term = scalar_arith_k(I, AR_MUL, arr_get(a, (size_t)row * n + cols[j]), ad_det_expand(I, a, row + 1, sub, nc - 1));
        acc = scalar_arith_k(I, j % 2 == 0 ? AR_ADD : AR_SUB, acc, term);
    }
    return acc;
}

/* slots 0..4 */
[[gnu::noinline]] static Value ad_det_body(Interp *I, Value A, Value B, Value *t)
{
    (void)B;
    const ArrObj *a = as_arr(A);
    uint32_t n = a->rows;
    size_t cells = (size_t)n * n;
    bool h = a->elt == ELT_HDUAL;
    t[0] = ad_values(a);
    const double *A0 = (const double *)as_arr(t[0])->data;
    double d0 = ad_rdet(A0, n);
    if (!isfinite(d0)) {                               /* nan or inf in, or overflow: the derivative is not a number either */
        if (g_tape) { g_tape->bad = true; return val_dual(d0, 0.0); }
        return h ? val_hdual(d0, NAN, NAN, NAN) : val_dual(d0, NAN);
    }
    if (n <= 4) {                                      /* small: the polynomial itself */
        static const uint32_t all4[4] = { 0, 1, 2, 3 };
        Value r = ad_det_expand(I, a, 0, all4, n);
        if (r.kind == VAL_DUAL)       r.as.d.v = d0;   /* the value is the kernel's, as for a real matrix */
        else if (r.kind == VAL_HDUAL) r.as.h.v = d0;
        return r;
    }
    t[1] = val_array(ELT_FLOAT, n, n);
    double *C = (double *)as_arr(t[1])->data;
    bool regular = d0 != 0.0 && ad_inverse(A0, n, C);
    if (regular) {
        /* Both derivatives by the inverse lose accuracy as A0 nears a
         * singular matrix; the SVD forms below do not. Measured against exact
         * rational arithmetic (tests/ref_adlinalg.py, part D), one singular
         * value small and the rest of size 1, with every matrix kept on the
         * inverse:
         *   second derivative, d0 (tr W12 + tr W1 tr W2 - tr(W1 W2)), in which
         *   terms of size 1 / s_min^2 cancel: 1e-10 at s_min = 1e-6, 7e-8 at
         *   1e-8, about 5 eps cond, on every backend;
         *   first derivative, d0 inv(A0)': 1e-15 at EVERY condition number on
         *   the built-in kernels, where det and the solve are one elimination
         *   and their errors are the same error; but 4e-11 at 1e-6 and 7e-7
         *   at 1e-10 on OpenBLAS, which factors A for one and A' for the
         *   other. A property of one backend's kernels is not relied on.
         * The SVD forms stay under 1e-13 (1.5e-11 where a singular value
         * sits at 1e-12 of the largest, the line below which svd_thin calls
         * it zero). So below rcond 1e-4 both orders take the SVD, where the
         * inverse is still good to about 1e-12. (On the built-in kernels an
         * SVD costs 5 to 50 inverses, at n = 5 to 200.) */
        double na = 0.0, nc = 0.0;
        for (uint32_t j = 0; j < n; j++) {
            double ca = 0.0, cc = 0.0;
            for (uint32_t i = 0; i < n; i++) { ca += fabs(A0[(size_t)i * n + j]); cc += fabs(C[(size_t)i * n + j]); }
            if (ca > na) na = ca;
            if (cc > nc) nc = cc;
        }
        if (!(na * nc < 1e4)) regular = false;
    }
    double *U = nullptr, *V = nullptr, *sv = nullptr, sigma = 1.0, all = 1.0;
    uint32_t nz = 0;
    if (!regular) {
        U = malloc(cells * sizeof *U); V = malloc(cells * sizeof *V); sv = malloc(n * sizeof *sv);
        if (!U || !V || !sv) abort();
        sigma = ad_svd(A0, n, U, sv, V);
        for (uint32_t i = 0; i < n; i++) { if (sv[i] == 0.0) nz++; else all *= sv[i]; }
    }
    if (!h) {
        /* G, the cofactor matrix, as a row; det's derivative is G . vec(dA) */
        t[2] = val_array(ELT_FLOAT, 1, (uint32_t)cells);
        double *G = (double *)as_arr(t[2])->data;
        if (regular)
            for (uint32_t i = 0; i < n; i++) for (uint32_t j = 0; j < n; j++) G[(size_t)i * n + j] = d0 * C[(size_t)j * n + i];
        else {
            for (uint32_t i = 0; i < n; i++)
                for (uint32_t j = 0; j < n; j++) {
                    double g = 0.0;
                    for (uint32_t k = 0; k < n; k++) g += U[(size_t)i * n + k] * ad_but1(sv, all, nz, k) * V[(size_t)j * n + k];
                    G[(size_t)i * n + j] = sigma * g;
                }
            free(U); free(V); free(sv);
        }
        t[3] = ad_reshape(A, (uint32_t)cells, 1);
        t[4] = matmul(I, t[2], t[3]);
        Value e = arr_get(as_arr(t[4]), 0);
        return val_dual(d0, e.kind == VAL_DUAL ? e.as.d.e : 0.0);
    }
    /* hyper-dual: the planes dA1, dA2, dA12 */
    double *P = malloc(3 * cells * sizeof *P), *W = malloc(3 * cells * sizeof *W), *T = malloc(cells * sizeof *T);
    if (!P || !W || !T) abort();
    const HDual *hd = (const HDual *)a->data;
    for (size_t q = 0; q < cells; q++) { P[q] = hd[q].e1; P[cells + q] = hd[q].e2; P[2 * cells + q] = hd[q].e12; }
    double e1, e2, e12;
    if (regular) {
        /* W_k = inv(A0) dA_k:  d0 tr W1,  d0 tr W2,  d0 (tr W12 + tr W1 tr W2 - tr(W1 W2)) */
        double tr[3] = { 0, 0, 0 }, cross = 0.0;
        for (int k = 0; k < 3; k++) {
            gemm_real(C, P + (size_t)k * cells, W + (size_t)k * cells, n, n, n);
            for (uint32_t i = 0; i < n; i++) tr[k] += W[(size_t)k * cells + (size_t)i * n + i];
        }
        for (uint32_t i = 0; i < n; i++) for (uint32_t j = 0; j < n; j++) cross += W[(size_t)i * n + j] * W[cells + (size_t)j * n + i];
        e1 = d0 * tr[0]; e2 = d0 * tr[1]; e12 = d0 * (tr[2] + tr[0] * tr[1] - cross);
    } else {
        /* F_k = U' dA_k V, and det(S + F) expanded to second order in F:
         *   sum_i c_i F_ii  +  sum_{i<j} p_ij (F_ii F_jj - F_ij F_ji) */
        double *Ut = malloc(cells * sizeof *Ut);
        if (!Ut) abort();
        for (uint32_t i = 0; i < n; i++) for (uint32_t j = 0; j < n; j++) Ut[(size_t)i * n + j] = U[(size_t)j * n + i];
        for (int k = 0; k < 3; k++) {
            gemm_real(Ut, P + (size_t)k * cells, T, n, n, n);
            gemm_real(T, V, W + (size_t)k * cells, n, n, n);
        }
        const double *F1 = W, *F2 = W + cells, *F12 = W + 2 * cells;
        e1 = e2 = e12 = 0.0;
        for (uint32_t i = 0; i < n; i++) {
            double c = ad_but1(sv, all, nz, i);
            e1 += c * F1[(size_t)i * n + i]; e2 += c * F2[(size_t)i * n + i]; e12 += c * F12[(size_t)i * n + i];
        }
        if (nz <= 2)
            for (uint32_t i = 0; i < n; i++)
                for (uint32_t j = 0; j < n; j++) {
                    if (i == j) continue;
                    double pij = ad_but2(sv, all, nz, i, j);
                    if (pij != 0.0)
                        e12 += pij * (F1[(size_t)i * n + i] * F2[(size_t)j * n + j] - F1[(size_t)i * n + j] * F2[(size_t)j * n + i]);
                }
        e1 *= sigma; e2 *= sigma; e12 *= sigma;
        free(Ut); free(U); free(V); free(sv);
    }
    free(P); free(W); free(T);
    return val_hdual(d0, e1, e2, e12);
}

static Value bi_trace(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (!is_array(args[0])) runtime_error(I, "trace: expected a matrix");
    ArrObj *a = as_arr(args[0]);
    uint32_t m = a->rows < a->cols ? a->rows : a->cols;
    Value acc = val_int(0);
    for (uint32_t i = 0; i < m; i++) {
        Value e = arr_get(a, (size_t)i * a->cols + i);
        acc = scalar_arith_k(I, AR_ADD, acc, e);
    }
    return acc;
}

static Value bi_det(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (is_sparse(args[0]))
        runtime_error(I, "det on sparse is not supported — det(dense(S)) if it fits in memory");
    if (!is_array(args[0])) runtime_error(I, "det: expected a square matrix");
    ArrObj *a = as_arr(args[0]);
    uint32_t N = a->rows;
    if (a->cols != N) runtime_error(I, "det: matrix must be square (got %ux%u)", a->rows, a->cols);
    if (a->elt == ELT_STRING || a->elt == ELT_DATE)
        runtime_error(I, "det: expected a numeric matrix, got %s elements", elt_name(a->elt));
    bool real_in = a->elt != ELT_COMPLEX;
    if (N == 0) return val_int(1);
    if (elt_is_ad(a->elt)) return ad_guarded(I, ad_det_body, args[0], val_null());
    if (real_in && cozy_linalg()->det_d) {          /* entry 10: real dgetrf path */
        double *Md = malloc((size_t)N * N * sizeof *Md);
        for (size_t k = 0; k < (size_t)N * N; k++) Md[k] = as_double(arr_get(a, k));
        double dd = ad_rdet(Md, N);                 /* (nan in, nan out, on every backend) */
        free(Md);
        return val_float(dd);
    }
    Cplx *M = malloc((size_t)N * N * sizeof *M);
    for (size_t k = 0; k < (size_t)N * N; k++) M[k] = as_cplx(arr_get(a, k));
    Cplx det;
    cozy_linalg()->det(M, N, &det);
    free(M);
    return real_in ? val_float(det.re) : val_complex(det.re, det.im);
}

static Value bi_inv(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (is_sparse(args[0]))
        runtime_error(I, "inv on sparse is not supported (and usually unwanted: the inverse of "
                         "a sparse matrix is dense) — cg from sparselin.cz solves A x = b instead");
    if (!is_array(args[0])) runtime_error(I, "inv: expected a square matrix, got %s", type_name(args[0].kind));
    ArrObj *a = as_arr(args[0]);
    if (a->rows != a->cols) runtime_error(I, "inv: matrix must be square (got %ux%u)", a->rows, a->cols);
    if (a->elt == ELT_STRING || a->elt == ELT_DATE)
        runtime_error(I, "inv: expected a numeric matrix, got %s elements", elt_name(a->elt));
    if (elt_is_ad(a->elt) && a->rows) return ad_guarded(I, ad_inv_body, args[0], val_null());
    return inv_via_solve(I, args[0], a->rows);
}

/* rcond(A): the reciprocal condition number of a square matrix in the
 * 1-norm, 1 / (norm1(A) * norm1(inv(A))). It is 1 for the identity, falls
 * towards 1e-16 as the matrix approaches a singular one, and is exactly 0
 * when elimination meets a zero pivot (or the inverse overflows). It is the
 * cheap question to ask before solving: one LU factorisation and n
 * substitutions, through the same solve kernels as A \ b, where the ratio
 * of the extreme singular values costs a whole SVD. A number or a 1x1
 * matrix is its own inverse's reciprocal: 1 unless it is 0.
 *
 * Unlike LAPACK's dgecon and MATLAB's rcond, which estimate norm1(inv(A))
 * from a few solves, this forms the inverse and takes its norm: exact up
 * to rounding, the same on every backend, and at the sizes a dense solve
 * is used for the difference in cost does not matter.
 *
 * Missing data propagates (a nan entry gives nan); an infinite entry gives
 * 0, since no finite matrix is further from invertible. */
static Value bi_rcond(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (is_num(args[0]) && args[0].kind != VAL_DUAL && args[0].kind != VAL_HDUAL) {
        double m = vmag(args[0]);
        return val_float(isnan(m) ? nan("") : (m == 0.0 || isinf(m)) ? 0.0 : 1.0);
    }
    uint32_t N, c; Cplx *A = to_cplx(I, args[0], &N, &c, "rcond");
    if (c != N) { free(A); runtime_error(I, "rcond: matrix must be square (got %ux%u)", N, c); }
    bool real_in = arr_real(args[0]);
    if (N == 0) { free(A); return val_float(INFINITY); }
    size_t cells = (size_t)N * N;
    bool has_nan = false, has_inf = false;
    for (size_t k = 0; k < cells; k++) {
        if (isnan(A[k].re) || isnan(A[k].im)) has_nan = true;
        else if (isinf(A[k].re) || isinf(A[k].im)) has_inf = true;
    }
    if (has_nan || has_inf) { free(A); return val_float(has_nan ? nan("") : 0.0); }

    double na = 0.0, ni = 0.0;                          /* largest column sum of |A| and of |inv(A)| */
    for (uint32_t j = 0; j < N; j++) {
        double col = 0.0;
        for (uint32_t i = 0; i < N; i++) col += c_abs(A[(size_t)i * N + j]);
        if (col > na) na = col;
    }
    int rc;
    if (real_in && cozy_linalg()->solve_d) {
        double *Ad = malloc(cells * sizeof *Ad), *X = calloc(cells, sizeof *X);
        if (!Ad || !X) abort();
        for (size_t k = 0; k < cells; k++) Ad[k] = A[k].re;
        for (uint32_t i = 0; i < N; i++) X[(size_t)i * N + i] = 1.0;
        rc = cozy_linalg()->solve_d(Ad, X, N, N);
        for (uint32_t j = 0; j < N && rc == 0; j++) {
            double col = 0.0;
            for (uint32_t i = 0; i < N; i++) col += fabs(X[(size_t)i * N + j]);
            if (!(col <= ni)) ni = col;                 /* a nan sum is kept, and caught below */
        }
        free(Ad); free(X);
    } else {
        Cplx *X = calloc(cells, sizeof *X);
        if (!X) abort();
        for (uint32_t i = 0; i < N; i++) X[(size_t)i * N + i] = (Cplx){ 1, 0 };
        rc = cozy_linalg()->solve(A, X, N, N);          /* destroys A */
        for (uint32_t j = 0; j < N && rc == 0; j++) {
            double col = 0.0;
            for (uint32_t i = 0; i < N; i++) col += c_abs(X[(size_t)i * N + j]);
            if (!(col <= ni)) ni = col;
        }
        free(X);
    }
    free(A);
    if (rc != 0 || na == 0.0 || !isfinite(ni) || ni == 0.0) return val_float(0.0);
    return val_float((1.0 / na) / ni);
}

static Value bi_dot(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (!is_array(args[0]) || !is_array(args[1])) runtime_error(I, "dot: expected two vectors");
    ArrObj *x = as_arr(args[0]), *y = as_arr(args[1]);
    size_t nx = (size_t)x->rows * x->cols, ny = (size_t)y->rows * y->cols;
    if (nx != ny) runtime_error(I, "dot: length mismatch (%zu vs %zu)", nx, ny);
    Value acc = val_int(0);
    for (size_t k = 0; k < nx; k++) {
        Value p = scalar_arith_k(I, AR_MUL, arr_get(x, k), arr_get(y, k));
        acc = scalar_arith_k(I, AR_ADD, acc, p);
    }
    return acc;
}

static Value bi_norm(Interp *I, Value *args, uint32_t n)
{
    if ((is_array(args[0]) && as_arr(args[0])->elt == ELT_STRING) || args[0].kind == VAL_STRING)
        runtime_error(I, "norm: undefined for strings");
    Value v = args[0];
    if (v.kind == VAL_DUAL || v.kind == VAL_HDUAL ||
        (is_array(v) && (as_arr(v)->elt == ELT_DUAL || as_arr(v)->elt == ELT_HDUAL)))
        runtime_error(I, "norm on dual is not supported (it would drop the derivative) — "
                         "sqrt(sum(x .* x)) differentiates exactly");
    if (is_num(v)) return val_float(vmag(v));
    if (!is_array(v)) runtime_error(I, "norm: expected a number or array");
    ArrObj *a = as_arr(v);
    size_t nn = (size_t)a->rows * a->cols;
    int p = 2;
    if (n == 2) {
        if (args[1].kind != VAL_INT) runtime_error(I, "norm: p must be 1 or 2");
        p = (int)args[1].as.i;
    }
    bool vec = a->rows == 1 || a->cols == 1;
    if (!vec || p == 2) {                            /* Frobenius for matrices; 2-norm for vectors */
        double s = 0; for (size_t k = 0; k < nn; k++) { double m = vmag(arr_get(a, k)); s += m * m; }
        return val_float(sqrt(s));
    }
    if (p == 1) { double s = 0; for (size_t k = 0; k < nn; k++) s += vmag(arr_get(a, k)); return val_float(s); }
    runtime_error(I, "norm: only p = 1 or 2 supported");
}

static Value bi_reshape(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (!is_array(args[0]) && !is_tensor(args[0])) runtime_error(I, "reshape: first argument must be an array");
    if (args[1].kind != VAL_INT || args[2].kind != VAL_INT)
        runtime_error(I, "reshape: dimensions must be Int%s",
                      int_hint(args[1].kind != VAL_INT ? args[1].kind : args[2].kind));
    if (is_tensor(args[0])) {                          /* a tensor laid out as a matrix, in its own (row-major) order */
        const TenObj *t = as_ten(args[0]);
        int64_t r = args[1].as.i, c = args[2].as.i;
        if (r < 1 || c < 1 || (size_t)r * (size_t)c != t->n || r > UINT32_MAX || c > UINT32_MAX)
            runtime_error(I, "reshape: cannot fit %zu elements into %lldx%lld", t->n, (long long)r, (long long)c);
        Value out = val_array(ELT_FLOAT, (uint32_t)r, (uint32_t)c);
        memcpy(as_arr(out)->data, t->data, t->n * sizeof *t->data);
        return out;
    }
    ArrObj *a = as_arr(args[0]);
    int64_t r = args[1].as.i, c = args[2].as.i;
    if (r < 0 || c < 0) runtime_error(I, "reshape: dimensions must be non-negative");
    size_t total = (size_t)a->rows * a->cols;
    if ((size_t)r * (size_t)c != total)
        runtime_error(I, "reshape: cannot fit %zu elements into %lldx%lld", total, (long long)r, (long long)c);
    Value out = val_array(a->elt, (uint32_t)r, (uint32_t)c);
    /* row-major reinterpretation. An empty array has no data, and memcpy
     * must not be handed null even for no bytes (the sanitizer, 0.1.80:
     * reshape of an empty column, which table.cz does for a filter that
     * matched nothing). */
    if (total) memcpy(as_arr(out)->data, a->data, total * elt_size(a->elt));
    if (a->elt == ELT_STRING) {                        /* cells are refcounted pointers */
        StrObj **cells = (StrObj **)as_arr(out)->data;
        for (size_t k = 0; k < total; k++)
            if (cells[k]) cells[k]->obj.rc++;
    }
    return out;
}

static Value bi_linspace(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (!is_num(args[0]) || args[0].kind == VAL_COMPLEX || !is_num(args[1]) || args[1].kind == VAL_COMPLEX)
        runtime_error(I, "linspace: endpoints must be real numbers");
    if (args[2].kind != VAL_INT || args[2].as.i < 1)
        runtime_error(I, "linspace: count must be a positive Int%s", int_hint(args[2].kind));
    if (args[2].as.i > DIM_MAX)
        runtime_error(I, "linspace: count %lld too large (limit %lld)", (long long)args[2].as.i, (long long)DIM_MAX);
    double a = as_double(args[0]), b = as_double(args[1]);
    uint32_t cnt = (uint32_t)args[2].as.i;
    Value out = val_array(ELT_FLOAT, 1, cnt);
    double *d = (double *)as_arr(out)->data;
    if (cnt == 1) d[0] = b;
    else for (uint32_t k = 0; k < cnt; k++) d[k] = a + (b - a) * ((double)k / (double)(cnt - 1));
    return out;
}

/* The rank test of lstsq (0.1.89). After k steps of QR the k-th diagonal of R
 * is the length of what is left of column k once its part along the columns
 * before it is removed. Divided by the column's own length that is the sine
 * of its angle to their span: it does not depend on how the columns are
 * scaled, and for a column that IS a combination of the others it is
 * rounding. Measured on 4000 random deficient matrices with columns scaled
 * from 1e-8 to 1e8, in units of max(m, n) eps: at most 0.5 for the dependent
 * column, at least 7e12 for the others. The line is drawn at 4: a Hilbert
 * matrix of 11 columns (condition 8e14) is answered, one of 12 (3e16) refused.
 * The old test was "exactly zero", which rounding never leaves: collinear
 * regressors were answered with numbers of size 1e16. */
static bool lstsq_dependent(double rkk, double colnorm, uint32_t m, uint32_t n)
{
    if (!isfinite(rkk) || !isfinite(colnorm)) return false;   /* nan in the data is nan in the answer, as it was */
    return rkk <= 4.0 * (double)(m > n ? m : n) * 2.220446049250313e-16 * colnorm;
}

/* The rank test's second half (0.1.92). The diagonal of R gives a dependent
 * column away when the columns before it are a sound basis. When they are
 * themselves nearly dependent (a matrix of low rank made as a product), what
 * is left of the dependent column is rounding magnified by their condition,
 * and it can pass: measured on 7200 rank-deficient rectangular matrices, 12
 * were answered. The inverse of R cannot be fooled this way (QR is backward
 * stable: R is the factor of a matrix within rounding of A). With the
 * columns scaled to length 1, 1 / ||inverse||_F at or below the same line,
 * 4 max(m, n) eps, is rank-deficient; *which is the column that weighs most
 * in the dependency. R is n x n upper triangular with `stride` entries from
 * row to row, cn its columns' original lengths. Data that is not finite is
 * not this test's business (nan in is nan out). */
static bool lstsq_tail(const Cplx *R, uint32_t n, size_t stride, const double *cn, uint32_t m, uint32_t nn, uint32_t *which)
{
    *which = 0;
    if (n == 0) return false;
    Cplx *S = calloc((size_t)n * n, sizeof *S);
    if (!S) abort();
    bool finite = true;
    for (uint32_t i = 0; i < n && finite; i++)
        for (uint32_t j = i; j < n; j++) {
            Cplx z = c_scale(1.0 / cn[j], R[(size_t)i * stride + j]);
            if (!isfinite(z.re) || !isfinite(z.im)) { finite = false; break; }
            S[(size_t)i * n + j] = z;
        }
    double F = finite ? upper_inverse_norm(S, n, n, which) : 0.0;
    free(S);
    return finite && !(1.0 / F > 4.0 * (double)(m > nn ? m : nn) * 2.220446049250313e-16);
}

/* ... and its refusal: no one column is "the first": name the heaviest. */
static void lstsq_refuse_others(Interp *I, uint32_t k, bool rows)
{
    if (g_rdiv) rows = !rows;
    const char *who = g_rdiv ? "right" : "left", *fix = g_rdiv ? "b * pinv(A)" : "pinv(A) * b";
    runtime_error(I, "%s division: matrix is rank-deficient: %s %u is a combination of the others; %s gives the minimum-norm least-squares solution",
                  who, rows ? "row" : "column", k + 1, fix);
}

static void lstsq_refuse(Interp *I, uint32_t k, bool rows, bool zero)
{
    if (g_rdiv) rows = !rows;
    const char *who = g_rdiv ? "right" : "left", *fix = g_rdiv ? "b * pinv(A)" : "pinv(A) * b";
    if (zero)
        runtime_error(I, "%s division: matrix is rank-deficient: %s %u is zero; %s gives the minimum-norm least-squares solution",
                      who, rows ? "row" : "column", k + 1, fix);
    runtime_error(I, "%s division: matrix is rank-deficient: %s %u is a combination of the %s; %s gives the minimum-norm least-squares solution",
                  who, rows ? "row" : "column", k + 1, rows ? "rows above it" : "columns before it", fix);
}

/* complex Householder least squares: overdetermined A x ~= b (m>=n) via QR */
static Value lstsq(Interp *I, Value A, Value B)
{
    uint32_t m, nn;   Cplx *R  = to_cplx(I, A, &m, &nn, "left division");
    uint32_t bm, nrhs; Cplx *Bd = to_cplx(I, B, &bm, &nrhs, "left division");
    bool ro = arr_real(A) && arr_real(B);
    if (bm != m) { free(R); free(Bd); runtime_error(I, "left division dimensions disagree: %ux%u \\ %ux%u", m, nn, bm, nrhs); }
    if (m < nn) {
        /* Underdetermined: minimum-norm solution. With A^H = Q1 R1 (Q1 is n x m,
         * R1 is m x m upper-triangular), solve R1^H y = b, then x = Q1 y lies in
         * the row space of A, giving the least-norm solution of A x = b. */
        uint32_t P = nn;                                  /* C = A^H is P x m, P > m */
        Cplx   *C    = malloc((size_t)P * m * sizeof *C);
        Cplx   *Vv   = calloc((size_t)P * m, sizeof *Vv); /* stored reflectors */
        double *beta = calloc(m ? m : 1, sizeof *beta);
        Cplx   *vv   = malloc((P ? P : 1) * sizeof *vv);
        for (uint32_t i = 0; i < P; i++)
            for (uint32_t j = 0; j < m; j++) C[(size_t)i*m+j] = c_conj(R[(size_t)j*nn+i]);
        for (uint32_t j = 0; j < m; j++) {                /* row norms of A, for the rank test */
            double q = 0; for (uint32_t i = 0; i < P; i++) { double a = c_abs(C[(size_t)i*m+j]); q += a*a; }
            beta[j] = sqrt(q);                            /* (beta is free until the loop below) */
        }
        double *cn0 = malloc((m ? m : 1) * sizeof *cn0);
        memcpy(cn0, beta, (m ? m : 1) * sizeof *cn0);
        memset(beta, 0, (m ? m : 1) * sizeof *beta);
        for (uint32_t k = 0; k < m; k++) {                /* Householder QR of C */
            double nrm = 0; for (uint32_t i = k; i < P; i++) { double a = c_abs(C[(size_t)i*m+k]); nrm += a*a; }
            nrm = sqrt(nrm);
            if (nrm == 0.0) continue;
            Cplx xk = C[(size_t)k*m+k]; double axk = c_abs(xk);
            Cplx alpha = axk > 0 ? c_scale(-nrm/axk, xk) : (Cplx){ -nrm, 0 };
            for (uint32_t i = 0; i < P; i++) vv[i] = (Cplx){0,0};
            for (uint32_t i = k; i < P; i++) vv[i] = C[(size_t)i*m+k];
            vv[k] = c_sub(vv[k], alpha);
            double vn2 = 0; for (uint32_t i = k; i < P; i++) { double a = c_abs(vv[i]); vn2 += a*a; }
            if (vn2 == 0.0) continue;
            beta[k] = 2.0 / vn2;
            for (uint32_t i = k; i < P; i++) Vv[(size_t)i*m+k] = vv[i];
            for (uint32_t j = k; j < m; j++) {
                Cplx w = {0,0}; for (uint32_t i = k; i < P; i++) w = c_add(w, c_mul(c_conj(vv[i]), C[(size_t)i*m+j]));
                w = c_scale(beta[k], w);
                for (uint32_t i = k; i < P; i++) C[(size_t)i*m+j] = c_sub(C[(size_t)i*m+j], c_mul(vv[i], w));
            }
        }
        for (uint32_t k = 0; k < m; k++)
            if (lstsq_dependent(c_abs(C[(size_t)k*m+k]), cn0[k], m, nn)) {
                bool zero = cn0[k] == 0.0;
                free(C); free(Vv); free(beta); free(vv); free(cn0); free(R); free(Bd);
                lstsq_refuse(I, k, true, zero);
            }
        { uint32_t k;
          if (lstsq_tail(C, m, m, cn0, m, nn, &k)) {
              free(C); free(Vv); free(beta); free(vv); free(cn0); free(R); free(Bd);
              lstsq_refuse_others(I, k, true);
          } }
        free(cn0);
        Cplx *X = malloc((size_t)(nn ? nn : 1) * (nrhs ? nrhs : 1) * sizeof *X);
        Cplx *y = malloc((m ? m : 1) * sizeof *y);
        Cplx *xx = malloc((P ? P : 1) * sizeof *xx);
        for (uint32_t col = 0; col < nrhs; col++) {
            for (uint32_t i = 0; i < m; i++) {            /* forward subst: R1^H y = b */
                Cplx s = Bd[(size_t)i*nrhs+col];
                for (uint32_t j = 0; j < i; j++) s = c_sub(s, c_mul(c_conj(C[(size_t)j*m+i]), y[j]));
                Cplx rii = c_conj(C[(size_t)i*m+i]);      /* not zero: tested above */
                y[i] = c_div(s, rii);
            }
            for (uint32_t i = 0; i < P; i++) xx[i] = i < m ? y[i] : (Cplx){0,0};
            for (int kk = (int)m - 1; kk >= 0; kk--) {    /* x = Q1 y = Q [y; 0] */
                uint32_t k = (uint32_t)kk;
                if (beta[k] == 0.0) continue;
                Cplx w = {0,0}; for (uint32_t i = k; i < P; i++) w = c_add(w, c_mul(c_conj(Vv[(size_t)i*m+k]), xx[i]));
                w = c_scale(beta[k], w);
                for (uint32_t i = k; i < P; i++) xx[i] = c_sub(xx[i], c_mul(Vv[(size_t)i*m+k], w));
            }
            for (uint32_t i = 0; i < nn; i++) X[(size_t)i*nrhs+col] = xx[i];
        }
        Value out = from_cplx(X, nn, nrhs, ro);
        free(C); free(Vv); free(beta); free(vv); free(X); free(y); free(xx); free(R); free(Bd);
        return out;
    }
    Cplx *v = malloc((m ? m : 1) * sizeof *v);
    double *cn0 = malloc((nn ? nn : 1) * sizeof *cn0);    /* column norms of A, for the rank test */
    for (uint32_t j = 0; j < nn; j++) {
        double q = 0; for (uint32_t i = 0; i < m; i++) { double a = c_abs(R[(size_t)i*nn+j]); q += a*a; }
        cn0[j] = sqrt(q);
    }
    for (uint32_t k = 0; k < nn; k++) {
        double nrm = 0; for (uint32_t i = k; i < m; i++) { double a = c_abs(R[(size_t)i*nn+k]); nrm += a*a; }
        nrm = sqrt(nrm);
        if (nrm == 0.0) continue;
        Cplx xk = R[(size_t)k*nn+k]; double axk = c_abs(xk);
        Cplx alpha = axk > 0 ? c_scale(-nrm/axk, xk) : (Cplx){ -nrm, 0 };
        for (uint32_t i = 0; i < m; i++) v[i] = (Cplx){0,0};
        for (uint32_t i = k; i < m; i++) v[i] = R[(size_t)i*nn+k];
        v[k] = c_sub(v[k], alpha);
        double vn2 = 0; for (uint32_t i = k; i < m; i++) { double a = c_abs(v[i]); vn2 += a*a; }
        if (vn2 == 0.0) continue;
        double beta = 2.0 / vn2;
        for (uint32_t j = k; j < nn; j++) {           /* R <- (I - beta v v^H) R */
            Cplx w = {0,0}; for (uint32_t i = k; i < m; i++) w = c_add(w, c_mul(c_conj(v[i]), R[(size_t)i*nn+j]));
            w = c_scale(beta, w);
            for (uint32_t i = k; i < m; i++) R[(size_t)i*nn+j] = c_sub(R[(size_t)i*nn+j], c_mul(v[i], w));
        }
        for (uint32_t j = 0; j < nrhs; j++) {          /* same reflector applied to B */
            Cplx w = {0,0}; for (uint32_t i = k; i < m; i++) w = c_add(w, c_mul(c_conj(v[i]), Bd[(size_t)i*nrhs+j]));
            w = c_scale(beta, w);
            for (uint32_t i = k; i < m; i++) Bd[(size_t)i*nrhs+j] = c_sub(Bd[(size_t)i*nrhs+j], c_mul(v[i], w));
        }
    }
    for (uint32_t k = 0; k < nn; k++)
        if (lstsq_dependent(c_abs(R[(size_t)k*nn+k]), cn0[k], m, nn)) {
            bool zero = cn0[k] == 0.0;
            free(R); free(Bd); free(v); free(cn0);
            lstsq_refuse(I, k, false, zero);
        }
    { uint32_t k;
      if (lstsq_tail(R, nn, nn, cn0, m, nn, &k)) {
          free(R); free(Bd); free(v); free(cn0);
          lstsq_refuse_others(I, k, false);
      } }
    free(cn0);
    Cplx *X = malloc((size_t)(nn ? nn : 1) * (nrhs ? nrhs : 1) * sizeof *X);
    for (uint32_t c = 0; c < nrhs; c++)
        for (int64_t ii = (int64_t)nn - 1; ii >= 0; ii--) {
            uint32_t i = (uint32_t)ii;
            Cplx s = Bd[(size_t)i*nrhs+c];
            for (uint32_t j = i+1; j < nn; j++) s = c_sub(s, c_mul(R[(size_t)i*nn+j], X[(size_t)j*nrhs+c]));
            X[(size_t)i*nrhs+c] = c_div(s, R[(size_t)i*nn+i]);   /* not zero: tested above */
        }
    Value out = from_cplx(X, nn, nrhs, ro);
    free(R); free(Bd); free(v); free(X);
    return out;
}

static Value bi_lu(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (is_sparse(args[0])) return sp_lu_record(I, as_sp(args[0]));
    uint32_t N, c; Cplx *M = to_cplx(I, args[0], &N, &c, "lu");
    bool ro = arr_real(args[0]);
    if (c != N) { free(M); runtime_error(I, "lu: matrix must be square (got %ux%u)", N, c); }
    uint32_t *piv = malloc((N ? N : 1) * sizeof *piv);
    for (uint32_t i = 0; i < N; i++) piv[i] = i;
    for (uint32_t k = 0; k < N; k++) {
        uint32_t p = k; double best = c_abs(M[(size_t)k*N+k]);
        for (uint32_t i = k+1; i < N; i++) { double mg = c_abs(M[(size_t)i*N+k]); if (mg > best) { best = mg; p = i; } }
        if (p != k) { for (uint32_t j = 0; j < N; j++) { Cplx t = M[(size_t)k*N+j]; M[(size_t)k*N+j] = M[(size_t)p*N+j]; M[(size_t)p*N+j] = t; } uint32_t t = piv[k]; piv[k] = piv[p]; piv[p] = t; }
        Cplx akk = M[(size_t)k*N+k];
        if (c_abs(akk) > 0)
            for (uint32_t i = k+1; i < N; i++) {
                Cplx f = c_div(M[(size_t)i*N+k], akk);
                M[(size_t)i*N+k] = f;
                for (uint32_t j = k+1; j < N; j++) M[(size_t)i*N+j] = c_sub(M[(size_t)i*N+j], c_mul(f, M[(size_t)k*N+j]));
            }
    }
    Cplx *Lb = calloc((size_t)(N ? N*N : 1), sizeof *Lb), *Ub = calloc((size_t)(N ? N*N : 1), sizeof *Ub);
    for (uint32_t i = 0; i < N; i++)
        for (uint32_t j = 0; j < N; j++) {
            if (i > j)       { Lb[(size_t)i*N+j] = M[(size_t)i*N+j]; Ub[(size_t)i*N+j] = (Cplx){0,0}; }
            else if (i == j) { Lb[(size_t)i*N+j] = (Cplx){1,0};     Ub[(size_t)i*N+j] = M[(size_t)i*N+j]; }
            else             { Lb[(size_t)i*N+j] = (Cplx){0,0};     Ub[(size_t)i*N+j] = M[(size_t)i*N+j]; }
        }
    Value L = from_cplx(Lb, N, N, ro), U = from_cplx(Ub, N, N, ro);
    Value P = val_array(ELT_INT, N, 1);
    for (uint32_t i = 0; i < N; i++) ((int64_t *)as_arr(P)->data)[i] = piv[i] + 1;
    free(M); free(Lb); free(Ub); free(piv);
    return record3("L", L, "U", U, "p", P);     /* P*A = L*U; p is the 1-based row permutation */
}

/* ---- ksmooth: the simultaneous Kalman smoother (design entry 31) ---- */
/* Inputs are copied into owned double buffers kept in a bag, so a teaching
 * error raised mid-way (runtime_error longjmps) frees what was taken. */
typedef struct { double *buf[16]; int cnt; } KsBag;
static void ksbag_free(KsBag *b) { for (int i = 0; i < b->cnt; i++) free(b->buf[i]); b->cnt = 0; }
[[noreturn]] static void ks_raise(Interp *I, KsBag *b, const char *fmt, ...)
{
    char msg[320];
    va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
    ksbag_free(b);
    runtime_error(I, "ksmooth: %s", msg);
}
/* a real matrix (or scalar, 1 x 1) as row-major doubles; NaN passes through */
static double *ks_take(Interp *I, KsBag *b, Value v, const char *what, uint32_t *rows, uint32_t *cols)
{
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT || v.kind == VAL_BOOL) {
        double *d = malloc(sizeof *d);
        if (!d) ks_raise(I, b, "out of memory");
        *d = v.kind == VAL_BOOL ? (v.as.b ? 1.0 : 0.0) : as_double(v);
        b->buf[b->cnt++] = d; *rows = *cols = 1;
        return d;
    }
    if (is_sparse(v)) ks_raise(I, b, "%s is sparse — the smoother takes dense model matrices (dense(S))", what);
    if (!is_array(v)) ks_raise(I, b, "%s must be a real matrix, got %s", what, type_name(v.kind));
    ArrObj *a = as_arr(v);
    if (a->elt != ELT_FLOAT && a->elt != ELT_INT && a->elt != ELT_BOOL)
        ks_raise(I, b, "%s must be real numbers (got a %s array)", what,
                 a->elt == ELT_COMPLEX ? "complex" : a->elt == ELT_DUAL || a->elt == ELT_HDUAL ? "dual" : "non-numeric");
    size_t cnt = (size_t)a->rows * a->cols;
    double *d = malloc((cnt ? cnt : 1) * sizeof *d);
    if (!d) ks_raise(I, b, "out of memory");
    if (a->elt == ELT_FLOAT) memcpy(d, a->data, cnt * sizeof *d);
    else for (size_t k = 0; k < cnt; k++) { Value e = arr_get(a, k); d[k] = e.kind == VAL_BOOL ? (e.as.b ? 1.0 : 0.0) : as_double(e); }
    b->buf[b->cnt++] = d; *rows = a->rows; *cols = a->cols;
    return d;
}
static bool ks_absent(Value v) { return v.kind == VAL_NULL || (is_array(v) && as_arr(v)->rows * as_arr(v)->cols == 0); }
static Value ks_wide(const double *src, uint32_t rows, size_t cols)
{
    Value o = val_array(ELT_FLOAT, rows, (uint32_t)cols);
    memcpy(as_arr(o)->data, src, (size_t)rows * cols * sizeof(double));
    return o;
}

static Value bi_ksmooth(Interp *I, Value *args, uint32_t nargs)
{
    KsBag bag = { .cnt = 0 };
    if (args[1].kind != VAL_RECORD)
        runtime_error(I, "ksmooth: the model must be a record {F, Q, H, R[, a0, P0, c, d]}, got %s", type_name(args[1].kind));
    if (nargs >= 3 && args[2].kind != VAL_RECORD && args[2].kind != VAL_NULL)
        runtime_error(I, "ksmooth: options must be a record {cov, wy, wx, stats, fit}, got %s", type_name(args[2].kind));
    RecObj *md = as_rec(args[1]);
    RecObj *op = (nargs >= 3 && args[2].kind == VAL_RECORD) ? as_rec(args[2]) : nullptr;
    static const char *known_m[] = { "F", "Q", "H", "R", "a0", "P0", "c", "d" };
    for (uint32_t i = 0; i < md->count; i++) {
        bool ok = false;
        for (size_t k = 0; k < sizeof known_m / sizeof *known_m; k++)
            if (md->keylens[i] == strlen(known_m[k]) && memcmp(md->keys[i], known_m[k], md->keylens[i]) == 0) ok = true;
        if (!ok) runtime_error(I, "ksmooth: unknown model field '%.*s' (fields: F, Q, H, R, a0, P0, c, d)", (int)md->keylens[i], md->keys[i]);
    }
    if (op) {
        static const char *known_o[] = { "cov", "wy", "wx", "stats", "fit" };
        for (uint32_t i = 0; i < op->count; i++) {
            bool ok = false;
            for (size_t k = 0; k < 5; k++)
                if (op->keylens[i] == strlen(known_o[k]) && memcmp(op->keys[i], known_o[k], op->keylens[i]) == 0) ok = true;
            if (!ok) runtime_error(I, "ksmooth: unknown option '%.*s' (options: cov, wy, wx, stats, fit)", (int)op->keylens[i], op->keys[i]);
        }
    }
    for (int k = 0; k < 4; k++)
        if (rec_field(md, known_m[k]).kind == VAL_NULL)
            runtime_error(I, "ksmooth: the model needs %s (fields: F, Q, H, R; optional a0, P0, c, d)", known_m[k]);

    KsModel M = { 0 };
    uint32_t r, c, m, T, n;
    M.Y = ks_take(I, &bag, args[0], "Y", &m, &T);
    M.F = ks_take(I, &bag, rec_field(md, "F"), "F", &n, &c);
    if (c != n) ks_raise(I, &bag, "F must be square (got %ux%u)", n, c);
    M.Q = ks_take(I, &bag, rec_field(md, "Q"), "Q", &r, &c);
    if (r != n || c != n) ks_raise(I, &bag, "Q must be %ux%u like F (got %ux%u)", n, n, r, c);
    M.H = ks_take(I, &bag, rec_field(md, "H"), "H", &r, &c);
    if (r != m) ks_raise(I, &bag, "H has %u rows but Y has %u series (Y is series x periods)", r, m);
    if (c == 0 || c % n != 0) ks_raise(I, &bag, "H must be %u x %u(p+1) — [H0, H1, ..., Hp] for measurement lags (got %u columns)", m, n, c);
    M.p = c / n - 1;
    if (M.p > KS_MAXLAG) ks_raise(I, &bag, "at most %d measurement lags (H has %u)", KS_MAXLAG, M.p);
    double *R = ks_take(I, &bag, rec_field(md, "R"), "R", &r, &c);
    if (r == m && c == m) {
        bool diag = true;
        for (uint32_t i = 0; i < m && diag; i++) for (uint32_t j = 0; j < m; j++) if (i != j && R[(size_t)i * m + j] != 0.0) { diag = false; break; }
        if (diag) for (uint32_t i = 0; i < m; i++) R[i] = R[(size_t)i * m + i];      /* in place: i <= i*m+i */
        M.R_diag = diag;
    } else if ((size_t)r * c == m && (r == 1 || c == 1)) M.R_diag = true;
    else ks_raise(I, &bag, "R must be %ux%u, or %u variances for a diagonal R (got %ux%u)", m, m, m, r, c);
    M.R = R;
    Value a0 = rec_field(md, "a0"), P0 = rec_field(md, "P0");
    double *a0d;
    if (a0.kind == VAL_NULL) {
        a0d = calloc(n, sizeof *a0d);
        if (!a0d) ks_raise(I, &bag, "out of memory");
        bag.buf[bag.cnt++] = a0d;
    } else {
        a0d = ks_take(I, &bag, a0, "a0", &r, &c);
        if ((size_t)r * c != n || (r != 1 && c != 1)) ks_raise(I, &bag, "a0 must be a vector of %u (got %ux%u)", n, r, c);
    }
    M.a0 = a0d;
    if (!ks_absent(P0)) {
        M.P0 = ks_take(I, &bag, P0, "P0", &r, &c);
        if (r != n || c != n) ks_raise(I, &bag, "P0 must be %ux%u (got %ux%u); omit it for a diffuse prior", n, n, r, c);
    }
    Value cv = rec_field(md, "c"), dv = rec_field(md, "d");
    if (!ks_absent(cv)) {
        M.c = ks_take(I, &bag, cv, "c", &r, &M.c_cols);
        if (r != n || (M.c_cols != 1 && M.c_cols != T)) ks_raise(I, &bag, "c must be %u x 1 or %u x %u (got %ux%u)", n, n, T, r, M.c_cols);
    }
    if (!ks_absent(dv)) {
        M.d = ks_take(I, &bag, dv, "d", &r, &M.d_cols);
        if (r != m || (M.d_cols != 1 && M.d_cols != T)) ks_raise(I, &bag, "d must be %u x 1 or %u x %u (got %ux%u)", m, m, T, r, M.d_cols);
    }
    M.want_cov = true;
    if (op) {
        Value cov = rec_field(op, "cov"), wy = rec_field(op, "wy"), wx = rec_field(op, "wx");
        if (cov.kind != VAL_NULL) {
            if (cov.kind != VAL_BOOL) ks_raise(I, &bag, "option cov must be true or false");
            M.want_cov = cov.as.b;
        }
        Value st = rec_field(op, "stats"), ft = rec_field(op, "fit");
        if (st.kind != VAL_NULL) {
            if (st.kind != VAL_BOOL) ks_raise(I, &bag, "option stats must be true or false");
            M.want_stats = st.as.b;
        }
        if (ft.kind != VAL_NULL) {
            if (ft.kind != VAL_BOOL) ks_raise(I, &bag, "option fit must be true or false");
            M.want_fit = ft.as.b;
        }
        if (!ks_absent(wy)) {
            M.wy = ks_take(I, &bag, wy, "wy", &r, &c);
            if (r == m && c == T && m > 1) M.wy_full = true;
            else if ((size_t)r * c != T || (r != 1 && c != 1)) ks_raise(I, &bag, "wy must be T = %u weights, or %u x %u (got %ux%u)", T, m, T, r, c);
        }
        if (!ks_absent(wx)) {
            M.wx = ks_take(I, &bag, wx, "wx", &r, &c);
            if ((size_t)r * c != T || (r != 1 && c != 1)) ks_raise(I, &bag, "wx must be T = %u weights (got %ux%u)", T, r, c);
        }
    }
    M.n = n; M.m = m; M.T = T;

    KsResult res;
    if (ks_smooth(&M, &res) != 0) ks_raise(I, &bag, "%s", res.msg);
    ksbag_free(&bag);

    static char lagkey[KS_MAXLAG][16];                 /* "P1" .. "P<KS_MAXLAG>", static like literals; 16 holds "P" + any int, so no compiler has to prove k is small */
    if (!lagkey[0][0])
        for (int k = 0; k < KS_MAXLAG; k++) snprintf(lagkey[k], sizeof lagkey[k], "P%d", k + 1);
    uint32_t nf = (M.want_cov ? 7 + res.b : 4) + (M.want_stats ? 1 : 0) + (M.want_fit ? (M.want_cov ? 2 : 1) : 0);
    uint32_t np = n * (M.p + 1);
    Value out = val_record(nf); RecObj *o = as_rec(out);
    uint32_t f = 0;
#define KS_PUT(k, v) do { o->keys[f] = (k); o->keylens[f] = (uint32_t)strlen(k); o->vals[f] = (v); f++; } while (0)
    KS_PUT("x", ks_wide(res.x, n, (size_t)T + 1));
    if (M.want_cov) {
        size_t W = (size_t)n * (T + 1);
        Value sd = val_array(ELT_FLOAT, n, T + 1);
        double *sdd = (double *)as_arr(sd)->data;
        for (uint32_t t = 0; t <= T; t++)
            for (uint32_t i = 0; i < n; i++) {
                double v = res.P[(size_t)i * W + (size_t)t * n + i];
                sdd[(size_t)i * (T + 1) + t] = v > 0 ? sqrt(v) : 0.0;
            }
        KS_PUT("sd", sd);
        KS_PUT("P", ks_wide(res.P, n, W));
        for (uint32_t k = 1; k <= res.b; k++) KS_PUT(lagkey[k - 1], ks_wide(res.C[k - 1], n, W));
    }
    KS_PUT("loglik", val_float(res.loglik));
    KS_PUT("logdetJ", val_float(res.logdetJ));
    KS_PUT("nobs", val_int((int64_t)res.nobs));
    if (M.want_cov) KS_PUT("lags", val_int(res.b));
    if (M.want_fit) {
        KS_PUT("yhat", ks_wide(res.yhat, m, T));
        if (M.want_cov) KS_PUT("ysd", ks_wide(res.ysd, m, T));
    }
    if (M.want_stats) {
        Value st = val_record(7); RecObj *so = as_rec(st);
        static const char *sk[7] = { "S00", "S10", "S11", "Syy", "Sys", "Sss", "nT" };
        Value sv[7] = { ks_wide(res.S00, n, n), ks_wide(res.S10, n, n), ks_wide(res.S11, n, n),
                        ks_wide(res.Syy, m, 1), ks_wide(res.Sys, m, np), ks_wide(res.Sss, np, (size_t)np * m),
                        ks_wide(res.nT, m, 1) };
        for (int q = 0; q < 7; q++) { so->keys[q] = sk[q]; so->keylens[q] = (uint32_t)strlen(sk[q]); so->vals[q] = sv[q]; }
        KS_PUT("stats", st);
    }
#undef KS_PUT
    ks_free(&res);
    return out;
}

/* qr(A, "thin"): Q with min(m, n) columns and R with as many rows, for a
 * matrix with far more rows than columns (a regression's X: 100,000 by 20).
 * The full Q of qr(A) is m by m, which for that matrix is 160 GB. The
 * reflectors are kept and applied, last first, to the leading columns of the
 * identity: O(m n^2) work and m n numbers. */
static Value qr_thin(Interp *I, Value A)
{
    uint32_t m, nn; Cplx *R = to_cplx(I, A, &m, &nn, "qr");
    bool ro = arr_real(A);
    uint32_t r = nn < m ? nn : m;
    Cplx   *V    = calloc((size_t)(m && r ? (size_t)m * r : 1), sizeof *V);   /* reflector k in column k */
    double *beta = calloc(r ? r : 1, sizeof *beta);
    Cplx   *Q    = calloc((size_t)(m && r ? (size_t)m * r : 1), sizeof *Q);
    if (!V || !beta || !Q) abort();
    for (uint32_t k = 0; k < r; k++) {
        double nrm = 0; for (uint32_t i = k; i < m; i++) { double a = c_abs(R[(size_t)i*nn+k]); nrm += a*a; }
        nrm = sqrt(nrm);
        if (nrm == 0.0) continue;
        Cplx xk = R[(size_t)k*nn+k]; double axk = c_abs(xk);
        Cplx alpha = axk > 0 ? c_scale(-nrm/axk, xk) : (Cplx){ -nrm, 0 };
        for (uint32_t i = k; i < m; i++) V[(size_t)i*r+k] = R[(size_t)i*nn+k];
        V[(size_t)k*r+k] = c_sub(V[(size_t)k*r+k], alpha);
        double vn2 = 0; for (uint32_t i = k; i < m; i++) { double a = c_abs(V[(size_t)i*r+k]); vn2 += a*a; }
        if (vn2 == 0.0) continue;
        beta[k] = 2.0 / vn2;
        for (uint32_t j = k; j < nn; j++) {           /* R <- H R */
            Cplx w = {0,0}; for (uint32_t i = k; i < m; i++) w = c_add(w, c_mul(c_conj(V[(size_t)i*r+k]), R[(size_t)i*nn+j]));
            w = c_scale(beta[k], w);
            for (uint32_t i = k; i < m; i++) R[(size_t)i*nn+j] = c_sub(R[(size_t)i*nn+j], c_mul(V[(size_t)i*r+k], w));
        }
    }
    for (uint32_t i = 0; i < r; i++) Q[(size_t)i*r+i] = (Cplx){1,0};
    for (int64_t kk = (int64_t)r - 1; kk >= 0; kk--) {          /* Q = H_1 ... H_r [I; 0] */
        uint32_t k = (uint32_t)kk;
        if (beta[k] == 0.0) continue;
        for (uint32_t j = k; j < r; j++) {
            Cplx w = {0,0}; for (uint32_t i = k; i < m; i++) w = c_add(w, c_mul(c_conj(V[(size_t)i*r+k]), Q[(size_t)i*r+j]));
            w = c_scale(beta[k], w);
            for (uint32_t i = k; i < m; i++) Q[(size_t)i*r+j] = c_sub(Q[(size_t)i*r+j], c_mul(V[(size_t)i*r+k], w));
        }
    }
    Cplx *Rt = malloc((size_t)(r && nn ? (size_t)r * nn : 1) * sizeof *Rt);  /* the top r rows; what is below is rounding */
    if (!Rt) abort();
    for (uint32_t i = 0; i < r; i++)
        for (uint32_t j = 0; j < nn; j++) Rt[(size_t)i*nn+j] = j >= i ? R[(size_t)i*nn+j] : (Cplx){0,0};
    Value Qv = from_cplx(Q, m, r, ro), Rv = from_cplx(Rt, r, nn, ro);
    free(R); free(V); free(beta); free(Q); free(Rt);
    return record2("Q", Qv, "R", Rv);
}

static Value bi_qr(Interp *I, Value *args, uint32_t n)
{
    if (n == 2) {
        if (args[1].kind != VAL_STRING || as_str(args[1])->len != 4 || memcmp(as_str(args[1])->data, "thin", 4) != 0)
            runtime_error(I, "qr: the second argument, if given, is \"thin\" (Q with min(m, n) columns): qr(A, \"thin\")");
        return qr_thin(I, args[0]);
    }
    uint32_t m, nn; Cplx *R = to_cplx(I, args[0], &m, &nn, "qr");
    bool ro = arr_real(args[0]);
    Cplx *Q = calloc((size_t)(m ? m*m : 1), sizeof *Q);
    for (uint32_t i = 0; i < m; i++) Q[(size_t)i*m+i] = (Cplx){1,0};
    Cplx *v = malloc((m ? m : 1) * sizeof *v);
    uint32_t steps = nn < m ? nn : m;
    for (uint32_t k = 0; k < steps; k++) {
        double nrm = 0; for (uint32_t i = k; i < m; i++) { double a = c_abs(R[(size_t)i*nn+k]); nrm += a*a; }
        nrm = sqrt(nrm);
        if (nrm == 0.0) continue;
        Cplx xk = R[(size_t)k*nn+k]; double axk = c_abs(xk);
        Cplx alpha = axk > 0 ? c_scale(-nrm/axk, xk) : (Cplx){ -nrm, 0 };
        for (uint32_t i = 0; i < m; i++) v[i] = (Cplx){0,0};
        for (uint32_t i = k; i < m; i++) v[i] = R[(size_t)i*nn+k];
        v[k] = c_sub(v[k], alpha);
        double vn2 = 0; for (uint32_t i = k; i < m; i++) { double a = c_abs(v[i]); vn2 += a*a; }
        if (vn2 == 0.0) continue;
        double beta = 2.0 / vn2;
        for (uint32_t j = k; j < nn; j++) {           /* R <- H R */
            Cplx w = {0,0}; for (uint32_t i = k; i < m; i++) w = c_add(w, c_mul(c_conj(v[i]), R[(size_t)i*nn+j]));
            w = c_scale(beta, w);
            for (uint32_t i = k; i < m; i++) R[(size_t)i*nn+j] = c_sub(R[(size_t)i*nn+j], c_mul(v[i], w));
        }
        for (uint32_t i = 0; i < m; i++) {            /* Q <- Q H */
            Cplx u = {0,0}; for (uint32_t l = k; l < m; l++) u = c_add(u, c_mul(Q[(size_t)i*m+l], v[l]));
            u = c_scale(beta, u);
            for (uint32_t l = k; l < m; l++) Q[(size_t)i*m+l] = c_sub(Q[(size_t)i*m+l], c_mul(u, c_conj(v[l])));
        }
    }
    Value Qv = from_cplx(Q, m, m, ro), Rv = from_cplx(R, m, nn, ro);
    free(R); free(Q); free(v);
    return record2("Q", Qv, "R", Rv);
}

static Value bi_chol(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (is_array(args[0]) && elt_is_ad(as_arr(args[0])->elt)) {
        const ArrObj *a = as_arr(args[0]);
        if (a->cols != a->rows) runtime_error(I, "chol: matrix must be square (got %ux%u)", a->rows, a->cols);
        if (a->rows == 0) return value_retain(args[0]);
        return ad_guarded(I, ad_chol_body, args[0], val_null());
    }
    uint32_t N, c; Cplx *A = to_cplx(I, args[0], &N, &c, "chol");
    bool ro = arr_real(args[0]);
    if (c != N) { free(A); runtime_error(I, "chol: matrix must be square (got %ux%u)", N, c); }
    Cplx *L = malloc((size_t)(N ? N*N : 1) * sizeof *L);
    int chrc;
    if (ro && cozy_linalg()->chol_d) {                  /* entry 10 phase 2: dpotrf */
        size_t cc = (size_t)(N ? N*N : 1);
        double *Ad = malloc(cc * sizeof *Ad), *Ld = malloc(cc * sizeof *Ld);
        for (size_t q = 0; q < (size_t)N*N; q++) Ad[q] = A[q].re;
        chrc = cozy_linalg()->chol_d(Ad, N, Ld);
        if (chrc == 0) for (size_t q = 0; q < (size_t)N*N; q++) L[q] = (Cplx){ Ld[q], 0 };
        free(Ad); free(Ld);
    } else
        chrc = cozy_linalg()->chol(A, N, L);
    if (chrc != 0)
        { free(A); free(L); runtime_error(I, "chol: matrix is not positive definite"); }
    Value Lv = from_cplx(L, N, N, ro);     /* lower-triangular: L * L' = A  (Hermitian for complex) */
    free(A); free(L);
    return Lv;
}

/* Eigendecomposition -> {values, vectors}. Dispatch policy (Hermitian test),
 * pair ordering (Hermitian: ascending real; general: by (re, im)), and the
 * general path's phase convention (largest entry real > 0) are observable
 * language behavior and live here, above the seam; the kernels answer in
 * backend order.
 *
 * Every tolerance below is relative to `unit`, the largest entry of the
 * matrix. They used to be relative to 1: "symmetric to within 1e-9", "an
 * imaginary part below 1e-12 is noise". For a matrix of ordinary size that
 * is the same thing. For [1, 2; 3, 4] * 1e-10 it made the matrix symmetric
 * (the difference between 2e-10 and 3e-10 is below 1e-9) and returned the
 * eigenvalues of a different matrix, and below about 1e-12 every eigenvalue
 * of a non-symmetric matrix was "noise" and came back as 0. eig(A * c) is
 * now c * eig(A) for any c > 0 that keeps the entries in range. */
static Value bi_eig(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    uint32_t N, c; Cplx *A = to_cplx(I, args[0], &N, &c, "eig");
    if (c != N) { free(A); runtime_error(I, "eig: matrix must be square (got %ux%u)", N, c); }
    bool real_in = arr_real(args[0]);

    double unit = 0.0;                                  /* the size of the matrix: its largest entry */
    for (size_t k = 0; k < (size_t)N * N; k++) {
        double m = c_abs(A[k]);
        if (isfinite(m) && m > unit) unit = m;
    }
    if (unit == 0.0) unit = 1.0;

    bool hermitian = true;                              /* detect symmetric/Hermitian */
    for (uint32_t i = 0; i < N && hermitian; i++)
        for (uint32_t j = i; j < N; j++) {              /* j = i: a Hermitian diagonal is real */
            Cplx d = c_sub(A[(size_t)i*N+j], c_conj(A[(size_t)j*N+i]));
            if (c_abs(d) > 1e-9 * (unit + c_abs(A[(size_t)i*N+j]))) { hermitian = false; break; }
        }

    size_t cells = (size_t)(N ? N*N : 1);
    Cplx *V = malloc(cells * sizeof *V);
    uint32_t *ord = malloc((N ? N : 1) * sizeof *ord);
    Cplx *Vc = malloc(cells * sizeof *Vc);

    if (hermitian) {
        double *ev = malloc((N ? N : 1) * sizeof *ev);
        if (real_in && cozy_linalg()->eig_sym_d) {      /* entry 10 phase 2: dsyev */
            size_t cc = (size_t)(N ? N*N : 1);
            double *Ad = malloc(cc * sizeof *Ad), *Vd = malloc(cc * sizeof *Vd);
            for (size_t k = 0; k < (size_t)N*N; k++) Ad[k] = A[k].re;
            cozy_linalg()->eig_sym_d(Ad, N, ev, Vd);
            for (size_t k = 0; k < (size_t)N*N; k++) V[k] = (Cplx){ Vd[k], 0 };
            free(Ad); free(Vd);
        } else
        cozy_linalg()->eig_herm(A, N, ev, V);
        for (uint32_t i = 0; i < N; i++) ord[i] = i;
        for (uint32_t i = 1; i < N; i++) {                 /* sort pairs by ascending eigenvalue */
            uint32_t oi = ord[i]; double x = ev[oi]; uint32_t j = i;
            while (j > 0 && ev[ord[j-1]] > x) { ord[j] = ord[j-1]; j--; }
            ord[j] = oi;
        }
        Value vals = val_array(ELT_FLOAT, N, 1);
        for (uint32_t i = 0; i < N; i++) {
            ((double *)as_arr(vals)->data)[i] = ev[ord[i]];
            for (uint32_t r = 0; r < N; r++) Vc[(size_t)r*N+i] = V[(size_t)r*N+ord[i]];
        }
        Value vecs = from_cplx(Vc, N, N, real_in);
        free(A); free(V); free(Vc); free(ev); free(ord);
        return record2("values", vals, "vectors", vecs);
    }

    /* general: kernels return matched (value, vector-column) pairs */
    Cplx *w = malloc((N ? N : 1) * sizeof *w);
    bool finite = true;                                 /* missing data propagates: nan in, nan out */
    for (size_t k2 = 0; k2 < (size_t)N*N; k2++)
        if (!isfinite(A[k2].re) || !isfinite(A[k2].im)) { finite = false; break; }
    int rc = 0;
    if (!finite) {
        for (uint32_t i = 0; i < N; i++) w[i] = (Cplx){ nan(""), 0.0 };
        for (size_t k2 = 0; k2 < (size_t)N*N; k2++) V[k2] = (Cplx){ nan(""), 0.0 };
    } else if (real_in && cozy_linalg()->eig_gen_d) {   /* entry 10 residue: dgeev */
        size_t cc = (size_t)(N ? N*N : 1);
        double *Ad = malloc(cc * sizeof *Ad);
        if (!Ad) abort();
        for (size_t k2 = 0; k2 < (size_t)N*N; k2++) Ad[k2] = A[k2].re;
        rc = cozy_linalg()->eig_gen_d(Ad, N, w, V);
        free(Ad);
    } else
        rc = cozy_linalg()->eig_gen(A, N, w, V);
    if (rc != 0) {                                      /* never hand back numbers that are not eigenvalues */
        free(A); free(V); free(ord); free(Vc); free(w);
        runtime_error(I, "eig: the QR iteration did not converge");
    }

    /* Snap epsilon-noise components to exact zero before sorting: backends
     * differ in whether a mathematically-zero part comes back as 0.0 or
     * ~1e-17, and both the (re, im) pair order and the printed value are
     * observable language behavior — the same 1e-12 relative rule that
     * already decides realness. Backend-invariance by construction. */
    for (uint32_t i = 0; i < N; i++) {
        double mag = unit + c_abs(w[i]);
        if (fabs(w[i].re) <= 1e-12 * mag) w[i].re = 0.0;
        if (fabs(w[i].im) <= 1e-12 * mag) w[i].im = 0.0;
    }

    for (uint32_t i = 0; i < N; i++) ord[i] = i;
    for (uint32_t i = 1; i < N; i++) {                     /* sort pairs by (re, im) for determinism */
        uint32_t oi = ord[i]; Cplx e = w[oi]; uint32_t j = i;
        while (j > 0 && (w[ord[j-1]].re > e.re ||
                         (w[ord[j-1]].re == e.re && w[ord[j-1]].im > e.im))) { ord[j] = ord[j-1]; j--; }
        ord[j] = oi;
    }
    /* Second application of the invariance rule: real parts equal up to the
     * tolerance (a conjugate pair's 2±1e-16) sort as equal, ordered by im —
     * otherwise the pair order flips with the backend's rounding. */
    {
        uint32_t g0 = 0;
        for (uint32_t i2 = 1; i2 <= N; i2++) {
            bool split = i2 == N;
            if (!split) {
                double a1 = w[ord[i2-1]].re, b1 = w[ord[i2]].re;
                double sc = fabs(a1) > fabs(b1) ? fabs(a1) : fabs(b1);
                split = fabs(b1 - a1) > 1e-12 * (unit + sc);
            }
            if (split) {
                for (uint32_t x = g0 + 1; x < i2; x++) {
                    uint32_t o = ord[x]; double vi = w[o].im; uint32_t y = x;
                    while (y > g0 && w[ord[y-1]].im > vi) { ord[y] = ord[y-1]; y--; }
                    ord[y] = o;
                }
                g0 = i2;
            }
        }
    }

    bool eig_real = real_in;
    for (uint32_t jj = 0; jj < N; jj++) {
        uint32_t src = ord[jj];
        Cplx lam = w[src];
        if (fabs(lam.im) > 1e-12 * (unit + c_abs(lam))) eig_real = false;
        /* normalize phase: FIRST near-maximal entry real > 0. The anchor
         * selection is tolerance-aware (the 1e-12 relative rule): with two
         * components of equal magnitude (a 2-state Markov chain's
         * [0.7071; -0.7071]), a strict > let last-ulp noise pick the
         * anchor differently per backend — found by the Accelerate
         * acceptance run, same class as the 0.0.11 conjugate-pair sort. */
        uint32_t pmax = 0; double bmax = 0;
        for (uint32_t i = 0; i < N; i++) {
            double a = c_abs(V[(size_t)i*N+src]);
            if (a > bmax * (1.0 + 1e-12)) { bmax = a; pmax = i; }
        }
        Cplx ph = { 1, 0 };
        if (bmax > 0) { ph = c_scale(1.0/c_abs(V[(size_t)pmax*N+src]), V[(size_t)pmax*N+src]); ph = c_conj(ph); }
        for (uint32_t i = 0; i < N; i++) Vc[(size_t)i*N+jj] = c_mul(V[(size_t)i*N+src], ph);
    }

    Value vals = val_array(eig_real ? ELT_FLOAT : ELT_COMPLEX, N, 1);
    if (eig_real) for (uint32_t i = 0; i < N; i++) ((double *)as_arr(vals)->data)[i] = w[ord[i]].re;
    else          for (uint32_t i = 0; i < N; i++) ((Cplx   *)as_arr(vals)->data)[i] = w[ord[i]];
    Value vecs = from_cplx(Vc, N, N, eig_real && real_in);
    free(A); free(V); free(Vc); free(w); free(ord);
    return record2("values", vals, "vectors", vecs);
}

/* thin SVD -> {U, S, V}, A = U * diag(S) * V' with S descending (part of the
 * seam contract, so every backend agrees). Marshalling here; math behind the
 * kernel table. */
/* Schur decomposition -> {U, T} with A = U * T * U' and U unitary. A real
 * matrix gets the real form (U orthogonal, T quasi-triangular with a 2x2
 * block for each complex pair of eigenvalues) unless "complex" is asked for;
 * a complex matrix has only the complex form (T triangular). The order of
 * the eigenvalues along T's diagonal is the backend's and is not part of the
 * language (eig sorts; this does not). Missing data propagates: a matrix
 * with a nan or inf entry gives U and T of nan, as eig and svd do. */
static Value bi_schur(Interp *I, Value *args, uint32_t n)
{
    uint32_t N, c; Cplx *A = to_cplx(I, args[0], &N, &c, "schur");
    if (c != N) { free(A); runtime_error(I, "schur: matrix must be square (got %ux%u)", N, c); }
    bool real_in = arr_real(args[0]), want_complex = !real_in;
    if (n == 2) {
        StrObj *m = args[1].kind == VAL_STRING ? as_str(args[1]) : nullptr;
        bool is_real = m && m->len == 4 && !memcmp(m->data, "real", 4);
        bool is_cplx = m && m->len == 7 && !memcmp(m->data, "complex", 7);
        if (!is_real && !is_cplx) { free(A); runtime_error(I, "schur: the second argument is \"real\" or \"complex\""); }
        if (is_real && !real_in) {
            free(A);
            runtime_error(I, "schur: a complex matrix has no real Schur form — use schur(A)");
        }
        want_complex = is_cplx;
    }
    size_t cells = (size_t)N * N, room = cells ? cells : 1;
    bool finite = true;
    for (size_t k = 0; k < cells; k++) if (!isfinite(A[k].re) || !isfinite(A[k].im)) { finite = false; break; }
    Cplx *T = malloc(room * sizeof *T), *U = malloc(room * sizeof *U);
    int rc = 0;
    if (!finite) {
        for (size_t k = 0; k < cells; k++) T[k] = U[k] = (Cplx){ nan(""), want_complex ? nan("") : 0.0 };
    } else if (!want_complex) {
        double *Ad = malloc(room * sizeof *Ad), *Td = malloc(room * sizeof *Td), *Ud = malloc(room * sizeof *Ud);
        for (size_t k = 0; k < cells; k++) Ad[k] = A[k].re;
        rc = cozy_linalg()->schur_d(Ad, N, Td, Ud);
        for (size_t k = 0; k < cells; k++) { T[k] = (Cplx){ Td[k], 0 }; U[k] = (Cplx){ Ud[k], 0 }; }
        free(Ad); free(Td); free(Ud);
    } else {
        rc = cozy_linalg()->schur(A, N, T, U);
    }
    if (rc != 0) {
        free(A); free(T); free(U);
        runtime_error(I, "schur: the QR iteration did not converge");
    }
    for (size_t k = 0; k < cells; k++) {               /* no negative zeros in the output */
        T[k].re += 0.0; T[k].im += 0.0; U[k].re += 0.0; U[k].im += 0.0;
    }
    Value Uv = from_cplx(U, N, N, !want_complex), Tv = from_cplx(T, N, N, !want_complex);
    free(A); free(T); free(U);
    return record2("U", Uv, "T", Tv);
}

/* ordschur(s, select) -> {U, T, k}: the Schur form s = {U, T} with the
 * selected eigenvalues moved to the top-left of T, U updated so that
 * U * T * U' is the same matrix, and k the number of eigenvalues in front.
 * The first k columns of U then span the invariant subspace of those
 * eigenvalues. select is a logical vector over T's diagonal, or a keyword:
 * "udi" / "udo" (inside / outside the unit disc), "lhp" / "rhp" (negative /
 * positive real part). Selected eigenvalues keep their order among
 * themselves, and so do the rest. Which eigenvalue a keyword picks is
 * decided here, above the seam, from T itself. */
static Value bi_ordschur(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (args[0].kind != VAL_RECORD)
        runtime_error(I, "ordschur: the first argument is a Schur form {U, T}, as schur returns it");
    RecObj *rec = as_rec(args[0]);
    Value Uv = val_null(), Tv = val_null();
    for (uint32_t f = 0; f < rec->count; f++) {
        if (rec->keylens[f] == 1 && rec->keys[f][0] == 'U') Uv = rec->vals[f];
        if (rec->keylens[f] == 1 && rec->keys[f][0] == 'T') Tv = rec->vals[f];
    }
    if (!is_array(Uv) || !is_array(Tv))
        runtime_error(I, "ordschur: the first argument is a Schur form {U, T}, as schur returns it");
    uint32_t N, c, ur, uc;
    Cplx *T = to_cplx(I, Tv, &N, &c, "ordschur");
    Cplx *U = to_cplx(I, Uv, &ur, &uc, "ordschur");
    const char *bad = nullptr;
    if (c != N || ur != N || uc != N) bad = "ordschur: U and T must be square and of the same size";
    bool real_form = arr_real(Tv) && arr_real(Uv);
    size_t cells = (size_t)N * N;
    for (size_t q = 0; q < cells && !bad; q++)
        if (!isfinite(T[q].re) || !isfinite(T[q].im) || !isfinite(U[q].re) || !isfinite(U[q].im))
            bad = "ordschur: the Schur form has nan or inf entries";
#define OT(i, j) T[(size_t)(i) * N + (j)]
    for (uint32_t i = 1; i < N && !bad; i++)             /* is T a Schur form at all? */
        for (uint32_t j = 0; j < i; j++) {
            bool zero = OT(i, j).re == 0.0 && OT(i, j).im == 0.0;
            if (zero) continue;
            if (!real_form || j + 1 != i) { bad = "ordschur: T is not upper triangular, so it is not a Schur form"; break; }
            if (i >= 2 && (OT(i - 1, i - 2).re != 0.0))
                { bad = "ordschur: T has two subdiagonal entries in a row, so it is not a real Schur form"; break; }
        }
    /* the eigenvalue at each diagonal position (a 2x2 block gives both positions its pair) */
    Cplx *lam = malloc((N ? N : 1) * sizeof *lam);
    unsigned char *sel = calloc(N ? N : 1, 1);
    for (uint32_t i = 0; i < N && !bad; ) {
        if (real_form && i + 1 < N && OT(i + 1, i).re != 0.0) {
            double a = OT(i, i).re, b = OT(i, i + 1).re, cc = OT(i + 1, i).re, d = OT(i + 1, i + 1).re;
            double mid = 0.5 * (a + d), disc = 0.25 * (a - d) * (a - d) + b * cc;
            if (disc < 0) { lam[i] = (Cplx){ mid, sqrt(-disc) }; lam[i + 1] = (Cplx){ mid, -sqrt(-disc) }; }
            else          { lam[i] = (Cplx){ mid + sqrt(disc), 0 }; lam[i + 1] = (Cplx){ mid - sqrt(disc), 0 }; }
            i += 2;
        } else { lam[i] = OT(i, i); i++; }
    }
#undef OT
    if (!bad) {
        Value sv = args[1];
        if (sv.kind == VAL_STRING) {
            StrObj *w = as_str(sv);
            int mode = w->len != 3 ? -1 : !memcmp(w->data, "udi", 3) ? 0 : !memcmp(w->data, "udo", 3) ? 1
                     : !memcmp(w->data, "lhp", 3) ? 2 : !memcmp(w->data, "rhp", 3) ? 3 : -1;
            if (mode < 0) bad = "ordschur: the keyword is \"udi\", \"udo\", \"lhp\" or \"rhp\"";
            for (uint32_t i = 0; i < N && !bad; i++) {
                double m = c_abs(lam[i]);
                sel[i] = mode == 0 ? m < 1.0 : mode == 1 ? m > 1.0 : mode == 2 ? lam[i].re < 0.0 : lam[i].re > 0.0;
            }
        } else if (is_array(sv) && as_arr(sv)->elt == ELT_BOOL
                   && (as_arr(sv)->rows == 1 || as_arr(sv)->cols == 1)
                   && (size_t)as_arr(sv)->rows * as_arr(sv)->cols == N) {
            const uint8_t *bd = (const uint8_t *)as_arr(sv)->data;
            for (uint32_t i = 0; i < N; i++) sel[i] = bd[i] != 0;
        } else if (sv.kind == VAL_BOOL && N == 1) {
            sel[0] = sv.as.b;
        } else
            bad = "ordschur: select is a logical vector with one entry per eigenvalue, or a keyword "
                  "(\"udi\", \"udo\", \"lhp\", \"rhp\")";
    }
    free(lam);
    if (bad) { free(T); free(U); free(sel); runtime_error(I, "%s", bad); }

    uint32_t k = 0;
    int rc;
    if (real_form) {
        size_t room = cells ? cells : 1;
        double *Td = malloc(room * sizeof *Td), *Ud = malloc(room * sizeof *Ud);
        for (size_t q = 0; q < cells; q++) { Td[q] = T[q].re; Ud[q] = U[q].re; }
        rc = cozy_linalg()->ordschur_d(Td, Ud, N, sel, &k);
        for (size_t q = 0; q < cells; q++) { T[q] = (Cplx){ Td[q], 0 }; U[q] = (Cplx){ Ud[q], 0 }; }
        free(Td); free(Ud);
    } else
        rc = cozy_linalg()->ordschur(T, U, N, sel, &k);
    free(sel);
    if (rc != 0) {
        free(T); free(U);
        runtime_error(I, "ordschur: two eigenvalues that had to change places are too close to exchange");
    }
    for (size_t q = 0; q < cells; q++) { T[q].re += 0.0; T[q].im += 0.0; U[q].re += 0.0; U[q].im += 0.0; }
    Value Uo = from_cplx(U, N, N, real_form), To = from_cplx(T, N, N, real_form);
    free(T); free(U);
    return record3("U", Uo, "T", To, "k", val_int((int64_t)k));
}

/* The thin SVD of A (m x nc, row-major), on the real routine when the data
 * is real and the backend has one. U is m x k, s has k entries, V is nc x k,
 * k = min(m, nc), all allocated by the caller. The snap rule is applied: a
 * singular value at the noise scale of the largest is exactly 0. Shared by
 * svd, pinv, rank and nullspace, so they agree on what is zero. */
static void svd_thin(const Cplx *Araw, uint32_t m, uint32_t nc, bool ro, Cplx *U, double *s, Cplx *V)
{
    uint32_t k = m < nc ? m : nc;
    if (ro && cozy_linalg()->svd_d) {                   /* entry 10 phase 2: dgesvd */
        size_t ca = (size_t)m * nc, cu = (size_t)m * k, cv = (size_t)nc * k;
        double *Ad = malloc((ca ? ca : 1) * sizeof *Ad);
        double *Ud = malloc((cu ? cu : 1) * sizeof *Ud);
        double *Vd = malloc((cv ? cv : 1) * sizeof *Vd);
        if (!Ad || !Ud || !Vd) abort();
        for (size_t q = 0; q < ca; q++) Ad[q] = Araw[q].re;
        cozy_linalg()->svd_d(Ad, m, nc, Ud, s, Vd);
        for (size_t q = 0; q < cu; q++) U[q] = (Cplx){ Ud[q], 0 };
        for (size_t q = 0; q < cv; q++) V[q] = (Cplx){ Vd[q], 0 };
        free(Ad); free(Ud); free(Vd);
    } else
    cozy_linalg()->svd(Araw, m, nc, U, s, V);
    for (uint32_t i = 1; i < k; i++)              /* same snap rule: s below */
        if (s[i] <= 1e-12 * s[0]) s[i] = 0.0;     /* noise scale is exact 0  */
}

static Value bi_svd(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    uint32_t m, nc; Cplx *Araw = to_cplx(I, args[0], &m, &nc, "svd");
    bool ro = arr_real(args[0]);
    uint32_t k = m < nc ? m : nc;                        /* thin: k = min(m, n) */
    Cplx   *U = malloc((size_t)(m  ? m  : 1) * (k ? k : 1) * sizeof *U);
    Cplx   *V = malloc((size_t)(nc ? nc : 1) * (k ? k : 1) * sizeof *V);
    double *s = malloc((k ? k : 1) * sizeof *s);
    svd_thin(Araw, m, nc, ro, U, s, V);
    free(Araw);

    Value Uval = from_cplx(U, m,  k, ro);
    Value Vval = from_cplx(V, nc, k, ro);
    Value Sval = val_array(ELT_FLOAT, k, 1);
    for (uint32_t i = 0; i < k; i++) ((double *)as_arr(Sval)->data)[i] = s[i];
    free(U); free(V); free(s);
    return record3("U", Uval, "S", Sval, "V", Vval);
}

/* ---- fft, ifft (0.1.78, design entry 41.3) ------------------------------
 * fft(x) is the discrete Fourier transform of a vector, X[k] = sum over j
 * of x[j] exp(-2 pi i (j-1)(k-1) / n), and ifft its inverse (the other
 * sign, divided by n): numpy's and Octave's convention. A matrix is
 * transformed column by column, as sort and the cumulative sums treat one.
 * fft(x, n) first cuts each sequence to n entries or pads it with zeros.
 * The answer is complex and has the shape of the input (n long, if n was
 * given). Any length: see fft.c. */
static Value fft_builtin(Interp *I, Value *args, uint32_t nargs, bool inverse, const char *who)
{
    Value v = args[0];
    int64_t want = -1;
    if (is_sparse(v)) runtime_error(I, "%s: expected a dense array — %s(dense(S)) if it fits in memory", who, who);
    if (nargs == 2) {
        if (args[1].kind != VAL_INT) runtime_error(I, "%s: the length must be an Int%s", who, int_hint(args[1].kind));
        want = args[1].as.i;
        if (want < 1 || want > DIM_MAX) runtime_error(I, "%s: the length must be at least 1", who);
    }
    if (is_num(v) && v.kind != VAL_DUAL && v.kind != VAL_HDUAL && v.kind != VAL_DATE && want <= 1)
        return val_complex(as_cplx(v).re, as_cplx(v).im);  /* one point is its own transform */
    uint32_t R = 1, C = 1;
    Cplx *src;
    if (is_num(v) && v.kind != VAL_DUAL && v.kind != VAL_HDUAL && v.kind != VAL_DATE) {
        src = malloc(sizeof *src);
        if (!src) abort();
        src[0] = as_cplx(v);
    } else {
        src = to_cplx(I, v, &R, &C, who);                 /* refuses sparse, dual, String, Date, a non-array */
    }
    bool vec = R == 1 || C == 1;
    size_t len = vec ? (size_t)R * C : R;                 /* the length of one sequence */
    size_t nseq = vec ? 1 : C;
    size_t out_len = want > 0 ? (size_t)want : len;
    if (len == 0) { free(src); if (want > 0) runtime_error(I, "%s: nothing to transform (an empty array)", who);
                    return val_array(ELT_COMPLEX, R, C); }
    bool column = C == 1 && R > 1;                        /* a column stays a column; a row, a 1x1 or a number is a row */
    uint32_t oR = vec ? (column ? (uint32_t)out_len : 1) : (uint32_t)out_len;
    uint32_t oC = vec ? (column ? 1 : (uint32_t)out_len) : C;
    Value out = val_array(ELT_COMPLEX, oR, oC);
    Cplx *dst = (Cplx *)as_arr(out)->data;
    Cplx *buf = calloc(out_len, sizeof *buf);
    if (!buf) abort();
    bool ok = true;
    for (size_t q = 0; q < nseq && ok; q++) {
        size_t take = len < out_len ? len : out_len;
        memset(buf, 0, out_len * sizeof *buf);
        for (size_t k = 0; k < take; k++) buf[k] = vec ? src[k] : src[k * C + q];
        ok = cozy_fft(buf, out_len, inverse);
        for (size_t k = 0; k < out_len; k++) { if (vec) dst[k] = buf[k]; else dst[k * oC + q] = buf[k]; }
    }
    free(buf); free(src);
    if (!ok) { value_release(out); runtime_error(I, "%s: out of memory", who); }
    return out;
}
static Value bi_fft(Interp *I, Value *args, uint32_t n)  { return fft_builtin(I, args, n, false, "fft"); }
static Value bi_ifft(Interp *I, Value *args, uint32_t n) { return fft_builtin(I, args, n, true,  "ifft"); }

/* ---- interp1 (0.1.79, design entry 41.4) --------------------------------
 * interp1(x, y, xq[, method[, outside]]): the kernel is interp.c; here are
 * the shapes and the refusals, all before anything is allocated. */
/* Is v a real number or a dense array of them? If not, say what it is. */
static void ip_real(Interp *I, Value v, const char *who, const char *what)
{
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT) return;
    if (is_sparse(v)) runtime_error(I, "%s: %s must be dense, got a sparse matrix", who, what);
    if (!is_array(v)) runtime_error(I, "%s: %s must be real numbers, got %s%s", who, what, type_name(v.kind),
                                    (v.kind == VAL_DUAL || v.kind == VAL_HDUAL) ? " — derivatives do not flow through interp1" : "");
    EltType e = as_arr(v)->elt;
    if (e != ELT_INT && e != ELT_FLOAT)
        runtime_error(I, "%s: %s must be real numbers, got %s elements%s", who, what, elt_name(e),
                      (e == ELT_DUAL || e == ELT_HDUAL) ? " — derivatives do not flow through interp1" : "");
}
static size_t real_count(Value v) { return is_array(v) ? (size_t)as_arr(v)->rows * as_arr(v)->cols : 1; }
static double real_at(Value v, size_t k) { return is_array(v) ? as_double(arr_get(as_arr(v), k)) : as_double(v); }
static bool str_is(Value v, const char *lit)
{
    return v.kind == VAL_STRING && as_str(v)->len == strlen(lit) && !memcmp(as_str(v)->data, lit, strlen(lit));
}
static Value bi_interp1(Interp *I, Value *args, uint32_t nargs)
{
    static const char *names[] = { "linear", "nearest", "previous", "next", "pchip", "spline" };
    Value xv = args[0], yv = args[1], qv = args[2];
    bool cplx = any_cplx(yv);                         /* a complex y (0.2.24): each part is a series of its own */
    ip_real(I, xv, "interp1", "x"); if (!cplx) ip_real(I, yv, "interp1", "y"); ip_real(I, qv, "interp1", "the query points");
    InterpMethod m = IM_LINEAR;
    if (nargs >= 4) {
        int hit = -1;
        for (int k = 0; k < 6; k++) if (str_is(args[3], names[k])) hit = k;
        if (hit < 0) runtime_error(I, "interp1: the method is \"linear\", \"nearest\", \"previous\", \"next\", \"pchip\" or \"spline\"");
        m = (InterpMethod)hit;
    }
    bool extrap = false; double fill = (double)NAN, fill_im = (double)NAN;
    if (nargs == 5) {
        if (str_is(args[4], "extrap")) extrap = true;
        else if (args[4].kind == VAL_INT || args[4].kind == VAL_FLOAT || (cplx && args[4].kind == VAL_COMPLEX)) {
            fill = as_cplx(args[4]).re; fill_im = as_cplx(args[4]).im;
        }
        else runtime_error(I, "interp1: the fifth argument is \"extrap\" or the number to give outside the range of x");
    }
    size_t n = real_count(xv), nq = real_count(qv);
    if (is_array(xv) && as_arr(xv)->rows != 1 && as_arr(xv)->cols != 1)
        runtime_error(I, "interp1: x must be a vector, got %u x %u", as_arr(xv)->rows, as_arr(xv)->cols);
    if (n < 2) runtime_error(I, "interp1: need at least two points, got %zu", n);
    for (size_t k = 0; k < n; k++) {
        double a = real_at(xv, k);
        if (!isfinite(a)) runtime_error(I, "interp1: x[%zu] is %s", k + 1, isnan(a) ? "nan" : "inf");
        if (k > 0 && !(a > real_at(xv, k - 1)))
            runtime_error(I, "interp1: x must be strictly increasing, and x[%zu] <= x[%zu] — "
                             "let p = order(x), then interp1(x[p], y[p], ...); average repeated points first", k + 1, k);
    }
    /* y: a vector of n values, or a matrix with n rows and a series in each column */
    uint32_t yR = is_array(yv) ? as_arr(yv)->rows : 1, yC = is_array(yv) ? as_arr(yv)->cols : 1;
    bool yvec = yR == 1 || yC == 1;
    size_t nser = 1;
    if (yvec) {
        if ((size_t)yR * yC != n)
            runtime_error(I, "interp1: x has %zu points and y has %zu", n, (size_t)yR * yC);
    } else {
        if (yR != n) runtime_error(I, "interp1: x has %zu points and y has %u rows (one series per column)", n, yR);
        nser = yC;
        if (is_array(qv) && as_arr(qv)->rows != 1 && as_arr(qv)->cols != 1)
            runtime_error(I, "interp1: with a matrix y the query points must be a vector, got %u x %u",
                          as_arr(qv)->rows, as_arr(qv)->cols);
    }
    double *x = malloc(n * sizeof *x), *y = malloc(n * nser * sizeof *y), *q = malloc((nq ? nq : 1) * sizeof *q);
    if (!x || !y || !q) abort();
    for (size_t k = 0; k < n; k++) x[k] = real_at(xv, k);
    if (!cplx) for (size_t k = 0; k < n * nser; k++) y[k] = real_at(yv, k);
    for (size_t k = 0; k < nq; k++) q[k] = real_at(qv, k);
    Value out; double one = 0, *o = &one;
    EltType oe = cplx ? ELT_COMPLEX : ELT_FLOAT;
    if (!yvec)                 out = val_array(oe, (uint32_t)nq, (uint32_t)nser);
    else if (is_array(qv))     out = val_array(oe, as_arr(qv)->rows, as_arr(qv)->cols);
    else                       out = val_null();
    if (!yvec || is_array(qv)) o = (double *)as_arr(out)->data;
    bool ok = true;
    if (cplx) {
        size_t no = nq * nser;
        Cplx zone = { 0, 0 }, *z = (!yvec || is_array(qv)) ? (Cplx *)as_arr(out)->data : &zone;
        double *part = malloc((no ? no : 1) * sizeof *part);
        if (!part) abort();
        for (int im = 0; im < 2 && ok; im++) {
            for (size_t k = 0; k < n * nser; k++) {
                Cplx v = as_cplx(is_array(yv) ? arr_get(as_arr(yv), k) : yv);
                y[k] = im ? v.im : v.re;
            }
            for (size_t c = 0; c < nser && ok; c++)
                ok = cozy_interp1(x, y + c, n, nser, q, nq, part + c, nser, m, extrap, im ? fill_im : fill);
            for (size_t k = 0; k < no && ok; k++) { if (im) z[k].im = part[k]; else z[k].re = part[k]; }
        }
        free(part);
        if (!is_array(qv) && yvec) out = val_complex(zone.re, zone.im);
    } else
    for (size_t c = 0; c < nser && ok; c++)
        ok = cozy_interp1(x, y + c, n, nser, q, nq, o + c, nser, m, extrap, fill);
    free(x); free(y); free(q);
    if (!ok) { value_release(out); runtime_error(I, "interp1: out of memory"); }
    return (cplx || !yvec || is_array(qv)) ? out : val_float(one);
}

/* ---- the sparse direct solve (0.1.82, design entry 41.7) -----------------
 * S \ B, lu(S) and lusolve(F, B). The factorization is splu.c; here are the
 * refusals, all before anything is allocated, and the shapes. */
static void sp_square_real(Interp *I, SpObj *S, const char *who)
{
    if (S->rows != S->cols) runtime_error(I, "%s: the sparse matrix must be square (got %ux%u)", who, S->rows, S->cols);
    if (S->elt != ELT_FLOAT) runtime_error(I, "%s: a complex sparse matrix is not supported — dense(S) if it fits in memory", who);
    for (uint32_t k = 0; k < S->nnz; k++)
        if (!isfinite(((double *)S->vals)[k])) runtime_error(I, "%s: the sparse matrix has a nan or inf entry", who);
}
/* The right-hand sides: a dense real array with n rows. Checked, not read. */
static void sp_rhs(Interp *I, Value B, uint32_t n, const char *who)
{
    ip_real(I, B, who, "the right-hand side");
    if (!is_array(B)) runtime_error(I, "%s: the right-hand side must be a column or a matrix with %u rows", who, n);
    if (as_arr(B)->rows != n)
        runtime_error(I, "%s: dimensions disagree: the matrix is %ux%u and the right-hand side has %u rows",
                      who, n, n, as_arr(B)->rows);
}
/* 0.2.5: singular to working precision, for the sparse solve. The rule is
 * the dense one (design entry 45): of the matrix scaled by powers of two,
 * rows then columns, until each largest entry is in [1/2, 1), the inverse
 * must not be as large as 1 / SOLVE_LINE. The dense test settles it with a
 * QR of its own; a sparse matrix cannot afford one, so this one works from
 * the factors it already has:
 *   - the screen: how much the caller's own right-hand sides (up to
 *     SOLVE_OWN) and one probe grew in the solve, in the scaled matrix's
 *     terms. That is one extra pair of triangular solves. Growth within
 *     SOLVE_ZONE of the line makes the matrix a suspect.
 *   - for a suspect, the growth is pushed up by inverse iteration on S'S
 *     (a solve and a transposed solve a step, at most three steps): it
 *     converges on ||S^-1||_2 from below.
 * Every number so found is a LOWER bound on ||S^-1||_2, which is at most
 * the Frobenius norm the dense rule reads. So a refusal here is one the
 * dense rule makes too; an answer here may be one it would have refused,
 * where the iteration had not arrived (tests/ref_sparse.py counts them).
 * Not tested, as in the dense solve: a matrix with an inf in it, and one
 * with a row or column whose scale is not an ordinary double. */
static double sp_norm2(const double *v, uint32_t n)
{
    double s = 0.0;
    for (uint32_t i = 0; i < n; i++) s += v[i] * v[i];
    return sqrt(s);
}
/* The powers of two that scale S: rs for the rows, cs for the columns of
 * the row-scaled matrix. false if some row or column cannot be scaled. */
static bool sp_scales(const SpObj *S, double *rs, double *cs)
{
    uint32_t n = S->rows;
    const double *a = (const double *)S->vals;
    for (uint32_t j = 0; j < n; j++) cs[j] = 0.0;
    for (uint32_t i = 0; i < n; i++) {
        double big = 0.0;
        for (uint32_t p = S->rowptr[i]; p < S->rowptr[i + 1]; p++) { double v = fabs(a[p]); if (!(v <= big)) big = v; }
        if (!solve_pow2(big, &rs[i])) return false;
        double r = 1.0 / rs[i];
        for (uint32_t p = S->rowptr[i]; p < S->rowptr[i + 1]; p++) {
            double v = fabs(a[p]) * r;
            if (v > cs[S->colind[p]]) cs[S->colind[p]] = v;
        }
    }
    for (uint32_t j = 0; j < n; j++) if (!solve_pow2(cs[j], &cs[j])) return false;
    return true;
}
/* x <- S^-1 x for the scaled matrix S = R A C, R = 1/rs, C = 1/cs: A^-1 of
 * (rs .* x), then cs .* that. Returns the 2-norm of the result. */
static double sp_scaled_solve(const SpLU *F, const double *rs, const double *cs, double *x, double *w)
{
    uint32_t n = F->n;
    for (uint32_t i = 0; i < n; i++) x[i] *= rs[i];
    splu_solve(F, x, w);
    for (uint32_t i = 0; i < n; i++) x[i] *= cs[i];
    return sp_norm2(x, n);
}
static Value sp_solve(Interp *I, SpObj *S, Value B)
{
    sp_square_real(I, S, "left division");
    uint32_t n = S->rows;
    sp_rhs(I, B, n, "left division");
    uint32_t C = as_arr(B)->cols;
    SpLU F;
    int rc = splu_factor(n, S->rowptr, S->colind, (const double *)S->vals, &F);
    if (rc == 1) runtime_error(I, "left division: matrix is singular");
    if (rc) runtime_error(I, "left division: out of memory");
    Value out = val_array(ELT_FLOAT, n, C);
    double *o = (double *)as_arr(out)->data;
    double *buf = malloc((5 * (size_t)n + 5) * sizeof *buf);
    if (!buf) abort();
    double *col = buf, *w = buf + n + 1, *rs = w + n + 1, *cs = rs + n + 1, *y = cs + n + 1;
    bool test = n > 0 && sp_scales(S, rs, cs);
    double grew = 0.0;                                         /* the most a right-hand side grew, scaled */
    for (uint32_t c = 0; c < C; c++) {
        double bn = 0.0;
        for (uint32_t i = 0; i < n; i++) col[i] = real_at(B, (size_t)i * C + c);
        if (test && c < SOLVE_OWN) { for (uint32_t i = 0; i < n; i++) { double v = col[i] / rs[i]; bn += v * v; } bn = sqrt(bn); }
        splu_solve(&F, col, w);
        for (uint32_t i = 0; i < n; i++) o[(size_t)i * C + c] = col[i];
        if (test && c < SOLVE_OWN && bn > 0.0 && isfinite(bn)) {
            double xn = 0.0;
            for (uint32_t i = 0; i < n; i++) { double v = col[i] * cs[i]; xn += v * v; }
            xn = sqrt(xn) / bn;
            if (!(xn <= grew)) grew = xn;
        }
    }
    if (test) {
        for (uint32_t i = 0; i < n; i++) y[i] = solve_probe(i, 0);
        double pn = sp_norm2(y, n);
        double g = sp_scaled_solve(&F, rs, cs, y, w) / pn;     /* y = S^-1 p */
        if (!(g <= grew)) grew = g;
        bool finite = isfinite(grew);
#ifdef COZY_KIND_TRAP
        /* The sanitizer build checks the transposed solve where it can be checked: on a matrix that is
         * nowhere near singular, <A^-1 x, w> = <x, A^-T w> to rounding. The iteration below would not
         * show a wrong splu_solve_t: any vector with a share of the null direction grows (0.2.5: four
         * planted defects in it passed the reference). */
        if (finite && grew < 1e6) {
            double *t = malloc((3 * (size_t)n + 3) * sizeof *t);
            if (!t) abort();
            double *xa = t, *wa = t + n + 1, *za = wa + n + 1, lhs = 0.0, rhs = 0.0, sc = 0.0;
            for (uint32_t i = 0; i < n; i++) { xa[i] = solve_probe(i, 1); wa[i] = solve_probe(i, 2); za[i] = wa[i]; }
            double xn = sp_norm2(xa, n), wn = sp_norm2(wa, n);
            splu_solve_t(&F, za, w);                               /* za = A^-T w */
            rhs = 0.0; for (uint32_t i = 0; i < n; i++) rhs += xa[i] * za[i];
            double zn = sp_norm2(za, n);
            splu_solve(&F, xa, w);                                 /* xa = A^-1 x */
            for (uint32_t i = 0; i < n; i++) lhs += xa[i] * wa[i];
            sc = sp_norm2(xa, n) * wn + xn * zn;
            if (!(fabs(lhs - rhs) <= 1e-7 * sc)) {
                fprintf(stderr, "cozy trap: splu_solve_t is not the transpose of splu_solve: %g against %g (n = %u)\n", lhs, rhs, n);
                abort();
            }
            free(t);
        }
#endif
        if (!finite || grew * (SOLVE_LINE * SOLVE_ZONE) >= 1.0) {
            /* a suspect: inverse iteration on S'S from the probe's solution */
            for (int step = 0; finite && step < 3; step++) {
                double yn = sp_norm2(y, n);
                if (!(yn > 0.0) || !isfinite(yn)) { finite = isfinite(yn); break; }
                for (uint32_t i = 0; i < n; i++) y[i] *= cs[i];             /* z = S^-T y = rs .* A^-T (cs .* y) */
                splu_solve_t(&F, y, w);
                for (uint32_t i = 0; i < n; i++) y[i] *= rs[i];
                double zn = sp_norm2(y, n);
                if (!(zn > 0.0) || !isfinite(zn)) { finite = isfinite(zn); break; }
                for (uint32_t i = 0; i < n; i++) y[i] /= zn;                /* a unit vector */
                double g2 = sp_scaled_solve(&F, rs, cs, y, w);              /* ||S^-1 x||, ||x|| = 1 */
                if (!isfinite(g2)) { finite = false; break; }
                bool more = g2 > 2.0 * grew;
                if (g2 > grew) grew = g2;
                if (!more) break;
            }
            if (!finite || 1.0 / grew <= SOLVE_LINE) {
                uint32_t at = 0;
                bool named = finite;
                if (named) for (uint32_t i = 1; i < n; i++) if (fabs(y[i]) > fabs(y[at])) at = i;
                free(buf); splu_free(&F); value_release(out);
                if (named)
                    runtime_error(I, "left division: the sparse matrix is singular to working precision: "
                                     "column %u is a combination of the others", at + 1);
                runtime_error(I, "left division: the sparse matrix is singular to working precision");
            }
        }
    }
    free(buf); splu_free(&F);
    return out;
}
/* A triangular factor stored by columns, as a sparse value (CSR). */
static Value sp_from_csc(uint32_t n, const uint32_t *Xp, const uint32_t *Xi, const double *Xx)
{
    uint32_t cnt = Xp[n];
    uint32_t *cj = malloc(((size_t)cnt + 1) * sizeof *cj);
    if (!cj) abort();
    for (uint32_t j = 0; j < n; j++) for (uint32_t p = Xp[j]; p < Xp[j + 1]; p++) cj[p] = j;
    Value v = sp_from_triplets(ELT_FLOAT, n, n, cnt, Xi, cj, Xx);
    free(cj);
    return v;
}
static Value sp_lu_record(Interp *I, SpObj *S)
{
    sp_square_real(I, S, "lu");
    uint32_t n = S->rows;
    SpLU F;
    int rc = splu_factor(n, S->rowptr, S->colind, (const double *)S->vals, &F);
    if (rc == 1) runtime_error(I, "lu: the sparse matrix is singular");
    if (rc) runtime_error(I, "lu: out of memory");
    Value L = sp_from_csc(n, F.Lp, F.Li, F.Lx), U = sp_from_csc(n, F.Up, F.Ui, F.Ux);
    Value p = val_array(ELT_INT, n, 1), q = val_array(ELT_INT, n, 1);
    for (uint32_t k = 0; k < n; k++) {
        ((int64_t *)as_arr(p)->data)[k] = (int64_t)F.p[k] + 1;
        ((int64_t *)as_arr(q)->data)[k] = (int64_t)F.q[k] + 1;
    }
    splu_free(&F);
    return record4("L", L, "U", U, "p", p, "q", q);
}
/* Is v a column of n Ints that is a permutation of 1..n? mark has n zeros. */
static bool is_perm(Value v, uint32_t n, uint8_t *mark)
{
    if (!is_array(v) || as_arr(v)->elt != ELT_INT || (size_t)as_arr(v)->rows * as_arr(v)->cols != n) return false;
    const int64_t *d = (const int64_t *)as_arr(v)->data;
    bool ok = true;
    for (uint32_t k = 0; k < n && ok; k++) {
        if (d[k] < 1 || d[k] > (int64_t)n || mark[d[k] - 1]) ok = false; else mark[d[k] - 1] = 1;
    }
    memset(mark, 0, n);
    return ok;
}
/* lusolve(F, B): solve A x = B with F = lu(A) of a sparse A, as often as
 * wanted for one factorization. F is a record the user holds and could have
 * built by hand, so everything the substitution relies on is checked first:
 * that L and U are triangular with a full diagonal, and p and q
 * permutations. */
static Value bi_lusolve(Interp *I, Value *args, uint32_t nargs)
{
    (void)nargs;
    static const char *shape = "lusolve: the first argument is the record lu(S) returns for a sparse S: {L, U, p, q}";
    if (args[0].kind != VAL_RECORD) runtime_error(I, "%s", shape);
    RecObj *r = as_rec(args[0]);
    Value Lv = rec_field(r, "L"), Uv = rec_field(r, "U"), pv = rec_field(r, "p"), qv = rec_field(r, "q");
    if (is_array(Lv) && is_array(Uv))
        runtime_error(I, "lusolve: this is the factorization of a dense matrix — solve with A \\ b");
    if (!is_sparse(Lv) || !is_sparse(Uv)) runtime_error(I, "%s", shape);
    SpObj *L = as_sp(Lv), *U = as_sp(Uv);
    uint32_t n = L->rows;
    if (L->cols != n || U->rows != n || U->cols != n || L->elt != ELT_FLOAT || U->elt != ELT_FLOAT)
        runtime_error(I, "%s", shape);
    sp_rhs(I, args[1], n, "lusolve");
    for (uint32_t i = 0; i < n; i++) {
        uint32_t a = L->rowptr[i], b = L->rowptr[i + 1];
        if (b == a || L->colind[b - 1] != i || ((double *)L->vals)[b - 1] == 0.0)
            runtime_error(I, "lusolve: L is not lower triangular with a nonzero diagonal (row %u)", i + 1);
        a = U->rowptr[i]; b = U->rowptr[i + 1];
        if (b == a || U->colind[a] != i || ((double *)U->vals)[a] == 0.0)
            runtime_error(I, "lusolve: U is not upper triangular with a nonzero diagonal (row %u)", i + 1);
    }
    uint8_t *mark = calloc((size_t)n + 1, 1);
    if (!mark) abort();
    bool pok = is_perm(pv, n, mark), qok = is_perm(qv, n, mark);
    free(mark);
    if (!pok || !qok) runtime_error(I, "lusolve: p and q must each be a permutation of 1..%u", n);
    const int64_t *p = (const int64_t *)as_arr(pv)->data, *q = (const int64_t *)as_arr(qv)->data;
    const double *Lx = (const double *)L->vals, *Ux = (const double *)U->vals;
    uint32_t C = as_arr(args[1])->cols;
    Value out = val_array(ELT_FLOAT, n, C);
    double *o = (double *)as_arr(out)->data;
    double *w = malloc(((size_t)n + 1) * sizeof *w);
    if (!w) abort();
    for (uint32_t c = 0; c < C; c++) {
        for (uint32_t k = 0; k < n; k++) w[k] = real_at(args[1], (size_t)(p[k] - 1) * C + c);
        for (uint32_t i = 0; i < n; i++) {                       /* L y = P b, a row at a time */
            uint32_t a = L->rowptr[i], b = L->rowptr[i + 1];
            double t = w[i];
            for (uint32_t k = a; k + 1 < b; k++) t -= Lx[k] * w[L->colind[k]];
            w[i] = t / Lx[b - 1];
        }
        for (uint32_t i = n; i-- > 0; ) {                        /* U z = y */
            uint32_t a = U->rowptr[i], b = U->rowptr[i + 1];
            double t = w[i];
            for (uint32_t k = a + 1; k < b; k++) t -= Ux[k] * w[U->colind[k]];
            w[i] = t / Ux[a];
        }
        for (uint32_t k = 0; k < n; k++) o[(size_t)(q[k] - 1) * C + c] = w[k];
    }
    free(w);
    return out;
}

/* ---- pinv, rank, nullspace, expm (0.1.76) ------------------------------
 * The first three are three readings of one SVD, so they share svd_thin and
 * its snap rule and cannot disagree about which singular values are zero.
 * "Validate, then allocate" (0.1.73): everything that can refuse does so in
 * mat_planes, before a buffer exists. */
static Cplx *mat_planes(Interp *I, Value v, uint32_t *m, uint32_t *nc, bool *ro, const char *who)
{
    Cplx *A = to_cplx(I, v, m, nc, who);              /* refuses sparse, dual, String, Date, a non-matrix */
    size_t nn = (size_t)*m * *nc;
    for (size_t q = 0; q < nn; q++)
        if (!isfinite(A[q].re) || !isfinite(A[q].im)) {
            free(A);
            runtime_error(I, "%s: the matrix has a nan or inf entry", who);
        }
    *ro = arr_real(v);
    return A;
}
/* The tolerance below which a singular value counts as zero, if the caller
 * gave one (absolute, a number >= 0); -1 if not, and the default is then
 * max(m, n) * eps * the largest singular value. Checked before anything is
 * allocated. */
static double tol_arg(Interp *I, Value *args, uint32_t n, const char *who)
{
    if (n < 2) return -1;
    double t = (args[1].kind == VAL_INT || args[1].kind == VAL_FLOAT) ? as_double(args[1]) : (double)NAN;
    if (!(t >= 0)) runtime_error(I, "%s: the tolerance must be a number >= 0", who);
    return t;
}

static Value bi_pinv(Interp *I, Value *args, uint32_t n)
{
    double given = tol_arg(I, args, n, "pinv");
    uint32_t m, nc; bool ro;
    Cplx *A = mat_planes(I, args[0], &m, &nc, &ro, "pinv");
    uint32_t k = m < nc ? m : nc;
    if (k == 0) { free(A); return val_array(ELT_FLOAT, nc, m); }
    Cplx   *U = malloc((size_t)m * k * sizeof *U);
    Cplx   *V = malloc((size_t)nc * k * sizeof *V);
    double *s = malloc(k * sizeof *s);
    Cplx   *P = calloc((size_t)nc * m, sizeof *P);
    if (!U || !V || !s || !P) abort();
    svd_thin(A, m, nc, ro, U, s, V);
    free(A);
    double tol = given >= 0 ? given : (double)(m > nc ? m : nc) * DBL_EPSILON * s[0];
    for (uint32_t t = 0; t < k; t++) {                /* P = V * diag(1/s) * U^H over the kept values */
        if (!(s[t] > tol)) continue;
        double inv = 1.0 / s[t];
        for (uint32_t j = 0; j < nc; j++) {
            Cplx v = V[(size_t)j * k + t];
            for (uint32_t i = 0; i < m; i++) {
                Cplx u = U[(size_t)i * k + t];        /* times conj(u) */
                P[(size_t)j * m + i].re += inv * (v.re * u.re + v.im * u.im);
                P[(size_t)j * m + i].im += inv * (v.im * u.re - v.re * u.im);
            }
        }
    }
    Value out = from_cplx(P, nc, m, ro);
    free(U); free(V); free(s); free(P);
    return out;
}

static Value bi_rank(Interp *I, Value *args, uint32_t n)
{
    double given = tol_arg(I, args, n, "rank");
    uint32_t m, nc; bool ro;
    Cplx *A = mat_planes(I, args[0], &m, &nc, &ro, "rank");
    uint32_t k = m < nc ? m : nc;
    if (k == 0) { free(A); return val_int(0); }
    Cplx   *U = malloc((size_t)m * k * sizeof *U);
    Cplx   *V = malloc((size_t)nc * k * sizeof *V);
    double *s = malloc(k * sizeof *s);
    if (!U || !V || !s) abort();
    svd_thin(A, m, nc, ro, U, s, V);
    free(A); free(U); free(V);
    double s0 = s[0]; int64_t r = 0;
    double tol = given >= 0 ? given : (double)(m > nc ? m : nc) * DBL_EPSILON * s0;
    for (uint32_t t = 0; t < k; t++) if (s[t] > tol) r++;
    free(s);
    return val_int(r);
}

/* nullspace(A): an orthonormal basis of { x : A x = 0 }, as the columns of
 * an n x (n - rank) matrix. The SVD is taken of A padded with zero rows to
 * at least n of them, so that V has all n columns. Each column's sign (its
 * phase, if complex) is fixed by making its largest entry real and positive,
 * the first such within 1e-12 if several tie (the rule eig follows, for the
 * reason LESSONS gives: a tie decided by the last ulp differs by backend).
 * With more than one column the basis itself is still the backend's choice:
 * any rotation of it spans the same space. */
static Value bi_nullspace(Interp *I, Value *args, uint32_t n)
{
    double given = tol_arg(I, args, n, "nullspace");
    uint32_t m, nc; bool ro;
    Cplx *A = mat_planes(I, args[0], &m, &nc, &ro, "nullspace");
    if (nc == 0) { free(A); return val_array(ELT_FLOAT, 0, 0); }
    uint32_t p = m > nc ? m : nc;                     /* rows after padding */
    Cplx   *B = calloc((size_t)p * nc, sizeof *B);
    Cplx   *U = malloc((size_t)p * nc * sizeof *U);
    Cplx   *V = malloc((size_t)nc * nc * sizeof *V);
    double *s = malloc(nc * sizeof *s);
    if (!B || !U || !V || !s) abort();
    if ((size_t)m * nc != 0) memcpy(B, A, (size_t)m * nc * sizeof *B);
    free(A);
    svd_thin(B, p, nc, ro, U, s, V);
    free(B); free(U);
    double tol = given >= 0 ? given : (double)p * DBL_EPSILON * s[0];
    uint32_t r = 0;
    for (uint32_t t = 0; t < nc; t++) if (s[t] > tol) r++;
    free(s);
    uint32_t d = nc - r;
    Cplx *N = malloc(((size_t)nc * d + 1) * sizeof *N);
    if (!N) abort();
    for (uint32_t c = 0; c < d; c++) {
        double big = 0;
        for (uint32_t j = 0; j < nc; j++) {
            Cplx v = V[(size_t)j * nc + r + c];
            double a = hypot(v.re, v.im);
            if (a > big) big = a;
        }
        Cplx ph = { 1, 0 };                           /* conj(anchor) / |anchor| */
        for (uint32_t j = 0; j < nc; j++) {
            Cplx v = V[(size_t)j * nc + r + c];
            double a = hypot(v.re, v.im);
            if (a >= big * (1 - 1e-12) && a > 0) { ph = (Cplx){ v.re / a, -v.im / a }; break; }
        }
        for (uint32_t j = 0; j < nc; j++) {
            Cplx v = V[(size_t)j * nc + r + c];
            N[(size_t)j * d + c] = (Cplx){ v.re * ph.re - v.im * ph.im, v.re * ph.im + v.im * ph.re };
        }
    }
    Value out = from_cplx(N, nc, d, ro);
    free(V); free(N);
    return out;
}

/* expm(A): the matrix exponential by scaling and squaring with the [13/13]
 * Pade approximant (Higham 2005, "The scaling and squaring method for the
 * matrix exponential revisited"): A is halved s times until its 1-norm is
 * under theta_13, the approximant r(A) = (V - U)^-1 (V + U) is formed from
 * A^2, A^4, A^6 (six products), and the result is squared s times. Degree 13
 * is used at every norm; the lower degrees Higham offers for small norms
 * save products, not accuracy. Computed in complex arithmetic for real and
 * complex A alike; a real A gets a real answer. */
static void z_mul(const Cplx *A, const Cplx *B, Cplx *C, uint32_t n)
{
    if (cozy_linalg()->gemm_z) { cozy_linalg()->gemm_z(A, B, C, n, n, n); return; }
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t j = 0; j < n; j++) {
            Cplx acc = { 0, 0 };
            for (uint32_t t = 0; t < n; t++) {
                Cplx p = c_mul(A[(size_t)i * n + t], B[(size_t)t * n + j]);
                acc.re += p.re; acc.im += p.im;
            }
            C[(size_t)i * n + j] = acc;
        }
}
static Value bi_expm(Interp *I, Value *args, uint32_t nargs)
{
    (void)nargs;
    static const double b[14] = { 64764752532480000.0, 32382376266240000.0, 7771770303897600.0,
        1187353796428800.0, 129060195264000.0, 10559470521600.0, 670442572800.0, 33522128640.0,
        1323241920.0, 40840800.0, 960960.0, 16380.0, 182.0, 1.0 };
    const double theta13 = 5.371920351148152;
    if (is_array(args[0]) && as_arr(args[0])->rows != as_arr(args[0])->cols)
        runtime_error(I, "expm: matrix must be square (got %ux%u)", as_arr(args[0])->rows, as_arr(args[0])->cols);
    uint32_t n, nc; bool ro;
    Cplx *A = mat_planes(I, args[0], &n, &nc, &ro, "expm");
    if (n == 0) { free(A); return val_array(ELT_FLOAT, 0, 0); }
    size_t nn = (size_t)n * n;
    double norm1 = 0;
    for (uint32_t j = 0; j < n; j++) {
        double col = 0;
        for (uint32_t i = 0; i < n; i++) col += hypot(A[(size_t)i * n + j].re, A[(size_t)i * n + j].im);
        if (col > norm1) norm1 = col;
    }
    int s = 0;
    if (norm1 > theta13) {
        s = (int)ceil(log2(norm1 / theta13));
        if (s > 1023) { free(A); runtime_error(I, "expm: the matrix is too large in norm (%g) for its exponential to be a number", norm1); }
        double f = ldexp(1.0, -s);
        for (size_t q = 0; q < nn; q++) { A[q].re *= f; A[q].im *= f; }
    }
    Cplx *A2 = malloc(nn * sizeof *A2), *A4 = malloc(nn * sizeof *A4), *A6 = malloc(nn * sizeof *A6);
    Cplx *W  = malloc(nn * sizeof *W),  *U  = malloc(nn * sizeof *U),  *V  = malloc(nn * sizeof *V);
    if (!A2 || !A4 || !A6 || !W || !U || !V) abort();
    z_mul(A, A, A2, n); z_mul(A2, A2, A4, n); z_mul(A2, A4, A6, n);
#define COMB(dst, c6, c4, c2) for (size_t q = 0; q < nn; q++) { \
        (dst)[q].re = (c6) * A6[q].re + (c4) * A4[q].re + (c2) * A2[q].re; \
        (dst)[q].im = (c6) * A6[q].im + (c4) * A4[q].im + (c2) * A2[q].im; }
    COMB(W, b[13], b[11], b[9]);                      /* U = A (A6 W + b7 A6 + b5 A4 + b3 A2 + b1 I) */
    z_mul(A6, W, V, n);
    COMB(W, b[7], b[5], b[3]);
    for (size_t q = 0; q < nn; q++) { W[q].re += V[q].re; W[q].im += V[q].im; }
    for (uint32_t i = 0; i < n; i++) W[(size_t)i * n + i].re += b[1];
    z_mul(A, W, U, n);
    COMB(W, b[12], b[10], b[8]);                      /* V = A6 W + b6 A6 + b4 A4 + b2 A2 + b0 I */
    z_mul(A6, W, V, n);
    COMB(W, b[6], b[4], b[2]);
#undef COMB
    for (size_t q = 0; q < nn; q++) { V[q].re += W[q].re; V[q].im += W[q].im; }
    for (uint32_t i = 0; i < n; i++) V[(size_t)i * n + i].re += b[0];
    for (size_t q = 0; q < nn; q++) {                 /* (V - U) R = (V + U) */
        Cplx u = U[q], v = V[q];
        W[q] = (Cplx){ v.re - u.re, v.im - u.im };
        A2[q] = (Cplx){ v.re + u.re, v.im + u.im };
    }
    int bad = cozy_linalg()->solve(W, A2, n, n);      /* A2 becomes R */
    Cplx *R = A2, *T = A4;
    for (int i = 0; i < s && !bad; i++) { z_mul(R, R, T, n); Cplx *sw = R; R = T; T = sw; }
    Value out = bad ? val_null() : from_cplx(R, n, n, ro);
    free(A); free(A2); free(A4); free(A6); free(W); free(U); free(V);
    if (bad) runtime_error(I, "expm: the Pade system was singular (this should not happen: report the matrix)");
    return out;
}

/* ---- elementwise math (scalar or array) --------------------------------- *
 * Transcendentals follow the numeric tower: real input that stays in the real
 * domain returns real; real input outside it (log of a negative, asin of |x|>1)
 * and complex input return complex, matching sqrt. Complex branches are hand-
 * rolled because <complex.h> would redefine `I`, which we use for Interp*. */
static const double NEU_PI = 3.14159265358979323846;

static Cplx c_expz(Cplx z)  { double e = exp(z.re); return (Cplx){ e*cos(z.im), e*sin(z.im) }; }
static Cplx c_logz(Cplx z)  { return (Cplx){ log(hypot(z.re, z.im)), atan2(z.im, z.re) }; }
static Cplx c_sinz(Cplx z)  { return (Cplx){ sin(z.re)*cosh(z.im),  cos(z.re)*sinh(z.im) }; }
static Cplx c_cosz(Cplx z)  { return (Cplx){ cos(z.re)*cosh(z.im), -sin(z.re)*sinh(z.im) }; }
static Cplx c_tanz(Cplx z)  { return c_div(c_sinz(z), c_cosz(z)); }
static Cplx c_sinhz(Cplx z) { return (Cplx){ sinh(z.re)*cos(z.im), cosh(z.re)*sin(z.im) }; }
static Cplx c_coshz(Cplx z) { return (Cplx){ cosh(z.re)*cos(z.im), sinh(z.re)*sin(z.im) }; }
static Cplx c_tanhz(Cplx z) { return c_div(c_sinhz(z), c_coshz(z)); }
static Cplx c_imul(Cplx z)  { return (Cplx){ -z.im, z.re }; }   /* i * z */
static Cplx c_asinz(Cplx z) {
    Cplx w = c_sqrtz(c_sub((Cplx){1,0}, c_mul(z, z)));          /* sqrt(1 - z^2) */
    Cplx L = c_logz(c_add(c_imul(z), w));
    return (Cplx){ L.im, -L.re };                               /* -i * log(...) */
}
static Cplx c_acosz(Cplx z) { Cplx s = c_asinz(z); return (Cplx){ NEU_PI*0.5 - s.re, -s.im }; }
static Cplx c_atanz(Cplx z) {
    Cplx iz = c_imul(z);
    Cplx d  = c_sub(c_logz(c_sub((Cplx){1,0}, iz)), c_logz(c_add((Cplx){1,0}, iz)));
    return (Cplx){ -d.im*0.5, d.re*0.5 };                       /* (i/2) * (...) */
}
static Cplx c_asinhz(Cplx z) { return c_logz(c_add(z, c_sqrtz(c_add(c_mul(z,z), (Cplx){1,0})))); }
static Cplx c_acoshz(Cplx z) { return c_logz(c_add(z, c_sqrtz(c_sub(c_mul(z,z), (Cplx){1,0})))); }
static Cplx c_atanhz(Cplx z) { return c_scale(0.5, c_logz(c_div(c_add((Cplx){1,0}, z), c_sub((Cplx){1,0}, z)))); }

/* What the functions below accept: a number, or an array of numbers. Their
 * scalar kernels end in as_double(v), which reads an Int or a Float and,
 * until 0.1.40, anything else as if it were one: sin("s"), sin(sin) and
 * sin of a record printed the pointer as a double, log(true) was -744.44,
 * floor([true, false]) was [0, 0]. (A Date is a double and passes, as it
 * always did. sqrt, abs and the real-only functions refuse for themselves.) */
static void want_numeric(Interp *I, const char *name, Value v)
{
    if (is_array(v)) {
        EltType e = as_arr(v)->elt;
        if (e == ELT_BOOL || e == ELT_STRING)
            runtime_error(I, "%s: expected numbers, got an array of %s", name,
                          e == ELT_BOOL ? "Bool" : "String");
        return;
    }
    if (is_num(v) || v.kind == VAL_DATE) return;
    runtime_error(I, "%s: expected a number, got %s", name, type_name(v.kind));
}

/* entire on the reals: real -> real, complex -> complex */
/* Each kernel's dual case applies the chain rule: f(x + dx eps) =
 * f(x) + dx f'(x) eps, with the derivative expression dexpr in x. */
#define ENTIRE_UNARY(name, rfn, cfn, dexpr, d2expr)                                   \
    static Value sc_##name(Interp *I, Value v) { (void)I;                             \
        if (v.kind == VAL_COMPLEX) { Cplx r = cfn(v.as.z); return val_complex(r.re, r.im); } \
        if (v.kind == VAL_DUAL) { double x = v.as.d.v, dx = v.as.d.e;                 \
            return val_dual(rfn(x), dx * (dexpr)); }                                  \
        if (v.kind == VAL_HDUAL) { double x = v.as.h.v;                               \
            HDual r = hd_chain(v.as.h, rfn(x), (dexpr), (d2expr));                    \
            return val_hdual(r.v, r.e1, r.e2, r.e12); }                               \
        return val_float(rfn(as_double(v))); }                                        \
    static bool rk_##name(const double *in, double *o, size_t n) {                    \
        for (size_t k = 0; k < n; k++) o[k] = rfn(in[k]);                             \
        return true; }                                                                \
    static bool dk_##name(Interp *I, const Dual *in, Dual *o, size_t n) { (void)I;    \
        for (size_t k = 0; k < n; k++) { double x = in[k].v, dx = in[k].e;            \
            o[k] = (Dual){ rfn(x), dx * (dexpr) }; }                                  \
        return true; }                                                                \
    static bool hk_##name(Interp *I, const HDual *in, HDual *o, size_t n) { (void)I;  \
        for (size_t k = 0; k < n; k++) { double x = in[k].v;                          \
            o[k] = hd_chain(in[k], rfn(x), (dexpr), (d2expr)); }                      \
        return true; }                                                                \
    static Value bi_##name(Interp *I, Value *a, uint32_t n) { (void)n; want_numeric(I, #name, a[0]);          \
        return map_real(I, a[0], sc_##name, rk_##name, true, dk_##name, hk_##name); }
ENTIRE_UNARY(exp,   exp,   c_expz,   exp(x),  exp(x))
ENTIRE_UNARY(sin,   sin,   c_sinz,   cos(x),  -sin(x))
ENTIRE_UNARY(cos,   cos,   c_cosz,   -sin(x), -cos(x))
ENTIRE_UNARY(tan,   tan,   c_tanz,   1.0 / (cos(x) * cos(x)), 2.0 * tan(x) / (cos(x) * cos(x)))
ENTIRE_UNARY(sinh,  sinh,  c_sinhz,  cosh(x), sinh(x))
ENTIRE_UNARY(cosh,  cosh,  c_coshz,  sinh(x), cosh(x))
ENTIRE_UNARY(tanh,  tanh,  c_tanhz,  1.0 - tanh(x) * tanh(x), -2.0 * tanh(x) * (1.0 - tanh(x) * tanh(x)))
ENTIRE_UNARY(atan,  atan,  c_atanz,  1.0 / (1.0 + x * x), -2.0 * x / ((1.0 + x * x) * (1.0 + x * x)))
ENTIRE_UNARY(asinh, asinh, c_asinhz, 1.0 / sqrt(x * x + 1.0), -x / pow(x * x + 1.0, 1.5))
#undef ENTIRE_UNARY

/* tower: real in domain -> real; real out of domain or complex -> complex.
 * NaN is not "out of domain": it is missing data (entry 15) and stays a real
 * NaN, so one missing cell never turns a whole real array complex. */
#define TOWER_UNARY(name, rfn, cfn, indomain, dexpr, d2expr)                          \
    static Value sc_##name(Interp *I, Value v) {                                      \
        if (v.kind == VAL_COMPLEX) { Cplx r = cfn(v.as.z); return val_complex(r.re, r.im); } \
        if (v.kind == VAL_DUAL || v.kind == VAL_HDUAL) {                              \
            double x = v.kind == VAL_DUAL ? v.as.d.v : v.as.h.v;                      \
            if (!(indomain) && !isnan(x))                                             \
                runtime_error(I, #name ": dual input outside the real domain "        \
                                 "(the result would be complex, and dual and "        \
                                 "complex do not mix)");                              \
            if (v.kind == VAL_DUAL) return val_dual(rfn(x), v.as.d.e * (dexpr));      \
            HDual r = hd_chain(v.as.h, rfn(x), (dexpr), (d2expr));                    \
            return val_hdual(r.v, r.e1, r.e2, r.e12); }                               \
        double x = as_double(v);                                                      \
        if ((indomain) || isnan(x)) return val_float(rfn(x));                         \
        Cplx r = cfn((Cplx){ x, 0.0 }); return val_complex(r.re, r.im); }             \
    static bool rk_##name(const double *in, double *o, size_t n) {                    \
        for (size_t k = 0; k < n; k++) { double x = in[k];                            \
            if (!((indomain) || isnan(x))) return false;      /* complex: not here */ \
            o[k] = rfn(x); }                                                          \
        return true; }                                                                \
    static bool dk_##name(Interp *I, const Dual *in, Dual *o, size_t n) { (void)I;    \
        for (size_t k = 0; k < n; k++) { double x = in[k].v;                          \
            if (!(indomain) && !isnan(x)) return false;   /* the general path raises */ \
            o[k] = (Dual){ rfn(x), in[k].e * (dexpr) }; }                             \
        return true; }                                                                \
    static bool hk_##name(Interp *I, const HDual *in, HDual *o, size_t n) { (void)I;  \
        for (size_t k = 0; k < n; k++) { double x = in[k].v;                          \
            if (!(indomain) && !isnan(x)) return false;                               \
            o[k] = hd_chain(in[k], rfn(x), (dexpr), (d2expr)); }                      \
        return true; }                                                                \
    static Value bi_##name(Interp *I, Value *a, uint32_t n) { (void)n; want_numeric(I, #name, a[0]);          \
        return map_real(I, a[0], sc_##name, rk_##name, true, dk_##name, hk_##name); }
TOWER_UNARY(log,   log,   c_logz,   x >= 0.0,             1.0 / x,               -1.0 / (x * x))
TOWER_UNARY(asin,  asin,  c_asinz,  x >= -1.0 && x <= 1.0, 1.0 / sqrt(1.0 - x * x),  x / pow(1.0 - x * x, 1.5))
TOWER_UNARY(acos,  acos,  c_acosz,  x >= -1.0 && x <= 1.0, -1.0 / sqrt(1.0 - x * x), -x / pow(1.0 - x * x, 1.5))
TOWER_UNARY(acosh, acosh, c_acoshz, x >= 1.0,              1.0 / sqrt(x * x - 1.0),  -x / pow(x * x - 1.0, 1.5))
TOWER_UNARY(atanh, atanh, c_atanhz, x > -1.0 && x < 1.0,   1.0 / (1.0 - x * x),      2.0 * x / ((1.0 - x * x) * (1.0 - x * x)))
#undef TOWER_UNARY

/* log base b via the tower-aware natural log */
#define LOGB_UNARY(name, base)                                                        \
    static Value sc_##name(Interp *I, Value v) { (void)I; double l = log((double)base);\
        if (v.kind == VAL_COMPLEX) { Cplx r = c_logz(v.as.z); return val_complex(r.re/l, r.im/l); } \
        if (v.kind == VAL_DUAL) { double x = v.as.d.v, dx = v.as.d.e;                 \
            if (x < 0.0) runtime_error(I, #name ": dual input outside the real domain "\
                                          "(dual and complex do not mix)");           \
            return val_dual(log(x)/l, dx / (x * l)); }                                \
        if (v.kind == VAL_HDUAL) { double x = v.as.h.v;                               \
            if (x < 0.0) runtime_error(I, #name ": dual input outside the real domain "\
                                          "(dual and complex do not mix)");           \
            HDual r = hd_chain(v.as.h, log(x)/l, 1.0/(x*l), -1.0/(x*x*l));            \
            return val_hdual(r.v, r.e1, r.e2, r.e12); }                               \
        double x = as_double(v);                                                      \
        if (!(x < 0.0)) return val_float(log(x)/l);   /* NaN stays real */            \
        Cplx r = c_logz((Cplx){ x, 0.0 }); return val_complex(r.re/l, r.im/l); }       \
    static bool rk_##name(const double *in, double *o, size_t n) { double l = log((double)base); \
        for (size_t k = 0; k < n; k++) { double x = in[k];                            \
            if (x < 0.0) return false;                                                \
            o[k] = log(x)/l; }                                                        \
        return true; }                                                                \
    static bool dk_##name(Interp *I, const Dual *in, Dual *o, size_t n) { (void)I; double l = log((double)base); \
        for (size_t k = 0; k < n; k++) { double x = in[k].v, dx = in[k].e;            \
            if (x < 0.0) return false;                    /* the general path raises */ \
            o[k] = (Dual){ log(x)/l, dx / (x * l) }; }                                \
        return true; }                                                                \
    static bool hk_##name(Interp *I, const HDual *in, HDual *o, size_t n) { (void)I; double l = log((double)base); \
        for (size_t k = 0; k < n; k++) { double x = in[k].v;                          \
            if (x < 0.0) return false;                                                \
            o[k] = hd_chain(in[k], log(x)/l, 1.0/(x*l), -1.0/(x*x*l)); }              \
        return true; }                                                                \
    static Value bi_##name(Interp *I, Value *a, uint32_t n) { (void)n; want_numeric(I, #name, a[0]);          \
        return map_real(I, a[0], sc_##name, rk_##name, true, dk_##name, hk_##name); }
LOGB_UNARY(log10, 10.0)
LOGB_UNARY(log2,   2.0)
#undef LOGB_UNARY

/* rounding: real or (componentwise) complex; Int passes through unchanged */
#define ROUND_UNARY(name, rfn)                                                        \
    static Value sc_##name(Interp *I, Value v) { (void)I;                             \
        if (v.kind == VAL_COMPLEX) return val_complex(rfn(v.as.z.re), rfn(v.as.z.im)); \
        if (v.kind == VAL_DUAL) return val_dual(rfn(v.as.d.v), 0.0);   /* locally constant */ \
        if (v.kind == VAL_HDUAL) return val_hdual(rfn(v.as.h.v), 0.0, 0.0, 0.0);      \
        if (v.kind == VAL_INT) return v;                                              \
        double r0 = rfn(as_double(v));                                                \
        return val_float(r0 == 0.0 ? 0.0 : r0); }   /* canonical zero: gemm can
            leave -1e-17 where the boxed loop left +0, and round(-eps) must
            not print -0 (the 05_decomp golden that caught this) */                                        \
    static bool rk_##name(const double *in, double *o, size_t n) {                    \
        for (size_t k = 0; k < n; k++) { double r0 = rfn(in[k]); o[k] = r0 == 0.0 ? 0.0 : r0; } \
        return true; }                                                                \
    static bool dk_##name(Interp *I, const Dual *in, Dual *o, size_t n) { (void)I;    \
        for (size_t k = 0; k < n; k++) o[k] = (Dual){ rfn(in[k].v), 0.0 };            \
        return true; }                                                                \
    static bool hk_##name(Interp *I, const HDual *in, HDual *o, size_t n) { (void)I;  \
        for (size_t k = 0; k < n; k++) o[k] = (HDual){ rfn(in[k].v), 0.0, 0.0, 0.0 }; \
        return true; }                                                                \
    static Value bi_##name(Interp *I, Value *a, uint32_t n) { (void)n; want_numeric(I, #name, a[0]);          \
        return map_real(I, a[0], sc_##name, rk_##name, false, dk_##name, hk_##name); }
ROUND_UNARY(floor, floor)
ROUND_UNARY(ceil,  ceil)
ROUND_UNARY(round, round)
ROUND_UNARY(trunc, trunc)
#undef ROUND_UNARY

/* real-domain only (error on complex) */
static double digamma_d(Interp *I, double x);          /* defined with the special functions */
static const double AD_2_SQRTPI = 1.1283791670955126;  /* 2/sqrt(pi): d/dx erf */
#define REAL_ONLY(name, rfn, dexpr, d2expr)                                           \
    static Value sc_##name(Interp *I, Value v) {                                      \
        if (v.kind == VAL_DUAL) { double x = v.as.d.v, dx = v.as.d.e;                 \
            return val_dual(rfn(x), dx * (dexpr)); }                                  \
        if (v.kind == VAL_HDUAL) { double x = v.as.h.v;                               \
            HDual r = hd_chain(v.as.h, rfn(x), (dexpr), (d2expr));                    \
            return val_hdual(r.v, r.e1, r.e2, r.e12); }                               \
        if (v.kind == VAL_INT || v.kind == VAL_FLOAT) return val_float(rfn(as_double(v))); \
        runtime_error(I, #name ": expected a real number, got %s", type_name(v.kind)); } \
    static bool rk_##name(const double *in, double *o, size_t n) {                    \
        for (size_t k = 0; k < n; k++) o[k] = rfn(in[k]);                             \
        return true; }                                                                \
    static bool dk_##name(Interp *I, const Dual *in, Dual *o, size_t n) { (void)I;    \
        for (size_t k = 0; k < n; k++) { double x = in[k].v, dx = in[k].e;            \
            o[k] = (Dual){ rfn(x), dx * (dexpr) }; }                                  \
        return true; }                                                                \
    static bool hk_##name(Interp *I, const HDual *in, HDual *o, size_t n) { (void)I;  \
        for (size_t k = 0; k < n; k++) { double x = in[k].v;                          \
            o[k] = hd_chain(in[k], rfn(x), (dexpr), (d2expr)); }                      \
        return true; }                                                                \
    static Value bi_##name(Interp *I, Value *a, uint32_t n) { (void)n;                \
        return map_real(I, a[0], sc_##name, rk_##name, true, dk_##name, hk_##name); }
#define HD_NO_D2(name) (runtime_error(I, #name ": second derivative needs trigamma, " \
        "which is not implemented — docket residue"), 0.0)
REAL_ONLY(cbrt,   cbrt,   1.0 / (3.0 * cbrt(x) * cbrt(x)), -2.0 / (9.0 * x * cbrt(x) * cbrt(x)))
REAL_ONLY(gamma,  tgamma, tgamma(x) * digamma_d(I, x), HD_NO_D2(gamma))
REAL_ONLY(lgamma, lgamma, digamma_d(I, x), HD_NO_D2(lgamma))
REAL_ONLY(erf,    erf,    AD_2_SQRTPI * exp(-x * x), -2.0 * x * AD_2_SQRTPI * exp(-x * x))
REAL_ONLY(erfc,   erfc,   -AD_2_SQRTPI * exp(-x * x), 2.0 * x * AD_2_SQRTPI * exp(-x * x))
#undef REAL_ONLY

/* ---- special functions (real domain, elementwise via map_unary/map_binary) ---- */
static Value map_binary(Interp *I, Value a, Value b, Value (*f)(Interp *, Value, Value));

static double want_real(Interp *I, Value v, const char *who)
{
    if (v.kind != VAL_INT && v.kind != VAL_FLOAT)
        runtime_error(I, "%s: expected a real number, got %s", who, type_name(v.kind));
    return as_double(v);
}

/* Regularized lower incomplete gamma P(a, x): series for x < a+1, else
 * 1 - continued fraction for Q (Lentz). Numerical Recipes structure. */
static double gammainc_P(Interp *I, double x, double a)
{
    if (x < 0.0 || a <= 0.0) runtime_error(I, "gammainc: requires x >= 0 and a > 0");
    if (x == 0.0) return 0.0;
    double lg = lgamma(a);
    if (x < a + 1.0) {                       /* series: P = e^{-x} x^a / Gamma(a) * sum */
        double ap = a, sum = 1.0 / a, del = sum;
        for (int i = 0; i < 500; i++) {
            ap += 1.0; del *= x / ap; sum += del;
            if (fabs(del) < fabs(sum) * 1e-16) break;
        }
        return sum * exp(-x + a * log(x) - lg);
    }
    double b = x + 1.0 - a, c = 1e300, d = 1.0 / b, h = d;   /* Lentz for Q */
    for (int i = 1; i < 500; i++) {
        double an = -i * (i - a);
        b += 2.0;
        d = an * d + b; if (fabs(d) < 1e-300) d = 1e-300;
        c = b + an / c; if (fabs(c) < 1e-300) c = 1e-300;
        d = 1.0 / d;
        double del = d * c; h *= del;
        if (fabs(del - 1.0) < 1e-16) break;
    }
    return 1.0 - exp(-x + a * log(x) - lg) * h;
}

/* Regularized incomplete beta I_x(a, b): Lentz continued fraction with the
 * symmetry I_x(a,b) = 1 - I_{1-x}(b,a) for convergence. */
static double betacf(double x, double a, double b)
{
    double qab = a + b, qap = a + 1.0, qam = a - 1.0;
    double c = 1.0, d = 1.0 - qab * x / qap;
    if (fabs(d) < 1e-300) d = 1e-300;
    d = 1.0 / d;
    double h = d;
    for (int m = 1; m <= 500; m++) {
        int m2 = 2 * m;
        double aa = m * (b - m) * x / ((qam + m2) * (a + m2));
        d = 1.0 + aa * d; if (fabs(d) < 1e-300) d = 1e-300;
        c = 1.0 + aa / c; if (fabs(c) < 1e-300) c = 1e-300;
        d = 1.0 / d; h *= d * c;
        aa = -(a + m) * (qab + m) * x / ((a + m2) * (qap + m2));
        d = 1.0 + aa * d; if (fabs(d) < 1e-300) d = 1e-300;
        c = 1.0 + aa / c; if (fabs(c) < 1e-300) c = 1e-300;
        d = 1.0 / d;
        double del = d * c; h *= del;
        if (fabs(del - 1.0) < 1e-16) break;
    }
    return h;
}
static double betainc_I(Interp *I, double x, double a, double b)
{
    if (a <= 0.0 || b <= 0.0) runtime_error(I, "betainc: requires a > 0 and b > 0");
    if (x < 0.0 || x > 1.0)   runtime_error(I, "betainc: requires 0 <= x <= 1");
    if (x == 0.0) return 0.0;
    if (x == 1.0) return 1.0;
    double front = exp(lgamma(a + b) - lgamma(a) - lgamma(b)
                       + a * log(x) + b * log(1.0 - x));
    if (x < (a + 1.0) / (a + b + 2.0)) return front * betacf(x, a, b) / a;
    return 1.0 - front * betacf(1.0 - x, b, a) / b;
}

/* Normal quantile: Acklam's rational approximation refined by one Halley
 * step against erfc, giving ~1e-15 accuracy across (0, 1). */
static double norminv_d(Interp *I, double p)
{
    if (p < 0.0 || p > 1.0) runtime_error(I, "norminv: requires 0 <= p <= 1");
    if (p == 0.0) return -INFINITY;
    if (p == 1.0) return  INFINITY;
    static const double A[] = { -3.969683028665376e+01,  2.209460984245205e+02,
        -2.759285104469687e+02,  1.383577518672690e+02, -3.066479806614716e+01,
         2.506628277459239e+00 };
    static const double B[] = { -5.447609879822406e+01,  1.615858368580409e+02,
        -1.556989798598866e+02,  6.680131188771972e+01, -1.328068155288572e+01 };
    static const double C[] = { -7.784894002430293e-03, -3.223964580411365e-01,
        -2.400758277161838e+00, -2.549732539343734e+00,  4.374664141464968e+00,
         2.938163982698783e+00 };
    static const double D[] = {  7.784695709041462e-03,  3.224671290700398e-01,
         2.445134137142996e+00,  3.754408661907416e+00 };
    double q, r, xx;
    if (p < 0.02425) {
        q = sqrt(-2.0 * log(p));
        xx = (((((C[0]*q+C[1])*q+C[2])*q+C[3])*q+C[4])*q+C[5]) /
             ((((D[0]*q+D[1])*q+D[2])*q+D[3])*q+1.0);
    } else if (p <= 0.97575) {
        q = p - 0.5; r = q * q;
        xx = (((((A[0]*r+A[1])*r+A[2])*r+A[3])*r+A[4])*r+A[5])*q /
             (((((B[0]*r+B[1])*r+B[2])*r+B[3])*r+B[4])*r+1.0);
    } else {
        q = sqrt(-2.0 * log(1.0 - p));
        xx = -(((((C[0]*q+C[1])*q+C[2])*q+C[3])*q+C[4])*q+C[5]) /
              ((((D[0]*q+D[1])*q+D[2])*q+D[3])*q+1.0);
    }
    double e = 0.5 * erfc(-xx / M_SQRT2) - p;                 /* one Halley step */
    double u = e * sqrt(2.0 * M_PI) * exp(xx * xx / 2.0);
    return xx - u / (1.0 + xx * u / 2.0);
}

/* Digamma psi(x): reflection for x < 0.5, recurrence up to x >= 6,
 * then the asymptotic series. */
static double digamma_d(Interp *I, double x)
{
    if (x <= 0.0 && x == floor(x)) runtime_error(I, "digamma: pole at non-positive integer");
    double result = 0.0;
    if (x < 0.5) {                            /* psi(x) = psi(1-x) - pi*cot(pi*x) */
        result -= M_PI / tan(M_PI * x);
        x = 1.0 - x;
    }
    while (x < 10.0) { result -= 1.0 / x; x += 1.0; }
    double inv = 1.0 / x, inv2 = inv * inv;
    result += log(x) - 0.5 * inv
            - inv2 * (1.0/12.0 - inv2 * (1.0/120.0 - inv2 * (1.0/252.0
              - inv2 * (1.0/240.0 - inv2 * (1.0/132.0)))));
    return result;
}

static Value sc_digamma(Interp *I, Value v) { return val_float(digamma_d(I, want_real(I, v, "digamma"))); }
static Value bi_digamma(Interp *I, Value *a, uint32_t n) { (void)n; return map_unary(I, a[0], sc_digamma); }

static Value sc_norminv(Interp *I, Value v) { return val_float(norminv_d(I, want_real(I, v, "norminv"))); }
static Value bi_norminv(Interp *I, Value *a, uint32_t n) { (void)n; return map_unary(I, a[0], sc_norminv); }

static Value sc_lbeta(Interp *I, Value a, Value b)
{
    double x = want_real(I, a, "lbeta"), y = want_real(I, b, "lbeta");
    if (x <= 0.0 || y <= 0.0) runtime_error(I, "lbeta: requires a > 0 and b > 0");
    return val_float(lgamma(x) + lgamma(y) - lgamma(x + y));
}
static Value bi_lbeta(Interp *I, Value *a, uint32_t n) { (void)n; return map_binary(I, a[0], a[1], sc_lbeta); }
static Value sc_beta(Interp *I, Value a, Value b)
{
    Value l = sc_lbeta(I, a, b);
    return val_float(exp(l.as.f));
}
static Value bi_beta(Interp *I, Value *a, uint32_t n) { (void)n; return map_binary(I, a[0], a[1], sc_beta); }

static Value sc_gammainc(Interp *I, Value xv, Value av)
{
    return val_float(gammainc_P(I, want_real(I, xv, "gammainc"), want_real(I, av, "gammainc")));
}
static Value bi_gammainc(Interp *I, Value *a, uint32_t n) { (void)n; return map_binary(I, a[0], a[1], sc_gammainc); }

/* betainc(x, a, b): 3-arg — x may be an array; a, b are real scalars. */
static Value bi_betainc(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    double a = want_real(I, args[1], "betainc"), b = want_real(I, args[2], "betainc");
    Value xv = args[0];
    if (is_num(xv)) return val_float(betainc_I(I, want_real(I, xv, "betainc"), a, b));
    if (!is_array(xv)) runtime_error(I, "betainc: expected a real x, got %s", type_name(xv.kind));
    ArrObj *xa = as_arr(xv);
    if (xa->elt == ELT_COMPLEX) runtime_error(I, "betainc: expected real x");
    if (xa->elt == ELT_STRING) runtime_error(I, "betainc: undefined for strings");
    if (xa->elt != ELT_INT && xa->elt != ELT_FLOAT)
        runtime_error(I, "betainc: expected real x, got %s elements", elt_name(xa->elt));
    size_t nn = (size_t)xa->rows * xa->cols;
    /* betainc_I's own refusals, made before the result is allocated (0.1.73:
     * an x outside [0, 1] in the middle of the array left it behind) */
    if (a <= 0.0 || b <= 0.0) runtime_error(I, "betainc: requires a > 0 and b > 0");
    for (size_t k = 0; k < nn; k++) {
        double x = as_double(arr_get(xa, k));
        if (x < 0.0 || x > 1.0) runtime_error(I, "betainc: requires 0 <= x <= 1");
    }
    Value out = val_array(ELT_FLOAT, xa->rows, xa->cols);
    for (size_t k = 0; k < nn; k++)
        ((double *)as_arr(out)->data)[k] = betainc_I(I, as_double(arr_get(xa, k)), a, b);
    return out;
}

/* Bessel J_n / Y_n: integer order n (scalar), elementwise over x. */
enum { BESSEL_MAX = 1000000 };            /* the recurrence takes a step for each, and cannot be interrupted */
static Value sc_besselj(Interp *I, Value nv, Value xv)
{
    double nd = want_real(I, nv, "besselj");
    if (nd != floor(nd)) runtime_error(I, "besselj: order must be an integer");
    if (fabs(nd) > BESSEL_MAX) runtime_error(I, "besselj: order too large (limit %d)", BESSEL_MAX);
    return val_float(jn((int)nd, want_real(I, xv, "besselj")));
}
static Value bi_besselj(Interp *I, Value *a, uint32_t n) { (void)n; return map_binary(I, a[0], a[1], sc_besselj); }
static Value sc_bessely(Interp *I, Value nv, Value xv)
{
    double nd = want_real(I, nv, "bessely");
    if (nd != floor(nd)) runtime_error(I, "bessely: order must be an integer");
    if (fabs(nd) > BESSEL_MAX) runtime_error(I, "bessely: order too large (limit %d)", BESSEL_MAX);
    double x = want_real(I, xv, "bessely");
    if (x <= 0.0) runtime_error(I, "bessely: requires x > 0");
    return val_float(yn((int)nd, x));
}
static Value bi_bessely(Interp *I, Value *a, uint32_t n) { (void)n; return map_binary(I, a[0], a[1], sc_bessely); }

/* Kronecker product: (m x n) kron (p x q) -> (mp x nq), any numeric element types. */
static Value bi_kron(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value av = args[0], bv = args[1];
    if (is_num(av) && is_num(bv)) return scalar_arith_k(I, AR_MUL, numify(av), numify(bv));
    if (is_num(av)) return map_binary(I, av, bv, fold_mul);   /* scalar (x) B == scaling */
    if (is_num(bv)) return map_binary(I, av, bv, fold_mul);
    if (!is_array(av) || !is_array(bv))
        runtime_error(I, "kron: expected numeric arrays");
    ArrObj *A = as_arr(av), *B = as_arr(bv);
    uint64_t R = (uint64_t)A->rows * B->rows, C = (uint64_t)A->cols * B->cols;
    if (R > 100000000ULL || C > 100000000ULL || R * C > 100000000ULL)
        runtime_error(I, "kron: result too large (%llux%llu)", (unsigned long long)R, (unsigned long long)C);
    size_t cells = (size_t)(R * C);
    Value *volatile tmp = malloc((cells ? cells : 1) * sizeof *tmp);
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    volatile size_t done = 0;
    if (setjmp(I->jmp)) array_build_abort(I, tmp, done, saved);
    for (size_t r = 0; r < R; r++) {                    /* output order: done stays exact */
        uint32_t i = (uint32_t)(r / B->rows), k = (uint32_t)(r % B->rows);
        for (size_t cc = 0; cc < C; cc++) {
            uint32_t j = (uint32_t)(cc / B->cols), l = (uint32_t)(cc % B->cols);
            Value aij = numify(arr_get(A, (size_t)i * A->cols + j));
            Value bkl = numify(arr_get(B, (size_t)k * B->cols + l));
            tmp[r * C + cc] = scalar_arith_k(I, AR_MUL, aij, bkl);
            done = r * C + cc + 1;
        }
    }
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    Value out = pack_array(tmp, cells, (uint32_t)R, (uint32_t)C);
    free(tmp);
    return out;
}

static Value sc_sign(Interp *I, Value v) { (void)I;
    if (v.kind == VAL_INT)   return val_int((v.as.i > 0) - (v.as.i < 0));
    if (v.kind == VAL_FLOAT) { double x = v.as.f;                /* NaN has no sign */
        return val_float(isnan(x) ? x : (double)((x > 0) - (x < 0))); }
    if (v.kind == VAL_COMPLEX) { double m = hypot(v.as.z.re, v.as.z.im);
        return m == 0.0 ? val_complex(0, 0) : val_complex(v.as.z.re/m, v.as.z.im/m); }
    if (v.kind == VAL_DUAL) { double x = v.as.d.v;
        return val_dual(isnan(x) ? x : (double)((x > 0) - (x < 0)), 0.0); }   /* locally constant */
    if (v.kind == VAL_HDUAL) { double x = v.as.h.v;
        return val_hdual(isnan(x) ? x : (double)((x > 0) - (x < 0)), 0, 0, 0); }
    runtime_error(I, "sign: expected a number, got %s", type_name(v.kind)); }
static Value bi_sign(Interp *I, Value *a, uint32_t n) { (void)n; return map_unary(I, a[0], sc_sign); }

/* complex accessors (real numbers behave as z with a zero imaginary part) */
static Value sc_real(Interp *I, Value v) { (void)I;
    if (v.kind == VAL_COMPLEX)                       return val_float(v.as.z.re);
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT)    return v;
    if (v.kind == VAL_DUAL)                          return v;   /* duals are real-valued */
    if (v.kind == VAL_HDUAL)                         return v;
    runtime_error(I, "real: expected a number, got %s", type_name(v.kind)); }
static Value sc_imag(Interp *I, Value v) { (void)I;
    if (v.kind == VAL_COMPLEX)                       return val_float(v.as.z.im);
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT)    return val_float(0.0);
    if (v.kind == VAL_DUAL)                          return val_float(0.0);
    if (v.kind == VAL_HDUAL)                         return val_float(0.0);
    runtime_error(I, "imag: expected a number, got %s", type_name(v.kind)); }
static Value sc_conj(Interp *I, Value v) { (void)I;
    if (v.kind == VAL_COMPLEX)                       return val_complex(v.as.z.re, -v.as.z.im);
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT)    return v;
    if (v.kind == VAL_DUAL)                          return v;   /* conj is identity on reals */
    if (v.kind == VAL_HDUAL)                         return v;
    runtime_error(I, "conj: expected a number, got %s", type_name(v.kind)); }
static Value sc_angle(Interp *I, Value v) { (void)I;
    if (v.kind == VAL_COMPLEX)                       return val_float(atan2(v.as.z.im, v.as.z.re));
    if (v.kind == VAL_INT || v.kind == VAL_FLOAT)    return val_float(atan2(0.0, as_double(v)));
    runtime_error(I, "angle: expected a number, got %s", type_name(v.kind)); }
static Value bi_real (Interp *I, Value *a, uint32_t n) { (void)n; return map_unary(I, a[0], sc_real); }
static Value bi_imag (Interp *I, Value *a, uint32_t n) { (void)n; return map_unary(I, a[0], sc_imag); }
static Value bi_conj (Interp *I, Value *a, uint32_t n) { (void)n; return map_unary(I, a[0], sc_conj); }
static Value bi_angle(Interp *I, Value *a, uint32_t n) { (void)n; return map_unary(I, a[0], sc_angle); }

/* binary elementwise (broadcasts array/scalar like the arithmetic ops) */
static Value sc_min(Interp *I, Value a, Value b);
static Value sc_max(Interp *I, Value a, Value b);
static Value map_binary(Interp *I, Value a, Value b, Value (*f)(Interp *, Value, Value))
{
    /* (until 0.1.79 this spoke for all fifteen callers: atan2(1, "a") was
     * refused as "min/max: undefined for strings". The others say their own.) */
    if ((f == sc_min || f == sc_max)
        && (a.kind == VAL_STRING || b.kind == VAL_STRING
            || (is_array(a) && as_arr(a)->elt == ELT_STRING)
            || (is_array(b) && as_arr(b)->elt == ELT_STRING)))
        runtime_error(I, "min/max: undefined for strings");
    if (!is_array(a) && !is_array(b)) return f(I, a, b);
    bool aa, ba; uint32_t rows, cols;
    ew_dims(I, a, b, &aa, &ba, &rows, &cols);
    size_t nn = (size_t)rows * cols;
    Value *volatile tmp = nn ? malloc(nn * sizeof *tmp) : nullptr;
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    volatile size_t done = 0;
    if (setjmp(I->jmp)) array_build_abort(I, tmp, done, saved);
    for (size_t k = 0; k < nn; k++) {
        Value av = aa ? arr_get(as_arr(a), k) : a;
        Value bv = ba ? arr_get(as_arr(b), k) : b;
        tmp[k] = f(I, av, bv); done = k + 1;
    }
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    Value r = pack_array(tmp, nn, rows, cols);
    free(tmp);
    return r;
}
/* a real number, or a date (its days: mod(d, 7) has always worked) */
static bool is_real_scalar(Value v) { return v.kind == VAL_INT || v.kind == VAL_FLOAT || v.kind == VAL_DATE; }
/* A smooth function of two real arguments at dual or hyper-dual numbers
 * (0.1.79: atan2 and hypot refused them until fsolve met an angle): its
 * value g, first partials ga, gb, and second partials gaa, gab, gbb. */
static bool is_dualish(Value v) { return v.kind == VAL_DUAL || v.kind == VAL_HDUAL; }
static bool dual2_ok(Value v) { return is_dualish(v) || v.kind == VAL_INT || v.kind == VAL_FLOAT; }
static Value dual2(Interp *I, Value a, Value b, double g, double ga, double gb, double gaa, double gab, double gbb)
{
    if (a.kind == VAL_HDUAL || b.kind == VAL_HDUAL) {
        if (a.kind == VAL_DUAL || b.kind == VAL_DUAL)
            runtime_error(I, "dual and hyper-dual do not mix — seed one kind: hdual(x, s1, s2) carries both directions");
        HDual x = as_hdual(a), y = as_hdual(b);
        return val_hdual(g, ga * x.e1 + gb * y.e1, ga * x.e2 + gb * y.e2,
                         ga * x.e12 + gb * y.e12 + gaa * x.e1 * x.e2 + gab * (x.e1 * y.e2 + x.e2 * y.e1) + gbb * y.e1 * y.e2);
    }
    Dual x = as_dual(a), y = as_dual(b);
    if (g_tape) { if (!isfinite(g)) g_tape->bad = true; return val_dual(g, tape_lin2(I, g_tape, ga, x.e, gb, y.e)); }
    return val_dual(g, ga * x.e + gb * y.e);
}
static Value sc_atan2(Interp *I, Value y, Value x) {
    if (y.kind == VAL_COMPLEX || x.kind == VAL_COMPLEX) runtime_error(I, "atan2: expected real numbers");
    if ((is_dualish(y) || is_dualish(x)) && dual2_ok(y) && dual2_ok(x)) {
        double yv = as_double(y), xv = as_double(x), r2 = xv * xv + yv * yv;
        return dual2(I, y, x, atan2(yv, xv), xv / r2, -yv / r2,
                     -2 * xv * yv / (r2 * r2), (yv * yv - xv * xv) / (r2 * r2), 2 * xv * yv / (r2 * r2));
    }
    if (!is_real_scalar(y) || !is_real_scalar(x))
        runtime_error(I, "atan2: expected real numbers, got %s", type_name((is_real_scalar(y) || is_dualish(y)) ? x.kind : y.kind));
    return val_float(atan2(as_double(y), as_double(x))); }
static Value sc_hypot(Interp *I, Value a, Value b) {
    if (a.kind == VAL_COMPLEX || b.kind == VAL_COMPLEX) runtime_error(I, "hypot: expected real numbers");
    if ((is_dualish(a) || is_dualish(b)) && dual2_ok(a) && dual2_ok(b)) {
        double av = as_double(a), bv = as_double(b), h = hypot(av, bv), h3 = h * h * h;
        return dual2(I, a, b, h, av / h, bv / h, bv * bv / h3, -av * bv / h3, av * av / h3);
    }
    if (!is_real_scalar(a) || !is_real_scalar(b))
        runtime_error(I, "hypot: expected real numbers, got %s", type_name((is_real_scalar(a) || is_dualish(a)) ? b.kind : a.kind));
    return val_float(hypot(as_double(a), as_double(b))); }
static Value sc_mod(Interp *I, Value a, Value b) {
    if (a.kind == VAL_COMPLEX || b.kind == VAL_COMPLEX) runtime_error(I, "mod: expected real numbers");
    if (a.kind == VAL_DUAL || b.kind == VAL_DUAL || a.kind == VAL_HDUAL || b.kind == VAL_HDUAL)
        runtime_error(I, "mod on dual is not supported (it would drop the derivative)");
    if (!is_real_scalar(a) || !is_real_scalar(b))
        runtime_error(I, "mod: expected real numbers, got %s", type_name(is_real_scalar(a) ? b.kind : a.kind));
    double x = as_double(a), y = as_double(b);
    double r = (y == 0.0) ? x : x - y * floor(x / y);
    if (a.kind == VAL_INT && b.kind == VAL_INT) return val_int((int64_t)llround(r));
    return val_float(r); }
static Value sc_rem(Interp *I, Value a, Value b) {
    if (a.kind == VAL_COMPLEX || b.kind == VAL_COMPLEX) runtime_error(I, "rem: expected real numbers");
    if (a.kind == VAL_DUAL || b.kind == VAL_DUAL || a.kind == VAL_HDUAL || b.kind == VAL_HDUAL)
        runtime_error(I, "rem on dual is not supported (it would drop the derivative)");
    if (!is_real_scalar(a) || !is_real_scalar(b))
        runtime_error(I, "rem: expected real numbers, got %s", type_name(is_real_scalar(a) ? b.kind : a.kind));
    double x = as_double(a), y = as_double(b);
    double r = (y == 0.0) ? nan("") : fmod(x, y);
    if (a.kind == VAL_INT && b.kind == VAL_INT && y != 0.0) return val_int((int64_t)r);
    return val_float(r); }
static Value bi_atan2(Interp *I, Value *a, uint32_t n) { (void)n; return map_binary(I, a[0], a[1], sc_atan2); }
static Value bi_hypot(Interp *I, Value *a, uint32_t n) { (void)n; return map_binary(I, a[0], a[1], sc_hypot); }
static Value bi_mod  (Interp *I, Value *a, uint32_t n) { (void)n; return map_binary(I, a[0], a[1], sc_mod); }
static Value bi_rem  (Interp *I, Value *a, uint32_t n) { (void)n; return map_binary(I, a[0], a[1], sc_rem); }

/* reductions over all elements */
static Value bi_min(Interp *I, Value *args, uint32_t n)
{
    if (n == 2 && is_omit(args[1])) return omit_call(I, bi_min, args, n);   /* skip the missing */
    if (n >= 3 && is_mask(args[0]))                   /* the dim form answers in numbers: of a mask that is all() (0.2.9) */
        runtime_error(I, "min: along a dimension a mask has all(m, dim) (float(x) makes numbers of a mask)");
    if (n == 4) {                                     /* min(A, [], dim, "omit") */
        if (!is_omit(args[3])) runtime_error(I, "min: the fourth argument can only be \"omit\"");
        if (!(is_array(args[1]) && (size_t)as_arr(args[1])->rows * as_arr(args[1])->cols == 0))
            runtime_error(I, "min: the dim form is min(A, [], dim) or min(A, [], dim, \"omit\")");
        return omit_dim_call(I, bi_min, args, 3, 2, 0, "min");
    }
    if (n == 3) {                                     /* min(A, [], dim): axis reduction */
        if (!(is_array(args[1]) && (size_t)as_arr(args[1])->rows * as_arr(args[1])->cols == 0))
            runtime_error(I, "min: the 3-argument form is min(A, [], dim)");
        if (!is_array(args[0])) runtime_error(I, "min: the dim form needs an array");
        if (as_arr(args[0])->elt == ELT_COMPLEX) runtime_error(I, "min: undefined for complex");
        return reduce_dim(I, as_arr(args[0]), dim_arg(I, args[2], "min"), val_null(), fold_min);
    }
    if (n == 2) {                                     /* a mask against numbers is a mix (0.2.9); two masks are not */
        if (is_mask(args[0]) != is_mask(args[1])) mask_refused(I, "min");
        return map_binary(I, args[0], args[1], sc_min);
    }
    Value v = args[0];
    if (is_num(v)) return value_retain(v);
    if (!is_array(v)) runtime_error(I, "min: expected an array or number");
    ArrObj *a = as_arr(v);
    if (a->elt == ELT_COMPLEX) runtime_error(I, "min: undefined for complex");
    if (a->elt == ELT_STRING) runtime_error(I, "min: undefined for strings");
    size_t nn = (size_t)a->rows * a->cols;
    if (nn == 0) runtime_error(I, "min: empty array");
    if (a->elt == ELT_FLOAT) {
        const double *d = (const double *)a->data;
        double best = d[0];
        if (isnan(best)) return val_float(best);
        for (size_t k = 1; k < nn; k++) {
            if (isnan(d[k])) return val_float(d[k]);  /* a missing element makes the answer missing */
            if (d[k] < best) best = d[k];
        }
        return val_float(best);
    }
    Value best = arr_get(a, 0);
    if (isnan(as_double(best))) return best;          /* a missing element makes the answer missing */
    for (size_t k = 1; k < nn; k++) {
        Value e = arr_get(a, k); double x = as_double(e);
        if (isnan(x)) return e;
        if (x < as_double(best)) best = e;
    }
    return best;
}
static Value bi_max(Interp *I, Value *args, uint32_t n)
{
    if (n == 2 && is_omit(args[1])) return omit_call(I, bi_max, args, n);   /* skip the missing */
    if (n >= 3 && is_mask(args[0]))
        runtime_error(I, "max: along a dimension a mask has any(m, dim) (float(x) makes numbers of a mask)");
    if (n == 4) {                                     /* max(A, [], dim, "omit") */
        if (!is_omit(args[3])) runtime_error(I, "max: the fourth argument can only be \"omit\"");
        if (!(is_array(args[1]) && (size_t)as_arr(args[1])->rows * as_arr(args[1])->cols == 0))
            runtime_error(I, "max: the dim form is max(A, [], dim) or max(A, [], dim, \"omit\")");
        return omit_dim_call(I, bi_max, args, 3, 2, 0, "max");
    }
    if (n == 3) {                                     /* max(A, [], dim): axis reduction */
        if (!(is_array(args[1]) && (size_t)as_arr(args[1])->rows * as_arr(args[1])->cols == 0))
            runtime_error(I, "max: the 3-argument form is max(A, [], dim)");
        if (!is_array(args[0])) runtime_error(I, "max: the dim form needs an array");
        if (as_arr(args[0])->elt == ELT_COMPLEX) runtime_error(I, "max: undefined for complex");
        return reduce_dim(I, as_arr(args[0]), dim_arg(I, args[2], "max"), val_null(), fold_max);
    }
    if (n == 2) {
        if (is_mask(args[0]) != is_mask(args[1])) mask_refused(I, "max");
        return map_binary(I, args[0], args[1], sc_max);
    }
    Value v = args[0];
    if (is_num(v)) return value_retain(v);
    if (!is_array(v)) runtime_error(I, "max: expected an array or number");
    ArrObj *a = as_arr(v);
    if (a->elt == ELT_COMPLEX) runtime_error(I, "max: undefined for complex");
    if (a->elt == ELT_STRING) runtime_error(I, "max: undefined for strings");
    size_t nn = (size_t)a->rows * a->cols;
    if (nn == 0) runtime_error(I, "max: empty array");
    if (a->elt == ELT_FLOAT) {
        const double *d = (const double *)a->data;
        double best = d[0];
        if (isnan(best)) return val_float(best);
        for (size_t k = 1; k < nn; k++) {
            if (isnan(d[k])) return val_float(d[k]);  /* a missing element makes the answer missing */
            if (d[k] > best) best = d[k];
        }
        return val_float(best);
    }
    Value best = arr_get(a, 0);
    if (isnan(as_double(best))) return best;          /* a missing element makes the answer missing */
    for (size_t k = 1; k < nn; k++) {
        Value e = arr_get(a, k); double x = as_double(e);
        if (isnan(x)) return e;
        if (x > as_double(best)) best = e;
    }
    return best;
}
/* ------------------------------------------------------------------ */
/* tic / toc                                                           */
/* ------------------------------------------------------------------ */

static double g_tic_when;
static bool   g_tic_set;

static double mono_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
static Value bi_tic(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)args; (void)n;
    g_tic_when = mono_now();
    g_tic_set = true;
    return val_null();
}
static Value bi_toc(Interp *I, Value *args, uint32_t n)
{
    (void)args; (void)n;
    if (!g_tic_set) runtime_error(I, "toc: no timer started (call tic first)");
    return val_float(mono_now() - g_tic_when);
}

/* ------------------------------------------------------------------ */
/* unique                                                              */
/* ------------------------------------------------------------------ */

static int i64_cmp(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

/* ---- sorting numbers as numbers --------------------------------------------
 * sort, unique, median and quantile used the C library's qsort, on boxed
 * Values or through a comparison function called for every pair. These sort
 * the doubles themselves, in the order that comparison defined: ascending,
 * NaNs last, and stable -- equal elements keep their order, and -0 equals
 * 0, so the two stay as they came. (The C standard does not promise that of
 * qsort; glibc's happens to be stable, macOS's is not. Here it is a
 * property of the language.)
 *
 * Short arrays: insertion sort in runs, merged bottom-up. Long ones: a
 * radix sort by bytes, least significant first, on a key that orders the
 * way the numbers do -- the bits of x + 0.0 (which is x, except that it
 * turns -0 into 0, so the two share a key) with the sign bit flipped for
 * positive numbers and every bit flipped for negative ones. NaNs are set
 * aside first and put back at the end, in order. */

#define DEFINE_MERGE_SORT(NAME, T, BEFORE)                                            \
    static void NAME(T *a, T *tmp, size_t n)                                          \
    {                                                                                 \
        enum { RUN = 24 };                                                            \
        for (size_t lo = 0; lo < n; lo += RUN) {                                      \
            size_t hi = lo + RUN < n ? lo + RUN : n;                                  \
            for (size_t i = lo + 1; i < hi; i++) {                                    \
                T x = a[i]; size_t j = i;                                             \
                while (j > lo && BEFORE(x, a[j - 1])) { a[j] = a[j - 1]; j--; }       \
                a[j] = x;                                                             \
            }                                                                         \
        }                                                                             \
        T *src = a, *dst = tmp;                                                       \
        for (size_t w = RUN; w < n; w *= 2) {                                         \
            for (size_t lo = 0; lo < n; lo += 2 * w) {                                \
                size_t mid = lo + w < n ? lo + w : n, hi = lo + 2 * w < n ? lo + 2 * w : n; \
                size_t i = lo, j = mid, k = lo;                                       \
                while (i < mid && j < hi) dst[k++] = BEFORE(src[j], src[i]) ? src[j++] : src[i++]; \
                while (i < mid) dst[k++] = src[i++];                                  \
                while (j < hi)  dst[k++] = src[j++];                                  \
            }                                                                         \
            T *t = src; src = dst; dst = t;                                           \
        }                                                                             \
        if (src != a) memcpy(a, src, n * sizeof(T));                                  \
    }
/* a sorts strictly before b: NaN after every number, NaNs equal among themselves */
#define DBL_BEFORE(a, b) (isnan(b) ? !isnan(a) : (a) < (b))
/* Ints are compared as sort always compared them, through their doubles */
#define INT_BEFORE(a, b) ((double)(a) < (double)(b))
DEFINE_MERGE_SORT(msort_doubles, double, DBL_BEFORE)
DEFINE_MERGE_SORT(msort_ints, int64_t, INT_BEFORE)

static inline uint64_t dbl_key(double x)
{
    double y = x + 0.0;                                /* -0 -> 0: one key for both */
    uint64_t u; memcpy(&u, &y, sizeof u);
    return u ^ ((u >> 63) ? ~UINT64_C(0) : UINT64_C(0x8000000000000000));
}

/* a[0..n) in order; tmp is scratch of the same size */
static void sort_doubles_with(double *a, double *tmp, size_t n)
{
    if (n < 4096) { msort_doubles(a, tmp, n); return; }
    size_t m = 0, nans = 0;                            /* numbers to the front of tmp, NaNs behind them */
    for (size_t k = 0; k < n; k++) nans += isnan(a[k]);
    size_t q = n - nans;
    for (size_t k = 0; k < n; k++) { if (isnan(a[k])) tmp[q++] = a[k]; else tmp[m++] = a[k]; }
    memcpy(a + m, tmp + m, nans * sizeof *a);          /* the NaNs are placed */
    size_t (*hist)[256] = calloc(8, sizeof *hist);
    if (!hist) { memcpy(a, tmp, m * sizeof *a); msort_doubles(a, tmp, m); return; }
    for (size_t k = 0; k < m; k++) {
        uint64_t u = dbl_key(tmp[k]);
        for (int b = 0; b < 8; b++) hist[b][(u >> (8 * b)) & 0xff]++;
    }
    double *src = tmp, *dst = a;
    for (int b = 0; b < 8; b++) {
        size_t *h = hist[b];
        bool one_bucket = false;                       /* every key has the same byte here: nothing to do */
        for (int v = 0; v < 256 && !one_bucket; v++) one_bucket = h[v] == m;
        if (one_bucket) continue;
        size_t at = 0;
        for (int v = 0; v < 256; v++) { size_t c = h[v]; h[v] = at; at += c; }
        for (size_t k = 0; k < m; k++) { double x = src[k]; dst[h[(dbl_key(x) >> (8 * b)) & 0xff]++] = x; }
        double *t = src; src = dst; dst = t;
    }
    free(hist);
    if (src != a) memcpy(a, src, m * sizeof *a);
}

static void sort_doubles(double *a, size_t n)
{
    if (n < 2) return;
    double *tmp = malloc(n * sizeof *tmp);
    if (!tmp) abort();
    sort_doubles_with(a, tmp, n);
    free(tmp);
}

/* unique(A): sorted distinct elements. A vector keeps its orientation; a
 * matrix flattens to a row vector. NaNs compare unequal to everything,
 * themselves included, so they are all kept (Octave-compatible). */
static int cmp_val_asc(const void *x, const void *y);
static bool val_is_nan(Value v);

static Value bi_unique(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value v = args[0];
    if (is_num(v) || v.kind == VAL_BOOL || v.kind == VAL_DATE) return v;      /* scalar: already unique */
    if (!is_array(v)) runtime_error(I, "unique: expected numeric data, got %s", type_name(v.kind));
    ArrObj *a = as_arr(v);
    if (a->elt == ELT_DUAL || a->elt == ELT_HDUAL)      /* equal values may have different derivatives */
        runtime_error(I, "unique: undefined for %s data — unique(%s(x)) for the values", elt_name(a->elt),
                      a->elt == ELT_DUAL ? "dualval" : "hdualval");
    size_t nn = (size_t)a->rows * a->cols;
    if (nn == 0) return val_array(a->elt, 0, 0);
    bool col = (a->cols == 1 && a->rows > 1);           /* column vector keeps shape */

    if (a->elt == ELT_STRING || a->elt == ELT_COMPLEX) {   /* sort borrowed Values, dedupe, pack */
        Value *buf = malloc(nn * sizeof *buf);
        if (!buf) abort();
        for (size_t i = 0; i < nn; i++) buf[i] = arr_get(a, i);
        if (nn > 1) qsort(buf, nn, sizeof *buf, cmp_val_asc);
        size_t k = 0;
        for (size_t i = 0; i < nn; i++)
            if (i == 0 || cmp_val_asc(&buf[i], &buf[k-1]) != 0 || val_is_nan(buf[i])) buf[k++] = buf[i];
        Value out = val_array(a->elt, col ? (uint32_t)k : 1, col ? 1 : (uint32_t)k);
        for (size_t i = 0; i < k; i++) arr_set(as_arr(out), i, buf[i]);   /* arr_set retains */
        free(buf);
        return out;
    }
    if (a->elt == ELT_INT) {
        int64_t *buf = malloc(nn * sizeof *buf);
        if (!buf) abort();
        memcpy(buf, a->data, nn * sizeof *buf);
        if (nn > 1) qsort(buf, nn, sizeof *buf, i64_cmp);
        size_t k = 0;
        for (size_t i = 0; i < nn; i++)
            if (i == 0 || buf[i] != buf[k-1]) buf[k++] = buf[i];
        Value out = val_array(ELT_INT, col ? (uint32_t)k : 1, col ? 1 : (uint32_t)k);
        memcpy(as_arr(out)->data, buf, k * sizeof *buf);
        free(buf);
        return out;
    }
    if (a->elt == ELT_BOOL) {
        bool seen_f = false, seen_t = false;
        const uint8_t *bd = (const uint8_t *)a->data;
        for (size_t i = 0; i < nn; i++) { if (bd[i]) seen_t = true; else seen_f = true; }
        uint32_t k = (uint32_t)seen_f + (uint32_t)seen_t;
        Value out = val_array(ELT_BOOL, col ? k : 1, col ? 1 : k);
        uint8_t *od = (uint8_t *)as_arr(out)->data;
        uint32_t w = 0;
        if (seen_f) od[w++] = 0;
        if (seen_t) od[w++] = 1;
        return out;
    }
    double *buf = malloc(nn * sizeof *buf);           /* Float, or Date: days, as doubles */
    if (!buf) abort();
    memcpy(buf, a->data, nn * sizeof *buf);
    sort_doubles(buf, nn);
    size_t k = 0;
    for (size_t i = 0; i < nn; i++)
        if (i == 0 || !(buf[i] == buf[k-1])) buf[k++] = buf[i];   /* NaN != NaN: kept */
    Value out = val_array(a->elt, col ? (uint32_t)k : 1, col ? 1 : (uint32_t)k);
    memcpy(as_arr(out)->data, buf, k * sizeof *buf);
    free(buf);
    return out;
}

/* ------------------------------------------------------------------ */
/* descriptive statistics: var, std, median, quantile                  */
/* ------------------------------------------------------------------ */

/* Copy a value's elements (or one dim-slice) into a double buffer.
 * Rejects complex; Bool converts as 0/1 like the arithmetic folds. */
static double stat_elt(Interp *I, Value e, const char *who)
{
    if (e.kind == VAL_BOOL) return e.as.b ? 1.0 : 0.0;
    if (e.kind != VAL_INT && e.kind != VAL_FLOAT)
        runtime_error(I, "%s: expected real data, got %s", who, type_name(e.kind));
    return as_double(e);
}

/* The whole array's verdict, given before anything is allocated (0.1.73).
 * An array has ONE element kind, so what stat_elt would say of each element
 * can be said once of the array — and must be, here: stat_all, stat_dim,
 * cov_matrix and cov_pair each malloc a buffer and then convert element by
 * element, and a raise from stat_elt in that loop left the buffer behind.
 * (cov_pair's comment said "element kinds already vetted". They were not.)
 * After stat_vet, stat_elt cannot raise on an element of a. */
static void stat_vet(Interp *I, const ArrObj *a, const char *who)
{
    if (a->elt == ELT_COMPLEX) runtime_error(I, "%s: complex data has no ordering", who);
    if (a->elt != ELT_INT && a->elt != ELT_FLOAT && a->elt != ELT_BOOL)
        runtime_error(I, "%s: expected real data, got %s", who, elt_name(a->elt));
}

typedef double (*StatKernel)(Interp *, double *, size_t, double);

/* Two-pass variance. w = 0: sample (N-1, default); w = 1: population (N). */
static double st_var(Interp *I, double *buf, size_t n, double w)
{
    (void)I;
    if (n == 1) return 0.0;
    double m = 0.0;
    for (size_t k = 0; k < n; k++) m += buf[k];
    m /= (double)n;
    double ss = 0.0;
    for (size_t k = 0; k < n; k++) { double d = buf[k] - m; ss += d * d; }
    return ss / ((w == 1.0) ? (double)n : (double)(n - 1));
}
static double st_std(Interp *I, double *buf, size_t n, double w)
{
    return sqrt(st_var(I, buf, n, w));
}
static double st_median(Interp *I, double *buf, size_t n, double unused)
{
    (void)I; (void)unused;
    sort_doubles(buf, n);
    if (isnan(buf[n - 1])) return buf[n - 1];         /* NaNs sort last: missing in, missing out */
    return (n & 1) ? buf[n / 2] : 0.5 * (buf[n/2 - 1] + buf[n/2]);
}
/* Linear interpolation between order statistics (NumPy default / R type 7). */
static double st_quantile(Interp *I, double *buf, size_t n, double p)
{
    (void)I;
    sort_doubles(buf, n);
    if (isnan(buf[n - 1])) return buf[n - 1];         /* NaNs sort last: missing in, missing out */
    if (n == 1) return buf[0];
    double h = (double)(n - 1) * p;
    size_t lo = (size_t)h;
    if (lo >= n - 1) return buf[n - 1];
    double frac = h - (double)lo;
    return buf[lo] + frac * (buf[lo + 1] - buf[lo]);
}

/* Everything stat_all refuses of its data, with no allocation: a caller that
 * holds memory of its own (quantile over a vector of p) asks this first. */
static void stat_vet_data(Interp *I, Value v, const char *who)
{
    if (is_num(v) && v.kind != VAL_COMPLEX) { (void)stat_elt(I, v, who); return; }
    if (!is_array(v)) runtime_error(I, "%s: expected numeric data, got %s", who, type_name(v.kind));
    stat_vet(I, as_arr(v), who);
    if ((size_t)as_arr(v)->rows * as_arr(v)->cols == 0) runtime_error(I, "%s: empty data", who);
}

/* Apply kernel to every element of v (scalar / whole array). */
static Value stat_all(Interp *I, Value v, StatKernel f, double param, const char *who)
{
    if (is_num(v) && v.kind != VAL_COMPLEX) {
        double d = stat_elt(I, v, who);
        return val_float(f(I, &d, 1, param));
    }
    stat_vet_data(I, v, who);                       /* every refusal, before the buffer */
    ArrObj *a = as_arr(v);
    size_t n = (size_t)a->rows * a->cols;
    double *buf = malloc(n * sizeof *buf);
    if (!buf) abort();
    for (size_t k = 0; k < n; k++) buf[k] = stat_elt(I, arr_get(a, k), who);
    double r = f(I, buf, n, param);
    free(buf);
    return val_float(r);
}

/* Apply kernel along dim (1 = down columns, 2 = across rows). */
static Value stat_dim(Interp *I, ArrObj *a, int dim, StatKernel f, double param, const char *who)
{
    stat_vet(I, a, who);
    uint32_t slices = (dim == 1) ? a->cols : a->rows;
    uint32_t len    = (dim == 1) ? a->rows : a->cols;
    if (len == 0) runtime_error(I, "%s: empty dimension", who);
    double *buf = malloc((size_t)len * sizeof *buf);
    if (!buf) abort();
    Value out = val_array(ELT_FLOAT, dim == 1 ? 1 : a->rows, dim == 1 ? a->cols : 1);
    double *od = (double *)as_arr(out)->data;
    for (uint32_t s = 0; s < slices; s++) {
        for (uint32_t k = 0; k < len; k++) {
            size_t idx = (dim == 1) ? (size_t)k * a->cols + s : (size_t)s * a->cols + k;
            buf[k] = stat_elt(I, arr_get(a, idx), who);
        }
        od[s] = f(I, buf, len, param);
    }
    free(buf);
    return out;
}

/* Load column c of a into buf (real data only). */
static void stat_col(Interp *I, ArrObj *a, uint32_t c, double *buf, const char *who)
{
    for (uint32_t r = 0; r < a->rows; r++)
        buf[r] = stat_elt(I, arr_get(a, (size_t)r * a->cols + c), who);
}

/* Covariance matrix of X's columns (rows = observations), or of two vectors. */
static Value cov_matrix(Interp *I, ArrObj *X, double w, const char *who, bool to_corr)
{
    stat_vet(I, X, who);
    uint32_t n = X->rows, p = X->cols;
    if (n == 0 || p == 0) runtime_error(I, "%s: empty data", who);
    double *cols = malloc((size_t)n * p * sizeof *cols);
    double *mu   = malloc((size_t)p * sizeof *mu);
    if (!cols || !mu) abort();
    for (uint32_t c = 0; c < p; c++) {
        stat_col(I, X, c, cols + (size_t)c * n, who);
        double m = 0.0;
        for (uint32_t r = 0; r < n; r++) m += cols[(size_t)c * n + r];
        mu[c] = m / (double)n;
    }
    double denom = (n == 1) ? 1.0 : ((w == 1.0) ? (double)n : (double)(n - 1));
    Value out = val_array(ELT_FLOAT, p, p);
    double *od = (double *)as_arr(out)->data;
    for (uint32_t i = 0; i < p; i++)
        for (uint32_t j = i; j < p; j++) {
            double s = 0.0;
            const double *xi = cols + (size_t)i * n, *xj = cols + (size_t)j * n;
            for (uint32_t r = 0; r < n; r++) s += (xi[r] - mu[i]) * (xj[r] - mu[j]);
            double cij = (n == 1) ? 0.0 : s / denom;
            od[(size_t)i * p + j] = od[(size_t)j * p + i] = cij;
        }
    free(cols); free(mu);
    if (to_corr) {                             /* snapshot sds first: normalizing in place
                                                  would corrupt diagonals still to be read */
        double *sd = malloc((size_t)p * sizeof *sd);
        if (!sd) abort();
        for (uint32_t i = 0; i < p; i++) sd[i] = sqrt(od[(size_t)i * p + i]);
        for (uint32_t i = 0; i < p; i++)
            for (uint32_t j = 0; j < p; j++)
                od[(size_t)i * p + j] = (i == j && sd[i] > 0.0)
                                      ? 1.0
                                      : od[(size_t)i * p + j] / (sd[i] * sd[j]);   /* 0-variance -> nan */
        free(sd);
    }
    return out;
}

/* ---- complex data (0.2.24). The variance of z is the mean of |z - mean(z)|^2:
 * real, and the sum of the variances of the two parts. The covariance of x and y
 * is the mean of (x - mean(x)) * conj(y - mean(y)), as numpy has it, so a
 * covariance matrix is Hermitian with the variances on its diagonal. */
static double cplx_var(const Cplx *z, size_t n, size_t step, double w)
{
    if (n == 1) return 0.0;
    Cplx m = { 0, 0 };
    for (size_t k = 0; k < n; k++) { m.re += z[k * step].re; m.im += z[k * step].im; }
    m.re /= (double)n; m.im /= (double)n;
    double ss = 0.0;
    for (size_t k = 0; k < n; k++) { double a = z[k * step].re - m.re, b = z[k * step].im - m.im; ss += a * a + b * b; }
    return ss / ((w == 1.0) ? (double)n : (double)(n - 1));
}
/* var or std of a complex array: of all of it (dim 0), or along a dimension */
static Value cplx_spread(Interp *I, Value v, int dim, bool root, double w, const char *who)
{
    if (v.kind == VAL_COMPLEX) return val_float(0.0);
    ArrObj *a = as_arr(v);
    const Cplx *z = (const Cplx *)a->data;
    size_t R = a->rows, C = a->cols;
    if (!dim) {
        if (R * C == 0) runtime_error(I, "%s: empty data", who);
        double x = cplx_var(z, R * C, 1, w);
        return val_float(root ? sqrt(x) : x);
    }
    if ((dim == 1 ? R : C) == 0) runtime_error(I, "%s: empty dimension", who);
    Value out = val_array(ELT_FLOAT, dim == 1 ? 1 : a->rows, dim == 1 ? a->cols : 1);
    double *o = (double *)as_arr(out)->data;
    for (size_t s = 0; s < (dim == 1 ? C : R); s++) {
        double x = dim == 1 ? cplx_var(z + s, R, C, w) : cplx_var(z + s * C, C, 1, w);
        o[s] = root ? sqrt(x) : x;
    }
    return out;
}
/* the deviations from the mean of n elements of a, from element at and step apart */
static Cplx *cplx_dev(ArrObj *a, size_t at, size_t n, size_t step, Cplx *to)
{
    Cplx m = { 0, 0 };
    for (size_t k = 0; k < n; k++) { to[k] = as_cplx(numify(arr_get(a, at + k * step))); m.re += to[k].re; m.im += to[k].im; }
    for (size_t k = 0; k < n; k++) { to[k].re -= m.re / (double)n; to[k].im -= m.im / (double)n; }
    return to;
}
/* the sum of x * conj(y) */
static Cplx cplx_cross(const Cplx *x, const Cplx *y, size_t n)
{
    Cplx s = { 0, 0 };
    for (size_t k = 0; k < n; k++) {
        s.re += x[k].re * y[k].re + x[k].im * y[k].im;
        s.im += x[k].im * y[k].re - x[k].re * y[k].im;
    }
    return s;
}
static Value cov_matrix_cplx(Interp *I, ArrObj *X, double w, const char *who, bool to_corr)
{
    size_t n = X->rows, p = X->cols;
    if (n == 0 || p == 0) runtime_error(I, "%s: empty data", who);
    Cplx *dev = malloc(n * p * sizeof *dev);
    double *sd = malloc(p * sizeof *sd);
    if (!dev || !sd) abort();
    for (size_t c = 0; c < p; c++) {
        cplx_dev(X, c, n, p, dev + c * n);
        sd[c] = sqrt(cplx_cross(dev + c * n, dev + c * n, n).re);
    }
    double denom = (n == 1) ? 1.0 : ((w == 1.0) ? (double)n : (double)(n - 1));
    Value out = val_array(ELT_COMPLEX, X->cols, X->cols);
    Cplx *o = (Cplx *)as_arr(out)->data;
    for (size_t i = 0; i < p; i++)
        for (size_t j = i; j < p; j++) {
            Cplx s = cplx_cross(dev + i * n, dev + j * n, n);
            double by = to_corr ? sd[i] * sd[j] : denom;           /* 0-variance -> nan */
            if (n == 1 && !to_corr) s = (Cplx){ 0, 0 };
            Cplx c = { s.re / by, s.im / by };
            if (i == j) c = (Cplx){ to_corr && sd[i] > 0.0 ? 1.0 : c.re, 0.0 };
            o[i * p + j] = c;
            if (i != j) o[j * p + i] = (Cplx){ c.re, -c.im };
        }
    free(dev); free(sd);
    return out;
}
static size_t stat_veclen(Interp *I, Value v, const char *who);
/* cov or corr of two vectors, one of them complex at least. With y the same as x it is a variance. */
static Value cov_pair_cplx(Interp *I, Value xv, Value yv, bool same, double w, const char *who, bool to_corr)
{
    size_t n = stat_veclen(I, xv, who), ny = stat_veclen(I, yv, who);
    if (n != ny) runtime_error(I, "%s: vectors differ in length (%zu vs %zu)", who, n, ny);
    Cplx *x = malloc(n * sizeof *x), *y = malloc(n * sizeof *y);
    if (!x || !y) abort();
    cplx_dev(as_arr(xv), 0, n, 1, x); cplx_dev(as_arr(yv), 0, n, 1, y);
    Cplx s = cplx_cross(x, y, n);
    double by = to_corr ? sqrt(cplx_cross(x, x, n).re * cplx_cross(y, y, n).re)
              : n == 1 ? 1.0 : (w == 1.0) ? (double)n : (double)(n - 1);
    if (n == 1 && !to_corr) s = (Cplx){ 0, 0 };
    free(x); free(y);
    return same ? val_float(s.re / by) : val_complex(s.re / by, s.im / by);
}

/* Validate a vector argument; return its length (no allocation). */
static size_t stat_veclen(Interp *I, Value v, const char *who)
{
    if (!is_array(v)) runtime_error(I, "%s: expected a vector, got %s", who, type_name(v.kind));
    ArrObj *a = as_arr(v);
    if (a->rows != 1 && a->cols != 1) runtime_error(I, "%s: expected a vector, got %ux%u", who, a->rows, a->cols);
    if (a->elt != ELT_COMPLEX) stat_vet(I, a, who);
    size_t n = (size_t)a->rows * a->cols;
    if (n == 0) runtime_error(I, "%s: empty data", who);
    return n;
}

/* Scalar covariance of two equal-length vectors. All validation happens
 * before any allocation, so no error path needs cleanup. */
static double cov_pair(Interp *I, Value xv, Value yv, double w, const char *who)
{
    size_t nx = stat_veclen(I, xv, who);
    size_t ny = stat_veclen(I, yv, who);
    if (nx != ny) runtime_error(I, "%s: vectors differ in length (%zu vs %zu)", who, nx, ny);
    double *x = malloc(nx * sizeof *x), *y = malloc(nx * sizeof *y);
    if (!x || !y) abort();
    ArrObj *xa = as_arr(xv), *ya = as_arr(yv);
    for (size_t k = 0; k < nx; k++) {
        x[k] = stat_elt(I, arr_get(xa, k), who);   /* element kinds already vetted */
        y[k] = stat_elt(I, arr_get(ya, k), who);
    }
    double mx = 0.0, my = 0.0;
    for (size_t k = 0; k < nx; k++) { mx += x[k]; my += y[k]; }
    mx /= (double)nx; my /= (double)nx;
    double s = 0.0, sx = 0.0, sy = 0.0;
    for (size_t k = 0; k < nx; k++) {
        s  += (x[k] - mx) * (y[k] - my);
        sx += (x[k] - mx) * (x[k] - mx);
        sy += (y[k] - my) * (y[k] - my);
    }
    free(x); free(y);
    if (who[2] == 'r') {                       /* "corr": normalize */
        return s / sqrt(sx * sy);              /* 0-variance -> nan */
    }
    double denom = (nx == 1) ? 1.0 : ((w == 1.0) ? (double)nx : (double)(nx - 1));
    return (nx == 1) ? 0.0 : s / denom;
}

/* cov(X[, w]) | cov(x, y[, w]);  corr(X) | corr(x, y). */
static Value bi_cov(Interp *I, Value *args, uint32_t n)
{
    double w = 0.0;
    bool pair = (n >= 2 && is_array(args[1]));
    uint32_t wpos = pair ? 2 : 1;
    if (n > wpos) {
        double wv = stat_elt(I, args[wpos], "cov");
        if (wv != 0.0 && wv != 1.0) runtime_error(I, "cov: normalization must be 0 (N-1) or 1 (N)");
        w = wv;
    }
    if (pair && (any_cplx(args[0]) || any_cplx(args[1]))) return cov_pair_cplx(I, args[0], args[1], false, w, "cov", false);
    if (pair) return val_float(cov_pair(I, args[0], args[1], w, "cov"));
    if (!is_array(args[0])) runtime_error(I, "cov: expected numeric data, got %s", type_name(args[0].kind));
    ArrObj *X = as_arr(args[0]);
    bool vec = X->rows == 1 || X->cols == 1;
    if (X->elt == ELT_COMPLEX)
        return vec ? cov_pair_cplx(I, args[0], args[0], true, w, "cov", false) : cov_matrix_cplx(I, X, w, "cov", false);
    if (vec) return val_float(cov_pair(I, args[0], args[0], w, "cov"));
    return cov_matrix(I, X, w, "cov", false);
}
static Value bi_corr(Interp *I, Value *args, uint32_t n)
{
    if (n == 2 && (any_cplx(args[0]) || any_cplx(args[1]))) return cov_pair_cplx(I, args[0], args[1], false, 0.0, "corr", true);
    if (n == 2) return val_float(cov_pair(I, args[0], args[1], 0.0, "corr"));
    if (!is_array(args[0])) runtime_error(I, "corr: expected numeric data, got %s", type_name(args[0].kind));
    ArrObj *X = as_arr(args[0]);
    bool vec = X->rows == 1 || X->cols == 1;
    if (X->elt == ELT_COMPLEX)
        return vec ? cov_pair_cplx(I, args[0], args[0], true, 0.0, "corr", true) : cov_matrix_cplx(I, X, 0.0, "corr", true);
    if (vec) return val_float(cov_pair(I, args[0], args[0], 0.0, "corr"));
    return cov_matrix(I, X, 0.0, "corr", true);
}

/* var(A) | var(A, w) | var(A, w, dim); w = 0 (N-1, default) or 1 (N). */
static Value stat_var_common(Interp *I, Value *args, uint32_t n, StatKernel f, const char *who)
{
    double w = 0.0;
    if (n >= 2) {
        if (args[1].kind == VAL_NULL || (is_array(args[1]) && (size_t)as_arr(args[1])->rows * as_arr(args[1])->cols == 0)) w = 0.0;   /* [] placeholder */
        else {
            double wv = stat_elt(I, args[1], who);
            if (wv != 0.0 && wv != 1.0) runtime_error(I, "%s: normalization must be 0 (N-1) or 1 (N)", who);
            w = wv;
        }
    }
    if (n == 3) {
        if (!is_array(args[0])) runtime_error(I, "%s: the dim form needs an array", who);
        int dim = dim_arg(I, args[2], who);
        if (any_cplx(args[0])) return cplx_spread(I, args[0], dim, f == st_std, w, who);
        return stat_dim(I, as_arr(args[0]), dim, f, w, who);
    }
    if (any_cplx(args[0])) return cplx_spread(I, args[0], 0, f == st_std, w, who);
    return stat_all(I, args[0], f, w, who);
}
static Value bi_var(Interp *I, Value *args, uint32_t n)
{
    OMIT_DIM_HOOK(bi_var, 2, 1, "var")
    if (n == 4) runtime_error(I, "var: the fourth argument can only be \"omit\"");
    OMIT_HOOK(bi_var)
    return stat_var_common(I, args, n, st_var, "var");
}
static Value bi_std(Interp *I, Value *args, uint32_t n)
{
    OMIT_DIM_HOOK(bi_std, 2, 1, "std")
    if (n == 4) runtime_error(I, "std: the fourth argument can only be \"omit\"");
    OMIT_HOOK(bi_std)
    return stat_var_common(I, args, n, st_std, "std");
}

static Value bi_median(Interp *I, Value *args, uint32_t n)
{
    OMIT_DIM_HOOK(bi_median, 1, 0, "median")
    if (n == 3) runtime_error(I, "median: the third argument can only be \"omit\"");
    OMIT_HOOK(bi_median)
    if (n == 2) {
        if (!is_array(args[0])) runtime_error(I, "median: the dim form needs an array");
        return stat_dim(I, as_arr(args[0]), dim_arg(I, args[1], "median"), st_median, 0.0, "median");
    }
    return stat_all(I, args[0], st_median, 0.0, "median");
}

/* quantile(x, p): p a probability in [0, 1], scalar or vector -> matching shape. */
static Value bi_quantile(Interp *I, Value *args, uint32_t n)
{
    OMIT_HOOK(bi_quantile)
    if (n == 3) runtime_error(I, "quantile: the third argument can only be \"omit\"");
    Value pv = args[1];
    if (is_num(pv)) {
        double p = stat_elt(I, pv, "quantile");
        if (!(p >= 0.0 && p <= 1.0)) runtime_error(I, "quantile: p must be in [0, 1]");
        return stat_all(I, args[0], st_quantile, p, "quantile");
    }
    if (!is_array(pv)) runtime_error(I, "quantile: p must be a probability or a vector of them");
    ArrObj *pa = as_arr(pv);
    if (pa->elt == ELT_COMPLEX || (pa->rows != 1 && pa->cols != 1))
        runtime_error(I, "quantile: p must be a probability or a vector of them");
    size_t np = (size_t)pa->rows * pa->cols;
    if (np == 0) runtime_error(I, "quantile: empty p");
    /* first every refusal — the kind of p, each p's range, the data — and
     * only then the result: until 0.1.73 it was allocated first and a bad p
     * or bad data left it behind */
    stat_vet(I, pa, "quantile");
    for (size_t k = 0; k < np; k++) {
        double p = stat_elt(I, arr_get(pa, k), "quantile");
        if (!(p >= 0.0 && p <= 1.0)) runtime_error(I, "quantile: p must be in [0, 1]");
    }
    stat_vet_data(I, args[0], "quantile");
    Value out = val_array(ELT_FLOAT, pa->rows, pa->cols);
    double *od = (double *)as_arr(out)->data;
    for (size_t k = 0; k < np; k++) {
        Value r = stat_all(I, args[0], st_quantile, stat_elt(I, arr_get(pa, k), "quantile"), "quantile");
        od[k] = r.as.f;
    }
    return out;
}

static Value bi_mean(Interp *I, Value *args, uint32_t n)
{
    OMIT_DIM_HOOK(bi_mean, 1, 0, "mean")
    if (n == 3) runtime_error(I, "mean: the third argument can only be \"omit\"");
    OMIT_HOOK(bi_mean)
    Value v = args[0];
    if (n == 2) {
        if (!is_array(v)) runtime_error(I, "mean: the dim form needs an array");
        int dim = dim_arg(I, args[1], "mean");
        ArrObj *a = as_arr(v);
        int64_t len = (dim == 1) ? a->rows : a->cols;
        if (len == 0) runtime_error(I, "mean: empty dimension");
        Value sums = reduce_dim(I, a, dim, val_int(0), fold_add);
        ArrObj *so = as_arr(sums);
        size_t sn = (size_t)so->rows * so->cols;
        Value *tmp = malloc(sizeof(Value) * (sn ? sn : 1));
        for (size_t k = 0; k < sn; k++) tmp[k] = scalar_arith_k(I, AR_DIV, arr_get(so, k), val_int(len));
        Value out = pack_array(tmp, sn, so->rows, so->cols);
        free(tmp); value_release(sums);
        return out;
    }
    if (is_num(v)) return value_retain(v);
    if (v.kind == VAL_BOOL) return val_int(v.as.b ? 1 : 0);
    if (!is_array(v)) runtime_error(I, "mean: expected an array or number");
    ArrObj *a = as_arr(v);
    size_t nn = (size_t)a->rows * a->cols;
    if (nn == 0) runtime_error(I, "mean: empty array");
    if (a->elt == ELT_FLOAT) {
        const double *d = (const double *)a->data;
        double s = 0.0;
        for (size_t k = 0; k < nn; k++) s += d[k];
        return val_float(s / (double)nn);
    }
    Value acc = val_int(0);
    if (!dual_sum(a, &acc))
        for (size_t k = 0; k < nn; k++) acc = scalar_arith_k(I, AR_ADD, acc, numify(arr_get(a, k)));   /* numify: masks mean their fraction, like every other reduction */
    return scalar_arith_k(I, AR_DIV, acc, val_int((int64_t)nn));
}
static Value bi_abs(Interp *I, Value *args, uint32_t n);
static Value bi_tile(Interp *I, Value *args, uint32_t n);

/* a (op) b for any mix of scalars and arrays */
static Value arith2(Interp *I, Arith kind, Value a, Value b)
{
    return (is_array(a) || is_array(b)) ? elementwise(I, kind, a, b) : scalar_arith_k(I, kind, a, b);
}

/* sumsq(A) | sumsq(A, dim) | sumsq(A, "omit") | sumsq(A, dim, "omit")
 * The sum of squares, which is sum(A .^ 2) said once: u'u as a scalar, the
 * residual sum of squares, a column's energy. Everything after A is sum's
 * (the dimension, "omit"), because it IS sum, of the squares. A complex
 * entry contributes |z|^2, so the answer is real. */
static Value bi_sumsq(Interp *I, Value *args, uint32_t n)
{
    Value a = args[0];
    if (!is_num(a) && !is_array(a) && a.kind != VAL_BOOL && a.kind != VAL_DUAL)
        runtime_error(I, "sumsq: expected numbers, got %s", type_name(a.kind));
    if (is_array(a) && as_arr(a)->elt == ELT_STRING) runtime_error(I, "sumsq: undefined for strings");
    if (n == 3 && !is_omit(args[2])) runtime_error(I, "sumsq: the third argument can only be \"omit\"");
    if (n >= 2 && !is_omit(args[1])) (void)dim_arg(I, args[1], "sumsq");
    if (a.kind == VAL_BOOL) return val_int(a.as.b ? 1 : 0);
    if (is_array(a) && as_arr(a)->elt == ELT_BOOL)
        return bi_sum(I, args, n);                    /* a mask's squares are the mask: the count of trues */
    bool cplx = a.kind == VAL_COMPLEX || (is_array(a) && as_arr(a)->elt == ELT_COMPLEX);
    Value base = cplx ? bi_abs(I, &a, 1) : value_retain(a);
    volatile Value sq = val_null();
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {                             /* a bad dim, an overflow: release what was built */
        value_release(base); value_release(sq);
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        longjmp(I->jmp, 1);
    }
    sq = arith2(I, AR_MUL, base, base);
    Value a2[3] = { sq, n > 1 ? args[1] : val_null(), n > 2 ? args[2] : val_null() };
    Value r = bi_sum(I, a2, n);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    value_release(base); value_release(sq);
    return r;
}

/* demean(v) | demean(A, dim) | demean(..., "omit")
 * A minus its mean. For a vector that is one number; for a matrix you say
 * which means: demean(A, 1) takes each column's mean off that column,
 * demean(A, 2) each row's. A matrix with no dimension is refused rather than
 * guessed (the grand mean is rarely what was meant). With "omit" the means
 * skip the missing values, which stay missing in the result. */
static Value bi_demean(Interp *I, Value *args, uint32_t n)
{
    Value a = args[0];
    bool omit = n >= 2 && is_omit(args[n - 1]);
    uint32_t m = omit ? n - 1 : n;                    /* arguments without "omit" */
    if (n == 3 && !omit) runtime_error(I, "demean: the third argument can only be \"omit\"");
    if (!is_num(a) && !is_array(a) && a.kind != VAL_DUAL)
        runtime_error(I, "demean: expected numbers, got %s", type_name(a.kind));
    if (is_array(a) && as_arr(a)->elt == ELT_STRING) runtime_error(I, "demean: undefined for strings");
    if (is_array(a) && as_arr(a)->elt == ELT_BOOL)
        runtime_error(I, "demean: the array is a mask (true/false), not numbers");
    bool matrix = is_array(a) && as_arr(a)->rows != 1 && as_arr(a)->cols != 1;
    if (m == 1 && matrix)
        runtime_error(I, "demean: a %ux%u matrix has column means and row means — say which: "
                         "demean(A, 1) for columns, demean(A, 2) for rows",
                      as_arr(a)->rows, as_arr(a)->cols);
    if (m == 2 && !is_array(a)) runtime_error(I, "demean: the dim form needs an array");
    if (m == 2) (void)dim_arg(I, args[1], "demean");
    Value ma[3] = { a, val_null(), val_null() }; uint32_t mn = 1;
    if (m == 2) ma[mn++] = args[1];
    if (omit)   ma[mn++] = args[n - 1];
    volatile Value mean = val_null(), stretched = val_null();
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        value_release(mean); value_release(stretched);
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        longjmp(I->jmp, 1);
    }
    mean = bi_mean(I, ma, mn);                        /* a scalar, or a row or column of means */
    Value out;
    if (is_array(mean)) {
        Value ta[2] = { mean, a };
        stretched = bi_tile(I, ta, 2);
        out = elementwise(I, AR_SUB, a, stretched);
    } else {
        out = arith2(I, AR_SUB, a, mean);
    }
    memcpy(I->jmp, saved, sizeof(jmp_buf));
    value_release(mean); value_release(stretched);
    return out;
}

static Value bi_prod(Interp *I, Value *args, uint32_t n)
{
    Value v = args[0];
    if (n == 2) {
        if (!is_array(v)) runtime_error(I, "prod: the dim form needs an array");
        return reduce_dim(I, as_arr(v), dim_arg(I, args[1], "prod"), val_int(1), fold_mul);
    }
    if (is_num(v)) return value_retain(v);
    if (!is_array(v)) runtime_error(I, "prod: expected an array or number");
    ArrObj *a = as_arr(v);
    size_t nn = (size_t)a->rows * a->cols;
    Value acc = val_int(1);
    for (size_t k = 0; k < nn; k++) acc = scalar_arith_k(I, AR_MUL, acc, arr_get(a, k));
    return acc;
}

/* ---------- array utilities ---------- */

static bool elt_nonzero(Value e)
{
    switch (e.kind) {
    case VAL_BOOL:    return e.as.b;
    case VAL_INT:     return e.as.i != 0;
    case VAL_FLOAT:   return e.as.f != 0.0;
    case VAL_COMPLEX: return e.as.z.re != 0.0 || e.as.z.im != 0.0;
    case VAL_DUAL:    return e.as.d.v != 0.0;            /* value part, like < */
    case VAL_HDUAL:   return e.as.h.v != 0.0;
    default:          return false;
    }
}

static int64_t as_count(Interp *I, Value v, const char *name)
{
    if (v.kind == VAL_INT) return v.as.i;
    if (v.kind == VAL_FLOAT
        && v.as.f >= -9.2e18 && v.as.f <= 9.2e18          /* the cast is UB out of int64 range */
        && v.as.f == (double)(int64_t)v.as.f) return (int64_t)v.as.f;
    runtime_error(I, "%s: expected an integer count", name);
}

/* A single array dimension: integer, 0 <= d <= DIM_MAX. */
static int64_t as_dim(Interp *I, Value v, const char *name)
{
    int64_t d = as_count(I, v, name);
    if (d < 0) runtime_error(I, "%s: negative size", name);
    if (d > DIM_MAX)
        runtime_error(I, "%s: dimension %lld too large (limit %lld)", name, (long long)d, (long long)DIM_MAX);
    return d;
}

/* Guard the r x c product before any allocation. */
static void check_cells(Interp *I, int64_t r, int64_t c, const char *name)
{
    if ((uint64_t)r * (uint64_t)c > (uint64_t)DIM_MAX)
        runtime_error(I, "%s: result too large (%lld x %lld, limit %lld elements)",
                      name, (long long)r, (long long)c, (long long)DIM_MAX);
}

static Value bi_length(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)n;
    if (args[0].kind == VAL_STRING) return val_int(as_str(args[0])->len);
    if (!is_array(args[0])) return val_int(1);
    ArrObj *a = as_arr(args[0]);
    if ((size_t)a->rows * a->cols == 0) return val_int(0);
    return val_int(a->rows > a->cols ? a->rows : a->cols);
}

static Value bi_numel(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)n;
    if (is_tensor(args[0])) return val_int((int64_t)as_ten(args[0])->n);
    if (!is_array(args[0])) return val_int(1);
    ArrObj *a = as_arr(args[0]);
    return val_int((int64_t)a->rows * a->cols);
}

static Value bi_find(Interp *I, Value *args, uint32_t n);
static Value bi_pick(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value m = args[0], a = args[1], b = args[2];       /* pick(mask, a, b): a where true, else b */
    Value src[3] = { m, a, b }; bool isa[3];
    uint32_t rows = 0, cols = 0; bool have = false;
    for (int i = 0; i < 3; i++) {
        isa[i] = is_array(src[i]);
        if (isa[i]) {
            uint32_t r = as_arr(src[i])->rows, c = as_arr(src[i])->cols;
            if (!have) { rows = r; cols = c; have = true; }
            else if (r != rows || c != cols)
                runtime_error(I, "pick: shape mismatch (%ux%u vs %ux%u)", rows, cols, r, c);
        }
    }
    if (!have) return elt_nonzero(m) ? value_retain(a) : value_retain(b);
    /* The result is one array, so a and b are of one class (0.1.72): numbers,
     * strings, Bools or dates. Before, strings against numbers packed into a
     * string array with garbage in it, and Bools against numbers stored the
     * Bool's bytes. scalar_elt also refuses what cannot be an element. */
    EltType ea = isa[1] ? as_arr(a)->elt : scalar_elt(I, a);
    EltType eb = isa[2] ? as_arr(b)->elt : scalar_elt(I, b);
    if (assign_class(ea) != assign_class(eb)) {
        static const char *const cls[] = { "numeric", "String", "Bool", "Date" };
        runtime_error(I, "pick: a and b must be of one kind, got %s and %s",
                      cls[assign_class(ea)], cls[assign_class(eb)]);
    }
    size_t nn = (size_t)rows * cols;
    Value *tmp = nn ? malloc(nn * sizeof *tmp) : nullptr;
    for (size_t k = 0; k < nn; k++) {
        Value mv = isa[0] ? arr_get(as_arr(m), k) : m;
        Value av = isa[1] ? arr_get(as_arr(a), k) : a;
        Value bv = isa[2] ? arr_get(as_arr(b), k) : b;
        /* arr_get lends a string; pack_array releases what it is given. Until
         * 0.1.72 the loan was handed over as if owned, and pick on string
         * arrays freed strings still in use (a segfault). */
        tmp[k] = value_retain(elt_nonzero(mv) ? av : bv);
    }
    Value r = pack_array(tmp, nn, rows, cols);
    free(tmp);
    return r;
}

static Value bi_find(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)n; Value v = args[0];
    if (!is_array(v)) {
        if (!elt_nonzero(v)) return val_array(ELT_INT, 0, 0);
        Value out = val_array(ELT_INT, 1, 1); ((int64_t *)as_arr(out)->data)[0] = 1; return out;
    }
    ArrObj *a = as_arr(v);
    size_t nn = (size_t)a->rows * a->cols, cnt = 0;
    for (size_t k = 0; k < nn; k++) if (elt_nonzero(arr_get(a, k))) cnt++;
    bool row = (a->rows == 1);                         /* row vector -> row result, else column */
    Value out = val_array(ELT_INT, row ? 1 : (uint32_t)cnt, row ? (uint32_t)cnt : 1);
    int64_t *od = (int64_t *)as_arr(out)->data;
    size_t w = 0;
    for (size_t k = 0; k < nn; k++) if (elt_nonzero(arr_get(a, k))) od[w++] = (int64_t)(k + 1);
    return out;
}

static int str_val_cmp(Value a, Value b)
{
    StrObj *x = as_str(a), *y = as_str(b);
    uint32_t m = x->len < y->len ? x->len : y->len;
    int c = memcmp(x->data, y->data, m);
    if (c == 0) c = (x->len > y->len) - (x->len < y->len);
    return c;
}

static int cmp_val_asc(const void *x, const void *y)
{
    Value vx = *(const Value *)x, vy = *(const Value *)y;
    if (vx.kind == VAL_STRING && vy.kind == VAL_STRING) return str_val_cmp(vx, vy);
    if (vx.kind == VAL_COMPLEX || vy.kind == VAL_COMPLEX) {
        /* not an ordering of the complex numbers (sort refuses them): the real part, then the
         * imaginary one, is what lets unique and match find equal ones */
        Cplx p = as_cplx(vx), q = as_cplx(vy);
        if (cplx_nan(p)) return cplx_nan(q) ? 0 : 1;
        if (cplx_nan(q)) return -1;
        if (p.re != q.re) return p.re < q.re ? -1 : 1;
        return (p.im > q.im) - (p.im < q.im);
    }
    double a = as_double(vx), b = as_double(vy);
    if (isnan(a)) return isnan(b) ? 0 : 1;      /* NaNs sort last. Without this the  */
    if (isnan(b)) return -1;                    /* order is not total and qsort may  */
    return (a < b) ? -1 : (a > b) ? 1 : 0;      /* leave the rest unsorted.          */
}

static Value sort_desc(Interp *I, Value v);
static bool  desc_arg(Interp *I, Value v, const char *who);
static Value bi_sort(Interp *I, Value *args, uint32_t n)
{
    Value v = args[0];
    if (n == 2 && desc_arg(I, args[1], "sort")) return sort_desc(I, v);
    if (is_num(v)) return value_retain(v);
    if (!is_array(v)) runtime_error(I, "sort: expected an array or number");
    ArrObj *a = as_arr(v);
    if (a->elt == ELT_COMPLEX) runtime_error(I, "sort: undefined for complex");
    uint32_t R = a->rows, C = a->cols;
    Value out = val_array(a->elt, R, C); ArrObj *o = as_arr(out);
    if ((a->elt == ELT_FLOAT || a->elt == ELT_INT) && (size_t)R * C > 0) {   /* numbers, sorted as numbers */
        bool isint = a->elt == ELT_INT;
        size_t nn = (size_t)R * C, len = (R == 1 || C == 1) ? nn : R, width = isint ? sizeof(int64_t) : sizeof(double);
        void *tmp = malloc(len * width);
        if (!tmp) abort();
        if (R == 1 || C == 1) {                        /* vector: one sequence */
            memcpy(o->data, a->data, nn * width);
            if (isint) msort_ints((int64_t *)o->data, (int64_t *)tmp, nn);
            else       sort_doubles_with((double *)o->data, (double *)tmp, nn);
        } else {                                       /* matrix: sort each column */
            void *col = malloc(R * width);
            if (!col) abort();
            for (uint32_t c = 0; c < C; c++) {
                if (isint) {
                    int64_t *x = (int64_t *)col; const int64_t *in = (const int64_t *)a->data;
                    for (uint32_t r = 0; r < R; r++) x[r] = in[(size_t)r * C + c];
                    msort_ints(x, (int64_t *)tmp, R);
                    for (uint32_t r = 0; r < R; r++) ((int64_t *)o->data)[(size_t)r * C + c] = x[r];
                } else {
                    double *x = (double *)col; const double *in = (const double *)a->data;
                    for (uint32_t r = 0; r < R; r++) x[r] = in[(size_t)r * C + c];
                    sort_doubles_with(x, (double *)tmp, R);
                    for (uint32_t r = 0; r < R; r++) ((double *)o->data)[(size_t)r * C + c] = x[r];
                }
            }
            free(col);
        }
        free(tmp);
        return out;
    }
    if (R == 1 || C == 1) {                            /* vector: one sequence */
        size_t nn = (size_t)R * C;
        Value *buf = nn ? malloc(nn * sizeof *buf) : nullptr;
        for (size_t k = 0; k < nn; k++) buf[k] = arr_get(a, k);
        if (nn > 1) qsort(buf, nn, sizeof *buf, cmp_val_asc);
        for (size_t k = 0; k < nn; k++) arr_set(o, k, buf[k]);
        free(buf);
    } else {                                           /* matrix: sort each column */
        Value *col = malloc(R * sizeof *col);
        for (uint32_t c = 0; c < C; c++) {
            for (uint32_t r = 0; r < R; r++) col[r] = arr_get(a, (size_t)r * C + c);
            if (R > 1) qsort(col, R, sizeof *col, cmp_val_asc);
            for (uint32_t r = 0; r < R; r++) arr_set(o, (size_t)r * C + c, col[r]);
        }
        free(col);
    }
    return out;
}

/* ---- order, sort's "desc", argmax and argmin, match (0.1.76) ------------
 * One ordering serves all of them: cmp_val_asc, under which numbers are
 * compared as numbers, strings as strings, and nan is last. Descending is
 * that order reversed with nan STILL last: a missing value is not the
 * largest. The sorts here are stable merge sorts of positions, so equal
 * elements keep the order they came in, which is what makes order() usable
 * for sorting a table by one column and then another. */
static void sortable(Interp *I, Value v, const char *who)
{
    if (is_num(v) && v.kind != VAL_COMPLEX && v.kind != VAL_DUAL && v.kind != VAL_HDUAL) return;
    if (v.kind == VAL_BOOL || v.kind == VAL_STRING || v.kind == VAL_DATE) return;
    if (!is_array(v)) runtime_error(I, "%s: expected an array, a number or a string, got %s", who, type_name(v.kind));
    EltType e = as_arr(v)->elt;
    if (e == ELT_COMPLEX || e == ELT_DUAL || e == ELT_HDUAL)
        runtime_error(I, "%s: %s data has no ordering", who, elt_name(e));
}
static bool desc_arg(Interp *I, Value v, const char *who)
{
    if (v.kind == VAL_STRING) {
        StrObj *s = as_str(v);
        if (s->len == 4 && !memcmp(s->data, "desc", 4)) return true;
        if (s->len == 3 && !memcmp(s->data, "asc", 3)) return false;
    }
    runtime_error(I, "%s: the second argument is \"asc\" or \"desc\"", who);
}
static bool val_is_nan(Value v)
{
    return v.kind == VAL_COMPLEX ? cplx_nan(v.as.z) : v.kind != VAL_STRING && isnan(as_double(v));
}
static int cmp_val_ord(const Value *x, const Value *y, bool desc)
{
    if (!desc) return cmp_val_asc(x, y);
    bool nx = val_is_nan(*x), ny = val_is_nan(*y);
    if (nx || ny) return nx ? (ny ? 0 : 1) : -1;      /* nan last in both directions */
    return -cmp_val_asc(x, y);
}
/* idx[0..n) becomes the positions of v in order; tmp is scratch of the same size */
static void order_sort(const Value *v, uint32_t *idx, uint32_t *tmp, size_t n, bool desc)
{
    for (size_t i = 0; i < n; i++) idx[i] = (uint32_t)i;
    for (size_t w = 1; w < n; w *= 2) {
        for (size_t lo = 0; lo < n; lo += 2 * w) {
            size_t mid = lo + w < n ? lo + w : n, hi = lo + 2 * w < n ? lo + 2 * w : n;
            size_t a = lo, b = mid, o = lo;
            while (a < mid && b < hi)
                tmp[o++] = cmp_val_ord(&v[idx[a]], &v[idx[b]], desc) <= 0 ? idx[a++] : idx[b++];
            while (a < mid) tmp[o++] = idx[a++];
            while (b < hi)  tmp[o++] = idx[b++];
        }
        memcpy(idx, tmp, n * sizeof *idx);
    }
}
/* the elements of a scalar or an array as borrowed Values; the caller frees the buffer */
static Value *elems_of(Value v, size_t *n)
{
    if (!is_array(v)) {
        Value *b = malloc(sizeof *b);
        if (!b) abort();
        b[0] = v; *n = 1;
        return b;
    }
    ArrObj *a = as_arr(v);
    *n = (size_t)a->rows * a->cols;
    Value *b = malloc((*n ? *n : 1) * sizeof *b);
    if (!b) abort();
    for (size_t k = 0; k < *n; k++) b[k] = arr_get(a, k);
    return b;
}

static Value bi_order(Interp *I, Value *args, uint32_t n)
{
    bool desc = n == 2 ? desc_arg(I, args[1], "order") : false;
    sortable(I, args[0], "order");
    if (!is_array(args[0])) return val_int(1);
    ArrObj *a = as_arr(args[0]);
    if (a->rows != 1 && a->cols != 1 && (size_t)a->rows * a->cols != 0)
        runtime_error(I, "order: expected a vector (got %ux%u) — order one column, A[:, j], and index the rows with the result",
                      a->rows, a->cols);
    size_t nn; Value *v = elems_of(args[0], &nn);
    uint32_t *idx = malloc((nn ? nn : 1) * sizeof *idx), *tmp = malloc((nn ? nn : 1) * sizeof *tmp);
    if (!idx || !tmp) abort();
    order_sort(v, idx, tmp, nn, desc);
    Value out = val_array(ELT_INT, a->rows, a->cols);
    int64_t *o = (int64_t *)as_arr(out)->data;
    for (size_t k = 0; k < nn; k++) o[k] = (int64_t)idx[k] + 1;
    free(v); free(idx); free(tmp);
    return out;
}

/* sort(A, "desc"): by positions, so that the same ordering (and the same
 * place for nan) as order(A, "desc") is used. A matrix is sorted by column. */
static Value sort_desc(Interp *I, Value v)
{
    sortable(I, v, "sort");
    if (!is_array(v)) return value_retain(v);
    ArrObj *a = as_arr(v);
    uint32_t R = a->rows, C = a->cols;
    Value out = val_array(a->elt, R, C); ArrObj *o = as_arr(out);
    size_t nn = (size_t)R * C;
    bool vec = R == 1 || C == 1;
    size_t len = vec ? nn : R;
    Value    *buf = malloc((len ? len : 1) * sizeof *buf);
    uint32_t *idx = malloc((len ? len : 1) * sizeof *idx), *tmp = malloc((len ? len : 1) * sizeof *tmp);
    if (!buf || !idx || !tmp) abort();
    for (uint32_t c = 0; c < (vec ? 1u : C); c++) {
        for (size_t r = 0; r < len; r++) buf[r] = arr_get(a, vec ? r : r * C + c);
        order_sort(buf, idx, tmp, len, true);
        for (size_t r = 0; r < len; r++) arr_set(o, vec ? r : r * C + c, buf[idx[r]]);
    }
    free(buf); free(idx); free(tmp);
    return out;
}

/* argmax(x), argmin(x): the position (row-major, as find counts) of the
 * first largest or smallest element. max and min answer nan when an element
 * is missing; a position cannot be nan, so here a missing element is an
 * error that names "omit", and with "omit" the missing are passed over. */
static Value arg_extreme(Interp *I, Value *args, uint32_t n, bool want_max, const char *who)
{
    if (n == 2 && !is_omit(args[1])) runtime_error(I, "%s: the second argument can only be \"omit\"", who);
    bool omit = n == 2;
    Value v = args[0];
    if (v.kind == VAL_STRING || (is_array(v) && as_arr(v)->elt == ELT_STRING))
        runtime_error(I, "%s: undefined for strings — order(x) puts them in order", who);
    sortable(I, v, who);
    size_t nn; Value *e = elems_of(v, &nn);
    size_t best = 0; bool have = false; double bx = 0; size_t missing = 0; bool saw_missing = false;
    for (size_t k = 0; k < nn; k++) {
        double x = as_double(e[k]);
        if (isnan(x)) { if (!saw_missing) { saw_missing = true; missing = k; } continue; }
        if (!have || (want_max ? x > bx : x < bx)) { have = true; best = k; bx = x; }
    }
    free(e);
    if (nn == 0) runtime_error(I, "%s: empty array", who);
    if (saw_missing && !omit)
        runtime_error(I, "%s: element %zu is missing (nan) — %s(x, \"omit\") passes over the missing", who, missing + 1, who);
    if (!have) runtime_error(I, "%s: every element is missing (nan)", who);
    return val_int((int64_t)best + 1);
}
static Value bi_argmax(Interp *I, Value *args, uint32_t n) { return arg_extreme(I, args, n, true,  "argmax"); }
static Value bi_argmin(Interp *I, Value *args, uint32_t n) { return arg_extreme(I, args, n, false, "argmin"); }

/* match(x, table): for each element of x, the position of its first
 * occurrence in table, or 0. The primitive under set membership and under a
 * table join: table is ordered once, each x is found by bisection. nan
 * matches nothing, itself included. Numbers are looked for among numbers
 * and strings among strings; the other pairing is refused, not answered 0. */
static Value bi_match(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    for (int k = 0; k < 2; k++) if (!any_cplx(args[k])) sortable(I, args[k], "match");
    bool xs = args[0].kind == VAL_STRING || (is_array(args[0]) && as_arr(args[0])->elt == ELT_STRING);
    bool ts = args[1].kind == VAL_STRING || (is_array(args[1]) && as_arr(args[1])->elt == ELT_STRING);
    bool xe = is_array(args[0]) && (size_t)as_arr(args[0])->rows * as_arr(args[0])->cols == 0;
    bool te = is_array(args[1]) && (size_t)as_arr(args[1])->rows * as_arr(args[1])->cols == 0;
    if (xs != ts && !xe && !te)
        runtime_error(I, "match: cannot look for %s among %s", xs ? "strings" : "numbers", ts ? "strings" : "numbers");
    size_t nx, nt;
    Value *x = elems_of(args[0], &nx), *t = elems_of(args[1], &nt);
    uint32_t *idx = malloc((nt ? nt : 1) * sizeof *idx), *tmp = malloc((nt ? nt : 1) * sizeof *tmp);
    if (!idx || !tmp) abort();
    order_sort(t, idx, tmp, nt, false);
    size_t live = nt;                                 /* nan is last: leave it out of the search */
    while (live > 0 && val_is_nan(t[idx[live - 1]])) live--;
    Value out = is_array(args[0]) ? val_array(ELT_INT, as_arr(args[0])->rows, as_arr(args[0])->cols) : val_null();
    int64_t one = 0, *o = is_array(args[0]) ? (int64_t *)as_arr(out)->data : &one;
    for (size_t k = 0; k < nx; k++) {
        o[k] = 0;
        if (val_is_nan(x[k]) || te) continue;
        size_t lo = 0, hi = live;                     /* first position not below x[k] */
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (cmp_val_asc(&t[idx[mid]], &x[k]) < 0) lo = mid + 1; else hi = mid;
        }
        if (lo < live && cmp_val_asc(&t[idx[lo]], &x[k]) == 0) o[k] = (int64_t)idx[lo] + 1;
    }
    free(x); free(t); free(idx); free(tmp);
    return is_array(args[0]) ? out : val_int(one);
}

static Value numify(Value e) { return e.kind == VAL_BOOL ? val_int(e.as.b ? 1 : 0) : e; }

/* the running sums (products) of a into o */
static void cumulate_fill(Interp *I, ArrObj *a, ArrObj *o, Arith op)
{
    uint32_t R = a->rows, C = a->cols;
    Value id = (op == AR_MUL) ? val_int(1) : val_int(0);
    if (R == 1 || C == 1) {
        size_t nn = (size_t)R * C; Value acc = id;
        for (size_t k = 0; k < nn; k++) { acc = scalar_arith_k(I, op, acc, numify(arr_get(a, k))); arr_set(o, k, acc); }
    } else {
        for (uint32_t c = 0; c < C; c++) {
            Value acc = id;
            for (uint32_t r = 0; r < R; r++) {
                acc = scalar_arith_k(I, op, acc, numify(arr_get(a, (size_t)r * C + c)));
                arr_set(o, (size_t)r * C + c, acc);
            }
        }
    }
}
/* ... guarded: an element that is not a number raises in the middle, and
 * the array being filled used to be left behind (a leak the sanitizer
 * found in 0.1.43, when `cumsum[k = 1:3] str(k)` was one of ten thousand
 * generated reductions). */
static void cumulate_guarded(Interp *I, ArrObj *a, const Value *out, Arith op)
{
    jmp_buf saved; memcpy(saved, I->jmp, sizeof(jmp_buf));
    if (setjmp(I->jmp)) {
        value_release(*out);
        memcpy(I->jmp, saved, sizeof(jmp_buf));
        longjmp(I->jmp, 1);
    }
    cumulate_fill(I, a, as_arr(*out), op);
    memcpy(I->jmp, saved, sizeof(jmp_buf));
}
static Value cumulate(Interp *I, Value v, Arith op, const char *name)
{
    if (is_num(v)) return value_retain(v);
    if (v.kind == VAL_BOOL && op == AR_ADD) return val_int(v.as.b ? 1 : 0);   /* cumsum of a mask of one (0.2.9) */
    if (!is_array(v)) runtime_error(I, "%s: expected an array or number", name);
    ArrObj *a = as_arr(v);
    Value out = val_array(a->elt == ELT_BOOL ? ELT_INT : a->elt, a->rows, a->cols);
    cumulate_guarded(I, a, &out, op);
    return out;
}
static Value bi_cumsum(Interp *I, Value *args, uint32_t n)  { (void)n; return cumulate(I, args[0], AR_ADD, "cumsum"); }
static Value bi_cumprod(Interp *I, Value *args, uint32_t n) { (void)n; return cumulate(I, args[0], AR_MUL, "cumprod"); }

static Value bi_diff(Interp *I, Value *args, uint32_t n)
{
    (void)n; Value v = args[0];
    if (!is_array(v)) runtime_error(I, "diff: expected an array");
    ArrObj *a = as_arr(v);
    uint32_t R = a->rows, C = a->cols;
    /* the subtraction refuses strings; say so before the result is allocated
     * (0.1.73: it was left behind) */
    if (a->elt == ELT_STRING) runtime_error(I, "diff: expected numbers or dates, got String elements");
    /* Date - Date is a number of days: the result of differencing dates is
     * numeric. Until 0.1.73 it was stored back into a Date array, so
     * diff([Jan 1, Feb 1]) printed 1970-02-01 where it meant 31. */
    EltType relt = a->elt == ELT_BOOL ? ELT_INT : a->elt == ELT_DATE ? ELT_FLOAT : a->elt;
    if (R == 1 || C == 1) {
        size_t nn = (size_t)R * C, m = nn ? nn - 1 : 0;
        Value out = val_array(relt, R == 1 ? 1 : (uint32_t)m, R == 1 ? (uint32_t)m : 1);
        ArrObj *o = as_arr(out);
        for (size_t k = 0; k + 1 < nn; k++)
            arr_set(o, k, scalar_arith_k(I, AR_SUB, numify(arr_get(a, k + 1)), numify(arr_get(a, k))));
        return out;
    }
    Value out = val_array(relt, R ? R - 1 : 0, C); ArrObj *o = as_arr(out);
    for (uint32_t c = 0; c < C; c++)
        for (uint32_t r = 0; r + 1 < R; r++)
            arr_set(o, (size_t)r * C + c,
                    scalar_arith_k(I, AR_SUB, numify(arr_get(a, (size_t)(r + 1) * C + c)),
                                              numify(arr_get(a, (size_t)r * C + c))));
    return out;
}

/* v (a scalar or an array) repeated in an M-by-N grid: repmat's whole job, and tile's last step */
static Value repmat_core(Interp *I, Value v, int64_t M, int64_t N, const char *who)
{
    bool arr = is_array(v);
    uint32_t R = arr ? as_arr(v)->rows : 1, C = arr ? as_arr(v)->cols : 1;
    EltType relt = arr ? as_arr(v)->elt : scalar_elt(I, v);
    check_cells(I, (int64_t)R * M, (int64_t)C * N, who);   /* also bounds each side */
    uint32_t OR = (uint32_t)((int64_t)R * M), OC = (uint32_t)((int64_t)C * N);
    Value out = val_array(relt, OR, OC); ArrObj *o = as_arr(out);
    for (uint32_t i = 0; i < OR; i++)
        for (uint32_t j = 0; j < OC; j++)
            arr_set(o, (size_t)i * OC + j, arr ? arr_get(as_arr(v), (size_t)(i % R) * C + (j % C)) : v);
    return out;
}

static Value bi_repmat(Interp *I, Value *args, uint32_t n)
{
    int64_t M = as_dim(I, args[1], "repmat");
    int64_t N = (n == 3) ? as_dim(I, args[2], "repmat") : M;
    if (M < 0 || N < 0) runtime_error(I, "repmat: negative tile count");
    return repmat_core(I, args[0], M, N, "repmat");
}

/* tile(v, A): v stretched to A's shape — the explicit form of row/column
   broadcasting (only scalars broadcast by themselves). v may be a scalar, a
   1x1 array, a row as wide as A, a column as tall as A, or already A's shape;
   anything else is refused, and a row or column lying the wrong way is told so. */
static Value bi_tile(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value v = args[0], like = args[1];
    if (is_sparse(v)) runtime_error(I, "tile: the value to tile is sparse — dense() it first");
    uint32_t R = 1, C = 1;
    if (is_array(like))       { R = as_arr(like)->rows; C = as_arr(like)->cols; }
    else if (is_sparse(like)) { R = as_sp(like)->rows;  C = as_sp(like)->cols; }
    else runtime_error(I, "tile: the second argument is the matrix whose shape to match, got %s — "
                          "for m-by-n copies use repmat(A, m, n)", type_name(like.kind));
    if (!is_array(v)) return repmat_core(I, v, R, C, "tile");
    uint32_t r = as_arr(v)->rows, c = as_arr(v)->cols;
    if (r == R && c == C) return repmat_core(I, v, 1, 1, "tile");
    if (r == 1 && c == 1) return repmat_core(I, v, R, C, "tile");
    if (r == 1 && c == C) return repmat_core(I, v, R, 1, "tile");
    if (c == 1 && r == R) return repmat_core(I, v, 1, C, "tile");
    if ((r == 1 && c == R) || (c == 1 && r == C))
        runtime_error(I, "tile: a %ux%u array does not fit %ux%u, but its transpose does — tile(v', A)",
                      r, c, R, C);
    runtime_error(I, "tile: a %ux%u array does not fit %ux%u — tile takes a scalar, a 1x%u row or a %ux1 column",
                  r, c, R, C, C, R);
    return val_null();
}

/* scalar(x): the element of a 1x1 array, as a true scalar. A matrix product is
   always a matrix, so u' * u is [14]: this is the explicit crossing (dense()'s
   twin). A scalar passes through; any other shape or kind is refused. */
/* int(x), float(x) — the explicit crossings between the numeric kinds and
 * from Bool (entry 39). int REFUSES what is not whole: rounding is floor's,
 * ceil's, round's and trunc's business, and a conversion that rounded would
 * hide which of the four was meant. float is 1.0 * x that also takes a Bool:
 * the kinds above Float pass through, so it flows duals. */
static int64_t int_of_double(Interp *I, double x)
{
    if (!(x >= -9223372036854775808.0 && x < 9223372036854775808.0))   /* nan fails both */
        runtime_error(I, isnan(x) ? "int: nan is not a whole number"
                                  : "int: %g does not fit an Int", x);
    if (x != floor(x))
        runtime_error(I, "int: %.17g is not a whole number — floor, ceil, round or trunc makes one", x);
    return (int64_t)x;
}

static Value bi_int(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value v = args[0];
    if (is_array(v)) {
        ArrObj *a = as_arr(v);
        size_t nn = (size_t)a->rows * a->cols;
        if (a->elt == ELT_INT) return value_retain(v);
        if (a->elt != ELT_FLOAT && a->elt != ELT_BOOL)
            runtime_error(I, "int: expected real numbers or Bools, got %s elements", elt_name(a->elt));
        if (a->elt == ELT_FLOAT)              /* check everything before building: nothing to free on a raise */
            for (size_t k = 0; k < nn; k++) (void)int_of_double(I, ((const double *)a->data)[k]);
        Value out = val_array(ELT_INT, a->rows, a->cols);
        int64_t *o = (int64_t *)as_arr(out)->data;
        if (a->elt == ELT_FLOAT) for (size_t k = 0; k < nn; k++) o[k] = (int64_t)((const double *)a->data)[k];
        else                     for (size_t k = 0; k < nn; k++) o[k] = ((const unsigned char *)a->data)[k] != 0;
        return out;
    }
    if (is_sparse(v)) runtime_error(I, "int: the value is sparse — dense() it first");
    switch (v.kind) {
    case VAL_INT:   return v;
    case VAL_FLOAT: return val_int(int_of_double(I, v.as.f));
    case VAL_BOOL:  return val_int(v.as.b ? 1 : 0);
    default: runtime_error(I, "int: expected a real number or a Bool, got %s", type_name(v.kind));
    }
}

static Value bi_float(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value v = args[0];
    if (is_array(v)) {
        ArrObj *a = as_arr(v);
        size_t nn = (size_t)a->rows * a->cols;
        if (a->elt == ELT_FLOAT || a->elt == ELT_COMPLEX || a->elt == ELT_DUAL || a->elt == ELT_HDUAL)
            return value_retain(v);
        if (a->elt != ELT_INT && a->elt != ELT_BOOL)
            runtime_error(I, "float: expected numbers or Bools, got %s elements", elt_name(a->elt));
        Value out = val_array(ELT_FLOAT, a->rows, a->cols);
        double *o = (double *)as_arr(out)->data;
        if (a->elt == ELT_INT) for (size_t k = 0; k < nn; k++) o[k] = (double)((const int64_t *)a->data)[k];
        else                   for (size_t k = 0; k < nn; k++) o[k] = ((const unsigned char *)a->data)[k] ? 1.0 : 0.0;
        return out;
    }
    if (is_sparse(v)) return value_retain(v);          /* sparse values are Float already */
    switch (v.kind) {
    case VAL_INT:   return val_float((double)v.as.i);
    case VAL_BOOL:  return val_float(v.as.b ? 1.0 : 0.0);
    case VAL_FLOAT: case VAL_COMPLEX: case VAL_DUAL: case VAL_HDUAL: return v;
    default: runtime_error(I, "float: expected a number or a Bool, got %s", type_name(v.kind));
    }
}

static Value bi_scalar(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value v = args[0];
    if (is_array(v)) {
        ArrObj *a = as_arr(v);
        if (a->rows != 1 || a->cols != 1)
            runtime_error(I, "scalar: expected a 1x1 array, got %ux%u — index one element, or reduce it (sum, mean, norm)",
                          a->rows, a->cols);
        return value_retain(arr_get(a, 0));
    }
    if (is_sparse(v)) runtime_error(I, "scalar: the value is sparse — dense() it first");
    switch (v.kind) {
    case VAL_RECORD: case VAL_NULL: case VAL_CLOSURE: case VAL_BUILTIN:
        runtime_error(I, "scalar: expected a 1x1 array or a scalar, got %s", type_name(v.kind));
    default: break;
    }
    return value_retain(v);
}

static Value bi_flipud(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)n; Value v = args[0];
    if (!is_array(v)) return value_retain(v);
    ArrObj *a = as_arr(v); uint32_t R = a->rows, C = a->cols;
    Value out = val_array(a->elt, R, C); ArrObj *o = as_arr(out);
    for (uint32_t r = 0; r < R; r++)
        for (uint32_t c = 0; c < C; c++)
            arr_set(o, (size_t)r * C + c, arr_get(a, (size_t)(R - 1 - r) * C + c));
    return out;
}

static Value bi_fliplr(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)n; Value v = args[0];
    if (!is_array(v)) return value_retain(v);
    ArrObj *a = as_arr(v); uint32_t R = a->rows, C = a->cols;
    Value out = val_array(a->elt, R, C); ArrObj *o = as_arr(out);
    for (uint32_t r = 0; r < R; r++)
        for (uint32_t c = 0; c < C; c++)
            arr_set(o, (size_t)r * C + c, arr_get(a, (size_t)r * C + (C - 1 - c)));
    return out;
}

/* ---- random number generation ---- */
static void rng_dims(Interp *I, Value *args, uint32_t n, uint32_t off,
                     const char *name, uint32_t *rows, uint32_t *cols)
{
    uint32_t nd = n - off;
    if (nd == 0) { *rows = *cols = 1; return; }
    int64_t r = as_dim(I, args[off], name);
    int64_t c = (nd >= 2) ? as_dim(I, args[off + 1], name) : r;   /* one dim -> square */
    check_cells(I, r, c, name);
    *rows = (uint32_t)r; *cols = (uint32_t)c;
}

static Value bi_rng(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    rng_seed(I, (uint64_t)as_count(I, args[0], "rng"));
    return val_null();
}

static Value bi_rand(Interp *I, Value *args, uint32_t n)
{
    if (n == 0) return val_float(rng_uniform(I));
    uint32_t R, C; rng_dims(I, args, n, 0, "rand", &R, &C);
    Value out = val_array(ELT_FLOAT, R, C);
    double *d = (double *)as_arr(out)->data;
    size_t nn = (size_t)R * C;
    for (size_t k = 0; k < nn; k++) d[k] = rng_uniform(I);
    return out;
}

static Value bi_randn(Interp *I, Value *args, uint32_t n)
{
    if (n == 0) { double z0, z1; rng_normal_pair(I, &z0, &z1); return val_float(z0); }
    uint32_t R, C; rng_dims(I, args, n, 0, "randn", &R, &C);
    Value out = val_array(ELT_FLOAT, R, C);
    double *d = (double *)as_arr(out)->data;
    size_t nn = (size_t)R * C;
    for (size_t k = 0; k + 1 < nn; k += 2) rng_normal_pair(I, &d[k], &d[k + 1]);
    if (nn & 1) { double z0, z1; rng_normal_pair(I, &z0, &z1); d[nn - 1] = z0; }
    return out;
}

static Value bi_randi(Interp *I, Value *args, uint32_t n)
{
    int64_t lo = 1, hi;
    if (is_array(args[0])) {
        ArrObj *a = as_arr(args[0]);
        if ((size_t)a->rows * a->cols != 2) runtime_error(I, "randi: range must be [lo, hi]");
        lo = as_count(I, arr_get(a, 0), "randi");
        hi = as_count(I, arr_get(a, 1), "randi");
    } else {
        hi = as_count(I, args[0], "randi");
    }
    if (hi < lo) runtime_error(I, "randi: empty range");
    int64_t span = hi - lo + 1;
    if (n == 1) return val_int(lo + (int64_t)(rng_uniform(I) * (double)span));
    uint32_t R, C; rng_dims(I, args, n, 1, "randi", &R, &C);
    Value out = val_array(ELT_INT, R, C);
    int64_t *d = (int64_t *)as_arr(out)->data;
    size_t nn = (size_t)R * C;
    for (size_t k = 0; k < nn; k++) d[k] = lo + (int64_t)(rng_uniform(I) * (double)span);
    return out;
}

/* ---- floating-point predicates (elementwise -> logical) ---- */
static Value sc_isnan(Interp *I, Value v)
{
    (void)I;
    switch (v.kind) {
    case VAL_FLOAT:   return val_bool(isnan(v.as.f));
    case VAL_COMPLEX: return val_bool(isnan(v.as.z.re) || isnan(v.as.z.im));
    case VAL_DUAL:    return val_bool(isnan(v.as.d.v) || isnan(v.as.d.e));
    case VAL_HDUAL:   return val_bool(isnan(v.as.h.v) || isnan(v.as.h.e1) ||
                                      isnan(v.as.h.e2) || isnan(v.as.h.e12));
    default:          return val_bool(false);            /* int, bool: never NaN */
    }
}
static Value sc_isinf(Interp *I, Value v)
{
    (void)I;
    switch (v.kind) {
    case VAL_FLOAT:   return val_bool(isinf(v.as.f));
    case VAL_COMPLEX: return val_bool(isinf(v.as.z.re) || isinf(v.as.z.im));
    case VAL_DUAL:    return val_bool(isinf(v.as.d.v) || isinf(v.as.d.e));
    case VAL_HDUAL:   return val_bool(isinf(v.as.h.v) || isinf(v.as.h.e1) ||
                                      isinf(v.as.h.e2) || isinf(v.as.h.e12));
    default:          return val_bool(false);
    }
}
static Value sc_isfinite(Interp *I, Value v)
{
    (void)I;
    switch (v.kind) {
    case VAL_FLOAT:   return val_bool(isfinite(v.as.f));
    case VAL_COMPLEX: return val_bool(isfinite(v.as.z.re) && isfinite(v.as.z.im));
    case VAL_DUAL:    return val_bool(isfinite(v.as.d.v) && isfinite(v.as.d.e));
    case VAL_HDUAL:   return val_bool(isfinite(v.as.h.v) && isfinite(v.as.h.e1) &&
                                      isfinite(v.as.h.e2) && isfinite(v.as.h.e12));
    default:          return val_bool(true);             /* int, bool: always finite */
    }
}
static Value bi_isnan(Interp *I, Value *args, uint32_t n)    { (void)n; return map_unary(I, args[0], sc_isnan); }

/* entry 15: missing IS NaN, worn with intent. On strings, missing is "". */
/* ---- entry 16: calendar math (Howard Hinnant's civil algorithms) ---- */
static int64_t days_from_civil(int64_t y, int64_t m, int64_t d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int64_t yoe = y - era * 400;
    int64_t doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    int64_t doe = yoe * 365 + yoe/4 - yoe/100 + doy;
    return era * 146097 + doe - 719468;
}
/* A year, month or day as an integer. The bound is not a calendar rule (that
 * is days_from_civil's arithmetic): it keeps the cast and the arithmetic
 * defined. date(1e300, 1, 1) used to cast 1e300 to an int64. */
static int64_t date_part(Interp *I, Value v)
{
    double x = want_real(I, v, "date");
    if (!(x >= -1e9 && x <= 1e9))
        runtime_error(I, "date: year, month and day must be between -1e9 and 1e9, got %g", x);
    return (int64_t)x;
}
static void civil_from_days(double dd, int64_t *Y, int64_t *M, int64_t *D, double *frac)
{
    int64_t z = (int64_t)(dd >= 0 ? dd : dd - 0.999999);
    if (frac) *frac = dd - (double)z;
    int64_t za = z + 719468;
    int64_t era = (za >= 0 ? za : za - 146096) / 146097;
    int64_t doe = za - era * 146097;
    int64_t yoe = (doe - doe/1460 + doe/36524 - doe/146096) / 365;
    int64_t y = yoe + era * 400;
    int64_t doy = doe - (365*yoe + yoe/4 - yoe/100);
    int64_t mp = (5*doy + 2)/153;
    *D = doy - (153*mp+2)/5 + 1;
    *M = mp < 10 ? mp+3 : mp-9;
    *Y = *M <= 2 ? y + 1 : y;
}
static bool parse_iso_date(const char *p, uint32_t len, double *out)
{
    if (len < 10) return false;
    for (int i = 0; i < 10; i++) {
        char c = p[i];
        if (i == 4 || i == 7) { if (c != '-') return false; }
        else if (c < '0' || c > '9') return false;
    }
    int64_t y = (p[0]-'0')*1000 + (p[1]-'0')*100 + (p[2]-'0')*10 + (p[3]-'0');
    int64_t m = (p[5]-'0')*10 + (p[6]-'0');
    int64_t d = (p[8]-'0')*10 + (p[9]-'0');
    if (m < 1 || m > 12 || d < 1 || d > 31) return false;
    double v = (double)days_from_civil(y, m, d);
    if (len >= 19 && (p[10] == ' ' || p[10] == 'T')) {
        int hh = (p[11]-'0')*10 + (p[12]-'0');
        int mi = (p[14]-'0')*10 + (p[15]-'0');
        int ss = (p[17]-'0')*10 + (p[18]-'0');
        v += (hh*3600 + mi*60 + ss) / 86400.0;
    } else if (len != 10) return false;
    *out = v;
    return true;
}
static Value bi_date(Interp *I, Value *args, uint32_t n)
{
    if (n == 1 && args[0].kind == VAL_STRING) {
        StrObj *s = as_str(args[0]);
        double v;
        if (!parse_iso_date(s->data, s->len, &v))
            runtime_error(I, "date: expected \"YYYY-MM-DD\" or \"YYYY-MM-DD HH:MM:SS\", got '%.*s'",
                          (int)s->len, s->data);
        return val_date(v);
    }
    if (n == 3) {
        int64_t y = date_part(I, args[0]), m = date_part(I, args[1]), d = date_part(I, args[2]);
        if (m < 1 || m > 12 || d < 1 || d > 31)
            runtime_error(I, "date: month 1-12 and day 1-31, got (%lld, %lld)", (long long)m, (long long)d);
        return val_date((double)days_from_civil(y, m, d));
    }
    runtime_error(I, "date: date(\"YYYY-MM-DD\") or date(y, m, d)");
}
static Value bi_datestr(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (args[0].kind != VAL_DATE) runtime_error(I, "datestr: expected a date");
    char buf[40]; int64_t Y, M, D; double fr;
    civil_from_days(args[0].as.f, &Y, &M, &D, &fr);
    int len = snprintf(buf, sizeof buf, "%04lld-%02lld-%02lld",
                       (long long)Y, (long long)M, (long long)D);
    if (fr > 1e-9) {
        int s = (int)(fr * 86400.0 + 0.5);
        len += snprintf(buf + len, sizeof buf - (size_t)len, " %02d:%02d:%02d",
                        s/3600, (s/60)%60, s%60);
    }
    return val_string(buf, (uint32_t)len);
}
static Value bi_today(Interp *I, Value *args, uint32_t n)
{
    (void)I; (void)args; (void)n;
    return val_date((double)(time(NULL) / 86400));
}
#define DATE_PART(name, expr)                                                  \
static Value bi_##name(Interp *I, Value *args, uint32_t n)                     \
{                                                                              \
    (void)n;                                                                   \
    Value v = args[0];                                                         \
    if (v.kind == VAL_DATE) {                                                  \
        int64_t Y, M, D; civil_from_days(v.as.f, &Y, &M, &D, NULL);            \
        return val_int(expr);                                                  \
    }                                                                          \
    if (is_array(v) && as_arr(v)->elt == ELT_DATE) {                           \
        ArrObj *a = as_arr(v);                                                 \
        size_t c = (size_t)a->rows * a->cols;                                  \
        Value out = val_array(ELT_INT, a->rows, a->cols);                      \
        int64_t *o = (int64_t *)as_arr(out)->data;                             \
        for (size_t k = 0; k < c; k++) {                                       \
            int64_t Y, M, D;                                                   \
            civil_from_days(((const double *)a->data)[k], &Y, &M, &D, NULL);   \
            o[k] = (expr);                                                     \
        }                                                                      \
        return out;                                                            \
    }                                                                          \
    runtime_error(I, #name ": expected a date or date column");                \
}
DATE_PART(year, Y)
DATE_PART(month, M)
DATE_PART(day, D)
DATE_PART(quarter, (M + 2) / 3)
static Value bi_weekday(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value v = args[0];
    /* 1970-01-01 was a Thursday; Monday = 1 .. Sunday = 7 */
    if (v.kind == VAL_DATE) {
        int64_t z = (int64_t)(v.as.f >= 0 ? v.as.f : v.as.f - 0.999999);
        return val_int(((z % 7) + 10) % 7 + 1);
    }
    if (is_array(v) && as_arr(v)->elt == ELT_DATE) {
        ArrObj *a = as_arr(v);
        size_t c = (size_t)a->rows * a->cols;
        Value out = val_array(ELT_INT, a->rows, a->cols);
        int64_t *o = (int64_t *)as_arr(out)->data;
        for (size_t k = 0; k < c; k++) {
            double dd = ((const double *)a->data)[k];
            int64_t z = (int64_t)(dd >= 0 ? dd : dd - 0.999999);
            o[k] = ((z % 7) + 10) % 7 + 1;
        }
        return out;
    }
    runtime_error(I, "weekday: expected a date or date column");
}

static Value bi_ismissing(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    Value v = args[0];
    if (v.kind == VAL_STRING) return val_bool(as_str(v)->len == 0);
    if (is_array(v) && as_arr(v)->elt == ELT_STRING) {
        ArrObj *a = as_arr(v);
        size_t c = (size_t)a->rows * a->cols;
        Value out = val_array(ELT_BOOL, a->rows, a->cols);
        unsigned char *b = (unsigned char *)as_arr(out)->data;
        for (size_t k = 0; k < c; k++) {
            Value e = arr_get(a, k);
            b[k] = e.kind == VAL_STRING && as_str(e)->len == 0;
        }
        return out;
    }
    return map_unary(I, v, sc_isnan);
}

/* dropmissing(t): remove rows of a record-of-columns where any column is
 * missing (NaN in a number or in either part of one, "" strings). */
static Value bi_dropmissing(Interp *I, Value *args, uint32_t n)
{
    (void)n;
    if (args[0].kind != VAL_RECORD) runtime_error(I, "dropmissing: expected a record of columns");
    RecObj *r = as_rec(args[0]);
    if (r->count == 0) return value_retain(args[0]);
    uint32_t rows = 0; bool have = false;
    for (uint32_t c = 0; c < r->count; c++) {
        if (!is_array(r->vals[c]))
            runtime_error(I, "dropmissing: field '%.*s' is not a column",
                          (int)r->keylens[c], r->keys[c]);
        ArrObj *a = as_arr(r->vals[c]);
        uint32_t rr = (uint32_t)((size_t)a->rows * a->cols);
        if (!have) { rows = rr; have = true; }
        else if (rr != rows) runtime_error(I, "dropmissing: columns differ in length");
    }
    bool *keep2 = calloc(rows ? rows : 1, sizeof *keep2);
    if (!keep2) abort();
    for (uint32_t i = 0; i < rows; i++) keep2[i] = true;
    for (uint32_t c = 0; c < r->count; c++) {
        ArrObj *a = as_arr(r->vals[c]);
        for (uint32_t i = 0; i < rows; i++) {
            Value e = arr_get(a, i);
            if ((e.kind == VAL_FLOAT && isnan(e.as.f)) || (e.kind == VAL_COMPLEX && cplx_nan(e.as.z)) ||
                (e.kind == VAL_STRING && as_str(e)->len == 0)) keep2[i] = false;
        }
    }
    uint32_t kept = 0;
    for (uint32_t i = 0; i < rows; i++) kept += keep2[i];
    Value out = val_record(r->count);
    RecObj *o = as_rec(out);
    for (uint32_t c = 0; c < r->count; c++) {
        ArrObj *a = as_arr(r->vals[c]);
        Value col = val_array(a->elt, kept, 1);
        uint32_t w = 0;
        for (uint32_t i = 0; i < rows; i++)
            if (keep2[i]) arr_set(as_arr(col), w++, arr_get(a, i));
        o->keys[c] = r->keys[c]; o->keylens[c] = r->keylens[c];
        o->vals[c] = col;
    }
    free(keep2);
    return out;
}

static Value bi_isinf(Interp *I, Value *args, uint32_t n)    { (void)n; return map_unary(I, args[0], sc_isinf); }
static Value bi_isfinite(Interp *I, Value *args, uint32_t n) { (void)n; return map_unary(I, args[0], sc_isfinite); }

static double cmp_key(Interp *I, Value v)
{
    switch (v.kind) {
    case VAL_INT:   return (double)v.as.i;
    case VAL_FLOAT: return v.as.f;
    case VAL_BOOL:  return v.as.b ? 1.0 : 0.0;
    case VAL_DUAL:  return v.as.d.v;               /* value-part ordering, like < */
    case VAL_HDUAL: return v.as.h.v;
    default:        runtime_error(I, "min/max: undefined for %s", type_name(v.kind));
    }
}
/* NaN is missing data and propagates (entry 15): the smaller or larger of a
 * number and a missing value is missing, whichever side it is on. (A bare
 * comparison would return the right-hand operand whenever either is NaN,
 * so max(nan, 1) and max(1, nan) used to differ.) */
static Value sc_min(Interp *I, Value a, Value b)
{
    double x = cmp_key(I, a), y = cmp_key(I, b);
    if (isnan(x)) return a;
    if (isnan(y)) return b;
    return x <= y ? a : b;
}
static Value sc_max(Interp *I, Value a, Value b)
{
    double x = cmp_key(I, a), y = cmp_key(I, b);
    if (isnan(x)) return a;
    if (isnan(y)) return b;
    return x >= y ? a : b;
}

static void def_builtin(EnvObj *e, const char *name, BuiltinFn fn, uint32_t lo, uint32_t hi)
{
    Value b = val_builtin(name, fn, lo, hi);
    for (size_t k = 0; k < sizeof NO_MASK / sizeof *NO_MASK; k++)
        if (strcmp(name, NO_MASK[k]) == 0) as_blt(b)->no_mask = true;
    env_define(e, name, (uint32_t)strlen(name), b);
    value_release(b);
}

EnvObj *globals_new(void)
{
    EnvObj *e = env_new(nullptr);
    def_builtin(e, "print", bi_print, 0, UINT32_MAX);
    def_builtin(e, "sum",   bi_sum,   1, 3);
    def_builtin(e, "size",  bi_size,  1, 1);
    def_builtin(e, "sparse", bi_sparse, 1, 5);
    def_builtin(e, "dense", bi_dense, 1, 1);
    def_builtin(e, "nnz", bi_nnz, 1, 1);
    def_builtin(e, "speye", bi_speye, 1, 1);
    def_builtin(e, "sprand", bi_sprand, 3, 3);
    def_builtin(e, "sprandn", bi_sprandn, 3, 3);
    def_builtin(e, "map",   bi_map,   2, 2);
    def_builtin(e, "pmap",    bi_pmap,    2, 3);
    def_builtin(e, "abs",   bi_abs,   1, 1);
    def_builtin(e, "sqrt",  bi_sqrt,  1, 1);
    def_builtin(e, "zeros", bi_zeros, 2, 2);
    def_builtin(e, "ones",  bi_ones,  2, 2);
    def_builtin(e, "any",   bi_any,   1, 2);
    def_builtin(e, "all",   bi_all,   1, 2);
    def_builtin(e, "eye",     bi_eye,     1, 1);
    def_builtin(e, "diag",    bi_diag,    1, 1);
    def_builtin(e, "trace",   bi_trace,   1, 1);
    def_builtin(e, "det",     bi_det,     1, 1);
    def_builtin(e, "inv",     bi_inv,     1, 1);
    def_builtin(e, "rcond",   bi_rcond,   1, 1);
    def_builtin(e, "dot",     bi_dot,     2, 2);
    def_builtin(e, "norm",    bi_norm,    1, 2);
    def_builtin(e, "kron",    bi_kron,    2, 2);
    def_builtin(e, "reshape", bi_reshape, 3, 3);
    def_builtin(e, "tensor",   bi_tensor,   1, 2);
    def_builtin(e, "outer",    bi_outer,    2, TEN_MAX_RANK);
    def_builtin(e, "contract", bi_contract, 3, 4);
    def_builtin(e, "permute",  bi_permute,  2, 2);
    def_builtin(e, "ndims",    bi_ndims,    1, 1);
    def_builtin(e, "kind",     bi_kind,     1, 1);
    def_builtin(e, "elt",      bi_elt,      1, 1);
    def_builtin(e, "tapegrad", bi_tapegrad, 2, 2);
    def_builtin(e, "coskew",   bi_coskew,   1, 1);
    def_builtin(e, "cokurt",   bi_cokurt,   1, 1);
    def_builtin(e, "linspace",bi_linspace,3, 3);
    def_builtin(e, "lu",      bi_lu,      1, 1);
    def_builtin(e, "lusolve", bi_lusolve, 2, 2);
    def_builtin(e, "qr",      bi_qr,      1, 2);
    def_builtin(e, "chol",    bi_chol,    1, 1);
    def_builtin(e, "ksmooth", bi_ksmooth, 2, 3);
    def_builtin(e, "eig",     bi_eig,     1, 1);
    def_builtin(e, "schur",   bi_schur,   1, 2);
    def_builtin(e, "ordschur", bi_ordschur, 2, 2);
    def_builtin(e, "svd",     bi_svd,     1, 1);
    def_builtin(e, "pinv",    bi_pinv,    1, 2);
    def_builtin(e, "rank",    bi_rank,    1, 2);
    def_builtin(e, "nullspace", bi_nullspace, 1, 2);
    def_builtin(e, "expm",    bi_expm,    1, 1);
    def_builtin(e, "interp1", bi_interp1, 3, 5);
    def_builtin(e, "fft",     bi_fft,     1, 2);
    def_builtin(e, "ifft",    bi_ifft,    1, 2);
    def_builtin(e, "exp",     bi_exp,     1, 1);
    def_builtin(e, "log",     bi_log,     1, 1);
    def_builtin(e, "ast",     bi_ast,     1, 1);
    def_builtin(e, "dual",    bi_dual,    2, 2);
    def_builtin(e, "hdual",   bi_hdual,   3, 4);
    def_builtin(e, "hdualval", bi_hdualval, 1, 1);
    def_builtin(e, "hdual12", bi_hdual12, 1, 1);
    def_builtin(e, "dualval", bi_dualval, 1, 1);
    def_builtin(e, "dualeps", bi_dualeps, 1, 1);
    def_builtin(e, "sin",     bi_sin,     1, 1);
    def_builtin(e, "cos",     bi_cos,     1, 1);
    def_builtin(e, "tan",     bi_tan,     1, 1);
    def_builtin(e, "floor",   bi_floor,   1, 1);
    def_builtin(e, "ceil",    bi_ceil,    1, 1);
    def_builtin(e, "round",   bi_round,   1, 1);
    def_builtin(e, "trunc",   bi_trunc,   1, 1);
    def_builtin(e, "ln",      bi_log,     1, 1);
    def_builtin(e, "log10",   bi_log10,   1, 1);
    def_builtin(e, "log2",    bi_log2,    1, 1);
    def_builtin(e, "asin",    bi_asin,    1, 1);
    def_builtin(e, "acos",    bi_acos,    1, 1);
    def_builtin(e, "atan",    bi_atan,    1, 1);
    def_builtin(e, "sinh",    bi_sinh,    1, 1);
    def_builtin(e, "cosh",    bi_cosh,    1, 1);
    def_builtin(e, "tanh",    bi_tanh,    1, 1);
    def_builtin(e, "asinh",   bi_asinh,   1, 1);
    def_builtin(e, "acosh",   bi_acosh,   1, 1);
    def_builtin(e, "atanh",   bi_atanh,   1, 1);
    def_builtin(e, "sign",    bi_sign,    1, 1);
    def_builtin(e, "real",    bi_real,    1, 1);
    def_builtin(e, "imag",    bi_imag,    1, 1);
    def_builtin(e, "conj",    bi_conj,    1, 1);
    def_builtin(e, "angle",   bi_angle,   1, 1);
    def_builtin(e, "arg",     bi_angle,   1, 1);
    def_builtin(e, "cbrt",    bi_cbrt,    1, 1);
    def_builtin(e, "gamma",   bi_gamma,   1, 1);
    def_builtin(e, "lgamma",  bi_lgamma,  1, 1);
    def_builtin(e, "erf",     bi_erf,     1, 1);
    def_builtin(e, "erfc",    bi_erfc,    1, 1);
    def_builtin(e, "beta",    bi_beta,    2, 2);
    def_builtin(e, "lbeta",   bi_lbeta,   2, 2);
    def_builtin(e, "gammainc",bi_gammainc,2, 2);
    def_builtin(e, "betainc", bi_betainc, 3, 3);
    def_builtin(e, "norminv", bi_norminv, 1, 1);
    def_builtin(e, "digamma", bi_digamma, 1, 1);
    def_builtin(e, "besselj", bi_besselj, 2, 2);
    def_builtin(e, "bessely", bi_bessely, 2, 2);
    def_builtin(e, "atan2",   bi_atan2,   2, 2);
    def_builtin(e, "hypot",   bi_hypot,   2, 2);
    def_builtin(e, "mod",     bi_mod,     2, 2);
    def_builtin(e, "rem",     bi_rem,     2, 2);
    def_builtin(e, "min",     bi_min,     1, 4);
    def_builtin(e, "max",     bi_max,     1, 4);
    /* mathematical constants (values, not functions; shadowable like builtins) */
    env_define(e, "pi",  2, val_float(3.14159265358979323846));
    env_define(e, "e",   1, val_float(2.71828182845904523536));
    env_define(e, "eulergamma", 10, val_float(0.57721566490153286061));
    env_define(e, "phi", 3, val_float(1.61803398874989484820));
    env_define(e, "eps", 3, val_float(2.2204460492503131e-16));
    env_define(e, "inf", 3, val_float(INFINITY));
    env_define(e, "nan", 3, val_float(NAN));
    def_builtin(e, "pwd",   bi_pwd,   0, 0);
    def_builtin(e, "cd",    bi_cd,    0, 1);
    def_builtin(e, "ls",    bi_ls,    0, 1);
    def_builtin(e, "run",     bi_run,     1, 2);
    def_builtin(e, "lookfor", bi_lookfor, 0, 1);
    def_builtin(e, "load",    bi_load,    1, 1);
    def_builtin(e, "export",  bi_export,  1, UINT32_MAX);
    def_builtin(e, "eval",    bi_eval_str, 1, 2);
    def_builtin(e, "try",     bi_try,     1, 2);
    def_builtin(e, "names",   bi_names,   0, 1);
    def_builtin(e, "input",   bi_input,   0, 1);
    def_builtin(e, "pause",   bi_pause,   0, 1);
    def_builtin(e, "save",    bi_save,    1, 1);
    def_builtin(e, "body",    bi_body,    1, 1);
    def_builtin(e, "clear",   bi_clear,   0, UINT32_MAX);
    def_builtin(e, "keep" ,   bi_keep ,   1, UINT32_MAX);
    def_builtin(e, "mem",     bi_mem,     0, 0);
    def_builtin(e, "tic",     bi_tic,     0, 0);
    def_builtin(e, "toc",     bi_toc,     0, 0);
    def_builtin(e, "unique",  bi_unique,  1, 1);
    def_builtin(e, "cov",     bi_cov,     1, 3);
    def_builtin(e, "corr",    bi_corr,    1, 2);
    def_builtin(e, "var",     bi_var,     1, 4);
    def_builtin(e, "std",     bi_std,     1, 4);
    def_builtin(e, "median",  bi_median,  1, 3);
    def_builtin(e, "quantile",bi_quantile,2, 3);
    def_builtin(e, "mean",    bi_mean,    1, 3);
    def_builtin(e, "sumsq",   bi_sumsq,   1, 3);
    def_builtin(e, "demean",  bi_demean,  1, 3);
    def_builtin(e, "prod",    bi_prod,    1, 2);
    def_builtin(e, "length",  bi_length,  1, 1);
    def_builtin(e, "numel",   bi_numel,   1, 1);
    def_builtin(e, "find",    bi_find,    1, 1);
    def_builtin(e, "pick",    bi_pick,    3, 3);
    def_builtin(e, "sort",    bi_sort,    1, 2);
    def_builtin(e, "order",   bi_order,   1, 2);
    def_builtin(e, "argmax",  bi_argmax,  1, 2);
    def_builtin(e, "argmin",  bi_argmin,  1, 2);
    def_builtin(e, "match",   bi_match,   2, 2);
    def_builtin(e, "cumsum",  bi_cumsum,  1, 1);
    def_builtin(e, "cumprod", bi_cumprod, 1, 1);
    def_builtin(e, "diff",    bi_diff,    1, 1);
    def_builtin(e, "repmat",  bi_repmat,  2, 3);
    def_builtin(e, "tile",    bi_tile,    2, 2);
    def_builtin(e, "scalar",  bi_scalar,  1, 1);
    def_builtin(e, "int",     bi_int,     1, 1);
    def_builtin(e, "float",   bi_float,   1, 1);
    def_builtin(e, "flipud",  bi_flipud,  1, 1);
    def_builtin(e, "fliplr",  bi_fliplr,  1, 1);
    def_builtin(e, "rng",     bi_rng,     1, 1);
    def_builtin(e, "rand",    bi_rand,    0, 2);
    def_builtin(e, "randn",   bi_randn,   0, 2);
    def_builtin(e, "randi",   bi_randi,   1, 3);
    def_builtin(e, "isnan",    bi_isnan,    1, 1);
    def_builtin(e, "isinf",    bi_isinf,    1, 1);
    def_builtin(e, "isfinite", bi_isfinite, 1, 1);
    def_builtin(e, "upper",      bi_upper,      1, 1);
    def_builtin(e, "lower",      bi_lower,      1, 1);
    def_builtin(e, "trim",       bi_trim,       1, 1);
    def_builtin(e, "contains",   bi_contains,   2, 2);
    def_builtin(e, "strfind",    bi_strfind,    2, 2);
    def_builtin(e, "startswith", bi_startswith, 2, 2);
    def_builtin(e, "endswith",   bi_endswith,   2, 2);
    def_builtin(e, "strrep",     bi_strrep,     3, 3);
    def_builtin(e, "str",        bi_str,        1, 1);
    def_builtin(e, "num",        bi_num,        1, 1);
    def_builtin(e, "fmt",        bi_fmt,        1, UINT32_MAX);
    def_builtin(e, "error",     bi_error,    1, UINT32_MAX);
    def_builtin(e, "assert",    bi_assert,   1, UINT32_MAX);
    def_builtin(e, "strsplit",  bi_strsplit, 2, 2);
    def_builtin(e, "strjoin",   bi_strjoin,  2, 2);
    def_builtin(e, "fields", bi_fields, 1, 1);
    def_builtin(e, "getfield", bi_getfield, 2, 2);
    def_builtin(e, "setfield", bi_setfield, 3, 3);
    def_builtin(e, "exit",   bi_exit,        0, 1);
    def_builtin(e, "quit",   bi_exit,        0, 1);
    def_builtin(e, "manual", bi_manual_stub, 0, 1);
    def_builtin(e, "tutor",  bi_tutor_stub,  0, 1);
    def_builtin(e, "pretty", bi_pretty_stub, 0, 1);
    def_builtin(e, "more",   bi_more_stub,   0, 1);
    def_builtin(e, "who",   bi_who,   0, 2);
    def_builtin(e, "whov",  bi_whov,  0, 1);
    def_builtin(e, "whof",  bi_whof,  0, 1);
    def_builtin(e, "whor",  bi_whor,  0, 1);
    def_builtin(e, "whos",  bi_whos,  0, 0);
    def_builtin(e, "version", bi_version, 0, 0);
    def_builtin(e, "nlmin",      bi_nlmin,      2, 3);
    def_builtin(e, "ismissing",  bi_ismissing,  1, 1);
    def_builtin(e, "date",       bi_date,       1, 3);
    def_builtin(e, "datestr",    bi_datestr,    1, 1);
    def_builtin(e, "today",      bi_today,      0, 0);
    def_builtin(e, "year",       bi_year,       1, 1);
    def_builtin(e, "month",      bi_month,      1, 1);
    def_builtin(e, "day",        bi_day,        1, 1);
    def_builtin(e, "quarter",    bi_quarter,    1, 1);
    def_builtin(e, "weekday",    bi_weekday,    1, 1);
    def_builtin(e, "dropmissing", bi_dropmissing, 1, 1);
    def_builtin(e, "packeur",    bi_packeur,    0, 0);
    def_builtin(e, "buildinfo", bi_buildinfo, 0, 0);
    def_builtin(e, "now",   bi_now,   0, 0);
    def_builtin(e, "help",  bi_help,  0, 1);
    def_builtin(e, "system",bi_system,1, 1);
    def_builtin(e, "dis",   bi_dis,   1, 1);
    def_builtin(e, "fzero",    bi_fzero,    3, 3);
    def_builtin(e, "fminbnd",  bi_fminbnd,  3, 3);
    def_builtin(e, "integral", bi_integral, 3, 4);
    def_builtin(e, "readcsv",  bi_readcsv,  1, 2);
    def_builtin(e, "writecsv", bi_writecsv, 2, 3);
    def_builtin(e, "readtable",bi_readtable,1, 2);
    def_builtin(e, "plot",  bi_plot,  1, 3);
    def_builtin(e, "hist",  bi_hist,  1, 3);
    def_builtin(e, "format",bi_format,0, 2);
    e->n_protected = e->count;   /* everything above is the standard library */
    return e;
}

Value eval_map_builtin(void)
{
    return val_builtin("map", bi_map, 2, 2);
}

Value eval_map_reduce_builtin(void)
{
    return val_builtin("map", bi_map_reduce, 3, 5);
}
