/* cozy_sandbox() must close the door even when no package was loaded first.
 * (The builtin table it used to walk is only made by the first load(), so a
 * host that sandboxed straight after cozy_open() got no sandbox at all.) */
#include <stdio.h>
#include <string.h>
#include "../../cozy.h"

int main(void)
{
    char err[256];
    int fails = 0;
    cozy_open();
    cozy_eval("let s = sum");                 /* an alias must not stub sum */
    cozy_sandbox();
    const char *evil[] = { "system(\"true\")", "eval(\"1\")", "load(\"finance\")", NULL };
    for (int i = 0; evil[i]; i++) {
        CozyExpr *f = cozy_compile("", evil[i], err, sizeof err);
        CozyValue *r = f ? cozy_call(f, NULL, 0, err, sizeof err) : NULL;
        if (r || !strstr(err, "disabled in sandbox")) { printf("FAIL: %s ran in the sandbox\n", evil[i]); fails++; }
        cozy_release(r); cozy_expr_free(f);
    }
    CozyExpr *g = cozy_compile("", "sum([1, 2, 3])", err, sizeof err);
    CozyValue *r = g ? cozy_call(g, NULL, 0, err, sizeof err) : NULL;
    double d = 0;
    if (!r || !cozy_to_double(r, &d) || d != 6) { printf("FAIL: sum after sandbox: %s\n", err); fails++; }
    cozy_release(r); cozy_expr_free(g);
    printf(fails ? "sandbox-noload: %d failed\n" : "sandbox-noload: all passed\n", fails);
    return fails != 0;
}
