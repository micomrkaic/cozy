#!/usr/bin/env python3
"""Independent reference for packages/dist.cz (not run by `make test` — it
needs scipy and arviz). It shares nothing with the package:

  1. every density, mass, distribution function, quantile and log density,
     over a grid of parameters and arguments, against scipy.stats;
  2. every rand, against the distribution it claims (Kolmogorov-Smirnov for
     the continuous ones, chi-squared on the cell counts for the discrete);
  3. mcmc.ess and mcmc.rhat against ArviZ (ess method "mean", rhat method
     "split": the estimators of BDA3 without rank normalization) on AR(1)
     chains written here and read by Cozy from a file;
  4. mcmc.metropolis against posteriors known in closed form
     (Kolmogorov-Smirnov on thinned draws, and R-hat).

    python3 tests/ref_dist.py            # the comparison
    python3 tests/ref_dist.py --golden   # also rewrite tests/data/mcmc_chains.csv and
                                         # print the ArviZ values tests/102_mcmc.test carries

It drives ./cozy (or $COZY) and prints the worst discrepancy per group; the
verdict is the exit code. The golden tests (tests/34_dist.test,
tests/101_dist_discrete.test, tests/102_mcmc.test) carry values printed by
scipy and arviz, so the suite itself needs neither.
"""
import os
import subprocess
import sys
import tempfile

import numpy as np
from scipy import stats as st

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-dist-")
bad = 0


def cozy(script):
    """Run a script quietly; return what it printed."""
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write('load("packages/dist.cz");\n' + script)
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=600)
    if r.returncode != 0 or r.stderr.strip():
        sys.exit("ref_dist: cozy failed\n" + script[:400] + "\n" + r.stderr[:2000])
    return r.stdout


def cozy_values(exprs):
    """Evaluate expressions giving arrays; return each as a flat numpy array."""
    lines, files = [], []
    for i, e in enumerate(exprs):
        fn = os.path.join(TMP, f"v{i}.csv")
        files.append(fn)
        lines.append(f'writecsv("{fn}", {e});')
    cozy("\n".join(lines))
    return [np.atleast_1d(np.loadtxt(fn, delimiter=",")).ravel() for fn in files]


def lit(v):
    """A Cozy column literal with every digit."""
    return "[" + "; ".join(repr(float(x)) for x in np.atleast_1d(v)) + "]"


def report(name, worst, tol):
    global bad
    ok = worst <= tol
    bad += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {name:44s} worst {worst:.3g} (tolerance {tol:g})")


def report_p(name, p):
    """A goodness-of-fit group: the smallest p-value must not be tiny."""
    global bad
    ok = p > 1e-3
    bad += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {name:44s} smallest p-value {p:.3g} (must exceed 0.001)")


def relerr(a, b):
    a, b = np.asarray(a, float), np.asarray(b, float)
    return float(np.max(np.abs(a - b) / np.maximum(1.0, np.abs(b))))


# ---- 1. values against scipy ------------------------------------------------
P = np.array([1e-6, 0.001, 0.025, 0.2, 0.5, 0.8, 0.975, 0.999, 1 - 1e-6])

