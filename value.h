/* value.h — Cozy runtime values.
 *
 * Scalars (null, bool, int64, f64, complex) are immediate — stored inline in
 * Value, no allocation. Everything else (string, array, record, closure,
 * builtin, env) is a refcounted heap Obj. The numeric tower is int -> float
 * -> complex; arrays carry one EltType so an index array is provably integer. */
#ifndef COZY_VALUE_H
#define COZY_VALUE_H

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "ast.h"

typedef struct { double re, im; } Cplx;
typedef struct { double v, e; } Dual;   /* v + e*eps, eps^2 = 0 (design entry 4a) */
typedef struct { double v, e1, e2, e12; } HDual;  /* hyper-dual: two nilpotents,
    eps1^2 = eps2^2 = 0, eps1*eps2 kept — one pass yields an exact mixed
    second partial in e12 (design entry 4a, Hessian increment) */

typedef enum : uint8_t {
    VAL_NULL, VAL_BOOL, VAL_INT, VAL_FLOAT, VAL_COMPLEX,
    VAL_STRING, VAL_ARRAY, VAL_RECORD, VAL_CLOSURE, VAL_BUILTIN,
    VAL_SPARSE,                     /* appended: existing kind numbers stable */
    VAL_DUAL,                       /* dual number a + b*eps — immediate scalar */
    VAL_HDUAL,                      /* hyper-dual a + b*eps1 + c*eps2 + d*eps1eps2 — immediate */
    VAL_DATE,                       /* calendar date: days since 1970-01-01 UTC in a
                                       double (fractional part = time of day); entry 16 —
                                       display-typed, strict dimensional algebra */
    VAL_TENSOR,                     /* N-dimensional array of reals, 3 to 8 axes (entries 6, 41.9) */
} ValueKind;

/* array element type — the numeric tower plus a logical (Bool) element */
typedef enum : uint8_t { ELT_INT, ELT_FLOAT, ELT_COMPLEX, ELT_BOOL, ELT_STRING, ELT_DUAL, ELT_HDUAL, ELT_DATE } EltType;

typedef struct Obj Obj;

typedef struct {
    ValueKind kind;
    union {
        bool     b;
        int64_t  i;
        double   f;
        Cplx     z;
        Dual     d;
        HDual    h;                 /* grows the union to 32 bytes; see the
                                       sizeof(Value) note at readcsv's assert */
        Obj     *obj;   /* STRING, ARRAY, RECORD, CLOSURE, BUILTIN */
    } as;
} Value;

struct Obj { ValueKind kind; uint32_t rc; };

typedef struct { Obj obj; char *data; uint32_t len; } StrObj;
typedef struct { Obj obj; EltType elt; uint32_t rows, cols; void *data; } ArrObj;

/* Sparse matrix, CSR (design entry 1): a separate kind, never a flag on
 * ArrObj, so every builtin that does not know sparse rejects it by type.
 * elt is ELT_FLOAT or ELT_COMPLEX only; vals holds nnz doubles or Cplx.
 * Invariants: rowptr has rows+1 entries, rowptr[rows] == nnz, colind
 * ascending within each row, no explicit zeros stored. */
typedef struct { Obj obj; EltType elt; uint32_t rows, cols, nnz;
                 uint32_t *rowptr; uint32_t *colind; void *vals; } SpObj;

/* Tensor (design entries 6 and 41.9): reals on 3 to TEN_MAX_RANK axes,
 * row-major (the last index runs fastest). A separate kind, never an array
 * with more extents: every builtin that does not know tensors rejects one by
 * type, and nothing about a matrix changed when this arrived. Anything of
 * two axes or fewer is an array or a number: slicing and contraction hand
 * those back as such, so a tensor never needs to be a matrix. */
#define TEN_MAX_RANK 8
typedef struct { Obj obj; uint32_t rank; uint32_t dims[TEN_MAX_RANK]; size_t n; double *data; } TenObj;

typedef struct {
    Obj obj;
    uint32_t count;
    const char **keys;   /* non-owning: point into source */
    uint32_t    *keylens;
    Value       *vals;   /* owned refs */
    bool         owns_keys;  /* readtable: keys are strdup'd, freed with the record */
} RecObj;

typedef struct EnvObj EnvObj;
struct Chunk;   /* chunk.h — a compiled function proto */

typedef struct {
    Obj obj;
    struct Chunk *chunk;   /* compiled proto (non-owning; lives in a retained chunk) */
    Value   *upvalues;     /* value-capture snapshots of free variables (owned)      */
    uint32_t nupvalues;
} CloObj;

