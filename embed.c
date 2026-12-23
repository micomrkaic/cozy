#define _POSIX_C_SOURCE 200809L
/* embed.c — Cozy as a library (see cozy.h): a persistent session driven by
 * strings, for C programs that want the language as their numerical engine.
 * The native twin of wasm_api.c, which serves the browser page: the same
 * loop as vmtest.c, output captured into a buffer the caller reads. What it
 * adds is the way back for numbers — cozy_matrix() hands a global's
 * elements over as doubles, so a host never parses printed digits. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "arena.h"
#include "parser.h"
#include "value.h"
#include "eval.h"
#include "vm.h"
#include "nrt.h"
#include "version.h"
#include "cozy.h"

/* vmtest.c's Keep, once more: accepted (arena, source) pairs stay alive for
 * the session because identifiers point into their source text. */
typedef struct { Arena **arenas; char **srcs; size_t len, cap; } Keep;
static void keep_push(Keep *k, Arena *a, char *s)
{
    if (k->len == k->cap) {
        k->cap = k->cap ? k->cap * 2 : 16;
        k->arenas = realloc(k->arenas, k->cap * sizeof *k->arenas);
        k->srcs   = realloc(k->srcs,   k->cap * sizeof *k->srcs);
        if (!k->arenas || !k->srcs) abort();
    }
    k->arenas[k->len] = a; k->srcs[k->len] = s; k->len++;
}

static Interp  I;
static EnvObj *globals;
static Keep    keep;
static bool    g_sandboxed;
static char   *g_out;          /* what the last eval printed; owned here */
static size_t  g_out_len;
static bool    g_ok = true;

#ifdef __EMSCRIPTEN__
/* eval.c's pause() calls this in a wasm build; an embedded session has no
 * page to wait on, so it returns at once (as wasm_test_stub.c does). */
void nu_wasm_pause(const char *msg, uint32_t mlen) { (void)msg; (void)mlen; }
#endif

void cozy_open(void)
{
    if (globals) return;                 /* one session; opening twice is harmless */
    interp_init(&I);
    globals = globals_new();
}

const char *cozy_version(void) { return COZY_VERSION; }
void cozy_set_home(const char *dir) { load_set_home(dir); }
bool cozy_ok(void) { return g_ok; }
const char *cozy_output(void) { return g_out ? g_out : ""; }

const char *cozy_eval(const char *source)
{
    if (!globals) cozy_open();
    free(g_out); g_out = NULL; g_out_len = 0; g_ok = true;
    FILE *cap = open_memstream(&g_out, &g_out_len);
    if (!cap) { g_ok = false; return "internal: out of memory\n"; }
    value_set_out(cap);

    char *src = strdup(source ? source : "");
    Arena *a = arena_new();
    Parser p;
    parser_init(&p, src, a);
    AstNode *prog = parser_parse(&p);
    if (p.had_error) {
        fprintf(cap, "  parse error at %u:%u: %s\n", p.err_tok.line, p.err_tok.col, p.err_msg);
        g_ok = false;
        arena_free(a); free(src);
    } else {
        Value r = vm_eval_program(&I, prog, globals, /*echo=*/true);
        if (I.had_error) {
            fprintf(cap, "  error at %u:%u: %s\n", I.cur_line, I.cur_col, I.err);
            g_ok = false;
        }
        value_release(r);
        if (I.line_borrows_src) keep_push(&keep, a, src);
        else { arena_free(a); free(src); }
    }
    fclose(cap);                         /* finalizes g_out */
    value_set_out(NULL);
    return g_out ? g_out : "";
}

/* ---- the way back for numbers ---------------------------------------- */
#define SLOTS 4                          /* results a host may hold at once */
static double *slot[SLOTS];
static size_t  slot_cap[SLOTS];
static int     slot_next;

