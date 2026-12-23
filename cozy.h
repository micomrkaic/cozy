/* cozy.h — Cozy as a library: one interpreter session inside a C program.
 *
 * The program hands Cozy source as text and reads results back as text or,
 * for numbers, directly as doubles. A complete use:
 *
 *     #include "cozy.h"
 *     cozy_open();
 *     cozy_eval("load(\"dsge\")");
 *     cozy_eval("let s = dsge.solve(dsge.model(dsge.nk())); let P = s.P;");
 *     if (!cozy_ok()) { fputs(cozy_output(), stderr); return 1; }
 *     int rows, cols;
 *     const double *P = cozy_matrix("P", &rows, &cols);     // row-major
 *
 * Build against it with `make lib` (build/libcozy.a) and link -lm. There is
 * one session per process, and it is not thread-safe: call from one thread.
 * A package can also be carried inside the program: cozy_eval() accepts a
 * whole file's text, so load() and the packages directory are optional. */
#ifndef COZY_H
#define COZY_H
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Start the session (builtins loaded, nothing else). Call once, first. */
void cozy_open(void);

/* Run source — a line, several statements, or a whole file's text — in the
 * session; let-bindings persist. Returns what the source printed, errors
 * included, exactly as the REPL would show it (empty if it printed nothing).
 * The text belongs to the library and is valid until the next cozy_eval. */
const char *cozy_eval(const char *source);

/* Did the last cozy_eval finish without a parse or runtime error? */
bool cozy_ok(void);

/* The text the last cozy_eval returned. */
const char *cozy_output(void);

/* Read the global `name` as numbers. A numeric array gives its elements in
 * row-major order with *rows and *cols set; a numeric scalar gives one
 * element, 1 x 1. Returns NULL (and 0 x 0) if there is no such global or it
 * is not real-valued numeric. The buffer belongs to the library and is
 * valid until the next cozy_matrix call for the SAME slot — four reads may
 * be held at once, in rotation — so copy what must outlive that. */
const double *cozy_matrix(const char *name, int *rows, int *cols);

/* Read the global `name` as one number. False if absent or not a real scalar. */
bool cozy_scalar(const char *name, double *value);

/* Read the global `name` as a string; NULL if absent or not a string. Valid
 * until the next cozy_eval that rebinds or clears the name. */
const char *cozy_string(const char *name);

/* Where load() finds Cozy's packages when the program is not the cozy
 * binary: dir is a Cozy checkout or an installed share/cozy (the directory
 * that holds packages/). load("finance") then finds dir/packages/finance.cz,
 * and a package's own load("packages/x.cz") resolves under dir whatever the
 * working directory is. Call before the first load(). NULL or "" clears it. */
void cozy_set_home(const char *dir);

/* The interpreter's version, e.g. "0.1.44". */
const char *cozy_version(void);


/* ======================================================================
 * Compiled expressions and typed values — for hosts that evaluate the same
 * formula many times with different arguments (a spreadsheet, a solver).
 *
 *     cozy_open();  cozy_eval("load(\"finance\")");   // trusted setup first
 *     cozy_sandbox();                                 // then close the door
 *     char err[256];
 *     CozyExpr *f = cozy_compile("x, y", "sum(x) / y", err, sizeof err);
 *     CozyValue *a[2] = { cozy_mat(3, 1, col), cozy_num(2) };
 *     CozyValue *r = cozy_call(f, a, 2, err, sizeof err);
 *     double d; if (r && cozy_to_double(r, &d)) ...
 *     cozy_release(r); cozy_release(a[0]); cozy_release(a[1]); cozy_expr_free(f);
 *
 * CozyValue is a reference-counted handle: cozy_retain/cozy_release. Cozy
 * values are immutable, so a retained handle is a safe cached cell value.
 * Same one-session, one-thread rule as above. */
typedef struct CozyValue CozyValue;
typedef struct CozyExpr  CozyExpr;
typedef enum { COZY_NULL, COZY_BOOL, COZY_NUMBER, COZY_MATRIX, COZY_STRING,
               COZY_RECORD, COZY_OTHER } CozyKind;

/* constructors (+1 reference; NULL only if out of memory) */
CozyValue *cozy_null(void);                       /* an empty cell */
CozyValue *cozy_bool(bool b);
CozyValue *cozy_num(double x);
CozyValue *cozy_mat(int rows, int cols, const double *rowmajor);
CozyValue *cozy_str(const char *s);
CozyValue *cozy_retain(CozyValue *v);             /* returns v; NULL is allowed */
void       cozy_release(CozyValue *v);            /* NULL is allowed */

/* inspection */
CozyKind    cozy_kind(const CozyValue *v);
bool        cozy_to_double(const CozyValue *v, double *out);   /* NUMBER or BOOL, or 1x1 MATRIX */
bool        cozy_dims(const CozyValue *v, int *rows, int *cols); /* MATRIX (also NUMBER: 1x1) */
/* copy a real MATRIX/NUMBER row-major into out[cap]; false if it does not
 * fit or is not real numeric. */
bool        cozy_copy_matrix(const CozyValue *v, double *out, size_t cap);
const char *cozy_to_string(const CozyValue *v);   /* STRING only; valid while v is alive */
CozyValue  *cozy_field(const CozyValue *rec, const char *name);   /* RECORD field (+1), or NULL */
char       *cozy_format(const CozyValue *v);      /* display text, malloc'd: caller frees */

/* Compile "fn <params> -> <body>" once. params is a comma list ("x, y", or
 * "" for none). Returns NULL and writes a message to err on a parse error.
 * Compiling evaluates nothing but the function value itself: a body that closes
 * the bracket around it and goes on is a parse error. */
CozyExpr  *cozy_compile(const char *params, const char *body, char *err, size_t errcap);
/* Call it. args are borrowed. NULL result = runtime error, message in err. */
CozyValue *cozy_call(CozyExpr *f, CozyValue *const *args, int nargs, char *err, size_t errcap);
void       cozy_expr_free(CozyExpr *f);

/* Sandbox: after this, every builtin that is not on the audited pure list
 * (embed.c, cozy_pure[]) raises "disabled in sandbox" when called — file and
 * process access (system, run, load, eval, readcsv, save, ...), output,
 * global state (format, clear). A builtin added to Cozy later is DENIED until
 * someone adds its name to the list. Call it AFTER trusted setup: load()
 * packages first, since load is denied afterwards. Irreversible in a session.
 *
 * A compiled expression then cannot change the workspace either: assigning a
 * global raises an error, in its own text and in functions defined with
 * cozy_eval; cozy_eval itself still can. No single array or string may take
 * more than 1.6 GB. Total memory and time are the host's to watch. */
void cozy_sandbox(void);
bool cozy_is_sandboxed(void);

#ifdef __cplusplus
}
#endif
#endif
