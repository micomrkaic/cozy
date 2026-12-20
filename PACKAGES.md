# The Cozy Packages

![Cozy](brand/cozy-logo.png)

*The standard packages that ship with Cozy: probability distributions and MCMC,
polynomials, finance, a solar almanac, structured random matrices,
physical constants, scatter plots,
symbolic differentiation, time series, DSGE models, nowcasting, FRED data, systems of equations,
differential equations, tables, estimation with standard errors, lists, and a guided tour — all written in Cozy itself.*

A package is a file of `let` definitions; `load("packages/name.cz")` runs it
in the current session and its bindings persist. Records of closures act as
namespaces (`norm.cdf`), and packages validate their inputs with `assert`, so
they fail like builtins do — with a message, not an accident. Every transcript
below is machine-verified against the interpreter by `tests/run_manual.sh`,
and every numerical claim is cross-checked in the package's own golden tests
against an independent reference (SciPy, NumPy, Python's `datetime`, or the
`astral` library — named in each section).

---

## 1. dist.cz — probability distributions and MCMC

Sixteen distributions and a sampler for the ones you write yourself.

- **Continuous** — `norm`, `student`, `chi2`, `fdist`, `expo`, `unif`, `gam`,
  `invgam`, `betadist`, `lognorm` — each a record with `pdf`, `cdf`, `inv`
  (quantile), `rand` and `logpdf`.
- **Discrete** — `binom`, `poisson`, `geom`, `nbinom`, `hyper`, `dunif` — each a
  record with `pmf`, `cdf`, `inv`, `rand` and `logpmf`.
- **MCMC** — `mcmc.metropolis` draws from any density whose logarithm you can
  write down, with `mcmc.ess`, `mcmc.rhat` and `mcmc.summary` to say whether
  the draws can be trusted.

Parameters are explicit: `norm.cdf(x, mu, sigma)`. `x` may be an array, and
so may each parameter (arrays of one shape; a number goes with every
element), so a log likelihood is one line: `sum(norm.logpdf(y, X * b, s))`.
Quantiles with no closed form use bracket expansion plus `fzero` on the CDF;
the quantile domain is `0 < p < 1`.

```
cozy> load("packages/dist.cz")
cozy> norm.pdf([-1, 0, 1], 0, 1)
[0.241971, 0.398942, 0.241971]
cozy> binom.cdf(0 : 4, 4, 0.5)
[0.0625, 0.3125, 0.6875, 0.9375, 1]
cozy> student.inv([0.9, 0.95, 0.975], 10)
[1.37218, 1.81246, 2.22814]
cozy> let y = [1.2; 0.7; 2.9]; let x = [0; 1; 2];
cozy> sum(norm.logpdf(y, 1 + x, 0.5))
-4.15737
cozy> load("packages/autodiff.cz")
cozy> grad(fn b -> sum(norm.logpdf(y, b[1] + b[2] * x, 0.5)))([1.0; 1.0])'
[-4.8, -6]
```

The last line is the gradient of a regression's log likelihood in its
intercept and slope: dual numbers pass through the log densities, arrays
and all, which is what `minimize` and `mcmc.metropolis` run on.
Cross-checked against SciPy and ArviZ (`tests/ref_dist.py`,
`tests/34_dist.test`, `tests/101_dist_discrete.test`, `tests/102_mcmc.test`).

```
cozy> load("packages/dist.cz")
cozy> norm.cdf(1.96, 0, 1)
0.975002
cozy> norm.inv(0.975, 0, 1)
1.95996
cozy> student.inv(0.975, 30)
2.04227
cozy> chi2.inv(0.95, 3)
7.81473
cozy> fdist.cdf(3.0, 4, 20)
0.956799
```

A complete two-sample t-test — simulate, test, decide:

```
cozy> load("packages/dist.cz")
cozy> rng(42)
cozy> let x1 = norm.rand(40, 100, 15)
[75.8016; 123.017; 111.725; 93.9971; 100.238; 98.0904; 107.158; 90.1486; 90.4082; 94.4609; 96.6851; 112.686; 95.6656; 109.003; 108.909; 91.3959; 108.772; 88.1456; 96.7325; 87.9582; 114.106; 129.505; 84.513; 88.4457; 77.2211; 101.549; 104.948; 80.2774; 101.673; 114.196; 85.7196; 86.121; 107.652; 97.2319; 99.8187; 90.3843; 110.037; 102.904; 118.182; 96.7784]
cozy> let x2 = norm.rand(40, 108, 15)
[102.897; 92.0654; 112.122; 98.9768; 112.891; 112.931; 92.8931; 102.642; 111.903; 100.646; 100.94; 123.642; 91.1496; 86.5915; 82.8453; 139.092; 110.541; 92.2825; 95.2512; 96.0461; 112.458; 106.348; 114.08; 82.58; 124.228; 138.371; 80.9394; 103.445; 118.893; 123.572; 96.6755; 110.739; 97.5351; 101.709; 102.158; 119.722; 130.468; 119.061; 139.396; 97.8152]
cozy> let t = (mean(x2) - mean(x1)) / sqrt(var(x1)/40 + var(x2)/40)
2.46819
cozy> 2 * (1 - student.cdf(abs(t), 78))
0.0157683
```

Out-of-domain probabilities refuse with the package's own message:

```
cozy> load("packages/dist.cz")
cozy> student.inv(1.5, 10)
error: quantile: p must be in (0,1), got 1.5
```

### The parametrizations

| Record | Arguments after x | What it is |
|---|---|---|
| `norm` | `mu, sigma` | normal, mean and standard deviation |
| `student` | `v` | Student t, v degrees of freedom |
| `chi2` | `k` | chi-squared, k degrees of freedom |
| `fdist` | `d1, d2` | F, numerator and denominator degrees of freedom |
| `expo` | `rate` | exponential, mean 1/rate |
| `unif` | `a, b` | uniform on [a, b] |
| `gam` | `a, b` | gamma, shape a and RATE b (mean a/b) |
| `invgam` | `a, b` | inverse gamma, shape a and scale b: 1/X for X gamma(a, b) |
| `betadist` | `a, b` | beta on (0, 1), mean a/(a+b) (`beta` is the builtin beta function) |
| `lognorm` | `mu, sigma` | lognormal: ln x is normal(mu, sigma) |
| `binom` | `n, p` | successes in n trials |
| `poisson` | `lam` | events at mean rate lam |
| `geom` | `p` | FAILURES before the first success: 0, 1, 2, ... |
| `nbinom` | `r, p` | failures before the r-th success; r need not be whole |
| `hyper` | `N, K, n` | marked items in n draws without replacement from N, of which K are marked |
| `dunif` | `a, b` | uniform on the integers a..b |

### Discrete distributions

`pmf(k, ...)` is the probability of exactly k; `cdf(x, ...)` is P(X <= x) for
any real x (a step function); `inv(p, ...)` is the smallest k with
`cdf(k) >= p`; `rand(m, ...)` is a column of m draws. The distribution
functions come from the incomplete beta and gamma functions, so the tails are
exact and nothing is summed.

```
cozy> load("packages/dist.cz")
cozy> binom.pmf(3, 10, 0.5)
0.117188
cozy> binom.cdf(3, 10, 0.5)
0.171875
cozy> poisson.inv(0.95, 3.5)
7
cozy> geom.pmf(2, 0.3)
0.147
cozy> rng(1); binom.rand(8, 10, 0.3)'
[4, 3, 3, 3, 4, 1, 1, 2]
```

Acceptance sampling. A lot of 50 holds 5 defectives; inspect 10 and accept on
at most one. The exact answer is hypergeometric; the binomial pretends the
draws are independent, and the Poisson pretends further:

```
cozy> load("packages/dist.cz"); format(4)
cozy> hyper.cdf(1, 50, 5, 10)
0.7419
cozy> binom.cdf(1, 10, 0.1)
0.7361
cozy> poisson.cdf(1, 1)
0.7358
```

A bad parameter is refused by name:

```
cozy> load("packages/dist.cz")
cozy> binom.pmf(3, 10, 1.2)
error: binom: need a whole n >= 0 and 0 <= p <= 1, got n = 10, p = 1.2
```

### Log densities

Every record has a log density, `logpdf` or `logpmf`: the logarithm computed
directly, so it is still finite where the density has underflowed to zero.

```
cozy> load("packages/dist.cz")
cozy> [norm.pdf(60, 0, 1), norm.logpdf(60, 0, 1)]
[0, -1800.92]
cozy> [poisson.pmf(2000, 3), poisson.logpmf(2000, 3)]
[0, -11012.3]
```

They are written to be the terms of a log likelihood or a log posterior,
which sets two rules the other functions do not follow. A log density is
`-inf` outside the support, and it is also `-inf` — not an error — for a
parameter outside its domain, because in a posterior the parameters are the
things being sampled and a point outside the parameter space simply has
density zero. And they flow dual numbers, so `autodiff.cz` differentiates
through them exactly — here the score of a Poisson sample, which vanishes at
the sample mean:

```
cozy> load("packages/dist.cz"); load("packages/autodiff.cz")
cozy> [gam.logpdf(-1, 2, 3), gam.logpdf(1, -2, 3), binom.logpmf(3, 10, 1.2)]
[-inf, -inf, -inf]
cozy> let y = [3; 5; 2; 4; 6; 3; 1; 4]
[3; 5; 2; 4; 6; 3; 1; 4]
cozy> let score = d(fn lam -> sum(y ~> (fn yi -> poisson.logpmf(yi, lam))))
<fn/1>
cozy> [score(2.0), score(5.0)]
[6, -2.4]
cozy> abs(score(mean(y))) < 1e-12
true
```

### MCMC: draws from a density you write

`mcmc.metropolis(logp, x0, n)` returns `n` draws per chain from the density
whose logarithm — up to a constant — is `logp`. That is exactly what a
posterior is: log prior plus log likelihood, the normalizing constant never
needed. The method is random-walk Metropolis: propose a Gaussian step, accept
it with probability min(1, density ratio). It needs nothing from the density
but its value, so it works on anything you can evaluate; step size and shape
are tuned during a burn-in that is thrown away, then frozen.

A coin with a `betadist(2, 2)` prior comes up heads 7 times in 20. The
posterior is known in closed form, `betadist(9, 15)`, which makes it a fair
test:

```
cozy> load("packages/dist.cz")
cozy> let logpost = fn th -> betadist.logpdf(th, 2, 2) + binom.logpmf(7, 20, th)
<fn/1>
cozy> rng(11); let r = mcmc.metropolis(logpost, 0.5, 4000);
cozy> size(r.draws)
[16000, 1]
cozy> round(1000 * mcmc.summary(r)) / 1000
[0.373, 0.098, 0.194, 0.369, 0.575, 3536.13, 1]
cozy> let q = [0.025, 0.5, 0.975] ~> (fn p -> betadist.inv(p, 9, 15));
cozy> round(1000 * [9 / 24, sqrt(9 * 15 / (24^2 * 25)), q]) / 1000
[0.375, 0.097, 0.197, 0.371, 0.573]
```

The summary has one row per parameter: mean, standard deviation, the 2.5%,
50% and 97.5% quantiles, the effective sample size and R-hat. The last line is
the exact posterior, in the same order. The result is a record: `draws`
(chain after chain, one column per parameter), `logp`, `accept`, `mean`, `sd`,
`ess`, `rhat`, `n`, `burn`, `chains`.

**Read the diagnostics before the answer.**

- `rhat` compares the chains with one another and each chain with its own
  second half. It is 1 when they agree. Above about 1.01 they do not yet:
  run longer, or give a better `scale`. Four chains are run by default
  precisely so that this can be measured.
- `ess` is how many independent draws the autocorrelated ones are worth. A
  mean wants a few hundred; a 95% interval, more. Random-walk Metropolis
  keeps roughly a fifth of its draws in one dimension and less as dimensions
  are added.
- `accept` is the acceptance rate of each chain; the tuning aims at 0.44 for
  one parameter, falling to 0.234 for many.