struct Interp;          /* eval.h */
typedef Value (*BuiltinFn)(struct Interp *I, Value *args, uint32_t n);

typedef struct {
    Obj obj;
    const char *name;
    BuiltinFn   fn;
    uint32_t    min_arity, max_arity;   /* max_arity == UINT32_MAX ⇒ variadic */
    bool        no_mask;                /* refuses a Bool in any argument (0.2.9, entry 54) */
} BuiltinObj;

struct EnvObj {
    Obj obj;
    EnvObj      *parent;     /* owned ref (nullptr at global) */
    uint32_t     count, cap;
    uint32_t     n_protected;  /* slots below this: standard library (see env_define) */
    const char **names;      /* OWNED copies since entry 11 (bindings outlive
                                the defining line's source buffer) */
    uint32_t    *namelens;
    Value       *vals;       /* owned refs */
    uint64_t     gen;        /* changes whenever a binding is ADDED (env_define);
                                see EnvCache. 0 = nothing was ever added */
    /* private to value.c (0.1.38) */
    uint32_t    *index;      /* a large environment: hash of a name -> slot + 1 of its
                                newest binding. Only ever a shortcut: every hit is
                                checked against the slot, every miss falls back to the scan */
    uint32_t     index_cap;
    bool         index_stale;
    bool         sealed;     /* a package's names, after its file has run (entry 40):
                                no binding is ever added again, so what the standard
                                library answers for a name the package lacks stays the
                                answer, and may be remembered (vm.c) */
};

/* --- refcounting --- */
/* Does a value of this kind hold a reference-counted object? The one place
 * that says so (value.c's retain and release, and the VM's inline copies of
 * their first test). */
static inline bool kind_is_heap(ValueKind k)
{
    switch (k) {
    case VAL_STRING: case VAL_ARRAY: case VAL_RECORD:
    case VAL_CLOSURE: case VAL_BUILTIN: case VAL_SPARSE: case VAL_TENSOR:
        return true;
    default:
        return false;                 /* null, bool, int, float, complex, dual */
    }
}
Value value_retain(Value v);
void  value_release(Value v);
void  vm_pool_drain(void);         /* free the VM's recycled stacks (vm.c), at exit */

/* --- scalar constructors (immediate) --- */
static inline Value val_null(void)        { return (Value){ .kind = VAL_NULL }; }
static inline Value val_bool(bool b)      { return (Value){ .kind = VAL_BOOL,  .as.b = b }; }
static inline Value val_int(int64_t i)    { return (Value){ .kind = VAL_INT,   .as.i = i }; }
static inline Value val_float(double f)   { return (Value){ .kind = VAL_FLOAT, .as.f = f }; }
static inline Value val_complex(double re, double im) { return (Value){ .kind = VAL_COMPLEX, .as.z = { re, im } }; }
static inline Value val_dual(double v, double e)      { return (Value){ .kind = VAL_DUAL,    .as.d = { v, e } }; }
static inline Value val_hdual(double v, double e1, double e2, double e12)
                                                      { return (Value){ .kind = VAL_HDUAL,   .as.h = { v, e1, e2, e12 } }; }
static inline Value val_date(double days)             { return (Value){ .kind = VAL_DATE,    .as.f = days }; }

/* --- heap constructors (return +1 ref) --- */
Value val_string(const char *bytes, uint32_t len);   /* copies */
Value val_array(EltType elt, uint32_t rows, uint32_t cols);   /* zeroed */
Value val_record(uint32_t count);                    /* keys/vals filled by caller */
Value val_closure_vm(struct Chunk *proto, Value *upvalues, uint32_t nup);  /* takes ownership of upvalues */
/* A value too large to make. value.c has no Interp to raise with, so it asks
 * this (set by interp_init): inside a run it raises an ordinary error; outside
 * one it returns, and the caller gives up. */
extern void (*value_refuse)(const char *msg);
/* The most bytes one array, sparse matrix, tensor or string may take. A host's
 * sandbox sets it (embed.c); otherwise only memory is the limit. */
void   value_set_limit(size_t bytes);
size_t value_text_limit(void);             /* and for a string never past its 32-bit length */

Value val_builtin(const char *name, BuiltinFn fn, uint32_t min_arity, uint32_t max_arity);

