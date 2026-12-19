<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="brand/cozy-logo-dark.png">
    <img alt="Cozy — a heavier numerical language, warmly held" src="brand/cozy-logo.png" width="640">
  </picture>
</p>

**[Read the manual](MANUAL.md)** ([PDF](MANUAL.pdf)) — the full guide to the
language, REPL, and tools, with every example verified against the
interpreter. **[Try it in the browser](https://micomrkaic.github.io/cozy/)** —
the same REPL as the terminal (line editor, completion, history, Ctrl-C and
all), compiled to WebAssembly and run on xterm.js, with the books built in.
`cozy --workbench` opens the same page on the native engine, and
`cozy --cute` opens the REPL in a window of its own, in the logo's colours,
with the workspace, a data grid, the plots, the books and an editor beside
it (built where Qt 6 is installed).
**[DSGE demos](https://micomrkaic.github.io/cozy/dsge.html)** — three macro
models solved live in the page by the `dsge` package.
**New to Cozy?** Start it and type `tutor`: sixteen short lessons at the
prompt, in the manner of vimtutor, that check what you type as you go.
**[Nowcast](https://micomrkaic.github.io/cozy/nowcast.html)** — drop in a
spreadsheet of daily, weekly and monthly indicators and quarterly GDP and get nowcasts with
standard errors and the news behind each data release, from the `nowcast`
package running in the page; the data stay on your computer.
**[Cozy beside NumPy and Octave](COMPARE.md)** — seven small tasks written
three ways, every line of every version executed.

A **functional matrix language** with Octave-flavoured syntax, implemented in
C23 — the successor to [Neutrino](heritage/), built for numerical weight:
every Neutrino program is a valid Cozy program with the same meaning, enforced
by the inherited golden suite on every build. Cozy has a strict numeric tower
(now including **dual numbers** — exact forward-mode differentiation as a
value kind), **sparse matrices** with a legible promotion law, first-class
functions, immutable refcounted values, complex numbers, and a linear-algebra
core with **three interchangeable backends**: the zero-dependency hand-rolled
`tier0`, **OpenBLAS**, and **Accelerate** on macOS — the language is
byte-identical under all three (the conformance suite runs against each).
Pipelines come in three flavours: `|>` feeds the whole value, `~>` feeds each
element, `|>>` tees for debugging, and piping into a record literal fans out:
`data |> {n = length, mu = mean}`. An Emacs mode (`editors/cozy-mode.el`)
provides highlighting, indentation, and an inferior REPL.

```
cozy> let A = [2, 1; 1, 3]
[ 2  1
  1  3 ]
cozy> let x = A \ [5; 10]
[ 1
  3 ]
cozy> [1, 2, 3, 4] ~> (@ ^ 2) |> sum
30
cozy> dualeps(dual(3, 1) ^ 2)
6
cozy> [2.1, 3.7, 1.4] |> {n = length, mu = mean}
{n = 3, mu = 2.4}
```

That `6` is d/dx x² at 3, computed exactly by dual arithmetic — the gradient
engine behind `packages/optim.cz`, which does multivariate minimization and
maximization with box bounds and general equality/inequality constraints
(augmented Lagrangian over BFGS, all differentiated automatically).

## Status

Cozy is in **active development**, in usage-driven mode: the founding
capabilities — sparse matrices, external LAPACK, optimization, and
first-class differentiation — are shipped, and the roadmap is set by
friction in real use (CHARTER.md is the operating agreement; DESIGN_NOTES.md
is the docket of parked designs with written triggers). The engineering
constitution inherited from Neutrino — machine-verified documentation,
golden suites, sanitizers, the clean-room rite — is in force on every
release; its case law lives in LESSONS.md.

## Packages

Nineteen standard packages, all written in Cozy itself (see PACKAGES.md;
worked problems in BOOK.md): **autodiff** (exact derivatives: `d(f)` and
`grad(f)` on dual numbers), **optim** (BFGS minimize/maximize, box bounds,
constrained via augmented Lagrangian; `fsolve` for systems of equations),
**ode** (differential equations: `ode45`, and `ode23s` for stiff ones), **sparselin** (conjugate gradient and
power iteration on sparse `S * v`), **dist** (probability distributions, continuous and discrete, and MCMC),
**poly** (polynomials, fitting, exact calculus), **finance** (TVM, bonds,
cash flows, dates), **astro** (sun, moon, and places), **rmt** (structured
random matrices), **phys** (CODATA constants), **scatter** (scatter plots),
**set** (membership, union, intersection and difference of arrays),
**table** (records of columns as tables: sort, group, join),
**symb** (symbolic differentiation — expression trees as records), **ts**
(time series: lags, growth, HP filter, acf/pacf, AR fits), **dsge** (a mini
Dynare: models in Dynare's notation, solved to first order with exact
derivatives), **nowcast** (a mixed-frequency dynamic factor model:
EM estimation, nowcasts with standard errors, and the exact news
decomposition of each data release), **fred** (series from the St. Louis
Fed's FRED database into nowcasting panels, with a US starter set), **est**
(least squares, instrumental variables and maximum likelihood, each with
standard errors: classical, robust, clustered, Newey-West; checked against
statsmodels and linearmodels), and
**demo** — the guided tour: load it and watch the greatest hits compute live.

## As a library

`make lib` builds `build/libcozy.a`, and `cozy.h` declares a small session
API: open, evaluate source text, read results back as text or directly as
doubles. A C program can use Cozy, and its packages, as its numerical
engine; see "Embedding Cozy in a C program" in the manual and
`doc/embed_example.c`. The macro simulations in
[econ-sims](https://github.com/micomrkaic/econ-sims) are built this way:
C draws, the `dsge` package solves.

## Build

Requires a C23-capable compiler (gcc 13+ / clang 16+) and `libm` — nothing
else. Line editing is built in: [isocline](third_party/isocline/COZY.md)
(MIT, vendored), the same editor in every build, with history, Ctrl-R
search, completion of names and file paths, and Emacs keys. (Cozy used GNU
readline until 0.1.49; `~/.inputrc` settings and vi mode no longer apply.)

```sh
make                       # ./cozy with the zero-dependency tier0 backend
make BACKEND=openblas      # LAPACK-backed kernels (needs libopenblas-dev)
make BACKEND=accelerate    # Apple Accelerate on macOS
```

`buildinfo().backend` reports which backend a binary carries. The same
goldens pass on each. What they cost is recorded: `bench/baseline.json`
holds the time of 40 cases on tier0 and on OpenBLAS (0.2.5, two-core
x86-64), and `make bench` times them again and compares. `eig(rand(300))`
takes 0.30 s on tier0 and 0.04 s on OpenBLAS, a 300 x 300 product 5.2 ms
and 1.1 ms; the interpreter, the packages and whole-array arithmetic cost
the same on both. (Accelerate has not been measured since 0.1.6.)

The build is `-std=c2x -Wall -Wextra -Werror -O2`, and `-O3` for the tier0
kernels alone (`linalg_tier0.c`; `make KERNEL_OPT=` turns that off). On gcc
14+, pass `STD=c23`.

**macOS.** `cc` is Apple Clang; Xcode 15+ Command Line Tools provide the C23
features used here. The default `STD=c2x` is what to use. No readline or
libedit is needed: the line editor is compiled in. If Apple Clang's warning
set flags something gcc didn't, build with `make WERROR=` for that build.

**Windows.** There is no Windows build. Cozy runs on Windows under WSL,
where it is the Linux program, unchanged. In an administrator PowerShell
(Windows 11, or Windows 10 version 2004 and later):

```
wsl --install
```

That installs WSL 2 and Ubuntu (Microsoft's default); restart, open
"Ubuntu" from the Start menu, and inside it:

```sh
sudo apt update
sudo apt install build-essential git               # the compiler, make, git: all Cozy needs
sudo apt install libopenblas-dev libnlopt-dev      # optional: fast linear algebra, more optimizers
sudo apt install gnuplot-nox python3               # optional: plots to files; the test suite
git clone https://github.com/micomrkaic/cozy.git
cd cozy
make install                                       # builds with what it finds; installs to ~/.local
```

Keep the checkout in the Linux home directory (`~`), not under `/mnt/c`.
What has been verified is the Linux half: those commands on Ubuntu 24.04,
which is what `wsl --install` gives and what CI runs. The project has no
Windows machine, so nothing here has been run on one. The browser
playground (`docs/`) needs no installation at all.

**WebAssembly.** `make wasm` with a modern emsdk builds the single-file
browser bundle (`docs/cozy.js`, books and packages embedded);
`make wasm-ubuntu` carries the shims for stock Ubuntu's emscripten (the full
recipe is in PLAYBOOK.md).

## Testing

```sh
make test        # goldens + verified transcripts + doc lattice; the verdict is the exit code
make test-asan   # the same corpus under ASan/UBSan; fails on any leak
make refs        # the reference scripts (22): against numpy, scipy, pandas, sympy, ArviZ, statsmodels, linearmodels, Dynare
make bench       # 38 timings, compared with the recorded baseline for this backend
```

The suite is the language's definition: 1046 golden cases, three codegen
disassembly goldens, and every REPL transcript in MANUAL.md, PACKAGES.md,
and BOOK.md re-executed and diffed — plus structural lints on every table,
generated artifacts checked against their generators, and the whole corpus
leak-checked including error paths. Each golden is an input line and its
expected output:

```
sin(1:10) .^ 2 + cos(1:10) .^ 2
=> [1, 1, 1, 1, 1, 1, 1, 1, 1, 1]
gamma(2 + 3i)
=> !expected a real number      # => !substr asserts a raised error
```

## Releasing

The repository is the source of truth: work arrives on main as merged pull
requests, and CI runs the suite on Linux, macOS and WebAssembly for each.
A release is the commit that bumps `version.h`, tagged:

```sh
git pull --ff-only
./deploy.sh      # build with this machine's best backends, suite + sanitizers, tag vX.Y.Z
```

`deploy.sh` changes nothing in the tree. It refuses unless the checkout is
on main, clean, level with the remote, and the version has a CHANGELOG
entry and no tag yet.

## Run

```
cozy                 # interactive REPL
cozy script.cz       # run a file
cozy --sample        # the built-in demo
cozy --dis file.cz   # disassemble each statement's compiled chunk
cozy --ast file.cz   # dump the AST; --tokens for the token stream
```

In the REPL: **Ctrl-D** exits, **Ctrl-C** cancels the current entry, **Tab**
completes keywords and defined names; unbalanced brackets continue on a
`...>` prompt; history persists in `~/.cozy_history`. `help` prints the
grouped catalogue of the builtins, `help(f)` describes one, `who` lists
your variables. A line beginning with `!` runs a shell command with session
state intact.

## Heritage

Cozy is built on the Neutrino project's engineering constitution:
PLAYBOOK.md (principles with their scars), LESSONS.md (every catch with its
mechanism), KNOWN_LIMITATIONS.md (honest debts), and CHARTER.md (this
project's founding agreement). The methodology is the product; this language
is its second application.

## The logo

The name comes from 1970s interiors — the conversation pit, a sunken circle
of curved orange sectional around a hearth. The logo is the word, set the way
that decade set warm words: a fat, soft serif with stacked drop shadows, in
the palette of the painting it started from. The wordmarks, the icon (the c
on its tile), the typefaces and the painting live in [`brand/`](brand/),
generated by `tools/gen_logo.py`.
