/* Tests for the compile/call/sandbox embedding API (cozy.h). */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "../../cozy.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    char err[512];
    cozy_open();
    cozy_eval("load(\"finance\")");
    cozy_eval("load(\"est\")");
    CHECK(cozy_ok(), "trusted setup: %s", cozy_output());

    /* before the sandbox: compile once, call many times */
    CozyExpr *g = cozy_compile("a, b", "100 * (b / a - 1)", err, sizeof err);
    CHECK(g != NULL, "compile: %s", err);
    for (int i = 1; i <= 3; i++) {
        CozyValue *a[2] = { cozy_num(100), cozy_num(100 + 10 * i) };
        CozyValue *r = cozy_call(g, a, 2, err, sizeof err);
        double d = 0;
        CHECK(r && cozy_to_double(r, &d) && fabs(d - 10.0 * i) < 1e-9, "growth %d got %g (%s)", i, d, err);
        cozy_release(r); cozy_release(a[0]); cozy_release(a[1]);
    }
    cozy_expr_free(g);

    cozy_sandbox();
    CHECK(cozy_is_sandboxed(), "flag");

    /* range semantics: the host passes cells as a matrix; no 'A1:A3' parsing in Cozy */
    CozyExpr *s = cozy_compile("x", "sum(x)", err, sizeof err);
    double col[3] = {100, 120, 135};
    CozyValue *m = cozy_mat(3, 1, col);
    CozyValue *r = cozy_call(s, &m, 1, err, sizeof err);
    double d;
    CHECK(r && cozy_to_double(r, &d) && d == 355.0, "sum got %g", d);
    cozy_release(r); cozy_release(m); cozy_expr_free(s);

    /* NPV (Cozy convention: first flow at t=0) */
    CozyExpr *n = cozy_compile("rate, cf", "npv(rate, cf)", err, sizeof err);
    CHECK(n != NULL, "npv compile: %s", err);
    double cfv[4] = {0, 40, 50, 60};
    CozyValue *na[2] = { cozy_num(0.10), cozy_mat(1, 4, cfv) };
    r = cozy_call(n, na, 2, err, sizeof err);
    CHECK(r && cozy_to_double(r, &d) && fabs(d - 122.764838467318) < 1e-9, "npv got %.12f (%s)", d, err);
    cozy_release(r); cozy_release(na[0]); cozy_release(na[1]); cozy_expr_free(n);

    /* OLS record: cache once, read fields */
    CozyExpr *o = cozy_compile("y, X", "ols(y, X)", err, sizeof err);
    CHECK(o != NULL, "ols compile: %s", err);
    double yv[4] = {1, 3, 5, 7}, Xv[8] = {1,0, 1,1, 1,2, 1,3};
    CozyValue *oa[2] = { cozy_mat(4, 1, yv), cozy_mat(4, 2, Xv) };
    CozyValue *fit = cozy_call(o, oa, 2, err, sizeof err);
    CHECK(fit && cozy_kind(fit) == COZY_RECORD, "ols kind");
    CozyValue *b = cozy_field(fit, "b");
    double bb[2] = {0, 0};
    CHECK(b && cozy_copy_matrix(b, bb, 2) && fabs(bb[0] - 1) < 1e-9 && fabs(bb[1] - 2) < 1e-9,
          "ols.b = [%g, %g]", bb[0], bb[1]);
    CHECK(cozy_field(fit, "nope") == NULL, "missing field");
    cozy_release(b); cozy_release(fit); cozy_release(oa[0]); cozy_release(oa[1]); cozy_expr_free(o);

    /* errors come back as messages, never crashes; session survives */
    CozyExpr *bad = cozy_compile("x", "inv(x)", err, sizeof err);
    double sing[4] = {1, 2, 2, 4};
    CozyValue *sm = cozy_mat(2, 2, sing);
    r = cozy_call(bad, &sm, 1, err, sizeof err);
    printf("singular inv -> %s\n", r ? "value" : err);
    cozy_release(r); cozy_release(sm);
    CozyValue *none[1];
    r = cozy_call(bad, none, 0, err, sizeof err);
    CHECK(r == NULL && err[0], "arity error expected");
    printf("arity -> %s\n", err);
    cozy_expr_free(bad);
    CHECK(cozy_compile("x", "1 +", err, sizeof err) == NULL && err[0], "parse error expected");
    printf("parse -> %s\n", err);

    /* sandbox: effects are refused, in a formula and in a package-visible name */
    const char *evil[] = { "system(\"echo pwned\")", "readcsv(\"/etc/passwd\")", "eval(\"1+1\")",
                           "load(\"finance\")", "print(1)", "save(\"x.cz\")", "run(\"x.cz\")" };
    for (size_t i = 0; i < sizeof evil / sizeof *evil; i++) {
        CozyExpr *e = cozy_compile("", evil[i], err, sizeof err);
        CozyValue *rv = e ? cozy_call(e, NULL, 0, err, sizeof err) : NULL;
        CHECK(rv == NULL, "'%s' was NOT refused", evil[i]);
        printf("sandbox %-28s -> %s\n", evil[i], err);
        cozy_release(rv); cozy_expr_free(e);
    }

    /* strings and bools round-trip */
    CozyValue *sv = cozy_str("hi");
    CHECK(cozy_kind(sv) == COZY_STRING && !strcmp(cozy_to_string(sv), "hi"), "string");
    cozy_release(sv);

    printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails != 0;
}