CONT = {  # name: (cozy parameter lists, scipy frozen-distribution maker, x grid)
    "norm": ([(0, 1), (3, 2), (-5, 0.01)], lambda mu, s: st.norm(mu, s), None),
    "student": ([(1,), (3,), (30,), (2.5,)], lambda v: st.t(v), None),
    "chi2": ([(1,), (3,), (50,), (0.7,)], lambda k: st.chi2(k), None),
    "fdist": ([(4, 20), (1, 1), (30, 7)], lambda a, b: st.f(a, b), None),
    "expo": ([(2,), (0.01,), (300,)], lambda r: st.expon(scale=1 / r), None),
    "unif": ([(0, 2), (-3, 7)], lambda a, b: st.uniform(a, b - a), None),
    "gam": ([(2, 3), (0.5, 1), (40, 0.1), (1, 5)], lambda a, b: st.gamma(a, scale=1 / b), None),
    "invgam": ([(3, 2), (0.8, 1), (20, 50)], lambda a, b: st.invgamma(a, scale=b), None),
    "betadist": ([(2, 5), (0.5, 0.5), (30, 3), (1, 1)], lambda a, b: st.beta(a, b), None),
    "lognorm": ([(0, 1), (1, 2), (-3, 0.2)], lambda mu, s: st.lognorm(s, scale=np.exp(mu)), None),
}
DISC = {
    "binom": ([(10, 0.5), (100, 0.62), (1000, 0.01), (7, 0), (7, 1), (0, 0.3)], lambda n, p: st.binom(n, p)),
    "poisson": ([(3.5,), (0.01,), (100,), (400,)], lambda lam: st.poisson(lam)),
    "geom": ([(0.3,), (0.01,), (1,), (0.999,)], lambda p: st.nbinom(1, p)),  # failures before the first success
    "nbinom": ([(3, 0.4), (2.5, 0.3), (0.2, 0.05), (50, 0.9)], lambda r, p: st.nbinom(r, p)),
    "hyper": ([(50, 5, 10), (60, 40, 20), (10, 10, 3), (10, 0, 3), (500, 100, 200)], lambda N, K, n: st.hypergeom(N, K, n)),
    "dunif": ([(1, 6), (-3, 3), (5, 5)], lambda a, b: st.randint(a, b + 1)),
}

worst = {k: 0.0 for k in ("pdf", "cdf", "inv", "logpdf", "pmf", "dcdf", "dinv", "logpmf")}
for name, (plists, make, _) in CONT.items():
    for pr in plists:
        d = make(*pr)
        x = d.ppf(P)  # arguments spread over the whole distribution
        args = ", ".join(repr(float(v)) for v in pr)
        got = cozy_values([
            f"{lit(x)} ~> (fn x -> {name}.pdf(x, {args}))",
            f"{lit(x)} ~> (fn x -> {name}.cdf(x, {args}))",
            f"{lit(P)} ~> (fn p -> {name}.inv(p, {args}))",
            f"{lit(x)} ~> (fn x -> {name}.logpdf(x, {args}))",
        ])
        worst["pdf"] = max(worst["pdf"], relerr(got[0] / np.maximum(d.pdf(x), 1e-300), 1.0))
        worst["cdf"] = max(worst["cdf"], float(np.max(np.abs(got[1] - d.cdf(x)))))
        # a quantile is right if it is close in x OR close in probability: in a
        # flat tail (F(1,1) at 1 - 1e-6 is 4e11) only the second can be asked,
        # and where the density is unbounded (chi2 below 2 degrees of freedom
        # near 0, quantile 1e-17) only the first
        q_ref = d.ppf(P)
        e = np.minimum(np.abs(got[2] - q_ref) / np.maximum(1.0, np.abs(q_ref)), np.abs(d.cdf(got[2]) - P))
        worst["inv"] = max(worst["inv"], float(np.max(e)))
        worst["logpdf"] = max(worst["logpdf"], relerr(got[3], d.logpdf(x)))
for name, (plists, make) in DISC.items():
    for pr in plists:
        d = make(*pr)
        lo, hi = d.ppf(1e-9), d.ppf(1 - 1e-9)
        k = np.unique(np.concatenate([np.arange(lo, min(hi, lo + 60) + 1), np.round(np.linspace(lo, hi, 25))]))
        args = ", ".join(repr(v) if isinstance(v, int) else repr(float(v)) for v in pr)
        got = cozy_values([
            f"{lit(k)} ~> (fn k -> {name}.pmf(k, {args}))",
            f"{lit(k + 0.5)} ~> (fn x -> {name}.cdf(x, {args}))",   # between the integers too
            f"{lit(P)} ~> (fn p -> {name}.inv(p, {args}))",
            f"{lit(k)} ~> (fn k -> if {name}.pmf(k, {args}) > 0 then {name}.logpmf(k, {args}) else 0 end)",
        ])
        pm = d.pmf(k)
        worst["pmf"] = max(worst["pmf"], float(np.max(np.abs(got[0] - pm) / np.maximum(pm, 1e-300) * (pm > 1e-290))))
        worst["dcdf"] = max(worst["dcdf"], float(np.max(np.abs(got[1] - d.cdf(k)))))
        worst["dinv"] = max(worst["dinv"], float(np.max(np.abs(got[2] - d.ppf(P)))))
        worst["logpmf"] = max(worst["logpmf"], relerr(got[3], np.where(pm > 0, d.logpmf(k), 0.0)))