const double *cozy_matrix(const char *name, int *rows, int *cols)
{
    int r = 0, c = 0;
    const double *out = NULL;
    Value v;
    if (globals && name && env_lookup(globals, name, (uint32_t)strlen(name), &v)) {
        size_t n = 0;
        if (v.kind == VAL_INT || v.kind == VAL_FLOAT || v.kind == VAL_BOOL) { r = c = 1; n = 1; }
        else if (v.kind == VAL_ARRAY) {
            ArrObj *arr = as_arr(v);
            if (arr->elt == ELT_INT || arr->elt == ELT_FLOAT || arr->elt == ELT_BOOL) {
                r = (int)arr->rows; c = (int)arr->cols; n = (size_t)arr->rows * arr->cols;
            }
        }
        if (r && c) {
            int k = slot_next; slot_next = (slot_next + 1) % SLOTS;
            if (n > slot_cap[k]) {
                double *grown = realloc(slot[k], n * sizeof(double));
                if (!grown) { value_release(v); if (rows) *rows = 0; if (cols) *cols = 0; return NULL; }
                slot[k] = grown; slot_cap[k] = n;
            }
            double *d = slot[k];
            if (v.kind == VAL_INT) d[0] = (double)v.as.i;
            else if (v.kind == VAL_FLOAT) d[0] = v.as.f;
            else if (v.kind == VAL_BOOL) d[0] = v.as.b ? 1.0 : 0.0;
            else {
                ArrObj *arr = as_arr(v);
                for (size_t i = 0; i < n; i++)
                    d[i] = arr->elt == ELT_FLOAT ? ((double *)arr->data)[i]
                         : arr->elt == ELT_INT   ? (double)((int64_t *)arr->data)[i]
                         :                         (((const unsigned char *)arr->data)[i] ? 1.0 : 0.0);
            }
            out = d;
        }
        value_release(v);
    }
    if (rows) *rows = r;
    if (cols) *cols = c;
    return out;
}

bool cozy_scalar(const char *name, double *value)
{
    Value v;
    if (!globals || !name || !env_lookup(globals, name, (uint32_t)strlen(name), &v)) return false;
    bool ok = true;
    if (v.kind == VAL_INT) *value = (double)v.as.i;
    else if (v.kind == VAL_FLOAT) *value = v.as.f;
    else if (v.kind == VAL_BOOL) *value = v.as.b ? 1.0 : 0.0;
    else ok = false;
    value_release(v);
    return ok;
}

const char *cozy_string(const char *name)
{
    Value v;
    if (!globals || !name || !env_lookup(globals, name, (uint32_t)strlen(name), &v)) return NULL;
    const char *s = v.kind == VAL_STRING ? as_str(v)->data : NULL;
    value_release(v);                    /* the global still holds its own reference */
    return s;
}

/* ======================================================================
 * Typed values, compiled expressions, sandbox (see cozy.h).
 * ====================================================================== */
struct CozyValue { Value v; uint32_t rc; };
struct CozyExpr  { Value fn; };          /* a closure, held with one reference */

static CozyValue *wrap(Value v)          /* takes ownership of v (+1) */
{
    CozyValue *w = malloc(sizeof *w);
    if (!w) { value_release(v); return NULL; }
    w->v = v; w->rc = 1;
    return w;
}
CozyValue *cozy_null(void)          { return wrap(val_null()); }
CozyValue *cozy_bool(bool b)        { return wrap(val_bool(b)); }
CozyValue *cozy_num(double x)       { return wrap(val_float(x)); }
CozyValue *cozy_str(const char *s)  { return wrap(val_string(s ? s : "", (uint32_t)strlen(s ? s : ""))); }
CozyValue *cozy_mat(int rows, int cols, const double *d)
{
    if (rows <= 0 || cols <= 0 || !d) return NULL;
    Value a = val_array(ELT_FLOAT, (uint32_t)rows, (uint32_t)cols);
    memcpy(as_arr(a)->data, d, (size_t)rows * (size_t)cols * sizeof(double));
    return wrap(a);
}
CozyValue *cozy_retain(CozyValue *v) { if (v) v->rc++; return v; }
void cozy_release(CozyValue *v)
{
    if (!v || --v->rc) return;
    value_release(v->v);
    free(v);
}

