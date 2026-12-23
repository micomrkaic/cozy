/* vm.h — stack-based bytecode VM for Cozy. */
#ifndef COZY_VM_H
#define COZY_VM_H

#include "value.h"
#include "ast.h"
#include "eval.h"

/* Compiles and runs each top-level statement on the operand-stack VM. Mirrors
 * eval_program: echoes non-silent results when echo is true, returns the last
 * value (+1). On any compile or runtime error it sets I->err / I->had_error and
 * returns null — and, unlike the tree-walker, every operand-stack temporary
 * live at the point of failure is released (a single sweep of the stack), so the
 * error path leaks nothing. */
Value vm_eval_program(Interp *I, AstNode *block, EnvObj *globals, bool echo);

/* Call a closure from outside any running VM (an embedding host). Arguments
 * stay the caller's (retained inside). On error *ok is false, I->err holds the
 * message and the return is null. Unlike vm_run_closure this never longjmps:
 * there is no enclosing handler to land in. */
Value vm_call_top(Interp *I, Value callee, Value *args, uint32_t n, bool *ok);

/* What value.c calls for a value it cannot make (value.h: value_refuse). */
void vm_refuse(const char *msg);

/* Frees chunks retained across the session because they define closures whose
 * compiled protos must outlive the statement that created them. Call once at
 * shutdown, after global closures have been released. */
void vm_session_end(void);

#endif