report("continuous pdf (relative)", worst["pdf"], 1e-9)
report("continuous cdf (absolute)", worst["cdf"], 1e-10)
report("continuous inv (in x or in probability)", worst["inv"], 1e-10)
report("continuous logpdf", worst["logpdf"], 1e-10)
report("discrete pmf (relative)", worst["pmf"], 1e-9)
report("discrete cdf (absolute)", worst["dcdf"], 1e-10)
report("discrete inv (must be the same integer)", worst["dinv"], 0)
report("discrete logpmf", worst["logpmf"], 1e-10)

# ---- 1b. arrays: the same numbers as one call per element --------------------
# Group 1 calls every function one x at a time and compares with scipy. Here
# each function is given an array (a column, a row, a matrix), then arrays of
# PARAMETERS, and must return exactly what the one-at-a-time calls return, in
# the argument's shape: so what group 1 establishes holds for arrays. The
# arguments include points outside the support, non-integers for the
# discrete ones, inf and nan.
def array_checks():
    lines = ['let same = fn A, B -> all(size(A) == size(B)) && all((A == B) | ((A != A) & (B != B)));',
             'let bad = 0;',
             'let chk = fn ok, what -> ( if !ok then print("MISMATCH " + what) end; if ok then 0 else 1 end );']
    n = 0
    for table, fns in ((CONT, ("pdf", "cdf", "inv", "logpdf")), (DISC, ("pmf", "cdf", "inv", "logpmf"))):
        for name, spec in table.items():
            plists, make = spec[0], spec[1]
            cols = list(zip(*plists))                                   # parameter j of every set
            mids = [float(make(*pr).ppf(0.4)) for pr in plists]         # one sensible x per set
            for pr in plists:
                d = make(*pr)
                x = np.concatenate([d.ppf(P), [-3.5, 0.0, 0.5, 1.0, 2.0, 1e6, np.inf, -np.inf, np.nan]])
                x = np.where(np.isnan(x) & (np.arange(len(x)) < len(P)), 0.0, x)
                args = ", ".join(repr(v) if isinstance(v, int) else repr(float(v)) for v in pr)
                X = "[" + "; ".join("nan" if v != v else ("inf" if v == np.inf else ("-inf" if v == -np.inf else repr(float(v)))) for v in x) + "]"
                lines.append(f"let X = {X}; let Pq = {lit(P)};")
                for f in fns:
                    A = "Pq" if f == "inv" else "X"
                    one = f"(fn x -> {name}.{f}(x, {args}))"
                    for shape, expr in (("column", A), ("row", f"{A}'"), ("matrix", f"reshape({A}[1 : 8, 1], 2, 4)")):
                        lines.append(f'bad = bad + chk(same({name}.{f}({expr}, {args}), ({expr}) ~> {one}), "{name}.{f} {shape} ({args})");')
                        n += 1
            # arrays of parameters, with an array of x and with one x
            K = len(plists)
            pa = [lit(c) for c in cols]
            pnames = [f"A{j}" for j in range(len(cols))]
            lines.append("; ".join(f"let {nm} = {v}" for nm, v in zip(pnames, pa)) + f"; let Xc = {lit(mids)}; let Pc = {lit(np.linspace(0.1, 0.9, K))}; let I = (1 : {K})';")
            for f in fns:
                A = "Pc" if f == "inv" else "Xc"
                x0 = "0.3" if f == "inv" else repr(mids[0])
                each = ", ".join(f"{nm}[i]" for nm in pnames)
                lines.append(f'bad = bad + chk(same({name}.{f}({A}, {", ".join(pnames)}), I ~> (fn i -> {name}.{f}({A}[i], {each}))), "{name}.{f} parameter arrays");')
                lines.append(f'bad = bad + chk(same({name}.{f}({x0}, {", ".join(pnames)}), I ~> (fn i -> {name}.{f}({x0}, {each}))), "{name}.{f} one x, parameter arrays");')
                n += 2
    lines.append('print("{}", bad);')
    out = cozy("\n".join(lines)).strip().split("\n")
    for l in out[:-1]:
        print("    " + l)
    return int(float(out[-1])), n


