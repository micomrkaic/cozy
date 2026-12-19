#define _GNU_SOURCE
/* gui/cozy_gui.c — the interpreter's side of a windowed host (cozy_gui.h).
 *
 * Two jobs. It puts the host in the line editor's place (lineedit.h: LeHost)
 * and runs the REPL; and it answers the window's questions about the
 * workspace: the listing, and any value as a grid of printed cells. The
 * answers are read out of the interpreter's own memory and nothing is
 * copied or kept, which is why they may be asked only while the REPL waits
 * for a line (cozy_gui.h says who holds what). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../value.h"
#include "../eval.h"
#include "../repl.h"
#include "../lineedit.h"
#include "../lexer.h"
#include "../version.h"
#include "cozy_gui.h"

extern void (*repl_prompt_hook)(Interp *I);
extern void (*cozy_plot_hook)(const char *fname);
extern void (*cozy_exit_hook)(int code);
void cozy_workspace_each(Interp *I, void (*row)(void *ud, const char *name, uint32_t len, bool pkg, const char *desc), void *ud);
void cozy_describe(FILE *out, Value v);
void cozy_help_text(Interp *I, const char *what, FILE *out);
void cozy_packages_each(Interp *I, void (*row)(void *ud, const char *name, const char *label, bool loaded, int names, const char *about), void *ud);
extern void (*cozy_packeur_hook)(void);

static CozyGuiHost g_host;
static Interp     *g_I;          /* the session, from the first prompt on */
static pid_t       g_pid;        /* the process the window belongs to */

/* ---- the REPL's side -------------------------------------------------- */

static char *host_read(void *ud, LeAsk ask, const char *prompt, bool *cancelled)
{
    (void)ud;
    if (getpid() != g_pid) {     /* a pmap worker: a copy of the session with no window to ask */
        *cancelled = true;
        return nullptr;
    }
    return g_host.read(g_host.ud, ask == LE_ASK_INPUT ? COZY_ASK_INPUT : ask == LE_ASK_PAUSE ? COZY_ASK_PAUSE : COZY_ASK_PROMPT,
                       prompt, cancelled);
}

static void host_history(void *ud, const char *entry) { (void)ud; if (getpid() == g_pid) g_host.history_add(g_host.ud, entry); }

static void host_plot(const char *fname)
{
    if (getpid() != g_pid) return;
    char path[4096];
    if (fname[0] != '/') {
        char cwd[2048];
        if (!getcwd(cwd, sizeof cwd)) return;
        snprintf(path, sizeof path, "%s/%s", cwd, fname);
        fname = path;
    }
    g_host.plot(g_host.ud, fname);
}

static void host_exit(int code)
{
    if (getpid() != g_pid) return;               /* a worker's exit() is its own */
    fflush(stdout); fflush(stderr);
    g_host.quit(g_host.ud, code);
}

static void host_packeur(void) { if (getpid() == g_pid && g_host.packages) g_host.packages(g_host.ud); }

static void at_prompt(Interp *I) { g_I = I; }

int cozy_gui_run(const CozyGuiHost *host)
{
    g_host = *host;
    g_pid = getpid();
    le_set_host(&(LeHost){ .read = host_read, .history_add = host_history });
    repl_prompt_hook = at_prompt;
    cozy_plot_hook = host_plot;
    cozy_exit_hook = host_exit;
    cozy_packeur_hook = host_packeur;
    setenv("COZY_PLOT_TERM", "svg", 0);          /* plots as files the window shows, unless told otherwise */
    return repl_run();                           /* (the host keeps its lock from here on: g_I points at nothing) */
}

void cozy_gui_break(void) { atomic_store(&cozy_break, 1); }
void cozy_gui_break_clear(void) { atomic_store(&cozy_break, 0); }
const char *cozy_gui_version(void) { return COZY_VERSION; }

/* ---- the window's questions ------------------------------------------- */

static void put(char *buf, size_t cap, const char *s, size_t n)
{
    if (!cap) return;
    if (n >= cap) n = cap - 1;
    memcpy(buf, s, n);
    buf[n] = '\0';
}

/* name, or name.field.field: the value, +1, or false */
static bool lookup(const char *path, Value *out)
{
    if (!g_I || !g_I->globals || !path || !*path) return false;
    const char *dot = strchr(path, '.');
    size_t n = dot ? (size_t)(dot - path) : strlen(path);
    Value v;
    if (!env_lookup(g_I->globals, path, (uint32_t)n, &v)) return false;
    while (dot) {
        const char *f = dot + 1;
        dot = strchr(f, '.');
        n = dot ? (size_t)(dot - f) : strlen(f);
        if (v.kind != VAL_RECORD) { value_release(v); return false; }
        RecObj *o = as_rec(v);
        Value next = { .kind = VAL_NULL };
        bool found = false;
        for (uint32_t i = 0; i < o->count && !found; i++)
            if (o->keylens[i] == n && !memcmp(o->keys[i], f, n)) { next = value_retain(o->vals[i]); found = true; }
        value_release(v);
        if (!found) return false;
        v = next;
    }
    *out = v;
    return true;
}

