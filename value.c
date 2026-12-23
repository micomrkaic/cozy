/* value.c */
#include <math.h>
#include "value.h"
#include "chunk.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ---- number display format (Float / Complex parts) ---------------- */
static NumFmtStyle g_fmt_style = NFMT_G;
static int         g_fmt_prec  = 6;          /* startup default == bare %g */
static bool        g_fmt_trail = false;      /* keep trailing zeros ('#'): on for explicit formats */

void value_format_set(NumFmtStyle style, int prec)
{
    if (prec < 0)  prec = 0;
    if (prec > 17) prec = 17;                /* a double carries ~17 sig digits */
    g_fmt_style = style; g_fmt_prec = prec;
    g_fmt_trail = true;                      /* an explicitly chosen format is consistent-width */
}
static void format_reset_default(void)
{
    g_fmt_style = NFMT_G; g_fmt_prec = 6; g_fmt_trail = false;   /* bare %g (golden-compatible) */
}
void value_format_get(NumFmtStyle *style, int *prec, bool *trailing)
{
    *style = g_fmt_style; *prec = g_fmt_prec; *trailing = g_fmt_trail;
}
void value_format_restore(NumFmtStyle style, int prec, bool trailing)
{
    g_fmt_style = style; g_fmt_prec = prec; g_fmt_trail = trailing;
}
bool value_format_by_name(const char *name)
{
    if (strcmp(name, "default") == 0 || strcmp(name, "reset") == 0) {
        format_reset_default();                          /* bare %g, variable width */
        return true;
    }
    struct { const char *n; NumFmtStyle s; int p; } t[] = {
        { "short",   NFMT_G, 5 },  { "long",   NFMT_G, 16 },
        { "short g", NFMT_G, 5 },  { "long g", NFMT_G, 16 },
        { "short e", NFMT_E, 4 },  { "long e", NFMT_E, 15 },
        { "short f", NFMT_F, 4 },  { "long f", NFMT_F, 14 },
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++)
        if (strcmp(t[i].n, name) == 0) { value_format_set(t[i].s, t[i].p); return true; }
    return false;
}
const char *value_format_desc(void)
{
    static char buf[64];
    const char *style = g_fmt_style == NFMT_F ? "fixed"
                      : g_fmt_style == NFMT_E ? "scientific" : "auto";
    const char *unit  = g_fmt_style == NFMT_G ? "significant digits" : "decimals";
    snprintf(buf, sizeof buf, "%s, %d %s", style, g_fmt_prec, unit);
    return buf;
}
static void num_spec(char *spec, size_t n)
{
    char conv = g_fmt_style == NFMT_F ? 'f' : g_fmt_style == NFMT_E ? 'e' : 'g';
    snprintf(spec, n, g_fmt_trail && conv == 'g' ? "%%#.%d%c" : "%%.%d%c", g_fmt_prec, conv);
}
static void fmt_double(FILE *out, double x)
{
    if (isnan(x)) { fputs("nan", out); return; }   /* a NaN's sign bit is noise */
    char spec[8]; num_spec(spec, sizeof spec);
    fprintf(out, spec, x);
}
static int fmt_double_str(char *buf, size_t cap, double x)
{
    if (isnan(x)) return snprintf(buf, cap, "nan");
    char spec[8]; num_spec(spec, sizeof spec);
    return snprintf(buf, cap, spec, x);
}

/* ---- multi-line aligned matrix display (opt-in; REPL turns it on) ---- */
static bool g_multiline;
void value_set_multiline(bool on) { g_multiline = on; }
bool value_multiline(void)        { return g_multiline; }

/* ---- output stream indirection ------------------------------------ */
static FILE *g_out;                          /* nullptr means stdout */
FILE *vout(void)            { return g_out ? g_out : stdout; }
void  value_set_out(FILE *f) { g_out = f; }


