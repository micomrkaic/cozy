#!/usr/bin/env python3
"""Independent reference for packages/est.cz (0.2.0): ols, iv, mle, wald, delta.
Not run by `make test`: it needs numpy, statsmodels and linearmodels. `make refs` runs it.

  1. ols against statsmodels' OLS and WLS: coefficients, the six covariance
     estimators (classical, HC0 to HC3, clustered, Newey-West), r2, the root
     mean squared error, t and p. 60 data sets of 12 to 400 observations and
     2 to 7 regressors, with heteroskedastic and serially correlated errors.
  2. iv against linearmodels' IV2SLS (debiased, as est.cz is): coefficients,
     classical, robust and clustered standard errors, the first-stage F of
     each endogenous regressor, Sargan's statistic. One or two endogenous
     regressors, just identified and overidentified.
  3. mle against statsmodels' Probit, Logit and Poisson: estimates, the
     log likelihood, standard errors from the Hessian, the sandwich (their
     cov_type HC0) and the outer product of the scores (computed here from
     their scores); and a normal regression against ols's closed form.
  4. wald against statsmodels' wald_test, delta against J V J' with the
     Jacobian written out by hand.

    python3 tests/ref_est.py

Drives ./cozy (or $COZY); the verdict is the exit code.
"""
import importlib.util
import os
import re
import subprocess
import sys
import tempfile
import warnings

import numpy as np
import statsmodels.api as sm
from linearmodels.iv import IV2SLS
from scipy import stats

COZY = os.environ.get("COZY", "./cozy")
TMP = tempfile.mkdtemp(prefix="ref-est-")
rng = np.random.default_rng(int(os.environ.get("REF_SEED", "20261217")))     # any seed must agree (PLAYBOOK, "one seed, one machine")
warnings.simplefilter("ignore")


def lit(M):
    M = np.atleast_2d(np.asarray(M, dtype=float))
    return "[" + "; ".join(", ".join(repr(float(z)) for z in row) for row in M) + "]"


def run(jobs):
    """jobs: list of (setup, {name: expression}). Returns a list of {name: array}; an error stops everything."""
    lines = ['load("est"); load("dist");',
             'let ref_out = fn v -> if numel(v) == 1 then zeros(1, 1) + v else 1.0 * v end;']
    for i, (setup, outs) in enumerate(jobs):
        lines.append(setup + ";")
        for name, expr in outs.items():
            lines.append(f'writecsv("{TMP}/j{i}_{name}.csv", ref_out({expr}));')
        lines.append(f'print("@{i}");')
    path = os.path.join(TMP, "s.cz")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    r = subprocess.run([COZY, "-q", path], capture_output=True, text=True, timeout=1800)
    done = set(int(m) for m in re.findall(r"@(\d+)", r.stdout))
    if r.returncode != 0 or r.stderr.strip() or len(done) != len(jobs):
        said = (r.stderr or r.stdout)
        sys.exit("ref_est: cozy failed\n" + said[:600] + "\n...\n" + said[-300:])
    return [{name: np.genfromtxt(f"{TMP}/j{i}_{name}.csv", delimiter=",", ndmin=2) for name in outs}
            for i, (_, outs) in enumerate(jobs)]


bad = 0
made = {}
worst = {}


def check(what, got, want, tol):
    global bad
    made[what] = made.get(what, 0) + 1
    got, want = np.asarray(got, float).ravel(), np.asarray(want, float).ravel()
    if got.shape != want.shape:
        bad += 1
        print(f"  DISAGREE: {what}: {got.size} numbers for {want.size}")
        return
    with np.errstate(all="ignore"):
        err = float(np.max(np.abs(got - want) / np.maximum(np.abs(want), 1e-300))) if want.size else 0.0
    if np.isnan(err):
        err = np.inf
    worst[what] = max(worst.get(what, 0.0), err)
    if not err <= tol:
        bad += 1
        if bad <= 25:
            print(f"  DISAGREE: {what}: off by {err:.2e} relative (allowed {tol:.0e}); got {got[:3]}, wanted {want[:3]}")