nbad, ncheck = array_checks()
report(f"arrays equal one call per element ({ncheck} checks)", nbad, 0)

# ---- 2. rand against the distribution it claims -----------------------------
pmin = 1.0
n = 20000
for name, (plists, make, _) in CONT.items():
    pr = plists[0]
    args = ", ".join(repr(float(v)) for v in pr)
    (x,) = cozy_values([f"(rng(20261213); {name}.rand({n}, {args}))"])
    pmin = min(pmin, st.kstest(x, make(*pr).cdf).pvalue)
report_p("continuous rand (Kolmogorov-Smirnov)", pmin)
pmin = 1.0
for name, (plists, make) in DISC.items():
    pr = plists[0]
    d = make(*pr)
    args = ", ".join(repr(v) if isinstance(v, int) else repr(float(v)) for v in pr)
    (x,) = cozy_values([f"(rng(20261213); {name}.rand({n}, {args}))"])
    assert np.all(x == np.round(x)), name
    lo, hi = int(d.ppf(1e-4)), int(d.ppf(1 - 1e-4))
    cells = np.arange(lo, hi + 1)
    obs = np.array([np.sum(x == c) for c in cells] + [np.sum((x < lo) | (x > hi))], float)
    exp = np.append(d.pmf(cells), 1 - d.pmf(cells).sum()) * n
    keep = exp > 5
    obs, exp = np.append(obs[keep], obs[~keep].sum()), np.append(exp[keep], exp[~keep].sum())
    if exp[-1] == 0:
        obs, exp = obs[:-1], exp[:-1]
    pmin = min(pmin, st.chisquare(obs, exp * obs.sum() / exp.sum()).pvalue)
report_p("discrete rand (chi-squared)", pmin)

# ---- 3. ess and rhat against ArviZ ------------------------------------------
import arviz as az

rs = np.random.default_rng(38)
w_ess = w_rhat = 0.0
cases = [(1, 1000, 0.0, 0.0), (1, 1001, 0.9, 0.0), (4, 500, 0.5, 0.0), (4, 2000, 0.95, 0.0),
         (2, 300, 0.99, 0.0), (4, 400, 0.3, 1.5), (3, 77, -0.5, 0.0), (8, 5000, 0.999, 0.0), (4, 9, 0.2, 0.0)]
