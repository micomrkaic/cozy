# The Cozy Charter

*Founding document of the successor to Neutrino. Read by every collaborator
— human or AI — at the start of every session. This file, PLAYBOOK.md, and
LESSONS.md are the transferred knowledge of the Neutrino project
(2025–2026, frozen at 2.x); together they are the operating agreement.*

## What Cozy is

A heavier numerical language built on Neutrino's constitution — a
production-level instrument: fully performant in the native REPL
(build-time LAPACK backends; Accelerate on macOS), with WASM kept for
reach and teaching, correct but slower. Neutrino
proved the methodology on a calculator-scale core; Cozy applies it where
weight belongs: in the numerics, not the semantics. The syntax, value
philosophy, and pipe algebra carry over from Neutrino nearly whole — a
Neutrino user should feel at home in the first minute.

**The four founding capabilities** (each waits in DESIGN_NOTES until its
design is written and its trigger is real, per the parked-design
discipline):

1. **Sparse matrices** — a sparse value kind with legible sparsity: `who`
   shows `sparse 10000x10000, nnz = 31415`; dense/sparse crossings are
   explicit (`dense()`), never silent; one promotion table for
   {scalar, dense, sparse} binary ops, stated once.
2. **External LAPACK** — real `eig`/`svd`/`solve` at scale, replacing the
   hand-rolled kernels. Budget the browser story early (f2c'd LAPACK or
   CLAPACK for wasm) — toolchain fragility is a recorded Neutrino debt.
3. **Optimization** — minimizers and root-finders beyond `fminbnd`/`fzero`;
   Neutrino's index-bound binder syntax is the natural surface
   (`minimize[x = x0] f(x)`).
4. **First-class differentiation** — dual numbers (a core value kind
   mirroring complex; exact forward-mode AD of arbitrary functions, and
   the gradient engine for capability 3) plus `ast(f)` quotation (a
   reflection builtin exposing function bodies as symb.nu-style record
   trees, so symbolic work stays in packages). Both additive; see
   design/DESIGN_NOTES.md entry 4.

## What transfers, and how