static bool real_array(const Value *v)
{
    if (v->kind != VAL_ARRAY) return false;
    EltType t = as_arr(*v)->elt;
    return t == ELT_INT || t == ELT_FLOAT || t == ELT_BOOL;
}
CozyKind cozy_kind(const CozyValue *w)
{
    if (!w) return COZY_NULL;
    switch (w->v.kind) {
    case VAL_NULL:   return COZY_NULL;
    case VAL_BOOL:   return COZY_BOOL;
    case VAL_INT: case VAL_FLOAT: return COZY_NUMBER;
    case VAL_STRING: return COZY_STRING;
    case VAL_RECORD: return COZY_RECORD;
    case VAL_ARRAY:  return real_array(&w->v) ? COZY_MATRIX : COZY_OTHER;
    default:         return COZY_OTHER;
    }
}
static double elt_at(const ArrObj *a, size_t i)
{
    return a->elt == ELT_FLOAT ? ((const double *)a->data)[i]
         : a->elt == ELT_INT   ? (double)((const int64_t *)a->data)[i]
         :                       (((const unsigned char *)a->data)[i] ? 1.0 : 0.0);
}
bool cozy_to_double(const CozyValue *w, double *out)
{
    if (!w) return false;
    const Value *v = &w->v;
    if (v->kind == VAL_INT)   { *out = (double)v->as.i; return true; }
    if (v->kind == VAL_FLOAT) { *out = v->as.f; return true; }
    if (v->kind == VAL_BOOL)  { *out = v->as.b ? 1.0 : 0.0; return true; }
    if (real_array(v)) {
        const ArrObj *a = as_arr(*v);
        if ((size_t)a->rows * a->cols == 1) { *out = elt_at(a, 0); return true; }
    }
    return false;
}
bool cozy_dims(const CozyValue *w, int *rows, int *cols)
{
    if (!w) return false;
    if (real_array(&w->v)) {
        const ArrObj *a = as_arr(w->v);
        if (rows) *rows = (int)a->rows;
        if (cols) *cols = (int)a->cols;
        return true;
    }
    if (w->v.kind == VAL_INT || w->v.kind == VAL_FLOAT || w->v.kind == VAL_BOOL) {
        if (rows) *rows = 1;
        if (cols) *cols = 1;
        return true;
    }
    return false;
}
bool cozy_copy_matrix(const CozyValue *w, double *out, size_t cap)
{
    int r, c;
    if (!cozy_dims(w, &r, &c)) return false;
    size_t n = (size_t)r * (size_t)c;
    if (n > cap) return false;
    if (real_array(&w->v)) {
        const ArrObj *a = as_arr(w->v);
        for (size_t i = 0; i < n; i++) out[i] = elt_at(a, i);
    } else cozy_to_double(w, out);
    return true;
}
const char *cozy_to_string(const CozyValue *w)
{
    return w && w->v.kind == VAL_STRING ? as_str(w->v)->data : NULL;
}
CozyValue *cozy_field(const CozyValue *w, const char *name)
{
    if (!w || !name || w->v.kind != VAL_RECORD) return NULL;
    const RecObj *r = as_rec(w->v);
    size_t n = strlen(name);
    for (uint32_t i = 0; i < r->count; i++)
        if (r->keylens[i] == n && memcmp(r->keys[i], name, n) == 0)
            return wrap(value_retain(r->vals[i]));
    return NULL;
}
char *cozy_format(const CozyValue *w)
{
    if (!w) return strdup("");
    char *buf = NULL; size_t len = 0;
    FILE *f = open_memstream(&buf, &len);
    if (!f) return NULL;
    value_print(f, w->v);
    fclose(f);
    return buf;
}

static void put_err(char *err, size_t cap, const char *msg)
{
    if (err && cap) snprintf(err, cap, "%s", msg ? msg : "");
}

/* Compile "fn params -> body": one statement, whose value is the closure. */
CozyExpr *cozy_compile(const char *params, const char *body, char *err, size_t errcap)
{
    if (!globals) cozy_open();
    put_err(err, errcap, "");
    size_t n = strlen(params ? params : "") + strlen(body ? body : "") + 16;
    char *src = malloc(n);
    if (!src) { put_err(err, errcap, "out of memory"); return NULL; }
    snprintf(src, n, "fn %s -> (%s)", params ? params : "", body ? body : "");

    Arena *a = arena_new();
    Parser p;
    parser_init(&p, src, a);
    AstNode *prog = parser_parse(&p);
    if (p.had_error) {
        char m[600];
        snprintf(m, sizeof m, "parse error at col %u: %s", p.err_tok.col, p.err_msg);
        put_err(err, errcap, m);
        arena_free(a); free(src);
        return NULL;
    }
    /* One function and nothing else. A body of `1); let sum = 0; (fn -> 2` closes
     * the bracket put around it, and the rest would run now, in the workspace. */
    if (prog->kind == AST_BLOCK && !(prog->as.list.count == 1 && prog->as.list.items[0]->kind == AST_LAMBDA)) {
        put_err(err, errcap, "parse error: a closing bracket without an opening one");
        arena_free(a); free(src);
        return NULL;
    }
    I.frozen = g_sandboxed;
    Value r = vm_eval_program(&I, prog, globals, /*echo=*/false);
    I.frozen = false;
    if (I.had_error || r.kind != VAL_CLOSURE) {
        put_err(err, errcap, I.had_error ? I.err : "not a function");
        value_release(r);
        if (I.line_borrows_src) keep_push(&keep, a, src);
        else { arena_free(a); free(src); }
        return NULL;
    }
    /* the closure points into src and the arena: they live for the session */
    keep_push(&keep, a, src);
    CozyExpr *f = malloc(sizeof *f);
    if (!f) { value_release(r); put_err(err, errcap, "out of memory"); return NULL; }
    f->fn = r;
    return f;
}

void cozy_expr_free(CozyExpr *f)
{
    if (!f) return;
    value_release(f->fn);
    free(f);
}