def bartlett_meat(S, L):
    """sum_t s_t s_t' plus the Bartlett-weighted autocovariances up to lag L, as [TS] newey writes it."""
    M = S.T @ S
    for j in range(1, L + 1):
        Gj = S[j:].T @ S[:-j]
        M += (1 - j / (L + 1)) * (Gj + Gj.T)
    return M


def newey_se(y, X, L):
    n, k = X.shape
    b = np.linalg.lstsq(X, y, rcond=None)[0]
    e = y - X @ b
    A = np.linalg.inv(X.T @ X)
    return np.sqrt(np.diag(n / (n - k) * A @ bartlett_meat(X * e[:, None], L) @ A))


def ivregress(y, X, Z, cov, small, g=None, L=0):
    """Stata's ivregress 2sls from [R] ivregress, Methods and formulas, written out: (b, se, df)."""
    n, k = X.shape
    Xh = Z @ np.linalg.lstsq(Z, X, rcond=None)[0]
    A = np.linalg.inv(Xh.T @ X)
    b = A @ Xh.T @ y
    e = y - X @ b
    df = n - k if small else np.inf
    adj = n / (n - k) if small else 1.0
    if cov == "classical":
        return b, np.sqrt(np.diag(e @ e / (n - k if small else n) * A)), df
    S = Xh * e[:, None]
    if cov == "robust":
        M = S.T @ S
    elif cov == "hac":
        M = bartlett_meat(S, L)
    else:
        labels = np.unique(g)
        sums = np.array([S[g == c].sum(0) for c in labels])
        M = sums.T @ sums
        if small:
            # (N - 1) / (N - k) * G / (G - 1), as regress: what Stata computes (run at 0.2.7; the manual had
            # been read as N / (N - k) * G / (G - 1), and Stata's numbers were sqrt(60 / 59) smaller)
            adj = (n - 1) / (n - k) * len(labels) / (len(labels) - 1)
            df = len(labels) - 1
    return b, np.sqrt(np.diag(adj * A @ M @ A)), df


