# The Neutrino Playbook

*What this project proved, written down for the next one.*

Neutrino froze at 2.0.0 — the design docket clear, 887 goldens green, one
routine user. This document is the transfer artifact: the principles that
turned out to be load-bearing, the architecture worth lifting whole, the
process that kept quality monotone, and the traps we paid for so the
successor doesn't have to. Each principle cites the incident that proved it,
because a rule without its scar is just an opinion.

---

## I. Principles that were load-bearing

**The screen is the spec.** Couple observable state to what the user actually
saw, mechanically, at one site. `ans` is four lines *inside the echo branch*,
so it cannot desynchronize from the display — and when the where-clause
desugar later broke it, the user noticed within hours *because* the invariant
was legible. Design invariants users can feel; they become your best
detectors.

**No claim ships unexecuted.** Every transcript, help example, and worked
table cell in the documentation is run against the interpreter in `make
test`. This caught: a hard-coded version string, a transcript embedding
today's date (fails at midnight), a transcript embedding an absolute path
(fails on any other machine), and a package list that went stale the minute
a sixth package appeared. Prose drifts; executed prose cannot.

**Desugar first; opcodes are earned.** The entire six-feature campaign —
elementwise pipe, tee, fan-out, chained comparisons, where clauses, sigma —
taught the VM exactly one opcode (OP_TEE). Everything else compiles into the
existing kernel: `~>` is a map call, chains are a let and an `&`, `where` is
`let..in`, sigma is `R ~> (fn k -> E) |> f`. Consequences: the golden suite
survives radical surface change untouched, regression risk concentrates in
the parser where fuzzing is cheap, and features compose because they *are*
compositions. Measure elegance in features per opcode.

**Parked designs wait for friction transcripts.** DESIGN_NOTES held five
designs for months, each with a written trigger ("an actual session where
the lack was felt"). When we consciously overrode the discipline (the pipe
family shipped as a birthday), the notes say so. The docket-clearing at
2.0.0 was only meaningful because the docket was honest.

**The standard library is not the workspace.** Registration-time bindings
live below a protection boundary; `who` shows only the user's names,
shadowing appends rather than overwrites, and clearing a shadow resurrects
the original. We learned this the hard way: before the boundary, `clear()`
deleted `pi`, and clearing a shadowed builtin destroyed the builtin forever.
Build the boundary on day one.

**Any changed artifact is a new version.** A documentation-only refresh
reshipped under a released tag jammed the deploy pipeline — correctly. The
tarball is the release; docs are content; the version exists so two
different artifacts never share a name.

**Keep a catch ledger.** Seventeen-plus catches are recorded in LESSONS.md
with their mechanisms. Reviewing them is how the same bug class gets caught
in minutes the second time (stderr-before-stdout buffering was diagnosed
instantly on its second appearance). The ledger is the project's immune
memory.

## II. Architecture worth lifting whole

**The value model.** Immediates for scalars, refcounted heap objects for
strings/arrays/records/closures/envs, with two conventions stated *at the
declaration*: constructors return +1, `arr_get` returns borrowed. The one
serious VM bug of the late era (map over string arrays) was a caller
violating the stated convention — the model was right; enforcement is code
review of ownership comments. Lift value.c/value.h nearly verbatim.

**Arena + Pratt + parser-level desugar.** Arena-allocated AST (parse errors
longjmp, nothing leaks), a Pratt parser where precedence is one table, and
the desugar strategy above. The lexer is a pure value struct — checkpoint by
copy gave two-token lookahead for free when sigma needed it. Lift arena.c
and the parser skeleton; the grammar is the part you'll rewrite.

**One evaluation funnel.** REPL, batch driver, and browser all pass through
`vm_eval_program`. Every semantic feature (echo, `ans`, suppression) landed
once and appeared on three frontends. Never let a frontend grow its own
evaluation path.

**The environment boundary** (§I above): `n_protected` on the env, backward
lookup, append-over-protected. Small, and it defines the stdlib/workspace
distinction correctly forever.

**Reserved-name space.** User identifiers cannot contain `@`; therefore
`_@e`, `_@c1`, section parameters, and any future compiler temp are
collision-free by construction. Reserve an unwritable character on day one.

**Generated artifacts have generators in the repo.** The builtin reference,
the Emacs mode's name list, and the package worked-example tables are all
produced by `tools/*.py` with `--check` modes wired into `make test`. The
rule that made this necessary: *when generated output misrenders, audit the
generator before the renderer* — both documentation disasters originated in
generation, not rendering.

## III. The verification lattice

Layers, and what each one actually caught:

- **Goldens** (`tests/run.sh`, one fresh session per line): the bulk
  regression net; also the arbiter of "bug fix" in maintenance mode — the
  language is now *defined* as what passes them. Known limit: fresh sessions
  cannot express stateful chains; know this before designing stateful
  features.
- **Verified transcripts** (`verify_manual.py`, persistent session per
  block): the harness for exactly what goldens can't say — `ans` chains,
  working-directory flows. Documentation and stateful testing are the same
  artifact.
- **Executable help examples** (`%=` claims in the doc table): caught the
  hard-coded version string.
- **Worked-example tables** (`gen_package_tables.py --check`): every package
  function's example re-executed forever.
- **doclint**: table structure across all documents; found 55 shattered rows
  in one audit.
- **Rendered-output guards**: grep the *actually rendered* manual for leaked
  escapes — and verify the verifier runs (a stale `exec` made two guards
  dead code since birth; a guard that never fires certifies).
- **ASan on everything**, including fuzz batches: `-O1` matters (setjmp
  clobber bugs hide at `-O0`).
- **Targeted fuzz per grammar change**: 500–900 generated programs mixing
  the new construct with everything; assert clean errors, never crashes.
- **The clean room**: every release ends with tarball → extract → build →
  full suite in a fresh directory. It caught the absolute-path transcript
  and proved generator idempotency. Non-negotiable.
- **The user**: the echo-coupled design made a semantic seam visible at the
  calculator within hours. Instrument for legibility; your user is the top
  layer of the lattice.

## IV. Process

**The release rite** (in order): implement → exercise interactively →
goldens (positive and negative, teaching error messages tested) → fuzz if
grammar changed → suite + ASan → manual section with transcripts captured
*by execution* → regenerate reference/mode/tables via tools → CHANGELOG →
version bump → wasm rebuild (docs and packages are embedded — a stale
bundle serves stale docs) → PDFs → clean room → pull request → merge →
`./deploy.sh` (verify and tag).
Skipping steps is how the dead-`exec` class of bug survives.
(Until 0.1.63 the rite ended "package tarball → clean room → present";
superseded with the tarball itself — see "The repository is the release".)

**Version discipline**: semver; any shipped delta bumps; `git config
tag.sort version:refname` once per clone (v1.10 sorts after v1.9).

