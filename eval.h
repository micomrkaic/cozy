/* eval.h — interpreter state and runtime entry points for Cozy.
 *
 * The evaluator is the bytecode VM (vm.c); this header owns the shared Interp
 * state, builtin-environment construction, and the runtime helpers the VM and
 * the builtins call (apply_binop, transpose, do_index, build_matrix, ... — see
 * nrt.h). The original tree-walker was removed at the stage-4 cutover. */
#ifndef COZY_EVAL_H
#define COZY_EVAL_H

#include <setjmp.h>
#include <stdio.h>
#include "value.h"
#include "ast.h"

typedef struct Interp {
    jmp_buf  jmp;
    char     err[1024];           /* message + appended backtrace lines */
    void    *vm_cur;              /* innermost running VM (vm.c), for backtraces */
    uint32_t cur_line, cur_col;   /* updated as evaluation proceeds, for diagnostics */
    bool     had_error;
    EnvObj  *globals;             /* current global frame (for who/help introspection) */
    EnvObj  *compile_home;        /* the package whose file is being compiled, or null:
                                     stamped on every chunk made meanwhile (chunk.h: home) */
    EnvObj  *builtins;            /* the standard library alone, as a table that never
                                     changes: what a package sees under its own names */
    uint64_t rng_s[4];            /* xoshiro256** state (never all-zero) */
    bool     frozen;              /* the workspace's names may not change: a formula a
                                     sandboxed host compiles or calls (embed.c) */
    bool     line_borrows_src;    /* set by the compiler when the compiled line
                                     creates values pointing into its source or
                                     arena (closures via chunk->src, record
                                     literals via non-owning keys): the session
                                     retains arena+src iff so (entry 11) */
} Interp;

void    interp_init(Interp *I);
void    cozy_set_quiet(bool on);   /* files do not echo: `cozy --quiet`; nested run() inherits it */
/* append "    in <name> (line N)" frames of the running VM chain to buf (vm.c) */
void    vm_backtrace(Interp *I, char *buf, size_t cap);
const char *exe_dir(void);                 /* dir of the running binary ("" in wasm) */
FILE   *fopen_asset(const char *path);     /* read-only open: cwd, exe dir, installed share */
EnvObj *globals_new(void);                 /* env preloaded with builtins (+1 ref) */
void load_set_home(const char *dir);       /* extra load() root for embedders (cozy_set_home) */
EnvObj *vm_running_home(Interp *I);        /* the home of the code that is running now (vm.c) */
struct Chunk;
const char *pkg_frame_name(const struct Chunk *c, char *buf, size_t cap);   /* a package's function as a trace
                                              names it: the name it is called by, else its own; returns the
                                              package's file, or null for code that is no package's (eval.c) */

Value eval_map_builtin(void);
Value eval_map_reduce_builtin(void);   /* (x ~> f) |> r in one pass; never bound to a name */

/* Break, for a host that cannot send the REPL a signal (cozy-qt runs it on a
 * thread; 0.2.11, design entry 55). Any thread sets it; the VM looks at
 * every loop back-edge and every call, clears it and raises "interrupted",
 * which nothing catches (try lets it through, as it does the browser's).
 * A builtin that never calls back into the VM is not reached. pmap's wait
 * looks too. At a terminal nothing sets it: Ctrl-C there is a signal. */
#include <stdatomic.h>
extern atomic_int cozy_break;
static inline bool cozy_break_pending(void) { return atomic_load_explicit(&cozy_break, memory_order_relaxed) != 0; }
[[noreturn]] void cozy_break_raise(Interp *I);


#endif
