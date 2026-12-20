#!/usr/bin/env python3
"""Generate or verify the worked-example tables in PACKAGES.md.

Every package function's table row carries a worked example and its actual
result, produced by executing the example against ./vmtest. Modes:
    python3 tools/gen_package_tables.py           # regenerate tables in place
    python3 tools/gen_package_tables.py --check   # verify tables match reality
--check re-executes every example and fails on drift, so the worked examples
hold the same machine-verified status as the manual transcripts.
"""
import json, re, subprocess, sys

PLACES_EX = "places.duluth_ga.lat"
SPECS = {
  "dist": ("load(\"packages/dist.cz\"); format(6); rng(7)", [
    ("norm.pdf/cdf/inv(x, mu, sigma)", "norm.cdf(1.96, 0, 1)"),
    ("norm.rand(n, mu, sigma)",        "mean(norm.rand(500, 10, 2)) > 9"),
    ("student.pdf/cdf/inv(x, v)",      "student.inv(0.975, 30)"),
    ("chi2.pdf/cdf/inv(x, k)",         "chi2.inv(0.95, 3)"),
    ("fdist.pdf/cdf/inv(x, d1, d2)",   "fdist.cdf(3.0, 4, 20)"),
    ("expo.pdf/cdf/inv(x, rate)",      "expo.inv(0.5, 2)"),
    ("unif.pdf/cdf/inv(x, a, b)",      "unif.cdf(3, 0, 10)"),
    ("gam.pdf/cdf/inv(x, a, b)",       "gam.cdf(1.5, 2, 3)"),
    ("invgam.pdf/cdf/inv(x, a, b)",    "invgam.inv(0.5, 3, 2)"),
    ("betadist.pdf/cdf/inv(x, a, b)",  "betadist.cdf(0.3, 2, 5)"),
    ("lognorm.pdf/cdf/inv(x, mu, sigma)", "lognorm.inv(0.9, 1, 2)"),
    ("D.logpdf(x, ...) for each continuous D", "norm.logpdf(0, 0, 1)"),
    ("binom.pmf/cdf/inv(k, n, p)",     "binom.cdf(3, 10, 0.5)"),
    ("poisson.pmf/cdf/inv(k, lam)",    "poisson.pmf(2, 3.5)"),
    ("geom.pmf/cdf/inv(k, p)",         "geom.cdf(2, 0.3)"),
    ("nbinom.pmf/cdf/inv(k, r, p)",    "nbinom.pmf(4, 3, 0.4)"),
    ("hyper.pmf/cdf/inv(k, N, K, n)",  "hyper.pmf(2, 50, 5, 10)"),
    ("dunif.pmf/cdf/inv(k, a, b)",     "dunif.inv(0.5, 1, 6)"),
    ("D.logpmf(k, ...) for each discrete D", "poisson.logpmf(2, 3.5)"),
    ("D.rand(m, ...) for every D",     "mean(binom.rand(500, 10, 0.3)) < 4"),
    ("mcmc.metropolis(logp, x0, n, opts)", "mcmc.metropolis(fn x -> norm.logpdf(x, 3, 2), 0, 500).chains"),
    ("mcmc.ess(X, chains)",            "mcmc.ess(randn(1000, 1)) > 800"),
    ("mcmc.rhat(X, chains)",           "abs(mcmc.rhat(randn(1000, 1)) - 1) < 0.01"),
    ("mcmc.summary(r)",                "size(mcmc.summary(mcmc.metropolis(fn x -> norm.logpdf(x, 3, 2), 0, 500)))"),
  ]),
  "poly": ("load(\"packages/poly.cz\"); format(6)", [
    ("polyval(c, x)",    "polyval([2, -3, 1], 4)"),
    ("roots(c)",         "sort(real(roots([1, -6, 11, -6])))\x27"),
    ("companion(c)",     "companion([1, 0, -4])"),
    ("polyfit(x, y, n)", "polyfit([1, 2, 3], [3, 7, 13], 2)"),
    ("polyder(c)",       "polyder([1, -6, 11, -6])"),
    ("polyint(c, k)",    "polyint([3, -12, 11], -6)"),
    ("conv(a, b)",       "conv([1, -1], [1, -2])"),
  ]),
  "finance": ("load(\"packages/finance.cz\"); format(6)", [
    ("pmt(n, i, pv, fv)",    "pmt(360, 0.005, 250000, 0)"),
    ("pv(n, i, pmt, fv)",    "pv(360, 0.005, -1498.88, 0)"),
    ("fv(n, i, pv, pmt)",    "fv(120, 0.004, 0, -200)"),
    ("nper(i, pv, pmt, fv)", "nper(0.005, 250000, -1498.88, 0)"),
    ("rate(n, pv, pmt, fv)", "rate(360, 250000, -1498.876313, 0)"),
    ("npv(r, cfs)",          "npv(0.10, [-1000, 300, 420, 680])"),
    ("irr(cfs)",             "irr([-1000, 300, 420, 680])"),
    ("bond_price(face, crate, y, n, freq)",    "bond_price(100, 0.08, 0.06, 10, 1)"),
    ("bond_ytm(price, face, crate, n, freq)",  "bond_ytm(114.7202, 100, 0.08, 10, 1)"),
    ("bond_duration(face, crate, y, n, freq)", "bond_duration(100, 0.08, 0.06, 10, 1)"),
    ("bond_mduration(face, crate, y, n, freq)","bond_mduration(100, 0.08, 0.06, 10, 1)"),
    ("bond_convexity(face, crate, y, n, freq)","bond_convexity(100, 0.08, 0.06, 10, 1)"),
    ("amort(principal, i, n)", "amort(1000, 0.01, 3).balance[3]"),
    ("dateadd(y, m, d, k)","dateadd(2024, 12, 31, 1)"),
    ("dow(y, m, d)",       "dow(2026, 7, 17)"),
    ("days(y1,m1,d1, y2,m2,d2)",    "days(2026, 1, 1, 2026, 7, 17)"),
    ("days360(y1,m1,d1, y2,m2,d2)", "days360(2024, 1, 31, 2024, 7, 31)"),
  ]),
  "astro": ("load(\"packages/astro.cz\"); format(6)", [
    ("sunrise(lat, lon, y, m, d, tz)", "hm(sunrise(38.8048, -77.0469, 2026, 7, 17, -4))"),
    ("sunset(lat, lon, y, m, d, tz)",  "hm(sunset(38.8048, -77.0469, 2026, 7, 17, -4))"),
    ("dawn_civil / dusk_civil(lat, lon, y, m, d, tz)", "hm(dawn_civil(38.8048, -77.0469, 2026, 7, 17, -4))"),
    ("dawn_nautical / dusk_nautical(lat, lon, y, m, d, tz)", "hm(dawn_nautical(38.8048, -77.0469, 2026, 7, 17, -4))"),
    ("dawn_astro / dusk_astro(lat, lon, y, m, d, tz)", "hm(dusk_astro(38.8048, -77.0469, 2026, 7, 17, -4))"),
    ("solar_noon(lon, y, m, d, tz)",   "hm(solar_noon(-77.0469, 2026, 7, 17, -4))"),
    ("day_length(lat, lon, y, m, d)",  "day_length(46.0569, 14.5058, 2026, 7, 17)"),
    ("sun_position(lat, lon, y, m, d, hour, tz)", "sun_position(38.8048, -77.0469, 2026, 7, 17, 13.2, -4).alt"),
    ("moon_age(y, m, d)",   "moon_age(2026, 7, 17)"),
    ("moon_illum(y, m, d)", "moon_illum(2026, 7, 17)"),
    ("hm(h)",               "hm(6.05)"),
    ("places",              PLACES_EX),
    ("drive_daylight(from, to, y, m, d, tz)", "drive_daylight(places.alexandria_va, places.duluth_ga, 2026, 7, 17, -4).window_hours"),
  ]),
  "rmt": ("load(\"packages/rmt.cz\"); format(6); rng(7)", [
    ("randsym(n)",   "let S = randsym(3); max(max(abs(S - S\x27))) == 0"),
    ("randspd(n)",   "let P = randspd(3); min(eig(P).values) >= 1"),
    ("wishart(n)",   "let W = wishart(3); min(eig(W).values) > 0"),
    ("randorth(n)",  "let Q = randorth(3); max(max(abs(Q\x27 * Q - eye(3)))) < 1e-12"),
    ("randperm(n)",  "sort(randperm(5)) == 1:5"),
    ("permmat(p)",   "permmat([2, 3, 1])"),
    ("randcorr(n)",  "let C = randcorr(3); max(abs(diag(C) - 1)) < 1e-12"),
    ("randstoch(n)", "let T = randstoch(4); max(abs(sum(T, 2) - 1)) < 1e-12"),
    ("goe(n)",       "let H = goe(150); max(abs(eig(H).values)) < 2.4"),
  ]),

  "phys": ("load(\"packages/phys.cz\"); format(6)", [
    ("phys.c",     "phys.c == 299792458"),
    ("phys.h",     "phys.h"),
    ("phys.hbar",  "abs(phys.hbar * 2 * pi - phys.h) < 1e-45"),
    ("phys.G",     "phys.G"),
    ("phys.k (thermal, in eV)", "phys.k * 300 / phys.eV"),
    ("phys.NA",    "phys.NA == 6.02214076e23"),
    ("phys.R",     "phys.R"),
    ("phys.qe",    "phys.qe"),
    ("phys.alpha", "1 / phys.alpha"),
    ("phys.sigma", "phys.sigma"),
    ("phys.ly / phys.au", "phys.ly / phys.au"),
  ]),
  "scatter": ("load(\"packages/scatter.cz\"); rng(1)", [
    ("jitter(x, a) stays within a/2", "max(abs(jitter(1:100, 0.1) - (1:100))) <= 0.05"),
    ("jitter preserves shape", "size(jitter(rand(3, 4), 0.2)) == [3, 4]"),
    ("mean displacement is small", "abs(mean(jitter(zeros(1, 2000), 0.2))) < 0.01"),
  ]),
  "symb": ("load(\"packages/symb.cz\")", [
    ("d/dx of x^3 at 2 is 12", "evalx(ddx(powc(X, 3)), 2) == 12"),
    ("chain rule through exp(2x)", "abs(evalx(ddx(subst(expx(X), mul(C(2), X))), 0) - 2) < 1e-12"),
    ("taylor of exp begins 1, 1, 1/2", "max(abs(taylor(expx(X), 2) - [1, 1, 0.5])) < 1e-9"),
    ("parse then evaluate", "abs(evalx(parse(\"2*pi\"), 0) - 2 * pi) < 1e-12"),
    ("deriv: string in, string out", "deriv(\"x^2\") == \"(2 * x)\""),
    ("dfun: derivative as a function", "abs(dfun(\"x^3\")(2) - 12) < 1e-12"),
    ("FTC: integral of dfun is the change", "abs(integral(dfun(\"x^3\"), 1, 2) - 7) < 1e-6"),
  ]),
  "dsge": ("load(\"packages/dsge.cz\"); format(6); let m = dsge.model(dsge.nk()); let s = dsge.solve(m)", [
    ("dsge.model(spec)",         "dsge.model(dsge.rbc()).n"),
    ("dsge.steady(m, over)",     "dsge.steady(m).pi"),
    ("dsge.bk(m, over)",         "dsge.bk(m).verdict"),
    ("dsge.solve(m, over)",      "size(dsge.solve(m).Q)"),
    ("dsge.irf(s, shock, T)",    "length(dsge.irf(s, \"ev\").x)"),
    ("dsge.simulate(s, T)",      "rng(1); length(dsge.simulate(s, 50).x)"),
    ("dsge.moments(s, K)",       "size(dsge.moments(s).corr)"),
    ("dsge.vardecomp(s)",        "round(sum(dsge.vardecomp(s)[1, :]))"),
    ("dsge.rbc(), dsge.nk()",    "dsge.nk().shocks"),
  ]),
  "nowcast": ("load(\"packages/nowcast.cz\"); format(3); let Y = readcsv(\"tests/data/app2_nowcast.csv\"); "
              "let d = nowcast.data(Y, {names = [\"ip\"; \"sales\"; \"jobs\"; \"hours\"; \"pmi\"; \"gdp\"], "
              "quarterly = [0; 0; 0; 0; 0; 1]}); let f = nowcast.fit(d, {agg = \"mean\"})", [
    ("nowcast.panel(t, opts)",    "nowcast.panel({date = [date(2024, 3, 31)], gdp = [1.0]}).names"),
    ("nowcast.data(Y, opts)",     "size(d.Y)"),
    ("nowcast.fit(d, opts)",      "size(f.params.Lam)"),
    ("nowcast.model(d, opts)",    "nowcast.model(d, {agg = \"mean\"}).iterations"),
    ("nowcast.nowcast(f, name, t)", "nowcast.nowcast(f, \"gdp\").value"),
    ("nowcast.update(f, Ynew)",   "size(nowcast.update(f, nowcast.extend(Y, 3)).state.yhat)"),
    ("nowcast.extend(Y, h)",      "size(nowcast.extend(Y, 3))"),
    ("nowcast.news(f, Ynew, name, t)", "let Y2 = Y; Y2[1, 120] = Y[1, 120] + 1; nowcast.news(f, Y2, \"gdp\").revisions[1]"),
    ("nowcast.path(f, name, freq)", "numel(nowcast.path(f, \"gdp\", \"quarterly\").value)"),
    ("nowcast.report(f)",         "f.status"),
    ("nowcast.bootstrap(f, opts)", "nowcast.bootstrap(f, {B = 3}).boot.B"),
    ("nowcast.transform(Y, codes, d)", "nowcast.transform([100, 104], [\"pct\"], [0])"),
  ]),
  "set": ("load(\"packages/set.cz\")", [
    ("ismember(x, s)",   "ismember([1, 5, 2], [2, 1])"),
    ("union(a, b)",      "union([3, 1], [1, 2])"),
    ("intersect(a, b)",  "intersect([\"x\", \"y\"], [\"y\", \"z\"])"),
    ("setdiff(a, b)",    "setdiff([3, 1, 3, 2], [2, 9])"),
  ]),
  "ode": ("load(\"packages/ode.cz\"); format(6)", [
    ("ode45(f, tspan, y0)",       "ode45(fn t, y -> -y, [0, 1, 2], 1).y'"),
    ("ode45(f, tspan, y0, opts)", "format(9); ode45(fn t, y -> -y, [0, 1, 2], 1, {rtol = 1e-10, atol = 1e-12}).y'"),
    ("ode23s(f, tspan, y0)",      "format(4); ode23s(fn t, y -> -1000 * (y - cos(t)), [0, 1, 2], 0).y'"),
    ("ode23s(f, tspan, y0, opts)", "format(4); ode23s(fn t, y -> -1000 * (y - cos(t)), [0, 1, 2], 0, {jac = fn t, y -> -1000}).y'"),
  ]),
  "table": ("load(\"packages/table.cz\"); let t = {c = [\"b\"; \"a\"; \"b\"], v = [1; 2; 3]}; let u = {c = [\"a\"; \"z\"], w = [10; 30]}", [
    ("nrows(t)",                 "nrows(t)"),
    ("rows(t, i)",               "rows(t, t.v > 1)"),
    ("select(t, names)",         "select(t, \"v\")"),
    ("rename(t, old, new)",      "rename(t, \"v\", \"value\")"),
    ("sortby(t, keys[, dir])",   "sortby(t, [\"c\", \"v\"], [\"asc\", \"desc\"])"),
    ("groupby(t, keys[, aggs])", "groupby(t, \"c\", {total = fn g -> sum(g.v)})"),
    ("join(a, b, keys[, how])",  "join(t, u, \"c\", \"left\")"),
    ("stack(a, b)",              "stack(t, {c = \"x\", v = 9})"),
  ]),
  "fred": ("load(\"packages/fred.cz\"); let o = {dir = \"tests/data/fred\"}", [
    ("fred.download(id, opts)", "fred.download(\"gdpc1\", o)"),
    ("fred.series(id, opts)",   "fred.series(\"ICSA\", o).freq"),
    ("fred.panel(ids, opts)",   "size(fred.panel([\"GDPC1\"; \"INDPRO\"], {dir = \"tests/data/fred\", start = date(2024, 1, 1)}).Y)"),
    ("fred.us",                 "numel(fred.us.ids)"),
    ("fred.pandemic",           "datestr(fred.pandemic[1])"),
  ]),
  "est": ("load(\"packages/est.cz\"); format(5); let y = [1; 2; 2; 4.5; 6; 8.2]; let X = [1, 1; 1, 2; 1, 3; 1, 5; 1, 7; 1, 8]; let z = [1; 2; 3; 4; 5; 6.5]", [
    ("ols(y, X)",              "ols(y, X).b'"),
    ("ols(y, X, opts)",        "ols(y, X, {cov = \"robust\"}).se'"),
    ("iv(y, X, Z[, opts])",    "iv(y, X, [ones(6, 1), z, z .^ 2]).b'"),
    ("mle(f, x0[, opts])",     "mle(fn th -> norm.logpdf(y, th[1], exp(th[2])), [0.0; 0.0]).b'"),
    ("wald(r, R[, q])",        "wald(ols(y, X), [0, 1], 1).p"),
    ("delta(r, g)",            "delta(ols(y, X), fn b -> b[1] / b[2]).se"),
  ]),
  "list": ("load(\"packages/list.cz\"); let L = list.of({m = \"a\", aic = 12}, {m = \"b\", aic = 7}, {m = \"c\", aic = 9})", [
    ("list.of(a, b, ...)",      "list.len(list.of(1, \"two\", [3, 3], sin))"),
    ("list.new()",              "list.len(list.new())"),
    ("list.from(A)",            "list.get(list.from([10, 20, 30]), 2)"),
    ("list.push(L, x)",         "list.len(list.push(L, {m = \"d\", aic = 8}))"),
    ("list.get(L, i)",          "list.get(L, 2)"),
    ("list.set(L, i, x)",       "list.get(list.set(L, 2, \"gone\"), 2)"),
    ("list.len(L)",             "list.len(L)"),
    ("list.cat(A, B)",          "list.len(list.cat(L, L))"),
    ("list.pick(L, idx)",       "list.get(list.pick(L, [3, 1]), 1).m"),
    ("list.map(f, L)",          "list.get(list.map(fn k -> {k = k, sq = k^2}, [1, 2, 3]), 3)"),
    ("list.filter(p, L)",       "list.len(list.filter(fn r -> r.aic < 10, L))"),
    ("list.fold(f, init, L)",   "list.fold(fn acc, r -> acc + r.aic, 0, L)"),
    ("list.sortby(key, L[, \"desc\"])", "list.get(list.sortby(fn r -> r.aic, L), 1).m"),
    ("list.array(L)",           "list.array(list.map(fn r -> r.aic, L))'"),
    ("list.is(x)",              "[list.is(L), list.is([1, 2])]"),
    ("list.view(L)",            "list.view(list.of(1, \"b\"))"),
  ]),
}