**Grep before designing.** Every feature began by reading the code that
exists — and twice the recon changed the design materially (block-expr
scoping made chains a pure desugar; `bi_where`'s 1-arg form was already
`find`, collapsing the rename's cost).

## V. The trap almanac

Paid for once; free forever:

- **Stale binaries.** Rebuild before every test run; a passing stale binary
  is a lie. (Bitten repeatedly.)
- **Display-layer escaping.** repr, JSON tool output, and shell `-c` each
  multiply backslashes. When the bug is bytes, count bytes (`od -c`).
- **Buffered stdout dies with the process; stderr doesn't.** A segfault
  makes successes vanish and errors survive, reordering reality.
- **Make's default goal is the first target.** A mkdir pattern rule silently
  became `make`'s job. Pin `.DEFAULT_GOAL`.
- **Equal mtimes read as up-to-date.** Dependency tests need `sleep` before
  `touch`.
- **Borrowed values in owning pools.** Constant pools release on free;
  retain what you deposit.
- **Shadowing by environment lookup is not immunity.** `let map = 7`
  replaced the binding; `~>` had to mint the primitive, not find it.
- **Names vs slots.** Runtime name lookup cannot see slot-allocated
  parameters; know which regime each identifier class lives in.
- **Time- and path-dependent goldens.** `datestr(today())` fails at
  midnight; `cd` echoes absolute paths. Assert monotone properties;
  suppress environment-dependent echoes.
- **First-occurrence string replacement.** Patterns recur (bp switch vs
  led switch); anchor edits uniquely or verify placement.
- **A registration boundary set mid-registration** truncated half the
  stdlib — including `clear` itself. Boundaries go at the true end.
- **`exec` in test scripts** makes everything after it dead code.
- **Correlated capture and verification.** If the transcript recorder and
  the transcript checker share a harness defect, they certify each other's
  garbage — the manual shipped corrupted output for three releases under a
  green check. Sentinels must be inert (`print`, never an echoing
  expression); when observable state is added to the language, audit every
  instrument that drives a session.

## VI. What to lift, what to re-derive

**Lift nearly verbatim**: `arena.c`; `value.c/.h` (value model, refcounting,
env with boundary); the test-harness family (`tests/run.sh`,
`verify_manual.py`, `run_doclint.py`, the `tools/gen_*.py --check`
pattern); the Makefile (objects, `-MMD -MP`, shared core, separate ASan
tree, pinned default goal); `deploy.sh`'s tag discipline; this file and
LESSONS.md.

**Lift the skeleton, rewrite the flesh**: lexer and Pratt parser; the
chunk/VM shape; the doc-table-drives-everything pattern (help, reference,
completion, editor mode from one source of truth).

**Re-derive against new goals**: the grammar; the type story (a heavier
language likely wants real types — that's the point of building it); the
package/module system (Neutrino's load-into-session is right for a
calculator, wrong for a big language — the parked load-path design is the
starting sketch).

## VII. What the successor should do differently

Honest debts, so they're chosen consciously next time:

- The golden runner's fresh-session-per-line forced stateful tests into the
  manual harness. Design the golden format with an explicit session block
  from day one.
- `@` resolves by name at runtime while parameters live in slots — two
  binding regimes met awkwardly under `~>`. Pick one regime.
- The doc table lives in C string literals; escaping rules cost several
  bugs. Put it in a data file the C build embeds.
- The wasm toolchain is held together with `dpkg --force-depends`; budget
  for a pinned emscripten from the start.
- The catch ledger and design notes were maintained by discipline; the
  successor could lint for them (e.g., refuse release if CHANGELOG lacks
  the version).

---

*The methodology above is the actual product of the Neutrino project; the
language is its first application. Build the heavy one on it.*

### Trap: two-workstation deploys diverge

*SUPERSEDED at 0.1.63 — kept as case law. The resolution below (`merge -s
ours`) was correct only while every release was a full snapshot. A release
is now a commit that reached main through a pull request, so "ours" would
discard other people's merged work: deploy.sh no longer merges at all. On a
rejected push it stops; `git pull --ff-only`, rerun. What survives unchanged
is the last sentence: never `push --force`.*

Deploying from machine A then machine B leaves B's remote ahead of A;
A's next push is rejected as a non-fast-forward. Because every release
is a FULL SNAPSHOT (the tarball is the complete intended state), the
correct resolution is never a content merge: `git merge -s ours
origin/main` records the remote history while keeping the local tree
byte-for-byte, then push. deploy.sh automates this on push failure,
printing the superseded commits. The one hazard: work unique to another
machine that never entered a tarball is discarded by `ours` — the rule
is therefore that nothing lands in the release repo except through a
deploy. Never resolve with `push --force`: it works, erases history, and
teaches a bad reflex.

### Trap: the grep that hid the verdict

v2.19.0 shipped with a red lattice line — "book index: STALE" — because
the release rite's suite step piped make test through a grep for
expected-looking lines and read the survivors as green. The failure
matched no pattern; the pipe swallowed the exit code; the owner's deploy
found it in one honest run. The law: THE SUITE'S VERDICT IS ITS EXIT
CODE. Filters may decorate a green run; they must never stand between a
red one and the eyes. Run make test to a log, test $?, and only then
summarize.

### Delivery names carry the version

*SUPERSEDED at 0.1.63 — kept as case law. Nothing is delivered as a tarball
any more and no session restores from one; work is delivered as a branch and
a pull request, and a session starts from a clone of main. The name that
carries the version is now the tag, vX.Y.Z, which deploy.sh reads from
version.h and refuses to reuse. Old cozy-v*.tar.gz files are history: never
unpack one over the repository.*

Tarballs are named neutrino-vX.Y.Z.tar.gz (and cozy-vX.Y.Z.tar.gz),
never bare neutrino.tar.gz — the owner keeps the full record of
submissions by filename, and the two-workstation deploy taught what
same-named files in a Downloads folder can do. Session restore
therefore globs for the newest: 
    tar xzf "$(ls /mnt/user-data/outputs/neutrino-v*.tar.gz | sort -V | tail -1)" --strip-components=1
The version in the name must equal version.h inside — deploy.sh's
banner is the cross-check.

### The Ubuntu emscripten recipe (Cozy 0.0.14 — the wasm capability, restored)

The container can build the wasm bundle; the path is crooked and now
recorded. Ubuntu 24's emscripten (3.1.6) hard-pins clang-15 and its
node tooling; a third-party nodesource nodejs poisons apt twice over
(its repo signature breaks `apt-get update`, and its package fails the
`nodejs:any` multiarch dep of node-acorn). The sequence that works:
(1) delete /etc/apt/sources.list.d/nodesource.sources, apt-get update;
(2) `apt-get install -y --fix-broken` after a first forced emscripten
install pulls clang-15/llvm-15/lld-15 in — it removes emscripten but
leaves the toolchain; (3) `apt-get download emscripten node-acorn` and
`dpkg -i --force-depends` both (nodejs 22 satisfies the real >= 12
constraint; the pin apt refuses is the multiarch annotation, not the
version); (4) lld-15 + liblld-15 the same way if step 2 missed them;
(5) build with `make wasm-ubuntu` — the target carries the four C23
shims clang-15 needs (nullptr, alignof, typeof, static_assert mapped
to their C11 spellings) and NODE_PATH for the acorn minifier. Verify
by EXECUTION under node (ccall nu_init/nu_eval), never by grepping the
bundle: --embed-file encodes the payload, so absent strings prove
nothing. The old law held both ways here: the stale bundle served
stale docs for ten releases, and the fresh one was proven fresh by
running dualeps and a constrained maximum inside it.

### Trap: strict _POSIX_C_SOURCE on Darwin hides BSD symbols

serve.c compiled for weeks on Linux and died on the Mac at
INADDR_LOOPBACK: _POSIX_C_SOURCE asks Darwin's headers for strict
POSIX, and BSD-heritage names are not POSIX — glibc leaks them anyway,
Apple does not. The Linux container therefore CANNOT catch this class;
the macos CI job is the real acceptance run for any new POSIX-adjacent
code (there is no Apple hardware in the project any more: push, and
read the macos job before merging). Fix order: a guarded fallback #define for eternal
constants; _DARWIN_C_SOURCE alongside when BSD APIs are genuinely
needed; never just deleting the strict macro.

### The PDFs are release artifacts: rebuild them in the rite

The books' PDFs went stale for 28 releases (0.0.22 -> 0.0.50) because
`make pdfs` lives outside `make test` (TeX is environment-dependent, so
a suite gate would rot into a dead guard) and the operator's release
sequence forgot it. The owner caught it by READING the PDF. Discipline,
not machinery: every release that touches MANUAL.md, BOOK.md, or
PACKAGES.md runs `make pdfs`, then the audit habit — stat all three,
and pdftotext-grep one marker of the new content. The wasm bundle and
the PDFs are the two derived artifacts with no automatic staleness
check; both burned us once; both are now named here.

### The demo IS the book (one truth, mechanized)

Ruled by the owner at 0.0.52: the demo and the book of examples contain
exactly the same examples, forever. Enforcement is structural, not
disciplinary: packages/demo.cz is GENERATED by tools/gen_demo.py from
BOOK.md — chapters become sections, **Problem** transcripts become
replayable steps (demo() menu, demo(k) section, Enter advances,
demo(0) plays all) — and the generator's --check lives in make test.
Editing the book regenerates the demo; editing the demo is impossible.
Two exclusions by rule, stated in the generator: workspace-surgery
problems (clear/keep) would destroy the demo's own session, so they
stay book-only. State the demo maintains that eval() does not: ans
after each echoed value, and format(6) at each problem boundary,
because book transcripts are fresh sessions and the demo is one long
one. Found while building: the old hand-written demo still opened with
a NEUTRINO banner — hand-maintained parallels rot; generated ones
cannot.

### Trap: deploy.sh improvements apply one release late

*SUPERSEDED at 0.1.63 — the hazard is gone with its cause: deploy.sh no
longer writes to the tree, so it cannot replace itself, and the re-exec from
a temp copy was removed. The corollary in the last sentence stands for any
rite that does update its own tool.*

deploy.sh untars the new tree over the repo — including over itself.
Bash keeps reading the old inode, so the release that SHIPS a deploy
improvement is still deployed BY the previous script: v0.1.1 shipped
backend autodetection and was itself built plain-tier0 by v0.1.0's
steps. The fix is structural: deploy.sh re-execs from a temp copy of
itself before touching the tree, so the running script is never the
one being replaced. Corollary for any self-updating rite: the step
that replaces the tool must not be executed by the tool being
replaced.

### Trap: macOS GNU make is from 2006

Apple froze GNU make at 3.81 (GPLv3), and 3.81 treats a '#' inside a
function invocation as a comment start — an ifeq whose $(shell ...)
echoes '#include <...>' dies as "invalid syntax in conditional" on
every Mac while passing on any modern Linux make. Probe headers with
-include instead ($(CC) -E -xc -include hdr.h /dev/null), which needs
no hash. General law: Makefile code must parse under make 3.81 until
Apple relents; anything version-sensitive belongs in shell scripts.
Sequel, same reunion: Homebrew on Apple Silicon installs under
/opt/homebrew, which clang does NOT search by default — a probe (or
build) without -I$(brew --prefix)/include reports a brewed library as
absent. Every darwin probe and its build must share the brew include
and lib paths; readline had this treatment from birth, nlopt learned
it at 0.1.12.

### Trap: the committed object file crosses an ocean and a platform

deploy.sh built, tested, then committed the tree WITH build/ — so a
Mac deploy pushed Mach-O objects into git. A fresh Linux clone then
checked every file out with the same mtimes, make read arena.o as
up-to-date beside arena.c (the equal-mtimes law, third costume),
skipped the compile, and fed Apple machine code to GNU ld: "file
format not recognized," with the tell being the MISSING compile line
in the build log. Laws: build artifacts never enter the repo
(.gitignore build/ and the binaries; deploy cleans before git add and
evicts previously-committed artifacts with git rm --cached); and when
a link fails strangely, first read the build log for the object that
was never compiled. Remedy on any poisoned clone: make clean.
(Since 0.1.63 deploy.sh commits nothing at all, so .gitignore is the whole
of this guard — and deploy refuses a tree with untracked files.)

### Trap: two configurations, one object tree (fourth costume)

0.1.54: make install (openblas+nlopt) then a plain make test (tier0)
died on "undefined reference to nlopt_create". Both builds wrote
build/obj/; eval.o compiled with -DCOZY_NLOPT was newer than eval.c, so
tier0 reused it and linked without -lnlopt. Timestamps cannot see flags.
Law (0.1.55): every configuration gets its own object tree
(build/obj-BACKEND-OPTIM), every tree a flags stamp (CC + CFLAGS, its
mtime moved only when the content changes), and the binaries a link
stamp. Anything that changes what a .o means must be in a stamp or in
the directory name — never only in a command-line variable.

### Recipe drift: Ubuntu 24's time64 renames

The emscripten recipe's clang-15 runtime libs now carry t64 suffixes:
libclang-cpp15t64 and libllvm15t64 (bare libclang-cpp15/libllvm15 have
no candidate). Symptom: clang-15 dies loading libclang-cpp.so.15 or
libLLVM-15.so.1 after a fresh container restore. Download the t64
names, force-dpkg, ldconfig. The recipe's node side has the same
drift: nodejs 18 + libnode109 + libcares2 + libuv1t64 + libnghttp2-14
+ node-cjs-module-lexer + node-undici + node-busboy (node aborts with
"Cannot load externalized builtin" until the last three are in).

### The heritage refresh rule

When Neutrino's PLAYBOOK/LESSONS gain entries, the next Cozy cut
carries them over — the two-paths-confession law and the rite-halt
law arrived with the 2.29-2.33 harvest (0.1.14-0.1.16). Heritage
files are part of the sync list, not an afterthought: the case law is
transferred knowledge exactly like the code.

### The rite, mechanized; the toolchain, pinned (audit items 5-6)

.github/workflows/ci.yml runs the full suite on every push: Linux
(tier0, openblas+nlopt, ASan, an install smoke) and macOS
(accelerate+nlopt) — the Mac acceptance layer is a robot in GitHub's
basement. Since 0.1.53 it is the ONLY Mac: the owner has no Apple
hardware, so anything macOS-specific (a terminal quirk, a header, a
timing) is checked by the macos job or not at all — write the check as
a test that runs there. The Linux job installs Playwright and sets
COZY_REQUIRE_BROWSER, so the browser tests (both playground engines,
the browser/terminal parity screen, the nowcast page) fail CI instead
of skipping. tools/wasm.Dockerfile
freezes the Ubuntu emscripten recipe (clang-15 chain, node + its
externalized builtins) as an image; make wasm-docker builds the bundle
through it, ending the per-reset re-derivation tax. The Dockerfile's
package list is the almanac recipe verbatim; its sanity line (emcc +
node versions) verifies the toolchain at image-build time.

Since 0.1.91 a fourth job, refs, runs `make refs` on both Linux backends
with COZY_REQUIRE_REFS set: every tests/ref_*.py against numpy, scipy,
pandas, sympy and ArviZ at the versions in tests/requirements-refs.txt,
and against Dynare 6 from Ubuntu's archive. Before that the reference
scripts ran when somebody remembered to run them, on a machine that
happened to have what they import, and three of them had never run in
the sessions that wrote the later releases. The same job runs `make
bench` on each backend. It cannot fail on speed there (a shared runner),
only on a case that no longer runs; `make test` runs every case once for
the same reason. In the rite, "reference scripts on both backends" is now
`make refs` after each build, and a change that could move a timing is
bracketed by `make bench` before and after on one machine.

### Installed vs development paths: one law

make install (PREFIX ?= ~/.local) installs bin/cozy, bin/cozy-workbench,
share/cozy/{packages,data,docs}, and man1/cozy.1. Every asset lookup —
load(), ls(), packeur, readtable's data files, the workbench's docs —
resolves: as given, then beside the binary, then exe_dir()/../share/cozy.
The dev tree always wins when present because its candidates are tried
first. Writes never resolve: they stay literal.

### The wasm rite

make test-wasm compiles vmtest itself to WebAssembly for node
(NODERAWFS so the engine reads the repo's own files; SINGLE_FILE so
emscripten 3.1's loader never hits modern node's fetch(); a one-line
stub stands in for the browser pause latch) and runs the ENTIRE golden
suite through it. Goldens whose first line is "# native-only" are
skipped (packeur declines in the browser by design). The browser build
is thereby conformance-tested, not assumed — 1161 goldens on the first
run, and the vendored NLopt landed under it. Law: a build that ships
to users takes the suite; "it compiles" was never the bar.

### The repository is the release (0.1.63)

The source of truth is main on GitHub. Nothing else is: not a tarball, not
a session's working directory, not a checkout on one of the owner's
machines. The path of a change, in order: a clone of main → a branch → the
rite (suite, ASan, the wasm rite, the bundle rebuilt) → a pull request, on
which CI repeats the suite on Linux, macOS and wasm → the owner merges →
on any machine, `git pull --ff-only && ./deploy.sh`, which builds with that
machine's best backends, runs the suite and the sanitizers, and tags
vX.Y.Z from version.h.

deploy.sh therefore only reads and names. It refuses unless the checkout is
on main, clean (untracked files count), not missing anything from
origin/main, labelled (CHANGELOG's top entry is version.h's version) and
untagged; after the suite it refuses again if the suite changed the tree,
because then what passed is not the commit. It pushes main only as a
fast-forward and never merges. tests/run_deploy.sh (in make test) runs the
real script against a scratch repository and a scratch remote and fires
every one of those refusals, including the two that must never be "fixed":
a remote that moved is not overwritten, and a rejected tag is not left
behind locally.

Two laws. A version is released when its tag exists, and a tag is made
only by deploy.sh on a tree that just passed. And a release tool may read
the tree it certifies but must not write it — a tool that edits what it is
about to stamp is certifying its own output.

### Trap: the warning that follows the register allocator (0.1.70)

0.1.69 passed CI and would not build on the owner's X1: `eval.c: variable
'tmp' might be clobbered by 'longjmp'` in matmul_boxed, fatal under
-Werror. -Wclobbered (part of GCC's -Wextra) is computed after register
allocation: it names a local that is live across a setjmp and happens to
have landed in a register. Its verdict is therefore a property of the
compiler version and the -O level, not of the source. Measured: at -O2,
GCC 13 and 14 name nothing; at -O1 and -Os both name `st` in vm_take, GCC
14 also `m` in bi_demean, and neither names `tmp`; GCC 15.2 (the X1's)
names `tmp` at -O2. All three
are assigned before their setjmp and never after, which C defines (only a
non-volatile local CHANGED between setjmp and longjmp is indeterminate).
The setjmp bugs this project did have (LESSONS, four of them) were of the
other kind: assigned after the setjmp, read in the handler.

Laws. (1) In the guard idiom everything the handler reads is volatile:
`Value *volatile tmp` (the pointer is volatile, so the word goes after the
star) beside `volatile size_t done`. (2) A warning whose verdict depends
on the register allocator is not an error: -Wno-error=clobbered, where the
compiler has it. Clang does not and refuses the flag under -Werror, so the
Makefile probes for it — any compiler-specific flag gets a probe. (3) CI
builds with GCC 15 and with the newest GCC (the gcc-latest job, images
gcc:15 and gcc:latest), because the owner's machines run distributions
ahead of the runner's. Remedy on a
machine that meets a new warning before CI does: make WERROR=.

### Trap: the polite skip that needed the tool to say so (0.1.70)

The browser tests skip when Playwright is absent, and said so in their
first lines of JavaScript. The recipe ran them as `node tests/...js`. On
the owner's X1, which has no node, `./deploy.sh` passed 2381 goldens and
every other check and then died: "make: node: No such file or directory".
The skip was written inside the thing that could not start. CI never saw
it: every runner has node. (Same shape as the emacs drift check, 0.0.12:
that one was dead where emacs was missing; this one was fatal.)

Laws. (1) The suite requires bash, sh, python3 and timeout, and nothing
else by name. An optional tool is reached through a script that looks for
it first (tests/run_browser.sh, tests/run_emacs.sh) and decides: skip, or
fail where the environment says the tool is required. (2) The rule is
checked, not remembered: tools/check_suite_tools.py reads the test recipe
and refuses any other program name, and runs the wrapper with an empty
PATH for both verdicts. (3) A skip is tested where the thing is missing;
"it skips politely" claimed from a machine that has the tool is a guess.

### Trap: the union read through the wrong member (0.1.72)

`let x = [1.5, 2]; x[1] = true` left 4.94066e-324 in x: neither 0 nor 1,
equal to nothing. A Value is a tagged union; arr_set and as_double ended
in an else-arm that read the double whatever the tag said, so a Bool came
back as its one byte in the low end of a double, a record as its pointer.
No crash, no sanitizer report, no failing golden in 2554: the code
answered. The same arm had been met once before (Bool times Float, fixed
at 0.1.69 as a side effect) and was fixed there, at the one caller.

Laws. (1) A function that reads a union is TOTAL over the tag: every kind
has an arm, and the arm for "cannot be" returns something defined (nan),
never whatever the bytes are. (2) A class of bug that answers instead of
crashing is found by making it crash: build with the wrong-kind arms
turned into abort() (COZY_KIND_TRAP, on in the sanitizer build) and call
everything with every kind (tests/run_kinds.py, in make test-asan). Read
the code afterwards. (3) Fix the floor and the gates both: the floor so
that the next forgotten gate is a wrong number and not memory, the gates
so that the language says no where it means no. (4) Run a new detector
against the release that had the bug before trusting its silence on the
one that does not: it flagged 518 expressions on 0.1.71.

### Trap: allocate, then discover the argument is wrong (0.1.73)

quantile("ab", [1, 2, 3]) refused, correctly, and left its result array
behind; so did var, std, median, cov, corr, diff, hdual, betainc and the
matrix power on a refused argument. Each allocated a buffer or a result
and then converted the argument element by element in a loop whose
conversion could raise; the longjmp skipped the free. The sanitizer suite
would have said so, had any golden made one of these calls. None did: a
refusal gets a golden when someone thinks of it, and nobody thinks of
var of a string array.

Laws. (1) Validate, then allocate. Every raise that depends only on the
arguments goes before the first malloc; an array has one element kind, so
"is every element acceptable" is one test on the array, not a loop. A
function written this way needs no cleanup path at all. (2) A comment is
not a check: "element kinds already vetted" stood above an unvetted loop.
If a loop cannot raise, the line that makes it so is code.
(3) The error paths are tested by calling things wrongly, in bulk, under
the leak detector: tests/run_kinds.py makes 118680 calls, most of them
refused, in make test-asan. (4) Widen a sweep's inputs before trusting
its silence: with vectors only it found eight builtins; with matrices,
empties and 1e300 it found two more and five defects of other kinds.
(5) Read the output of the thing you are fixing: diff of two dates had
been printing 1970-02-01 for "31 days", and no tool objects to that.

### Trap: the helper that was everybody's global (0.1.74)

let dist_pi = 3; norm.pdf(0, 0, 1) answered 0.408248. No error, no
warning: dist.cz kept its pi in a global called dist_pi, a package's
functions looked their names up in the workspace at call time, and the
workspace now said 3. The same door let keep("norm") strand norm.cdf,
and let load("dist") overwrite a user's variable. Design entry 7 had
weighed this and chosen a convention (prefix the helpers); the owner
found it from the other side, as 147 lines of who.

Laws. (1) A convention that keeps two parties' names apart is not a
mechanism, and the failure it permits is silent: the prefix made a
collision unlikely, and made nobody look. Where one party's names can
change the other's arithmetic, separate the tables (entry 40: a package's
names are its own). (2) Complaints about clutter are reports about scope.
"The listing is unwieldy" was the visible half of "these are all your
globals"; ask what else can reach what is listed. (3) An error that waits
for a call is found only where there is a golden. The first rule of
entry 40 turned a workspace read into an error at call time; the link
check turned it into an error at load, in every function, and settled in
one run what a suite could only sample. If the compiler already knows a
fact (which names are globals), ask it; do not wait for execution to
stumble on it. (4) Before overriding a recorded decision, run its losing
case: three lines of transcript did what an argument about namespaces
would not have. Then record the override as an override. (5) When a
change hides names, grep the documents and the tests for them first:
the book used two helpers as if they were public, seventeen goldens
called helpers, and lookfor advertised names nobody could call any more.

(0.1.75, the same trap from its other side.) Hiding the helpers' names was
half of it: help and the error trace went on printing them, so the day
after 0.1.74 the owner was shown dist_norm_pdf and could type only
norm.pdf. Law (6): when a name stops being usable somewhere, list every
place the program PRINTS a function's name — not only where it reads one —
and make each ask the same question. Three had been fixed as their tests
failed (lookfor, the hints, help's provenance line); two had no test that
named them (help's header, the trace), and a surface without a test is
found by the user. Law (7): watch what the user types before he finds the
right form. help norm, help dist, help dist_norm, help dist.norm: four
attempts are four votes for a syntax.

### Trap: the third reader, and the check that could not see nan (0.1.76)

svd(["a", "b"]).S answered [1.3e14]. as_cplx ended "else the Int member":
a String came back as its pointer. 0.1.72 had found exactly this in
as_double and arr_set, fixed both, built a detector for the class (abort in
the wrong-kind arm, call everything with every kind) and written "the two
places" above it. There were three. The detector was silent about the
third for four releases because the third had no arm to abort in.

The same week, the reference script for nullspace reported "A N = 0: ok,
worst 2.7e-16" for a matrix N that was nan in every entry. It kept a running
worst with max(w, x), and max(w, nan) is w.

Laws. (1) When a bug is in "the function that reads X", list every function
that reads X before writing how many there are: grep for the union's
members, not for the name of the one that failed. (2) A detector is silent
where it was not installed, and that silence reads as a pass. After fixing
a member of a class, take the fix out again and watch the detector fire;
if it does not, it does not cover that member (done here: with to_cplx's
gate removed the sweep names every decomposition). (3) A comparison that
accumulates with max or min, or tests "error > tolerance", passes nan. A
checker's first test is: feed it nan. Write the test so that only a good
value passes ("not (x <= tol)" fails nan; "x > tol" does not). (4) A new
function is a new caller of old code, with inputs the old callers never
sent. nullspace pads a matrix with zero rows, and the SVD kernel under it
had returned nan for such matrices since its convergence test went in;
svd's own goldens never had one. Run the reference for the new function
before believing the old one under it.

### Trap: the fast algorithm that could not add (0.1.78)

fft([1, 2, 3])[1] printed 6+1.11022e-16i. Nothing was wrong: Bluestein's
algorithm computes every entry, the first included, as a convolution of
rounded chirps, and 1e-16 is its accuracy. But the first entry of a
transform is the sum of the data, the user knows what 1 + 2 + 3 is, and the
reference script, which compares to 1e-13, said "ok" throughout. A second
one sat beside it: cos(pi/2) is 6e-17, so fft([0, 1, 0, 0]) had dust where
the answer is -1i, and how much dust depends on the libm.

Laws. (1) A tolerance check passes answers that a person reading the screen
will call wrong. For anything whose small cases have exact answers, write
the small cases as goldens and look at them printed, before the reference
script and whatever it says. (2) Where the mathematics gives an exact value
(a root of unity on an axis, a sum of integers), write the exact value in
the code instead of computing it; the fast path earns its keep at sizes
where nobody can check by eye (here: the direct sum under 128 points, and
exact roots at 0, n/4, n/2, 3n/4).

### Trap: converged, at a point that was not a root (0.1.79)

fsolve(fn x -> sqrt(x) + 1, 4) answered {x = 0, fx = 1, converged = true}.
The draft had two convergence tests: |f| small, or the Newton step
negligible ("x is right to 13 digits"). At x = 0 the derivative of sqrt is
infinite, the Newton step -f / inf is exactly zero, and the second test
passed with f = 1. The reference script (nine standard systems, 22 runs,
all agreeing with MINPACK) did not have a function with a vertical tangent
in it. A documentation example did, by accident, while its output was being
generated for the manual.

The same hour: the fifth reader. as_hdual ended "else the Int member", and
hypot(hdual, dual) returned 4.6e18 for 5. The 0.1.76 trap is called "the
third reader" and its first law is to list every function that reads the
union before saying how many there are. as_dual and as_hdual were not on
the list made then.

Laws. (1) A convergence test must be a statement about the thing asked for.
"f is zero (to a tolerance, or to rounding against its own terms)" is one.
"The iteration has stopped moving" is not: iterations stop for many
reasons, and a solver that says "converged" for any of them is wrong in the
way that costs the user most. Every exit that is not the first kind reports
failure. (2) A reference suite of standard problems tests what the standard
problems have. After it passes, try the functions it lacks on purpose: no
root at all, a root at a pole of the derivative, a domain with an edge, an
answer at 0, an answer at 1e8. (3) Generating the documentation's
transcripts is a test run by someone who is not thinking like the
implementer. Read every output as a user would before pasting it; two bugs
in this release were found there and nowhere else (this one, and a complex
trial point that ended the solve). (4) "Fixed all of them" needs the grep
shown, not the count remembered: as_double, as_cplx, arr_set, as_dual,
as_hdual. The kind sweep now reaches the last two through as_double.

### Trap: the hypothesis written down as a finding (0.1.79)

A draft of KNOWN_LIMITATIONS said that on a stiff problem given to ode45
"the whole sequence of steps differs" between platforms, because step
control at the stability limit is chaotic. It read well and was never run.
Run: Cozy and SciPy take 9066 steps each on that problem, and 63410
evaluations each. The sentence was deleted. A second one in the same
paragraph ("step sizes move in their 6th to 11th digit") was half measured
and was replaced by the measurement.

Law. The house law says verify before asserting; the place it gets broken
is the explanatory sentence, the "because" added to a limitation to make it
sound understood. An explanation is a claim. If it has not been measured,
it is marked as a guess or it is cut.

### Trap: the tidy-up that cost a factor of 400 (0.1.80)

groupby on 200000 rows in 5000 groups took 0.09 s. Then a field holding a
plain value had to count as a one-row column, so every column read became
tb_get(t, name) = [getfield(t, name)]: correct, three lines, goldens
unchanged, pandas reference unchanged. The same groupby took 43 s. The
bracket copies the column, and the read sat inside the per-group loop:
5000 groups x 3 columns x 200000 rows. It was seen only because the timing
script was run again for the design note's numbers.

Laws. (1) Goldens and references prove a refactor kept the ANSWERS. They
say nothing about time. If a release note quotes a timing, the timing
script is part of the rite: run it after the last change, not after the
first working version. (2) In Cozy an expression that looks like a
reference can be a copy ([v], 1.0 * v, v'). Inside a loop over groups,
rows or steps, anything that touches a whole column is hoisted or it is a
bug. Normalize once at the door (tb_shape returns the checked table), then
only index.

### Trap: every test passes on no elements (0.1.80)

"Is this column made of strings?" was try(c + ""), numbers try(1.0 * c),
Bools try(c & true). On an empty column all three succeed: an operation
over no elements has nothing to refuse. An empty table (a filter that
matched nothing) was therefore a table of Bool-string-number columns, and
groupby called int() on strings. The fix asks a question an empty array
still answers: can one more element of that kind be concatenated under it
([c; ""])? A matrix does not mix kinds, and an empty one keeps its kind.

Law. A property test built from "this operation does not fail" is
vacuously true on empty input. Every such predicate gets a zero-length case
in its goldens, of each kind, before it is used for a decision.

### Trap: converged, on the wrong set (0.1.82)

eigs of a 22 x 22 grid Laplacian returned five eigenvalues with residuals
of 1e-11 and converged = true, and one of the five largest was missing: a
smaller one stood in its place. Every pair returned was an eigenpair. The
grid's eigenvalues come in equal pairs, a Krylov space grown from one
vector contains one vector of each eigenspace, and the iteration had
converged, honestly, on what that space could see.

The first reference check did not catch it: it compared each returned
value with the nearest true eigenvalue. The second did: it compared the
SETS, each way. 0.1.79's trap was "converged, at a point that was not a
root". This is its sibling: every element of the answer is right and the
answer is wrong.

Laws. (1) Check what was asked for, not what was returned. "Are these
eigenvalues?" passes; "are these the five largest?" fails. A reference
comparison of a selection problem is two-sided: nothing returned that
should not be, and nothing missing that should be. (2) An iteration's
convergence test sees only the subspace the iteration has explored. Before
"converged" is reported for a problem whose answer is a SELECTION (the
largest, the nearest, the first), give the method a direction it has not
seen and require that the selection does not change. It costs a second
pass. Charge it. (3) Test matrices with structure the method is blind to:
repeated eigenvalues, a start vector orthogonal to an eigenvector, a
spectrum symmetric about zero. Random matrices have none of these, which
is why the random ones all passed.

### Trap: the pipe somebody else was holding (0.1.83)

pmap stops the workers that are past a raise. It killed them, and then
waited three seconds: the worker had been inside system("sleep 3"), the
shell had inherited the worker's end of the result pipe, and the parent
was reading that pipe to its end. The worker was dead; its end of the pipe
was not closed until the shell was.

Laws. (1) End-of-file on a pipe means every holder has closed it, not that
the process you were talking to has gone. Do not wait for end-of-file from
a process you have killed: close your end. (2) A descriptor a child should
not hand on is close-on-exec from the moment it exists. (3) "Stopped" is
tested with a clock: the golden that caught this asked not only for the
error but that it came in under two seconds.

### Trap: two paths to one answer, and the order they find trouble in (0.1.83)

pmap has a forked path and a sequential one (the browser). On [5, 1] with
a function whose first result is refused (a matrix) and whose second call
raises, the forked path reported the raise and the sequential path the
refusal: the forked parent had every call's outcome before it looked at
any result. Each message was true. They were different programs.

The native goldens could not see it, there being one path natively; the
wasm suite ran the same file down the other and did. Then a generated
comparison against map found a third ordering, in map itself.

Laws. (1) Where one function has two implementations, the same goldens
run through both, and neither path gets a file of its own except for what
only it can do. (2) "The same answer" includes which error, when there are
two to choose from. Take results in the order the simple implementation
would have met them. (3) The reference for a parallel map is the map:
generate the cases, compare the transcripts.

### Trap: "0 of 0 verified" (0.1.84)

`make test` printed "examples: 0 of 0 verified" on every run, for many
releases, and passed. The script that checks each builtin's help example
looked for the table in eval.c; the table had moved to doc/builtins.tsv.
Nothing failed, because nothing was checked. Two new examples with
invented answers (written before the function was run) would have shipped;
one old example had never worked.

This is "every test passes on no elements" (0.1.80) again, and it was
printed on the screen each time. Twice more in this same release a new
test script passed in under a second because its sessions had all died of
one parse error and "all equal" was true of the corpses.

Laws. (1) A checker that can check nothing must fail when it does: every
script that counts what it verified has a floor under the count, and every
generated comparison a floor under each kind of case it claims to cover
(raises, refusals), so that a generator which stopped producing them is
an error. (2) A new test's first run is not evidence. Break the thing it
tests and see it fail, before believing it; a pass that takes no time is
a reason to look, not a result. (3) Read the summary lines of the suite
once per release, all of them. "0 of 0" was never hidden.

### Trap: the result that changed kind on the way back in (0.1.84)

Tensors have three axes or more; whatever has two comes back as a
matrix. The portfolio moment of ONE asset is a 1x1x1 tensor, contracted
with the weights to 1x1, and the next contraction named axis 2 of that —
of an array which, being 1x1, the function took for a vector with one
axis. The general code was right for every n but 1.

Law. Where a result of one kind is handed back as another (a tensor as a
matrix, a 1x1 matrix as a number, a table of one row as a record), the
way back in must accept it under the name it left with. Test the chain,
not the call, and test it at the smallest size: extents of 1 are where
two readings of one value part company.

### Trap: a difference from zero, divided by zero (0.1.85)

The reverse-mode reference compared two gradients by relative error and
reported a disagreement of 1e-4 on demean(x). Both gradients were zero to
rounding (1e-16 and 3e-16): the sum of a demeaned vector does not depend on
x. A relative error with the reference in the denominator is noise over
noise when the true answer is nothing.

Law. A comparison of computed numbers needs a scale that comes from the
problem (the size of the operands), not from the answer. State the measure
as |a - b| <= rel * scale + abs, with both terms chosen, and include in
the generated cases some whose true answer is exactly zero: they are the
ones that test the measure.

### Trap: the question asked by trying (0.1.88)

Before kind(x) existed, eigs asked "is A sparse?" by trying A + 0: adding
a number to a sparse matrix is refused. So is adding one to a Bool, a
string, a record and a function. Each of those was taken for a sparse
matrix and failed three calls later, in lu, under a message about sigma
being an eigenvalue. table.cz asked "is this a column of numbers?" by
trying to put 1.5 under it, which is also refused for a row and for a
0x0 empty: the test answered for shape as well as kind.

Law. A try answers "did this operation fail?", and an operation fails for
every reason it has. Use it for the operation whose result is wanted, and
report its own message. To learn what a value is, ask (kind, elt). When a
predicate is built from a failure anyway, run it on one value of every
kind, shape and emptiness and read the whole table: the surprises are in
the rows nobody was thinking of.

### Trap: an optimization level is per file, and so is its stamp (0.1.88)

-O3 was measured file by file before it was adopted: on every file it
made the interpreter's loop 28% slower and sort nearly twice as slow,
while the dense kernels gained up to 1.8 times. The flag went on one
object by a target-specific variable. Objects depend on the flags stamp,
not on the Makefile, and the stamp recorded only the global flags: an
existing tree would have kept its old kernel object and reported nothing.

Law. A flag that changes what an object is belongs in the stamp that
object depends on. After changing how something is built, build from a
tree made by the PREVIOUS version and read the compile lines. And a
timing that moves between two binaries is not a difference until the
same binary has been seen to hold still: sort gave 19.7 and 26.7 ms from
both builds, run to run.

### Trap: the limitation nobody ran (0.1.89)

KNOWN_LIMITATIONS.md said a rank-deficient system "raises rather than
returning a pseudoinverse solution". It did not raise. A constant and a
dummy for each group, five rows, gave coefficients of -3.3e16, 3.3e16,
3.3e16 and no message: the test for dependence was `r == 0.0`, and a
column that is exactly a combination of the others leaves 1e-16 after
elimination, not 0. The sentence described the intention. The same file
said getfield, setfield and strfind did not exist, six months after all
three shipped.

Every transcript, docstring and help example in this project is executed.
The limitations file was the one document that was not, because it is
prose about what does not work, and that read as nothing to run.

Laws. (1) A test for exact zero on a computed quantity is a test for luck.
Rank, singularity and dependence are decided against a scale that comes
from the problem (here the column's own length), with the constant
measured on generated cases of both kinds and the margin on each side
written down. (2) "It is refused" and "it is not supported" are claims
about behaviour like any other: each gets a line in a golden file
(tests/122_limits.test), so that it fails when it stops being true and
cannot be written when it never was. (3) A document inherited from another
project is run against this one before it is believed, entry by entry.
(4) When a claimed refusal is checked, check it with the input a user
would bring, not the one the code was written for: `[1, 2; 2, 4] \ b`
(exact in binary) was refused all along; the dummy-variable trap was not.

### Trap: the errors that cancelled on one backend (0.1.90)

The first derivative of det is det(A) inv(A)' (the cofactor matrix). Near
a singular matrix det is tiny and the inverse huge, each wrong by a
relative cond * eps; measured against exact arithmetic the product was
right to 1e-15 at every condition number. So only the second derivative,
which measurably was not, was sent to the slower SVD form. That was on the
built-in kernels, where det and the solve are the same elimination and
make the same error, which divides out. OpenBLAS computes det from a
factorization of A and solves from one of A': the same matrices gave
7e-7, and at an exactly singular one, garbage. Nothing in the goldens
moved; the reference script, run on the second backend, said so.

Laws. (1) "Their errors are the same error" is a property of two pieces of
code, not of two mathematical quantities. If an accuracy depends on it,
either compute both from one factorization or do not depend on it. (2) A
numerical property measured on one backend is a fact about that backend.
The reference scripts run on every backend before the claim is written
down, and the claim names the backend where it was true. (3) Choose test
matrices that separate the method from the problem: with singular values
spaced geometrically two formulas lost digits at the same rate and looked
equally good, because the answer itself was that sensitive. One small
singular value among ones of size 1 told them apart at once.

### Trap: the branch the tests never took (0.1.90)

The singular branch of det's derivative was tested on exactly singular
matrices: products of small integer factors, rank n - 1. With the sign of
the SVD deliberately broken, the second derivative failed and the first
did not. Elimination on those matrices leaves a pivot of 1e-17, not 0;
det came back 1e-16, "not singular", and the first-order code took the
ordinary branch every time. The branch written for singular matrices had
never run.

Laws. (1) A branch is tested when a planted defect IN THAT BRANCH fails the
suite. Plant one for each branch; a pass tells you the tests go elsewhere.
(2) "Exactly singular" in mathematics is not "exactly zero pivot" in
floating point (the same lesson as 0.1.89's rank test, from the other
side). To reach code guarded by `== 0.0`, build the input so that the
zero is exact under any order of arithmetic: a zero row, two equal
columns.

### Trap: the sweep that started answering (0.1.90)

tests/ref_tape.py runs every builtin on a handful of operands in both
modes and requires agreement. One operand is x * x', which is singular.
While \ and inv refused duals this did not matter. The day they answered,
the sweep reported two disagreements of 17 and 0.4, and a third of 5e-10
on OpenBLAS: both modes were differentiating numbers of size 1e16 that
elimination had made of a singular system, or the cancellation noise of a
determinant that is identically zero. The rules were right. The inputs
had been chosen when nothing could go wrong with them.

Law. When a function goes from refusing to answering, every generated
test that fed it something unsuitable becomes a comparison of garbage.
Before reading its failures as bugs, and before waving them away as
noise, say for each what the true answer is (here: none, and zero) and
make the test say it: counted, named, capped, not silently skipped.

### Trap: the reference that only printed (0.1.91)

Eighteen scripts in tests/ are called references. Fifteen drive Cozy,
compare, and exit non-zero on a disagreement. Three (ref_dsge, ref_dsge2,
ref_occbin) did something else: they ran sympy or Dynare and printed
numbers, which somebody then typed into a golden file as literals. They
had no verdict because they had nothing to compare. Put into CI as they
were, they would have passed for as long as Python could start. And one
set of literals had no script behind it at all: the second-order solution
of the 28-variable model in 78_dsge2.test was computed with Dynare once,
at 0.1.34, by hand.

What a printing reference can check is the link nobody was checking: that
the literals in the golden file are numbers the reference still produces.
tests/refpins.py reads every literal of eight or more digits out of the
golden file and looks for each in the reference's output (478 across the
three files, 20 of them rounding dust that is counted and not looked up;
the worst gap is 4.5e-9 relative, on a literal written with eight
digits). The 28-variable model is now generated in
Dynare's language from the Cozy fixture, and Dynare 6.0 gives the pinned
numbers to 2.5e-10. Six planted defects: one digit of one literal, one
parameter of the reference, ten lines deleted from a golden file, a
reader that finds no literals, a literal off in the sixth digit, and the
tolerance narrowed to nothing. Each fails.

The job's own first run failed, usefully: `make && make refs` built
./cozy, and ref_pmap drives ./vmtest, which only `make test` had ever
built for it. On the machine where the target was written both binaries
were always there. `refs` now depends on both.

Laws. (1) Before a script goes into CI, ask what would make it fail. If
the answer is "an exception", it is not yet a check. (2) A number typed
into a test from another program's output needs a machine that can find
it there again; otherwise the test pins a memory.

### Trap: the speed-up that outlived its kernels (0.1.91)

MANUAL.md said `eig(rand(300))` was "~158x faster" with OpenBLAS than on
the built-in kernels. It was, once. The built-in kernels were rewritten
and then compiled at -O3 (0.1.88), and the sentence stayed. Measured for
the first benchmark baseline: 7.8 times. The README, corrected by hand at
0.1.88, had the right two numbers and no way to stay right.

Law. A timing in prose is a claim with a date. Give it a source that can
be re-run (bench/cases.txt, bench/baseline.json) and quote from there, or
do not quote it.

### Trap: the benchmark that timed the neighbours (0.1.91)

The benchmark took the least of seven samples of each case, on the usual
argument that noise only adds. Recording the same build twice gave 6.4 ms
and 4.2 ms for one case: a million-element `a .* b + 2 * a - b`, three
8 MB vectors streamed through. Taking the least over three processes back
to back did not help, and neither did three passes through the whole
list, seventeen seconds apart: a later comparison still read 1.58. Run by
itself fourteen times, two seconds apart, the case read 4.2 ms four
times, then 5.3, 5.3, 5.3, 6.7, 6.7, then 4.2 five times, with 11,950
page faults in every run. Nothing in the process differed. The machine is
shared, and a case bound by memory traffic was measuring who else was
using the memory bus, in stretches longer than any repetition could
outlast.

The four whole-array cases now run on 20,000 elements, which stay in the
cache, and the passes through the list are kept. Five comparisons in a
row then stayed within 1.15 for every case.

Laws. (1) "Take the minimum" removes only the noise that is shorter than
the spacing of the samples. Before adding repetitions, find out what the
disturbance is: here a count of page faults settled in one run that it
was not the program. (2) A benchmark for a program should be sized so
that the program is what it times. (3) Choose the threshold after
measuring the spread (1.5, from 1.15), not before.

### Trap: the threshold with a tail (0.1.92)

"Refuse a matrix that is singular to rounding" needs a number and a line.
The first number was the smallest pivot over the size of its column, and
on a few hundred matrices singular before rounding it sat far below the
line. On forty thousand, 0.3% were above it, the worst by a factor of
750. The second number was the diagonal of R, which was
already the shipped rank test of 0.1.89 ("600 of 600 refused"): 0.9%
above the line at n = 3, the worst by four million. Both fail the same
way. A low-rank matrix whose first few columns are themselves nearly
dependent leaves a last pivot that is rounding MAGNIFIED by the condition
of those columns, and the 600 of 0.1.89 were all made by adding one
dependent column to a well-conditioned matrix. The shipped test had been
answering 12 of every 7200 rectangular matrices of low rank.

The number that has no tail is the norm of the inverse, because the
factorization is backward stable: what it inverts is within rounding of
the matrix, whatever its leading block is like.

Laws. (1) A threshold is tested on its distribution, not on a pass count:
enough cases to see one in a thousand, from families that differ in
MECHANISM, and the largest value printed, not just "all below". (2) Ask
what could make the statistic large while the property holds; here the
answer was sitting in the definition of a pivot. (3) A constant borrowed
from a convention is a hypothesis. The line was first 4 n eps, as for
rank; measured, the noise does not grow with n at all, and that line
refused nine in ten regular matrices of condition 1e14 at n = 100.

### Trap: singular, or in different units (0.1.92)

The first statistic without a tail scaled the columns to unit length and
took the norm of the inverse. It refused [1, 1; 1e-20, 2e-20], whose rows
are in different units and whose solution elimination gets right; and it
would have refused the X'X of two regressors sixteen orders of magnitude
apart, which is to say dollars and interest rates.

Law. Singularity does not change when a row or a column is multiplied by
a number, so a test for it must not either. Try the test on a diagonal
matrix with entries 300 orders apart before trying it on anything
interesting. (Scaling by powers of two costs no digit, which matters:
scaling by anything else perturbs the matrix by exactly the amount the
test is trying to measure.)

### Trap: the check that cost more than the work (0.1.92)

The first version of the test read the matrix three times through the
general element accessor, taking a hypot each time, to look for a nan,
the largest entry and the norm. `make bench`, one release old, compared
against its baseline: "solve general 300 ... x 2.31 <-- slower". 3.6 ms
of looking for a 2.7 ms solve. Read once, into the buffer the kernel was
going to get anyway: 1.12. Then OpenBLAS still showed 1.27, and that was
90,000 divisions by the same number.

The benchmark's 35 cases did not hold what came next, and three timing
scripts written on suspicion did. A 5 x 5 solve in a loop: 76% slower
(thirty probes hashed each time, frexp and ldexp for every row and
column, three calls to malloc). A 50 x 50 solve: 42% slower, because the
kernel gave each extra right-hand side a second inner loop of unknown
short length in every row operation. A badly scaled but sound 300 x 300
system: ten times slower, 27.8 ms, because the cheap first stage asked
its question of the unscaled matrix and so sent every such system to the
expensive second. Each is a case in bench/cases.txt now.

Laws. (1) "A pass over the matrix is negligible next to the solve" was
said before it was measured, twice. Run the benchmark before and after
any change on a kernel's path. (2) A benchmark holds the cases somebody
thought of. A change to a hot path needs its own: the small size in a
loop, the middle size, and the input that takes the slow branch. Then
they go into the benchmark. (3) When a check has a cheap stage and a dear
one, measure how often sound inputs reach the dear one; here it was
"whenever the units differ".

### Trap: five checkers that could not be trusted, in one release (0.1.92)

(1) A fourth part was added to tests/ref_lstsq.py after the line that
exits on failure: its DISAGREE lines printed and the script said "all
agree". (2) tests/ref_singular.py printed "2706 refused of 2706" using the
number of cases for both numbers. (3) Its failure path sliced a value that
is None when Cozy answers, so the first real failure was a traceback. (4)
The harness that plants defects looked for "error" in the build output to
see whether a plant compiled, and every compile line says -Werror: twelve
plants reported "did not build" and none had been tested. (5) The same
harness, later, stopped on a plant whose text had gone stale and left the
plant before it in eval.c. `make test` was then run on the planted source
and passed; `make refs` did not. Each of the first four was found the
same way, by running the checker somewhere it had to fail: against the
binary of an older release, or against a planted defect.

Laws. (1) This is "Trap: 0 of 0 verified" again, and it will be again.
The first green from a new checker is not evidence. Before it is
believed, point it at something broken and read what it prints: the
count, the words, and the exit code. (2) A tool that edits the source to
test it restores the source on every way out, and the rite ends by
comparing the source with the copy that was verified.


### Trap: asking the square solver about a triangle (0.2.0)

est.cz checks that regressors are independent. 0.1.92 had just taught `\`
to refuse a matrix that is singular to working precision and to name the
column, so the first draft asked it: invert R from the QR of X, and if
that is refused, report the column. A golden for collinear instruments
came back with an answer. R was upper triangular with 5e-16 in its last
diagonal entry, and as a SQUARE system that is not singular at all: scale
the last row up and it is a perfectly good triangle. 0.1.92's rule scales
rows precisely so that such systems are answered. What makes X
rank-deficient is that entry against the length of its COLUMN, which is
the rectangular rule, and the square rule is right not to apply it.

Law. Two tests that share a name ("singular") answer different questions
when the object changes kind. Before reusing a check on a derived object
(R for X, X'X for X), say what the check holds fixed (here: nothing about
rows) and whether the derivation moved the property somewhere the check
does not look.

### Trap: the name the package you loaded took (0.2.0)

est.cz loads dist.cz for its t and chi-squared tails, and then called
`norm(M)` for a Frobenius norm. dist.cz exports `norm`, the normal
distribution, a record: "value of type Record is not callable", from
inside a helper, on the first regression. The same file calls
`norm.cdf` forty lines later.

Law. A package that loads another has that package's exports as its own
names from the load onwards, builtins included. Grep the loaded package's
export line for every builtin the new one calls.

### Trap: 1 - cdf (0.2.0)

p-values were first 2 (1 - cdf(|t|)). The reference compared them with
statsmodels' and half disagreed by 100%: every p below 1e-16 was exactly
0, where the true value was 1e-30 or 1e-160. The lower tail,
2 cdf(-|t|), is the same number computed without the subtraction, and
for the normal erfc is.

Law. A small probability is never one minus a large one. (wald's
chi-squared and F tails still are, for want of an upper incomplete gamma
and beta: said in KNOWN_LIMITATIONS.)

### Trap: the convention of the library that happened to be installed (0.2.1)

est.cz 0.2.0 was checked against statsmodels and linearmodels to 1e-10,
and its conventions were whatever made those checks pass: `iv` on n - k
because the reference script set debiased = True, "hac" without a factor
because that is statsmodels' default. The owner compares with Stata. Each
choice was reported, and each was changed the same day.

Laws. (1) A reference library settles arithmetic, not convention. Which
divisor, which factor and which distribution are decisions about whose
output the user will hold the result against: ask that first, then find a
reference that can be set to it. (2) When the program to match cannot be
run, write its documented formula out independently in the reference
script, say in the limitations file that it came from the manual, and
ship the file that lets someone who has the program close the gap
(tests/stata/est_check.do). Two manuals for one command disagreed on
what they stated; only the program settles that.

### Trap: one seed, one machine (0.2.1)

tests/ref_singular.py passed everywhere for two releases and then failed
on CI, on a pull request that had not touched what it tests. Its
matrices come from a seeded generator, which looked deterministic; but
numpy builds them with LAPACK (a QR of random normals), and LAPACK's last
digit depends on the processor. A different runner drew different
matrices. Run locally on a second seed, it failed. On twelve seeds, eight
failed: a residual bar too tight for what elimination promises, floors
on counts that only one seed met, and a real one-in-a-thousand event of
the rule itself that "2706 of 2706" had not been large enough, or varied
enough, to contain.

Laws. (1) A randomized check is run on many seeds before its first green
is believed, and its seed is an input (REF_SEED) so that anyone can. One
seed measures one draw. (2) "N of N" from one seed is not "always". A
claim of always in the documents needs the number of draws behind it
and the mechanisms they covered; 0.1.92's own trap, "the threshold with
a tail", said so one release before this. (3) Generated inputs that pass
through a numerical library are not reproducible across machines. Either
store them or make every check hold for whatever is drawn. (4) A check
whose bar the reference implementation itself cannot clear is measuring
the bar: compare with the reference's own figure.

(The same afternoon, the harness that plants defects in eval.c, kept from
0.1.92, "restored" eval.c from the copy it had verified then: two
releases old, without `qr(A, "thin")`. The rite's last step, comparing
the source with the copy just taken, caught it. Law (5): a harness
restores the file it found, read at its own start, never a copy stored
by an earlier run.)

### Trap: the tolerance that moved with a constant (0.2.2)

minimize(fn x -> 1e9 + (x[1] - 3)^2 + 2 * (x[2] + 1)^2, [0; 0]) returned
x = [0; 0], converged = true, in no iterations. The test was ||g|| <= 1e-8
(1 + |f|), and with f at 1e9 a gradient of 7 passes. Nobody had asked:
every example and golden minimized a function whose value was of the
size of its gradient. It was found by a reference script written for
something else (the line search), whose list of "other functions" had a
quadratic on top of a large constant in it, put there to make every
difference of function values pure noise.

Laws. (1) State what a tolerance is invariant to, and test that: adding
a constant to f, scaling f, scaling x, moving the start. A minimizer's
answer must not change when a constant is added to its function. (2)
0.1.79's law again, from a third side: "converged" was true of a
statement about the tolerance, not about the minimum.

### Trap: the plant that passed because two fixes overlapped (0.2.2)

Three changes went into the optimizers, and the first planted defect put
the old line search back. Reference and goldens passed: the other two
changes end every stall the search causes, so nothing failed, it only
got slower, and the reference's iteration limit was the function's own
(100) where the measured worst case was 7. A second plant found that no
test reached one of the two new exits at all.

Law. When several changes cure one symptom, each needs a test that only
it can pass: plant each defect alone, and where a plant survives, the
measure that separates it (here an iteration count) becomes the check,
with its limit set from a measurement and not from the code's own cap.

### Trap: five cases, and "exactly" (0.2.4)

Asked what a matrix with an inf in it should give, the answer was "keep
what it does now, which is the standard", on the strength of five
systems where the built-in kernels and numpy agreed. The reference check
written afterwards ran 720: the built-in kernels return nan in every
entry for one in ten of them, where LAPACK returns numbers. The same day
as "one seed, one machine", and the same mistake at a smaller size.

Law. A recommendation to the owner is a claim like any other. Before
"it already does the standard thing" is said, the check that would be
written to hold it is written and run; five agreeing cases are where
that check starts.

### Trap: the routine the answer did not depend on (0.2.5)

The sparse singular test sharpens its estimate by inverse iteration,
which needs a solve with the transposed matrix, so one was written. Four
defects planted in it (a triangular factor skipped, a permutation
forgotten) passed 600 reference cases and every golden. Nothing was
wrong with the tests of the VERDICT: the iteration reaches the null
direction from almost any vector, and a wrong transposed solve returns
almost any vector. The routine was correct or not, and nothing that
used it could say.

Then the check written for it (an identity, in the sanitizer build)
passed two of the four as well: the sanitizer run of the goldens counted
only the sanitizers' own reports, and an abort from a self-check was
"clean". The same had been true of KINDTRAP since 0.1.72, which only the
kind sweep ever saw.

Laws. (1) A robust algorithm hides defects in its own parts: the better
it tolerates a bad step, the less its output says about whether the
step is right. A part of one is tested by an identity of its own (for a
transpose: <A x, y> = <x, A' y>), not through the whole. (2) "The
planted defect passed" has three readings: the tests are weak, the code
is dead, or the code is not needed for what is tested. Say which before
adding tests; the third asks whether the code should be there at all
(here it stays: it is what makes the verdict at the line the dense
solve's, 167 of 167, where the worst wrong one gave 118). (3) A new
check is planted against too, and the plant must fail THROUGH THE SUITE,
not in a run by hand: the harness that runs a check decides what counts
as its failing.

### Trap: the value that changed inside somebody's loop (0.2.6)

The ruling "an inf in the matrix gives nan" was one condition in one
function, and every golden of the solve passed. The suite then did not
finish: fsolve, in a package, had been getting a step of 0 from a 1 by 1
solve with an infinite Jacobian, and was now getting nan, and its
trust-region loop ends on comparisons that a nan fails forever.

Laws. (1) When a builtin's answer changes for some input, the callers
that matter are the loops: grep the packages for the builtin inside a
`while`, and run each with the input that now answers differently. (2)
A loop's exit is written so that a nan leaves it, or the loop is not
entered with one. (3) A test runner gives every input a time limit: a
check that cannot fail by not ending fails nothing, it stops the rite.

### Trap: the reference written from the same reading (0.2.7)

est.cz's cluster factor for `iv` with `small` was wrong for six
releases with a reference script agreeing to 1e-13 on 40 random
problems. The reference was the manual's formula written out in numpy
by the session that had written the same formula in Cozy: it checked the
typing, not the reading. An independent implementation (linearmodels)
disagreed, was known to disagree, and was set aside as "another
convention". Stata, when run, sided with it.

The do-file had its own defect: it read the CSV as float, so 52 numbers
that were right looked wrong in the eighth digit, next to three that
were wrong in the third.

Laws. (1) A formula transcribed twice by one reader is one opinion. It
checks arithmetic. Only the program, or an implementation written by
somebody else, checks a convention. (2) When an independent
implementation disagrees with the reading of a manual, that is a
finding to put before the owner in the pull request, with both numbers,
not a note in a design entry. (3) A comparison with another program is
only as exact as what that program was given: ask of every import which
type it stores. (4) Noise is measured, not named: "single precision"
was a guess until the data were rounded to float here and the 55
numbers came out to 13 digits. That turned a failed comparison into a
permanent check. (5) Sort a list of disagreements by size before
reading it: the three that mattered were five orders of magnitude from
the rest.

### Trap: the cast that is a modulo (0.2.8)

`chunk_emit_u16(c, (uint16_t)idx, line)` compiled without a warning in
every release and was wrong from the 65,537th constant on. The
crash that got reported (a long matrix literal) was the lucky case. The
same cast, three lines away, made a function with many literals return
the wrong constant in silence.

Laws. (1) A narrowing cast on an index is an unchecked modulo. Each one
is either proved in range by the line above it, or goes through a
function that widens or refuses. Grep for the cast, not for the symptom:
the reported crash was one of five wraps. (2) When a limit is found, try
the neighbours of the limit before fixing it (here: other operands of
the same width, other things past the same count). (3) A limit that
stays is refused in words and has a golden at the last allowed size and
at the first refused one.

### Trap: one flag, two programs (0.2.8)

`I->line_borrows_src` says "this line's text is still pointed into, keep
it". vm_eval_program cleared it on entry. `eval`, `run` and `load` call
vm_eval_program from inside a running line, so the inner program's "no"
overwrote the outer line's "yes", and a function defined earlier on that
line was left pointing into freed memory. Nothing failed until a test
happened to allocate 400,000 bytes in between.

Laws. (1) State kept once per interpreter and set per program is wrong
as soon as programs nest: the inner one saves and restores it, or it
lives in the frame. When a reentrant call is added (eval was), every
per-interpreter flag is on the list to check. (2) A use after free that
"works" is found by the sanitizer run only if a test walks that path:
a golden for each builtin that runs a program, on a line that also
defines a function, a record, and then uses them on the next line. (3)
The bug was found by a test written for something else, in a session of
more than one line. Goldens that continue a session (`..`) see what
single lines cannot.

### Trap: asked to review the tests, and the search did not work (0.2.8)

The task was "review the convergence tests of minimize_box and
minimize_con". Reading the tests would have produced a paragraph about
absolute tolerances. Running 480 problems with known answers showed that
minimize_box converged on a fifth of the easy ones, and that
minimize_con returned wrong portfolio weights marked converged. Neither
is visible in the code of the tests.

Laws. (1) Review a numerical routine by its answers on problems whose
answers are known, at several scalings of the input, before forming a
view from the code. (2) Scale the objective by 1e6 and by 1e-6, and add
1e9 to it: a solver whose answer changes has an absolute constant in it
somewhere. There were six kinds here (a step of 1, a penalty of 100, a
tolerance of 1e-8 flat, tolerances with "1 +", a curvature threshold of
1e-12, SLSQP given f as written). (3)
"It reports converged = false" is honest and still a defect when the
problem is easy.

### Trap: the reference was the one that was wrong (0.2.8)

After the fix, 16 of 40 portfolios still "disagreed", by up to 0.23. The
reference was scipy's SLSQP on a rescaled copy of the problem, and it
was SLSQP that had stopped early. An exact answer (every active set of a
small quadratic program tried in turn) agreed with Cozy to 1e-7.

Laws. (1) A reference that is itself an iterative solver is checked
once against something exact before its verdicts are believed, in both
directions: it can hide a defect as easily as invent one. (2) Where an
exact answer exists for small cases (enumeration, a closed form, a
linear solve), the reference is that, and the solver from another
library is a second opinion. (3) Keep the sentence in the script: the
next reader will reach for the same library.

### Trap: a fix written from a guess (0.2.8)

One class of problems was left 8e-5 from the answer. The guess was a
missing complementarity test, there is a paper for it, the code took
five minutes and read well. Twelve seeds later no number had moved in
any digit. Printing the one bad case showed every constraint inactive
and the objective's own gradient at 9e-4: the inner tolerance.

Laws. (1) A fix that changes no measured number is removed, however
standard it is. (2) Before writing the fix, print the worst case: its x,
the exact x, the constraints, the gradient. It took one command. (3) A
planted defect that passes on the default seed and fails on others
means the bar is loose, not that the code is unneeded: set the bar from
the measurement with and without.

### Trap: the list in the document, and the list in the program (0.2.9)

The owner was asked to rule on what should take a Bool as a number, from
a list in KNOWN_LIMITATIONS: twelve functions. A census of every builtin,
written afterwards, found thirty-one and four operator forms. And the
recommendation said `max` of a mask would start refusing, when `max(m)`
returns `true` and reads no number at all: nobody had typed it.

It is "list every reader before saying how many" (0.1.76) and "a
recommendation to the owner is a claim" (0.2.4), both at once.

Laws. (1) A list of "what does X" in a document is what somebody
remembered. Before a ruling is asked for on it, the list is made by the
program: call everything, classify the answers. (2) Classify by what
comes back, not by the name: a function "accepts a mask" in three
different ways (counts it, keeps it a mask, reads it as a number), and
only the answer's kind tells them apart. (3) A rule over many builtins
is one list checked in one place, with a census in the suite that reads
the list back from the source. Thirty-one separate gates would have
been thirty-one things to forget. (4) Say to the owner what was found after he
ruled, before going on: the count that was promised, and each point
where the recommendation was wrong.

### Trap: the raise before there was anywhere to land (0.2.11)

The window's Break is a flag the VM looks at. The first place it looked
was the top of vm_run, where the browser's interrupt check had stood
since 0.1.51, and a flag standing when a statement began was raised
there: before that run had set its handler, so the jump went to the
previous statement's, whose function had returned. A segmentation fault,
with a perfectly reasonable message on its way. Nothing in the suite
did it. A planted defect did: "do not withdraw a stale Break", written
to check that a stale Break stops the next line politely, crashed the
window, and the crash was in the correct code under it.

Laws. (1) A raise is only as safe as the handler in force where it is
made. Before adding one, find the setjmp it will land on and ask whether
that function is still running. An entry check is above the setjmp by
definition. (2) Code that runs once in 16384 is untested code. When a
rare path is made common (here: looked at every time), expect to meet
what it always did. (3) A planted defect is an input nobody chose; read
HOW it fails, not only that it does. "exit -11" is a finding.

### Trap: two channels, one order (0.2.11)

The window learned that the session had ended by a signal from the
REPL's thread, and got the session's last line through the pipe from
another thread. Six runs in a row the line came first. Then a change
elsewhere moved the timing and the parity test read a transcript one
newline short. tea-qt had met the same thing with its prompt (its
"doom loop") and waits for a sentinel on each pipe and a signal besides.

Law. Two messages whose order matters travel on one channel. If one of
them is "I am done" or "I am waiting", it goes down the same pipe as the
output, as a byte, and is read after it by construction. Counting on
which thread wakes first passes until it does not.

### Trap: the descriptor the child held, measured by a test that waited on it (0.2.11)

Closing the window while `system("sleep 20")` ran took twenty seconds,
said the test, where the window gives up after three. The window had
left at three. The test waited for end-of-file on the stderr it had
handed the window; the window kept a copy of that descriptor for its
verdict; the shell inherited the copy; and end-of-file came when the
sleep ended. It is 0.1.83's trap ("the pipe somebody else was holding")
with the roles turned: there the program waited, here the test.

Laws. (1) 0.1.83's second law, unchanged: a descriptor a child should
not hand on is close-on-exec from the moment it exists. Every dup() and
pipe() in a program that can start another is on the list. (2) A test
that times a program by waiting for its output times the last holder of
the pipe. Wait for the process.

### Trap: the sanitizer and the library it cannot see (0.2.11)

The thread sanitizer reported some twenty races in the window. All were
inside Qt, or between two calls into Qt: Qt is not built with the
sanitizer, so its locks are invisible and everything they guard looks
unguarded. The bridge's own lock was a QMutex, and so the one hand-over
that mattered was reported too, and could not be told from the noise.

Laws. (1) What must be verified is written with what the verifier can
see: the lock between the REPL and the window is the standard
library's. (2) A report is judged by where its two accesses were MADE,
not by whose function is somewhere up the stack. (3) Then the detector
is planted against, like any other: with the lock taken out of the one
cell read, it reported five accesses made by this repository's code;
with it in, none. A sanitizer run that reports only noise has said nothing until
then.

### Trap: the check that read what was typed (0.2.11)

Five planted defects passed the window's test on its first full run,
and three for the same reason. "The console shows 1234" was true
because the line that was typed contained 1234. "This text is not red"
looked at the first place the text stood, which was the command that
printed it. And closing the window with nothing to end the REPL passed
because the test's own driver, finding the session at a prompt, ended
it.

Laws. (1) A check on a transcript must not be satisfiable by the
command that produces it: expect an output the input does not contain.
(2) A harness that acts for the user must stand still while the thing
under test is supposed to act by itself. (3) The other two were code,
not tests: a scroll position restored that Qt already keeps, and a
layout forced that changed nothing. Planted against, each passed, and
each was deleted (0.2.8's law: a fix that changes no measured number is
removed).

### Trap: the lock let go at the end (0.2.11)

The window may read the interpreter only while it holds a lock that the
REPL's thread holds whenever it is not waiting for a line. When the REPL
returned, its thread let the lock go, tidily. A window closed during a
loop tells the REPL the input has ended; the REPL asks for one more
line on its way out, is told there is none, tears the session down and
returns. The window, a moment behind, drew the prompt that had been
asked for, found the lock free, read the workspace for its pane, and
read freed memory.

Linux did that two runs in three and printed PASS. The macOS job
crashed, on the first pull request that had a window to crash. The
thread sanitizer here, pointed at that one scenario afterwards, said
heap-use-after-free five times in five.

Laws. (1) A lock that means "yours to read" is not released when the
thing it guards is destroyed. Destruction is the last hold, and it does
not end. (2) A message is read after its sender has moved on. "A line is
wanted" was true when written and false when read; whatever the reader
does on receipt must be safe in the state the sender is in NOW, which
only the lock knows. (3) The platform that crashes is the one telling
the truth. A use of freed memory that "works" is found by a sanitizer
run of that path or by another allocator, not by the test passing: every
way a session can END goes into the sanitizer run, not only the
sessions that end politely. (4) Two fixes were written (hold the lock;
null the pointer). Either alone passes, so one was removed (0.2.2's
law): the lock is the mechanism, and the sanitizer run fails without it.

The sequel came one CI run later. With the lock never let go, closing
during a loop took 1.8 seconds on one macOS build and timed out on the
other; 0.3 on Linux before and after. The window had been WAITING for
the lock at each prompt, to cover the instant between the REPL saying
"I want a line" and letting go: tryIdle(250), which was 250 sleeps of
one millisecond, and a millisecond's sleep on macOS is several. Before
the fix the wait was never long, because the lock always came. After
it, the last wait could not end.

Laws. (5) A fix that makes a resource permanently unavailable turns
every bounded wait for it into its full length: grep for the waits
before making anything "never". (6) Do not cover a window between two
steps with a wait on the other side; close the window by ordering the
steps. The REPL now lets the lock go BEFORE it announces, so the
announcement implies the lock, and the window only ever tries. (7) A
timeout counted in sleeps is not a time.


### Trap: the question asked before anything had been said (0.2.12)

The Docs pane asks the session for help on a name. Asked for `eig` it
answered "no name or loaded package called 'eig'". The interpreter's
pointer to the session's names was set by the first evaluation and by
nothing before it, and the question had come first: the REPL's own
commands (`manual`, `more on`) evaluate nothing. Every reader of that
pointer until then ran inside an evaluation. The workspace pane had been
reading the same null since 0.2.11 and showing an empty list, which
before the first entry is the right answer.

It was found by a test that asked first thing. Then a line was added
above that test, for another check, and the line was a `let`. The fix
could now be taken out and the suite stayed green: the planted defect
said so, forty minutes later.

Laws. (1) State that "the first X sets" is absent before the first X. A
new reader of the interpreter's state is tried on a session in which
nothing has happened yet, and on one in which only commands have. (2)
Where a test stands in a script is part of the test. A line added above
it can disarm it, and nothing fails when that happens: plant again after
the tests are edited, not only after the code is.

### Trap: the tally kept beside the thing (0.2.12)

"The examples stand on a ground of their own" was checked by a count,
and the count was a variable the code incremented on the line after it
set the ground. Take the setting out and the count was the same. The
check read the program's opinion of what it had drawn.

Two more of the same family in one run of plants. Help left the
session's output stream pointing at a file it had closed, and the suite
passed because the next thing printed happened to be under `more on`,
which sets the stream itself. And "what was printed before a page is
drawn before it" passed without the line that ensures it, because the
reader had always flushed at the end of each read and the two arrived in
separate reads; the line was a second copy of one that an older test
does cover, so the two were made one.

Laws. (1) A check reads the artifact: the document as drawn, the stream
as written. A number kept for the test's convenience is checked against
nothing. (2) After a call that borrows shared state (an output stream, a
jump buffer, a lock), the next test line uses that state in the plain
way, with nothing in between that would repair it. (3) An ordering that
holds "because they never come in one read" holds by timing. Put it on
the path that is already tested, or build the test that puts both in one
read.

### Trap: the cause written down before it was seen (0.2.12)

The macOS job failed one check of the Docs pane and no machine here
runs macOS. A cause was worked out from the code, it explained
everything known (the one heading that failed has code in it; the fonts
differ in height), it was mended, and it went into the CHANGELOG, the
design notes and a commit message as "found by the macOS job". The job
failed the same check. The second attempt was a probe: twelve numbers
appended to that check's failure message. They showed something no
reading of the code would have reached (a block of text with a place
and no lines in it). Then two cures were pushed together, the job
passed, and it took two more runs, one cure each, to learn which.

Laws. (1) On a machine that cannot be run here, the first push after a
failure is a probe and not a mend: the failure message is the only
instrument there is, so make it say what it sees. (2) "Found" is
written when a run has shown it. Until then the entry says "failed,
cause not known" and the commit says the same. (3) One candidate a run.
Two together that pass leave one of them in the code for no reason, and
a third run to pay for. (4) An explanation that fits every fact in hand
has been tested against nothing: the facts were what it was built from.

### Trap: the label that was right where it was written (0.2.13)

packeur ticks the box of a loaded package. It found the package's shelf
by the name "packages/dist.cz", which is what `who` calls it in a build
tree, where every session of this project runs. Installed, the same file
is "../share/cozy/packages/dist.cz". The box was empty, and toggling it
loaded the package again where it should have unloaded it. The harness
for packeur had four scenarios, all run from the repository.

It was found by writing the same list for the window and asking what a
label is, not by a test. The claim then went into a comment, and the
first attempt to verify it "passed" on the old code: the old binary had
been made by stashing the uncommitted changes, and the change in question
was in the commit below them. A second build, from the released commit,
failed as claimed.

Laws. (1) A string that names a file relative to something is built by
the function that built it the first time (here lg_label), not written
out again where it is needed. Grep for the literal. (2) What runs
"beside the binary" has three layouts (the working directory, the build
tree, installed), and a test that copies the binary into a prefix costs
ten lines: every lookup by path gets one. (3) "The old code fails this"
is checked on a binary whose version line and commit were read, built
from the release and nowhere near the working tree.

### Trap: the scratch home that was not the home (0.2.14)

The window's tests ran with HOME set to a scratch directory, so that a
session's settings would be nobody's. On Linux that is true: Qt keeps
settings under HOME. On a Mac Qt keeps them in the user's preferences,
which are found by the account and not by HOME. From 0.2.11 on, `make
test` on a Mac read and wrote the real settings of whoever ran it.
Nothing failed, because nothing those tests saved mattered to the next
run, until a test saved a theme: the macOS job runs the suite twice
(two backends) in one account, and the second run found the first one's
theme where it expected a window nobody had set up.

Laws. (1) A test's isolation is told to the program by name (an option,
a variable of its own), and the program is seen to obey it: the file is
looked for where it was told to be, and not where it would otherwise
have gone. Isolation by a convention of the platform (HOME, TMPDIR,
XDG) holds on the platforms that keep the convention. (2) A suite run
twice in one account is a test of what it leaves behind. One CI job
does that already; say so beside it, so that nobody "simplifies" it.
(3) When a test that writes settings is added, ask where they go on
each platform CI runs before asking whether the test passes.

### Trap: the warning only one build raises (0.2.16)

0.2.13 wrote a function that the release build compiles in silence and
the sanitizer build warns about: at -O1, with the sanitizer's own checks
woven in, the compiler sees paths through the same source that -O2 does
not show it. The release build has warnings as errors; the sanitizer
build did not. So the warning was printed, in the middle of a log three
thousand lines long, by every `make test-asan` of three releases, and
each of those runs was read by its last three lines and written up as
clean. The owner's deploy printed it on his screen, where there was no
tail to hide in.

Laws. (1) Every build that is part of the rite has warnings as errors,
or a line beside it saying which warning is let through and why. A
build that only warns will be read as passing. (2) A log is read by
searching it, not by looking at its end: before a run is called clean,
`grep -n "warning"` over every log it left, and each hit is either
mended or named in the report. An exit status says the last command
succeeded. It does not say what was printed. (3) Each compiler that
builds a configuration on the owner's machines builds it in CI: the
newest GCC and the Mac's clang compile the sanitizer objects now, not
only the release ones.


### Trap: the check that names the room and not the thing in it (0.2.17)

A key was to take the keyboard to a pane, and the check asked which pane
the keyboard was in. Two planted defects gave the keyboard to the pane's
frame, a widget that takes no keys, and both passed: the frame is in the
pane. Making the check name the widget found a third case that was not a
plant: the Plots pane had no widget that takes keys at all, so the key
written for it led to a place where nothing could be pressed. The same
shape once more in the same release: an editor checked to be "at least
250 high" is 266 high when the code that sizes it is removed.

Laws. (1) A check names the object that does the work, not the
container it sits in: the widget and not the pane, the line and not the
file, the whole of a message when its end matters. (2) A threshold is
set between the value the code gives and the value its absence gives,
and both are measured before the number is written down. (3) When a
feature leads somewhere ("go to", "open", "show"), look at what can be
done on arrival; a way in is not finished by arriving.

### Trap: the crash that mostly passes (0.2.19)

0.2.13 refused a click on a package's box, while the session was busy, by
making the list of packages again. The refusal ran inside the signal the
box sends when it changes, so Qt was still in the item when the item was
freed, and went on to read it. The test of exactly this (a box clicked
while a loop runs) passed in every run here, on CI's Linux and on CI's
Mac for six releases: the freed memory is given at once to the new
list's item, which holds the same thing. It failed once, on the owner's
machine, in a run of the suite; it was found because `coredumpctl` was
being read for another reason. The address sanitizer guards the
interpreter and would not have seen this in the window: the read is
made by Qt's code, which our builds do not instrument. Valgrind sees it
at the first run, with the stack that freed the item.

Laws. (1) Nothing that a signal came from is destroyed inside that
signal: a list is not cleared, a widget not deleted, from a slot its own
item or child is calling. Put the state back in place, or do the
rebuilding after the signal has returned. (2) The window's scripts run
under valgrind in the rite (`make test-gui-valgrind`): a sanitizer sees
the code it compiled, and most of a window's code is the toolkit's.
(3) A test that passes says the outcome was right this time. Where the
defect is in how the outcome is reached (memory, order, timing), write a
check on the how as well: here, that the list was not made again.
(4) A core dump from a test run is a finding even if the next run
passes: `coredumpctl list --since today` belongs after any run that
failed and was run again, before it is called a fluke.

### Trap: the test that killed the session (0.2.20)

A test wanted a worker process to die, and had the worker start a shell
that ran `kill -9 $PPID`. In a shell `$PPID` is whoever the parent is
when the shell comes to read it. The program under test kills its other
workers the moment one dies, so a shell could lose its parent before it
had read the variable; it was then adopted, and on the owner's desktop
the adopter is his session's manager, which he owns and can therefore
kill. His session ended five times in one day, with everything he had
open; the journal ties the last to the suite and the others fit. The
suite was green in CI and in the sandbox throughout: there an orphan's
adopter is init, which a test cannot signal. The symptoms were read as a display fault, a
suspend fault and a memory fault, in that order, before anyone asked
which process had been signalled and by what.

Laws. (1) A test signals only a process it started itself and whose id
it was handed by the call that started it. Never a process found by
relation ("my parent", "the newest", a name): relations change under a
test's feet. Where a relation is all there is, the test looks at what
the process is before it signals it, and tests/run.sh refuses any other
form. (2) A test suite is a program run on the owner's desktop, with
the owner's rights. What it may do there is part of its design: no
`kill` by pattern, no `rm` outside a directory it made, no writing
under the home directory. CI running as another user in a container is
not evidence about that machine. (3) When a machine misbehaves while
this project's programs run on it, the first question is what those
programs did, and it is answered from the record (which process died,
of which signal, with which others), not from the nearest plausible
component. Three hypotheses were offered here before one was tested.
(4) A rate measured once is a rate on that machine in that minute.