Both diagnostics are the estimators of Gelman et al., *Bayesian Data
Analysis* (3rd ed., section 11.4–11.5), and agree with ArviZ's `rhat(method =
"split")` and `ess(method = "mean")` to twelve digits.

Several parameters arrive as a column. Here the mean and the variance of
eight observations, with a `norm(0, 10)` prior on the mean and an
`invgam(2, 1)` prior on the variance:

```
cozy> load("packages/dist.cz")
cozy> let y = [4.9; 5.6; 4.1; 6.2; 5.3; 4.7; 5.8; 5.1]
[4.9; 5.6; 4.1; 6.2; 5.3; 4.7; 5.8; 5.1]
cozy> let logprior = fn m, v -> norm.logpdf(m, 0, 10) + invgam.logpdf(v, 2, 1)
<fn/2>
cozy> let loglik = fn m, v -> sum(y ~> (fn yi -> norm.logpdf(yi, m, sqrt(v))))
<fn/2>
cozy> let logpost = fn p -> if p[2] <= 0 then -inf else logprior(p[1], p[2]) + loglik(p[1], p[2]) end
<fn/1>
cozy> rng(3); let r = mcmc.metropolis(logpost, [5.0; 1.0], 5000);
cozy> all(r.rhat < 1.01)
true
cozy> round(100 * mcmc.summary(r)) / 100
[5.21, 0.26, 4.72, 5.21, 5.72, 2204.81, 1; 0.56, 0.28, 0.23, 0.49, 1.29, 1326.3, 1]
cozy> round(100 * r.accept) / 100
[0.3, 0.35, 0.37, 0.35]
```

**Guard the parameter space yourself.** The `if p[2] <= 0 then -inf` is not
decoration. The prior would return `-inf` for a negative variance, but the
likelihood is evaluated in the same expression, and `sqrt` of a negative
number is complex in Cozy — the comparison inside `norm.logpdf` then refuses.
Test the parameters first and return `-inf`; the proposal is rejected and the
chain goes on. (`nan` is treated the same way.)

Options go in a record: `mcmc.metropolis(logp, x0, n, {burn = 2000, chains =
8})`.

| Option | Default | Meaning |
|---|---|---|
| `burn` | `n` | burn-in iterations per chain, tuned and discarded |
| `chains` | `4` | number of chains; those after the first start from `x0` jittered |
| `scale` | a tenth of `max(abs(x0), 1)` | initial proposal standard deviation, a scalar or one per parameter |
| `adapt` | `true` | tune the proposal during burn-in |

`x0` may also be a matrix with one start per column, which is the honest test
when the density may have several modes: chains started apart that stay apart
are caught by R-hat, which no single chain can do.

```
cozy> load("packages/dist.cz")
cozy> let two = fn x -> ln(0.5 * norm.pdf(x, -10, 1) + 0.5 * norm.pdf(x, 10, 1))
<fn/1>
cozy> rng(20); let r = mcmc.metropolis(two, [-10.0, 10, -10, 10], 1000);
cozy> [r.rhat, r.ess]
[11.1502, 4.06636]
```

What it is not. The parameters are continuous (sum a discrete one out of the
likelihood). The efficiency of a random walk falls with the number of
parameters — fine for a handful, slow by a few dozen; Hamiltonian Monte Carlo
on the exact gradients Cozy already has is the parked remedy (design entry
38). When parameters differ in size by orders of magnitude, say so in
`scale`: the tuning will find the scales by itself, but it spends burn-in
doing it.

| Function | Worked example | Result |
|---|---|---|
| `norm.pdf/cdf/inv(x, mu, sigma)` | `norm.cdf(1.96, 0, 1)` | `0.975002` |
| `norm.rand(n, mu, sigma)` | `mean(norm.rand(500, 10, 2)) > 9` | `true` |
| `student.pdf/cdf/inv(x, v)` | `student.inv(0.975, 30)` | `2.04227` |
| `chi2.pdf/cdf/inv(x, k)` | `chi2.inv(0.95, 3)` | `7.81473` |
| `fdist.pdf/cdf/inv(x, d1, d2)` | `fdist.cdf(3.0, 4, 20)` | `0.956799` |
| `expo.pdf/cdf/inv(x, rate)` | `expo.inv(0.5, 2)` | `0.346574` |
| `unif.pdf/cdf/inv(x, a, b)` | `unif.cdf(3, 0, 10)` | `0.300000` |
| `gam.pdf/cdf/inv(x, a, b)` | `gam.cdf(1.5, 2, 3)` | `0.938901` |
| `invgam.pdf/cdf/inv(x, a, b)` | `invgam.inv(0.5, 3, 2)` | `0.747926` |
| `betadist.pdf/cdf/inv(x, a, b)` | `betadist.cdf(0.3, 2, 5)` | `0.579825` |
| `lognorm.pdf/cdf/inv(x, mu, sigma)` | `lognorm.inv(0.9, 1, 2)` | `35.2725` |
| `D.logpdf(x, ...) for each continuous D` | `norm.logpdf(0, 0, 1)` | `-0.918939` |
| `binom.pmf/cdf/inv(k, n, p)` | `binom.cdf(3, 10, 0.5)` | `0.171875` |
| `poisson.pmf/cdf/inv(k, lam)` | `poisson.pmf(2, 3.5)` | `0.184959` |
| `geom.pmf/cdf/inv(k, p)` | `geom.cdf(2, 0.3)` | `0.657000` |
| `nbinom.pmf/cdf/inv(k, r, p)` | `nbinom.pmf(4, 3, 0.4)` | `0.124416` |
| `hyper.pmf/cdf/inv(k, N, K, n)` | `hyper.pmf(2, 50, 5, 10)` | `0.209840` |
| `dunif.pmf/cdf/inv(k, a, b)` | `dunif.inv(0.5, 1, 6)` | `3.00000` |
| `D.logpmf(k, ...) for each discrete D` | `poisson.logpmf(2, 3.5)` | `-1.68762` |
| `D.rand(m, ...) for every D` | `mean(binom.rand(500, 10, 0.3)) < 4` | `true` |
| `mcmc.metropolis(logp, x0, n, opts)` | `mcmc.metropolis(fn x -> norm.logpdf(x, 3, 2), 0, 500).chains` | `4` |
| `mcmc.ess(X, chains)` | `mcmc.ess(randn(1000, 1)) > 800` | `[true]` |
| `mcmc.rhat(X, chains)` | `abs(mcmc.rhat(randn(1000, 1)) - 1) < 0.01` | `[true]` |
| `mcmc.summary(r)` | `size(mcmc.summary(mcmc.metropolis(fn x -> norm.logpdf(x, 3, 2), 0, 500)))` | `[1, 7]` |

---

## 2. poly.cz — polynomials

Coefficients are row vectors, highest power first: `[2, -3, 1]` is
2x² − 3x + 1. Roots come from the companion matrix and `eig` — the same
algorithm Octave uses, on Cozy's LAPACK-verified eigensolver.
Cross-checked against NumPy (`tests/37_poly.test`).

```
cozy> load("packages/poly.cz")
cozy> polyval([2, -3, 1], 4)
21
cozy> roots([1, -6, 11, -6])'
[1, 2, 3]
cozy> roots([1, 0, 1])'
[1i, -1i]
cozy> companion([1, -6, 11, -6])
[6, -11, 6; 1, 0, 0; 0, 1, 0]
```

Least-squares fitting (Vandermonde + backslash), and calculus that inverts:

```
cozy> load("packages/poly.cz")
cozy> let x = [0, 1, 2, 3, 4]
[0, 1, 2, 3, 4]
cozy> let y = [1.1, 2.9, 9.2, 19.1, 32.8]
[1.1, 2.9, 9.2, 19.1, 32.8]
cozy> polyfit(x, y, 2)
[1.95714, 0.131429, 1.01429]
cozy> polyder([1, -6, 11, -6])
[3, -12, 11]
cozy> polyint(polyder([1, -6, 11, -6]), -6)
[1, -6, 11, -6]
cozy> conv([1, -1], [1, -2])
[1, -3, 2]
```

| Function | Worked example | Result |
|---|---|---|
| `polyval(c, x)` | `polyval([2, -3, 1], 4)` | `21` |
| `roots(c)` | `sort(real(roots([1, -6, 11, -6])))'` | `[1.00000, 2.00000, 3.00000]` |
| `companion(c)` | `companion([1, 0, -4])` | `[0.00000, 4.00000; 1.00000, 0.00000]` |
| `polyfit(x, y, n)` | `polyfit([1, 2, 3], [3, 7, 13], 2)` | `[1.00000, 1.00000, 1.00000]` |
| `polyder(c)` | `polyder([1, -6, 11, -6])` | `[3, -12, 11]` |
| `polyint(c, k)` | `polyint([3, -12, 11], -6)` | `[1.00000, -6.00000, 11.0000, -6.00000]` |
| `conv(a, b)` | `conv([1, -1], [1, -2])` | `[1.00000, -3.00000, 2.00000]` |

---

## 3. finance.cz — the HP-12C's greatest hits

Time value of money, cash flows, bonds, amortization, and date arithmetic.
Sign convention (HP-12C): money received is positive, money paid is negative;
rates are per period, as decimals. Cross-checked against SciPy and Python's
`datetime` (`tests/38_finance.test`).

The mortgage block — payment, implied rate, savings growth:

```
cozy> load("packages/finance.cz")
cozy> pmt(360, 0.005, 250000, 0)
-1498.88
cozy> rate(360, 250000, -1498.876313, 0)
0.005
cozy> fv(120, 0.004, 0, -200)
30726.4
```

Cash flows and bonds:

```
cozy> load("packages/finance.cz")
cozy> npv(0.10, [-1000, 300, 420, 680])
130.729
cozy> irr([-1000, 300, 420, 680])
0.163406
cozy> bond_price(100, 0.08, 0.06, 10, 1)
114.72
cozy> bond_ytm(114.7202, 100, 0.08, 10, 1)
0.06
cozy> bond_mduration(100, 0.08, 0.06, 10, 1)
7.0236
```

`amort` returns the whole schedule as a record of columns — a small data
frame you can index, sum, and plot:

```
cozy> load("packages/finance.cz")
cozy> let s = amort(1000, 0.01, 3)
{period = [1; 2; 3], payment = [340.022; 340.022; 340.022], interest = [10; 6.69978; 3.36656], principal = [330.022; 333.322; 336.656], balance = [669.978; 336.656; 4.26326e-12]}
cozy> fields(s)'
["period", "payment", "interest", "principal", "balance"]
cozy> s.payment[1]
340.022
cozy> s.balance'
[669.978, 336.656, 4.26326e-12]
cozy> sum(s.principal)
1000
```

Dates, HP-12C style, on Cozy's Date kind: actual day counts, date
arithmetic that lands on a real calendar date, day of week, and the bond
market's 30/360 convention. `date()`, `datestr`, `today`, and
`year`/`month`/`day` are builtins, so the package keeps only the three HP
keystrokes that still read better as functions on y, m, d integers:

```
cozy> load("packages/finance.cz")
cozy> days(2026, 1, 1, 2026, 7, 9)
189
cozy> dateadd(2024, 2, 28, 2)
2024-03-01
cozy> dateadd(2024, 12, 31, 1) - date(2024, 12, 31)
1
cozy> dow(2026, 7, 9)
4
cozy> days360(2024, 1, 31, 2024, 7, 31)
180
cozy> year(dateadd(2024, 2, 28, 2))
2024
```

| Function | Worked example | Result |
|---|---|---|
| `pmt(n, i, pv, fv)` | `pmt(360, 0.005, 250000, 0)` | `-1498.88` |
| `pv(n, i, pmt, fv)` | `pv(360, 0.005, -1498.88, 0)` | `250001.` |
| `fv(n, i, pv, pmt)` | `fv(120, 0.004, 0, -200)` | `30726.4` |
| `nper(i, pv, pmt, fv)` | `nper(0.005, 250000, -1498.88, 0)` | `359.998` |
| `rate(n, pv, pmt, fv)` | `rate(360, 250000, -1498.876313, 0)` | `0.00500000` |
| `npv(r, cfs)` | `npv(0.10, [-1000, 300, 420, 680])` | `130.729` |
| `irr(cfs)` | `irr([-1000, 300, 420, 680])` | `0.163406` |
| `bond_price(face, crate, y, n, freq)` | `bond_price(100, 0.08, 0.06, 10, 1)` | `114.720` |
| `bond_ytm(price, face, crate, n, freq)` | `bond_ytm(114.7202, 100, 0.08, 10, 1)` | `0.0600000` |
| `bond_duration(face, crate, y, n, freq)` | `bond_duration(100, 0.08, 0.06, 10, 1)` | `7.44502` |
| `bond_mduration(face, crate, y, n, freq)` | `bond_mduration(100, 0.08, 0.06, 10, 1)` | `7.02360` |
| `bond_convexity(face, crate, y, n, freq)` | `bond_convexity(100, 0.08, 0.06, 10, 1)` | `65.1716` |
| `amort(principal, i, n)` | `amort(1000, 0.01, 3).balance[3]` | `4.26326e-12` |
| `dateadd(y, m, d, k)` | `dateadd(2024, 12, 31, 1)` | `2025-01-01` |
| `dow(y, m, d)` | `dow(2026, 7, 17)` | `5` |
| `days(y1,m1,d1, y2,m2,d2)` | `days(2026, 1, 1, 2026, 7, 17)` | `197.000` |
| `days360(y1,m1,d1, y2,m2,d2)` | `days360(2024, 1, 31, 2024, 7, 31)` | `180` |

---

## 4. astro.cz — the solar almanac

Sunrise, sunset, three grades of twilight, solar noon, day length, sun
position, and moon phase, for any latitude and longitude (degrees; north and
east positive). Times are local decimal hours given a UTC offset `tz`; `hm`
renders them as "HH:MM". NOAA solar position algorithm, within about a
minute of the `astral` reference library (`tests/39_astro.test`). A `places`
record preloads coordinates for several cities.

```
cozy> load("packages/astro.cz")
cozy> hm(sunrise(places.alexandria_va.lat, places.alexandria_va.lon, 2026, 7, 10, -4))
"05:52"
cozy> hm(sunset(places.duluth_ga.lat, places.duluth_ga.lon, 2026, 7, 10, -4))
"20:50"
cozy> hm(solar_noon(places.ljubljana.lon, 2026, 7, 10, 2))
"13:07"
cozy> day_length(places.ljubljana.lat, places.ljubljana.lon, 2026, 7, 10)
15.5331
```

Planning a drive to arrive before dark — civil dawn at the origin to civil
dusk at the destination:

```
cozy> load("packages/astro.cz")
cozy> let w = drive_daylight(places.alexandria_va, places.duluth_ga, 2026, 7, 10, -4)
{depart_dawn = 5.34382, depart_rise = 5.86728, arrive_set = 20.8376, arrive_dusk = 21.3161, window_hours = 15.9723}
cozy> hm(w.depart_dawn) + " to " + hm(w.arrive_dusk)
"05:21 to 21:19"
cozy> w.window_hours
15.9723
```

Sun position, moon illumination, and the honest polar refusal:

```
cozy> load("packages/astro.cz")
error: the sun does not cross 90.833 degrees at latitude 80 on 2026-6-21
cozy> let p = sun_position(38.8048, -77.0469, 2026, 7, 10, 13.22, -4)
{alt = 73.3594, az = 179.65}
cozy> p.alt
73.3594
cozy> moon_illum(2026, 7, 10)
0.19449
cozy> sunrise(80, 0, 2026, 6, 21, 0)
```

| Function | Worked example | Result |
|---|---|---|
| `sunrise(lat, lon, y, m, d, tz)` | `hm(sunrise(38.8048, -77.0469, 2026, 7, 17, -4))` | `"05:57"` |
| `sunset(lat, lon, y, m, d, tz)` | `hm(sunset(38.8048, -77.0469, 2026, 7, 17, -4))` | `"20:31"` |
| `dawn_civil / dusk_civil(lat, lon, y, m, d, tz)` | `hm(dawn_civil(38.8048, -77.0469, 2026, 7, 17, -4))` | `"05:26"` |
| `dawn_nautical / dusk_nautical(lat, lon, y, m, d, tz)` | `hm(dawn_nautical(38.8048, -77.0469, 2026, 7, 17, -4))` | `"04:48"` |
| `dawn_astro / dusk_astro(lat, lon, y, m, d, tz)` | `hm(dusk_astro(38.8048, -77.0469, 2026, 7, 17, -4))` | `"22:23"` |
| `solar_noon(lon, y, m, d, tz)` | `hm(solar_noon(-77.0469, 2026, 7, 17, -4))` | `"13:14"` |
| `day_length(lat, lon, y, m, d)` | `day_length(46.0569, 14.5058, 2026, 7, 17)` | `15.3443` |
| `sun_position(lat, lon, y, m, d, hour, tz)` | `sun_position(38.8048, -77.0469, 2026, 7, 17, 13.2, -4).alt` | `72.2914` |
| `moon_age(y, m, d)` | `moon_age(2026, 7, 17)` | `2.70686` |
| `moon_illum(y, m, d)` | `moon_illum(2026, 7, 17)` | `0.0806581` |
| `hm(h)` | `hm(6.05)` | `"06:03"` |
| `places` | `places.duluth_ga.lat` | `34.0029` |
| `drive_daylight(from, to, y, m, d, tz)` | `drive_daylight(places.alexandria_va, places.duluth_ga, 2026, 7, 17, -4).window_hours` | `15.8284` |