/* A record is a table when every field is a column (an array of one column)
 * of one length, a plain value counting as a column of one row (table.cz's
 * rule), and at least one field is an array. */
static bool is_table(const RecObj *o, long *nrows)
{
    long n = -1;
    bool any_array = false;
    for (uint32_t i = 0; i < o->count; i++) {
        Value f = o->vals[i];
        long fn;
        if (f.kind == VAL_ARRAY) {
            const ArrObj *a = as_arr(f);
            if (a->cols != 1 && (size_t)a->rows * a->cols != 0) return false;
            fn = (long)((size_t)a->rows * a->cols);
            any_array = true;
        } else if (f.kind == VAL_RECORD || f.kind == VAL_CLOSURE || f.kind == VAL_BUILTIN ||
                   f.kind == VAL_SPARSE || f.kind == VAL_TENSOR || f.kind == VAL_NULL) return false;
        else fn = 1;
        if (n < 0) n = fn;
        else if (n != fn) return false;
    }
    if (!any_array || n < 0) return false;
    *nrows = n;
    return true;
}

static bool grid_of(Value v, long *rows, long *cols)
{
    long n;
    switch (v.kind) {
    case VAL_ARRAY:  *rows = as_arr(v)->rows; *cols = as_arr(v)->cols; return true;
    case VAL_SPARSE: *rows = as_sp(v)->nnz;   *cols = 3;               return true;
    case VAL_RECORD:
        if (is_table(as_rec(v), &n)) { *rows = n; *cols = as_rec(v)->count; }
        else { *rows = as_rec(v)->count; *cols = 2; }
        return true;
    default: return false;
    }
}

bool cozy_gui_shape(const char *path, long *rows, long *cols, char *title, size_t cap)
{
    Value v;
    *rows = *cols = 0;
    if (!lookup(path, &v)) return false;
    bool ok = grid_of(v, rows, cols);
    if (ok && title && cap) {
        char *d = nullptr; size_t dn = 0; long n;
        FILE *m = open_memstream(&d, &dn);
        if (m) {
            if (v.kind == VAL_RECORD && is_table(as_rec(v), &n))
                fprintf(m, "table      %ld row%s, %u column%s", n, n == 1 ? "" : "s", as_rec(v)->count, as_rec(v)->count == 1 ? "" : "s");
            else cozy_describe(m, v);
            fclose(m);
        }
        /* who's line is "kind" padded to a column, then the rest: one space here */
        char line[512]; size_t k = 0;
        for (size_t i = 0; d && d[i] && k + 1 < sizeof line; i++) {
            if (d[i] == ' ' && (k == 0 || line[k - 1] == ' ')) continue;
            line[k++] = d[i];
        }
        line[k] = '\0';
        free(d);
        snprintf(title, cap, "%s: %s", path, line);
    }
    value_release(v);
    return ok;
}

void cozy_gui_colname(const char *path, long c, char *buf, size_t cap)
{
    Value v; long n;
    snprintf(buf, cap, "%ld", c + 1);
    if (!lookup(path, &v)) return;
    if (v.kind == VAL_RECORD) {
        const RecObj *o = as_rec(v);
        if (is_table(o, &n)) { if (c >= 0 && c < (long)o->count) put(buf, cap, o->keys[c], o->keylens[c]); }
        else snprintf(buf, cap, "%s", c == 0 ? "field" : "value");
    } else if (v.kind == VAL_SPARSE) snprintf(buf, cap, "%s", c == 0 ? "row" : c == 1 ? "column" : "value");
    value_release(v);
}

/* one value as the REPL prints it; a string without its quotes */
static int print_cell(Value e, char *buf, size_t cap)
{
    if (e.kind == VAL_STRING) { put(buf, cap, as_str(e)->data, as_str(e)->len); return 0; }
    char *d = nullptr; size_t dn = 0;
    FILE *m = open_memstream(&d, &dn);
    if (!m) { put(buf, cap, "", 0); return 1; }
    value_print(m, e);
    fclose(m);
    put(buf, cap, d ? d : "", dn);
    free(d);
    return 1;
}