size_t elt_size(EltType e)
{
    switch (e) {
    case ELT_STRING:  return sizeof(StrObj *);
    case ELT_INT:     return sizeof(int64_t);
    case ELT_FLOAT:   return sizeof(double);
    case ELT_DATE:    return sizeof(double);
    case ELT_COMPLEX: return sizeof(Cplx);
    case ELT_DUAL:    return sizeof(Dual);
    case ELT_HDUAL:   return sizeof(HDual);
    case ELT_BOOL:    return sizeof(unsigned char);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* refcounting                                                         */
/* ------------------------------------------------------------------ */
static void env_free(EnvObj *e);

void (*value_refuse)(const char *msg);
static size_t g_limit = sizeof(size_t) > 4 ? (size_t)0x8000000000ULL : SIZE_MAX;   /* 512 GB: past any machine's memory */
void value_set_limit(size_t bytes) { g_limit = bytes; }
size_t value_text_limit(void) { return g_limit < UINT32_MAX - 1 ? g_limit : UINT32_MAX - 1; }
[[noreturn]] static void refuse(const char *what, double rows, double cols)
{
    char m[120];
    snprintf(m, sizeof m, "%s (%.15g x %.15g)", what, rows, cols);
    if (value_refuse) value_refuse(m);
    fprintf(stderr, "cozy: %s\n", m);
    abort();
}
/* n * size bytes, refused past the limit (counted in 64 bits: a browser's size_t has 32) */
static void check_size(uint64_t n, size_t size, double rows, double cols)
{
    uint64_t bytes;
    if (__builtin_mul_overflow(n, size, &bytes) || bytes > g_limit) refuse("result too large", rows, cols);
}

static void obj_dispose(Obj *o);

/* A record in a record in a record, or a closure that holds a closure, frees
 * what it holds and so on down; a loop can nest them far deeper than the C
 * stack (a segmentation fault until 0.2.23). Past a depth they wait in a list
 * for the outermost call. */
enum { FREE_DEPTH = 200 };
static int  g_free_depth;
static Obj **g_wait;
static size_t g_nwait, g_cwait;
static void obj_free(Obj *o)
{
    if (o->kind != VAL_RECORD && o->kind != VAL_CLOSURE) { obj_dispose(o); return; }
    if (g_free_depth >= FREE_DEPTH) {
        if (g_nwait == g_cwait) {
            size_t c = g_cwait ? g_cwait * 2 : 64;
            Obj **w = realloc(g_wait, c * sizeof *w);
            if (!w) return;                              /* leaked, not crashed */
            g_wait = w; g_cwait = c;
        }
        g_wait[g_nwait++] = o;
        return;
    }
    g_free_depth++;
    obj_dispose(o);
    if (g_free_depth == 1) {
        while (g_nwait) obj_dispose(g_wait[--g_nwait]);
        free(g_wait); g_wait = nullptr; g_cwait = 0;
    }
    g_free_depth--;
}

static void obj_dispose(Obj *o)
{
    switch (o->kind) {
    case VAL_STRING:
        free(((StrObj *)o)->data);
        break;
    case VAL_ARRAY: {
        ArrObj *a = (ArrObj *)o;
        if (a->elt == ELT_STRING) {
            StrObj **cells = (StrObj **)a->data;
            size_t n = (size_t)a->rows * a->cols;
            for (size_t k = 0; k < n; k++)
                if (cells[k]) value_release((Value){ .kind = VAL_STRING, .as.obj = &cells[k]->obj });
        }
        free(a->data);
        break;
    }
    case VAL_RECORD: {
        RecObj *r = (RecObj *)o;
        for (uint32_t i = 0; i < r->count; i++) value_release(r->vals[i]);
        if (r->owns_keys)
            for (uint32_t i = 0; i < r->count; i++) free((char *)r->keys[i]);
        free(r->keys); free(r->keylens); free(r->vals);
        break;
    }
    case VAL_SPARSE: {
        SpObj *s = (SpObj *)o;
        free(s->rowptr); free(s->colind); free(s->vals);
        break;
    }
    case VAL_TENSOR:
        free(((TenObj *)o)->data);
        break;
    case VAL_CLOSURE: {
        CloObj *cl = (CloObj *)o;
        for (uint32_t i = 0; i < cl->nupvalues; i++) value_release(cl->upvalues[i]);
        free(cl->upvalues);
        break;
    }
    default:
        break;
    }
    free(o);
}

/* Immediacy is a property of the KIND, not the enum position: appended kinds
 * (VAL_DUAL) land numerically above VAL_STRING, so the old `kind >= VAL_STRING`
 * range test dereferenced a dual's doubles as a pointer (caught by ASan the
 * day dual arrived — the appended-kind trap, second occurrence). */
/* (kind_is_heap is in value.h since 0.1.39: the VM asks it too.) */

Value value_retain(Value v)
{
    if (kind_is_heap(v.kind) && v.as.obj) v.as.obj->rc++;
    return v;
}

void value_release(Value v)
{
    if (!kind_is_heap(v.kind) || !v.as.obj) return;
    Obj *o = v.as.obj;
    if (--o->rc == 0) obj_free(o);
}

/* closures hold an EnvObj*; route env retain/release through Obj rc */
void env_retain(EnvObj *e) { if (e) e->obj.rc++; }
void env_release(EnvObj *e)
{
    if (!e) return;
    if (--e->obj.rc == 0) env_free(e);
}
static Obj *alloc_obj(size_t size, ValueKind kind)
{
    Obj *o = calloc(1, size);
    if (!o) abort();
    o->kind = kind;
    o->rc = 1;
    return o;
}

/* ------------------------------------------------------------------ */
/* heap constructors                                                   */
/* ------------------------------------------------------------------ */
Value val_string(const char *bytes, uint32_t len)
{
    if (len > value_text_limit()) refuse("text too long", 1, len);
    StrObj *s = (StrObj *)alloc_obj(sizeof *s, VAL_STRING);
    s->data = malloc((size_t)len + 1);
    if (!s->data) { free(s); refuse("out of memory", 1, len); }
    memcpy(s->data, bytes, len);
    s->data[len] = '\0';
    s->len = len;
    return (Value){ .kind = VAL_STRING, .as.obj = &s->obj };
}

Value val_array(EltType elt, uint32_t rows, uint32_t cols)
{
    size_t n = (size_t)rows * cols;
    check_size((uint64_t)rows * cols, elt_size(elt), rows, cols);
    ArrObj *a = (ArrObj *)alloc_obj(sizeof *a, VAL_ARRAY);
    a->elt = elt; a->rows = rows; a->cols = cols;
    a->data = n ? calloc(n, elt_size(elt)) : nullptr;
    if (n && !a->data) { free(a); refuse("out of memory", rows, cols); }
    return (Value){ .kind = VAL_ARRAY, .as.obj = &a->obj };
}

Value val_sparse(EltType elt, uint32_t rows, uint32_t cols, uint32_t nnz)
{
    size_t size = elt == ELT_COMPLEX ? sizeof(Cplx) : sizeof(double);
    check_size((uint64_t)rows + 1, sizeof(uint32_t), rows, cols);
    check_size(nnz, size, rows, cols);
    SpObj *s = malloc(sizeof *s);
    if (!s) abort();
    s->obj = (Obj){ .kind = VAL_SPARSE, .rc = 1 };
    s->elt = elt; s->rows = rows; s->cols = cols; s->nnz = nnz;
    s->rowptr = calloc((size_t)rows + 1, sizeof *s->rowptr);
    s->colind = malloc((size_t)(nnz ? nnz : 1) * sizeof *s->colind);
    s->vals   = malloc((size_t)(nnz ? nnz : 1) * size);
    if (!s->rowptr || !s->colind || !s->vals) {
        free(s->rowptr); free(s->colind); free(s->vals); free(s);
        refuse("out of memory", rows, cols);
    }
    return (Value){ .kind = VAL_SPARSE, .as.obj = &s->obj };
}

Value val_tensor(uint32_t rank, const uint32_t *dims)
{
    uint64_t cells = 1;
    for (uint32_t k = 0; k < rank; k++) {
        if (dims[k] && cells > UINT64_MAX / dims[k]) refuse("result too large", (double)cells, dims[k]);
        cells *= dims[k];
    }
    check_size(cells, sizeof(double), (double)cells, 1);
    TenObj *t = malloc(sizeof *t);
    if (!t) abort();
    t->obj = (Obj){ .kind = VAL_TENSOR, .rc = 1 };
    t->rank = rank; t->n = 1;
    for (uint32_t k = 0; k < TEN_MAX_RANK; k++) { t->dims[k] = k < rank ? dims[k] : 1; t->n *= t->dims[k]; }
    t->data = calloc(t->n ? t->n : 1, sizeof *t->data);
    if (!t->data) { size_t n = t->n; free(t); refuse("out of memory", (double)n, 1); }
    return (Value){ .kind = VAL_TENSOR, .as.obj = &t->obj };
}

Value val_record(uint32_t count)
{
    RecObj *r = (RecObj *)alloc_obj(sizeof *r, VAL_RECORD);
    r->count = count;
    r->keys    = count ? calloc(count, sizeof *r->keys)    : nullptr;
    r->keylens = count ? calloc(count, sizeof *r->keylens) : nullptr;
    r->vals    = count ? calloc(count, sizeof *r->vals)    : nullptr;
    return (Value){ .kind = VAL_RECORD, .as.obj = &r->obj };
}

Value val_closure_vm(struct Chunk *proto, Value *upvalues, uint32_t nup)
{
    CloObj *c = (CloObj *)alloc_obj(sizeof *c, VAL_CLOSURE);
    c->chunk = proto; c->upvalues = upvalues; c->nupvalues = nup;
    return (Value){ .kind = VAL_CLOSURE, .as.obj = &c->obj };
}

Value val_builtin(const char *name, BuiltinFn fn, uint32_t min_arity, uint32_t max_arity)
{
    BuiltinObj *b = (BuiltinObj *)alloc_obj(sizeof *b, VAL_BUILTIN);
    b->name = name; b->fn = fn; b->min_arity = min_arity; b->max_arity = max_arity;
    b->no_mask = false;
    return (Value){ .kind = VAL_BUILTIN, .as.obj = &b->obj };
}

/* ------------------------------------------------------------------ */
/* array element access                                                */
/* ------------------------------------------------------------------ */
/* Immortal empty string: arr_get of a never-written ELT_STRING cell returns
 * this borrowed singleton (cells are calloc'd null until arr_set). */
static StrObj *empty_str_singleton(void)
{
    static StrObj s; static char nul[1] = "";
    if (s.obj.rc == 0) { s.obj.kind = VAL_STRING; s.obj.rc = 1u << 30; s.len = 0; s.data = nul; }
    return &s;
}

Value arr_get(const ArrObj *a, size_t k)
{
    switch (a->elt) {
    case ELT_STRING: {
        StrObj *p = ((StrObj **)a->data)[k];
        if (!p) p = empty_str_singleton();
        return (Value){ .kind = VAL_STRING, .as.obj = &p->obj };   /* borrowed */
    }
    case ELT_INT:     return val_int(((const int64_t *)a->data)[k]);
    case ELT_FLOAT:   return val_float(((const double *)a->data)[k]);
    case ELT_DATE:    return val_date(((const double *)a->data)[k]);
    case ELT_COMPLEX: { Cplx c = ((const Cplx *)a->data)[k]; return val_complex(c.re, c.im); }
    case ELT_DUAL:    { Dual d = ((const Dual *)a->data)[k]; return val_dual(d.v, d.e); }
    case ELT_HDUAL:   { HDual q = ((const HDual *)a->data)[k]; return val_hdual(q.v, q.e1, q.e2, q.e12); }
    case ELT_BOOL:    return val_bool(((const unsigned char *)a->data)[k] != 0);
    }
    return val_null();
}

void arr_set(ArrObj *a, size_t k, Value v)
{
#ifdef COZY_KIND_TRAP          /* the sanitizer build (tests/run_kinds.py): a string
     * stored among numbers, a number among strings, or anything that is not
     * an element at all would be read back as bytes; the callers gate these */
    if (((a->elt == ELT_STRING) != (v.kind == VAL_STRING) && !(a->elt == ELT_STRING && v.kind == VAL_NULL))
        || v.kind == VAL_RECORD || v.kind == VAL_CLOSURE || v.kind == VAL_BUILTIN || v.kind == VAL_ARRAY) {
        fprintf(stderr, "KINDTRAP arr_set: kind %d stored into an array of element type %d\n",
                (int)v.kind, (int)a->elt);
        abort();
    }
#endif
    switch (a->elt) {
    case ELT_STRING: {
        StrObj **cell = &((StrObj **)a->data)[k];
        StrObj *incoming = (v.kind == VAL_STRING) ? as_str(v) : nullptr;
        if (incoming) value_retain(v);                 /* retain before release: self-assign safe */
        if (*cell) value_release((Value){ .kind = VAL_STRING, .as.obj = &(*cell)->obj });
        *cell = incoming;
        break;
    }
    /* A Bool stored into a numeric array is 1 or 0 (0.1.72). The language
     * refuses that assignment before it gets here (do_index_set); this is
     * the floor under it, for the builtins that build an array from values
     * of several kinds: until 0.1.72 the "else" arms read the Bool's byte
     * as part of a double (true became 4.94066e-324) or of an int64 (0). */
    case ELT_INT:
        ((int64_t *)a->data)[k] = (v.kind == VAL_INT)  ? v.as.i
                                : (v.kind == VAL_BOOL) ? (v.as.b ? 1 : 0)
                                :                        (int64_t)v.as.f;
        break;
    case ELT_FLOAT:
        ((double *)a->data)[k] = (v.kind == VAL_INT)  ? (double)v.as.i
                               : (v.kind == VAL_BOOL) ? (v.as.b ? 1.0 : 0.0)
                               :                        v.as.f;
        break;
    case ELT_DATE:
        ((double *)a->data)[k] = (v.kind == VAL_INT)  ? (double)v.as.i
                               : (v.kind == VAL_BOOL) ? (v.as.b ? 1.0 : 0.0)
                               :                        v.as.f;   /* dates store their days */
        break;
    case ELT_COMPLEX: {
        Cplx c;
        if      (v.kind == VAL_INT)     c = (Cplx){ (double)v.as.i, 0.0 };
        else if (v.kind == VAL_FLOAT)   c = (Cplx){ v.as.f, 0.0 };
        else if (v.kind == VAL_BOOL)    c = (Cplx){ v.as.b ? 1.0 : 0.0, 0.0 };
        else                            c = v.as.z;
        ((Cplx *)a->data)[k] = c;
        break;
    }
    case ELT_DUAL: {
        Dual d;
        if      (v.kind == VAL_INT)   d = (Dual){ (double)v.as.i, 0.0 };
        else if (v.kind == VAL_FLOAT) d = (Dual){ v.as.f, 0.0 };
        else if (v.kind == VAL_BOOL)  d = (Dual){ v.as.b ? 1.0 : 0.0, 0.0 };
        else                          d = v.as.d;    /* eval.c gates complex before here */
        ((Dual *)a->data)[k] = d;
        break;
    }
    case ELT_HDUAL: {
        HDual q;
        if      (v.kind == VAL_INT)   q = (HDual){ (double)v.as.i, 0, 0, 0 };
        else if (v.kind == VAL_FLOAT) q = (HDual){ v.as.f, 0, 0, 0 };
        else if (v.kind == VAL_BOOL)  q = (HDual){ v.as.b ? 1.0 : 0.0, 0, 0, 0 };
        else                          q = v.as.h;   /* eval.c gates dual/complex first */
        ((HDual *)a->data)[k] = q;
        break;
    }
    case ELT_BOOL:
        ((unsigned char *)a->data)[k] =
            (v.kind == VAL_BOOL) ? (v.as.b ? 1 : 0)
          : (v.kind == VAL_INT)  ? (v.as.i != 0)
          :                        (v.as.f != 0.0);
        break;
    }
}

/* ------------------------------------------------------------------ */
/* environment                                                         */
/* ------------------------------------------------------------------ */
/* One environment is made per session: the globals. (Until 0.1.39 every
 * pass of a loop and every block made one too, and 0.1.38 kept a pool of
 * them; locals are frame slots now, and the pool went with its reason.) */
static uint64_t env_gen_counter = 0;       /* generations are unique across environments */

EnvObj *env_new(EnvObj *parent)
{
    EnvObj *e = (EnvObj *)alloc_obj(sizeof *e, VAL_NULL);  /* kind unused for env */
    e->parent = parent;
    env_retain(parent);
    return e;
}
static void env_free(EnvObj *e)
{
    for (uint32_t i = 0; i < e->count; i++) { value_release(e->vals[i]); free((char *)e->names[i]); }
    EnvObj *parent = e->parent;
    free(e->names); free(e->namelens); free(e->vals); free(e->index);
    free(e);
    env_release(parent);
}

/* ---- the index of a large environment ---------------------------------
 * The global environment holds the standard library, every loaded package
 * and the user's variables: some hundreds of names, which a lookup used to
 * compare one by one. Past ENV_INDEX_FROM bindings an environment keeps an
 * open-addressing table from a name's hash to the slot of its newest
 * binding.
 *
 * Code all over eval.c edits the global environment's arrays directly
 * (clear, keep, who, the load groups), so the table is never trusted: a
 * hit counts only if the slot it names still holds that name, and anything
 * else -- a miss, a slot out of range, another name there -- is answered by
 * the linear scan that was always the definition, after which the table is
 * rebuilt. env_define is the only way a binding is added, and it keeps the
 * table current, so a checked hit is the newest binding of its name. */
enum { ENV_INDEX_FROM = 24 };

/* does slot i hold this name? (a name has at least one character; most
   comparisons end at the length or the first one, without a call) */
static inline bool slot_is(const EnvObj *e, uint32_t i, const char *name, uint32_t len)
{
    return e->namelens[i] == len && e->names[i][0] == name[0]
        && (len == 1 || memcmp(e->names[i] + 1, name + 1, len - 1) == 0);
}

static inline uint32_t name_hash(const char *s, uint32_t len)
{
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < len; i++) { h ^= (unsigned char)s[i]; h *= 16777619u; }
    return h;
}
static void env_index_put(EnvObj *e, uint32_t slot)
{
    uint32_t mask = e->index_cap - 1, h = name_hash(e->names[slot], e->namelens[slot]) & mask;
    for (;;) {
        uint32_t at = e->index[h];
        if (at == 0) { e->index[h] = slot + 1; return; }
        uint32_t j = at - 1;
        if (j < e->count && e->namelens[j] == e->namelens[slot] && memcmp(e->names[j], e->names[slot], e->namelens[slot]) == 0) {
            if (slot > j) e->index[h] = slot + 1;      /* the newer binding of the same name */
            return;
        }
        h = (h + 1) & mask;
    }
}
static void env_index_build(EnvObj *e)
{
    uint32_t cap = 64;
    while (cap < e->count * 4) cap *= 2;
    if (cap != e->index_cap) {
        free(e->index);
        e->index = malloc(cap * sizeof *e->index);
        if (!e->index) { e->index_cap = 0; return; }
        e->index_cap = cap;
    }
    memset(e->index, 0, e->index_cap * sizeof *e->index);
    for (uint32_t i = 0; i < e->count; i++) env_index_put(e, i);
    e->index_stale = false;
}
/* the slot of the newest binding of name, by the table; -1 if the table cannot say */
static int64_t env_index_find(EnvObj *e, const char *name, uint32_t len)
{
    if (e->count < ENV_INDEX_FROM) return -1;
    if (!e->index || e->index_stale || e->index_cap < e->count * 2) {
        env_index_build(e);
        if (!e->index) return -1;
    }
    uint32_t mask = e->index_cap - 1, h = name_hash(name, len) & mask;
    for (;;) {
        uint32_t at = e->index[h];
        if (at == 0) return -1;
        uint32_t j = at - 1;
        if (j >= e->count) { e->index_stale = true; return -1; }       /* the arrays were edited: rebuild */
        if (slot_is(e, j, name, len)) return j;
        h = (h + 1) & mask;
    }
}

void env_define(EnvObj *e, const char *name, uint32_t len, Value v)
{
    /* Replace an existing binding in this frame — but never a protected
     * (standard-library) slot: shadowing those APPENDS, so `clear` can
     * remove the shadow and the original survives underneath. */
    for (uint32_t i = e->n_protected; i < e->count; i++) {
        if (slot_is(e, i, name, len)) {
            value_release(e->vals[i]);
            e->vals[i] = value_retain(v);
            return;
        }
    }
    if (e->count == e->cap) {
        e->cap = e->cap ? e->cap * 2 : 8;
        e->names    = realloc(e->names,    e->cap * sizeof *e->names);
        e->namelens = realloc(e->namelens, e->cap * sizeof *e->namelens);
        e->vals     = realloc(e->vals,     e->cap * sizeof *e->vals);
        if (!e->names || !e->namelens || !e->vals) abort();
    }
    e->names[e->count] = strndup(name, len);      /* env OWNS names (entry 11):
                                       bindings must outlive the line's source */
    if (!e->names[e->count]) abort();
    e->namelens[e->count] = len;
    e->vals[e->count]     = value_retain(v);
    e->count++;
    e->gen = ++env_gen_counter;                   /* a binding was added: every EnvCache of
                                                     this environment must look again */
    if (e->index && !e->index_stale) {            /* keep the table current, or let it be rebuilt */
        if (e->index_cap >= e->count * 2) env_index_put(e, e->count - 1);
        else e->index_stale = true;
    }
}

/* The slot of the newest binding of name in e itself, or -1: the table of
 * a large environment first, then the scan that is the definition. */
static int64_t env_find(EnvObj *e, const char *name, uint32_t len)
{
    int64_t at = e->count >= ENV_INDEX_FROM ? env_index_find(e, name, len) : -1;   /* a large environment's shortcut */
    if (at >= 0) return at;
    for (uint32_t i = e->count; i > 0; i--)              /* newest binding wins */
        if (slot_is(e, i - 1, name, len)) {
            if (e->index) e->index_stale = true;         /* the table missed a name that is here */
            return i - 1;
        }
    return -1;
}

bool env_lookup(EnvObj *e, const char *name, uint32_t len, Value *out)
{
    for (; e; e = e->parent) {
        int64_t at = env_find(e, name, len);
        if (at >= 0) { *out = value_retain(e->vals[at]); return true; }
    }
    return false;
}

bool env_lookup_at(EnvObj *e, const char *name, uint32_t len, EnvCache *c, Value *out)
{
    int64_t at = env_find(e, name, len);
    if (at < 0) return env_lookup(e->parent, name, len, out);
    c->slot = (uint32_t)at; c->gen = e->gen; c->name = e->names[at];
    *out = value_retain(e->vals[at]);
    return true;
}

/* Assign to the binding a lookup of the name would find: newest first. A
 * protected (standard-library) slot is never assigned — only shadowed, by
 * `let` — so false means "no variable of that name", even if a builtin has
 * it. (This used to scan oldest first: with `let e = 0` shadowing the
 * constant e, an assignment to e inside a loop went to the constant, the
 * variable kept its value, and the constant was gone until restart.) */
/* the assignable slot of name in e itself (never a protected one), or -1 */
static int64_t env_find_assignable(EnvObj *e, const char *name, uint32_t len)
{
    int64_t at = e->count >= ENV_INDEX_FROM ? env_index_find(e, name, len) : -1;
    if (at >= (int64_t)e->n_protected) return at;        /* (a protected slot is not assignable: the scan says so) */
    for (uint32_t i = e->count; i > e->n_protected; i--)
        if (slot_is(e, i - 1, name, len)) return i - 1;
    return -1;
}

bool env_assign(EnvObj *e, const char *name, uint32_t len, Value v)
{
    for (; e; e = e->parent) {
        int64_t at = env_find_assignable(e, name, len);
        if (at >= 0) {
            Value old = e->vals[at];
            e->vals[at] = value_retain(v);
            value_release(old);
            return true;
        }
    }
    return false;
}

bool env_assign_at(EnvObj *e, const char *name, uint32_t len, EnvCache *c, Value v)
{
    int64_t at = env_find_assignable(e, name, len);
    if (at < 0) return env_assign(e->parent, name, len, v);
    c->slot = (uint32_t)at; c->gen = e->gen; c->name = e->names[at];
    Value old = e->vals[at];
    e->vals[at] = value_retain(v);
    value_release(old);
    return true;
}

/* Release every binding and empty the frame. A global-scope closure captures
 * the very env that owns it (env -> closure -> env), a cycle refcounting alone
 * can't reclaim. Clearing the frame at teardown drops the env->closure edge so
 * the closure frees, releases its captured env, and the env then frees too.
 * count is zeroed so the later env_free does not double-release. */
void env_clear(EnvObj *e)
{
    for (uint32_t i = 0; i < e->count; i++) value_release(e->vals[i]);
    for (uint32_t i = 0; i < e->count; i++) free((char *)e->names[i]);
    e->count = 0;
    if (e->index) e->index_stale = true;
}

/* ------------------------------------------------------------------ */
/* printing                                                            */
/* ------------------------------------------------------------------ */
static void print_complex(FILE *out, double re, double im)
{
    if (im == 0.0) im = 0.0;   /* fold -0.0 (conjugation of a real element) */
    if (re == 0.0) re = 0.0;
    if (re == 0.0 && im != 0.0) { fmt_double(out, im); fputc('i', out); return; }
    fmt_double(out, re);
    fputc(im < 0 ? '-' : '+', out);
    fmt_double(out, im < 0 ? -im : im);
    fputc('i', out);
}

/* mirror of print_complex with the eps unit: 2+3eps, 3eps, 2-3eps, 2+0eps */
static void print_dual(FILE *out, double v, double e)
{
    if (e == 0.0) e = 0.0;   /* fold -0.0, exactly as complex does */
    if (v == 0.0) v = 0.0;
    if (v == 0.0 && e != 0.0) { fmt_double(out, e); fputs("eps", out); return; }
    fmt_double(out, v);
    fputc(e < 0 ? '-' : '+', out);
    fmt_double(out, e < 0 ? -e : e);
    fputs("eps", out);
}

/* v+ae1'eps1'+... always all four terms, signs folded — deterministic and
 * golden-able, mirroring print_dual */
static void print_hdual(FILE *out, HDual q)
{
    fmt_double(out, q.v == 0.0 ? 0.0 : q.v);
    double c3[3] = { q.e1, q.e2, q.e12 };
    const char *u[3] = { "eps1", "eps2", "eps12" };
    for (int i = 0; i < 3; i++) {
        double x = c3[i] == 0.0 ? 0.0 : c3[i];
        fputc(x < 0 ? '-' : '+', out);
        fmt_double(out, x < 0 ? -x : x);
        fputs(u[i], out);
    }
}

static void print_scalar(FILE *out, Value v)
{
    switch (v.kind) {
    case VAL_DATE: {
        double dd = v.as.f;
        int64_t z = (int64_t)(dd >= 0 ? dd : dd - 0.999999);  /* floor */
        double frac = dd - (double)z;
        int64_t za = z + 719468;
        int64_t era = (za >= 0 ? za : za - 146096) / 146097;
        int64_t doe = za - era * 146097;
        int64_t yoe = (doe - doe/1460 + doe/36524 - doe/146096) / 365;
        int64_t y = yoe + era * 400;
        int64_t doy = doe - (365*yoe + yoe/4 - yoe/100);
        int64_t mp = (5*doy + 2)/153;
        int64_t d = doy - (153*mp+2)/5 + 1;
        int64_t m = mp < 10 ? mp+3 : mp-9;
        if (m <= 2) y++;
        fprintf(out, "%04lld-%02lld-%02lld", (long long)y, (long long)m, (long long)d);
        if (frac > 1e-9) {
            int s = (int)(frac * 86400.0 + 0.5);
            fprintf(out, " %02d:%02d:%02d", s/3600, (s/60)%60, s%60);
        }
        break;
    }
    case VAL_NULL:    fputs("null", out); break;
    case VAL_BOOL:    fputs(v.as.b ? "true" : "false", out); break;
    case VAL_INT:     fprintf(out, "%lld", (long long)v.as.i); break;
    case VAL_FLOAT:   fmt_double(out, v.as.f); break;
    case VAL_COMPLEX: print_complex(out, v.as.z.re, v.as.z.im); break;
    case VAL_DUAL:    print_dual(out, v.as.d.v, v.as.d.e); break;
    case VAL_HDUAL:   print_hdual(out, v.as.h); break;
    case VAL_STRING:  fprintf(out, "\"%.*s\"", (int)((StrObj *)v.as.obj)->len, ((StrObj *)v.as.obj)->data); break;
    default:          break;
    }
}

const char *value_type_name(Value v)
{
    switch (v.kind) {
    case VAL_NULL:    return "Null";
    case VAL_BOOL:    return "Bool";
    case VAL_INT:     return "Int";
    case VAL_FLOAT:   return "Float";
    case VAL_DATE:    return "Date";
    case VAL_COMPLEX: return "Complex";
    case VAL_DUAL:    return "Dual";
    case VAL_HDUAL:   return "HDual";
    case VAL_STRING:  return "String";
    case VAL_ARRAY:   return "Array";
    case VAL_SPARSE:  return "Sparse";
    case VAL_TENSOR:  return "Tensor";
    case VAL_RECORD:  return "Record";
    case VAL_CLOSURE: return "Closure";
    case VAL_BUILTIN: return "Builtin";
    }
    return "?";
}

/* Format one scalar element into buf (for width measurement + aligned print). */
static void scalar_str(char *buf, size_t cap, Value v)
{
    switch (v.kind) {
    case VAL_NULL:  snprintf(buf, cap, "null"); break;
    case VAL_STRING: snprintf(buf, cap, "\"%.*s\"", (int)((StrObj *)v.as.obj)->len, ((StrObj *)v.as.obj)->data); break;
    case VAL_BOOL:  snprintf(buf, cap, "%s", v.as.b ? "true" : "false"); break;
    case VAL_INT:   snprintf(buf, cap, "%lld", (long long)v.as.i); break;
    case VAL_FLOAT: fmt_double_str(buf, cap, v.as.f); break;
    case VAL_DATE: {                                   /* str(date): the display form */
        FILE *ms = tmpfile();
        if (ms) { print_scalar(ms, v); long L = ftell(ms); rewind(ms);
                  size_t got = fread(buf, 1, (size_t)L < cap - 1 ? (size_t)L : cap - 1, ms);
                  buf[got] = 0; fclose(ms); }
        else snprintf(buf, cap, "%f", v.as.f);
        break;
    }
    case VAL_COMPLEX: {
        double re = v.as.z.re, im = v.as.z.im;
        if (im == 0.0) im = 0.0;
        if (re == 0.0) re = 0.0;
        char rb[32], ib[32];
        if (re == 0.0 && im != 0.0) {
            fmt_double_str(ib, sizeof ib, im);
            snprintf(buf, cap, "%si", ib);
        } else {
            fmt_double_str(rb, sizeof rb, re);
            fmt_double_str(ib, sizeof ib, im < 0 ? -im : im);
            snprintf(buf, cap, "%s%c%si", rb, im < 0 ? '-' : '+', ib);
        }
        break;
    }
    case VAL_HDUAL: {
        HDual q = v.as.h;
        char b0[32], b1[32], b2[32], b3[32];
        fmt_double_str(b0, sizeof b0, q.v == 0.0 ? 0.0 : q.v);
        double c3[3] = { q.e1, q.e2, q.e12 }; char *bp[3] = { b1, b2, b3 };
        for (int i = 0; i < 3; i++)
            fmt_double_str(bp[i], 32, (c3[i] == 0.0 ? 0.0 : c3[i]) < 0 ? -c3[i] : c3[i]);
        char big[160];
        snprintf(big, sizeof big, "%s%c%seps1%c%seps2%c%seps12", b0,
                 q.e1 < 0 ? '-' : '+', b1, q.e2 < 0 ? '-' : '+', b2,
                 q.e12 < 0 ? '-' : '+', b3);
        size_t bl = strlen(big);                  /* cell display truncation intended */
        if (bl >= cap) bl = cap - 1;
        memcpy(buf, big, bl); buf[bl] = 0;
        break;
    }
    case VAL_DUAL: {                                   /* mirror of the complex cell */
        double dv = v.as.d.v, de = v.as.d.e;
        if (de == 0.0) de = 0.0;
        if (dv == 0.0) dv = 0.0;
        char vb[32], eb[32];
        if (dv == 0.0 && de != 0.0) {
            fmt_double_str(eb, sizeof eb, de);
            snprintf(buf, cap, "%seps", eb);
        } else {
            fmt_double_str(vb, sizeof vb, dv);
            fmt_double_str(eb, sizeof eb, de < 0 ? -de : de);
            snprintf(buf, cap, "%s%c%seps", vb, de < 0 ? '-' : '+', eb);
        }
        break;
    }
    default: snprintf(buf, cap, "?"); break;
    }
}

/* Octave-style aligned block: columns right-justified to a common width. */
static void print_matrix_aligned(FILE *out, ArrObj *a)
{
    uint32_t R = a->rows, C = a->cols;
    size_t cells = (size_t)R * C;
    char (*buf)[80] = malloc((cells ? cells : 1) * sizeof *buf);
    int w = 0;
    for (size_t k = 0; k < cells; k++) {
        scalar_str(buf[k], sizeof buf[k], arr_get(a, k));
        int l = (int)strlen(buf[k]);
        if (l > w) w = l;
    }
    for (uint32_t r = 0; r < R; r++) {
        fputs(r == 0 ? "[ " : "  ", out);
        for (uint32_t c = 0; c < C; c++) {
            if (c) fputs("  ", out);
            fprintf(out, "%*s", w, buf[(size_t)r*C + c]);
        }
        if (r + 1 < R) fputc('\n', out);
        else           fputs(" ]", out);
    }
    free(buf);
}

static void sparse_print(FILE *out, SpObj *s)
{
    fprintf(out, "sparse %ux%u, nnz = %u", s->rows, s->cols, s->nnz);
    uint32_t shown = 0, cap = 12;
    for (uint32_t i = 0; i < s->rows && shown < cap; i++)
        for (uint32_t k = s->rowptr[i]; k < s->rowptr[i+1] && shown < cap; k++, shown++) {
            fprintf(out, "\n  (%u,%u)  ", i + 1, s->colind[k] + 1);
            if (s->elt == ELT_COMPLEX) { Cplx z = ((Cplx *)s->vals)[k]; print_complex(out, z.re, z.im); }
            else print_scalar(out, (Value){ .kind = VAL_FLOAT, .as.f = ((double *)s->vals)[k] });
        }
    if (s->nnz > cap) fprintf(out, "\n  ... (%u more)", s->nnz - cap);
}

/* A tensor on one line is the call that makes it: tensor([2, 2, 2], [1, ..., 8]).
 * On the screen (the REPL's multi-line display) it is its extents and then
 * its matrices, each under the leading indices that select it. */
static void tensor_print(FILE *out, const TenObj *t)
{
    if (!g_multiline) {
        fputs("tensor([", out);
        for (uint32_t k = 0; k < t->rank; k++) fprintf(out, "%s%u", k ? ", " : "", t->dims[k]);
        fputs("], [", out);
        for (size_t i = 0; i < t->n; i++) {
            if (i) fputs(", ", out);
            print_scalar(out, (Value){ .kind = VAL_FLOAT, .as.f = t->data[i] });
        }
        fputs("])", out);
        return;
    }
    for (uint32_t k = 0; k < t->rank; k++) fprintf(out, "%s%u", k ? "x" : "", t->dims[k]);
    fputs(" tensor", out);
    uint32_t lead = t->rank - 2, at[TEN_MAX_RANK] = { 0 };
    uint32_t r = t->dims[lead], c = t->dims[lead + 1];
    size_t blocks = t->n / ((size_t)r * c);
    for (size_t b = 0; b < blocks; b++) {
        fputs("\n[", out);
        for (uint32_t k = 0; k < lead; k++) fprintf(out, "%u, ", at[k] + 1);
        fputs(":, :]\n", out);
        ArrObj view = { .obj = { .kind = VAL_ARRAY, .rc = 1 }, .elt = ELT_FLOAT, .rows = r, .cols = c,
                        .data = t->data + b * (size_t)r * c };
        value_print(out, (Value){ .kind = VAL_ARRAY, .as.obj = &view.obj });
        for (uint32_t k = lead; k-- > 0; ) { if (++at[k] < t->dims[k]) break; at[k] = 0; }
    }
}

void value_print(FILE *out, Value v)
{
    if (v.kind == VAL_SPARSE) { sparse_print(out, as_sp(v)); return; }
    if (v.kind == VAL_TENSOR) { tensor_print(out, (const TenObj *)v.as.obj); return; }
    switch (v.kind) {
    case VAL_NULL: case VAL_BOOL: case VAL_INT: case VAL_FLOAT: case VAL_COMPLEX:
    case VAL_DUAL: case VAL_HDUAL: case VAL_DATE:
        print_scalar(out, v);
        break;
    case VAL_SPARSE: sparse_print(out, as_sp(v)); return;
    case VAL_TENSOR: return;                           /* (printed above) */
    case VAL_STRING:
        fprintf(out, "\"%.*s\"", (int)as_str(v)->len, as_str(v)->data);
        break;
    case VAL_ARRAY: {
        ArrObj *a = as_arr(v);
        if (g_multiline && a->rows > 1) { print_matrix_aligned(out, a); break; }
        fputc('[', out);
        for (uint32_t r = 0; r < a->rows; r++) {
            if (r) fputs("; ", out);
            for (uint32_t c = 0; c < a->cols; c++) {
                if (c) fputs(", ", out);
                Value e = arr_get(a, (size_t)r * a->cols + c);
                print_scalar(out, e);
            }
        }
        fputc(']', out);
        break;
    }
    case VAL_RECORD: {
        static int depth;                                /* a loop can nest records deeper than the C stack */
        if (depth >= 100) { fputs("{...}", out); break; }
        depth++;
        RecObj *r = as_rec(v);
        bool saved = g_multiline; g_multiline = false;   /* fields stay compact/single-line */
        fputc('{', out);
        for (uint32_t i = 0; i < r->count; i++) {
            if (i) fputs(", ", out);
            fprintf(out, "%.*s = ", (int)r->keylens[i], r->keys[i]);
            value_print(out, r->vals[i]);
        }
        fputc('}', out);
        depth--;
        g_multiline = saved;
        break;
    }
    case VAL_CLOSURE:
        if (as_clo(v)->chunk->ndefaults)
            fprintf(out, "<fn/%u..%u>", as_clo(v)->chunk->nparams - as_clo(v)->chunk->ndefaults,
                    as_clo(v)->chunk->nparams);
        else
            fprintf(out, "<fn/%u>", as_clo(v)->chunk->nparams);
        break;
    case VAL_BUILTIN:
        fprintf(out, "<builtin %s>", as_blt(v)->name);
        break;
    }
}