def esc(t): return t.replace("|", "\\|")

def run_examples(load, rows):
    prog = load + "\n" + "".join(ex + "\n\"@@S@@\"\n" for _, ex in rows)
    r = subprocess.run(["./vmtest"], input=prog, capture_output=True, text=True, timeout=60)
    parts = r.stdout.split("\"@@S@@\"")
    out = []
    for k, (sig, ex) in enumerate(rows):
        seg = parts[k].strip("\n").split("\n")[-1] if k < len(parts) and parts[k].strip("\n") else ""
        out.append((sig, ex, seg))
    return out

def render(rows):
    lines = ["| Function | Worked example | Result |", "|---|---|---|"]
    for sig, ex, res in rows:
        lines.append(f"| `{esc(sig)}` | `{esc(ex)}` | `{esc(res)}` |")
    return "\n".join(lines)

def main():
    check = "--check" in sys.argv
    s = open("PACKAGES.md").read()
    blocks = re.findall(r"\| Function \| Worked example \| Result \|\n\|---\|---\|---\|\n(?:\|[^\n]*\n)+", s)
    if len(blocks) != len(SPECS):
        raise SystemExit(f"gen_package_tables: expected {len(SPECS)} tables, found {len(blocks)}")
    changed = False
    for old, (name, (load, rows)) in zip(blocks, SPECS.items()):
        newt = render(run_examples(load, rows)) + "\n"
        empties = newt.count("| ``")
        if empties:
            raise SystemExit(f"gen_package_tables: {name} has {empties} empty result(s)")
        if old != newt:
            changed = True
            if check:
                print(f"package tables: DRIFT in {name}")
            else:
                s = s.replace(old, newt)
    if check:
        if changed: sys.exit(1)
        print(f"package tables: all worked examples verified against the interpreter")
    else:
        open("PACKAGES.md", "w").write(s)
        print("package tables: regenerated" if changed else "package tables: already current")

if __name__ == "__main__":
    main()