/* --- accessors --- */
static inline StrObj     *as_str(Value v) { return (StrObj *)v.as.obj; }
static inline ArrObj     *as_arr(Value v) { return (ArrObj *)v.as.obj; }
static inline RecObj     *as_rec(Value v) { return (RecObj *)v.as.obj; }
static inline CloObj     *as_clo(Value v) { return (CloObj *)v.as.obj; }
static inline BuiltinObj *as_blt(Value v) { return (BuiltinObj *)v.as.obj; }

size_t elt_size(EltType e);
Value  arr_get(const ArrObj *a, size_t flat);          /* element -> scalar Value */
void   arr_set(ArrObj *a, size_t flat, Value scalar);  /* scalar coerced to a->elt */

/* --- environment --- */
EnvObj *env_new(EnvObj *parent);                       /* returns +1 ref */
void    env_retain(EnvObj *e);
void    env_release(EnvObj *e);
void    env_define(EnvObj *e, const char *name, uint32_t len, Value v);  /* retains v */
/* A remembered place of a global (0.1.40). Each use of a global in
 * compiled code keeps one of these (chunk.h: name_cache): the slot where
 * the name was found last time, and the environment's generation then.
 *
 * It is a checked shortcut, like the hash index it sits in front of:
 *   - a binding is only ever ADDED by env_define, which gives the
 *     environment a new generation (unique across environments). While
 *     the generation is the remembered one, no newer binding of any name
 *     exists, so the remembered slot cannot have been shadowed;
 *   - bindings are REMOVED by code that edits the arrays directly (clear,
 *     keep, the load groups), which tells nobody. So a hit also requires
 *     the slot to be in range and still to hold the very string it held:
 *     the environment owns one string per binding, a removal frees it and
 *     moves others by pointer, and no string is made without a new
 *     generation. After a removal the slot holds another binding's string
 *     or is past the end, and the ordinary lookup answers (and remembers
 *     afresh).
 * A name has at most two bindings, the standard library's and the
 * user's, and the user's is the newer; so the newest binding a lookup
 * remembers is also the one an assignment may write, unless it is
 * protected, which the assignment tests live. */
typedef struct { uint64_t gen; const char *name; uint32_t slot; } EnvCache;
static inline bool env_cache_hit(const EnvObj *e, const EnvCache *c)
{ return c->gen == e->gen && c->slot < e->count && e->names[c->slot] == c->name; }
/* env_lookup / env_assign in `e` itself, remembering the slot in *c; a name
 * not in `e` is looked for in its parents, and nothing is remembered. */
bool env_lookup_at(EnvObj *e, const char *name, uint32_t len, EnvCache *c, Value *out);
bool env_assign_at(EnvObj *e, const char *name, uint32_t len, EnvCache *c, Value v);
bool    env_assign(EnvObj *e, const char *name, uint32_t len, Value v);  /* update existing up the chain; retains v */
bool    env_lookup(EnvObj *e, const char *name, uint32_t len, Value *out); /* out gets +1 */
void    env_clear(EnvObj *e);   /* release all bindings (breaks closure/env cycles at teardown) */

void value_print(FILE *out, Value v);
const char *value_type_name(Value v);   /* "Int", "Array", ... for diagnostics */

/* number display formatting (affects Float and Complex parts) */
typedef enum { NFMT_G, NFMT_F, NFMT_E } NumFmtStyle;
void        value_format_set(NumFmtStyle style, int prec);
bool        value_format_by_name(const char *name);  /* "short"/"long"/"short e"/... ; false if unknown */
const char *value_format_desc(void);                 /* human label of the current setting */
void        value_format_get(NumFmtStyle *style, int *prec, bool *trailing);   /* snapshot */
void        value_format_restore(NumFmtStyle style, int prec, bool trailing);  /* put a snapshot back */

/* output stream indirection — lets the REPL capture output for paging */
FILE *vout(void);                /* current output stream (defaults to stdout) */
void  value_set_out(FILE *f);    /* nullptr restores stdout */

/* multi-line aligned matrix display (off by default; the REPL enables it) */
void value_set_multiline(bool on);
bool value_multiline(void);

static inline bool   is_sparse(Value v) { return v.kind == VAL_SPARSE; }
static inline SpObj *as_sp(Value v)      { return (SpObj *)v.as.obj; }
Value val_sparse(EltType elt, uint32_t rows, uint32_t cols, uint32_t nnz);

static inline bool    is_tensor(Value v) { return v.kind == VAL_TENSOR; }
static inline TenObj *as_ten(Value v)    { return (TenObj *)v.as.obj; }
Value val_tensor(uint32_t rank, const uint32_t *dims);    /* zeros */

#endif