CozyValue *cozy_call(CozyExpr *f, CozyValue *const *args, int nargs, char *err, size_t errcap)
{
    put_err(err, errcap, "");
    if (!f || nargs < 0 || nargs > 64) { put_err(err, errcap, "bad call"); return NULL; }
    Value av[64];
    for (int i = 0; i < nargs; i++) av[i] = args[i] ? args[i]->v : val_null();
    I.globals = globals;
    free(g_out); g_out = NULL; g_out_len = 0;
    FILE *cap = open_memstream(&g_out, &g_out_len);   /* swallow any printing */
    value_set_out(cap);
    bool ok = true;
    I.frozen = g_sandboxed;                           /* =(npv = fn a, b -> 0) would change every other formula */
    Value r = vm_call_top(&I, f->fn, av, (uint32_t)nargs, &ok);
    I.frozen = false;
    if (cap) fclose(cap);
    value_set_out(NULL);
    if (!ok) { put_err(err, errcap, I.err); value_release(r); return NULL; }
    return wrap(r);
}

/* ---- sandbox ---------------------------------------------------------
 * A whitelist, so a builtin added later is denied until it is audited. Pure
 * means: no file, process, environment, terminal or global-state effect.
 * (rand/now/today are volatile, not impure: the host decides whether a cell
 * using them recalculates every time.) */
static const char *const cozy_pure[] = {
    "sum","size","sparse","dense","nnz","speye","sprand","sprandn","map","abs","sqrt",
    "zeros","ones","any","all","eye","diag","trace","det","inv","rcond","dot","norm",
    "kron","reshape","tensor","outer","contract","permute","ndims","kind","elt","tapegrad",
    "coskew","cokurt","linspace","lu","lusolve","qr","chol","ksmooth","eig","schur",
    "ordschur","svd","pinv","rank","nullspace","expm","interp1","fft","ifft","exp","log",
    "dual","hdual","hdualval","hdual12","dualval","dualeps","sin","cos","tan","floor",
    "ceil","round","trunc","ln","log10","log2","asin","acos","atan","sinh","cosh","tanh",
    "asinh","acosh","atanh","sign","real","imag","conj","angle","arg","cbrt","gamma",
    "lgamma","erf","erfc","beta","lbeta","gammainc","betainc","norminv","digamma",
    "besselj","bessely","atan2","hypot","mod","rem","min","max","try","unique","cov",
    "corr","var","std","median","quantile","mean","sumsq","demean","prod","length","numel",
    "find","pick","sort","order","argmax","argmin","match","cumsum","cumprod","diff",
    "repmat","tile","scalar","int","float","flipud","fliplr","rng","rand","randn","randi",
    "isnan","isinf","isfinite","upper","lower","trim","contains","strfind","startswith",
    "endswith","strrep","str","num","fmt","error","assert","strsplit","strjoin","fields",
    "getfield","setfield","nlmin","ismissing","date","datestr","today","year","month",
    "day","quarter","weekday","dropmissing","now","fzero","fminbnd","integral", NULL
};
static bool is_pure(const char *name)
{
    for (const char *const *p = cozy_pure; *p; p++) if (!strcmp(*p, name)) return true;
    return false;
}
static Value bi_denied(Interp *in, Value *args, uint32_t n)
{
    (void)args; (void)n;
    runtime_error(in, "function is disabled in sandbox mode");
}
bool cozy_is_sandboxed(void) { return g_sandboxed; }
void cozy_sandbox(void)
{
    if (!globals) cozy_open();
    /* The builtins are BuiltinObj values shared by reference: the session's
     * globals hold them in their protected slots, and I.builtins (made only
     * when the first package loads) holds copies of the same pointers. So
     * stubbing the objects reached from the globals covers both tables, and
     * it must not depend on a package having been loaded. */
    EnvObj *tabs[2] = { globals, I.builtins };
    for (int t = 0; t < 2; t++) {
        EnvObj *b = tabs[t];
        /* only the protected slots: a user's `let s = sum` must not stub sum */
        uint32_t n = !b ? 0 : (t == 0 && b->n_protected < b->count) ? b->n_protected : b->count;
        for (uint32_t i = 0; i < n; i++) {
            Value v = b->vals[i];
            if (v.kind != VAL_BUILTIN) continue;
            char nm[128];
            uint32_t L = b->namelens[i] < sizeof nm - 1 ? b->namelens[i] : (uint32_t)sizeof nm - 1;
            memcpy(nm, b->names[i], L); nm[L] = 0;
            if (!is_pure(nm)) as_blt(v)->fn = bi_denied;
        }
    }
    value_set_limit((size_t)1600000000);  /* one value: 1e8 complex numbers, the most zeros() makes */
    g_sandboxed = true;
}
