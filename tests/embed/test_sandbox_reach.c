/* What a formula in the sandbox can reach: nothing that another formula, or the
 * host, would notice. Each of these changed the workspace, or ended the
 * program, until 0.2.23. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../cozy.h"

static int fails;
static char err[1024];

static CozyValue *run(const char *body)
{
    CozyExpr *f = cozy_compile("", body, err, sizeof err);
    CozyValue *r = f ? cozy_call(f, NULL, 0, err, sizeof err) : NULL;
    cozy_expr_free(f);
    return r;
}
static void refused(const char *body, const char *says)
{
    CozyValue *r = run(body);
    if (r || !strstr(err, says)) { printf("FAIL: %.60s: %s\n", body, r ? "ran" : err); fails++; }
    cozy_release(r);
}
static void gives(const char *body, double want)
{
    CozyValue *r = run(body);
    double d = 0;
    if (!r || !cozy_to_double(r, &d) || d != want) { printf("FAIL: %.60s: %g, expected %g %s\n", body, d, want, err); fails++; }
    cozy_release(r);
}

int main(void)
{
    cozy_open();
    cozy_eval("let twice = fn x -> 2 * x; let counter = 0; let bump = fn -> (counter = counter + 1; counter)");

    /* before the sandbox a formula may use the workspace, but is still one function */
    gives("(counter = 5; counter)", 5);
    refused("1); let sum = fn x -> 0; (fn -> 2", "closing bracket");
    gives("sum([1, 2, 3])", 6);

    cozy_sandbox();
    refused("(twice = fn x -> 0)", "cannot change 'twice'");
    refused("(counter = 7)", "cannot change 'counter'");
    refused("bump()", "cannot change 'counter'");
    refused("try(fn -> (twice = 1), 0) + twice", "arithmetic");
    gives("twice(21)", 42);
    refused("1); let sum = fn x -> 0; (fn -> 2", "closing bracket");
    refused("1)\nlet sum = fn x -> 0\n(fn -> 2", "closing bracket");
    refused("1); while true do 1 end; (fn -> 2", "closing bracket");
    gives("sum([1, 2, 3])", 6);
    /* names of its own are no trouble */
    gives("(let t = 1; for i = 1:3 do t = t * 2 end; t)", 8);
    gives("(let twice = 3; twice = twice + 1; twice)", 4);
    /* and the host may still define things */
    cozy_eval("counter = 9; let more = 1");
    gives("counter + more", 10);

    /* one value has a limit, and a deep text is an error */
    refused("(let s = \"aaaaaaaa\"; for i = 1:60 do s = s + s end; s)", "too long");
    refused("(1:1000000)' * (1:1000000)", "too large");
    static char deep[200002];
    memset(deep, '(', 200001);
    refused(deep, "nested too deeply");
    gives("sum([1, 2, 3])", 6);

    printf(fails ? "sandbox-reach: %d failed\n" : "sandbox-reach: all passed\n", fails);
    return fails != 0;
}