for chains, nd, rho, shift in cases:
    x = np.zeros((chains, nd))
    for c in range(chains):
        e = rs.normal(size=nd)
        x[c, 0] = e[0]
        for t in range(1, nd):
            x[c, t] = rho * x[c, t - 1] + np.sqrt(1 - rho * rho) * e[t]
        x[c] += shift * c  # chains that disagree
    fn = os.path.join(TMP, "chain.csv")
    np.savetxt(fn, x.reshape(-1, 1), fmt="%.17g")  # chain after chain
    got = cozy_values([f'mcmc.ess(readcsv("{fn}"), {chains})', f'mcmc.rhat(readcsv("{fn}"), {chains})'])
    ess = float(az.ess(x, method="mean"))
    rhat = float(az.rhat(x, method="split")) if chains > 1 else \
        float(az.rhat(np.stack([x[0, :nd // 2], x[0, nd - nd // 2:]]), method="identity"))
    w_ess = max(w_ess, abs(got[0][0] - ess) / ess)
    w_rhat = max(w_rhat, abs(got[1][0] - rhat) / rhat)
report("mcmc.ess against ArviZ (relative)", w_ess, 1e-8)
report("mcmc.rhat against ArviZ (relative)", w_rhat, 1e-10)

# ---- 4. the sampler against posteriors known in closed form -----------------
y = [3, 5, 2, 4, 6, 3, 1, 4]
targets = [
    ("beta-binomial", "fn th -> betadist.logpdf(th, 2, 2) + binom.logpmf(7, 20, th)", "0.5", st.beta(9, 15)),
    ("gamma-Poisson", f"fn lam -> gam.logpdf(lam, 2, 1) + sum({lit(y)} ~> (fn yi -> poisson.logpmf(yi, lam)))",
     "1.0", st.gamma(2 + sum(y), scale=1 / (1 + len(y)))),
    ("normal mean, known variance", "fn m -> norm.logpdf(m, 0, 10) + sum([1.2; 0.4; 2.2; 1.9] ~> (fn yi -> norm.logpdf(yi, m, 1)))",
     "0.0", st.norm(5.7 / (4 + 0.01), 1 / np.sqrt(4 + 0.01))),
    ("inverse-gamma variance", "fn v -> if v <= 0 then -inf else invgam.logpdf(v, 3, 2) + sum([0.5; -1.1; 0.3; 2.0; -0.7] ~> (fn yi -> norm.logpdf(yi, 0, sqrt(v)))) end",
     "1.0", st.invgamma(3 + 2.5, scale=2 + 0.5 * (0.25 + 1.21 + 0.09 + 4.0 + 0.49))),
]
pmin, rmax = 1.0, 0.0
for name, lp, x0, post in targets:
    fn = os.path.join(TMP, "post.csv")
    out = cozy(f'rng(7); let r = mcmc.metropolis({lp}, {x0}, 20000); writecsv("{fn}", r.draws[1 : 80000, 1]); print("{{}}", r.rhat[1]);')
    d = np.loadtxt(fn)
    pmin = min(pmin, st.kstest(d[::40], post.cdf).pvalue)  # thinned: 2000 nearly independent draws
    rmax = max(rmax, float(out.split()[-1]))
report_p("mcmc.metropolis (Kolmogorov-Smirnov)", pmin)
report("mcmc.metropolis: largest R-hat", rmax, 1.01)

# ---- the data file and the values the golden test carries -------------------
if "--golden" in sys.argv:
    rg = np.random.default_rng(102)
    g = np.zeros((4, 250))
    for c in range(4):
        e = rg.normal(size=250)
        g[c, 0] = e[0]
        for t in range(1, 250):
            g[c, t] = 0.8 * g[c, t - 1] + 0.6 * e[t]
    np.savetxt("tests/data/mcmc_chains.csv", g.reshape(-1, 1), fmt="%.10g")
    g = np.loadtxt("tests/data/mcmc_chains.csv").reshape(4, 250)   # as Cozy will read it
    print("tests/data/mcmc_chains.csv: 4 AR(1) chains of 250, rho = 0.8, chain after chain")
    print(f"  ess, 4 chains          {float(az.ess(g, method='mean')):.10g}")
    print(f"  rhat, 4 chains         {float(az.rhat(g, method='split')):.10g}")
    print(f"  ess, as one chain      {float(az.ess(g.reshape(1, -1), method='mean')):.10g}")
    one = g.reshape(-1)
    print(f"  rhat, as one chain     {float(az.rhat(np.stack([one[:500], one[500:]]), method='identity')):.10g}")
    sh = g + np.arange(4)[:, None]                                  # chains that disagree
    print(f"  ess, chain c + (c-1)   {float(az.ess(sh, method='mean')):.10g}")
    print(f"  rhat, chain c + (c-1)  {float(az.rhat(sh, method='split')):.10g}")

print("ref_dist:", "all groups agree" if not bad else f"{bad} group(s) DISAGREE")
sys.exit(1 if bad else 0)