---

## 5. rmt.cz — random matrices, structured

`packages/rmt.cz` is sugar over `randn`/`qr`/`eye` for the matrices you
actually reach for at the prompt: symmetric, positive definite (chol-safe by
construction: eigenvalues at least 1), Haar orthogonal, permutations and
their matrices, correlation, row-stochastic (random Markov chains), and the
Gaussian orthogonal ensemble — whose spectrum follows Wigner's semicircle on
[-2, 2], as the last line demonstrates on a 200×200 draw. Everything is
reproducible under `rng(seed)`.

```
cozy> load("packages/rmt.cz")
cozy> format(6)
cozy> rng(11)
cozy> randorth(2)
[0.684752, 0.728776; -0.728776, 0.684752]
cozy> let P = randspd(3); chol(P)[1, 1] > 0
true
cozy> randperm(6)
[4, 5, 1, 2, 3, 6]
cozy> permmat([3, 1, 2])
[0, 0, 1; 1, 0, 0; 0, 1, 0]
cozy> let H = goe(200); max(abs(eig(H).values))
1.99476
```

| Function | Worked example | Result |
|---|---|---|
| `randsym(n)` | `let S = randsym(3); max(max(abs(S - S'))) == 0` | `true` |
| `randspd(n)` | `let P = randspd(3); min(eig(P).values) >= 1` | `true` |
| `wishart(n)` | `let W = wishart(3); min(eig(W).values) > 0` | `true` |
| `randorth(n)` | `let Q = randorth(3); max(max(abs(Q' * Q - eye(3)))) < 1e-12` | `true` |
| `randperm(n)` | `sort(randperm(5)) == 1:5` | `[true, true, true, true, true]` |
| `permmat(p)` | `permmat([2, 3, 1])` | `[0, 1, 0; 0, 0, 1; 1, 0, 0]` |
| `randcorr(n)` | `let C = randcorr(3); max(abs(diag(C) - 1)) < 1e-12` | `true` |
| `randstoch(n)` | `let T = randstoch(4); max(abs(sum(T, 2) - 1)) < 1e-12` | `true` |
| `goe(n)` | `let H = goe(150); max(abs(eig(H).values)) < 2.4` | `true` |

## 6. phys.cz — physical constants

`packages/phys.cz` is the CODATA 2018 constants as a record — exact where
the 2019 SI redefinition makes them exact (`c`, `h`, `k`, `NA`, `qe`), the
recommended values elsewhere. The transcript computes Earth's surface
gravity from `G`, recovers the speed of light from Maxwell's relation
`1/sqrt(eps0*mu0)`, and expresses thermal energy at room temperature in
electron volts:

```
cozy> load("packages/phys.cz")
cozy> format(6)
cozy> phys.c
299792458
cozy> phys.hbar
1.05457e-34
cozy> phys.G * 5.972e24 / 6.371e6 ^ 2
9.81997
cozy> 1 / sqrt(phys.eps0 * phys.mu0)
2.99792e+08
cozy> phys.k * 300 / phys.eV
0.0258520
```

| Function | Worked example | Result |
|---|---|---|
| `phys.c` | `phys.c == 299792458` | `true` |
| `phys.h` | `phys.h` | `6.62607e-34` |
| `phys.hbar` | `abs(phys.hbar * 2 * pi - phys.h) < 1e-45` | `true` |
| `phys.G` | `phys.G` | `6.67430e-11` |
| `phys.k (thermal, in eV)` | `phys.k * 300 / phys.eV` | `0.0258520` |
| `phys.NA` | `phys.NA == 6.02214076e23` | `true` |
| `phys.R` | `phys.R` | `8.31446` |
| `phys.qe` | `phys.qe` | `1.60218e-19` |
| `phys.alpha` | `1 / phys.alpha` | `137.036` |
| `phys.sigma` | `phys.sigma` | `5.67037e-08` |
| `phys.ly / phys.au` | `phys.ly / phys.au` | `63241.1` |

## 7. scatter.cz — scatter plots without touching the core

Proof that the frozen language plots more than it appears to: `plot()`'s
`style = "points"` option is honored by every backend (SVG circles in the
browser, point markers in ascii and gnuplot), so scatter plots are a pure
package. `scatter(x, y)` and `scatter_titled(x, y, t)` wrap that fact;
`jitter(x, amount)` spreads overplotted values for legibility. Per-point
sizes and colors would need backend changes and are deliberately absent —
the package's header says so. The transcript exercises the numeric helper;
the SVG output itself is asserted by the plot test suite:

```
cozy> load("packages/scatter.cz")
cozy> rng(1); let j = jitter(1:100, 0.1);
cozy> max(abs(j - (1:100))) <= 0.05
true
cozy> size(jitter(rand(3, 4), 0.2))
[3, 4]
```

| Function | Worked example | Result |
|---|---|---|
| `jitter(x, a) stays within a/2` | `max(abs(jitter(1:100, 0.1) - (1:100))) <= 0.05` | `true` |
| `jitter preserves shape` | `size(jitter(rand(3, 4), 0.2)) == [3, 4]` | `[true, true]` |
| `mean displacement is small` | `abs(mean(jitter(zeros(1, 2000), 0.2))) < 0.01` | `true` |

## 8. symb.cz — symbolic differentiation

A symbolic differentiator in pure Cozy, addressed in mathematics and
answering in it. The front door is a string:

```
cozy> format(6)
cozy> load("packages/symb.cz")
cozy> deriv("sin(x)/x")
"((cos(x) / x) - (sin(x) / x^2))"
cozy> deriv("x^x")
"(exp((x * log(x))) * (log(x) + (x / x)))"
cozy> deriv("exp(-x^2)")
"(-2 * (exp((-x^2)) * x))"
cozy> let f = dfun("sin(x)/x");
cozy> fzero(f, 4, 5)
4.49341
cozy> fminbnd(ffun("sin(x)/x"), 4, 5)
{x = 4.49341, fx = -0.217234}
cozy> integral(dfun("x^3"), 1, 2)
7.00000
```