- **heritage/** — PLAYBOOK.md (the engineering constitution: principles
  with their scars, the verification lattice, the release rite, the trap
  almanac, the lift-vs-re-derive manifest), LESSONS.md (the case law:
  every catch with its mechanism), KNOWN_LIMITATIONS.md (Neutrino debts;
  several are Cozy's birthright to fix — per-point plot styling, the
  golden format's fresh-session limit, the doc table in C strings, the
  two binding regimes).
- **lift/** — code and machinery that travels nearly verbatim: arena.c;
  value.c/.h (value model, refcounting, the env protection boundary —
  keep the stated ownership conventions and enforce them in review);
  the harness family (golden runner, transcript verifier with its inert
  print-sentinel, doclint); the generator pattern (tools/*.py, every one
  with --check wired into make test); the Makefile shape (dep-tracked
  parallel objects, separate ASan tree, pinned default goal); deploy.sh's
  tag discipline.
- **design/** — an empty DESIGN_NOTES.md in the Neutrino format: parked
  ideas with written triggers, marked SHIPPED or rejected, never silently
  dropped. The four founding capabilities are its first entries.

## Syntax inheritance

Cozy speaks Neutrino. This is a contract, not a mood:

- **The syntax is inherited whole** — lexer, Pratt parser, AST, and every
  desugar (pipes, tee, fan-out, chained comparisons, where clauses,
  index-bound reductions) come from Neutrino 2.5.0 in syntax/. Start Cozy
  as a fork of the full Neutrino tree, then diverge by *adding* — value
  kinds, builtins, packages — never by changing what parses.
- **The executable specification travels with it**: conformance/ holds
  Neutrino's complete golden suite. It is Cozy's inherited acceptance
  test, run by make test forever. "Every Neutrino program is a valid Cozy
  program with the same meaning" is thereby a machine-checked invariant:
  a Cozy change that breaks a Neutrino golden is a regression, full stop.
  (Goldens that pin Neutrino's version string or its exact package list
  may be amended — as conformance edits, recorded in the CHANGELOG.)
- **New surface syntax** (e.g. sparse literals, `minimize[x = x0]`) goes
  through the parked-design rite and must be *additive*: previously
  illegal shapes only, in the tradition of Neutrino's own chain and sigma
  releases, which changed the meaning of zero legal programs.
- The three books remain true of Cozy's core by construction; Cozy's own
  literature documents only what it adds.

**Re-derive, do not lift** (PLAYBOOK §VI, amended for syntax inheritance):
the type story (if sparse wants real types, that is a design, not a
port); the module system (Neutrino's load-into-session is right for a
calculator, wrong here — the parked load-path sketch is the starting
point). The grammar is *not* on this list: it is inherited under the
contract above.

**Fix from day one** (PLAYBOOK §VII, chosen consciously this time): golden
sessions get an explicit session-block format; one binding regime, not
two; the documentation table lives in a data file the build embeds; pin
the emscripten toolchain; lint the rites (release refuses if CHANGELOG
lacks the version); and add strfind (pattern position — the one genuine
string-extraction gap; indexing and slicing turned out to be inherited
all along, a lesson recorded in heritage/KNOWN_LIMITATIONS.md: the
goldens outrank the maintainer's memory).

## The operating agreement

The house rules that made Neutrino trustworthy, restated as obligations:

1. **Verify before asserting.** No claim about behavior without executing
   it. Grep before designing. Rebuild before testing — a passing stale
   binary is a lie.
2. **The screen is the spec.** Observable state couples to what the user
   saw, mechanically, at one site.
3. **No document ships unexecuted.** Transcripts are captured by running
   them and re-verified forever. Capture and verification must not share
   machinery (the correlated-sentinel incident, LESSONS §8).
4. **Desugar first; opcodes are earned.** Features compile into the small
   trusted kernel until they demonstrably cannot.
5. **Every changed artifact is a new version.** Full rite each release:
   implement → exercise → goldens → fuzz if grammar → suite + ASan →
   docs by execution → regenerate → CHANGELOG → bump → bundle → clean
   room → deliver.
6. **Parked designs wait for friction transcripts.** Overrides are
   recorded as overrides.
7. **Peer collaboration.** Corrections are immediate and welcome in both
   directions; difficulty estimates are honest; catches are ledgered in
   LESSONS.md with their mechanisms, not buried.

## Session bootstrap

Each working session begins from this repository's state: read CHARTER
(this file) and the current DESIGN_NOTES docket; obtain the working tree
— clone the GitHub repository (the canonical source; sessions have
network access to github.com) or, as fallback, extract a tarball the
owner uploads; rebuild; run the suite before touching anything. AI
sessions hold no storage between conversations and no access to other
projects' files: the repository is the only memory the code has. The first session's task is written below and replaced as the
project advances.

**Current task** (rewritten 2026-12-15, at 0.1.89, and kept current
since, last at 0.2.15; the paragraph it replaces still described 0.0.5): the four founding capabilities are real
(the 2026-08-13 baton below), and design entry 41 added to them `try`,
tables, `pmap`, tensors and reverse-mode differentiation (0.1.76 to
0.1.86); `kind` and `elt` followed at 0.1.88, and derivatives through
`\`, `inv`, `det` and `chol` at 0.1.90 (entry 43).

The owner's ruling of 2026-12-16 ("yes, proceed. i agree with your
recommendations") named three pieces, and all three are shipped. (1) Test
infrastructure, 0.1.91 (entry 44): `make refs` runs every reference script
and CI runs them on both Linux backends; `make bench` compares timings
with a recorded baseline. (2) Two rulings on `\` and `inv`, 0.1.92 (entry
45): a square system that is singular only to rounding is refused on
every backend, and nan inside the matrix gives nan on every backend.
(3) An estimation package, **0.2.0** (entry 46): `ols`, `iv` and `mle`,
each returning coefficients, standard errors and a covariance matrix,
with `wald` and `delta`. 0.2.0 was defined as that package shipping.
"Light econometrics for now" is lifted that far and no further: GMM,
VAR, panel estimators and limited-dependent-variable models as functions
of their own are not here (a probit is five lines with `mle`).

The owner's rulings of 2026-12-16 on what 0.2.0 left open: est.cz
follows Stata's conventions (0.2.1, entry 47; Stata itself, run by the
owner, confirmed all but one factor, corrected at 0.2.7); the line searches of
optim.cz are fixed (0.2.2, entry 48); the estimators have a table form
and `missing = "drop"` (0.2.3, entry 49); `inf` inside a matrix is
measured (0.2.4, entry 50), found to differ by backend, and ruled
(0.2.6: nan in every entry, as for a nan); the sparse solve refuses what is
singular to working precision (0.2.5, entry 51). The singular line stays
where it is.

Approved 2026-12-17 ("yes, do that") and shipped as 0.2.8: the crash on
a long literal (entry 52), a review of the convergence tests of
`minimize_box` and `minimize_con` (entry 53, which became a rewrite of
the first and a rescaling of the second), and this document's heading.

Three rulings of 2026-12-17, shipped or recorded at 0.2.9. The Bool rule
is strict (entry 54): `sum`, `mean` and `cumsum` count a mask, and
everything else that wants numbers refuses it and names `float`.
`[inf] \ [1]` stays `[nan]`. And econometrics stops where est.cz is:
"skip econometrics for now, we don't need it at this point". VAR, local
projections, the bootstrap, fixed effects with clustered errors and GMM
were proposed as a minimal set and are not to be built until the owner
asks.

Asked for on 2026-12-18 and shipped as a prototype at 0.2.11 (entry 55):
`cozy --cute`, the REPL in a window (cozy-qt, over Qt 6), with the
workspace, a data grid, the plots and the history beside the console. It
runs the terminal's REPL and supplies its lines; it is built where Qt 6 is
installed and left out elsewhere.

The owner's list of the same day, after running it ("we need the
following"): "(1) a window for documentation and help files (2) a
window/facility to load/un load packages like packeur [...] (3) a cozy
theme, with cozy colors, fonts etc [...] (4) a full cozy graphical splash
screen like on the cover of the manual (5) a full pager for manual etc.
(6) a built in editor with reprogrammable key bindings and a few preset
themes like notepad++ and micro emacs". Two rulings on it: the splash
shows the Manual's cover (the wordmark on cream, the tagline, the
version), and the editor's presets are key maps, with colours following
the window's theme. One release each, in this order: (1) with (5), the
Docs pane, shipped at 0.2.12 (entry 56); (2), the Packages pane, at
0.2.13 (entry 57); (3) with (4), the Cozy themes and the cover, at
0.2.14 (entry 58); (6), the editor with its two key maps, at 0.2.15
(entry 59). The list is done.

A second list, 2026-12-19, after a day with the editor: "(1) shortcuts
to switch between editor, plots etc. something like ctrl-0, ctrl-1 etc.
(2) a preference editor (3) a way to change the layout, for example to
have the editor below the command window and not to the right. (4) i
don't see a way to switch between editor shortcuts inside the GUI".
(1), (3) and (4) shipped at 0.2.17 (entry 60): Ctrl+0 to Ctrl+7, View,
Layout, and Editor, Key map. (2) shipped at 0.2.18 (entry 61): File,
Preferences. This list is done too.

Asked 2026-12-19: "do you think that adding lists as a data type to cozy
would make sense". Answered yes for a container and no for a second kind
of array, with a package offered as the first step, and ruled the same
day: "list.cz package is a very good idea and we can keep the core
language intact. build it." Shipped at 0.2.21 (entry 62): sixteen
functions under the name `list`, over records. A list kind in the core
waits on what the package shows.

Beyond those, nothing is in hand: the next task is the owner's to name. What is parked,
and on what trigger, is in design/DESIGN_NOTES.md; what is missing is in
KNOWN_LIMITATIONS.md.

---

*Neutrino took its name from the particle; Cozy from the machine that
handles them — and from what a daily instrument should be. The methodology
was the product; this is its second application.*

## Baton — 2026-08-03, re-sync at Neutrino 2.28.0

This fork carries the complete 2.19.3–2.28.0 harvest (see CHANGELOG).
Design docket stands at seven entries; next chartered steps unchanged:
the LAPACK dispatch seam (entry 2), then the sparse review (entry 1).
Namespace law (entry 7) now has production tooling upstream — who's
load groups and shelf-aware clear — worth studying before Cozy's
module-system work begins: the clutter problem namespaces were reached
for was solved orthogonally, so Cozy's records-as-modules can be about
architecture, not tidiness. Delivery convention: cozy-vX.Y.Z.tar.gz,
restore via
  tar xzf "$(ls /mnt/user-data/outputs/cozy-v*.tar.gz | sort -V | tail -1)" --strip-components=1
(Superseded at 0.1.63 — see the 2026-12-02 baton: a session starts from a
clone of main, and no tarball is restored or deployed.)

## Baton — 2026-08-08, 0.0.5: the seam is cut

Entry 2's dispatch seam is real: linalg.h/linalg_tier0.c, six kernels
behind one table, eval.c owning marshalling and every observable
convention. A tier-1 file now costs a Makefile branch, nothing else.
buildinfo's goldens are deliberately structure-only — the conformance
suite is the backend-equivalence harness, so no golden may ever pin a
backend name. The wasm bundle still carries 0.0.4 (no emcc in the
session container); rebuild on an emcc machine before the pages deploy.

## Baton — 2026-08-13, v0.1.0

The four founding capabilities are real: sparse (sparselin, cg at
scale), external LAPACK (entry 10 phases 1-3; solve/det/eig_sym/svd/
chol/gemm on real fast paths, both platforms), first-class
differentiation (duals, hyper-duals, total ast(f) quotation), and
optimization (entry 14: OPTIM=nlopt, nlmin with exact dual gradients,
optim.cz dispatching; the AL retained as tier0 and the wasm story).
Acceptance: full suite green under tier0 and openblas+nlopt on two
Linux machines (container + owner's Debian). The macOS formality
(make BACKEND=accelerate OPTIM=nlopt test) is closed by CI: the macos
job runs exactly that on every pull request. The project has no Apple
hardware any more (0.1.53); macOS is verified by CI only. Version counter: 0.1.x
for the remaining ladder steps (a derivative-free book problem once
transcripts can be build-conditional, global methods on a transcript);
0.2.0 at the next capability boundary the docket defines.

## Baton — 2026-12-02, 0.1.63: the repository is the source of truth

From 0.0.1 to 0.1.22 a release was a tarball built in a chat session and
laid over the repository by deploy.sh. From 0.1.23 the work moved into
the repository itself, as branches and pull requests, and for forty
releases the two conventions coexisted on paper while only one was in use.
An audit at 0.1.62 found the repository a strict superset of the last
tarball (0.1.22: all 1162 of its goldens pass on the 0.1.62 engine, every
docstring example and changelog entry is present), so nothing needed
merging — and found deploy.sh still able to replace main with any old
snapshot handed to it. That path is removed.

The convention now, for every session and every machine:
- **Start** from a fresh clone of main. Never from a tarball, never from a
  previous session's directory.
- **Deliver** a branch and a pull request. CI is the Linux, macOS and wasm
  acceptance; the owner merges.
- **Release** with `./deploy.sh` on a checkout of main: it verifies and
  tags, and changes nothing (PLAYBOOK, "The repository is the release").
- The cozy-v*.tar.gz files that still exist are history. The claude.ai
  project named Cozy holds copies of CHARTER, PLAYBOOK, LESSONS and
  KNOWN_LIMITATIONS for reference across sessions; the copies here are the
  originals, and the project is re-synced from main after a merge that
  changes them.

Tags v0.1.23 through v0.1.62 were never made (the releases were merged,
not deployed); the first run of the new deploy.sh tags 0.1.63.