int cozy_gui_cell(const char *path, long r, long c, char *buf, size_t cap)
{
    Value v;
    int align = -1;
    put(buf, cap, "", 0);
    if (r < 0 || c < 0 || !lookup(path, &v)) return -1;
    if (v.kind == VAL_ARRAY) {
        const ArrObj *a = as_arr(v);
        if (r < (long)a->rows && c < (long)a->cols) align = print_cell(arr_get(a, (size_t)r * a->cols + (size_t)c), buf, cap);
    } else if (v.kind == VAL_SPARSE) {
        const SpObj *s = as_sp(v);
        if (r < (long)s->nnz && c < 3) {
            if (c == 1) snprintf(buf, cap, "%u", s->colind[r] + 1);
            else if (c == 0) {                   /* the row whose range of entries holds r */
                uint32_t lo = 0, hi = s->rows;
                while (lo + 1 < hi) { uint32_t mid = lo + (hi - lo) / 2; if (s->rowptr[mid] <= (uint32_t)r) lo = mid; else hi = mid; }
                snprintf(buf, cap, "%u", lo + 1);
            } else if (s->elt == ELT_COMPLEX) { Cplx z = ((const Cplx *)s->vals)[r]; print_cell(val_complex(z.re, z.im), buf, cap); }
            else print_cell(val_float(((const double *)s->vals)[r]), buf, cap);
            align = 1;
        }
    } else if (v.kind == VAL_RECORD) {
        const RecObj *o = as_rec(v);
        long n;
        if (is_table(o, &n)) {
            if (c < (long)o->count && r < n) {
                Value f = o->vals[c];
                align = f.kind == VAL_ARRAY ? print_cell(arr_get(as_arr(f), (size_t)r), buf, cap) : print_cell(f, buf, cap);
            }
        } else if (r < (long)o->count && c < 2) {
            if (c == 0) put(buf, cap, o->keys[r], o->keylens[r]);
            else {
                Value f = o->vals[r];
                if (f.kind == VAL_STRING || f.kind == VAL_BOOL || f.kind == VAL_INT || f.kind == VAL_FLOAT ||
                    f.kind == VAL_COMPLEX || f.kind == VAL_DATE) print_cell(f, buf, cap);
                else {
                    char *d = nullptr; size_t dn = 0;
                    FILE *m = open_memstream(&d, &dn);
                    if (m) { cozy_describe(m, f); fclose(m); }
                    put(buf, cap, d ? d : "", dn);
                    free(d);
                }
            }
            align = 0;
        }
    }
    value_release(v);
    return align;
}

typedef struct { CozyGuiRow row; void *ud; } WsCtx;

static void ws_row(void *ud, const char *name, uint32_t len, bool pkg, const char *desc)
{
    WsCtx *w = ud;
    char nm[512], kind[64];
    put(nm, sizeof nm, name, len);
    size_t k = strcspn(desc, " ");
    put(kind, sizeof kind, desc, k);
    const char *detail = desc + k;
    while (*detail == ' ') detail++;
    bool viewable = false;
    if (!pkg) {
        Value v;
        if (env_lookup(g_I->globals, name, len, &v)) {
            long r, c;
            viewable = grid_of(v, &r, &c);
            value_release(v);
        }
    }
    w->row(w->ud, nm, pkg, kind, detail, viewable);
}

void cozy_gui_workspace(CozyGuiRow row, void *ud)
{
    if (!g_I) return;
    WsCtx w = { row, ud };
    cozy_workspace_each(g_I, ws_row, &w);
}

void cozy_gui_complete(const char *word, bool (*add)(void *ud, const char *name), void *ud) { le_names(word, add, ud); }

/* ---- documents and help ----------------------------------------------- */

void cozy_gui_prepare(void) { (void)exe_dir(); }     /* found once, by one thread: after this it is only read */

bool cozy_gui_doc_at(int i, const char **name, const char **file, const char **title)
{
    return repl_doc_at(i, name, file, title);
}

char *cozy_gui_doc(const char *name, size_t *len)
{
    const char *file;
    FILE *f = repl_doc_open(name, &file);
    if (!f) return nullptr;
    char *buf = nullptr; size_t n = 0, cap = 0;
    for (;;) {
        if (n + 65536 + 1 > cap) {
            cap = cap ? 2 * cap : 262144;
            char *nb = realloc(buf, cap);
            if (!nb) { free(buf); fclose(f); return nullptr; }
            buf = nb;
        }
        size_t got = fread(buf + n, 1, 65536, f);
        n += got;
        if (got < 65536) break;
    }
    fclose(f);
    buf[n] = '\0';
    *len = n;
    return buf;
}

char *cozy_gui_help(const char *what)
{
    if (!g_I) return nullptr;
    char *buf = nullptr; size_t n = 0;
    FILE *ms = open_memstream(&buf, &n);
    if (!ms) return nullptr;
    cozy_help_text(g_I, what, ms);
    fclose(ms);
    return buf;
}

/* ---- packages --------------------------------------------------------- */

void cozy_gui_packages(CozyGuiPkg row, void *ud)
{
    if (!g_I || !g_I->globals) return;
    cozy_packages_each(g_I, row, ud);
}

/* ---- the language's words, for an editor's colours -------------------- */

const char *cozy_gui_keyword(int i) { return lexer_keyword_at(i); }