# ---- 1. ols -------------------------------------------------------------------
jobs, refs = [], []
for trial in range(60):
    n = int(rng.integers(12, 400))
    k = int(rng.integers(2, 8))
    X = np.column_stack([np.ones(n), rng.standard_normal((n, k - 1)) * 10.0 ** rng.integers(-2, 3, k - 1)])
    e = rng.standard_normal(n) * (0.5 + np.abs(X[:, 1]) / np.abs(X[:, 1]).mean())     # heteroskedastic
    for t in range(1, n):
        e[t] += 0.5 * e[t - 1]                                                       # and serially correlated
    y = X @ rng.standard_normal(k) + e
    G = int(rng.integers(3, max(4, n // 4)))
    g = rng.integers(0, G, n)
    g[:G] = np.arange(G)                                                             # every label used
    L = int(rng.integers(0, 6))
    w = rng.uniform(0.2, 3.0, n)
    setup = (f"let y = {lit(y[:, None])}; let X = {lit(X)}; let g = {lit(g[:, None])}; let w = {lit(w[:, None])}; "
             f"let r = ols(y, X)")
    outs = {"b": "r.b", "se": "r.se", "r2": "r.r2", "sigma": "r.sigma", "t": "r.t", "p": "r.p", "df": "r.df",
            "fit": "max(abs(r.fitted + r.resid - y))"}
    for c in ("hc0", "hc1", "hc2", "hc3"):
        outs[c] = f'ols(y, X, {{cov = "{c}"}}).se'
    outs["robust"] = 'ols(y, X, {cov = "robust"}).V'
    outs["cluster"] = 'ols(y, X, {cov = "cluster", cluster = g}).se'
    outs["clusterdf"] = 'ols(y, X, {cov = "cluster", cluster = g}).df'
    outs["hac"] = f'ols(y, X, {{cov = "hac", lags = {L}}}).se'
    outs["wb"] = "ols(y, X, {w = w}).b"
    outs["wse"] = "ols(y, X, {w = w}).se"
    outs["wr2"] = "ols(y, X, {w = w}).r2"
    outs["wrob"] = 'ols(y, X, {w = w, cov = "hc1"}).se'
    jobs.append((setup, outs))
    refs.append((n, k, X, y, g, L, w))
for (n, k, X, y, g, L, w), out in zip(refs, run(jobs)):
    m = sm.OLS(y, X).fit()
    check("ols b", out["b"], m.params, 1e-9)
    check("ols se, classical", out["se"], m.bse, 1e-9)
    check("ols r2", out["r2"], m.rsquared, 1e-9)
    check("ols sigma", out["sigma"], np.sqrt(m.mse_resid), 1e-9)
    check("ols t", out["t"], m.tvalues, 1e-8)
    check("ols p", out["p"], m.pvalues, 1e-6)
    check("ols df", out["df"], n - k, 0)
    made["ols fitted + resid = y"] = made.get("ols fitted + resid = y", 0) + 1
    if not out["fit"].item() <= 1e-9 * np.abs(y).max():
        bad += 1
        print("  DISAGREE: ols: fitted + resid is not y")
    for c in ("hc0", "hc1", "hc2", "hc3"):
        check("ols se, " + c, out[c], sm.OLS(y, X).fit(cov_type=c.upper()).bse, 1e-8)
    check("ols V, robust is hc1", out["robust"], sm.OLS(y, X).fit(cov_type="HC1").cov_params(), 1e-7)
    check("ols se, cluster", out["cluster"], sm.OLS(y, X).fit(cov_type="cluster", cov_kwds={"groups": g}).bse, 1e-8)
    check("ols df, cluster", out["clusterdf"], len(np.unique(g)) - 1, 0)
    check("ols se, hac", out["hac"], sm.OLS(y, X).fit(cov_type="HAC", cov_kwds={"maxlags": L, "use_correction": True}).bse, 1e-8)
    check("ols se, hac (newey's formula)", out["hac"], newey_se(y, X, L), 1e-8)
    mw = sm.WLS(y, X, weights=w).fit()
    check("wls b", out["wb"], mw.params, 1e-9)
    check("wls se", out["wse"], mw.bse, 1e-9)
    check("wls r2", out["wr2"], mw.rsquared, 1e-9)
    check("wls se, hc1", out["wrob"], sm.WLS(y, X, weights=w).fit(cov_type="HC1").bse, 1e-8)

# ---- 2. iv --------------------------------------------------------------------
jobs, refs = [], []
for trial in range(40):
    n = int(rng.integers(40, 500))
    kx = int(rng.integers(0, 3))                      # exogenous regressors besides the constant
    ke = int(rng.integers(1, 3))                      # endogenous regressors
    kz = ke + int(rng.integers(0, 3))                 # instruments outside the equation
    exog = np.column_stack([np.ones(n), rng.standard_normal((n, kx))])
    inst = rng.standard_normal((n, kz))
    u = rng.standard_normal(n)
    endog = inst @ rng.uniform(0.5, 1.5, (kz, ke)) + exog @ rng.standard_normal((1 + kx, ke)) \
        + 0.8 * u[:, None] + rng.standard_normal((n, ke))
    y = exog @ rng.standard_normal(1 + kx) + endog @ rng.standard_normal(ke) + u * (1 + 0.5 * np.abs(inst[:, 0]))
    G = int(rng.integers(5, max(6, n // 5)))
    g = rng.integers(0, G, n)
    g[:G] = np.arange(G)
    X = np.column_stack([exog, endog])
    Z = np.column_stack([exog, inst])
    L = int(rng.integers(0, 6))
    setup = f"let y = {lit(y[:, None])}; let X = {lit(X)}; let Z = {lit(Z)}; let g = {lit(g[:, None])}; let r = iv(y, X, Z)"
    outs = {"b": "r.b", "first": "r.first", "J": "r.overid.J", "Jdf": "r.overid.df", "sigma": "r.sigma",
            "sigma_small": "iv(y, X, Z, {small = true}).sigma"}
    for cov, extra in (("classical", ""), ("robust", ""), ("cluster", ", cluster = g"), ("hac", f", lags = {L}")):
        for small in ("false", "true"):
            call = f'iv(y, X, Z, {{cov = "{cov}"{extra}, small = {small}}})'
            outs[f"se {cov} {small}"] = call + ".se"
            outs[f"p {cov} {small}"] = call + ".p"
            outs[f"df {cov} {small}"] = call + ".df"
    outs["hc0"] = 'iv(y, X, Z, {cov = "hc0", small = true}).se'
    outs["hc1"] = 'iv(y, X, Z, {cov = "hc1"}).se'
    jobs.append((setup, outs))
    refs.append((y, exog, endog, inst, g, kx, ke, kz, L))
for (y, exog, endog, inst, g, kx, ke, kz, L), out in zip(refs, run(jobs)):
    mod = IV2SLS(y, exog, endog, inst)
    m = mod.fit(cov_type="unadjusted", debiased=False)
    X = np.column_stack([exog, endog])
    Z = np.column_stack([exog, inst])
    n, k = X.shape
    check("iv b", out["b"], m.params, 1e-8)
    # Stata's formulas, written out above, for all eight; linearmodels where it has the same convention
    for cov in ("classical", "robust", "cluster", "hac"):
        for small in (False, True):
            key = f"{cov} {'true' if small else 'false'}"
            b, se, df = ivregress(y, X, Z, cov, small, g, L)
            check(f"iv se, {cov}{', small' if small else ''}", out["se " + key], se, 1e-7)
            want_df = out["df " + key].item()
            if not (want_df == df):
                bad += 1
                print(f"  DISAGREE: iv df, {key}: {want_df} for {df}")
            tt = np.abs(b / se)
            pp = 2 * stats.norm.sf(tt) if df == np.inf else 2 * stats.t.sf(tt, df)
            check(f"iv p, {cov}{', small' if small else ''}", out["p " + key], pp, 1e-7)
    check("iv se, classical (linearmodels)", out["se classical false"], m.std_errors, 1e-8)
    check("iv se, classical, small (linearmodels)", out["se classical true"],
          mod.fit(cov_type="unadjusted", debiased=True).std_errors, 1e-8)
    check("iv se, robust (linearmodels)", out["se robust false"], mod.fit(cov_type="robust", debiased=False).std_errors, 1e-7)
    check("iv se, cluster, small (linearmodels)", out["se cluster true"],
          mod.fit(cov_type="clustered", clusters=g, debiased=True).std_errors, 1e-7)
    check("iv se, robust, small (linearmodels)", out["se robust true"], mod.fit(cov_type="robust", debiased=True).std_errors, 1e-7)
    check("iv se, hac (linearmodels)", out["se hac false"],
          mod.fit(cov_type="kernel", kernel="bartlett", bandwidth=L, debiased=False).std_errors, 1e-7)
    check("iv se, hc0", out["hc0"], ivregress(y, X, Z, "robust", False)[1], 1e-7)
    check("iv se, hc1", out["hc1"], ivregress(y, X, Z, "robust", True)[1], 1e-7)
    e = y - X @ m.params.to_numpy()
    check("iv sigma", out["sigma"], np.sqrt(e @ e / n), 1e-8)
    check("iv sigma, small", out["sigma_small"], np.sqrt(e @ e / (n - k)), 1e-8)
    f = out["first"].ravel()
    if not np.isnan(f[: 1 + kx]).all():
        bad += 1
        print("  DISAGREE: iv: an exogenous regressor was given a first-stage F")
    # the F of the excluded instruments on (q, n - L): estat firststage's, and linearmodels' when debiased
    check("iv first-stage F", f[1 + kx:],
          mod.fit(cov_type="unadjusted", debiased=True).first_stage.diagnostics["f.stat"].to_numpy(), 1e-7)
    check("iv overid df", out["Jdf"], kz - ke, 0)
    if kz > ke:
        check("iv Sargan J", out["J"], m.sargan.stat, 1e-7)

# ---- 3. mle -------------------------------------------------------------------
jobs, refs = [], []
for trial in range(24):
    n = int(rng.integers(80, 600))
    k = int(rng.integers(2, 5))
    X = np.column_stack([np.ones(n), rng.standard_normal((n, k - 1))])
    beta = rng.uniform(-0.8, 0.8, k)
    kind = ("probit", "logit", "poisson")[trial % 3]
    if kind == "poisson":
        y = rng.poisson(np.exp(X @ beta)).astype(float)
        ll = "poisson.logpmf(y, exp(X * th))"
    elif kind == "probit":
        y = (X @ beta + rng.standard_normal(n) > 0).astype(float)
        ll = "(let q = 2 * y - 1; log(norm.cdf(q .* (X * th), 0, 1)))"
    else:
        y = (rng.uniform(size=n) < 1 / (1 + np.exp(-X @ beta))).astype(float)
        ll = "(let xb = X * th; y .* xb - log(1 + exp(xb)))"
    setup = (f"let y = {lit(y[:, None])}; let X = {lit(X)}; let f = fn th -> {ll}; "
             f"let r = mle(f, zeros({k}, 1))")
    outs = {"b": "r.b", "se": "r.se", "ll": "r.loglik", "n": "r.n", "aic": "r.aic", "bic": "r.bic", "p": "r.p",
            "g": "max(abs(r.grad))",
            "rob": 'mle(f, zeros(' + str(k) + ', 1), {cov = "robust"}).se',
            "opg": 'mle(f, zeros(' + str(k) + ', 1), {cov = "opg"}).se',
            "tot": 'mle(fn th -> sum(f(th)), zeros(' + str(k) + ', 1)).se'}
    jobs.append((setup, outs))
    refs.append((kind, X, y))
for (kind, X, y), out in zip(refs, run(jobs)):
    model = {"probit": sm.Probit, "logit": sm.Logit, "poisson": sm.Poisson}[kind](y, X)
    m = model.fit(disp=0, method="newton", tol=1e-12, maxiter=200)
    check(f"mle b ({kind})", out["b"], m.params, 2e-6)
    check(f"mle se, hessian ({kind})", out["se"], m.bse, 2e-6)
    check(f"mle log likelihood ({kind})", out["ll"], m.llf, 1e-9)
    check(f"mle aic ({kind})", out["aic"], m.aic, 1e-9)
    check(f"mle bic ({kind})", out["bic"], m.bic, 1e-9)
    check(f"mle p ({kind})", out["p"], m.pvalues, 1e-6)
    check(f"mle se, robust ({kind})", out["rob"], model.fit(disp=0, method="newton", tol=1e-12, maxiter=200,
                                                              cov_type="HC0").bse * np.sqrt(len(y) / (len(y) - 1)), 2e-6)
    S = model.score_obs(m.params)
    check(f"mle se, opg ({kind})", out["opg"], np.sqrt(np.diag(np.linalg.inv(S.T @ S))), 2e-6)
    check(f"mle se, f a single number ({kind})", out["tot"], m.bse, 2e-6)
    if not out["g"].item() <= 1e-5 * (1 + abs(m.llf)):
        bad += 1
        print(f"  DISAGREE: mle ({kind}): the gradient at the estimate is {out['g'].item():.1e}")
# a normal regression: the estimates are ols's, sigma^2 is e'e / n, and V(b) is sigma^2 inv(X'X) with that sigma^2
jobs, refs = [], []
for trial in range(8):
    n, k = int(rng.integers(30, 200)), int(rng.integers(2, 5))
    X = np.column_stack([np.ones(n), rng.standard_normal((n, k - 1))])
    y = X @ rng.standard_normal(k) + 0.7 * rng.standard_normal(n)
    setup = (f"let y = {lit(y[:, None])}; let X = {lit(X)}; let k = {k}; "
             f"let r = mle(fn th -> norm.logpdf(y, X * th[(1 : k)'], exp(th[k + 1])), zeros(k + 1, 1))")
    jobs.append((setup, {"b": "r.b", "se": "r.se", "d": "delta(r, fn th -> exp(th[k + 1])).b",
                         "dse": "delta(r, fn th -> exp(th[k + 1])).se"}))
    refs.append((X, y, n, k))
for (X, y, n, k), out in zip(refs, run(jobs)):
    b = np.linalg.lstsq(X, y, rcond=None)[0]
    s2 = np.sum((y - X @ b) ** 2) / n
    check("mle, normal regression: b", out["b"].ravel()[:k], b, 1e-6)
    check("mle, normal regression: se(b)", out["se"].ravel()[:k], np.sqrt(s2 * np.diag(np.linalg.inv(X.T @ X))), 1e-6)
    check("mle, normal regression: sigma by delta", out["d"], np.sqrt(s2), 1e-6)
    check("mle, normal regression: se(sigma) by delta", out["dse"], np.sqrt(s2 / (2 * n)), 1e-6)

# ---- 4. wald, delta -------------------------------------------------------------
jobs, refs = [], []
for trial in range(30):
    n, k = int(rng.integers(20, 200)), int(rng.integers(3, 7))
    X = np.column_stack([np.ones(n), rng.standard_normal((n, k - 1))])
    y = X @ rng.standard_normal(k) + rng.standard_normal(n)
    m = int(rng.integers(1, k))
    R = rng.standard_normal((m, k))
    q = rng.standard_normal(m)
    setup = f"let r = ols({lit(y[:, None])}, {lit(X)}); let w = wald(r, {lit(R)}, {lit(q[:, None])})"
    jobs.append((setup, {"W": "w.W", "p": "w.p", "F": "w.F", "pF": "w.pF",
                         "d": "delta(r, fn b -> [b[1] * b[2]; exp(b[3])]).se",
                         "W0": f"wald(r, {lit(R)}).W"}))
    refs.append((X, y, R, q, m))
for (X, y, R, q, m), out in zip(refs, run(jobs)):
    res = sm.OLS(y, X).fit()
    ft = res.wald_test((R, q), use_f=True, scalar=True)
    ct = res.wald_test((R, q), use_f=False, scalar=True)
    check("wald W", out["W"], ct.statistic, 1e-8)
    check("wald p", out["p"], ct.pvalue, 1e-6 if ct.pvalue > 1e-9 else np.inf)
    check("wald F", out["F"], ft.statistic, 1e-8)
    check("wald pF", out["pF"], ft.pvalue, 1e-6 if ft.pvalue > 1e-9 else np.inf)
    check("wald, q left out is zero", out["W0"], res.wald_test((R, np.zeros(m)), use_f=False, scalar=True).statistic, 1e-8)
    b, V = res.params, res.cov_params()
    J = np.zeros((2, len(b)))
    J[0, 0], J[0, 1], J[1, 2] = b[1], b[0], np.exp(b[2])
    check("delta se", out["d"], np.sqrt(np.diag(J @ V @ J.T)), 1e-9)

# ---- 4b. missing = "drop": the estimates of the complete rows (0.2.3) ----------------
jobs, refs = [], []
for trial in range(30):
    n = int(rng.integers(40, 300))
    k = int(rng.integers(2, 5))
    X = np.column_stack([np.ones(n), rng.standard_normal((n, k - 1))])
    z = rng.standard_normal((n, 2))
    xe = z @ np.array([0.9, -0.7]) + 0.6 * rng.standard_normal(n)
    y = X @ rng.standard_normal(k) + 0.5 * xe + rng.standard_normal(n)
    w = rng.uniform(0.5, 2.0, n)
    g = rng.integers(0, 8, n).astype(float)
    g[:8] = np.arange(8)
    for arr, rate in ((y, 0.05), (X[:, -1], 0.05), (z[:, 0], 0.04), (w, 0.03), (g, 0.03), (xe, 0.03)):
        arr[rng.uniform(size=n) < rate] = np.nan
    if trial % 5 == 0:
        y[0] = np.nan                                  # the first row, and the last, among them
        X[-1, 1] = np.nan
    XX = np.column_stack([X, xe])
    ZZ = np.column_stack([X, z])
    setup = (f"let y = {lit(y[:, None])}; let X = {lit(X)}; let XX = {lit(XX)}; let ZZ = {lit(ZZ)}; "
             f"let w = {lit(w[:, None])}; let g = {lit(g[:, None])}; let r = ols(y, X, {{missing = \"drop\"}})")
    outs = {"b": "r.b", "se": "r.se", "used": "r.used", "dropped": "r.dropped", "n": "r.n",
            "wb": 'ols(y, X, {missing = "drop", w = w}).b', "wused": 'ols(y, X, {missing = "drop", w = w}).used',
            "cse": 'ols(y, X, {missing = "drop", cov = "cluster", cluster = g}).se',
            "ivb": 'iv(y, XX, ZZ, {missing = "drop"}).b', "ivse": 'iv(y, XX, ZZ, {missing = "drop"}).se',
            "ivused": 'iv(y, XX, ZZ, {missing = "drop"}).used'}
    jobs.append((setup, outs))
    refs.append((y, X, XX, ZZ, w, g))
for (y, X, XX, ZZ, w, g), out in zip(refs, run(jobs)):
    ok = ~(np.isnan(y) | np.isnan(X).any(1))
    m = sm.OLS(y[ok], X[ok]).fit()
    check("drop: ols b", out["b"], m.params, 1e-9)
    check("drop: ols se", out["se"], m.bse, 1e-9)
    check("drop: rows used", out["used"], np.flatnonzero(ok) + 1, 0)
    check("drop: rows dropped", out["dropped"], (~ok).sum(), 0)
    check("drop: n", out["n"], ok.sum(), 0)
    okw = ok & ~np.isnan(w)
    check("drop: wls b", out["wb"], sm.WLS(y[okw], X[okw], weights=w[okw]).fit().params, 1e-9)
    check("drop: wls rows used", out["wused"], np.flatnonzero(okw) + 1, 0)
    okg = ok & ~np.isnan(g)
    mg = sm.OLS(y[okg], X[okg]).fit(cov_type="cluster", cov_kwds={"groups": g[okg].astype(int)})
    check("drop: ols se, cluster", out["cse"], mg.bse, 1e-8)
    oki = ~(np.isnan(y) | np.isnan(XX).any(1) | np.isnan(ZZ).any(1))
    bi, sei, _ = ivregress(y[oki], XX[oki], ZZ[oki], "classical", False)
    check("drop: iv b", out["ivb"], bi, 1e-8)
    check("drop: iv se", out["ivse"], sei, 1e-8)
    check("drop: iv rows used", out["ivused"], np.flatnonzero(oki) + 1, 0)

# ---- 5. Stata itself ---------------------------------------------------------------------
# tests/stata/est_check.do writes est_check_stata.txt when somebody runs it in Stata;
# est_check.cz prints the same lines from est.cz. Two files of Stata's numbers:
#   est_check_stata_float.txt  55 numbers of the owner's run of 2026-12-17, in which Stata held the data
#                              as float. est.cz is run here on the data rounded the same way.
#   est_check_stata.txt        all 101, in doubles, once the do-file as it is now has been run.
HERE = os.path.dirname(os.path.abspath(__file__))
STATA = os.path.join(HERE, "stata", "est_check_stata.txt")
# loaded by path: tests/run_refs.py reads the imports at the top level as libraries the script needs
_spec = importlib.util.spec_from_file_location("stata_compare", os.path.join(HERE, "stata", "compare.py"))
stata_compare = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(stata_compare)
mine = subprocess.run([COZY, os.path.join(HERE, "stata", "est_check.cz")], capture_output=True, text=True,
                      cwd=os.path.dirname(HERE), timeout=600)
cozy_file = os.path.join(TMP, "est_check_cozy.txt")
with open(cozy_file, "w") as fh:
    fh.write(mine.stdout)
lines = stata_compare.read(cozy_file)
if mine.returncode != 0 or len(lines) != 101:
    bad += 1
    print(f"  DISAGREE: tests/stata/est_check.cz printed {len(lines)} numbers, not 101: {mine.stderr[:300]}")
if os.path.exists(STATA):
    count, said = stata_compare.compare(stata_compare.read(STATA), lines)
    for line in said:
        bad += 1
        print("  DISAGREE: Stata:", line)
    if count < 101:
        bad += 1
        print(f"  DISAGREE: Stata's file has {count} numbers; est_check.do writes 101")
    print(f"  Stata's own numbers: {count} compared")
else:
    print("  Stata's own numbers, in doubles: NOT COMPARED (tests/stata/est_check_stata.txt is not in the "
          "repository; run tests/stata/est_check.do in Stata to make it)")

# the run in which Stata held the data as float: the same regressions on the data rounded to float
with open(os.path.join(HERE, "stata", "est_check.csv")) as fh:
    table = [line.strip().split(",") for line in fh if line.strip()]
with open(os.path.join(TMP, "est_check_float.csv"), "w") as fh:
    fh.write(",".join(table[0]) + "\n")
    for row in table[1:]:
        # a column of whole numbers is a byte or an int in Stata, and exact; the others are float
        fh.write(",".join(v if float(v) == int(float(v)) else repr(float(np.float32(float(v)))) for v in row) + "\n")
with open(os.path.join(HERE, "stata", "est_check.cz")) as fh:
    script = fh.read()
if script.count('"tests/stata/est_check.csv"') != 1:
    bad += 1
    print("  DISAGREE: tests/stata/est_check.cz no longer reads tests/stata/est_check.csv in one place")
float_script = os.path.join(TMP, "est_check_float.cz")
with open(float_script, "w") as fh:
    fh.write(script.replace('"tests/stata/est_check.csv"', '"' + os.path.join(TMP, "est_check_float.csv") + '"'))
mine = subprocess.run([COZY, float_script], capture_output=True, text=True, cwd=os.path.dirname(HERE), timeout=600)
float_file = os.path.join(TMP, "est_check_cozy_float.txt")
with open(float_file, "w") as fh:
    fh.write(mine.stdout)
lines = stata_compare.read(float_file)
theirs = stata_compare.read(os.path.join(HERE, "stata", "est_check_stata_float.txt"))
if len(theirs) != 55 or not any(k[0] == "iv_cluster_small" and k[1] == "se" for k in theirs):
    bad += 1
    print(f"  DISAGREE: tests/stata/est_check_stata_float.txt has {len(theirs)} numbers, not the 55 of the run")
for key, want in theirs.items():
    # 13 digits were printed; measured worst 1.0e-12
    check("Stata's own numbers, data as float", lines.get(key, np.nan), want, 1e-10)

for what in sorted(worst):
    print(f"  {what:<44} {made[what]:>4} checks, worst {worst[what]:.1e}")

floors = {"ols b": 60, "ols se, cluster": 60, "ols se, hac": 60, "wls se": 60, "iv b": 40, "iv first-stage F": 40,
          "iv Sargan J": 10, "mle b (probit)": 8, "mle se, robust (poisson)": 8, "mle se, opg (logit)": 8,
          "wald W": 30, "delta se": 30, "ols se, hac (newey's formula)": 60,
          "iv se, cluster, small": 40, "iv se, hac": 40, "iv se, hac, small": 40, "iv p, robust": 40,
          "iv p, cluster, small": 40, "iv se, hac (linearmodels)": 40, "iv sigma": 40,
          "Stata's own numbers, data as float": 55, "iv se, cluster, small (linearmodels)": 40,
          "drop: ols se": 30, "drop: rows used": 30, "drop: ols se, cluster": 30, "drop: iv se": 30, "drop: wls rows used": 30}
for what, floor in floors.items():
    if made.get(what, 0) < floor:
        bad += 1
        print(f"  DISAGREE: only {made.get(what, 0)} checks of '{what}' were made; {floor} were meant")
print("ref_est: " + ("all agree" if bad == 0 else f"{bad} DISAGREE"))
sys.exit(1 if bad else 0)