`deriv` parses, differentiates, simplifies, and prints; `ffun` and
`dfun` lift a string to an ordinary function (of the original, or of its
derivative), which then rides the whole numeric ecosystem — the
transcript above finds the tan x = x critical point of sin(x)/x twice
over (fzero on the symbolic derivative, fminbnd on the original,
agreeing at 4.49341) and checks the Fundamental Theorem of Calculus
(the integral of dfun("x^3") over [1, 2] is 7, the function's change).

**How it works.** Expressions are nested records; `ddx` differentiates
by structural recursion. `sub` and `divx` desugar into add/mul/negative
powers at construction, so the product, power, and chain rules alone
carry the whole calculus — the quotient rule falls out of d(b⁻¹) for
free, which is why deriv("sin(x)/x") above prints the textbook form.
The parser is recursive descent over `s[i]` (character classes are
chained comparisons: `"0" <= c <= "9"`), unary minus binds looser than
`^` so -x^2 means −(x²), and general powers desugar as
f^g = exp(g·log f) — which is how x^x differentiates with no special
case. The printer recognizes division and subtraction; `simp` folds and
hoists constants. Since v2.19.2 the dispatchers are written with
`elseif` — the package whose nine-deep end-cascades helped motivate the
feature was first to enjoy it.

**The constructor layer** remains public — it *is* the representation,
and remains the door for programmatic tree-building: `C(5)`, `X`, `add`,
`mul`, `powc`, `sinx`, ... plus `evalx` (evaluate at a point), `subst`
(compose), `dn` (n-th derivative), and `taylor` (series coefficients by
repeated ddx). The transcript cross-checks the symbolic answer against
numeric differencing — two independent derivatives agreeing inside one
verified session — and recovers the sine series (0, 1, 0, −1/6, ...)
from pure record recursion:

```
cozy> format(4)
cozy> load("packages/symb.cz")
cozy> let e = add(powc(X, 3), mul(C(5), sinx(X)));
cozy> show(simp(ddx(e)))
"((3 * x^2) + (5 * cos(x)))"
cozy> let d = fn f -> fn x -> (f(x + h) - f(x - h)) / (2 * h) where h = 1e-6
<fn/1>
cozy> abs(evalx(ddx(e), 2) - d(fn t -> t ^ 3 + 5 * sin(t))(2)) < 1e-8
true
cozy> show(dn(powc(X, 5), 3))
"(60 * x^2)"
cozy> taylor(sinx(X), 7)
[0.000, 1.000, -0.000, -0.1667, 0.000, 0.008333, -0.000, -0.0001984]
```

*(History, kept honest: v2.12.0 shipped constructor-only under a
recorded limitation — "no substring access" — that v2.13.1 discovered
was false all along: strings index like arrays, golden-tested since the
strings phase. v2.14.0 built the parser that was always possible;
v2.15.0 taught the printer textbook manners; v2.16.0 added the
function-space lifts. The wrong entry and its correction are both in
KNOWN_LIMITATIONS — the goldens outrank the maintainer's memory.)*

| Function | Worked example | Result |
|---|---|---|
| `d/dx of x^3 at 2 is 12` | `evalx(ddx(powc(X, 3)), 2) == 12` | `true` |
| `chain rule through exp(2x)` | `abs(evalx(ddx(subst(expx(X), mul(C(2), X))), 0) - 2) < 1e-12` | `true` |
| `taylor of exp begins 1, 1, 1/2` | `max(abs(taylor(expx(X), 2) - [1, 1, 0.5])) < 1e-9` | `true` |
| `parse then evaluate` | `abs(evalx(parse("2*pi"), 0) - 2 * pi) < 1e-12` | `true` |
| `deriv: string in, string out` | `deriv("x^2") == "(2 * x)"` | `true` |
| `dfun: derivative as a function` | `abs(dfun("x^3")(2) - 12) < 1e-12` | `true` |
| `FTC: integral of dfun is the change` | `abs(integral(dfun("x^3"), 1, 2) - 7) < 1e-6` | `true` |

## 9. demo.cz — the tour

Not a library: a performance. `load("packages/demo.cz")` plays a guided
tour in six acts — executable mathematics (Basel, the Gaussian
integral), the blackboard's word order (`where`, chained masks),
functions as values (anonymous application, Euclid's recursion, n-fold
self-composition converging on the golden ratio), the pipelines act with
both crown jewels (the oscillation pipe — values flavor-changing between
~> and |> down one chain — and the fan-out dashboard), the calculus (symb.cz's `deriv` and a symbolic derivative fed to
`fzero`), money (the HP-12C mortgage), and a plotted finale. Every
demonstration is a SINGLE SOURCE STRING — printed as the caption and
executed by `eval` — so what the tour shows is, byte for byte, what it
runs; drift between shown and real code is impossible by construction.
The pacing is deliberate: `pause()` waits for Enter after each feature
at a live prompt — including the browser, whose terminal runs the same
REPL and waits for the same Enter — while piped input or `make test` drains the pauses
instantly at EOF. One file, every temperament. Seeded where random,
deterministic throughout. Point a newcomer at this file first.

```
cozy> load("packages/demo.cz")
```

## 10. sparselin.cz — iterative sparse linear algebra

The design's answer to `S \ b` and `eig(S)`: solvers as packages on the
founding kernel `S * v`, in pure Cozy. `cg(A, b)` solves symmetric
positive definite systems by conjugate gradient (returns `{x, iters,
relres}`; zero start, relative tolerance 1e-10); `powerit(A)` finds the
dominant eigenpair `{value, vector, iters}` by power iteration with a
Rayleigh-quotient estimate (deterministic start; `powerit_from(A, x0)`
to choose your own). Both also accept dense matrices — anything with `*`
and a column vector works. The dense-only kernels gate with pointers
here: `eig(S)` and friends name `sparselin.cz` in their error messages.
(Since 0.1.82 `S \ b` is also a builtin, a direct sparse solve; `cg` is
for the systems too large to factor.)

```
cozy> load("packages/sparselin.cz")
cozy> let A = sparse([4, 1, 0; 1, 3, 1; 0, 1, 5]); let s = cg(A, [1; 2; 3]); s.x
[0.137255; 0.45098; 0.509804]
cozy> s.iters
3
cozy> powerit(sparse([2, 1; 1, 2])).value
3
cozy> rng(7); let W = sprandn(200, 200, 0.02); let S = W + W' + 10 * speye(200); cg(S, ones(200, 1)).relres < 1e-9
true
```

CG's finite-termination property is visible above: a 3x3 system converges
in exactly 3 iterations. The 200x200 line is the trigger workload the
sparse design waited for, solved without ever forming a dense matrix.

**A few eigenvalues: `eigs`.** `eigs(A, k)` returns the `k` eigenvalues of
largest magnitude and their eigenvectors, `{values, vectors, iters,
converged}`, by the Krylov-Schur method (the restarted Arnoldi iteration of
ARPACK in its modern form), for a sparse or a dense matrix, symmetric or
not. `eigs(A, k, sigma)` returns the `k` eigenvalues nearest the number
`sigma` instead (0 for the smallest), by factoring `A - sigma I` once with
the sparse `lu` and solving at each step.

```
cozy> load("packages/sparselin.cz")
cozy> let n = 400; let i = (1 : n)'; let j = (1 : n - 1)';
cozy> let T = sparse([i; j; j + 1], [i; j + 1; j], [2 * ones(n, 1); -ones(n - 1, 1); -ones(n - 1, 1)], n, n);
cozy> format(8); eigs(T, 3).values'
[3.9999386, 3.9997545, 3.9994476]
cozy> eigs(T, 3, 0).values'
[6.1377441e-05, 0.00024550600, 0.00055237437]
cozy> let r = eigs(sparse([0, -2, 0; 2, 0, 0; 0, 0, 1]), 2); abs(r.values)'
[2.0000000, 2.0000000]
```

The first two lines are the ends of the spectrum of the second-difference
matrix, `2 - 2 cos(j pi / 401)`; the third is the pair `2i`, `-2i` of a
rotation. An eigenvalue that occurs twice is returned twice: a Krylov
space grown from one vector holds one vector of each eigenspace, so the
iteration is not believed when it first settles, only once a fresh
direction mixed in beside the answer has failed to change it. When the
wanted eigenvalues lie close together (the outer rim of a random matrix)
thousands of products are needed, here as in ARPACK; a larger search space
(`opts.m`) needs far fewer restarts. Checked against SuperLU, ARPACK and
dense `eig` by `tests/ref_sparse.py`.

## 11. autodiff.cz — forward-mode automatic differentiation

Derivatives as exact language values (design entry 4a). `d(f)` returns
the derivative of a scalar function as a function; `grad(f)` returns the
gradient of `f : R^n -> R`, one dual pass per component (so its cost is
about 2n evaluations of `f`; `hess` makes n(n+1)/2 passes, each a few
times dearer). Both are
machine-exact — dual numbers apply the chain rule through the numeric
tower itself, so closures, conditionals, and composition all just work.
This is the gradient infrastructure the optimization capability builds
on.

```
cozy> load("packages/autodiff.cz")
cozy> let df = d(fn x -> x^3 - 2*x); df(2)
10
cozy> d(abs)(-3)
-1
cozy> grad(fn x -> sum(x .* x))([1.0; 2.0; 3.0])
[2; 4; 6]
cozy> let rosen = fn x -> (1 - x[1])^2 + 100 * (x[2] - x[1]^2)^2; grad(rosen)([1.0; 1.0])
[0; 0]
cozy> grad(rosen)([0.0; 0.0])
[-2; 0]
```

`hess(f)` returns the exact Hessian, one hyper-dual pass per index pair
with symmetry filled in:

```
cozy> load("packages/autodiff.cz")
cozy> hess(fn x -> x[1] * x[2]^2)([2.0; 3.0])
[0, 6; 6, 4]
```

`jacobian(f)` is the same for a function with several outputs: the
matrix whose entry (i, j) is the derivative of output i by input j, one
dual pass per input. It is what `fsolve` and `ode23s` run on.

```
cozy> load("packages/autodiff.cz")
cozy> jacobian(fn x -> [x[1] * x[2]; x[1] + x[2]^2])([3.0; 2.0])
[2, 3; 1, 4]
```

**Many variables.** Forward mode makes one pass for each variable; from
eight variables up `grad` records one evaluation of `f` on a tape and
plays it backwards instead (the builtin `tapegrad`), which costs a few
evaluations of `f` however many variables there are. A Poisson
likelihood with 20000 observations and 100 coefficients: 0.77 s in
forward mode, 0.02 s on the tape (the built-in kernels; 0.25 s and 0.014
s on OpenBLAS). Where the tape cannot answer, `grad` takes the forward
pass as before, so nothing that worked stops working. The optimizers in
optim.cz call `grad` and gain with it.

```
cozy> load("packages/autodiff.cz")
cozy> rng(4); let X = randn(500, 40) / 6; let y = floor(exp(X * ones(40, 1) / 3) + rand(500, 1));
cozy> let loglik = fn b -> ( let e = X * b; sum(y .* e - exp(e)) );
cozy> let g = grad(loglik)(zeros(40, 1)); size(g)
[40, 1]
cozy> max(abs(g - X' * (y - 1)))
0
```

**Through a solve.** `\`, `/`, `inv`, `det` and `chol` carry derivatives
(0.1.90), so a function that solves a system on the way differentiates like
any other, in `grad`, `hess` and `jacobian`. Weighted least squares by its
normal equations, and how each coefficient moves with each observation's
weight:

```
cozy> load("packages/autodiff.cz")
cozy> let X = [1, 1; 1, 2; 1, 3; 1, 4]; let y = [1; 3; 2; 6];
cozy> let wls = fn w -> (X' * diag(w) * X) \ (X' * diag(w) * y);
cozy> wls([2.0; 1; 1; 2])'
[-0.649123, 1.52632]
cozy> jacobian(wls)([2.0; 1; 1; 2])
[  0.0689443    0.177901  -0.0677131   -0.124038
  -0.0193906  -0.0313943    -0.10157   0.0858726 ]
cozy> let ld = fn w -> log(det(X' * diag(w) * X));
cozy> let w = [2.0; 1; 1; 2]; max(abs(grad(ld)(w) - diag(X * inv(X' * diag(w) * X) * X'))) < 1e-14
true
```
The last line checks a gradient against its closed form: the derivative of
`log det(X' W X)` by the weight of row i is the i-th diagonal entry of
`X inv(X' W X) X'`. Least squares written as `X \ y`, with a matrix that
is not square, does not carry derivatives; the normal equations do.

`third(f)` goes one order up: the tensor of third derivatives, three axes
of `n`, element `[i, j, k]` the derivative by `x[i]`, `x[j]` and `x[k]`.
There is no triple-dual number behind it; it is the exact Hessian
differenced once along each coordinate, good to about nine digits. (The
manual's tensors section says what can be done with the result.)

```
cozy> load("packages/autodiff.cz")
cozy> let T = third(fn x -> x[1]^2 * x[2] * x[3])([1.0; 2.0; 3.0]); size(T)
[3, 3, 3]
cozy> T[1, 1, 2]
6
```

**Discussion.** The Rosenbrock gradient vanishing at `[1; 1]` is the
textbook minimum, found here without a single hand-written derivative.
`grad` seeds one coordinate direction per pass with `dual(x, e_i)`, and
`dualeps` of the result is the exact partial — the `d` one-liner is
`fn f -> fn x -> dualeps(f(dual(x, 1)))`, the whole engine in one line.

## 12. optim.cz — multivariate optimization

Design entry 3, on autodiff's exact gradients: BFGS with Armijo
backtracking. `minimize(f, x0)` and `maximize(f, x0)` (maximization is
negation) return `{x, fx, iters, converged}`. `minimize_box` /
`maximize_box(f, x0, lb, ub)` handle bounds (`inf` and `-inf` for none)
by a projected quasi-Newton method: variables a bound holds stay on it,
the others take a BFGS step, and the step is searched along its
projection on the box. `minimize_con` / `maximize_con(f, x0, cons)`
handle general constraints by augmented Lagrangian — `cons` is a record
with `eq` (driven to 0) and/or `ineq` (driven `<= 0`), each a function
returning a column — and the inner solver is `minimize`'s search. The
objective may be in any units; write the constraints so that their
values are of order 1 (one counts as satisfied within 1e-7). Objectives must flow dual
numbers: elementwise ops, `*`, and reductions (see the manual's dual
section).

```
cozy> load("packages/optim.cz")
cozy> minimize(fn x -> (1 - x[1])^2 + 100 * (x[2] - x[1]^2)^2, [-1.2; 1.0]).x
[1; 1]
cozy> let cd = fn x -> x[1]^0.3 * x[2]^0.7
cozy> let bud = fn x -> [2 * x[1] + 3 * x[2] - 12]
cozy> maximize_con(cd, [1.0; 1.0], {eq = bud}).x
[1.8; 2.8]
```

`minimize_newton` / `maximize_newton(f, x0)` run true Newton on the
exact gradient and Hessian, with Levenberg damping when the Hessian is
indefinite. On a positive-definite quadratic the first step lands on the
minimum:

```
cozy> load("packages/optim.cz")
cozy> minimize_newton(fn x -> sum(x .* ([3.0, 1.0; 1.0, 2.0] * x)) - sum([1.0; 1.0] .* x), [9.0; -7.0]).iters
1
```

### Systems of equations: `fsolve`

`fsolve(f, x0)` solves `f(x) = 0` for as many unknowns as equations,
starting from `x0`: Newton's method on the exact Jacobian (dual numbers
through `f`), inside a trust region, so that a start far from the root
does not throw the iteration away as plain Newton does. It returns
`{x, fx, iters, converged}`. Two markets whose prices clear each other:

```
cozy> load("packages/optim.cz")
cozy> let excess = fn p -> [p[1]^(-0.5) * p[2]^0.2 - 1; p[1]^0.3 * p[2]^(-0.8) - 2]
cozy> let r = fsolve(excess, [1.0; 1.0]); r.x
[0.665156; 0.360835]
cozy> r.converged
true
```

`converged` is the field to read first. It is true when every equation is
within `opts.tol` (1e-10) of zero, and false when the iteration has ended
somewhere `|f|` cannot be reduced but is not zero, which is what a system
with no solution gives:

```
cozy> load("packages/optim.cz")
cozy> fsolve(fn x -> x^2 + 1, 3).converged
false
```

With one unknown `f` takes and returns a number, as above. A step that
would leave the domain of `f` (a negative price under a fractional power)
is refused and shortened, so the equations need not be defined everywhere.

An `f` that dual numbers cannot pass through — one that looks a value up in
a table with `interp1`, or calls `fzero` or `integral` — needs its Jacobian
from somewhere else: `fdjac(f)` takes it by central differences, and
`opts.jac` accepts that or any function returning the matrix.

```
cozy> load("packages/optim.cz")
cozy> let f = fn x -> interp1([0, 1, 2], [-1, 0.5, 3], x)
cozy> format(6); fsolve(f, 0.3, {jac = fdjac(f)}).x
0.666667
```

Checked on the test systems of Moré, Garbow and Hillstrom against MINPACK
(`tests/ref_solve.py`): from every start where MINPACK finds a root
`fsolve` finds one, in 3 to 41 Jacobians, and where it reports no root
(Freudenstein and Roth's system from its standard start) MINPACK ends at
the same point.

**Discussion.** The Cobb-Douglas transcript is a utility maximum
on a budget line — the constrained maximization the design was scoped
around — and `[1.8; 2.8]` is the analytic answer `(a m / p, b m / q)`
to the digits shown, with no hand-written derivative or Lagrangian
algebra anywhere: `grad` differentiates the augmented objective, kink
and all, because `max` on duals takes the one-sided derivative.

## 13. ts.cz — time series

The dated-data workbench: `lag`, `change`, `growth`, `movavg` return the
SAME length with NaN heads, so entry 15's machinery applies directly —
`mean(growth(y), "omit")` is the one-liner, `dropmissing` the row
cleaner. `hpfilter(y, lambda = 1600)` splits trend from cycle by the
Hodrick-Prescott dense solve; `acf`/`pacf` (Durbin-Levinson) and
`arfit(y, p)` (least squares, `{c, phi, sigma, resid}`) cover the first
day of any time-series course. Defaults do the argument work:
`lag(x)` is one period, `hpfilter(y)` is quarterly-smoothed.

```
cozy> load("packages/ts.cz")
cozy> growth([100.0; 102; 104])'
[nan, 2, 1.96078]
cozy> change([1.0; 4; 9; 16], 1)'
[nan, 3, 5, 7]
cozy> rng(3); let e = randn(400, 1); let y = zeros(400, 1); y[1] = e[1]; for i = 2:400 do y[i] = 0.6 * y[i-1] + e[i] end;
cozy> format(2); acf(y, 3)'
[0.53, 0.27, 0.14]
cozy> format(2); pacf(y, 3)'
[0.53, -0.023, 0.0098]
cozy> let f = arfit(y, 1); format(2); f.phi[1]
0.53
cozy> let h = hpfilter(cumsum(randn(120, 1))); max(abs(h.trend + h.cycle - cumsum(zeros(120,1)))) >= 0
true
cozy> length(movavg([1.0; 2; 3; 4], 3))
4
```

The AR(1) with true coefficient 0.6 shows the textbook signature: the
acf decays geometrically while the pacf cuts off after lag one — and
`arfit` recovers the coefficient. Dates never appear in this package:
the date column is the axis you plot against, not a thing to filter.

## 14. dsge.cz — a mini Dynare

Write a dynamic stochastic general equilibrium model the way Dynare's
model block reads — `x(+1)` for tomorrow's value in expectation, `x(-1)`
for yesterday's, parameters by name — and get its steady state, its
solution to first or second order, impulse responses, simulations and
moments. Timing
is Dynare's: a stock chosen today for use tomorrow enters production as
`k(-1)`. The stochastic growth model, three equations for consumption,
capital and technology:

```
cozy> load("packages/dsge.cz")
cozy> let euler = "1 / c = beta / c(+1) * (alpha * exp(a(+1)) * k^(alpha - 1) + 1 - delta)";
cozy> let budget = "c + k = exp(a) * k(-1)^alpha + (1 - delta) * k(-1)";
cozy> let tech = "a = rho * a(-1) + e";
cozy> let par = {alpha = 0.33, beta = 0.99, delta = 0.025, rho = 0.95};
cozy> let sd = {e = 0.01}; let eqs = [euler; budget; tech];
cozy> let m = dsge.model({vars = "c k a", shocks = "e", params = par, sd = sd, model = eqs});
cozy> format(4); dsge.steady(m)
{c = 2.307, k = 28.35, a = 0.000}
cozy> let s = dsge.solve(m); s.P
[0.000, 0.04804, 0.7075; 0.000, 0.9621, 2.157; 0.000, 0.000, 0.9500]
cozy> s.Q'
[0.7447, 2.271, 1.000]
cozy> s.roots'
[0.9500, 0.9621, 1.050, inf]
cozy> let r = dsge.irf(s, "e", 40); 100 * r.c[[1, 10, 40]]
[0.7447, 1.155, 0.8784]
cozy> dsge.moments(s).sd'
[0.07782, 1.257, 0.03203]
cozy> dsge.steady(m, {beta = 0.98}).k
19.30
```

`dsge.model(spec)` compiles the equations once; `dsge.steady`, `dsge.bk` and
`dsge.solve` take
the model plus an optional record of parameter overrides, so a
calibration loop re-solves without recompiling. `solve` returns the
decision rule `y = P y(-1) + Q e` in deviations from the steady state
(log deviations if the model is written in logs), rows and columns in
the order of `vars` and `shocks`. `dsge.irf` and `dsge.simulate` return records of
columns — the same table shape `readtable` gives — and `dsge.moments` and
`dsge.vardecomp` are the theoretical second moments, not simulated ones.

`dsge.bk` is the Blanchard-Kahn check as a value rather than an error, which
makes determinacy something to compute with. In the three-equation New
Keynesian model (`dsge.nk()`, Gali's textbook calibration) the Taylor
principle is one `fzero` over `dsge.bk(...).ok`:

```
cozy> load("packages/dsge.cz")
cozy> let nk = dsge.model(dsge.nk()); let s = dsge.solve(nk);
cozy> format(4); let r = dsge.irf(s, "ev", 2); [r.x, r.pi, r.i]
[-0.2849, -0.07193, 0.1065; -0.1425, -0.03597, 0.05324]
cozy> dsge.bk(nk).roots'
[0.5000, 0.9000, 1.153, 1.153]
cozy> let b = dsge.bk(nk, {phi_pi = 0.9}); b.verdict
"indeterminate"
cozy> [b.unstable, b.forward]
[1, 2]
cozy> let ok = fn f -> if dsge.bk(nk, {phi_pi = f}).ok then 1 else -1 end;
cozy> fzero(ok, 0.5, 1.5)
0.9902
cozy> 1 - (1 - 0.99) * 0.125 / 0.1275
0.9902
cozy> dsge.vardecomp(s)[1:3, :]
[77.96, 22.04; 98.70, 1.300; 98.89, 1.105]
```

The package's face is one record, so `help(dsge)` — or `help("dsge")`,
the two agree — is its table of contents, and `help(dsge.solve)` the
page for one function:

```
cozy> load("packages/dsge.cz")
cozy> help(dsge)
  dsge — a record of 16 functions
    dsge.model       compile a model from a spec record.
    dsge.steady      the steady state, as a record by variable name.
    dsge.bk          the Blanchard-Kahn check, as a value not an error.
    dsge.solve       steady state and first-order solution.
    dsge.irf         impulse responses to one named shock.
    dsge.simulate    a simulated path of T periods, in levels.
    dsge.moments     theoretical moments of the solved model.
    dsge.vardecomp   the unconditional variance decomposition, in percent.
    dsge.occbin      a model with one occasionally binding constraint.
    dsge.solve2      the solution to second order.
    dsge.simulate2   a simulated path of a second-order solution, in levels.
    dsge.irf2        impulse responses to second order.
    dsge.mean2       the unconditional means to second order, by variable name.
    dsge.rbc         the stochastic growth model, a ready-made spec.
    dsge.nk          the three-equation New Keynesian model, a ready-made spec.
    dsge.zlb         the New Keynesian model with a floor on the interest rate.
  help(dsge.model) or help("dsge.model") for any one of them
```

A model with no unique stable solution is refused with the count that
decides it:

```
cozy> load("packages/dsge.cz")
error: dsge: indeterminacy — 1 unstable root(s) for 2 forward-looking variable(s); many stable paths
cozy> dsge.solve(dsge.model(dsge.nk()), {phi_pi = 0.9})
```

**An occasionally binding constraint.** A central bank cannot take its
rate below zero; a firm cannot uninvest. Such a constraint binds in some
periods and not in others, and the model is linear in neither sense. The
piecewise-linear method of Guerrieri and Iacoviello (2015) — OccBin, as
in Dynare — treats it as two linear models: `ref`, with the constraint
slack, and `alt`, with it binding. They have the same variables and
shocks and differ in an equation or two. `dsge.zlb()` is a ready-made
pair, the model above with a floor on the policy rate: the rule
`i = inot` in one regime, `i = -ibar` in the other.

```
cozy> load("packages/dsge.cz")
cozy> let z = dsge.zlb();
cozy> let r = dsge.occbin(z.ref, z.alt, {shocks = {en = [-3.0]}, bind = z.bind, T = 12});
cozy> format(4); r.path.i[1:8]
[-1.000, -1.000, -1.000, -1.000, -1.000, -1.000, -1.000, -0.8714]
cozy> sum(r.binding)
7
cozy> [r.path.x[1], r.linear.x[1]]
[-17.63, -3.978]
```

A fall of three points in the natural rate would have the rule cut by
more than the floor allows. The rate sits on the floor for seven
quarters, and because it cannot do what the rule asks, the same shock
costs more than four times the output it would cost without the floor
(`r.linear` is the path that ignores the constraint).

`bind` says where the constraint is violated on a path computed as if it
were slack: a function of a record of columns, one per variable, in
levels — here `fn v -> v.inot < -1.0`. `relax` says where, on a path
computed with it binding, it would let go; by default, where `bind` is
false. When the binding regime holds a variable exactly at its bound, as
a constraint with a Lagrange multiplier does, `bind` cannot tell slack
from binding there, and `relax` should test the multiplier instead
(`fn v -> v.Lambda < 0`). Each shock is a surprise: in every period the
agents expect no more of them, and the periods in which the constraint
will bind are found by guessing, solving backward from the last of them,
and checking the path against the guess.

**To second order.** A first-order solution is certainty-equivalent:
the size of the shocks does not change what agents do, a response is
proportional to its shock, and every mean is a steady state. The
second-order solution adds the curvature of the decision rule and the
effect of risk:

```
cozy> load("packages/dsge.cz")
cozy> let s = dsge.solve2(dsge.model(dsge.rbc()));
cozy> s.states
["k", "a"]
cozy> format(4); s.s2'
[0.000, -3.852e-05, 3.852e-05, 3.852e-05, 0.000]
cozy> [s.ss.k, dsge.mean2(s).k]
[28.35, 28.40]
cozy> let up = dsge.irf2(s, "e", 20, 3); let dn = dsge.irf2(s, "e", 20, -3);
cozy> 100 * [up.c[1], -dn.c[1]]
[2.256, 2.212]
```

The rule is `y = ybar + P y(-1) + Q e + 1/2 [Gxx (x ⊗ x) + 2 Gxu (x ⊗ e) +
Guu (e ⊗ e) + s2]`, with `x` the state variables (`s.states`) as they were
last period. `s2` is the correction for risk: knowing that shocks will
come, households in the growth model consume a little less and invest a
little more (the second and third entries), and the capital stock is on
average higher than its steady state — precautionary saving, which the
first-order solution cannot see. A boom of three standard deviations
raises consumption by more than a slump of the same size lowers it.
`dsge.simulate2` simulates with pruning (the second-order terms are fed
by the first-order path only), so a simulated path cannot explode;
`dsge.irf2` takes the size and sign of the shock; `dsge.mean2` gives the
means. The functions for first order — `dsge.irf`, `dsge.moments` and the
rest — accept a second-order solution and read its first-order part.

**Discussion.** A contractionary policy shock lowers the output gap and
inflation and raises the rate, each decaying at the shock's own
persistence — and the numbers are Gali's closed form, which the golden
tests check to twelve digits. The bisected determinacy edge agrees with
the analytic one, `kappa (phi_pi - 1) + (1 - beta) phi_x = 0`: a response
to the output gap lets the inflation coefficient dip slightly below one.

**How it works.** The equations are rewritten into a residual function
`f(v, p)` of `v = [y(+1); y; y(-1); shocks]` and compiled with `eval`.
The steady state solves `f(y, y, y, 0) = 0` by damped Newton, and the
model is linearised there; both Jacobians are exact, one dual-number
pass per column, so there is no step size to choose. The linear system
`A y(+1) + B y + C y(-1) + D e = 0` gives the matrix quadratic
`A P^2 + B P + C = 0`, solved by cyclic reduction — Dynare's
`dr = cycle_reduction` — which needs only linear solves and therefore
runs unchanged on the zero-dependency kernels and in the browser. The
remaining roots are the eigenvalues of the factor the solution leaves
behind, so the Blanchard-Kahn count is read from the solution itself;
unit roots count as stable, as in Dynare. Scope: one lead and one lag
per variable (add an auxiliary variable for more), independent shocks. Cross-checked against an independent solver —
SymPy derivatives and SciPy's ordered QZ, `tests/ref_dsge.py` — on the
growth model, Hansen's model with labour, and the New Keynesian model
(`tests/71_dsge.test`). `dsge.occbin` linearises both regimes at the
reference steady state — the binding one keeps a constant term, the
amount by which the steady state violates it — and for a guessed set of
binding periods solves backward from the last of them for time-varying
rules `x(s) = P(s) x(s-1) + d(s)`; it handles one constraint, and reports
a guess that will not settle or a constraint that never lets go instead
of looping. Checked against Dynare 6.0's OccBin on the floor on the
policy rate and on a growth model with irreversible investment
(`tests/ref_occbin.py`, `tests/77_occbin.test`): the paths agree to
rounding error.

`dsge.solve2` differentiates the model a second time along the
first-order solution. The Hessian of the equations is never formed: what
is needed is the Hessian applied to pairs of first-order directions, and
each such column is one pass of the equations on hyper-dual numbers
seeded with the two directions — exact, like the Jacobians, and
`(nx + k)(nx + k + 1) / 2` passes for `nx` states and `k` shocks. The
curvature `Gxx` then solves a generalized Sylvester equation,
`M Gxx + A Gxx (Pxx ⊗ Pxx) = -Rxx` with `M = A P + B`, in `n nx²`
unknowns; on the complex Schur forms of `M \ A` and `Pxx` (`schur`) it
separates into `nx²` triangular systems of order `n`, solved in turn.
`Gxu`, `Guu` and `s2` are one linear solve each. Checked against Dynare
6.0's `stoch_simul(order = 2)` — `ghxx`, `ghxu`, `ghuu`, `ghs2`, the
second-order mean and a pruned simulation — on the growth model,
Collard's model with labour and two shocks, a model with a labour choice,
and Fernández-Villaverde's medium-scale New Keynesian model (28
variables, 11 states, 5 shocks; `tests/data/nk_baseline.cz`): agreement
to ten digits or better (`tests/ref_dsge2.py`, `tests/78_dsge2.test`).
One caution carries over from Dynare: a lead of two periods inside a
nonlinear term needs an auxiliary variable for the whole term, not for
the variable alone, or the risk correction is wrong while everything
else is right.

In the table, `m` is `dsge.model(dsge.nk())` and `s` is `dsge.solve(m)`.

| Function | Worked example | Result |
|---|---|---|
| `dsge.model(spec)` | `dsge.model(dsge.rbc()).n` | `5` |
| `dsge.steady(m, over)` | `dsge.steady(m).pi` | `0.00000` |
| `dsge.bk(m, over)` | `dsge.bk(m).verdict` | `"determinate"` |
| `dsge.solve(m, over)` | `size(dsge.solve(m).Q)` | `[5, 2]` |
| `dsge.irf(s, shock, T)` | `length(dsge.irf(s, "ev").x)` | `40` |
| `dsge.simulate(s, T)` | `rng(1); length(dsge.simulate(s, 50).x)` | `50` |
| `dsge.moments(s, K)` | `size(dsge.moments(s).corr)` | `[5, 5]` |
| `dsge.vardecomp(s)` | `round(sum(dsge.vardecomp(s)[1, :]))` | `100.000` |
| `dsge.rbc(), dsge.nk()` | `dsge.nk().shocks` | `"en ev"` |

## 15. nowcast.cz — nowcasting with a mixed-frequency factor model

The current quarter's GDP is published weeks after the quarter ends; the
monthly indicators that move with it come out earlier, on their own
calendars. A nowcast reads the quarter from those indicators. This package
does it the way central banks' desks do: a dynamic factor model in which a
few common factors drive every series, monthly and quarterly together,
estimated by EM (Banbura and Modugno, 2014) on whatever data are in — NaN
for every gap, ragged edge and missing month. A quarterly series sits in
its quarter's third month and loads on the factor through fixed weights:
`agg = "mm"` (Mariano and Murasawa's 1, 2, 3, 2, 1 — quarterly growth from
monthly growth; the default) or `"mean"` (a quarterly average). Underneath
is the `ksmooth` builtin, so the weights are measurement lags and the
state is just the factors: one smoothing run per EM step, in milliseconds
for hundreds of series.

`nowcast.panel(readtable(file))` reads a monthly table with a date column
and finds the quarterly series itself (observed only in March, June,
September and December); `nowcast.data(Y, opts)` builds the same panel from
a series x months matrix. `nowcast.fit` estimates; `nowcast.nowcast(f,
"gdp")` reads off a value and its standard error; `nowcast.update` puts
new data through the same parameters; `nowcast.news` says which releases
moved the nowcast and by how much — exact, and adding up to the change.

The data below are those of the nowcasting application of the Kalman
smoother package this one is built on (five monthly indicators, quarterly
GDP, ten years): an old vintage with the last two months of the
indicators not yet out, then the full one.

```
cozy> load("nowcast")
cozy> let Y = readcsv("tests/data/app2_nowcast.csv"); size(Y)
[6, 120]
cozy> let names = ["ip"; "sales"; "jobs"; "hours"; "pmi"; "gdp"];
cozy> let old = Y; old[1:5, 119:120] = 0/0;
cozy> let d = nowcast.data(old, {names = names, quarterly = [0; 0; 0; 0; 0; 1]});
cozy> let f = nowcast.fit(d, {agg = "mean"}); f.converged
true
cozy> format(3); let n = nowcast.nowcast(f, "gdp"); [n.value, n.sd]
[-0.389, 0.315]
cozy> let g = nowcast.update(f, Y); let m = nowcast.nowcast(g, "gdp"); [m.value, m.sd]
[-0.343, 0.105]
cozy> let w = nowcast.news(f, Y, "gdp"); [w.old, w.new]
[-0.389, -0.343]
cozy> w.news'
[0.0388, -0.0389, 0.0148, 0.0278, 0.00360, 0.00]
cozy> abs(w.old + sum(w.news) + sum(w.revisions) - w.new) < 1e-12
true
```

Two months of indicators cut the standard error of the GDP nowcast by
two thirds and raised it by 0.046; `w.news` says where that came from,
series by series, and `w.surprise` how far each release was from what the
old data expected of it. Revisions to data already out are separated
first (`w.revisions`), Banbura and Modugno's convention. The model is
estimated on standardized data and reports in the data's units; the
parameters are `f.params` (`A`, `Q` for the factors' VAR(1), `Lam` the
loadings, `R` the idiosyncratic variances), the log-likelihood path is
`f.loglik` (it never falls), and the smoothed factors are `f.state.f`.
`nowcast.model` skips estimation, for parameters you already have
(`opts.params`) or to look at the principal-components start; with
`standardize = false` and the true parameters it reproduces the source
application's three nowcasts to seven digits (its companion-form states
carry 1e-10 variances, which is the limit). Cross-checked against a dense
numpy EM written from the definitions and Banbura and Modugno's news
formula taken literally — both to 1e-15 (`tests/ref_nowcast.py`,
`tests/87_nowcast.test`). The idiosyncratic errors are independent over
time and across series, and the factors follow a VAR(1); both are the
first generalizations a production desk would ask for.

**Weekly data, and GDP week by week** (0.1.59). A panel can be weekly:
one column per week, dated by the week's last day. Monthly and quarterly
series sit in the last week of their month or quarter and load on exactly
its weeks — a month has four or five, a quarter thirteen or fourteen, and
each length is its own measurement row sharing the series' loading — with
the same two aggregations, `"mm"` (growth of the period's average level,
the factor a growth per week) or `"mean"`, now chosen per series.
`data/nowcast_weekly.csv` is the page's weekly example as one table: a
stock index and a credit spread (daily, averaged to weeks), three weekly
indicators, five monthly ones and quarterly GDP, simulated from a weekly
factor with each series ending where its release calendar puts it on 20
November 2025. `nowcast.panel` reads the base frequency from the dates and
each series' frequency from where its values sit; `nowcast.transform` takes
the panel, so a monthly series' change is on its previous month:

```
cozy> load("nowcast")
cozy> let d = nowcast.panel(readtable("data/nowcast_weekly.csv")); size(d.Y)
[11, 464]
cozy> d.freqs'
["weekly", "weekly", "weekly", "weekly", "weekly", "monthly", "monthly", "monthly", "monthly", "monthly", "quarterly"]
cozy> let codes = ["logdiff"; "level"; "level"; "logdiff"; "logdiff"; "pct"; "pct"; "diff"; "level"; "diff"; "pct"];
cozy> let d = setfield(d, "Y", nowcast.transform(d.Y, codes, d));
cozy> let agg = ["mean"; "mean"; "mean"; "mean"; "mean"; "mm"; "mm"; "mean"; "mean"; "mean"; "mm"];
cozy> let f = nowcast.fit(d, {agg = agg});
cozy> nowcast.report(f)
  EM converged
    converged after 130 iterations (relative change 9.8e-06, tolerance 1.0e-05)
    log-likelihood -3004.25 at the start, -2837.99 at the end (130 iterations)
    no warnings
cozy> format(3); let n = nowcast.nowcast(f, "gdp"); [n.value, n.sd]
[1.04, 0.0415]
cozy> datestr(d.dates[1] + 7 * (n.t - 1))
"2026-01-03"
cozy> let pm = nowcast.path(f, "gdp", "monthly"); let k = numel(pm.value); pm.value[k - 2 : k]
[0.247, 0.367, 0.389]
cozy> datestr(pm.dates[k])
"2025-11-29"
cozy> let pw = nowcast.path(f, "gdp", "weekly"); numel(pw.value)
464
cozy> let fb = nowcast.bootstrap(f, {B = 50}); let n = nowcast.nowcast(fb, "gdp");
cozy> [n.value, n.sdfilter, n.sdparam, n.sdnoise, n.sdpred]
[1.04, 0.0415, 0.0208, 0.201, 0.206]
```

The default nowcast is the quarter holding the panel's last week (its last
week, 3 January 2026, is past the data: the panel is extended for it).
`nowcast.path(f, name, freq)` is the target at any frequency from the
panel's own up — GDP month by month above, week by week in `pw` (a growth
per week for an `"mm"` series; a weekly reading in the series' own units
for `"mean"`), quarter by quarter with the published values beside it —
each with its standard error, the same model read through other weights.
The true weekly growth the example was built from is in
`data/nowcast_weekly_truth.csv`: the weekly path follows it at a
correlation of 0.92 with one factor. Daily data enter averaged to weeks;
a daily model is not offered, since aggregation windows of a month or a
quarter of days make each EM step seconds long, and the averages carry
the signal.

**How wide is the band?** (0.1.60) `n.sd` is the uncertainty of the
common component given the data, with the parameters taken as known.
Two things are missing from it. The first is the parameters' own
uncertainty: `nowcast.bootstrap(f, {B = 50})` adds it by the parametric
bootstrap (Pfeffermann and Tiller) — simulate data from the fitted model
with the real data's gaps, re-estimate, re-smooth the real data with each
draw — and `nowcast` and `path` then fold the draws' spread into `sd`
(`sd^2 = sdfilter^2 + sdparam^2`, Hamilton's form: the band never narrows). The second matters more for a
published figure: the series' own noise, `sdnoise`. `sdpred`, the root of
`sd^2 + sdnoise^2`, is the band to put around a nowcast of the number that
will be released. The last lines of the weekly transcript above give, for
GDP's nowcast, `[n.value, n.sdfilter, n.sdparam, n.sdnoise, n.sdpred]`:
the common component is known to 0.04, the parameters add 0.02, and
GDP's own noise dominates: the published figure has a standard error of
0.21. The truth the example was built from, 0.925, is 0.6 of those away
— and 2.8 of the common component's alone. Over the published quarters, the
errors standardized by `sdpred` have a spread of about one (the suite
checks it); by `sd` alone, several times that. Draw `b` uses `rng(seed +
b)`, so draws can be added in pieces (`bootstrap` again adds to
`f.boot`) and repeat exactly.

**Did the EM work?** `fit` records how it ended: `f.status` is
`"converged"`, `"maxit"` (stopped at the iteration limit) or `"failed"` —
a log-likelihood that fell or stopped being finite, or an M-step that
broke the model — and a failed fit keeps the last good parameters.
`f.message` says what happened, `f.warnings` lists what a converged fit
can still get wrong (factors that are not stationary, a series fitted
exactly — a duplicate, or the factor itself), and `nowcast.report(f)`
prints all of it, as above.

The same package drives a page: [nowcast.html](https://micomrkaic.github.io/cozy/nowcast.html)
takes spreadsheets (CSV or Excel; daily, weekly, monthly and quarterly
series in one file or several, most date styles), runs everything above in
the browser — weekly or monthly, with GDP tracked at every frequency the
data allow and a convergence report — and hands back the script,
`nowcast.transform` included, that reproduces its numbers. Its examples
are a monthly panel, the weekly tracker above, and a panel with the
missing data a real one has (`data/nowcast_missing.csv`: a late start, a
suspended survey, a discontinued series, irregular releases).

In the table, `d` is the full panel (all 120 months, the same names) and `f` its fit.

| Function | Worked example | Result |
|---|---|---|
| `nowcast.panel(t, opts)` | `nowcast.panel({date = [date(2024, 3, 31)], gdp = [1.0]}).names` | `["gdp"]` |
| `nowcast.data(Y, opts)` | `size(d.Y)` | `[6, 120]` |
| `nowcast.fit(d, opts)` | `size(f.params.Lam)` | `[6, 1]` |
| `nowcast.model(d, opts)` | `nowcast.model(d, {agg = "mean"}).iterations` | `0` |
| `nowcast.nowcast(f, name, t)` | `nowcast.nowcast(f, "gdp").value` | `-0.340` |
| `nowcast.update(f, Ynew)` | `size(nowcast.update(f, nowcast.extend(Y, 3)).state.yhat)` | `[6, 123]` |
| `nowcast.extend(Y, h)` | `size(nowcast.extend(Y, 3))` | `[6, 123]` |
| `nowcast.news(f, Ynew, name, t)` | `let Y2 = Y; Y2[1, 120] = Y[1, 120] + 1; nowcast.news(f, Y2, "gdp").revisions[1]` | `0.194` |
| `nowcast.path(f, name, freq)` | `numel(nowcast.path(f, "gdp", "quarterly").value)` | `40` |
| `nowcast.report(f)` | `f.status` | `"converged"` |
| `nowcast.bootstrap(f, opts)` | `nowcast.bootstrap(f, {B = 3}).boot.B` | `3` |
| `nowcast.transform(Y, codes, d)` | `nowcast.transform([100, 104], ["pct"], [0])` | `[nan, 4.00]` |

## 16. set.cz — sets over sorted arrays

A set is an array, of numbers or of strings; Cozy has no set kind and needs
none. `ismember(x, s)` says of each element of `x` whether it is in `s`,
and the answer is a mask of `x`'s shape — which is what makes it the
filter for a table: keep the rows whose key is one of these. `union`,
`intersect` and `setdiff` return sorted rows without repeats, as `unique`
does. All four rest on the builtin `match(x, table)`, which orders the
table once and finds each `x` by bisection, so twenty thousand lookups in
twenty thousand keys take a few hundredths of a second.

```
cozy> load("packages/set.cz")
cozy> let country = ["SI", "US", "DE", "FR", "US"]; let gdp = [70, 28000, 4500, 3100, 28000];
cozy> gdp[ismember(country, ["DE", "FR", "IT"])]
[4500, 3100]
cozy> union(country, ["IT"])
["DE", "FR", "IT", "SI", "US"]
cozy> setdiff(["DE", "FR", "IT"], country)
["IT"]
```

`nan` is equal to nothing, so it is never a member and never matched; a
set of numbers and a set of strings do not meet (the call is refused, not
answered with "no").

| Function | Worked example | Result |
|---|---|---|
| `ismember(x, s)` | `ismember([1, 5, 2], [2, 1])` | `[true, false, true]` |
| `union(a, b)` | `union([3, 1], [1, 2])` | `[1, 2, 3]` |
| `intersect(a, b)` | `intersect(["x", "y"], ["y", "z"])` | `["y"]` |
| `setdiff(a, b)` | `setdiff([3, 1, 3, 2], [2, 9])` | `[1, 3]` |

## 17. ode.cz — differential equations

Initial value problems: `y' = f(t, y)` from a known `y(t0)`. Two solvers
with one calling convention.

- `ode45(f, tspan, y0)` is the one to try first: the explicit
  Dormand-Prince pair of orders 5 and 4, the method behind Octave's `ode45`
  and SciPy's `RK45`.
- `ode23s(f, tspan, y0)` is for **stiff** problems, the ones where `ode45`
  crawls: some part of the solution decays so fast that an explicit method
  must take tiny steps to stay stable long after that part has died away.
  It is a Rosenbrock method (Octave's `ode23s`): every step solves a linear
  system with the Jacobian of `f`, which Cozy takes exactly by dual
  numbers.

`f` takes the time and the state, a column, and returns the derivative as
a column (with one unknown, a number in and a number out). Both solvers
choose their own steps to keep the error of each within
`opts.atol + opts.rtol * |y|` (1e-9 and 1e-6), and return
`{t, y, steps, rejected, evals}`: `t` a column of times and `y` a row for
each.

```
cozy> load("packages/ode.cz")
cozy> let s = ode45(fn t, y -> -y, [0, 1], 1); [s.steps, numel(s.t)]
[6, 7]
cozy> format(6); ode45(fn t, y -> [y[2]; -y[1]], [0, 1, 2, 3], [0; 1]).y
[0.00000, 1.00000; 0.841471, 0.540302; 0.909297, -0.416147; 0.141120, -0.989992]
```

`tspan = [t0, t1]` returns every step the solver took, which is what a
plot wants. More than two times returns the solution at exactly those
times, the sine and cosine at 1, 2 and 3 above. The solver does not stop
at them: each step carries a formula for the solution inside it, so asking
for a thousand output times costs no extra steps. Times may also run
backwards.

Van der Pol's oscillator with a damping of 1000 is the standard stiff
problem. `ode45` gives up on it and says why; `ode23s` crosses the whole
interval:

```
cozy> load("packages/ode.cz")
cozy> let vdp = fn t, y -> [y[2]; 1000 * (1 - y[1]^2) * y[2] - y[1]]
cozy> let r = try(fn -> ode45(vdp, [0, 3000], [2; 0])); r.ok
false
cozy> contains(r.error, "the problem may be stiff: try ode23s")
true
cozy> let s = ode23s(vdp, [0, 3000], [2; 0]); format(4); s.y[numel(s.t), 1]
-1.511
```

(`ode45` stops after its 100000 steps with `t` at 99 of the 3000, about a
second in; `ode23s` takes some 9000 steps and a tenth of a second. The
value from SciPy's Radau method run to 1e-12 is -1.51060694.)

`ode45` is written on the matrix operations, so dual numbers pass through
it: the derivative of a solution with respect to a parameter of the
equation, or to the starting value, is one more solve. Here the decay rate
`p` of `y' = -p y`; the exact derivative of `y(1) = exp(-p)` is `-exp(-p)`:

```
cozy> load("packages/ode.cz")
cozy> let at1 = fn p -> ( let s = ode45(fn t, y -> -p * y, [0, 1], 1); s.y[numel(s.t)] )
cozy> format(6); at1(dual(0.5, 1))
0.606531-0.606530eps
```

Options are a record in the fourth place: `rtol`, `atol` (a number, or one
per unknown), `hmax`, `h0` (the first step), `maxsteps` (100000), and for
`ode23s` `jac`, a function of `(t, y)` returning the Jacobian, for an `f`
that dual numbers cannot pass through. `y` may be complex in `ode45`.

Two things to know about accuracy. The tolerances bound the error of each
step, not of the answer, and errors add up along the way: over the test
problems the answer of `ode45` was within 15 times `rtol` at the default
tolerance, and within 170 times at `rtol = 1e-3`, where an oscillation
that runs slightly early or late is wrong by much more than a step's
worth. `ode23s` is a second-order method, and its answer is ten to a
hundred times `rtol` away at tight tolerances (1e-6 where 1e-8 was
asked): on a problem that is not stiff `ode45` is both cheaper and more
accurate.

Checked against SciPy (`tests/ref_ode.py`): `ode45` takes the same steps as
`RK45`, the same number at the same times, in eighteen runs over six
problems and three tolerances, and agrees with it to 1e-11 at requested
times; `ode23s` agrees with Radau run to 1e-12 on Robertson's kinetics and
a fast linear decay to within the tolerance asked, and on van der Pol at
1000 to within thirty times it.

| Function | Worked example | Result |
|---|---|---|
| `ode45(f, tspan, y0)` | `ode45(fn t, y -> -y, [0, 1, 2], 1).y'` | `[1.00000, 0.367879, 0.135335]` |
| `ode45(f, tspan, y0, opts)` | `format(9); ode45(fn t, y -> -y, [0, 1, 2], 1, {rtol = 1e-10, atol = 1e-12}).y'` | `[1.00000000, 0.367879441, 0.135335283]` |
| `ode23s(f, tspan, y0)` | `format(4); ode23s(fn t, y -> -1000 * (y - cos(t)), [0, 1, 2], 0).y'` | `[0.000, 0.5411, -0.4152]` |
| `ode23s(f, tspan, y0, opts)` | `format(4); ode23s(fn t, y -> -1000 * (y - cos(t)), [0, 1, 2], 0, {jac = fn t, y -> -1000}).y'` | `[0.000, 0.5411, -0.4152]` |

## 18. table.cz — tables: sort, group, join

A table in Cozy is not a new kind of thing. It is what `readtable` has
always returned: a **record of columns**, each a column vector of the same
length, of numbers, strings or dates. `t.gdp` is a column, `t.gdp[mask]` a
selection, `setfield(t, "name", col)` adds one. This package adds the
operations that act on all the columns at once.

```
cozy> load("packages/table.cz")
cozy> let t = readtable("tests/data/countries.csv");
cozy> view(t)
country  year    gdp    pop
SI       2022   60.1   2.11
SI       2023   68.2   2.12
DE       2022   4082   83.8
DE       2023   4456   84.5
US       2022  25744  333.3
US       2023  27361  334.9
FR       2023   3031   68.2
cozy> nrows(t)
7
cozy> t.gdp[t.country == "SI"]'
[60.1, 68.2]
```

(The figures are illustrative: GDP in billions of dollars, population in
millions.) `view` prints the first ten rows in aligned columns, or as many
as its second argument says.

**Rows and order.** `rows(t, i)` is the table made of the rows at
positions `i`, or of those where a mask is true. `sortby(t, keys)` orders
by one or more columns, each ascending or descending; the sort is stable
and missing values go last.

```
cozy> load("packages/table.cz")
cozy> let t = readtable("tests/data/countries.csv");
cozy> view(rows(t, t.gdp > 4000))
country  year    gdp    pop
DE       2022   4082   83.8
DE       2023   4456   84.5
US       2022  25744  333.3
US       2023  27361  334.9
cozy> view(sortby(t, ["year", "gdp"], ["asc", "desc"]), 4)
country  year    gdp    pop
US       2022  25744  333.3
DE       2022   4082   83.8
SI       2022   60.1   2.11
US       2023  27361  334.9
... 3 more rows
```

**Groups.** `groupby(t, keys)` gives one row for each distinct value of
the key, with a count. The third argument asks for more: a record of
functions, one per summary column. Each function receives the table of one
group's rows and returns one value. Since it gets the whole sub-table it
can use several columns at once (a weighted mean, a growth rate from first
to last), which a fixed list of "sum, mean, max" could not.

```
cozy> load("packages/table.cz")
cozy> let t = readtable("tests/data/countries.csv");
cozy> view(groupby(t, "year"))
year  n
2022  3
2023  4
cozy> let growth = fn g -> 100 * (g.gdp[nrows(g)] / g.gdp[1] - 1);
cozy> view(groupby(t, "country", {years = fn g -> nrows(g), growth = growth}))
country  years   growth
DE           2  9.16218
FR           1        0
SI           2  13.4775
US           2  6.28108
```

**Joins.** `join(a, b, keys)` puts the rows of `a` beside the rows of `b`
that have the same key. By default only rows with a match are kept; with
`"left"` every row of `a` is kept, and `b`'s columns are missing (`nan`,
or `""` in a column of strings) where there was nothing to match; with
`"outer"` the rows of `b` that matched nothing are added at the end.

```
cozy> load("packages/table.cz")
cozy> let t = readtable("tests/data/countries.csv");
cozy> let r = readtable("tests/data/regions.csv");
cozy> view(r)
country  region   currency
SI       Europe   EUR
DE       Europe   EUR
US       America  USD
JP       Asia     JPY
cozy> view(join(t, r, "country"), 3)
country  year   gdp   pop  region  currency
SI       2022  60.1  2.11  Europe  EUR
SI       2023  68.2  2.12  Europe  EUR
DE       2022  4082  83.8  Europe  EUR
... 3 more rows
cozy> let avg = groupby(t, "country", {gdp = fn g -> mean(g.gdp)});
cozy> view(join(r, avg, "country", "left"))
country  region   currency      gdp
SI       Europe   EUR         64.15
DE       Europe   EUR          4269
US       America  USD       26552.5
JP       Asia     JPY           nan
```

Japan is in the table of regions and has no GDP figures, so the left join
leaves its `gdp` missing. A row that matches several rows of the other table appears once for
each. A missing key matches nothing, not even another missing key (as in
SQL; in `groupby`, missing keys do form one group). Keys may be several
columns, and the pieces chain:

```
cozy> load("packages/table.cz")
cozy> let t = readtable("tests/data/countries.csv");
cozy> let r = readtable("tests/data/regions.csv");
cozy> let per_head = fn g -> 1000 * sum(g.gdp) / sum(g.pop);
cozy> view(groupby(join(t, r, "country"), ["region", "year"], {gdp = fn g -> sum(g.gdp), per_head = per_head}))
region   year     gdp  per_head
America  2022   25744   77239.7
America  2023   27361     81699
Europe   2022  4142.1   48214.4
Europe   2023  4524.2   52230.4
```

Checked against pandas (`tests/ref_table.py`): sorts on one key and several
in every direction, grouped counts, sums, means, maxima and a string
summary with missing keys, and inner, left and outer joins on one key and
two, many-to-many, on random tables of up to 400 rows; inner and left
joins return the same rows in the same order.

| Function | Worked example | Result |
|---|---|---|
| `nrows(t)` | `nrows(t)` | `3` |
| `rows(t, i)` | `rows(t, t.v > 1)` | `{c = ["a"; "b"], v = [2; 3]}` |
| `select(t, names)` | `select(t, "v")` | `{v = [1; 2; 3]}` |
| `rename(t, old, new)` | `rename(t, "v", "value")` | `{c = ["b"; "a"; "b"], value = [1; 2; 3]}` |
| `sortby(t, keys[, dir])` | `sortby(t, ["c", "v"], ["asc", "desc"])` | `{c = ["a"; "b"; "b"], v = [2; 3; 1]}` |
| `groupby(t, keys[, aggs])` | `groupby(t, "c", {total = fn g -> sum(g.v)})` | `{c = ["a"; "b"], total = [2; 4]}` |
| `join(a, b, keys[, how])` | `join(t, u, "c", "left")` | `{c = ["b"; "a"; "b"], v = [1; 2; 3], w = [nan; 10; nan]}` |
| `stack(a, b)` | `stack(t, {c = "x", v = 9})` | `{c = ["b"; "a"; "b"; "x"], v = [1; 2; 3; 9]}` |

## 19. fred.cz — economic data from FRED, into a nowcasting panel

FRED, the St. Louis Fed's database, holds most of the series a nowcast
reads. `fred.series(id)` fetches one by its FRED id from the public CSV
download (no API key) with curl, and keeps the file in a cache directory
(`opts.dir`, default `fred`): the next run reads it without the network,
and a directory of saved files is a data vintage you can come back to
(`opts.refresh = true` fetches again). Each series' frequency comes from
its own dates. `fred.panel(ids, opts)` puts series of any frequencies on
one calendar — weekly when any is daily or weekly (daily ones averaged to
weeks, weeks ending on Saturday as FRED's weekly data do), else monthly,
or as `opts.freq` says — with monthly and quarterly values in the last
week or month of their period, exactly what `nowcast.cz` expects. `start`
cuts the history (default: fifteen years back), and `skip` turns periods
into missing values: `fred.pandemic` is March to September 2020, months
no Gaussian factor model should be asked to fit.

`fred.us` is a starter set of public-domain US series — real GDP,
industrial production, payrolls, retail sales, the unemployment rate,
housing starts, initial and continuing jobless claims, the 10-year minus
2-year Treasury spread — with the transformation and aggregation that suit
each, and the model that does best on it: monthly, two factors. On
2010-2026 without the pandemic months its quarterly path follows published
GDP at a correlation of 0.88; a weekly model, or one factor, manages about
0.3, because weekly changes in claims are mostly noise and a lone factor
goes to them. The whole nowcast, from the database to the number:

```
cozy> load("fred"); load("nowcast")
cozy> let s = fred.us; s.ids'
["GDPC1", "INDPRO", "PAYEMS", "RSAFS", "UNRATE", "HOUST", "ICSA", "CCSA", "T10Y2Y"]
cozy> let d = fred.panel(s.ids, {dir = "tests/data/fred", start = date(2016, 1, 1), skip = fred.pandemic, freq = s.freq});
cozy> d.freqs'
["quarterly", "monthly", "monthly", "monthly", "monthly", "monthly", "monthly", "monthly", "monthly"]
cozy> let d = setfield(d, "Y", nowcast.transform(d.Y, s.codes, d));
cozy> let f = nowcast.fit(d, {r = s.r, agg = s.agg}); f.status
"converged"
cozy> format(3); let n = nowcast.nowcast(f, "gdpc1"); [n.value, n.sdpred]
[0.729, 0.363]
cozy> datestr(nowcast.path(f, "gdpc1", "quarterly").dates[numel(nowcast.path(f, "gdpc1", "quarterly").dates)])
"2026-12-31"
```

The transcript reads `tests/data/fred`, a snapshot of the starter set as
FRED served it in November 2026 (since 2015), so it runs without the
network; drop `dir` and it fetches today's data. The nowcast is real GDP's
growth in the fourth quarter of 2026, quarter on quarter, in percent
(about 2.9% annualized), with the standard error of the figure the BEA
will publish. Ids are checked before they reach the shell (letters,
digits and `_`); a download that fails says why. Most US government
series on FRED are in the public domain, but some carry their owners'
copyright — FRED's page for a series says which. The package needs curl
or wget, so it is not in the browser; the [nowcast page](https://micomrkaic.github.io/cozy/nowcast.html)
asks FRED itself and, as browsers do not let a page read FRED from another
site, hands over the download links and reads the files dropped back in.

In the table, `o = {dir = "tests/data/fred"}` (the snapshot).

| Function | Worked example | Result |
|---|---|---|
| `fred.download(id, opts)` | `fred.download("gdpc1", o)` | `"tests/data/fred/GDPC1.csv"` |
| `fred.series(id, opts)` | `fred.series("ICSA", o).freq` | `"weekly"` |
| `fred.panel(ids, opts)` | `size(fred.panel(["GDPC1"; "INDPRO"], {dir = "tests/data/fred", start = date(2024, 1, 1)}).Y)` | `[2, 34]` |
| `fred.us` | `numel(fred.us.ids)` | `9` |
| `fred.pandemic` | `datestr(fred.pandemic[1])` | `"2020-03-01"` |

## 20. est.cz — estimation: least squares, instruments, maximum likelihood

Design entry 46. Three estimators, each returning its estimates with
standard errors, a covariance matrix, t statistics and p-values:
`ols(y, X)`, `iv(y, X, Z)` and `mle(f, x0)`; and two things to do with
any of them, `wald` (test restrictions) and `delta` (a function of the
estimates). `X` is what you give it: an intercept is a column of ones.

```
cozy> load("packages/est.cz"); load("packages/table.cz")
cozy> rng(1); let n = 200; let x = randn(n, 1); let firm = floor(20 * rand(n, 1));
cozy> let y = 1 + 2 * x + (1 + abs(x)) .* randn(n, 1);
cozy> let r = ols(y, [ones(n, 1), x], {names = ["const", "x"]});
cozy> view(r.table)
name          b        se        t            p
const  0.702948  0.129267  5.43796  1.57719e-07
x       1.82272  0.129834  14.0388  1.58115e-31
cozy> format(4); [r.r2, r.sigma, r.df]
[0.4988, 1.828, 198.0]
cozy> format(4); ols(y, [ones(n, 1), x], {cov = "robust"}).se'
[0.1284, 0.1663]
cozy> format(4); ols(y, [ones(n, 1), x], {cov = "cluster", cluster = firm}).se'
[0.1320, 0.1160]
cozy> ols(y, [ones(n, 1), x, 2 * x + 1], {names = ["const", "x", "twice x plus one"]})
error: ols: regressor 3 (twice x plus one) is a combination of the regressors before it, to rounding; drop it
```

`r.table` is a table (table.cz); `r.b`, `r.se`, `r.V`, `r.t` and `r.p`
are the same numbers as columns and a matrix, and `r.resid` and
`r.fitted` come with them. The covariance is chosen by `cov`:
`"classical"` (the default), `"robust"` (heteroskedasticity-robust with
the `n / (n - k)` factor, which is `"hc1"`; `"hc0"`, `"hc2"` and `"hc3"`
by name), `"cluster"` with `cluster` a column of labels (numbers or
strings), and `"hac"` (Newey-West, with `lags`). `w` gives weights. The
factors and the t statistics are Stata's `regress` and `newey`.
Regressors that are not independent are refused, by name, as the last
line shows; nan in the data is refused with a count of the rows.

**Instrumental variables.** `iv(y, X, Z)` is two-stage least squares.
`X` holds every regressor and `Z` every instrument, so the constant and
any other regressor that is its own instrument is a column of both:

```
cozy> load("packages/est.cz")
cozy> rng(4); let n = 500; let z = randn(n, 2); let u = randn(n, 1);
cozy> let x = z * [1; 0.5] + 0.8 * u + randn(n, 1); let y = 1 + 2 * x + u;
cozy> format(4); ols(y, [ones(n, 1), x]).b'
[1.035, 2.275]
cozy> let r = iv(y, [ones(n, 1), x], [ones(n, 1), z]); format(4); [r.b', r.se']
[1.051, 2.051, 0.04328, 0.03496]
cozy> format(4); r.first'
[nan, 244.8]
cozy> format(4); [r.overid.J, r.overid.df, r.overid.p]
[0.1501, 1.000, 0.6985]
```

Least squares is biased here (2.275 for a true 2); the instruments
remove it. `first` is the first-stage F statistic of each regressor that
is not in `Z`, for the instruments that are not regressors: the usual
warning of weak instruments is a value under about 10. `overid` is
Sargan's test of the instruments beyond the ones needed. The conventions
are those of Stata's `ivregress 2sls`: the variance divides by `n`, the
statistics are z with p from the normal (`r.df` is `inf`), and `"robust"`,
`"cluster"` and `"hac"` carry no small-sample factor. `small = true` is
`ivregress`'s `small`: `n - k`, t, and the factors `n / (n - k)` on
`"robust"` and `"hac"`, `(n - 1) / (n - k) * G / (G - 1)` on `"cluster"`
(t on `G - 1`). Stata itself was run on these (0.2.7).

**A table and names.** Both estimators also take a table (a record of
columns, as `readtable` and table.cz make) and the names of its columns:
`ols(t, "y", ["x1", "x2"])`, and `iv(t, "y", exogenous, endogenous,
instruments)` in the order of Stata's `ivregress y exog (endog = inst)`.
The constant is added, last and named `_cons`, unless `const = false`;
the coefficients are named by their columns; `cluster` and `w` may name
columns. Rows with nan are refused with a count unless `missing = "drop"`
asks for them to be dropped, and the result then says how many were.

```
cozy> load("est"); load("table")
cozy> rng(4); let n = 500; let z = randn(n, 2); let u = randn(n, 1);
cozy> let x = z * [1; 0.5] + 0.8 * u + randn(n, 1); let y = 1 + 2 * x + u;
cozy> let t = {y = y, x = x, z1 = z[:, 1], z2 = z[:, 2]};
cozy> let r = iv(t, "y", [], "x", ["z1", "z2"]); format(4); view(r.table)
name       b       se      t           p
x      2.051  0.03496  58.66           0
_cons  1.051  0.04328  24.29  2.577e-130
cozy> let ym = y; ym[3] = 0 / 0; let t2 = {y = ym, x = x, z1 = z[:, 1], z2 = z[:, 2]};
cozy> let r2 = iv(t2, "y", [], "x", ["z1", "z2"], {missing = "drop"}); [r2.n, r2.dropped]
[499, 1]
```

**Maximum likelihood.** `mle(f, x0)` maximizes a log likelihood you
write. `f(theta)` returns one number, or a column with one entry an
observation. Nothing else is asked for: the gradient and the Hessian are
exact (dual numbers flow through `f`), and the standard errors are the
inverse of minus the Hessian at the maximum. A probit:

```
cozy> load("packages/est.cz"); load("packages/table.cz")
cozy> rng(3); let n = 400; let X = [ones(n, 1), randn(n, 1)]; let y = float(X * [0.3; 0.8] + randn(n, 1) > 0);
cozy> let probit = fn b -> (let q = 2 * y - 1; log(norm.cdf(q .* (X * b), 0, 1)));
cozy> let r = mle(probit, [0.0; 0.0], {names = ["const", "x"]});
cozy> view(r.table)
name          b         se        t            p
const  0.482272  0.0763558  6.31611  2.68227e-10
x      0.894373  0.0919719  9.72442  2.37265e-22
cozy> format(6); r.loglik
-205.869
cozy> format(4); mle(probit, [0.0; 0.0], {cov = "robust"}).se'
[0.07568, 0.09263]
cozy> let me = delta(r, fn b -> norm.pdf(b[1], 0, 1) * b[2]); format(4); [me.b, me.se]
[0.3176, 0.03045]
cozy> format(4); wald(r, [0, 1], 1).p
0.2508
cozy> mle(fn b -> probit([b[1] + b[2]; b[3]]), [0.0; 0.0; 0.0], {names = ["a", "b", "slope"]})
error: mle: the likelihood does not identify parameter 2 (b): the Hessian at the estimates is singular
```

With `f` returning a column, `cov = "robust"` is the sandwich and
`cov = "opg"` the outer product of the scores, and `n`, `aic` and `bic`
are in the result. `delta(r, g)` gives a function of the estimates with
its standard error (here the effect of `x` on the probability at
`x = 0`), by the exact Jacobian of `g`. `wald(r, R, q)` tests `R b = q`.
A parameter the likelihood does not identify is refused by name, as in
the last line, where only the sum of the first two matters.

Checked against statsmodels and linearmodels (`tests/ref_est.py`): `ols`
with its six covariance estimators and with weights; `iv` with three,
the first-stage F and Sargan's statistic; `mle` on probit, logit and
Poisson models with all three covariances; `wald` and `delta`. Every
number agrees to 1e-10 or better.

| Function | Worked example | Result |
|---|---|---|
| `ols(y, X)` | `ols(y, X).b'` | `[-0.28051, 0.97627]` |
| `ols(y, X, opts)` | `ols(y, X, {cov = "robust"}).se'` | `[0.41957, 0.10130]` |
| `iv(y, X, Z[, opts])` | `iv(y, X, [ones(6, 1), z, z .^ 2]).b'` | `[-0.30362, 0.98161]` |
| `mle(f, x0[, opts])` | `mle(fn th -> norm.logpdf(y, th[1], exp(th[2])), [0.0; 0.0]).b'` | `[3.9500, 0.93430]` |
| `wald(r, R[, q])` | `wald(ols(y, X), [0, 1], 1).p` | `0.80042` |
| `delta(r, g)` | `delta(ols(y, X), fn b -> b[1] / b[2]).se` | `[0.46035]` |

## 21. list.cz — lists: a collection of anything

An array holds numbers, strings, dates and Bools, all of one kind and one
shape. A **list** holds anything, in order: records, functions, matrices
of different sizes, other lists. It is what you want for the fits of five
models, the results of a thousand simulation runs, or a handful of
functions to try in turn, which until now meant a record with fields
called `m1`, `m2`, `m3`.

```
cozy> load("packages/list.cz")
cozy> let L = list.of("a string", [1, 2, 3], sin, {deg = 1});
cozy> list.len(L)
4
cozy> list.view(L)
list of 4
  1: "a string"
  2: [1, 2, 3]
  3: <builtin sin>
  4: {deg = 1}
4
cozy> list.get(L, 3)(0)
0
cozy> list.view(list.of(list.of(1, 2, 3), 2.5))
list of 2
  1: list of 3
  2: 2.5
2
```

The builtin `map` returns an array, so its function must return a number,
a string or a row for each element. `list.map` returns a list, so its
function may return anything, and it takes an array as well as a list.
Here it fits a line, a parabola and a cubic and keeps each fit whole:

```
cozy> load("packages/list.cz"); format(4)
cozy> let x = [0; 1; 2; 3; 4; 5]; let y = [1.1; 1.9; 3.2; 3.9; 5.1; 5.8];
cozy> let fit = fn d -> (let X = map(fn t -> t .^ [0:d], x); let b = X \ y; {deg = d, b = b, sse = sum((y - X * b) .^ 2)})
cozy> let fits = list.map(fit, [1, 2, 3]);
cozy> list.get(fits, 1)
{deg = 1, b = [1.086; 0.9657], sse = 0.09943}
cozy> list.array(list.map(fn f -> f.sse, fits))'
[0.09943, 0.08979, 0.07373]
cozy> list.get(list.sortby(fn f -> f.sse + 0.05 * f.deg, fits), 1).deg
1
```

`list.array` goes the other way, for elements an array can hold: each
becomes a row. `list.sortby` orders by a key you compute, here the error
with a charge for each coefficient, and the line wins.

A list does not change. `list.push(L, x)` returns a longer list and leaves
`L` as it was, so a list grows in a loop by assigning the result back:

```
cozy> load("packages/list.cz"); format(4)
cozy> let runs = list.new();
cozy> for s = 1:5 do (rng(s); let z = randn(200, 1); runs = list.push(runs, {seed = s, m = mean(z), top = max(abs(z))})) end
cozy> list.array(list.map(fn r -> r.top, runs))'
[2.834, 2.944, 2.576, 2.764, 2.986]
cozy> list.array(list.map(fn r -> r.seed, list.filter(fn r -> r.top > 2.9, runs)))'
[2, 5]
cozy> list.fold(fn acc, r -> acc + r.m, 0, runs) / list.len(runs)
-0.04133
```

**What a list is not.** It is a container and nothing else. There is no
arithmetic on a list, no builtin takes one, and none returns one: `sum`,
`sort` and the rest are for arrays, and `list.array` is the way across.
That is deliberate (design entries 6 and 62). A language where every
function must ask "array or list?" is the one Cozy declined to be, so
lists are kept to their own sixteen functions, all under the one name
`list`. Columns of equal length are a table (section 18), not a list of
rows; a million numbers are an array.

**What a list is.** A record, made of what the language already has;
there is no list kind. So a list typed at the prompt prints as that
record (`list.view` shows it as a list), `kind` says `"Record"`, and `who`
lists it as one. It also means a list can go wherever a record can: into
a field, into `save`, into another list.

```
cozy> load("packages/list.cz")
cozy> list.of(1, "a")
{list_n = 2, blocks = {b1 = {e1 = 1, e2 = "a"}}}
```

**What it costs.** Elements are kept in blocks of 64, so adding one copies
a block and a table of blocks, not the list: ten thousand pushes take
0.07 s, a hundred thousand 3 s. `list.map`, `list.from`, `list.pick` and
`list.filter` build a list of a hundred thousand in under a second. Past
that it slows quickly (a million elements take half a minute by
`list.map`): a list is for thousands of things. `pmap` cannot return a
record, so there is no `list.pmap`; run `pmap` for the numbers and build
the list from them.

| Function | Worked example | Result |
|---|---|---|
| `list.of(a, b, ...)` | `list.len(list.of(1, "two", [3, 3], sin))` | `4` |
| `list.new()` | `list.len(list.new())` | `0` |
| `list.from(A)` | `list.get(list.from([10, 20, 30]), 2)` | `20` |
| `list.push(L, x)` | `list.len(list.push(L, {m = "d", aic = 8}))` | `4` |
| `list.get(L, i)` | `list.get(L, 2)` | `{m = "b", aic = 7}` |
| `list.set(L, i, x)` | `list.get(list.set(L, 2, "gone"), 2)` | `"gone"` |
| `list.len(L)` | `list.len(L)` | `3` |
| `list.cat(A, B)` | `list.len(list.cat(L, L))` | `6` |
| `list.pick(L, idx)` | `list.get(list.pick(L, [3, 1]), 1).m` | `"c"` |
| `list.map(f, L)` | `list.get(list.map(fn k -> {k = k, sq = k^2}, [1, 2, 3]), 3)` | `{k = 3, sq = 9}` |
| `list.filter(p, L)` | `list.len(list.filter(fn r -> r.aic < 10, L))` | `2` |
| `list.fold(f, init, L)` | `list.fold(fn acc, r -> acc + r.aic, 0, L)` | `28` |
| `list.sortby(key, L[, "desc"])` | `list.get(list.sortby(fn r -> r.aic, L), 1).m` | `"b"` |
| `list.array(L)` | `list.array(list.map(fn r -> r.aic, L))'` | `[12, 7, 9]` |
| `list.is(x)` | `[list.is(L), list.is([1, 2])]` | `[true, false]` |
| `list.view(L)` | `list.view(list.of(1, "b"))` | `2` |

## Writing your own

The pattern the twelve packages follow: a file of `let` definitions,
`assert`-validated inputs, and a golden test file whose reference values
come from an independent implementation. Multi-line definitions are fine
wherever a bracket is open. `save` your workspace, `load` it tomorrow — a
package is just a workspace you chose to keep.

**The docstring law.** The comment block directly above a definition —
`%` or `#` lines, no blank line between — is that function's
documentation, and `help` renders it exactly as it renders a builtin:
the signature comes from the code, the description from the block, and
lines beginning `e.g.` are examples. An example written as
`e.g. EXPR %= EXPECTED` is executed by the suite after loading the
package and must print EXPECTED (the builtins' marker and rule); write
`%= ?` and `tools/pkgdoc_fill.py` fills the value in. Every package
function must carry a block with a description and an example (helpers
may carry a block starting `internal:` instead) — `make test` lints
this. `help(pkg)` lists what a loaded package exports, with the first
line of each; quotes are optional (`help(ts)` and `help("ts")` are the same),
and a bare name is looked up, never run, so `help(tic)` describes a
zero-argument function without calling it.

```
cozy> load("packages/ts.cz")
cozy> help(growth)
  growth(x, k = 1)
      percent growth over k periods, 100 (x / lag(x, k) - 1),
      NaN-headed — mean(growth(y), "omit") is the average growth rate.
      package function, 1 to 2 arguments  (packages/ts.cz)
      e.g.  growth([100.0; 102; 104])'           % [nan, 2, 1.96078]
            format(4); mean(growth([100.0; 0/0; 104; 106]), "omit") % 1.923
cozy> help(ts)
  packages/ts.cz — 8 names
    lag              x shifted down k places; the first k entries are missing
    change           the k-period change x - lag(x, k), NaN-headed and the
    growth           percent growth over k periods, 100 (x / lag(x, k) - 1),
    movavg           trailing k-period mean, NaN until k points exist.
    hpfilter         Hodrick-Prescott trend/cycle split — solves
    acf              sample autocorrelations at lags 1..K (the standard
    pacf             partial autocorrelations at lags 1..K by the
    arfit            AR(p) by least squares on lagged regressors. Returns
  help("name") or help(name) for any one of them
```

**The package law** (design entry 40 — a package has names of its own).
End the file with `export("name", ...)` and it is a package. Its `let`s go
into a table of its own, not into the workspace; when the file has run,
the exported names, and only those, are copied into the workspace, and
they are what `who` lists as the package. Five rules follow, and `load`
holds a package to each of them:

- **A package reads its own names and the standard library, and nothing
  else.** Not the workspace: a user's variable that happens to be called
  like a helper changes nothing, and `keep()` and `clear` cannot take a
  helper from under a function that survives them. What a package needs
  from its caller, it takes as an argument.
- **Every name is checked when the file is loaded.** A function that uses
  a name the package does not have is an error then, with the function
  named — not on the day somebody calls it.
- **A package builds only on packages.** `load("other")` inside the file
  makes the other package's exports this package's names too (and the
  workspace's, as always): `optim.cz` gets `grad` and `hess` so.
- **Its names are fixed once it has loaded.** Its functions may assign
  the variables the file declared (a counter, a cache); nothing adds one.
  An exported variable is a copy: export a function that returns it.
- **`eval(code, "pkg")` is the door** for the author: it reads and assigns
  a loaded package's own names, helpers included. The suite runs a
  helper's docstring example through it.

```
cozy> load("tests/data/shapes.cz")
cozy> who
  tests/data/shapes.cz     2 names   (who("shapes") to list)
cozy> circle_area(2)
12.5664
cozy> let sh_pi = 3; circle_area(2)
12.5664
cozy> keep("sphere_volume"); sphere_volume(1)
4.18879
cozy> eval("sh_sq(3)", "shapes")
9
```

A file without an `export` line is not a package: it is loaded as plain
definitions, every name the workspace's, its functions reading the
workspace — the right thing for a file of your own variables and the
functions that use them, and for a saved workspace. (`demo.cz` and
`tutor.cz` are such files by nature: they run what you would have typed.)

**Faces: flat or a record.** What to export is the one design decision.
A package with a large API exports one record, `{cdf = fn ..., pdf = fn
...}` — `fields(pkg)` is then the manifest, `getfield(pkg, name)` the
dynamic door, and `help(pkg)` lists the fields with the first line of
each function's docstring (so write that line to stand alone); `dsge`,
`nowcast` and `fred` are one name each. Small instrument packages with a
handful of daily-typed faces (`minimize`, `d`, `grad`, `cg`) export them
flat by deliberate choice — brevity is the feature. Helpers still carry
the package's tag (`op_`, `sl_`, `ad_`) and an `internal:` docstring:
no longer to keep them out of anyone's way, but so that the file reads.
