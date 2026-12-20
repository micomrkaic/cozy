# Cozy Design Notes

*Parked designs in the Neutrino tradition: each waits with a written
trigger; each ends SHIPPED or rejected, never silently dropped.*

## 1. Sparse matrices — CORE SHIPPED 0.0.8 (owner override, 2026-08-08)

**Override recorded.** The trigger ("a workload a dense matrix cannot
hold") had not fired; the owner pulled it consciously the same day the
design was ratified, adding sprand/sprandn to the founding set. Recorded
per the parked-design law: overrides are overrides, not silent drops.

**v1 residue.** Indexing reads are scalar-only (S[i, j]); slice reads
returning sparse remain designed-but-unshipped. Trigger: the first
session that wants a submatrix.

**Representation.** A separate value kind (SparseObj), never a flag on
ArrObj: a distinct kind inverts the default so every builtin that does
not know sparse rejects it by type, and behaviors replace tested
refusals one at a time — the mechanism that made the strings retrofit
safe, applied at the foundation. CSR; float and complex elements from
day one (the Cplx machinery exists).

**The promotion law, stated once.** Zero-preserving ops stay sparse
(S .* k, S + S, S .* S, unary negation, transpose); zero-breaking ops
gate with a teaching error naming the way through ("sparse + scalar
would densify — wrap in dense(S) if intended"). matmul: sparse × dense
vector -> dense vector (the founding kernel); sparse × sparse -> sparse;
sparse \ b errors, pointing at dense() or an iterative solver.

**Indexing.** Reads yes (S[i,j], slices return sparse); writes no —
indexed assignment into CSR is a quadratic trap, so it errors pointing
at the triplet constructor. Construct-then-use, like the records
convention.

**Print form.** Summary line (`sparse 3x3, nnz = 2`) then `(i,j) v`
triplet lines, elided past a cap; `who` shows `sparse RxC, nnz = N`.
Deterministic, golden-able in fresh sessions.

**Surface.** Builtins only in v1 — sparse(A), sparse(i,j,v,m,n),
dense(S), nnz(S). No new grammar; sparse literals, if ever, are a
separate parked entry through the additive-syntax rite.

**Kernel scope.** Exactly one kernel at founding: sparse-matvec. It
serves every trigger workload (Markov chain = matvec iteration,
network = matvec, PDE = matvec + CG), and CG/pcg become packages
written in Cozy on top of it — one kernel, the whole capability class.

**Rejections recorded.** Int/bool sparse (no workload; revisit only
with a friction transcript). Silent densification anywhere. Sparse
indexed assignment. Direct sparse solve at founding.

**Sub-park.** Whether LinalgKernels (entry 2's table) grows sparse
entries or sparse gets its own table. Trigger: the first profile
showing tier0 matvec as the bottleneck.

**Trigger (unchanged, governs implementation).** The first real
workload (a Markov chain, a PDE grid, a network) that a dense matrix
cannot hold.

## 2. External LAPACK — SHIPPED (seam 0.0.5, tier-1 OpenBLAS 0.0.11; 990 goldens + 606 transcripts byte-identical under both backends)

**Requirement (owner, restated).** Cozy is a production-level tool: the
native REPL is fully performant; WASM remains available for reach and
teaching, correct but slower. Performance is a build-time choice, never
a language-visible one.

**Architecture: three backend tiers, one dispatch seam.**
- Tier 0 — the hand-rolled kernels inherited from Neutrino: always
  compiled, zero dependencies, so make on a bare machine works forever.
- Tier 1 — system BLAS/LAPACK selected at build time: the Accelerate
  framework on macOS (-framework Accelerate, zero install, Apple-tuned),
  OpenBLAS on Linux, MKL optional. dgesv/dsyev/dgesvd/dpotrf behind the
  existing solve/eig/svd/chol/inv/det names.
- Tier 2 — WASM: reference LAPACK (f2c/CLAPACK) through emscripten.
All routes pass through ONE kernel table chosen at build time; the
language never knows which backend answered.

**Testing doctrine (Neutrino's scars, promoted to law).** The
conformance suite doubles as a backend-equivalence harness: the same
goldens run against every tier. Backends WILL differ in eigenvalue
ordering, eigenvector signs, and last-ulp noise — therefore: never
golden noise (property-assert; the macOS libm lesson), never assume
eigen ordering (select by find on values; the Markov lesson), and all
backend-path goldens are tolerance-based by law since threaded BLAS can
vary run to run (reduction order).

**Introspection.** A buildinfo builtin reporting backend, threading, and
versions — a production tool whose user cannot tell Accelerate from the
fallback kernels is not verifiable.

**Trigger.** The first eigenproblem where the hand-rolled kernel's size
ceiling or accuracy is actually hit — or the fork itself, since the
dispatch seam is cheapest to cut before kernels multiply.

## 3. Optimization — SHIPPED 0.0.13 (packages/optim.cz on autodiff: BFGS +
Armijo `minimize`/`maximize`; box bounds by projection; general eq/ineq by
augmented Lagrangian whose inner solver is minimize itself — the owner's
constrained-maximization requirement is the Cobb-Douglas golden). PARKED
RESIDUE: the `minimize[x = x0] f(x)` index-bound binder syntax — pure
desugar onto the function form when it comes; trigger: the first session
where wrapping the objective in fn is the visible friction.

## 3-old. Optimization

**Sketch.** `minimize[x = x0] f(x)` on the index-binder surface;
Nelder–Mead and a quasi-Newton to start; constrained later or never.
**Trigger.** The first optimization done by hand-rolled iteration at the
prompt that deserved a verb.

## 4. First-class differentiation — 4a SHIPPED 0.0.12; HESSIAN INCREMENT
SHIPPED 0.0.24 (VAL_HDUAL/ELT_HDUAL hyper-duals — the fixed-size jet the
Hessian actually needs; hess(f) and minimize_newton/maximize_newton on top;
Newton solves a PD quadratic in one iteration, golden-pinned. Residue:
gamma/lgamma refuse hyper-duals pending a trigamma implementation — trigger:
the first second-derivative-of-gamma need, likely an MLE with gamma-family
likelihoods. jet(k>2) remains parked: Taylor territory, no named user.)
## 4-was. First-class differentiation — 4a SHIPPED 0.0.12 (dual scalars + ELT_DUAL
dense element + autodiff.cz d/grad; complex×dual a recorded rejection with a
teaching gate; jet(k) parked — dual is its k=1 instantiation, trigger: the
first Hessian or Taylor-series need). 4b SHIPPED 0.0.30: ast(f) reparses the
closure's retained source into a symb-shaped record tree ({op="pow", l,
n} with numeric exponents, unary minus as mul(-1), single-arg calls as
{op=name, l}); v1 scope = the symb expression subset, everything else a
teaching gate. The chartered payoff is a golden: ddx(ast(fn x -> x^2 +
sin(x)).body) simplifies to 2x + cos(x). The residue trigger FIRED the day it
shipped (the owner quoted op_dot, whose body uses .*) and was paid at
0.0.31: quotation is now TOTAL over the expression and statement grammar
— elementwise ops, comparisons, logic, pipes, calls of any arity (argc +
a1..aN fields), indexing, fields, ranges, matrices, transposes, if/let/
assign/blocks/loops/break/return, nested fn — with symb's shapes kept
where symb has opinions (pow-with-constant carries n; single-arg calls
are {op=name, l}). ENTRY 3 (optimization) IS NOW UNBLOCKED: grad exists.

**Motivation.** Neutrino's symb.cz proved symbolic differentiation is
expressible with expression trees as records — but only via constructor
entry (add(powc(X, 3), ...)), because functions' syntax is invisible and
operators cannot be overloaded. Cozy should differentiate *functions as
the user wrote them*. Two additive mechanisms, complementary:

**4a. Dual numbers — exact derivatives of arbitrary functions.**
A core value kind a + b·eps with eps^2 = 0, mirroring the existing
complex plumbing (value kind, arithmetic tables, promotion row,
transcendental extensions: sin(a + b eps) = sin a + b cos a eps, etc.).
Builtins: dual(a, b), dualval(x), dualeps(x). Then forward-mode AD is a
one-line package: d = fn f -> fn x -> dualeps(f(dual(x, 1))) —
machine-exact, no step size, works through closures, conditionals, and
composition. **This is also the gradient infrastructure the optimization
capability (entry 3) requires**; implement duals before minimize.
Estimated scope: the complex kind's footprint again — well-trodden.

**4b. Quotation — ast(f) exposes the tree the function already carries.**
One reflection builtin returning a function's body as nested records in
the symb.cz encoding ({op, l, r, v, n}), differentiation-by-recursion
staying entirely in packages. Rules: the tree is reported with respect to
the lambda's parameters; free and captured names appear as named
constants; ast of a builtin is an error. Optional inverse (defn(tree))
can wait — symb.cz's evalx already interprets trees. Deleting symb.cz's
constructors and pointing ddx at ast(f) upgrades the package from clever
hack to real symbolic engine with no grammar change.

**Gradients, Hessians, and the jet family (supersedes dual + hyper-dual
as separate designs).** The general construction is the order-k JET:
arithmetic on polynomials truncated at t^(k+1). A dual is jet(1); the
hyper-dual is its two-variable cousin; one parameterized family replaces
both. Payoffs, in increasing order:
- grad(f): n jet(1) passes assembled into a vector-returning function.
- Exact Hessians: two-variable jets (eps1, eps2) for Newton curvature.
- ARBITRARY-ORDER DIRECTIONAL TAYLOR IN ONE PASS: for F: R^n -> R^m and
  direction h, evaluating F on a jet(k) argument at x0 + t h yields the
  entire degree-k Taylor expansion of F along h — machine-exact, no
  differencing, no tensors. Covers trajectories, perturbation analysis,
  series solutions of ODEs.
- The full Taylor POLYNOMIAL as an object (mixed partials stored,
  contracted against directions later) is the tensor kind's consumer:
  rank-k coefficient tensors from multiple jet passes, evaluated by
  entry 6's contraction.
**Promotion-table consequence (must be written before implementation):**
vector F means jets flow through matrix arithmetic — dense array element
types extend from {float, complex} to {float, complex, jet}. A table
row, not a new kind, but an ambush if undocumented.

**Trigger.** 4a: the first minimize design review (gradients needed), or
the first user derivative that numeric differencing handles poorly.
4b: the first session where constructor-entry of an expression tree is
the visible friction.

**Freeze compliance.** Both are additive builtins/value kinds; no legal
Neutrino program changes meaning; the conformance suite is untouched.

## 8. Tier-1 optimization backend (industrial-strength robustness)

**Status: parked, but WHEN, not if — the owner has ruled that industrial-
strength robustness will eventually be required; this entry exists so the
revisit starts from a design, not a blank page.**

**Motivation.** optim.cz (entry 3, shipped 0.0.13) is the tier-0: pure
Cozy, transparent, zero-dependency, every failure mode ours. Its known
limits, recorded honestly: the augmented Lagrangian runs a fixed penalty
schedule with no infeasibility detection; BFGS uses Armijo only (no Wolfe
curvature condition); no derivative-free path exists, so an objective
that cannot flow duals cannot be optimized at all today.

**Design sketch.** Mirror the linalg seam at the package contract level:
a tier-1 answers the same {x, fx, iters, converged} record behind the
same names. Candidate: NLopt (the nearest thing to a standard C API;
libnlopt-dev is in Ubuntu; SLSQP and interior-point for constraints,
COBYLA/BOBYQA/Nelder-Mead for derivative-free). Differences from the
LAPACK case, so the implementer is not surprised: (1) the performance
argument is weak — objective evaluations run in Cozy either way, and
the FFI crosses PER EVALUATION via callbacks from C into call_value, an
inversion the linalg seam never needed; the win is robustness and
algorithm breadth, not speed. (2) License diligence required: NLopt
mixes MIT and LGPL parts; select algorithms accordingly or document the
linking story. (3) Selection: a BACKEND-style Makefile seam or a
separate package (optim1.cz) loading a native-backed builtin — decide
at implementation time; the record contract is the invariant either way.

**Triggers (either fires the revisit):** the first real problem where
optim.cz fails to converge or is painfully slow on a legitimate
formulation; or the first objective that cannot flow duals (external
code, gated builtins) and therefore needs derivative-free.

## 5. Record reflection (the trio)

**Motivation.** Neutrino's fields(r) can see a record's names, but no
code can use a name dynamically: field access is spelled with literals
only. Friction transcripts: no package can write a generic key=value
parser, serializer, record merge, or field-mapped utility; readtable
returns records only because C builds them. String-to-record conversion
is impossible in userland (string-to-array, by contrast, is a pipeline —
strsplit ~> trim ~> num — and needed nothing).

**Sketch.** Two additions plus one inheritance, functional in style:
- getfield(r, name) — dynamic read; error on missing (strict, like keep).
- setfield(r, name, v) — returns a NEW record with the field added or
  replaced (records stay immutable values).
- {} — the empty record, which Neutrino already has (conformance carries
  it): construction is a FOLD, growing {} by setfield one field at a
  time.
**Repair note (caught by a usage question before a line was written):**
the first draft specified record(names, vals) — construction from
parallel arrays — which is incoherent: passing vals requires a container
of mixed-kind values, i.e. the heterogeneous list entry 6 rejects as
Octave's cell array. Two docket entries in quiet contradiction, exposed
by asking "how do I iterate columns?". The setfield fold needs no such
container and replaces the constructor outright. Canonical idioms:
  fields(t) ~> (fn n -> mean(getfield(t, n)))          % consume, uniform
  colmap = fold {} over names with setfield             % produce a table
table.cz's colmap/select/filter/summary are all the second shape.
With these, generic record map/filter/merge, k=v parsing, and
serialization round-trips (str one way, parse + record the other) all
live in packages. Same reflection family as ast(f) (entry 4b): the core
exposes structure; the mathematics of it stays in userland.

**Trigger.** The first table-shaped package (statistics on named
columns) or the first serialization need that str() alone cannot
round-trip.

**Freeze compliance (inherited-syntax contract).** Three builtins, no
grammar change; every Neutrino program keeps its meaning.

## 6. The type inventory (decided; rejections recorded)

**The test.** A type earns kind-hood — a value-enum slot and promotion-
table rows — only if (a) it needs its own arithmetic, or (b) its
representation must be invisible for performance. Everything else is
records plus packages. Enforcement is structural: the charter requires
ONE promotion table stated once, and every numeric kind multiplies it;
parsimony is what keeps that document readable.

**Kinds (eleven total).** The Neutrino nine, frozen by the conformance
contract: int, float, bool, string, complex, array (2-D, dense; a matrix
IS a 2-D array — keep the unification), record, function, null. Plus
two additions: **dual** (entry 4a — own arithmetic, and the gradient
engine for optimization) and **sparse as a representation of array**
(entry 1 — legible in who, invisible in signatures, one promotion
table).

**Patterns, not kinds.**
- *Tables* = record-of-columns (readtable's existing shape) + the
  reflection trio (entry 5) + a table.cz package for select/filter/
  group-by. R's data.frame is a library convention; so is Cozy's table.
  Core owes at most a pretty-printer.
- *Sets* = set.cz over sorted arrays (union is unique of concat). A set
  kind waits for a hashing-performance friction transcript that does not
  yet exist.
- *Dates* = Julian day numbers as floats — finance.cz is the friction
  transcript FOR parsimony; no datetime kind.

**Rejected: lists (heterogeneous sequences).** This is Octave's cell
array — the most-regretted wart of the family Neutrino fled. It splits
the ecosystem (every function forever answers array-or-list) and its use
cases are covered: named heterogeneity is records; generic record work
is entry 5. Do not relitigate without a friction transcript that records
plus reflection cannot serve.

**Tensors (N-D): motivated, designed minimal, sequenced last.** The
owner's argument upgrades these from unmotivated to structural: the
derivative is a rank-raising operator (scalar field -> gradient ->
Jacobian -> rank 3), so a closed differential calculus generates
unbounded rank; and econometrics uses rank-3/4 moment tensors
(co-skewness, co-kurtosis) as a matter of course. Two design decisions
tame this:
- *Functions return tensors; there are no arrays of functions.* grad(f)
  is fn x -> vector, jac(F) is fn x -> matrix — rank-raising lives in
  function space (Neutrino's own d operator was the 1-D proof), and the
  type system only meets values at evaluation points. Optimization needs
  gradient + Hessian = rank <= 2: minimize never touches tensors.
- *When rank >= 3 values are needed* (third derivatives at a point,
  moment tensors), tensors arrive as a SEPARATE kind — never a
  generalization of array, which would shift edge behaviors under every
  builtin and endanger the conformance suite — with a deliberately
  minimal algebra: construction, indexing, slicing down to matrices,
  elementwise ops with scalars, and CONTRACTION. No general
  broadcasting: that is NumPy's complexity tax, declined by design.
**Trigger.** The first co-skewness/co-kurtosis workload, or the first
third-order derivative a session actually needs.

## 7. Namespaces — REVIEWED 0.0.23 (design confirmed; all claims re-verified
by execution in Cozy: sibling recursion via the record's global name, the
getfield dynamic door — getfield LANDED at 0.0.6, so "dot is literal-only
until getfield lands" below is satisfied — who's load groups inherited from
upstream 2.28 (clutter solved orthogonally, exactly as the baton predicted),
and the pack-then-prune trap reproduced verbatim: keep() of a record of
optimizer faces killed the first call on the helpers it hid. RULING, same
logic as the Neutrino anti-decision: the three instrument packages
(autodiff, optim, sparselin) are GRANDFATHERED flat — short daily-typed
faces are the feature, helpers are already tag-prefixed — and the record
namespace is the recommendation for future large-API packages. The law is
now written in PACKAGES.md "Writing your own", where authors will read it.)

## 7-old. Namespaces: records are the module system (with one law attached)

**Decision.** Cozy gets no module kind, no import statement, no namespace
syntax. Packages that want a namespace pack their public API into a
record — dist.cz's norm.cdf proved the pattern in Neutrino production —
and the reflection pair (entry 5) makes such records programmable:
fields(pkg) is the manifest, getfield the dynamic door. One mechanism,
no new kind: the type inventory's patterns-over-kinds philosophy applied
to modules.

**What the interpreter taught us (verified 2.19.3, and inherited by Cozy
unchanged).** Functions resolve global names at CALL time, not
definition time. Consequences, both directions:
- The pack-then-prune idiom is a trap: bundle helpers' callers into a
  record, keep() the record, and every call dies with "undefined name" —
  the namespace hides the face, never the body. Internal helpers remain
  globals forever; encapsulation by record is cosmetic. Convention, not
  mechanism, hides helpers: prefix them (pkg_helper) and document that
  keep() must spare them.
- The same late binding gives mutual recursion inside a namespace for
  free: fields may call sibling fields through the record's own global
  name ({isev = fn n -> ... p.isod(n-1), ...} works today).

**Ergonomics, recorded honestly:** aliasing restores brevity
(let ddx = symb.ddx — functions are values); dot is literal-only until
getfield lands; records are closed at construction (no plugin
registration without setfield); hot loops should alias fields to locals.

**Anti-decision.** Neutrino's packages stay flat-plus-subrecords as
evolved; migration would churn hundreds of verified transcript lines for
zero behavioral gain. Cozy-original packages should prefer the record
namespace from birth, with the helper-prefix convention in the package
authoring guide from day one.

## 9. The workbench — SHIPPED 0.0.32 (owner's ruling: "we are ready for the
GUI — it will facilitate econometric testing"). Dual engine, one page: cozy
--workbench is a ~180-line localhost HTTP server (127.0.0.1 only, no TLS or
auth — a loopback tool by declared scope) serving docs/ and running POST
/eval through the native interpreter; the page detects it and routes evals
there, falling back to the embedded wasm engine on GitHub Pages or file://.
New panes: Workspace (live who after every eval) and Packages (one-click
loads), plus native plot polling (COZY_PLOT_TERM=svg; the pane diffs GET
/plots). The browser is the rendering surface, not necessarily the compute
engine. v1 excludes debugger, editor completion, data viewer — each waits
on its own friction.

## 10. Real-typed LAPACK fast path (trigger FIRED by the owner: inv() is
slightly slower than Octave under OpenBLAS). Cause, confirmed in the
architecture: the tier-1 funnels ALL matrices through the six COMPLEX
routines (zgetrf/zgetri/zgesv/...), so real matrices pay ~2x memory
traffic and 2-4x flops versus Octave's dgetrf/dgetri dispatch. Design:
when elt == FLOAT, dispatch to real routines (dgesv/dgetrf/dgetri first —
inv and mldivide are the hot pair — then dsyev/dgeev/dgesvd), sharing the
existing invariance conventions; goldens are already backend-invariant so
the change is measured by the stress battery plus benchmarks, not new
goldens. PHASE 1
SHIPPED 0.0.36 (owner's ruling: real data on real routines — faster AND
more accurate): solve_d/det_d seam entries; OpenBLAS dispatches dgesv/
dgetrf when both operands are real (covers \, /, inv, det, negative
matrix powers via the one mldivide funnel); tier0 provides parity
wrappers. Measured on inv(700): 0.051s real vs 0.097s complex — 1.9x,
the predicted flop ratio — and the result is exactly real by
construction, no snap involved. PHASE 2 SHIPPED
0.0.37 (owner: "now do phase 2"): eig_sym_d/svd_d/chol_d seam entries;
OpenBLAS runs dsyev/dgesvd/dpotrf on real inputs; tier0 parity wrappers.
The real kernels do the O(n^3) work, then results convert INTO the
existing complex buffers so all downstream shaping (eigenvalue sort,
phase anchor, snap, demotion) stays single-path — no new divergence
class. Measured under OpenBLAS at n=400: symmetric eig 3.5x, svd 3.1x;
residuals at machine precision. PHASE 3 SHIPPED
0.0.47 (the owner's profiling found A*A at 12 SECONDS — matrix multiply
had never left the boxed interpreter loop, one refcounted scalar_arith
per multiply): gemm_d/gemm_z seam entries (row-major via the
C^T = B^T A^T transpose identity, zero copies); typed fallback loops so
even tier0 gains 8x (12.1s -> 1.49s); int matmul stays exact int64 with
documented wrap; dual/hyper-dual keep the boxed loop for chain rules.
(SUPERSEDED 0.1.69, entry 37: dual and hyper-dual products are real
products of their planes; the boxed loop remains the fallback.)
OpenBLAS measured: A*A(1000) 12.1s -> 0.045s, 267x. One golden repaired
on principle: dgemm leaves -1e-17 where the boxed sum left +0, so the
rounding family now canonicalizes its zero (round(-eps) must not print
-0). ALSO: per-eval worker threads with explicit QOS_CLASS_USER_
INTERACTIVE on Darwin (A*A parity across surfaces proved the residual
workbench inv gap is Accelerate's pool QoS, not process scheduling).
RESIDUE CLOSED 0.1.3
(owner's override, "we need this for non-economists"): eig_gen_d via
dgeev with the paired-column unpacking (wi>0 marks a conjugate pair;
columns j, j+1 carry Re/Im), converting into the existing complex
buffers so the sort/anchor/snap downstream stays single-path. 1.16x at
n=400 (eigenwork dominates), residual 3.6e-14, zero golden casualties.
Formerly: real nonsymmetric
eig stays complex-funneled until dgeev's paired-column eigenvector
format earns its unpacking (trigger: a profiled real nonsymmetric eig
hot path).

## 11. Session arena retention — SHIPPED 0.0.38 (owner: "do entry 11 now").
Two coordinated changes: (1) the env OWNS its binding names — strndup at
define, freed at env_free/env_clear/clear/keep's five drop sites — so a
let no longer pins its line's source; (2) the compiler sets
I->line_borrows_src when compiling anything whose runtime values point
into source (lambdas via chunk->src; record literals AND the fan-out
desugar's OP_RECORD, whose keys are non-owning) and all four session
hosts (repl, vmtest, wasm, workbench server) retain arena+src only when
flagged. Found-by-goldens: the session-block suite caught the env-name
borrow instantly (use-after-free on 'acc'), and the BOOK caught the
fan-out record emission the AST-level flag missed — the lattice working
exactly as designed. Peak RSS over 2000 closure-free evals: 110 MB ->
2.6 MB; the stress plateau bound is now ENFORCING.

## 11-was. Session arena retention (trigger FIRED by the stress suite on its
first run: peak RSS 8.6 -> 112.7 MB over 2000 closure-free evals). Every
line's parse arena + source is retained for closure-source lifetime,
unconditionally. Design: free the arena/src when the compiled line created
no closure (cheap flag from the compiler), or refcount chunks so retention
follows references; the workbench server shares the fix. Acceptance: the
stress long-session tier's plateau bound flips from reporting to
enforcing.

## 12. Workbench warm compute thread — PARKED. If the owner's experiments
(VECLIB_MAXIMUM_THREADS=1 both surfaces; a tight eval loop in the
workbench) implicate cold-start, the design: one dedicated compute
thread created at server startup at USER_INTERACTIVE QoS, fed evals
through a condition variable, optionally kept warm with a micro-gemm
heartbeat during idle — so Accelerate's pool never parks. Trigger: the
experiments; not another blind lever. The 0.0.47 worker and 0.0.48
dispatch entry stay (harmless, and the dispatch door is the correct
context regardless).

## 13. Default parameter values — PARKED (owner: "add the entry", 0.0.53).
The asymmetry: builtins have arity ranges (median(A) | median(A, dim));
user closures are fixed-arity, which has bitten once in 53 releases
(demo() vs demo(k), resolved by a better zero-arg interactive design).
The minimal extension closing it: fn x, tol = 1e-8 -> ... — defaults on
trailing parameters give closures the same min-to-max arity builtins
enjoy. Additive syntax (previously illegal shape, per the charter's
inheritance contract); moderate cost: parser accepts = expr after a
parameter, the closure carries an arity range plus default thunks or
values, calls below max arity fill from defaults. Design questions to
settle at implementation: evaluate defaults at definition (value
semantics, consistent with value-capture upvalues) or at call (Python's
scar says definition-time, but definition-time capture of MUTABLE state
is a non-issue here — values are immutable); defaults referencing
earlier parameters (fn a, b = a -> ...) — probably yes, evaluated
left-to-right at call. NOT in scope: full variadics — nothing has asked.
TRIGGER: friction transcripts — a package API sprouting an awkward name
family (f / f_tol / f_tol_maxit) or callers passing null placeholders
where one optional would do. One demo() incident, already better-
solved, does not fire it.

## 14. Optimization backend seam — TRIGGER FIRED (owner's ruling after the
AL stall bug, 0.0.59: "optimization will be a very important part of Cozy;
it has to run the best stuff in the background"). This is the charter's
founding capability 3, arriving the chartered way: through a friction
transcript. DESIGN, mirroring the linalg seam (entry 10's pattern):
- Build-time backend: OPTIM=nlopt (orthogonal to BACKEND=). NLopt 2.7.x
  — C API, MIT-core, in Ubuntu (libnlopt-dev) and Homebrew. tier0 =
  the pure optim.cz implementations, kept forever (wasm ships these;
  parity is the conformance guarantee).
- One builtin family: nlmin(f, x0, opts) with an options record
  {alg = "slsqp" | "lbfgs" | "bobyqa" | "cobyla", eq, ineq, lb, ub,
  xtol, maxeval}. packages/optim.cz keeps its public API and
  DISPATCHES: minimize/minimize_con/maximize_con route to nlmin when
  buildinfo().optim == "nlopt", else run the tier0 path unchanged.
- The distinctive wire: Cozy's EXACT derivatives feed the gradient
  algorithms — the objective trampoline evaluates f with dual seeds
  and hands NLopt analytic gradients; no finite differencing anywhere.
- Callback discipline (the error-path lesson, LESSONS §2): the C
  trampoline re-enters the interpreter like map does; a runtime error
  in the user's objective must NOT longjmp through NLopt's frames —
  local setjmp in the trampoline, set an abort flag, return NaN, call
  nlopt_force_stop, re-raise after nlopt returns.
- Transcript posture: optimizer output in books/goldens pins
  INVARIANTS (residual bounds, constraint satisfaction, convergence
  booleans), never raw iterates — different algorithms legitimately
  land on different last digits (the 15.5 recapture already models
  this).
- Release ladder: (1) SHIPPED 0.0.61 — OPTIM=nlopt flag, nlmin builtin
  (slsqp/lbfgs/bobyqa/cobyla; eq/ineq mconstraints with dual-Jacobian
  trampolines; lb/ub/xtol/maxeval), buildinfo().optim, trampoline
  error-trap per the callback discipline; measured: the life-cycle
  problem 0.07 s (tuned AL) -> 0.00056 s (SLSQP + exact gradients).
  (2) SHIPPED 0.0.61 — minimize_con/maximize_con dispatch by
  buildinfo; the 15.5/15.6 fences moved to build-invariant fixed
  precision per the transcript posture; FULL SUITE GREEN under both
  OPTIM=none and OPTIM=nlopt; (3) Mac acceptance (brew nlopt; every Darwin trap
  in the almanac applies to the new C boundary); (4) BOBYQA/COBYLA +
  a book problem exercising derivative-free; (5) global methods when
  a transcript asks. NLopt-to-wasm SHIPPED 0.1.20 (owner's ruling,
  audit item 7): a vendored C subset of NLopt 2.11 (third_party/nlopt,
  the C++ StoGO/AGS omitted, hand-written nlopt_config.h) compiles
  into the web bundle and into the wasm vmtest — buildinfo().optim is
  "nlopt" in the tab, the optim package dispatches to SLSQP there, and
  the WASM RITE (make test-wasm: the full golden suite run through the
  browser engine under node) proves it. LAPACK-to-wasm stays parked:
  tier0's 0.1.14 real kernels already cover solve/det/matmul in the
  browser; eig/svd remain hand-rolled there. TRIGGER unchanged: the
  first real browser session where a spectrum makes you reach for the
  desktop.

## Binder syntax — SHIPPED 0.1.4 (owner's arc 4). minimize[x = x0] E,
maximize[...], nlmin[...] desugar to name(fn x -> E, x0); previously
such phrases always arity-erred at runtime, so the redirect is
additive. All other callables keep the sigma reduction meaning.
Entry 13 (default parameters) SHIPPED 0.1.9:
fn x, tol = 1e-8 -> ..., trailing-only (parser-enforced with a
teaching message), evaluated at CALL TIME left-to-right in the
function scope — so later defaults reference earlier parameters
(fn a, b = a * 2, c = a + b works). Mechanism: one earned opcode,
OP_ARGDEF slot,off — the VM pads absent arguments with null and the
compiled prologue fills any null slot from its default, which also
makes an explicit null request the default (skip a middle parameter:
g(10, null, 99)). Closure arity is a range in both call paths and
both displays (<fn/1..3>); synthetic lambdas (sections, ~>, binders)
carry no defaults list and compile as before. 658-program fuzz batch
mixing defaults with sections, pipes, and HOFs: ASan-clean.

## 15. Missing values — DESIGN WRITTEN (owner: "critical"), trigger live.
The composable answer, per the data-frame lesson (the best feature
required no features): MISSING IS NaN, embraced — float NaN already
propagates through arithmetic, LAPACK, and reductions exactly as
missingness should, and mask indexing already gives the skip idiom
(x[!isnan(x)]). Rejected: a distinct NA kind with validity bitmaps —
new storage in every element type, and hardware does not preserve NaN
payloads through arithmetic, so an NA/NaN distinction quietly rots
(R's own ambiguity). The thin honest layer to build: ismissing (isnan
by another, intent-bearing name; on string arrays tests ""); readtable
reads empty/NA/NaN cells as NaN instead of poisoning the parse (the
actual gap today); dropmissing(t) for row-wise deletion on a
record-of-columns; an "omit" option on mean/sum/std/median for the
one-liner case. Strings: missing reads as "". SHIPPED 0.1.7:
ismissing (NaN-with-intent; "" on strings), NA/NaN/nan CSV cells read
as NaN (empty cells already did — a quiet inheritance), dropmissing on
records-of-columns, and "omit" on mean/sum/std/median via one shared
filter hook. tests/64_missing.test pins every piece. RESIDUE: the
holey-CSV book problem rides with entry 16's time-series problem
(one dataset, both lessons).
AUDITED 0.1.31 (owner: "this is important"): "propagates through
reductions exactly as missingness should" was the design and not the
fact. sqrt/log/asin/acos/acosh/atanh sent nan up the complex tower
(their test was "in domain, else complex"), min/max kept whichever
operand a bare comparison started from, sort's comparator was not a
total order, median/quantile inherited that, sign(nan) was 0. All now
obey the one rule — nan in, nan out; never complex; sorted last — and
"omit" reaches min, max and quantile. The rule is in the manual's
section 3 and pinned by tests/72_nan.test. unique keeps every nan
(nan equals nothing) by its documented choice.

## 16. Dates — DESIGN WRITTEN (owner: "critical"), trigger live.
A Date value/element kind whose REPRESENTATION is a double: days since
epoch, fractional time-of-day — so comparison, sorting, ranges
(weekly sampling as date : 7 : date), mask indexing, and lags by
subtraction all work with zero new machinery. What the kind adds is
display (a date column prints as dates; tables stay self-describing)
and STRICT dimensional algebra in the strictness-doctrine tradition:
Date + number -> Date, Date - Date -> number (days), Date * anything
-> error. Surface: date("2024-03-15") ISO parsing, today(), datestr,
year/month/day/quarter/weekday extractors, readtable auto-typing ISO
columns, date tick labels in the plot backends. Missing dates are NaN
inside Date arrays (entry 15 unifies). Rejected: bare datenums (tables
stop being self-describing) and calendar-object zoos (time zones and
civil-time edge cases stay out until a transcript demands them; UTC
days only). SHIPPED 0.1.8: VAL_DATE/ELT_DATE
double-backed with civil-calendar print (Hinnant algorithms), the full
strict algebra and comparisons, date columns in matrices and sort,
date()/datestr/today/year/month/day/quarter/weekday, readtable ISO
auto-typing with NaN holes, tests/65_dates.test (leap day pinned), the
thirteenth manual kind. RESIDUE CLOSED 0.1.18:
date ranges (d0 : days : d1 — the design's weekly-sampling claim now
true), date tick labels on all three plot backends (year / year-month
/ full-date grain by span), packages/ts.cz (lag/diff/growth/movavg
NaN-headed same-length; hpfilter; acf/pacf by Durbin-Levinson; arfit),
and Problem 15.11 — a holey dated quarterly CSV end to end, entries
15+16 in one workday fence. save() also learned Date, shelf-awareness
(load lines instead of dumped package source), and a browser download
hook.

## 17. One binding regime — PARKED BY RULING (owner, 2026-08-20),
recorded as an override of the charter's fix-from-day-one list. The
facts as reviewed: @ resolves by name while parameters live in slots;
the ~> desugar's _@e rewrite keeps every hot path slot-bound, so the
runtime cost is nil (name lookup only on plain-pipe stages, once per
stage). The debt is trap surface for FUTURE binder-flavored features,
not performance. TRIGGER: the next docket entry that binds @ or
introduces a scope form (a new binder, nested-pipe disambiguation,
module work) — do this cleanup FIRST, on one regime, before that
feature lands. Acceptance when it fires: delete rewrite_at_to_elem,
compile @ to a slot, all goldens pass byte-for-byte.

## 18. Package docstrings — SHIPPED 0.1.22 (owner: "the same model we have
for builtins"). The docstring law: the comment block directly above
`let NAME = fn` is NAME's documentation. The parser captures the span
(zero copies — closures already keep their source alive), the chunk
carries it, and help renders it in the builtins' shape: signature from
the code (defaults included), description from the block, "e.g." lines
as examples. Examples written `e.g. EXPR %= EXPECTED` are executed by
the suite after loading the package (tests/verify_pkgdocs.py, in make
test), which also LINTS: every package function has a description and
an example, or an `internal:` block. help("pkg") lists a loaded
package's functions with their first line; help("name") asks by name
(no autocall). tools/pkgdoc_fill.py fills `%= ?` placeholders. 150
examples over 11 packages + the generated demo. Rejected: a separate
doc file per package (drifts) and docstrings as string literals in the
language (ceremony; the comment block was already the convention).
The audit paid immediately: finance.cz shadowed the today/datestr
builtins, ts.cz shadowed the diff builtin, and hdual collapsed a
1-element array to a scalar (the n=1 Newton) — three bugs no user had
reported, all found by writing and executing the examples.

## 19. Schur decomposition — SHIPPED 0.1.31 (owner's request, for
second-order DSGE solutions: the generalized Sylvester equation is
solved on Schur forms). schur(A) -> {U, T}; real input gets the real
form (quasi-triangular, 2x2 blocks standardised as LAPACK's dlanv2
does), "complex" or complex input the triangular one. The seam grows
schur and schur_d; tier0 gets its first kernels written for this
repository rather than inherited (Francis double shift, real; Wilkinson
shift, complex; both accumulate, take exceptional shifts, and scale a
matrix of extreme size), and the openblas backend calls dgees/zgees.
DECIDED: eigenvalue order along T is the backend's, documented as
unspecified — canonicalising it would need block swapping (dtrexc),
which is the next feature (an ordered Schur form, and with it QZ, is
what a Blanchard-Kahn solver built on Schur forms needs), not a
convention to fake. Tests therefore pin invariants. DECIDED: tier0 now
isolates eigenvalues by permutation before iterating (dgebal's
permuting half; no scaling half), in eig as well — without it tier0 and
LAPACK disagreed in the third digit on a large triangular matrix
written lower instead of upper, both being backward stable. RESIDUE:
ordered Schur (select which eigenvalues come first), QZ, and a
Sylvester solver on top.
ORDERED 0.1.32: ordschur(s, select) -> {U, T, k}. The seam grows
ordschur and ordschur_d (in place; a stable partition; nonzero if an
exchange was refused). DECIDED: selection by keyword is computed in
eval.c from T, never by the backend, so "udi" means the same
eigenvalues everywhere; k is returned because every use (counting
stable roots against predetermined variables) needs it and recounting
it outside would use a second threshold. DECIDED: a refused exchange is
an error, not a warning with a half-ordered form. RESIDUE: QZ (the
generalized form, for singular lead matrices) and a Sylvester solver.

## 20. The power operator and the tower — SHIPPED 0.1.32 (owner's
ruling). x^y with x < 0 and y fractional returned C's nan while
sqrt(-4) was 2i: the one arithmetic operator outside the tower. It is
inside now — principal value, exact at the quarter turns — and complex
exponentiation, the "not supported yet" it implied, came with it.
REJECTED: returning the real odd root for (-8)^(1/3). 1/3 is not a
third in floating point, no test on y can know a root was meant, and
the principal value is what exp(y log x) and every other system with a
tower returns; cbrt is the real root and says so. KEPT: dual numbers
raise an error here (the promotion law: dual and complex do not mix).

## 21. Occasionally binding constraints — SHIPPED 0.1.33 (owner's
request). dsge.occbin(ref, alt, opts): Guerrieri and Iacoviello's
piecewise-linear method. DECIDED: the two regimes are two compiled
models, not tags on equations — the package has no parser of its own
for a constraints block, a model is already a value, and "the same
model with one equation changed" is one line of Cozy. DECIDED: bind and
relax are functions of a record of columns (the whole look-ahead path at
once, in levels, the shape dsge.simulate returns), not strings: no
second expression language, vectorised by construction, and anything
the language can say can be a constraint. DECIDED: validation is
against Dynare's OccBin, not against a second implementation of ours —
the method is an algorithm, not a theorem, and agreement to rounding
error on a linear and a nonlinear model is the evidence
(tests/ref_occbin.py). RESIDUE: two constraints (four regimes); a
workbench that reads Dynare's occbin_constraints block.

## 22. Second-order solutions — SHIPPED 0.1.34 (owner's request; the
reason for entries 19's schur). dsge.solve2 and simulate2, irf2,
mean2. DECIDED: never build the Hessian. The solution needs H applied
to pairs of first-order directions, and hdual(v, d1, d2) with hdual12
returns exactly that for all equations in one pass — exact, (nx+k)^2/2
passes, no n x (3n+k)^2 array, no sparsity bookkeeping. DECIDED: the
generalized Sylvester equation is solved on complex Schur forms, column
by column, in the package (Cozy), not by a new kernel: n nx^2 unknowns
separate into nx^2 triangular systems, 0.2 s for a 28-variable model.
A real-arithmetic recursion on the real forms would be faster and is
not needed yet. DECIDED: states are the variables that appear with a
lag, so the Kronecker blocks are nx^2 wide, not n^2. DECIDED: pruning
is the only simulation offered at second order — the unpruned
recursion explodes, and offering it would be offering a trap.
DECIDED: validation is against Dynare, coefficient by coefficient,
including a medium-scale model translated mechanically from its .mod
file (tests/data/nk_baseline.cz). LEARNED: auxiliary variables for
leads of two periods are a first-order device unless the whole
nonlinear term is moved (fs2000's risk correction was off sixfold
with everything else right). RESIDUE: second-order variances and
autocorrelations (the pruned state space); correlated shocks; third
order.

## 23. Scale-free kernels and rcond — SHIPPED 0.1.35 (owner's request:
"speed up the decision-rule solver on the built-in backend"). The
profile said the solver was an SVD in a loop; the SVD said more.
LEARNED: an absolute threshold in a numerical kernel is two bugs. For a
small matrix it is met before the work starts (svd wrong below 1e-7,
symmetric eig below 1e-15); for a large one it is never met (every
call ran all its sweeps). The same line of code was the correctness
bug and the performance bug. DECIDED: every stopping rule and every
tolerance in the linear algebra is relative to the matrix — in the
kernels (Jacobi rotations skipped by LAPACK's relative test, sweeps
ended by "nothing rotated", power-of-two scaling so the scaling is
exact) and above the seam in eig (symmetry, noise snapping and pair
ordering are relative to the largest entry, not to 1). The contract is
eig(cA) = c eig(A), svd(cA) = c svd(A), rcond(cA) = rcond(A).
DECIDED: the built-in general eig is Schur plus back substitution
(ztrevc's method), not QR plus inverse iteration: n^3 not n^4, and an
eigenvalue with two eigenvectors gets two. DECIDED: rcond computes
norm1(inv(A)) through the existing solve kernels (A X = I) rather than
estimating it behind a new kernel: no new seam, the same number on
every backend, and the cost is that of inv. DECIDED: the dsge solver's
singularity guards keep their thresholds (1e-13, 1e-14) with the
1-norm number in place of the 2-norm one; the two differ by at most a
factor n and the guards are for matrices that are singular, not
ill-conditioned (the residual check on the solvent is what protects
the answer). LEARNED: no test used a matrix whose entries were not of
ordinary size; stress/kernels.cz now runs every decomposition from
1e-150 to 1e150. RESIDUE: the built-in svd and symmetric eig still do
real problems in complex arithmetic (a real path would be about four
times faster); the dsge linearisation and the interpreter's own
overhead are now most of a solve.

## 24. A covariance under second order — SHIPPED 0.1.36 (for the DSGE
workbench's second-order solutions; entry 22's residue "correlated
shocks", in part). DECIDED: the generality goes into the package's
internals (dg_second, dg_mean2 take a covariance matrix) and not into
its interface: dsge.model still has independent shocks with an sd each.
A public `corr` would have to mean something in irf, moments and
vardecomp too (which innovation is "one standard deviation of e" once e
and u move together is a convention, Dynare's being Cholesky in the
order declared), and that is a design question for its own release. The
workbench already owns that convention for first order and now passes
the covariance for second. DECIDED: derivatives stay with respect to the
shocks themselves, not to orthogonalised innovations, so a shock whose
variance is zero keeps its place in the rule. RESIDUE: correlated shocks
in the package's interface.

## 25. The interpreter's own overhead — SHIPPED 0.1.38 (entry 23's
residue "the interpreter's own overhead"; owner-triggered: "it costs
nothing in precision"). Profiling said the bytecode loop was not where
the time went. In array code it was the generality of the elementwise
kernels (box, dispatch on kind, repack: about 60% of
`sin(x).^2 + cos(x).^2`); in sorting, qsort's comparator on boxed
values; in scalar code, the environment (an allocation per scope, names
compared as strings up the chain). DECIDED: fast paths beside the
general kernels, not instead of them -- the general path stays the
definition, a fast path must reproduce it to the bit and decline
whenever an element would change the result's type, and
tests/80_fastpaths.test plus a differential run against the previous
binary are the proof. DECIDED: x^2 is x*x in both scalar and array
kernels (correctly rounded; the only result that may differ from
0.1.37, in the last bit, toward the exact value). DECIDED: sorting is
stable by construction (merge below 4096 elements, LSD radix on a
monotone key above), which is what glibc's qsort happened to give and
the C standard does not promise. DECIDED: the hash index of a large
environment is a checked shortcut, never the truth: eval.c edits the
global environment's arrays in five places (clear, keep, load groups),
and a table that had to be told of each would be a bug waiting; a hit is
verified against its slot and a miss falls back to the scan. DECIDED:
dsyevd/zheevd/dgesdd/zgesdd on the LAPACK backends (the drivers NumPy
uses; ten times faster with vectors at n = 1000, residuals no worse).
REJECTED for this release: compile-time slots for let and loop
variables. It is the right fix for scalar loops (a lookup would be an
index), but `eval`, `names` and `who` see a function's locals through
the environment chain today, and closures snapshot free variables by
looking them up at creation; slots change what those mean and need
their own design. TRIGGER: scalar-loop speed becoming the complaint, or
a JIT-shaped ambition. RESIDUE: the dispatch loop itself (about sixty
machine instructions per bytecode, largely 40-byte Values copied by
value); the built-in backend's eig and svd, untouched here; prod, cumsum,
var/std and the dim-wise reductions, still on the general path.

## 26. Locals in frame slots — SHIPPED 0.1.39 (entry 25's REJECTED item;
owner-triggered: "now do the compile-time slots for let and loop
variables"). Entry 25 parked it on a premise that turned out false: that
`eval`, `names` and `who` see locals through the chain of scopes. A
frame's scopes were private to vm.c; `eval` has always run against the
session. The compiler already classified every name; only the emission
changed. DECIDED: every local is a slot of its frame (self, parameters,
then chunk->nlocals more), a top-level statement gets a frame of its own
locals, and names are for globals only. DECIDED: scope semantics are
kept by emptying a scope's slots where the scope ended
(OP_CLEAR_LOCALS; OP_FOR_NEXT empties the loop variable when the loop
runs out), which also keeps the moment values are released. DECIDED: an
empty slot is a null with a mark no program value has; stores into slots
wash nulls, so the mark cannot be forged. DECIDED: a `let` that is a
direct statement of a block or loop body has run before anything after
it in its scope, and is read unchecked; a `let` in bare parentheses can
be skipped and is read with OP_GET_LOCAL_OR, whose fallback is the
compiled resolution of the name outside that let (outer local, upvalue,
global) -- the lexical version of what the chain did. Two corners differ
from 0.1.38 and are in the changelog (a parenthesised let as a whole
function body no longer defines a global; a skipped let no longer hides
a parameter or captured variable of its name). Both old behaviours were
accidents of the chain starting at the session inside a function.
DECIDED: `@` is a local of its pipe; OP_GET_AT remains as the error for
`@` outside one. DECIDED (same release, because the profile after slots
demanded it): the VM's ip and sp are C locals written through to memory
at every change -- memory is always what a helper, the error sweep or a
backtrace expects, so nothing else had to change -- and the two-numbers
case of a binary operator is a shared inline (nrt.h). MEASURED AND
REJECTED: an SSE2 store to avoid store-forwarding stalls on freshly
built values (5% on one benchmark, nothing on the rest, and x86-only);
a hand-inlined retain/release without the ip/sp change (fewer
instructions, slower, because the wait was on the memory round trip).
LESSON: instruction counts (callgrind) pointed at the wrong thing twice;
only timing variants side by side found the stack-pointer chain.
PROOF: tests/81_slots.test; 10,000 generated programs identical between
0.1.38 and 0.1.39; sanitizers clean. FOUND ON THE WAY: `map` packing
arrays and records as numbers (fixed, changelog). RESIDUE: dispatch
(a switch, a line-number store per instruction), 40-byte values, a
capacity test per push; a VM run per element in `map` and the indexed
reductions; the 0.1.38 environment pool, now idle; global variables are
still found through the hash index (a per-site cache would be the next
step if top-level loops matter). TRIGGER: a workload where scalar loops
dominate after this, or the pool removed as housekeeping.

## 27. Globals remembered in place; the pool retired — SHIPPED 0.1.40
(entry 26's residue; owner-triggered: "now remove the idle environment
pool and cache global lookups"). DECIDED: one EnvCache per entry of a
chunk's name pool (names are pooled by source position, so this is one
per place a global is written): {generation, slot, the environment's
own string for the name}. A hit needs all three to hold. DECIDED: the
generation changes only when a binding is ADDED (env_define's append),
from a counter shared by all environments, so no two environments ever
show the same one. That is the whole of what has to be told, and
env_define is the one place that adds. REMOVALS are done by eval.c
editing the arrays (clear, keep, the load groups: truncate, compact,
swap-remove) and are deliberately not told, for the reason entry 25
gave for the hash index. The argument that this is safe: the
environment owns exactly one string per binding; a removal frees that
string and moves the survivors by pointer; no string is allocated into
an environment without a new generation. So within one generation a
slot holding the remembered pointer holds the remembered binding, and
since nothing was added it is still the newest of its name. REJECTED:
comparing the name at the slot instead of the pointer (correct, but a
memcmp per use, and the pointer test is the stronger statement);
bumping the generation in the five removal sites (a table that has to
be told). DECIDED: assignment uses the same entry and tests
`slot >= n_protected` live, so a remembered library binding is never
written. DECIDED: the 0.1.38 environment pool is removed outright; with
one environment per session it could only ever hold nothing. FOUND ON
THE WAY: the elementary functions read non-numbers as doubles (fixed,
changelog); the second bug in two releases surfaced by diffing two
interpreters on generated programs -- the noise differs between runs,
so it shows as a difference even where both are wrong. PROOF:
tests/82_globals.test; 10,000 generated sessions identical to 0.1.39.
MEASURED: 5 to 10% on loops over short-named globals and builtin calls,
25% with long names; nothing on loops over locals. RESIDUE: as entry
26, minus these two.

## 28. One run of the VM for a map — SHIPPED 0.1.42 (entry 26's residue
"a VM run per element"; owner-triggered: "make map and the indexed sum
fast"). The indexed reduction is the language's showpiece notation and
was slower than the loop it replaces. DECIDED: vm_call_each(callee,
{argc, next, take, ctx}): the VM calls the closure, hands each result to
`take`, asks `next` for the following arguments, and re-enters the SAME
frame (closure kept in slot 0, arguments stored, locals emptied, ip 0,
marks and the 'end' stack reset). While take and next run the VM shows
no frame (nframe 0, stack one deep), so an error they raise is swept and
backtraced exactly as an error after a finished call_value was. Errors
leave through I->jmp as before; bi_map's own cleanup is unchanged in
shape. A builtin callee is called in a plain loop. DECIDED: map writes
Int and Float results into the result array directly and leaves that
path, by boxing what it has, at the first other kind; pack_array remains
the definition for everything else, so no mixture is packed by new code.
MEASURED, AND THE LESSON AGAIN: making the calls in one run halved the
instruction count and changed the time by nothing; the time was in the
forty-megabyte temporary (first-touch page faults) and in tearing the
frame down and building it up. Frame reuse and the typed result are what
moved the clock. DECIDED: an Int or Float squared joins binop_numbers.
REJECTED: fusing range, map and reduction into one pass (a compiler
change; the two arrays cost about 2 ms per million); converting the
numerical routines' call_f1 to the same mechanism (their call pattern is
the algorithm's, not an iteration, and a call is a smaller share of
their work); a cheaper nested run for every call_value (it means
replacing the jmp_buf save and restore at some thirty sites). FOUND ON
THE WAY: Bool mixed with numbers was stored as numbers (fixed, as the
matrix literal's error). PROOF: tests/83_map.test from the 0.1.41
binary; 6,000 generated sessions. RESIDUE: the three rejected items;
dispatch and 40-byte values as before. TRIGGER: reductions over short
ranges in inner loops (fusion); root-finding or quadrature dominated by
call overhead.

## 29. Reductions without the arrays nothing reads — SHIPPED 0.1.43
(entry 28's rejected item, owner-triggered: "now fuse the range, map and
reduction into one pass"). BUILT AND MEASURED FIRST: a streaming fold
(an Int fold by the scalar operator, a shadow sum in doubles for the
case that a Float arrives later, a log of the numbers for the case that
anything else does). It reproduced 0.1.42 and was slower on Int results
(54 vs 47 ms per million): three updates per element against one store
and a tight loop afterwards. And the log could not be dropped: when the
300th result is complex the general path needs the first 299 as they
were, and nothing short of keeping them gives that for every kind and
every reducer. REJECTED on both counts; with it went the duplicated
statement of how sum and prod promote. DECIDED: keep what paid.
(1) An Int range under `~>` in a pipe is compiled as its three numbers
and counted through; int_range_count / int_range_at are the single
definition, used by make_range too. (2) For the builtin sum and prod and
at most 256 elements the numbers go to a stack buffer and the reducer
reads them through a stack ArrObj header; restricted to those two
because they are known to keep nothing of their argument (a reducer
that returned its argument retained would keep a pointer into a dead
frame). (3) Otherwise map's own run fills a real array and the reducer
is called on it as a value, so a redefined `sum`, any other builtin and
user functions are untouched in meaning. DECIDED: the function that
calls setjmp (map_calls) is separate and holds only pointers; the first
draft had locals across the jump and GCC refused it, the same failure
the owner hit in 0.1.38-0.1.40. That is now the rule for new code: a
setjmp function has no locals of its own. FOUND ON THE WAY: cumsum's
leak on a non-number, sort's qsort(NULL, 0) (fixed). PROOF:
tests/84_reduce.test from the 0.1.42 binary; 10,000 generated sessions
identical at 17 digits. MEASURED: 20% on a three-term sum in a loop,
about 10% on a million terms. RESIDUE: the result array of a long
reduction; the closure made per evaluation of the line (two mallocs);
resumable reducers, if a streaming reduction is ever wanted again.

## 30. The body of a reduction, inline — SHIPPED 0.1.44 (entry 29's
residue "the closure made per evaluation of the line"; owner-triggered:
"now avoid creating the closure each time the line runs"). CONSIDERED: a
pool of closure objects (saves two mallocs of the seven hundred
instructions a three-term sum spent on being a function; the calls and
the nested run stay); a closure cached in the frame and re-filled (the
same, with a new kind of slot); a constant closure when nothing is
captured (helps only at top level, where variables are globals).
DECIDED: do not make the function. The compiler recognises
(src ~> fn k -> body) |> r, the desugared index notation, and when
inline_ok says so emits RED_BEGIN / RED_NEXT / body / RED_STEP / RED_END:
k is a local of the enclosing frame, the body's scope is emptied per
element as a loop body's is, and the results go to a Collect in a stack
of them the VM keeps beside the marks (reductions nest; none is left
except by its END or by an error, which the handler sweeps). DECIDED:
the collector is map's, moved to nrt.h as Collect, so the kind of the
result and its errors are one piece of code for map, the function path
and the inline path. DECIDED: what may be inlined is what cannot tell.
As a function the body (a) returns from itself, (b) cannot see an outer
pipe's @, (c) reads enclosing locals as snapshots taken when the closure
was made -- after the reducer expression, before the range -- and
assigns to its own copies. So: no `return`, no free `@`, no assignment
to a name that is a local of any enclosing compiler, and neither the
reducer nor the range may assign or declare. Then no enclosing local
changes between the snapshot and the last element (callees cannot write
a caller's locals), and reading the live slot is reading the snapshot.
inline_ok answers no for any node kind it does not list. loop_floor
keeps break/continue inside the body; index_dim is reset so `end` does
not reach out. VISIBLE: the anonymous frame leaves backtraces; recursion
through a reduction is frames, not nested runs. MEASURED: one
instruction per element for take+next+loop (RED_STEP) instead of three,
or the long case was 20% slower than the call it replaced; reading the
body's value by field, not by copy. Short reductions -31%; long ones
equal, at half the instructions (latency, entry 26). FOUND ON THE WAY
(the reason to look at depth at all): VM_MAX_DEPTH never protected the C
stack -- about 5 KB per nested run, 1800 allowed, 8 MB available -- and
0.1.43's two-kilobyte buffer per level made it worse. DECIDED: measure
the stack (address distance from the outermost run; budget three
quarters of RLIMIT_STACK), keep the count as a second guard, and in
WebAssembly, where the engine's stack is what runs out and cannot be
measured, lower the count to 200. The Collect's small buffer is lent by
the VM's slot; map's runs on the C stack lend none. PROOF:
tests/85_inline.test from the 0.1.43 binary; 14,000 generated programs.
RESIDUE: x ~> f alone is still a call per element; the long reduction's
result array; dispatch and 40-byte values. TRIGGER: a map written in
place in an inner loop; anything that makes the value representation
worth revisiting.


## 31. The Kalman smoother as one banded system — SHIPPED 0.1.45 (owner's
request: phase 1 of a browser nowcasting app on Cozy, built on the
owner's simultaneous Kalman smoother, github.com/micomrkaic/Kalman-Smoother).
CONSIDERED: a general sparse `S \ b` (the founding kernel set refuses it;
a sparse Cholesky with ordering is a large piece of work for one use);
the smoother in Cozy over dense blocks (interpreted per period: too slow
for the app's datasets, and tier0 is what the browser runs); the textbook
companion form, as the reference package's nowcasting app does it (lagged
factors as states, Q regularized with 1e-10: cond(J) about 3e10 on that
app, seven digits lost). DECIDED: one builtin, `ksmooth(Y, model[,
opts])`, over a pure-C kernel (kalman.c, no Interp: the embedding and the
page can reach it the same way) that never forms J as a sparse matrix.
J is stored as its lower blocks inside a block band of width b =
max(1, p), where p is the number of measurement lags: H = [H0, ..., Hp]
loads y_t on x_t .. x_{t-p}, which is what mixed frequency needs, and it
widens the band instead of the state. Banded block Cholesky (no fill
outside the band), triangular solves, then the Takahashi recurrence
Sigma L = L^{-T} for the blocks of J^{-1} inside the band: P and the
cross blocks P1..Pb, which is exactly what a nowcast's variance and the
EM sufficient statistics need. DECIDED: the observation side folds the
series first. Per distinct missing-data pattern (a 16-entry cache; mixed
frequency cycles through three) it forms Hs_o' R_oo^{-1} Hs_o once, so
hundreds of series become one state-sized block per period. A row that
would load on a state before x_0 is dropped like a missing one. DECIDED:
the log-likelihood counts only what entered (the reference package's
marginal_loglik uses the full R and m*T, so it is undefined with NaN);
a diffuse prior drops the prior term, the reference's convention.
DECIDED: weights, not time-varying matrices, for now: wy (per period, or
per series and period on a diagonal R) and wx are what the reference's
robust and break-detecting smoothers iterate on. MEASURED: explicit
inverses of the diagonal blocks lost a factor of six on the companion
model (3.4e-7 from a 50-digit solve; SuperLU 5.7e-8); triangular solves
2.9e-8. 200 series x 360 months x 4 factors x 2 lags with 30% gaps and
full covariances: 10 ms native, 19 ms in WebAssembly. PROOF:
tests/86_ksmooth.test (closed forms, equivalences, errors; also under
ASan and test-wasm); tests/ref_ksmooth.py, a dense numpy reference that
shares nothing with the kernel — 200 random models (lags 0-3, gaps,
full and diagonal R, diffuse priors, intercepts, weights), worst
relative error 8e-12, the log-likelihood from the Gaussian marginal of
y directly — and the reference package on its own nowcasting model.
RESIDUE: Q must be positive definite (a deterministic state component —
the HP filter's companion form — has no Q^{-1}; a constraint form would
admit it); F, Q, H, R constant in time; doubles only, so no dual-number
gradient through ksmooth (EM, not BFGS, is the estimator for phase 2).
TRIGGER: the nowcast package (phase 2) needing any of these.

## 32. Nowcasting — SHIPPED 0.1.46 (owner's request: phase 2 of the app;
entry 31's trigger). CONSIDERED: the M-step in Cozy from P and the cross
blocks (per series, per period, small matrices in the interpreter: a
second per EM step at 200 series); AR(1) idiosyncratic states, Banbura and
Modugno's full model (n grows by the number of series, and the cost is
n^3 per period); the news by forming Banbura and Modugno's weights (the
joint covariance of all releases). DECIDED: the kernel returns the
sums an EM step needs (stats = true) and the fitted signal (fit = true),
both from the band of Sigma it already has; the package is Cozy over
those. DECIDED: iid idiosyncratic errors and a VAR(1) factor, the model
the EM is exact for; the prior on f_0 is the stationary distribution of
the STARTING parameters, held fixed — re-deriving it each step (Banbura
and Modugno) breaks the monotonicity the tests rely on. DECIDED: news by
linearity. For fixed parameters the smoothed signal is linear in the data,
so a series' contribution is the change from one extra run with only its
releases at their values and the rest at their expectations — the
decomposition itself, not an approximation, and no covariance of the
releases. Revisions first, judged on the old releases; news against the
revised data: their convention. DECIDED: series by name, options by
field (the language has no type predicates); standardize by default and
report in the data's units. PROOF: tests/ref_nowcast.py — the source
application's nowcasts to 1e-7, a dense EM to 1e-15, the literal news
formula to 1e-15; tests/87_nowcast.test, ASan clean. MEASURED: 200 series
x 360 months, r = 3, ten quarterly (Mariano-Murasawa): E-step 14 ms,
M-step 2 ms native (4 in WebAssembly). RESIDUE: AR(1) idiosyncratic
errors; VAR(p) factors (a positive-definite Q cannot hold the companion
block; transition lags in the kernel would); block-restricted loadings
(global / real / nominal factors); news per release date rather than
per series. TRIGGER: the app's users.

## 33. The nowcasting page — SHIPPED 0.1.47 (owner's request: phase 3).
CONSIDERED: a separate repository pinning a Cozy build (a second release
train for one page); the playground's main-thread module (EM blocks the
page for seconds at scale); data as matrix literals through cozy_eval (a
megabyte of text to format and parse for 200 series); a chart library
(the standalone file would carry it). DECIDED: docs/nowcast.html beside
dsge.html, standalone by the same generator. Cozy in a Web Worker made
from a Blob — importScripts(cozy.js) when served, the inline bundle's own
text (data-cozy-bundle) when standalone — and the bundle built for
web,worker. Numbers cross by cozy_set_matrix / cozy_get_matrix. DECIDED:
the page's arithmetic is the package's: the page builds the panel and
names in JavaScript (readtable's csv_key rule, so the exported script's
readtable keeps every name), and everything after — transform, fit,
nowcast, news — is Cozy source the page also shows; the exported script
is that source with readtable in front, and the test holds it to the
page's numbers natively. EM runs in pieces of ten for a progress bar;
`last` makes the pieces identical to one run. DECIDED: hold-back vintages
move each series' own edge back h months (the release calendar is not in
the data). FOUND ON THE WAY: a script saved as nowcast.cz shadows the
package for load("nowcast") from its directory — the download is
nowcast_script.cz; a live FileList emptied by resetting its input
mid-import. RESIDUE: a release calendar (news by date); saved projects;
annual series; Excel offline (SheetJS from cdnjs). TRIGGER: the users.

## 34. One REPL for the terminal and the browser — stage 1 SHIPPED 0.1.50
(owner's request: "make the browser version behave exactly like the
terminal version, readline and all"). The browser had a second REPL — the
page's JavaScript terminal, with its own history, no completion, single
lines, manual intercepted, packeur refused, pause/input special-cased —
and every difference was a bug waiting (0.1.49's demo was three of them).
CONSIDERED: imitating the terminal harder in the page (endless; never
equal); GNU readline compiled to WebAssembly (it wants a real tty,
signals and blocking reads — heavy, fragile); readline natively and
another editor in the page (two behaviours again). DECIDED (owner, with
the trade-offs named: ~/.inputrc and vi mode lost; phones keep a simple
input field): one editor compiled into every build, isocline (MIT, one
translation unit, its keyboard confined to a few functions in tty.c —
the seam stage 2 replaces with keys from the page), and the same C REPL
in both places, on xterm.js in the page. Stages, each shippable: (1) the
editor natively, behind lineedit.c, with a pty test typing at the real
REPL; (2) the WebAssembly REPL on xterm.js, keys delivered by Asyncify as
pause() already does, the page's JavaScript REPL deleted; (3) the side
panes from a notice the REPL emits, never commands of their own, and one
parity test running the same key scripts at a pty and in the browser.
STAGE 1: lineedit.c holds every decision (completion of names and of paths
in strings; whole entries in the history, isocline's own per-line entries
undone; plain prompts; no hints). Local changes to isocline, marked
COZY (third_party/isocline/COZY.md): ic_last_cancelled(), since it returns
"" for Ctrl-C and for an empty Enter alike and the REPL needs to tell them
apart; a line feed as Enter in single-line mode, as readline had it (the
pager test types "manual\n"); and raw mode switched with TCSADRAIN, not
TCSAFLUSH — the flush threw away type-ahead, and on the slower macOS CI it
swallowed a Ctrl-C typed just after Enter, so the loop it was meant to stop
ran on (found by a probe on the macOS runner: the REPL's own signal
handling was right); and keys typed while isocline awaits a terminal's
reply kept, its macOS-only palette query dropped (it ate the first keys
typed at startup: the macOS pager test's "manual" lost its "m"). input() reaches the editor through a
hook the REPL sets, so vmtest, pipes and the embedding library stay free
of it. tests/run_lineedit.py types at the real REPL on a pty. NOTED:
Ctrl-R's Enter accepts into the line (readline ran it). TRIGGER for
stage 2: this.
STAGE 2 SHIPPED 0.1.51: the playground is repl.c on xterm.js. The REPL
runs in a Web Worker (cozy_repl via ccall async); keys reach it through a
byte queue that cozy_term_readbyte drains, suspending with Asyncify while
it is empty — the pause() mechanism, now the only way in; output leaves by
the Emscripten FS stdout/stderr devices (FS.init) in batches. isocline's
seam (tty.c read, raw mode, size) got an __EMSCRIPTEN__ branch. Ctrl-C:
the worker turns 0x03 into an interrupt flag when the editor is not
reading, and the VM polls it every 16384 back-edges or calls, yielding
about every 40 ms (CONSIDERED: SharedArrayBuffer + Atomics — needs
cross-origin isolation, which GitHub Pages cannot set). The panes follow
repl_prompt_hook's notice (the workspace listing, the history file for
localStorage) and type at the prompt; nothing evaluates behind the
terminal. FOUND: isocline prints prompts as markup, so input()/pause()
messages with "[" vanished (the demo's pause) — natively too; prompts are
escaped now. input()/pause() at a terminal use the editor on both sides,
Ctrl-C interrupting. KEPT: docs/workbench.html, the line-mode page the
native workbench serves (evaluation in the native process); its parity is
stage 3's (a native pty over the workbench socket). RESIDUE: Ctrl-C does
not reach inside one long builtin in the browser; type-ahead is not echoed
until read; no shell. TRIGGER for stage 3: this.
STAGE 3 SHIPPED 0.1.52: one page, two engines. cozy --workbench forks
repl_run() onto a pty (forkpty; PR_SET_PDEATHSIG on Linux, the pty's
hangup elsewhere) and relays it over long-polled HTTP — CONSIDERED: a
WebSocket (a SHA-1 handshake and framing in C, for no gain on a loopback);
the old in-process /eval (a second REPL by another name — the thing this
entry removes). The page picks its engine by /native-ping, which also hands
it the session token; Host is checked against DNS rebinding. The notice
went in band, OSC 5379 with base64 of who, so both engines share the
page's handler (the worker keeps a message only for localStorage
history). COZY_PAGER=builtin gives the native REPL the browser's pager, so
manual is the same on both. PROOF: the playground test runs its checks on
both engines, then types one script into a fresh session of each and
compares the screens character for character from the first prompt (the
banner differs by build and backend). The first runs found only test
timing (a stale prompt read as the new one; screens that shrink when the
pager erases its line or packeur clears) — the engines agreed. RESIDUE:
the browser's Ctrl-C does not reach inside a single builtin; type-ahead is
echoed only when read in the browser (a tty echoes at once); no shell in
the browser. DOCKET CLOSED.

## 35. The explicit crossings: scalar() and tile() — SHIPPED 0.1.65
(owner's request; the friction transcript came from outside: the Economic
Modeling Studio translated a Python script into Cozy from the manuals
alone, and its construct log named the two places where the textbook
formula did not carry over — "u' * u is a 1x1 array, so the code uses
sum(u .^ 2)" and "broadcasting a column across a matrix needs repmat").
Neither is a bug: both rules are documented and both refuse loudly. Both
cost a newcomer the same thing, an error with no way out named.
CONSIDERED for the 1x1 product: (a) a matrix product whose result is 1x1
returns a scalar. REJECTED on evidence: with one regressor X' * X is
1x1, and inv, diag, chol, det and indexing all reject a true scalar, so
every generic routine would break at k = 1 — the type of A * B would
depend on the data's shape. (b) a 1x1 array broadcasts like a scalar.
Not taken: it removes the arithmetic errors but not the others (a
condition must be Bool, fmt prints "[14]"), so a cast would be needed
anyway. (c) a cast. DECIDED (owner's idea): scalar(x), a function, not
an operator — dense()'s twin, the second explicit crossing. It returns
the element of a 1x1 array, passes a scalar through, refuses the rest.
CONSIDERED for rows and columns: NumPy-style broadcasting. Not taken:
it also builds an n-by-k matrix from a column and a row without a word,
which is how wrong regressions get written. A narrower rule (a row or a
column against a matrix along the matching side, never against each
other) stays PARKED. DECIDED (owner's idea): tile(v, A), v stretched to
A's shape — sugar over repmat that reads the counts off A and checks the
fit. A pipe operator for it (X - mean(X, 1) |tile> X) was considered and
not built: the placeholder pipe already says it, mean(X, 1) |> tile(@, X),
and syntax is earned, not sugar for sugar.
THE THIRD PART, without which the first two are not found: the shape
errors name the way out. A mismatch with a 1x1 side ends "a 1x1 array is
not a scalar: wrap it in scalar()"; an elementwise mismatch where a row
or a column would fit ends "only scalars broadcast: stretch the row or
column with tile(v, A)"; tile given a count says that is repmat; tile
given a vector lying the wrong way says its transpose fits.
TRIGGER for the parked broadcasting rule: a transcript in which tile's
ceremony is itself the friction.

## 36. Files echo; run and load; the reductions' last two arguments; lookfor — SHIPPED 0.1.67
(owner's rulings, from his own session with an outside translator's script:
five frictions noticed in one afternoon of running someone else's file by
hand.)
ECHO. The same file printed 24 lines from the shell (cozy file.cz) and one
from the prompt (load("file.cz")). CONSIDERED: (a) files never echo, print
is how a script speaks, --echo for the old behaviour; (b) files echo
everywhere. RULED (b): "files echo by default in both REPL and bash and be
quiet on demand; the proper way to suppress output is with a semicolon." A
script is a saved session and behaves like one.
RUN AND LOAD. The ruling needs a second verb, because load cannot start
echoing: a package is a hundred definitions without semicolons. DECIDED:
run("file.cz") is the script verb — the path as written, echo on, its names
plain workspace names — and load stays the package and library verb —
searched for, quiet, its names grouped in who. load on a script is not
forbidden (it is "run it quietly", and existing use). Quiet on demand:
run(f, "quiet") and cozy --quiet / -q. Quiet is inherited downward (a
script run from inside a load, a quiet run or --quiet is quiet); echo is
never forced upward. run("optim") says that is a package and how to load it.
DEMEAN AND SUMSQ. Builtins, dimension second, as mean and sum have it.
demean(X) on a matrix with no dimension is REFUSED: following mean it would
subtract the grand mean, which is almost never meant, and guessing columns
would break the family's rule that no dimension means all elements. The
error says both spellings. (Owner did not rule; recorded as the operator's
choice, to be overturned if it grates.) sumsq is sum of the squares and
takes everything sum takes; complex entries count |z|^2.
"OMIT" WITH A DIMENSION. Found while improving help(mean): mean, sum and
std took "omit" but did not say so, var did not take it, and nothing took
it together with a dimension (mean(X, 1, "omit") was an arity error).
DECIDED: "omit" is always the last argument, for sum, mean, var, std,
median, min, max, sumsq, demean, with or without a dimension. Along a
dimension each strip is reduced by the function's own all-elements form,
so the two cannot disagree. A strip with nothing left is nan (its sum is
0). Left alone: the all-elements form on all-missing data still raises
("mean: empty array"), as it did.
LOOKFOR. lookfor("words"), and lookfor words at the prompt: the names and
descriptions of the builtins (the doc table), of every documented package
function loaded or not (a generated index, compiled in), and the TEXT of
the three books, section by section, read where the binary finds them.
Headings alone were tried first and rejected on the first query: the
manual says "regression" once, in a body. All words must appear; matching
is by substring and ignores case; each group is capped at 25. help's
"no such name" now points to it.
NOTED, not done: the books barely say "regression" or "standard error" —
lookfor made that visible. A worked OLS problem (classical and robust
standard errors) belongs in the book.

## 37. Arrays of duals without the boxes — SHIPPED 0.1.69; the tape PARKED
(owner's question: "is our dual numbers implementation efficient or do we
need a tape?", then his ruling on the answer: "fast paths for dual arrays".)
MEASURED first, on a Poisson likelihood (OpenBLAS): the answers were exact
(1e-12 against the analytic gradient) and slow in two separate ways.
(1) Each operation on a dual array cost 8 to 30 times the Float one: the
typed loops of entries 10 and 25 stopped at Float, and a dual array went
through one boxed scalar_arith per element. (2) Forward mode makes one pass
per parameter, so a gradient costs k passes whatever a pass costs.
Together: N = 20000, k = 100 took 11 s against 0.03 s for the formula.
DECIDED: fix (1) now, because it is pure waste and changes no law; put (2)
to the owner as a separate decision, because a tape is a new mechanism.
THE LAW the loops keep: the same numbers. The dual algebra is stated once
(d_mul, d_div, d_pow, hd_mul, hd_inv, hd_pow, hd_chain) and both the scalar
code and the array loops call it, on operands lifted the same way (a real
is a dual with zero derivative parts, and its zeros are multiplied, not
skipped, so inf * 0 is nan in both). Elementwise operators, the functions
of one variable and the whole-array sums are therefore identical to the
bit, and the goldens ask for equality. What a loop does not take it hands
back by returning false, and the general path answers or raises as before:
no error message is produced in two places.
THE EXCEPTION, stated: the matrix product. (Av + eps Ae)(Bv + eps Be) =
Av Bv + eps (Av Be + Ae Bv) is real products for gemm (hyper-duals: plane
i times plane j lands in plane i|j, and vanishes when i & j != 0). That
changes the order of summation and skips the zero planes of a real
operand, so it agrees to rounding, not to the bit — the same standing the
Float product has had since entry 10 phase 3. Where skipping a zero could
change the answer (an infinity or a nan in the data) the answer is not
finite; a non-finite answer is discarded and computed by the general path.
CONSIDERED and not taken: specialising dual-with-real operations to skip
the zero parts elementwise as well (about 1.5x on those loops; it would
break bit-equality at inf and nan, and the gain is small beside the 15x
already had).
RESULT: a dual pass costs about twice a Float pass (it moves twice the
memory), a hyper-dual pass four to eight times. grad went from about 10
evaluations of f per parameter to about 2: k = 100 from 11.1 s to 0.52 s.
A side effect: the Float product stopped copying its operands (2.6 ms to
0.9 ms for 20000x50 times a vector), and Bool times Float, which had read
the Bool's bytes as a double since 0.0.47, is right.
A GUARD THAT IS A TIMING, knowingly: tests/100 ends with three cases that
compare a dual operation's time with the Float one (best of five, limits
several times the measured ratio). Nothing else can tell "the loop is
taken" from "the general path gave the same numbers", which it does by
construction. If it ever flakes on a loaded runner, raise the limits
before removing it.
(BUILT at 0.1.85, on the owner's instruction and not as sketched here: entry
41.10.) PARKED, for the owner: reverse mode. A tape records the operations of one
evaluation of f and plays them backwards, giving the whole gradient for 3
to 5 evaluations of f whatever k is; the Hessian is then k dual passes
over the taped gradient instead of k(k+1)/2 hyper-dual passes. It is a new
value kind, a recording VM mode or operator overloading on a taped array
type, and memory proportional to the work of f. TRIGGER: an estimation
whose time is the gradient's and whose k is in the hundreds (0.52 s per
gradient at k = 100 is 50 s for a hundred iterations), or the first model
with thousands of parameters.
NOT DONE, small: sum(A, dim), cumsum, comparisons, indexing and transpose
of dual arrays still go element by element (no arithmetic to speak of,
but the boxing remains). TRIGGER: a profile that shows them.

## 38. Discrete distributions, priors and MCMC in dist.cz — SHIPPED 0.1.71; HMC PARKED
(owner: "one thing i missed is discrete distributions and MCMC in the dist
package. let's add them". Three scope questions were put to him before any
code; his answers: adaptive Metropolis now with HMC written up and parked;
six discrete distributions; and the four prior families added in the same
release.)
WHAT SHIPPED. Discrete: binom, poisson, geom, nbinom, hyper, dunif, each
{pmf, cdf, inv, rand, logpmf}. Continuous: gam, invgam, betadist, lognorm,
each {pdf, cdf, inv, rand, logpdf}, and logpdf on the six that existed.
mcmc = {metropolis, ess, rhat, summary}. All of it in Cozy, in
packages/dist.cz; no builtin, no opcode.
MEASURED before deciding where it lives: a random-walk Metropolis loop
written in the language ran 20000 iterations in 16 ms. The shipped sampler,
with adaptation, does about 500000 iterations a second for one parameter
and 130000 for ten (both backends). The interpreter is not the constraint,
so entry 4's rule holds and nothing went into C.
CONVENTIONS, each a decision. (1) geom and nbinom count FAILURES (support
from 0): the two then agree at r = 1, and it is R's and SciPy's nbinom.
SciPy's geom counts trials; the docstring says how to convert. (2)
hyper(N, K, n) is population, marked, drawn. (3) gam and expo are by RATE;
invgam by shape and scale, so 1/gam(a, b) is invgam(a, b). (4) The record
is betadist because beta is the builtin function, as fdist already was for
F; gam because gamma is. (5) cdf(x) of a discrete distribution is defined
for every real x; inv(p) is the smallest k with cdf(k) >= p, found by a
bracket-and-bisect on integers from a normal-approximation guess (two or
three evaluations). The distribution functions are incomplete beta and
gamma functions, not sums. rand is inversion, one uniform per draw, the
pattern the package already had: 100000 binomial draws in 0.14 s.
THE LAW OF THE LOG DENSITIES. logpdf and logpmf return -inf outside the
support AND for a parameter outside its domain, where every other function
of the new distributions refuses with a message. The reason is their use:
in a posterior the parameters are the sampled quantities, and a point
outside the parameter space has density zero. An error there would abort a
chain on its first bad proposal. They are computed as logarithms (finite
where the density underflows) and flow dual numbers.
THE SAMPLER. Random-walk Metropolis, Gaussian proposal x + exp(lam) L z.
Burn-in adapts and is discarded; the kept draws come from a FIXED kernel
and are an honest Markov chain. lam follows the acceptance rate toward
0.234 + 0.206 / k by stochastic approximation. L is replaced at the end of
each window by the Cholesky factor of that window's covariance times
2.38^2 / k; windows double in length from max(100, 20 k).
TWO DESIGNS TRIED AND REPLACED, both on a target with standard deviations
0.001, 1 and 1000 started with a scale of 1 for all three. (a) The
covariance of the whole burn-in so far, refreshed every 50 iterations, with
a ridge of 1e-6 times the initial scale squared: after 20000 burn-in
iterations R-hat was 1.19 and 1.35 and the effective sizes 15 and 9 of
80000. The ridge was as large as the smallest variance, and the transient
never left the estimate. (b) Doubling windows, each estimated alone, ridge
relative to the estimate itself: R-hat below 1.001, effective sizes about
7500 to 8000. The ridge must be relative to what is being estimated, never to a
guess.
THE DIAGNOSTICS are BDA3's (split R-hat; effective size by Geyer's initial
positive and monotone sequences on the chain-averaged autocorrelations),
which is what Stan computed before rank normalization and what ArviZ
returns for rhat(method = "split") and ess(method = "mean"). They agree
with ArviZ to 1e-13 on nine sets of chains (tests/ref_dist.py). Draws that
never moved give nan, not a number: a chain that rejected everything must
not report a sample size.
THE AUTOCOVARIANCE, measured twice. Lag by lag with slices it cost a pass
over the data per lag, and a chain that has not converged asks for every
lag: 15.7 s for one parameter on 80000 draws of a random walk. There is no
FFT. Instead the series is cut into blocks of T = 256; the products of
block j with block j + q are one matrix product, and the diagonals of that
T x T matrix are the lags q T .. q T + T - 1 (a reshape turns diagonals
into columns). The same case takes 1.3 s on tier0 and 0.8 s on OpenBLAS;
the ordinary case, where a few dozen lags are needed, about 0.05 s.
A GAP FOUND ON THE WAY, for the owner: there is no way to turn a whole
Float into an Int. floor, round and / give Floats, and dimensions and
indices must be Int, so n / 2 cannot size an array. The package uses
numel(1 : v). TRIGGER for an int() builtin: the second package that needs
the idiom. (CLOSED 0.1.72, entry 39: the owner ruled for int() before the
trigger fired, and the package now uses it.)
VERIFICATION. tests/ref_dist.py (SciPy and ArviZ; not in the suite) checks
every function on a grid, every rand by Kolmogorov-Smirnov or chi-squared,
the diagnostics against ArviZ, and the sampler against four conjugate
posteriors. The suite carries SciPy's and ArviZ's numbers
(tests/34, 101, 102). Assertions on draws are closeness with five standard
errors of margin; the three files were rerun under 25 other seeds without
one failure.
A CATCH BY THE REFERENCE, before shipping: with one chain mcmc.ess agreed
with ArviZ to ten digits, with four it said 5703 where ArviZ said 1740.
reshape fills by ROWS, and the chains had been cut as if it filled by
columns, so every "chain" was a comb through all four. A test on one chain
would have passed forever; the disagreeing-chains case is in tests/102.
PARKED: Hamiltonian Monte Carlo. A random walk's efficiency falls as 1/k;
HMC's falls as k^(-1/4), and Cozy has the exact gradient (entry 4) that
HMC needs and most languages must be given. It is a leapfrog integrator
on grad(logp), a step size and path length to tune (or NUTS, which removes
the path length at the cost of a tree), and a mass matrix from the same
windows as above. The log densities already flow duals for this reason.
What it costs: a gradient is k dual passes (entry 37), so a leapfrog step
at k = 30 is 60 evaluations of logp where Metropolis spends one; HMC wins
only when the random walk's 1/k has become the larger loss, or with the
tape entry 37 parked. TRIGGER: a posterior with a few dozen parameters
whose effective size per minute is the complaint — a DSGE estimation is
the likely first.
NOT DONE, with triggers: categorical and multinomial draws (the owner chose
the six; trigger: a mixture or a resampling step); rank-normalized R-hat
and bulk/tail effective sizes (trigger: a heavy-tailed posterior where the
classic ones mislead); a discrete-parameter sampler (sum the parameter out
until one cannot be); thinning and saving of long runs.

## 39. int() and float(); a value read as the wrong kind — SHIPPED 0.1.72
(owner: "this is the second time we needed to work with type conversions.
what kind of conversion functions do you see as useful? we already have
scalar()"; then, on the answer, "yes, build both and fix the bool
assignment". The first time was entry 35.)
THE INVENTORY, taken before proposing. Crossings that existed: scalar
(1x1 to scalar), dense and sparse, dualval and dualeps, real and imag, num
and str, date and datestr, x[:] (any shape to a column), find (mask to
indices). Missing: a whole Float to an Int (floor, ceil, round, trunc and /
all give Floats, and dimensions and indices demand Int), and a Bool to a
number (arithmetic refuses a Bool; a dummy regressor needed a map over an
if).
DECIDED: two functions, both elementwise.
  int(x):   Int passes; a whole Float becomes an Int; a Bool 1 or 0;
            anything not whole, nan, inf, out of range, or not real is
            refused.
  float(x): Int and Bool become Float; Float, complex and the duals pass
            through, so it is 1.0 * x that also takes a Bool, and it flows
            derivatives.
int NEVER ROUNDS. A conversion that rounded would hide which of floor,
ceil, round and trunc was meant; they stay the rounding functions and
compose: int(floor(n / 2)). The refusal prints seventeen digits, so
int(0.1 * 3 * 10) says 3.0000000000000004 and not "3 is not whole".
THE THIRD PART, as in entry 35: where an Int is demanded and a Float
arrives (an index, an index array, zeros/ones, eye, reshape, linspace) the
error ends "int(x) makes an Int of a whole Float". For any other kind the
message is what it was.
CONSIDERED and rejected. (a) floor and round returning Int: the kind of
the result would depend on the data — nan, inf and 1e30 have no Int — which
is the ground on which entry 35 rejected the 1x1 product returning a
scalar. (b) Whole Floats accepted as indices: x[0.1 * 30] would work or
fail with the rounding of the data; Int-only fails every time, which is
the better failure. (c) bool(x): x != 0 says it. (d) A general
convert(x, kind): eleven kinds, two needed.
THE BUG THE PROBING FOUND, and its class. Assigning a Bool into a numeric
array stored the Bool's BYTES as a number: true became 4.94066e-324 in a
Float array (the double whose bit pattern is 1) and 0 in an Int array; a
number assigned into a Bool array turned the array numeric and mangled the
Bools already in it; a Date and a number crossed the same way. A Value is
a tagged union, and arr_set and as_double ended in an "else" arm that read
one member whatever the tag said. That does not crash. It answers.
FOUND BY INSTRUMENT, not by reading: a build in which those two arms abort,
and a sweep calling every builtin and operator with a value of every kind.
On 0.1.71 it flagged 518 of 48870 expressions. Beyond assignment: mod, rem,
atan2 and hypot on a Bool or a record (mod({a = 1}, 2) was a pointer read
as a double); betainc over a Bool array; date("ab", 2, 2) (year 0);
diag of a Bool vector (all zeros); two-argument min and max of a Bool
against a number; norm, det, inv and both matrix divisions on Bool
matrices; matrix division of string arrays; and pick, which on string
arrays handed borrowed strings to a routine that frees what it is given —
pick(mask, ["a", "b"], ["c", "d"]) was a segfault.
THE FIX, in two layers.
  The floor: as_double and arr_set are TOTAL. A Bool read as a number is 1
  or 0; a kind with no number in it is nan. A caller that forgets its gate
  now gets a defined answer, never memory.
  The gates: assignment keeps four classes apart (numeric, String, Bool,
  Date), the matrix literal's law; mod, rem, atan2, hypot, betainc and date
  want real numbers; matrix division wants numeric matrices; pick wants a
  and b of one class, and retains what it selects.
WHERE A BOOL IS COUNTED IT COUNTS AS 1 OR 0 — recorded, not designed. With
the floor in place diag, min and max, norm, det, inv and the divisions take
a Bool as the reductions and the matrix product always did. The math
functions refuse it, as their one-argument cousins always did. So the
language has two lists (KNOWN_LIMITATIONS has both) and no rule that
generates them. PUT TO THE OWNER, not decided here: either everything that
is not a reduction refuses a Bool and float() is the only door, or Bool
counts everywhere a number is read. TRIGGER: the next time a mask is fed to
something and the answer surprises.
THE COUNTERMEASURE IS PERMANENT. The sanitizer build defines
COZY_KIND_TRAP: there as_double's last arm and arr_set's kind mismatches
abort with the word KINDTRAP. make test-asan runs the goldens under it
(2671 clean: no legitimate path reaches either arm) and then
tests/run_kinds.py, the sweep: 49450 expressions over 170 builtins and 73
operator forms, about five seconds. It reads the builtin list from
doc/builtins.tsv, so a builtin added tomorrow is swept without anyone
remembering to. It was run against an instrumented 0.1.71 first, where it
fails 518 times: a detector that has never been seen to fire is not one.
FOUND AND NOT FIXED: with leak detection on the same sweep reports 109
refused calls that do not free their scratch, in quantile, hdual, var,
std, median, cov, corr and diff. That is the error-path class of LESSONS,
not this one. The sweep runs with leak detection off and says why.
TRIGGER: none needed — it is listed debt, one release of its own.
ADDENDUM, 0.1.73 (owner: "let's fix this now"). CLOSED, and wider than
listed. The eight were four places: the statistics helpers (stat_all,
stat_dim, cov_matrix, cov_pair, behind var, std, median, cov, corr),
quantile over a vector of p, diff, and hdual. Each allocated and then
raised from the loop that filled the allocation. The remedy is the same
everywhere and needs no cleanup code: an array has ONE element kind, so
what the loop would refuse of an element can be refused of the array,
before the allocation (stat_vet). cov_pair carried the comment "element
kinds already vetted, so no error path needs cleanup"; they were not, and
the comment had stood in for the check.
THE SWEEP WAS WIDENED BEFORE IT WAS TRUSTED: matrices of strings and of
dates, complex and dual arrays, empty arrays, nan and inf, 1e300, a sparse
matrix. 118680 expressions; on 0.1.72 it then flagged 332: two more
leaks (betainc over an array, with an x outside [0, 1]; a string or date
matrix to a power) and five things that were not leaks:
  hdual with an empty array argument read element 0 of nothing;
  det of a string matrix read the strings as numbers (the 0.1.72 gate
    covered division and not det);
  inv(zeros(0, 0)) and the product of empty matrices passed a null pointer
    to memcpy and memset (undefined even for zero bytes);
  date(1e300, 1, 1) cast 1e300 to an int64;
  and diff of dates stored the day counts back AS DATES — diff of January
    1 and February 1 printed 1970-02-01 and meant 31. No sanitizer flags
    that one; it was read off the screen while fixing the leak next to it.
All fixed. The sweep now runs with leak detection ON, in make test-asan,
about a minute: most of its calls are refusals, so it is the test of the
error paths that LESSONS said the project never had ("the class never
closes"). It closes the part of the class a call with bad arguments can
reach. It does not reach a raise that needs good arguments and a bad
state (a singular matrix, a closure that raises inside map): those keep
the array_build_abort idiom.

## 40. Packages with names of their own: export() — SHIPPED 0.1.74
(owner, on a who listing of 147 names after one load: "when i load a package
and list all the functions in the workspace I get an unwieldy mess ... is
there a way to organize this better?"; then, on the answer, "absolutely, we
need B. prototype it and see what it means"; on the prototype, three
rulings, recorded below; then "do this for all other packages and open a
PR".)
THIS OVERRIDES ENTRY 7, and is recorded as an override. Entry 7 decided:
no module kind, helpers are globals forever, convention hides them. What it
did not weigh, found by execution on 0.1.73 before proposing:
  let dist_pi = 3; norm.pdf(0, 0, 1)      0.408248, silently (0.398942)
  let dist_isint = 5; binom.pmf(3, 10, .5) an error inside the package
  keep("norm"); norm.cdf(0, 0, 1)          an error (the trap entry 7 names)
  load("dist") over a user's dist_pi       overwrites it
The clutter was the visible half of this; the wrong number is the reason.
Entry 7's anti-decision stands in one respect: still no module KIND, no
import statement, no syntax. The grammar is untouched.
DECIDED:
  1. A file with a top-level export("a", "b", ...) is a package. Asked of
     the parsed file before anything runs, since it decides where the first
     let goes. A file without one loads exactly as before: user files and
     the unconverted packages are untouched, and packages convert one at a
     time.
  2. A package's lets go into a table of its own. Its functions read that
     table, then the standard library, and nothing else. NOT the workspace:
     a user's let sum = 5 no longer reaches into a package either.
  3. When the file has run, the exported names are copied into the
     workspace, and they are the package's group for who. A package that
     fails gives the workspace nothing (a plain file still leaves what it
     defined before the error).
  4. A package's file may load only packages; the loaded faces become its
     own names as well as the workspace's (optim sees grad and hess that
     way). One already loaded is not run again for that. A user's load of a
     loaded package is a re-load: a new table; functions held from the old
     one keep the old one.
  5. A package assigns only its own names, and after its file has run no
     name is added to it (eval("let ...") in one of its functions is
     refused).
  6. eval in a package's function reads what the function reads (dsge
     builds functions from strings). eval(code, "pkg") from anywhere is the
     door into a package: for looking inside, and for the test of a helper.
  7. run() of a package and export() anywhere else are refused before a
     name lands.
  8. THE LINK CHECK (added when all packages were converted). When a
     package's file has run, every name its functions read or assign as a
     global must be its own or the standard library's, in every function
     reachable from its names and every function written inside those,
     called or not. Otherwise the load fails, naming the function and the
     name. Rule 2 made a workspace read an error at CALL time, on the day
     somebody called the one function that did it; a suite finds that only
     where it has a golden. The compiler already knows which names are
     globals (it emits OP_GET_VAR for nothing else), so it marks them
     (chunk.h: name_global) and load asks. Its first run answered the
     question the conversion turned on: none of the twelve packages reads
     another's names or the workspace. (Its very first run flagged a
     record's field name, because OP_FIELD shares the emitter: the mark is
     set for OP_GET_VAR and OP_SET_VAR alone.) Strings given to eval are
     not seen by it; they fail when evaluated, with rule 2's message.
MECHANISM. A chunk carries home: the table of the package whose file it was
compiled in, null for all other code (stamped by the compiler from
I->compile_home, which load sets around the file; eval sets it from the
running frame). OP_GET_VAR, OP_DEFINE and OP_SET_VAR use the home when there
is one. The standard library a package sees is a copy of the protected slots
in a table that never changes, so one EnvCache entry serves both tables (a
generation belongs to one environment); a place in the library is remembered
only once the package is sealed, because until then a later let of the file
could shadow it. A home is not owned by its chunks: tables live until exit,
re-loaded ones included. That is the one cost in memory, bounded by the
number of re-loads in a session.
MEASURED (tier0, medians of 25 alternating runs, twice, against 0.1.73
built beside it):
  a loop of 3e6 calls of a workspace function    +1.2%, +2.1%
  2e5 calls each of norm.pdf and binom.pmf       +1.4%, +0.2%
  mcmc.metropolis, 20000 draws                   +1.5%, +2.4%
THE CONTROL: this release with 0.1.73's vm.c (no home at all) runs the
first row at +1.0% and +2.3%. So most of what is measured is where the
compiler put the interpreter's loop, not the test of home; the cost of
the mechanism is under what this machine can resolve, and "one to two
percent, not distinguishable from zero" is what can be said. Three other
shapes of OP_GET_VAR were built and timed, and each moved the three rows
by up to five percent in different directions: deciding the table once
per frame (+8.7% on the first row: the call pays), choosing the table by
a mark the link check left on names it found in the library (+5%, +6%,
+1%), and a separate branch for packages with its slow path out of line
(+4%, +3%, +3%). The plain shape won. The prototype's first figures
(+2.2%, 0.0%, -0.4%, medians of 15, once) were inside the same noise and
are superseded.
THE FIFTEEN PACKAGES. Top-level names, and what the workspace gets:
  dist 147 -> 17   nowcast 45 -> 1   dsge 47 -> 1    symb 42 -> 25
  astro 23 -> 16   finance 19 -> 17  optim 15 -> 10  fred 10 -> 1
  rmt 9 -> 9       ts 8 -> 8         poly 7 -> 7     sparselin 5 -> 3
  autodiff 4 -> 3  scatter 3 -> 3    phys 1 -> 1
All fifteen loaded: 385 names in the workspace on 0.1.73, 122 now. Faces
were chosen as the documents already had them: a record where the
package's functions were documented as rec.field (dsge, nowcast, fred,
phys: one name each), otherwise every function not marked internal. Two
with public-looking docstrings stayed inside (astro_jd, ad_seed): no
document offers them.
WHAT THE CONVERSION BROKE, all of it:
  BOOK.md      two helpers used as if public: let Φ = dist_Phi (now
               fn z -> norm.cdf(z, 0, 1), the probit's numbers the same)
               and sl_norm (now max(abs(...))). demo.cz regenerated.
  goldens      17 lines called helpers as sample functions or to test
               them: op_dot and op_bt (63_ast), seven dg_ helpers (71, 78,
               79), sl_norm (57). They go through the door, or use the
               builtin norm.
  docstrings   the examples of helpers (dist_phi, dist_Phi, astro_jd,
               ad_seed): verify_pkgdocs runs an example that names a
               helper through the door.
  81_slots     expected "undefined name 'i' — it lives in packages/dist.cz":
               the hint table took a let inside a function body for a
               package name. It is built from the export lines now (458
               names to 194) and that golden is the plain error.
  help         said "your function" of a helper: it reads the home now.
               help(dsge) no longer adds "who lists its 47 names".
  save         wrote a held package function as its source, which names
               helpers: it writes eval("name", "pkg") for a top-level
               function and refuses one made inside a package.
  lookfor      listed dist_binom_cdf, and said "then help(name)", which no
               longer finds it: the index gives the name a function is
               called by (binom.cdf, dsge.irf), and leaves out the four
               that cannot be called.
  who          "1 names" for the one-record packages: "1 name".
NOT PACKAGES, AND WHY: demo.cz and tutor.cz. They are not libraries; they
run in the workspace what the user would have typed (the demo evaluates
the book's lines so that the user can go on with the variables; the tutor
reads what the user defined) and repl.c reads the tutor's state from
workspace variables. Making them packages needs a door from a package
into the workspace, which is an exception to the third ruling below and
is therefore the owner's to make, not a consequence to slip in.
NOT DONE: who("pkg", ...) to list a package's own names (the door reads
one; the file is the list).
RULED (owner, 2026-12-14, on the three questions the prototype left open):
  the word is export;
  a nested load still puts the inner package's faces in the workspace, as
  load("optim") always gave grad ("yes");
  a package does not read the workspace at all: what it needs is passed as
  an argument ("yes").
ADDENDUM, 0.1.75 (owner, the day 0.1.74 was installed: "the help behavior
and in general function calls are inconsistent. i have to do
help(norm.pdf) but the function name is listed as dist_norm"). 0.1.74 hid
the helpers' names from the workspace and went on PRINTING them: help
headed norm.pdf's page dist_norm_pdf(x, mu, sigma), and a trace said "in
dist_norm_pdf (line 91)". Before 0.1.74 that name could be typed; after,
it was a name shown to someone who cannot use it. The conversion had
repaired lookfor, the hints and help's "package function" line, each when
a test failed; the header and the trace had no test that named them.
DECIDED: one function answers "what is this package function called from
outside" (pkg_public_name: the export that holds it, or the path through
an exported record), and every surface that prints a package function's
name asks it: help's header, help of a function held in a variable, the
trace. What the package does not export keeps its file's name and is said
to be a helper. help("pkg") lists a record with its fields (it had listed
functions only, and skipped norm, finding the builtin the record covers).
The trace also says which file its line is a line of. And the prompt takes
help and who with bare words, as it took lookfor: the owner's first four
attempts were help norm, help dist, help dist_norm and help dist.norm.

## 41. The numerical primitives, the language and scale: a campaign in eleven pieces
(owner, on "this version is pretty complete, are there any holes we can see
a priori?" and a list in five groups: "i'm fine with light econometrics for
now, let's beef up the numerical primitives and language itself first +
scale. so in the above list, 2, 3, and 5 should be done now".)
The list was made by RUNNING candidates on 0.1.75, not from memory: about
a hundred expressions, each either answering or naming what is missing.
THIS OVERRIDES the wait-for-friction rule for the pieces named here, by the
owner's instruction, and three recorded decisions with it: tensors (entry
6: "sequenced last", trigger not fired), the tape (entry 37: parked), and a
sparse direct solve (considered and declined at 0.1.5x as "a large piece of
work for one use"). Each is recorded as an override where it ships.
RULED (owner, 2026-12-14, four questions):
  N-d arrays     a separate tensor kind, as entry 6 designed it; array stays
                 two-dimensional and the conformance suite is untouched.
  Parallelism    pmap by forked processes. Not threads in the interpreter:
                 its values are reference-counted without locks and its
                 state is in statics.
  Windows        document WSL; no port.
  Delivery       one pull request per piece, opened as ready, without
                 asking each time; he merges when he likes.
NOT BUILT, and why: arrays of records. Entry 6 rejected heterogeneous lists
("Octave's cell array ... do not relitigate without a friction transcript")
and an array of records is one. Tables stay records of columns; the table
package (piece 5) is where join, group-by and sort-by go. Told to the owner
before starting; his to overrule.
THE PIECES, in order: (1) pinv, rank, nullspace, expm; order, argmax,
argmin, match, sort "desc"; set.cz. (2) catching an error. (3) FFT. (4)
interpolation, an ODE solver, a multivariate root finder. (5) table.cz. (6)
distributions over arrays. (7) a sparse direct solve and sparse
eigenvalues. (8) pmap. (9) the tensor kind. (10) reverse-mode
differentiation. (11) Windows by WSL, documented.

### 41.1 — pinv, rank, nullspace, expm; order, argmax, argmin, match; set.cz — SHIPPED 0.1.76
DECIDED:
  Builtins, not a package, for the eight: they are of the kind det, inv,
  sort and find already are, and there is no prelude written in Cozy to
  put three-line definitions in. set.cz is a package, as entry 6 said sets
  would be ("set.cz over sorted arrays").
  One SVD, three readings. pinv, rank and nullspace share svd's kernel call
  and its snap rule (svd_thin), so they cannot disagree about which singular
  values are zero. Default tolerance max(m, n) * eps * the largest; a second
  argument is an absolute tolerance.
  The name is nullspace: null is the null value. Its columns' signs are
  fixed (largest entry real and positive, first within 1e-12 on a tie:
  eig's rule, for the reason in LESSONS); with nullity above one the basis
  is the backend's and the documents say to test A*N and N'N.
  expm is scaling and squaring with the [13/13] Pade approximant (Higham
  2005), degree 13 at every norm, in complex arithmetic for real and
  complex alike. A real matrix pays two to four times what a real
  implementation would; recorded in KNOWN_LIMITATIONS.
  order is the primitive under sorting by a key (R's name; sortperm and
  argsort were the others). Stable, so that ordering by one column and then
  another works. nan is last ascending AND descending: a missing value is
  not the largest. sort(x, "desc") is defined through it.
  argmax and argmin refuse a missing element by name and take "omit": max
  answers nan there, and a position cannot be nan.
  match(x, table) is the one primitive under membership and joins: order
  the table once, bisect for each x. ismember is match > 0. nan matches
  nothing. Strings among numbers is refused, not answered 0.
FOUND WHILE BUILDING, all three in code that was there before:
  as_cplx read the Int member of anything that was not Complex or Float.
  svd(["a", "b"]).S was [1.3e14]: the string's pointer. eig, lu, qr, chol,
  schur and rcond the same, and a Date matrix gave the bits of its double.
  This is 0.1.72's bug (entry 39) in the third reader; that release fixed
  as_double and arr_set and wrote "the two places" in the Makefile. as_cplx
  now asks as_double (so it has its floor and its trap), and to_cplx, the
  gate of every decomposition, refuses String and Date. With the gate taken
  out again the kind sweep flags them, which it could not before.
  svd on tier0 returned nan in every entry when TWO OR MORE columns were
  exactly dependent on the rest. Measured on the old kernel, random square
  matrices with only two nonzero rows: nan for 1762 of 5000 at n = 4, 2748
  at n = 5, 3100 at n = 6. With one dependent column (a row of zeros, a
  repeated column, a column that is the sum of two) never, in 5000 each at
  n = 2 to 6: it takes two annihilated columns rotating against each other.
  Each shrinks by eps a sweep, is never "orthogonal relative to its own
  length" because it is nothing but noise, and after a dozen sweeps its
  squared length is denormal and s / a overflows. Found because nullspace
  pads a wide matrix with rows of zeros. Fixed in the kernel: such a column
  is left alone and made exactly zero, and the rotation forms its phase
  before it scales. The same 60000 matrices, and 200000 more: none nan.
  The reference script passed a matrix of nan through four comparisons:
  max(w, nan) is w. Its max now makes a nan the worst there is.
VERIFIED by tests/ref_linalg.py against numpy and scipy: pinv to 1e-14 and
the four Moore-Penrose conditions; rank; nullspace by A N = 0, N'N = I and
the projector N N' against scipy's; expm on 76 matrices (real and complex,
n to 12, norms 1e-3 to 60, and Moler and Van Loan's example) to 2e-13;
order, sort desc, argmax, argmin and match on 40 trials with repeats and
nan, exactly.

### 41.2 — try: carrying on after an error — SHIPPED 0.1.77
(the hole: "No way to catch an error. A loop of 1,000 bootstrap fits dies on
the first failure.")
DECIDED:
  A builtin, try(f), and no syntax. The grammar is inherited by contract
  (CHARTER: new surface goes through the additive-syntax rite), and a
  function of a function says everything a try/catch block would: the code
  to protect is a lambda, the handler is what the caller does with the
  answer. fzero, integral and minimize already take the user's code this
  way.
  Two forms, for the two things people do. try(f) answers a record of four
  fields, always the same four (ok, value, error, trace), so that r.value
  after a failure is null and not a second error about a missing field.
  try(f, default) answers the value or the default, for the loop that wants
  nan in the slot and no ceremony.
  error is the message alone; trace is the frames, as an error report
  prints them. Rethrowing is error(r.error).
  f takes no arguments, and try checks that BEFORE the guarded call: a
  function of one argument handed to try is a mistake in the try, not a
  failure to catch, and the message says how to wrap the call.
  An interrupt is not caught. In the browser Ctrl-C arrives as the error
  "interrupted" (natively it is a signal and never passes through try); a
  loop of try that swallowed it could not be stopped. try re-raises it.
WHY IT IS SAFE TO LAND MID-COMPUTATION: an error is a longjmp to I->jmp,
and every run of the VM between the raise and here has a landing of its
own that releases its stack and collectors and re-raises to the one before
(vm_run), as does every builtin that holds a buffer across a callback
(array_build_abort and its kin, the 0.1.73 law). When control lands in try,
everything below has been unwound exactly as if the error were on its way
to the prompt. Verified: 300 caught errors of three kinds, errors inside
minimize, mcmc.metropolis, a reduction and a map, and a 200-deep recursion,
under ASan with leak detection: clean.
WHAT try DOES NOT UNDO, by design: it is not a transaction. An assignment
made before the raise stays made, the random stream has advanced, a file
written is written. Recorded in KNOWN_LIMITATIONS.

### 41.3 — fft, ifft — SHIPPED 0.1.78
(the hole: "No FFT. This already cost you once: the MCMC effective-size code
works around it with blocked matrix products.")
DECIDED:
  Our own, in fft.c, no library: the language builds on a bare machine and
  runs in the browser. Three paths. A power of two: iterative radix-2. Any
  other length from 128 up: Bluestein's algorithm (the transform as a
  convolution at a power of two >= 2n - 1), whose chirp phase is taken from
  k^2 mod 2n, an exact integer, so that no accuracy is lost at large n. A
  length under 128 that is not a power of two: the defining sum, n^2 terms,
  so that the first entry is the plain sum of the data (6, not 6 + 1e-16i).
  The roots of unity on the axes are written exactly (cos(pi/2) is 6e-17 in
  floating point, and by how much depends on the libm): integers at lengths
  2 and 4 transform exactly, and what the mathematics makes zero is zero on
  every machine. This is the LESSONS rule about architecture-dependent dust,
  applied before the second platform found it.
  numpy's and Octave's convention (forward unnormalized, inverse / n). A
  matrix column by column, as sort and cumsum treat one. fft(x, n) pads or
  cuts. The answer is always complex: an inverse that "is real" is real to
  rounding, and a kind that depended on rounding would be a kind that
  changed between machines.
  Two builtins and nothing else: no fft2, no rfft, no fftshift, no
  periodogram. Each waits for a session that wants it.
USED AT ONCE: mcmc.ess. Entry 38 computed autocovariances by blocked matrix
products "because no FFT" (three helpers, 30 lines). It is now the textbook
four lines: transform each chain padded with zeros, times its conjugate,
transform back. At 80000 draws: 0.06 s, where it was about a second. Against
ArviZ: 5e-14, as before.
VERIFIED by tests/ref_fft.py against numpy.fft: every length 1 to 300, real
and complex, both directions (1.8e-15); 65536, 65537, 99991, 100000, 98304
(2e-15); a matrix, a column, padding and cutting; round trips.

### 41.4 — interp1; fsolve, jacobian, fdjac; ode.cz — SHIPPED 0.1.79
(the hole: "No interpolation, no ODE solver, no root finder for systems.")
DECIDED, interpolation:
  One builtin, interp1(x, y, xq[, method[, outside]]), kernel in interp.c.
  Six methods: linear (default), nearest, previous, next, pchip, spline.
  The two cubics are one evaluator on two sets of knot slopes
  (Fritsch-Carlson; not-a-knot, by a tridiagonal solve WITH row exchanges,
  since the not-a-knot rows are not diagonally dominant). spline is
  not-a-knot because that is what Octave's spline and scipy's CubicSpline
  return, so a user's old numbers reproduce. A tie of "nearest" goes to the
  later knot (Octave's rule, not scipy's default).
  Outside the range: nan. Not an error (one stray query among a million
  would throw the rest away) and not the end value (numpy's rule, which
  invents data). The fifth argument overrides: a number, or "extrap".
  x must be increasing and is not sorted for the user: the refusal says how
  (order), and says to average repeated points, which sorting cannot do.
  A query that is a knot returns that knot's y under every method, exactly.
  REJECTED for now: interp2, natural and clamped splines, complex y, dual
  numbers through it (KNOWN_LIMITATIONS).
DECIDED, systems of equations:
  In Cozy, in optim.cz, on exact Jacobians: jacobian(f) joins grad and hess
  in autodiff.cz (one dual pass per input). fsolve is Newton inside a trust
  region with Powell's dogleg step; no Broyden updating, since an exact
  Jacobian costs n passes and n is small here. The answer is minimize's
  record, {x, fx, iters, converged}.
  converged is max |f| <= tol (1e-10), or f zero to 13 digits against
  abs(J) * abs(x), the size of its own terms. NOT "the Newton step is
  negligible": that test was in the first draft and reported x = 0 as a
  root of sqrt(x) + 1, whose derivative there is infinite and whose Newton
  step is therefore zero (trap almanac, 0.1.79).
  A trial point where f raises, or is complex or not finite, is outside the
  domain: the step is refused and the region shrinks. Economics is full of
  x^0.3; without this the first negative trial price ended the solve with
  "ordering comparison is undefined for Complex".
  One unknown: f takes and returns a number (mcmc.metropolis's rule).
  fdjac(f), central differences, for an f duals cannot enter; opts.jac
  takes it or any function.
  OVERRIDE recorded: atan2 and hypot now differentiate (dual and
  hyper-dual). They refused, by an earlier ruling that a function which
  cannot carry the derivative must not drop it; the ruling stands, the
  refusal was simply never replaced by the derivative. Found because the
  third standard test system (helical valley) has an angle in it.
DECIDED, differential equations:
  A package in Cozy, ode.cz: ode45 (Dormand-Prince 5(4)) and ode23s
  (Shampine-Reichelt Rosenbrock 2(3)) behind one driver. Octave's names,
  because those are the names its users will type.
  ode45 is scipy's RK45 rule for rule (first step, error norm, safety
  factor, growth limits, Shampine's fourth-order interpolant), so that the
  reference check is "the same steps", not "close": 18 runs, the same step
  and evaluation counts in each.
  tspan with more than two entries returns the solution AT those times from
  the continuous extension; the solver never shortens a step to hit one.
  A failure (step shrunk to nothing; maxsteps) raises, with where it
  stopped, and the ode45 message names ode23s. It does not return a partial
  solution with a flag: a truncated trajectory plots like a finished one.
  In Cozy and not C: the derivative of a solution by a parameter is then a
  dual pass (errors and steps are judged on value parts, od_mag, so the
  steps are the same with and without the derivative), and complex
  equations work in ode45.
  ode23s takes its Jacobian by jacobian() and df/dt by a dual in t; one
  inverse per step, three products. Second order, as Octave's.
  REJECTED for now: events, a higher-order stiff method, mass matrices.
VERIFIED: tests/ref_interp.py (scipy; 120 knot sets x 6 methods x 3
treatments of the outside; steps exact, cubics to 2e-12), tests/ref_solve.py
(MINPACK's test systems, 22 runs; judged by Python's own copy of each
system), tests/ref_ode.py (RK45 step for step; Radau to 1e-12 for the stiff
ones; a parameter derivative against a central difference of DOP853).
ALSO FOUND: as_dual and as_hdual were not total (as_hdual of a Dual read its
bits as an integer); map_binary refused strings as "min/max" on behalf of
fifteen builtins. Both fixed.

### 41.5 — table.cz — SHIPPED 0.1.80
(the hole: "No join, no group-by, no sort-by on tables.")
DECIDED:
  No table kind. Entry 6 rejected lists and arrays of records, and
  readtable has returned a record of columns since it was written; that IS
  the table. table.cz is nine functions on such records: nrows, rows,
  select, rename, sortby, groupby, join, stack, view. In Cozy, on order and
  match (0.1.76), which were built for this.
  Plain names, as set.cz has, not a `table.` record: these are verbs the
  user types all day.
  groupby's summaries are a RECORD OF FUNCTIONS of the group's sub-table:
  {mean_gdp = fn g -> mean(g.gdp)}. One concept instead of a vocabulary of
  aggregation names, and a summary can use several columns (a weighted
  mean, first-to-last growth), which a (column, function) pair cannot.
  Without summaries: the count, n.
  join: inner by default, "left", "outer". Many-to-many gives every pair.
  Row order is a's order, each row with its matches in b's order (what
  pandas does for inner and left; for outer pandas sorts by key and Cozy
  appends b's unmatched rows, so an outer join begins with the left join).
  A non-key column present in both tables is REFUSED, not suffixed _x/_y:
  the user names things, with rename.
  Missing keys: in groupby they form one group (SQL, dplyr). In join they
  match nothing, not each other (SQL; pandas matches nan to nan, which is
  how a merge on a dirty key silently multiplies rows).
  Missing values made by a left or outer join: nan (an Int column becomes
  Float only when it must) and "". A date or Bool column that would need
  one is refused; there is no missing date.
  A field holding one plain value is a column of one row, so the literal
  {c = "SI", gdp = 70} is a table.
  The printer is view, not show: symb.cz exports show, and a second load
  would have replaced it silently. (Packages do not detect export
  collisions: noted, not solved here.)
  view writes whole numbers in full whatever format() is; otherwise it
  prints as the session prints.
(BUILT at 0.1.88: kind(x) and elt(x), entry 42. The paragraph below is as
written at 0.1.80.)
FOUND ON THE WAY: the language has no kind predicate. The package asks
"can one more string be put under this column?" (try of a concatenation),
which also works on an empty column, where arithmetic tests pass vacuously
for every kind. A kind(x) builtin is the honest fix; it needs a ruling on
names and is not in this piece.
VERIFIED: tests/ref_table.py against pandas (199 comparisons, cell for
cell; inner and left joins row for row), tests/114_table.test.
MEASURED (200000 rows): sortby on two keys 0.12 s; groupby into 5000 groups
0.11 s; join against 5000 keys 0.17 s; outer 0.19 s.

### 41.6 — distributions over arrays — SHIPPED 0.1.81
(the hole: "norm.pdf(x, 0, 1) wants a scalar.")
DECIDED:
  Every pdf, pmf, cdf, inv, logpdf, logpmf of the sixteen distributions
  takes arrays, for x AND for each parameter: arrays of one shape, a number
  going with every element (the language's own rule for elementwise
  operators, so nothing new to learn). The result has that shape; numbers
  in, a number out. rand is unchanged (it already returns a column).
  Parameter arrays are not a luxury: a regression's likelihood is
  sum(norm.logpdf(y, X * b, s)), a mean for every observation.
  ONE code path for numbers and arrays. The densities and their logs are
  array formulas with masks (pick) where the scalar code had `if`: a point
  outside the support is 0 (or -inf) in its own element. The formula is
  evaluated at a harmless stand-in there (ln(1), not ln(-1), which would
  turn the whole array complex) and the mask chooses afterwards. Cost: a
  call with one x is about twice as slow as it was (0.4 against 0.2
  microseconds), accepted for not having two implementations to keep
  equal.
  Where there is no array formula, an element at a time (dist_over): the
  quantiles found by fzero or integer bisection, and the distribution
  functions that need betainc with varying parameters (the builtin takes an
  array only for x) or a sum (hyper). The scalar kernels of those are the
  0.1.71 code, untouched.
  Parameter checks: a pdf or cdf refuses if ANY element of a parameter is
  out of range (naming the array); a log density returns -inf in the
  elements that are, as before for scalars, because in a posterior the
  parameters are what is sampled.
VERIFIED: tests/ref_dist.py gained a group: 836 array calls (columns, rows,
matrices, parameter arrays, one x with parameter arrays; arguments outside
the support, non-integers, inf, nan), each required to equal one call per
element EXACTLY. One call per element is what the older groups compare
with scipy, so their agreement carries over. The group was shown to fail
(a factor 1 + 1e-15 gives 671 mismatches).
MEASURED: norm.logpdf on a million points 0.06 s (0.19 s as a map over the
old scalar function); poisson.logpmf 0.2 microseconds an element; binom.cdf
0.65; student.inv 5.6.
NOT DONE: betainc and gammainc with dual numbers (derivatives of the
gamma- and beta-family distribution functions by their parameters).

### 41.7 — the sparse direct solve; eigs — SHIPPED 0.1.82
OVERRIDE of entry 1 and of the decline recorded at 0.1.5x ("sparse \ is not
in the founding kernel set": solvers are packages on S * v). The decline was
right about cost and wrong about need: cg solves symmetric positive
definite systems only, and a user with a banded unsymmetric system had
dense(S) \ b or nothing.
DECIDED, the solve:
  S \ B for a real square sparse S: splu.c, the left-looking LU of Gilbert
  and Peierls (CSparse's algorithm) with threshold partial pivoting (the
  diagonal is kept if within a tenth of the largest candidate), on a
  reverse Cuthill-McKee ordering of A + A'. Own code, no library, as every
  kernel here. RCM and not minimum degree: seventy lines against four
  hundred, never bad, and the honest limit is written down with numbers.
  lu(S) returns the factors as VALUES, {L, U, p, q} with sparse L and U,
  and lusolve(F, B) solves from them: "factor once, solve many" without an
  opaque handle kind. lusolve checks the record (triangular with a full
  diagonal, p and q permutations) before it substitutes, because a record
  is something a user can build.
  Refused: complex sparse, rectangular, a sparse right-hand side.
DECIDED, eigenvalues:
  eigs(A, k[, sigma[, opts]]) in sparselin.cz, IN COZY: Krylov-Schur on
  S * v (or on lusolve for a shift), the dense work by eig, schur and
  ordschur. sigma = inf, the default, reads "nearest infinity": largest.
  A symmetric matrix stays real (eigenvectors of the projection); any
  other goes through the complex Schur form.
  A restart keeps the wanted k and half of the rest (Stewart); the search
  space is 20 or 2k + 2 for a symmetric matrix, 40 or 4k otherwise
  (measured: on a hard unsymmetric case 20 took 627 restarts and 18 s, 40
  took 54 and 7 s).
  The start vector is deterministic noise, not ones or a sine (which are
  orthogonal to many eigenvectors of structured matrices), and not rand
  (the session's stream is the user's).
  A SETTLED ANSWER IS CONFIRMED before it is returned: see the trap almanac
  (0.1.82). Cost: an easy problem takes two passes instead of one.
VERIFIED by tests/ref_sparse.py: the solve against SuperLU on eight
structures (to 0.015 of 100 cond eps), backward error 7e-16, L U = A[p, q]
to 1.5e-15, singular matrices refused; eigs against dense eig on eight
jobs (largest, smallest, shifted, complex shift; sparse and dense), the
wanted SET to 1.3e-11.
MEASURED and written into KNOWN_LIMITATIONS: grids, a long tridiagonal
system, and a random matrix that no ordering saves (SuperLU's times beside
ours).

### 41.8 — pmap: map in forked processes — SHIPPED 0.1.83
RULED (owner): pmap by forked processes, not threads in the interpreter
(its values are reference-counted without locks, its state is in statics).
DECIDED:
  pmap(f, xs[, workers]) IS map(f, xs). One sentence carries the design:
  what it accepts, what it returns, what it refuses and in which words,
  and the order in which a user sees printing, refusals and raises are
  map's, because the results are put together by map's own Collect, in the
  order of the elements, as they become complete in that order.
  A worker is fork(): it has the session for nothing (the function, what it
  captured, globals, packages), so nothing is serialized TO a worker and no
  function ever has to be. Only results cross, and a result is what an
  array holds, so the wire format is a tagged copy of memory between two
  images of one program. No shared memory, no thread, no lock.
  Elements are dealt round (k mod W). No queue, no stealing: a worker
  needs no word from the parent after it starts, which is what makes the
  parent a plain reader of pipes.
  Random numbers: one draw from the session's generator, and each call
  seeded from that draw and the element's POSITION (splitmix64 of base +
  k * golden ratio). Not per worker: an answer that changed with the number
  of cores would make every simulation unrepeatable on another machine.
  What a call prints is captured in the worker and written by the parent in
  element order: it then reaches the pager and an embedder's buffer, which
  a worker's own stdout would not, and reads as map's output does.
  A raise is reported as "pmap: element k: message", k the FIRST in element
  order; workers past k are killed, workers before it are waited for (an
  earlier raise would be the one to report).
  Ctrl-C: SIGINT is blocked in the parent for the length of the job and
  looked for ten times a second; the workers are killed and reaped, memory
  freed, and only then is the signal let through.
OVERRIDE of the plan's own line ("refuse politely in the browser"). Where
there is nothing to fork (emscripten), and inside a worker, pmap makes the
calls in sequence, each seeded as it would have been. Reason: a script
with pmap in it then runs everywhere and gives the same numbers, the
manual's transcripts and the goldens run in the wasm suite (which is how
the forked and sequential paths are held to each other: 62 goldens, one
answer), and a function that uses pmap inside can be handed to pmap. A
refusal would have bought none of that. Owner's to overrule.
EXTENSION of map, made because pmap is map: a row or a column returned for
an element is one row of the answer (n x m). Without it a replication
could return one number. A reduction (sum[k = ...], (x ~> f) |> r) still
refuses arrays: sum of that matrix is one number, which is not what the
line says. Records do not come back (no array of records: entry 41's
NOT BUILT).
FIXED IN PASSING, in map (found by reading Collect for the above): a
complex among duals was stored as a dual (2i became 2eps); a date among
numbers made dates of the numbers. Both are now refused, as the matrix
literal refuses them.
REJECTED:
  threads                       ruled out above.
  a worker pool kept between calls   state to go stale; fork is 0.3 ms.
  dynamic scheduling            needs a channel to each worker; measure a
                                job that suffers first.
  sending closures to workers   fork already did.
  streams per worker            answers would depend on the core count.
CHECKED: tests/ref_pmap.py, pmap against map on generated cases (950
comparisons: every kind, shape, raise and refusal; random jobs equal for
1, 2, 3, 5 and all workers); it found one disagreement, in map (a Record
among rows was called "a single value"). tests/run_pmap.py: output order,
Ctrl-C at a terminal, an interrupt to the session alone, a killed worker,
no worker left. Both validated by breaking the thing they check.

### 41.9 — the tensor kind — SHIPPED 0.1.84
OVERRIDE of entry 6's sequencing ("sequenced last", trigger: "the first
co-skewness/co-kurtosis workload, or the first third-order derivative a
session actually needs"): built on the owner's instruction, before either
arrived. Both workloads were therefore built with it, so that the kind
ships with the uses it was designed for and is tested through them:
coskew and cokurt, and third in autodiff.cz.
BUILT AS DESIGNED in entry 6: a SEPARATE kind (VAL_TENSOR), never an array
with more extents; construction, indexing, slicing down to matrices,
elementwise operations with scalars, and contraction; no broadcasting.
Array is untouched: 3329 goldens passed before a line of tensor test
existed, and the kind sweep (a tensor offered to every builtin and
operator form, 134125 expressions) found no builtin that read one as
something else.
DECIDED, beyond what entry 6 said:
  A tensor has THREE axes or more. Whatever an operation leaves with two or
  fewer is a matrix, a column or a number. This is the decision that keeps
  the kind small: there is no tensor that is "really" a matrix, so no
  builtin needs a tensor case and no tensor needs a matrix's functions.
  The price is at extents of 1 (below).
  Reals only (doubles). Row-major, the last index fastest, as a matrix.
  One index per axis, always. An Int drops its axis; a colon, a range, a
  list or a mask keeps it. `end` works on each axis. One remaining axis is
  a COLUMN (there is no better-founded choice; documented).
  Assignment: a number, or the shape the same indexing would return.
  In place when the name holds the only reference, as arrays.
  T + S and T - S for one shape: entry 6 listed "elementwise ops with
  scalars" only, but a moment tensor is an average and an average is a
  sum; a vector space without its addition was not what was meant. No
  T .* S, no comparisons, no functions of a tensor.
  contract(A, B, i, j) with lists for several pairs, and contract(T, i, j)
  for a trace; operands may be matrices and vectors, so contraction
  composes with everything two-dimensional. Computed as permute, permute,
  one matrix product (the backend's): no tensor BLAS.
  outer(a, b, ...), permute(T, p), ndims; size, numel, reshape extended.
  Printed on one line as the call that makes it (so save writes that, and
  a golden is a round trip); on the screen as its matrices under their
  leading indices.
  Up to 8 indices now compile; `end` is kept per axis (it was kept for 2).
THE PRICE, stated: an array cannot say whether it is a vector or a matrix
with an extent of 1. To outer and contract a row or a column is a vector.
A result of two axes with an extent of 1 comes back as such an array and
is read as a vector by the next call. Found by the reference script on
its first run (the portfolio moment of ONE asset: a 1x1x1 tensor
contracted to 1x1, whose axis 2 the next contraction named). Resolved for
contract: naming axis 2 of a row or column takes it as the matrix. Not
resolved for outer. In KNOWN_LIMITATIONS.
NOT BUILT: complex or dual elements (so third is a difference of exact
Hessians, not exact); T .* S; reductions over an axis; einsum notation;
sparse tensors; tensors as results of map. Each waits for a transcript.
CHECKED: tests/ref_tensor.py against NumPy and SciPy, 1832 results (order
of elements; 300 random indexings and 200 assignments, with aliases; 100
permutations; 100 outer products; 400 contractions; arithmetic; both
moment tensors, and portfolio skewness and kurtosis through four
contractions against scipy.stats; third against derivatives written out).
Validated with three planted defects: 234 disagreements.
FOUND ON THE WAY: tests/verify_examples.py had verified "0 of 0" builtin
help examples since the doc table left eval.c for doc/builtins.tsv; it
reads the table now, refuses a count under 100, and found one example
that had never run (today's). And A' of a tensor returned the tensor:
transpose returns anything that is not an array unchanged. A tensor is
now refused there; the rest of that looseness is recorded, not changed.

### 41.10 — reverse mode: the tape — SHIPPED 0.1.85
OVERRIDE of entry 37's parking ("PARKED, for the owner: reverse mode";
trigger: an estimation whose time is the gradient's with k in the
hundreds), on the owner's instruction.
Entry 37 named three ways to build it: "a new value kind, a recording VM
mode or operator overloading on a taped array type". NONE WAS TAKEN, and
this is the decision to read:
  The eps part of a dual number is a linear functional of the inputs.
  Forward mode keeps the VALUE of that functional on one direction. While
  a tape records, the eps part is instead the NAME of a node, and each
  operation on duals records what its result's functional is made of: a
  weight and a node for each operand. Played backwards from the result,
  that is the gradient.
So the tape is a second reading of the kind that exists. No new kind, no
new element type, no change to the VM, and every place that already moves
duals about (indexing, assignment, concatenation, transpose, sort, pick,
map, loops, closures, records) moves names exactly as it moved numbers.
TWO PROPERTIES carry the design.
  (1) The algebra is not restated. A weight is obtained by running the
  same operation, forward, on the operands' values with a unit seed in one
  place: tape_binary asks scalar_arith_k, tape_unary asks the scalar
  function, dual2 already has its two partials. Whatever differentiates
  forward differentiates on the tape by the same rule, including every
  function added later. There are three hooks, not sixty.
  (2) A miss is loud. A name is the node's number plus a fixed fraction
  (TAPE_TAG): code that adds or scales eps parts as numbers, which is
  correct in forward mode, makes of names something that is not a name,
  and the next recorded operation refuses it. (Adding a constant's zero,
  or multiplying by one, leaves a name intact, and is also correct.) The
  gradient is then forward mode's to compute: autodiff.cz's grad is
  try(tapegrad) or else the forward pass. So an operation the tape was
  never taught costs time and not an answer. Demonstrated by removing two
  of the hooks: the reference script got refusals, no wrong number.
DECIDED:
  tapegrad(f, x): builtin. x real (a number or an array); f returns a
  number. A column back, as grad's.
  grad(f)(x): forward below 8 variables, the tape from 8, forward again
  wherever the tape raises. The line is measured: the tape costs 5 to 50
  evaluations of f, forward mode about 2 for each variable.
  The matrix product is recorded as ONE entry (the operands are kept, the
  result's m n nodes are a run): backward it is Abar = Zbar B' and Bbar =
  A' Zbar by the real kernel. Element by element it would have been 2 m k
  n nodes; this is what makes a likelihood on X * b cost two more products.
  The typed dual loops of entry 37 stand aside while a tape records (they
  add planes of numbers): everything but the product is recorded an
  element at a time. Slower than it could be, and written down as such.
  Not finite: any weight or value that is not finite marks the tape, and
  tapegrad raises. inf * 0 is forward mode's to define (entry 37's law).
  Refused while recording: dual() and dualeps (forward seeds have no
  meaning there), pmap (workers would write to copies of the tape),
  another tapegrad. Hyper-duals do not mix with duals already.
NOT BUILT: reverse mode for jacobian (m outputs: m backward passes);
a Hessian as k dual passes over a taped gradient (entry 37's sketch: it
needs names AND forward eps in one value, which is a new kind after all);
whole-array records for elementwise operations (the remaining factor of
about 5 on a long likelihood); linear algebra's adjoints.
MEASURED (two cores, built-in kernels; OpenBLAS in brackets), Poisson
likelihood, N = 20000:  k = 100: f 3.9 ms, tape 21 ms, forward 767 ms
[1.1, 14, 250];  k = 1000: f 54 ms, tape 216 ms [20, 151];  k = 10: tape
8.4 ms, forward 6.8 ms. Elementwise functions of n variables: the tape
passes forward mode between n = 4 and n = 8.
CHECKED: tests/ref_tape.py runs every builtin and every operator form of
the kind sweep on values made from x, both ways (21984 expressions, 1817
answered by both, 1407 with a gradient that is not zero), 250 generated
composites, and six likelihoods against their formulas. Agreement 1e-12;
the tape answered nowhere that forward mode refused; its only declines
were dualeps. Validated: a wrong weight gave 1286 failures.

### 41.11 — Windows by WSL, documented — SHIPPED 0.1.86
RULED (owner): "Document WSL only". No port.
WRITTEN: README (Build: the commands, from `wsl --install` to `make
install`), one sentence in the manual's first section, and an entry in
KNOWN_LIMITATIONS that lists what a native port would have to replace.
VERIFIED, and what was not: the Linux commands were run on Ubuntu 24.04
(the distribution `wsl --install` installs by default, and the CI system):
a clean export of the tree builds with only build-essential, and `make
install` installs. The Windows command and its requirements (Windows 11,
or Windows 10 version 2004 / build 19041 and later; Ubuntu by default;
WSL 2) are from Microsoft's documentation (learn.microsoft.com/windows/
wsl/install), not from a run: there is no Windows machine in the project.
The documents say so in those words.
THE CAMPAIGN, closed: eleven pieces, 0.1.76 to 0.1.86, each its own pull
request (#37 to #47).

## 42. kind and elt; the kernels at -O3 — SHIPPED 0.1.88
ASKED (owner): "should we implement kind() operator?" and "why is
compilation done with O1? Are you afraid of optimizing more aggressively?
Or is there no benefit to that?"
RULED (owner): build kind and elt as described, replace all workarounds,
compile linalg_tier0.c at -O3; one pull request.

KIND AND ELT. Two builtins, not a family of is... predicates:
  kind(x)  what x is, by the name the error messages already use: "Int",
           "Float", "Bool", "String", "Complex", "Date", "Dual", "HDual",
           "Null", "Array", "Sparse", "Tensor", "Record", "Closure",
           "Builtin".
  elt(x)   what an array holds, by the same names; "Float" or "Complex"
           for a sparse matrix, "Float" for a tensor.
Both return strings, answer for every value, and never raise: the point of
asking is to branch BEFORE an operator refuses.
DECIDED HERE, open to a ruling:
  elt of a value that is not an array, a sparse matrix or a tensor is
  kind(x). So elt(x) == "String" is true of a string and of an array of
  strings, the question a function taking either wants answered, and elt
  is total like kind. The alternative (refuse a non-array) makes a
  predicate that raises.
  "Closure" and "Builtin" are two names, as in the error messages. "Is it
  callable" is therefore two comparisons.
  elt([]) is "Int": the empty literal is an Int array, which is what the
  language already made of it.
  Inside grad, tapegrad or dual arithmetic a number IS a Dual and kind says
  so. A function that branches on kind(x) == "Float" takes the other branch
  under differentiation; a test for "a number" names the kinds it accepts.
THE WORKAROUNDS. Replaced: in table.cz the three column tests (strings,
numbers, Bools), the two "is it a record" tests, the join's "is how a
string", and the view's "is it a real number"; in sparselin.cz the test
for a sparse matrix. NOT replaced, on purpose: table.cz still tries
int(v) on row positions and [ca; cb] in join and stack, and sparselin.cz
tries A - A'. Those try the operation whose result they use, and whether
it fails depends on values and shapes, not on kind.
FOUND by replacing them:
  eigs's test for "sparse" was "adding 0 is refused", which is also true of
  a Bool, a string, a record and a function. Such an argument went down the
  sparse path and was reported as "A - sigma I cannot be factored ... if
  sigma is an eigenvalue, move it a little". eigs now refuses, first, an A
  that is not a matrix of numbers, and names what it got.
  The column test "can one more number be put under it" is false for a
  0x0 empty and for a row: it tested shape as well as kind. No call of the
  table functions was found where this changed an answer.
VERIFIED: 1754 calls of the nine table functions and eigs, on 46 values of
every kind, under the packages before and after. The same 385 succeed and
the same 1369 fail; every answer and every message is identical except 64
refusals by eigs, which now name the argument. tests/121_kind.test (76
goldens); the kind sweep in test-asan calls both with every kind.

THE KERNELS AT -O3. The shipped build was -O2 throughout (the -O1 in the
deploy log is the sanitizer build, where -O1 is what exposes setjmp
clobbers). Measured, GCC 13.3, x86-64, two cores, built-in backend, best of
three, three rounds:
                         -O1     -O2     -O3    -O3 on linalg_tier0.c only
  scalar loop, 3M      0.257   0.139   0.178   0.140 s
  fib(25)               24      13      14      13 ms
  A * B, 300 x 300      9.3     9.3     5.5     5.5 ms
  S \ B, 300 x 300      18      17      14.5    14.4 ms
  eig, 120 x 120        22      19      16.5    16.6 ms
  sort, 1M              23      23      43      (no difference, see below)
-O3 on every file is a net loss: the interpreter's loop is 28% slower and
sort nearly twice as slow. -O3 on the kernel file alone takes the kernel
gains and nothing else. Re-measured on the final build against the same
objects with the kernel file at -O2: A * B 9.9 -> 5.5 ms, S \ B 17.0 ->
14.2 ms, eig 18.9 -> 16.5 ms, eig(rand(300)) 0.36 -> 0.33 s; the scalar
loop, fib, coskew and tapegrad within 3%. sort and the elementwise chain
each show the same two timings from BOTH binaries (19.7 and 26.7 ms; 9.0
and 11.3 ms), run to run: the machine, not the build.
BUILT: one target-specific flag, $(OBJDIR)/linalg_tier0.o: CFLAGS +=
$(KERNEL_OPT), with KERNEL_OPT in the flags stamp so a tree built before
the change rebuilds once. `make KERNEL_OPT=` is the old build.
NOT DONE, and why: -march=native (up to 1.4 times more on the kernels, and
a binary tied to its CPU family); the WebAssembly build (one emcc command
for all files at -O2; not measured); other compilers (the file compiles
clean at -O3 under GCC 13, GCC 14 and Clang 15; only GCC 13 was timed).
With BACKEND=openblas or accelerate the file is not in the build.
FOUND ON THE WAY: the README still gave tier0's eig(rand(300)) as 20.6 s,
a figure from 0.1.6. It is 0.33 s. Replaced by what was measured now.

## 43. Derivatives through \, /, inv, det and chol — SHIPPED 0.1.90
ASKED (owner, 2026-12-15): "what else are we missing in your view from this
project?" The first item of the answer was that derivatives stop at linear
algebra: grad of anything containing det, \, inv or chol was refused, in
both modes, so a Gaussian likelihood with an estimated covariance fell back
to finite differences.
RULED (owner): "yes, do both" (these rules in forward and reverse mode, and
the stale documents, which became 0.1.89).

THE DESIGN IN ONE LINE. Nothing is factored in dual arithmetic. The real
kernel computes the function on the value parts, and that is the value part
of the answer to the bit; the derivative parts are a correction built from
products and from solves with the REAL matrix.
  solve   X <- X + A0 \ (B - A X) from X = X0: Newton's step for A X = B.
          The error after a pass is the error before times (I - inv(A0) A),
          which has no value part, so each pass is exact to one more order
          in eps: one pass for a dual (eps^2 = 0), two for a hyper-dual.
  inv     A \ I.   B / A is (A' \ B')', as before.
  chol    dL = L0 Phi(Li dA Li'), Phi the lower triangle with half the
          diagonal; second order by the same map applied to
          dA12 - L1 L2' - L2 L1'.
  det     a number. Up to 4 x 4, expanded along rows in the elements' own
          arithmetic. From 5 x 5, first order is G . dA with G the cofactor
          matrix; second order on the planes.
WHY THIS SHAPE. The tape (entry 41.10) already records a matrix product as
one block and knows how to run it backwards. A correction made of products
by constant matrices is therefore recorded with no new kind of tape entry:
on the tape the solve by A0 is a product by inv(A0). Reverse mode for all
five functions cost no backward code at all. Off the tape the same
correction runs on the planes (the solve is linear in its right-hand side,
so the planes of the residual are solved side by side; chol has its own
plane routine).

DECIDED HERE, open to a ruling:
  1. Least squares is refused with duals (A not square), naming the normal
     equations. The derivative of the QR solution exists and is not built.
  2. det up to 4 x 4 is expanded (a polynomial: exact on integers, and an
     entry that does not enter a derivative gives an exact 0). The change
     of method at 5 is visible only as 1e-16 where 0 would be. Same law as
     the direct sum in fft under 128 points (PLAYBOOK, 0.1.78).
  3. chol's derivative reads the lower triangle of dA, because chol reads
     the lower triangle of A.
  4. At a singular matrix \, inv and chol raise as they do for real
     matrices; det answers, value 0 and derivatives from the SVD.
  5. A matrix with nan: det is nan (and its derivative parts nan; on the
     tape the gradient declines and forward mode answers nan).

MEASURED, AND WHAT IT CHANGED.
  det's derivatives by the inverse, against exact rational arithmetic, one
  singular value small:
    second order (terms of 1 / s_min^2 cancel): error about 5 eps cond on
    every backend, 7e-8 at s_min = 1e-8.
    first order (d0 inv(A0)'): 1e-15 at every condition number on the
    built-in kernels, 7e-7 at s_min = 1e-10 on OpenBLAS. On the built-in
    kernels det and the solve are one elimination and their errors cancel
    in the product; OpenBLAS factors A for one and A' for the other.
  The SVD forms (cofactors sigma U diag(c) V'; second order as det(S + F)
  expanded with the cancelling terms left out) stay under 1e-13. RULE: both
  orders take the SVD below rcond 1e-4, and at a singular matrix. The first
  draft sent only hyper-duals there, on the strength of the built-in
  backend; the reference script run on OpenBLAS said otherwise.
  The first experiment could not tell the two forms apart: with singular
  values spaced geometrically both lost digits at the same rate, because
  the derivative itself is that sensitive. One small singular value among
  ones of size 1 separates the method from the problem.
  Speed, two cores, n = 300, covariance of 3 parameters, chol and a solve:
    f 10 ms; forward 35 ms a parameter; tape 105 ms (49 building the
    covariance element by element); Hessian 81 ms a pair. OpenBLAS: 4.5,
    14, 65 (48), 29.
  Three steps got there from the first version (228 ms for the three
  forward passes, 1512 ms for the Hessian): the Cholesky factor inverted
  as a triangle; off the tape, a solve on the residual's planes in place
  of an explicit inverse; chol's planes computed directly (3 products for
  a dual, 10 for a hyper-dual, where the general route made 6 and 34).

VERIFIED. tests/ref_adlinalg.py: (A) numpy's complex step along random
directions, and chol by its defining equation; (B) the same functions
written in Cozy with no call to det, \, inv or chol, differentiated by the
automatic differentiation that existed before; (C) tape against forward
directions; (D) det near and at singular matrices against Python's
Fraction. Twelve planted defects, each caught. tests/ref_tape.py's sweep
now meets the five functions in both modes.

PARKED, with triggers:
  - a solve record on the tape (store the factors, run the transposed solve
    backwards) in place of the explicit inverse. Trigger: a likelihood
    where the tape's linear algebra, not the building of the matrix, is
    the measured cost.
  - recording elementwise array operations whole (KNOWN_LIMITATIONS, "Only
    a matrix product is recorded whole"): it is about half of the tape's
    time above on the built-in kernels and three quarters on OpenBLAS.
  - derivatives of eig (eigenvalues of a symmetric matrix first), of
    least squares, of expm. Trigger: a session that needs one.

## 44. The reference scripts in CI; timings with a baseline — SHIPPED 0.1.91
ASKED (owner, 2026-12-16): "great explanations. ok, so what is next". The
answer put one small piece of test infrastructure before the estimation
package: the reference scripts in CI, and a benchmark with a stored
baseline. RULED: "yes, proceed. i agree with your recommendations".

REFERENCES. tests/run_refs.py (`make refs`) runs every tests/ref_*.py
against ./cozy and gives one verdict.
  needs    read from each script: the imports at its top, and for the two
           that drive Dynare an entry in the runner. No table of modules
           to keep in step with the scripts.
  skips    a script whose needs are missing is skipped and named with what
           was missing. COZY_REQUIRE_REFS=1 makes a skip a failure; CI
           sets it. A run in which nothing ran fails either way.
  verdicts three scripts printed numbers and exited 0 whatever happened
           (PLAYBOOK, "the reference that only printed"). tests/refpins.py
           gives them one: every literal of 8+ digits in the golden file
           must be a number the reference produces. Tolerance: two units
           in the literal's last place or 1e-9 relative, whichever is
           larger; signs not compared; below 1e-12 counted as dust. Each
           script carries the count of literals its golden file held when
           the check was written, as a floor.
  the 28-variable model: ref_dsge2.py writes tests/data/nk_baseline.cz
           out in Dynare's language (variables, parameters, equations,
           starting point, shock sizes) and solves it with Dynare. The
           equations are the fixture's; the solver is not.
  CI       job refs: Python 3.13 with tests/requirements-refs.txt (the
           versions the scripts were run with here), Dynare 6.0 from
           Ubuntu 24.04, both Linux backends.

BENCHMARK. tools/bench.py (`make bench`, `make bench-record`), cases in
bench/cases.txt, baseline in bench/baseline.json keyed by backend.
  a case   setup lines and one timed expression. 35 of them: ten dense
           kernels, five whole-array operations, six of the interpreter,
           five derivatives, nine of packages and the larger builtins.
  a time   the least sample over three passes through the whole list;
           each sample at least 50 ms (a fast expression is repeated
           inside it), seven samples a pass.
  compare  every ratio now/baseline is divided by the median ratio, so a
           uniformly slower machine shows 1.00 throughout; a case beyond
           1.5 either way is marked. Measured spread on the recording
           machine: 1.15 at worst over five comparisons, once the
           whole-array cases were cut from a million elements to 20,000
           (PLAYBOOK, "the benchmark that timed the neighbours").
  exit     non-zero for a case that does not run, a case without a
           baseline, a baseline for a case that is gone; for a marked
           slowdown only under BENCH_STRICT=1.
  in `make test`: `bench.py --check` runs every case once, untimed (3 s),
           and checks every recorded backend's baseline against the list.
CONSIDERED AND SET ASIDE. Failing CI on a slowdown: a shared runner's
timings are not evidence, and a red build nobody believes teaches people
to ignore red builds. Turning the three printing references into scripts
that drive Cozy themselves: the golden files already compare Cozy with
the literals in `make test`, on every backend and in the browser build;
the missing link was literal-to-reference, and that is what was built.
A table of Python modules per script: it would be a second place to
edit, and the scripts already say what they import.
FOUND, NOT FIXED. On tier0 `eig` of a symmetric matrix takes 2.4 times
`eig` of a general matrix of the same size (KNOWN_LIMITATIONS, Numerical).

## 45. Singular to working precision; nan in a matrix — SHIPPED 0.1.92
FOUND (0.1.89, 0.1.90): `[1, 2, 3; 4, 5, 6; 7, 8, 9] \ b` was answered with
numbers of size 1e15 on the built-in kernels and refused on OpenBLAS; a nan
inside A gave nan on the built-in kernels and "singular" on OpenBLAS.
RULED (owner, 2026-12-16, to both recommendations): refuse on every
backend; nan on every backend.

WHAT "SINGULAR TO WORKING PRECISION" HAD TO MEAN. A matrix that is singular
before rounding (rank-deficient in exact arithmetic, rounded when formed or
while eliminated) must be refused, and a matrix that is only badly scaled
must not. Five statistics were measured, each on 40,000 to 120,000 matrices
singular before rounding (six families, sizes 2 to 300) and on regular
matrices of prescribed condition, before one was kept. (The measuring was
done in numpy with LAPACK's factorizations; tests/ref_singular.py then holds
Cozy's own code to the rule on every build.)
  the smallest pivot over its column     has a tail. In units of n eps the
      median is 0.01 and the largest seen 3013: when the leading block of a
      low-rank matrix is itself badly conditioned, the last pivot is
      rounding magnified by that condition. No line catches all of them.
  the QR diagonal over the column length (the rank test of 0.1.89)   the
      same tail, longer: largest seen 1.7e7 units; 0.9% above the line at
      n = 3.
  1 / ||inv(A D)||_F, columns scaled      no tail (at most 0.9 eps): what
      a backward-stable factorization inverts is within rounding of A. But
      it refuses [1, 1; 1e-20, 2e-20] and the X'X of regressors 16 orders
      apart, which are sound.
  the largest |a_ij| |inv(A)_ji|          unchanged by any scaling, and no
      use: up to 312 eps for singular matrices, from 22 eps for regular
      ones of condition 1e15.
  1 / ||inv(R A C)||_F with R, C from the unscaled factorization   40 eps
      for badly row-scaled singular matrices: elimination on unscaled rows
      is not accurate row by row.
  KEPT: scale rows then columns by powers of two (exact) until the largest
      entry of each is in [1/2, 1); factor THAT matrix; 1 / ||inverse||_F.
      Singular before rounding: at most 2.4 eps, at every size from 2 to
      600 (by QR, 97,712 matrices; 7.3 eps at n = 300 by LU). Regular, condition 1e14:
      33 eps or more.
THE LINE. 16 eps, the same at every size. The first draft was 4 n eps, the
convention for numerical rank; the measurement does not support the n (the
largest value was at n = 5), and at n = 100 that line refused 92% of regular
matrices of condition 1e14. With 16 eps the share refused goes from under 1%
at 1e14 to over 98% at 1e16.5 for every n from 2 to 300.

TWO STAGES.
  screen   three fixed probe right-hand sides (generic reals, size 1/2 to
           3/2, mixed signs; a column of +-1 is exactly orthogonal to a
           null vector like (1, -1, 0, ...) half the time) and up to eight
           of the caller's own columns ride in the same kernel call. The
           question is asked of the SCALED matrix S = R A C without forming
           it: a right-hand side R^-1 p gives z, and ||C^-1 z|| / ||p|| is a
           lower bound on ||inv(S)||, so one over the largest can only
           overestimate the number the line is drawn on. Above 1e4 times
           the line: answered, with nothing more done. (Asked of A itself,
           as in the first draft, every badly scaled system looked suspect
           and went to the verdict: 27.8 ms for a 300 x 300 system that
           takes 2.7.)
  verdict  below it: the scaling, a Householder QR and a back substitution
           of our own (solve_singular). Not the kernel: a matrix refused on
           one backend is then refused on all, in the same words. A kernel
           that reports an exactly zero pivot is sent here too, for the
           words, and so is a matrix with entries too near the ends of the
           format to scale with a multiplication.
  naming   the first column whose QR diagonal is at most 16 eps of its
           length ("a combination of the columns before it"); if none (the
           tail), the largest row of the inverse ("a combination of the
           others"); a zero column is called zero. For / the words are
           rows; from inv the message begins "inv:".
NAN. A is read once into the kernel's buffer and looked at there. A nan:
every entry of the answer is nan, no kernel called.
LEAST SQUARES. The same tail was in lstsq's rank test: 12 of 7200
rectangular matrices of low rank were answered. After its QR, the inverse of
R (columns scaled to length 1) is held to lstsq's own line, 4 max(m, n) eps.
COST, AND WHAT PAID FOR IT. The first working version cost a lone 300 x 300
solve 2.3 times its time, a badly scaled one ten times, and a 5 x 5 one 76%;
`make bench`, one release old, and three small timing scripts said so. What
was done about it, in order: read the matrix once, not three times; a
multiplication, not a division, in the norm; the screen on the scaled
matrix; probes from a table; powers of two from the bits; one block of
memory, on the stack when small; real matrices copied, not fetched entry by
entry; and in the built-in kernel the right-hand sides ride in the rows of
the matrix, with the back substitution done a row at a time. The last two
are worth more than the test costs: against 0.1.91, with the test, a lone
300 x 300 solve takes 2.29 ms, not 2.73 (0.97, not 1.40, on OpenBLAS) and a
50 x 50 one 21 microseconds, not 32. A 5 x 5 solve takes 0.54 microseconds
where it took 0.41, and a 2 x 2 one 0.28 where it took 0.16.
CONSIDERED AND SET ASIDE. A pivot test inside each kernel (four kernels, and
the tail). A condition estimator of the LAPACK kind (it needs the factors,
which the seam does not return; a second factorization would double every
solve). Running the verdict on every solve (a QR of our own at tier0 speed).
Two probes instead of three (4% of a lone 300 x 300 solve, for a blind side
a thousand times more likely).
NOT COVERED. The sparse solver. inf inside a matrix. Rows more than 300
orders of magnitude apart (the multiplier underflows; found while writing a
golden).


## 46. Estimation: ols, iv, mle — SHIPPED 0.2.0
RULED (owner, 2026-12-16): "yes, proceed. i agree with your recommendations",
of which the first was an estimation package with `ols`, `iv` and `mle`,
each returning coefficients, standard errors and a covariance matrix, and
0.2.0 defined as that package shipping.

ONE SHAPE. Every estimator returns a record with b, se, V, t, p and table
(name, b, se, t, p as columns, which table.cz views). wald and delta take
anything with b and V, so they work on all three and on a record made by
hand. X is a matrix: no formulas, no automatic constant.
LEAST SQUARES BY A THIN QR. b = inv(R) Q'y and inv(X'X) = inv(R) inv(R)',
with R scaled by the columns' lengths before it is inverted. The normal
equations square the condition number, and with 0.1.92 inv(X'X) would be
refused for regressors that X \ y handles. qr(A) returns Q square, m by m,
so qr(A, "thin") was added to the language for this.
THE RANK TEST IS THE PACKAGE'S OWN, and is the rule of rectangular A \ b
(a column's part outside the ones before it against 4 n eps of its
length; then the norm of the inverse of the scaled R). Asking the square
solver about R does not work, and the first draft did: an upper
triangular R with a diagonal entry of 5e-16 is, as a square system, only
badly scaled (0.1.92 scales its rows), so collinear instruments went
through. A golden written for the refusal caught it.
COVARIANCES, and whose convention each follows (all checked against the
library named, to 1e-10):
  classical  s^2 inv(X'X), s^2 = e'e / (n - k)            statsmodels OLS
  hc0..hc3   White's and MacKinnon-White's; "robust" is hc1  statsmodels
  cluster    G/(G-1) (n-1)/(n-k), t on G - 1               statsmodels, Stata
  hac        Bartlett weights, no small-sample factor      statsmodels
  iv         n - k throughout (Stata's `small`)            linearmodels, debiased
MLE. BFGS on exact gradients to get near, then Newton steps on the exact
Hessian, each accepted when it makes the gradient smaller. The second
stage exists because optim.cz's searches test the function, and within
rounding of an optimum the function has nothing to say (KNOWN_LIMITATIONS,
"Estimation"). V is the inverse of minus the Hessian; with f returning one
entry an observation, the scores are an exact Jacobian and "opg" and
"robust" follow. A Hessian that cannot be inverted is refused with the
parameter named, by 0.1.92's test; one that is not negative definite is
refused as a saddle.
P-VALUES from the lower tail (2 cdf(-|t|), erfc for the normal): 1 - cdf
is zero for every p below 1e-16, and the reference said so on its first
run.
CONSIDERED AND SET ASIDE. A formula interface and tables as input (a
second design, for a ruling). Dropping rows with nan (silent loss of
observations; refused with a count). GMM, VAR, panel estimators (not
asked). Fixing optim.cz's line searches here (they are pinned by goldens
of their own; reported).

## 47. est.cz on Stata's conventions — SHIPPED 0.2.1

RULING (owner, 2026-12-16, on 0.2.0's two conventions): "make compatible
with stata", twice; and of `wald`'s p-values under 1e-16 being 0,
"nothing wrong with that, just document it".
WHAT CHANGED.
  iv          was n - k and t throughout (linearmodels, debiased). Now
              ivregress 2sls: e'e / n, z, no factor on robust, cluster or
              hac; opts.small = true gives n - k, t, n / (n - k) on robust
              and hac, n / (n - k) G / (G - 1) and t on G - 1 with
              clusters. "hc0" and "hc1" stay literal. r.df is inf without
              small, and wald then gives chi-squared only.
  ols hac     was without a factor (statsmodels' default). Now n / (n - k),
              as newey; statsmodels agrees with use_correction = True.
  iv hac      new, as vce(hac bartlett #): the Bartlett sum over the
              scores of the first-stage fits.
  mle robust  was the bare sandwich. Now times n / (n - 1), as ml's
              vce(robust) ([P] _robust). Not asked for by name; done
              because it is the same ruling, and reported.
  es_meat takes a mode (ols, iv, iv with small); nothing else moved.
WHERE THE CONVENTIONS COME FROM. The manuals ([R] ivregress, [TS] newey,
[P] _robust), read in this session, not Stata: no session has it, and
stata-press.com (the example data whose printed output could have been
pinned) is not reachable from here. So tests/ref_est.py carries the
manuals' formulas written out in numpy (ivregress(), newey_se()), checks
all eight iv covariances against them, and checks linearmodels and
statsmodels wherever they share the convention (they do for classical,
robust, hac and their small variants; linearmodels' debiased cluster
factor is regress's, not ivregress's). Eleven planted defects, one for
each branch touched: all fail the reference.
THE DO-FILE. tests/stata/est_check.do runs 16 regressions on a committed
60-row data set and writes 101 numbers; est_check.cz prints the same
lines; compare.py diffs them, and ref_est.py does so by itself once
est_check_stata.txt is committed. Two conventions rest on the manual's
wording until then (KNOWN_LIMITATIONS, "Estimation"): the cluster factor
with small, where the 2013 manual is silent and the current one gives
N G / ((N - k)(G - 1)), and hac with small, where both are silent.
SET ASIDE. Making lags required for hac (newey requires it): a default
that Stata lacks cannot disagree with a Stata command, so it stays.
ivregress's n - 2 default lags for hac: not copied; documented.

## 48. minimize and minimize_newton near a minimum — SHIPPED 0.2.2

RULING (owner, 2026-12-16, on the stall found while building est.cz):
"agree, fix it".
MEASURED FIRST. 300 likelihoods (probit, logit, Poisson; 100 to 800
observations, 2 to 5 parameters) from zero: minimize ran out of its 500
iterations on 11, minimize_newton out of its 100 on 5, each with the
gradient within a few times the tolerance. Cause: both accept a step by
Armijo's test on f, and a difference of two values of f near the minimum
is rounding noise of about eps |f|, far above the 1e-4 t g'p the test
asks for; steps were accepted and refused by chance, and a step of
t = 1e-16 that leaves x where it was passes the test by rounding too.
THREE CHANGES, and what each is for.
  1. The search (op_bt). When f(x + t p) is within 16 eps (1 + |f|) of
     f(x), the step is judged by the exact gradient: accepted when the
     slope along p has fallen to 0.9 of what it was (Hager and Zhang's
     approximate Wolfe conditions). The gradient is evaluated only there.
     The 16: with 1 eps, 7 of the 300 still fail; from 4 eps to 1e6 eps
     the counts are identical.
  2. The stop. A search that returns no step, or a step that does not
     move x in any coordinate, ends the iteration. converged is then true
     if the fall the direction promised, |g'p|, is under 16 eps (1 + |f|):
     f is at its minimum as far as it can be evaluated. Otherwise false
     (a jump in f): that case used to run all 500 iterations.
  3. The tolerance. ||g|| <= 1e-8 (1 + ||g(x0)||), not 1e-8 (1 + |f|).
     Found by the reference written for 1 and 2: 1e9 + (x - 3)^2 was
     "converged" at its starting point, because a tolerance scaled by |f|
     moves when a constant is added to f. A gradient does not.
Either 1 alone or 2 and 3 alone ends every stall in the 300 (measured
both ways). Together: 0 not converged, 3491 BFGS iterations where there
were 8835, 1407 Newton iterations for 1880; without 1 the worst Newton
run takes 24 iterations where it takes 6.
THE CHECKS. tests/ref_optim.py (the 300 against statsmodels' Newton at
1e-12, iteration limits set from what was measured, six other functions
with known minima) and tests/126_optim_search.test (11 goldens). Nine
planted defects, one for each branch: each fails one or the other. The
first run of the nine failed two: the old search passed (the reference's
iteration limit was the function's own, not the measured one), and
nothing reached "stuck and flat".
est.cz KEEPS ITS NEWTON FINISH. Without it mle's estimates are right to
6e-7 and with it to 4e-15 (tests/ref_est.py, run both ways).
NOT TOUCHED. minimize_box (projected gradient, absolute tolerance),
minimize_con (augmented Lagrangian or NLopt), fsolve.

## 49. est.cz: a table and names; missing = "drop" — SHIPPED 0.2.3

RULING (owner, 2026-12-16). Asked what to do about "no formulas, and rows
with nan are refused": "what do you suggest?"; to the suggestion below,
"yes, build".
THE TABLE FORM, in place of formulas. ols(t, "y", ["x1", "x2"][, opts])
and iv(t, "y", exog, endog, instruments[, opts]). What a formula buys in
daily use is three things: no column of ones to remember, coefficients
with names, and data taken by name. The table form gives those with no
parser. What it does not give (interactions, factor variables, transforms
inside the call) is one line of Cozy each, before the call.
  - Dispatch is on the kind of the first argument: a Record is a table.
    The matrix forms are unchanged; a stray fourth argument to them is an
    error that prints both signatures.
  - The constant goes LAST and is named "_cons", and iv's coefficients
    are endogenous, exogenous, constant: Stata's order, so that b and V
    line up with e(b) and e(V).
  - opts.cluster and opts.w may be a column's name. A Bool column is a
    0/1 regressor; a column of strings is refused, saying what to make.
MISSING ROWS. opts.missing = "drop", in both forms; the default stays
"refuse". Stata, R and statsmodels (asked) drop silently, and a
regression that quietly ran on fewer rows than it was handed is the
thing this project keeps declining to do (0.1.89's rank test, 0.1.92's
singular test). Asked for, rows with nan in y, X, Z, numeric weights or
numeric cluster labels go; the result carries `used` (their numbers in
the data given) and `dropped`, and resid and fitted are for the rows
used. With cov = "hac" only rows at the two ends may go: an interior gap
makes neighbours of observations that are not, which is why newey
refuses gaps without `force`.
CHECKS. tests/ref_est.py part 4b: 30 data sets with nan scattered in y,
X, Z, the weights and the labels, against statsmodels and the ivregress
formulas on the complete rows. tests/127_est_table.test: 40 goldens.
Seventeen planted defects: each fails one or the other.
NOT DONE. mle has no table form. A string "" as a missing cluster label.
A `dummies` function for categories (parked: trigger is the first
session that makes them by hand twice).

## 50. inf inside a matrix: measured, checked, not ruled — SHIPPED 0.2.4 (the check); OPEN (the rule)

RULING SOUGHT (owner, 2026-12-16): "recommend standard behavior". The
recommendation given that morning was "keep what it does now, which is
the standard: on five cases the built-in kernels give exactly what
LAPACK gives". The reference check then approved ("yes, build") is what
showed the recommendation to rest on too few cases.
MEASURED (720 systems and inverses with inf in A or b, sizes 2 to 10,
nine seeds, against numpy's LAPACK):
  OpenBLAS backend     LAPACK's answer, entry for entry, 720 of 720.
  built-in kernels     LAPACK's answer in 616 to 652; nan in every entry
                       in the other 68 to 104. Never a third thing.
  inf in b only, or a whole row of inf: LAPACK's answer on both.
WHY THEY DIFFER. LAPACK scales a pivot column by the pivot's reciprocal
(1 / inf = 0, so multipliers are 0 and the inf stays where it was); the
built-in kernel's row operations divide, and inf / inf is nan, which the
back substitution carries everywhere. Not verified line by line: this is
the reading of the two codes, and the all-or-nothing pattern fits it.
WHAT "STANDARD" IS. LAPACK does not define the result either: once a nan
arises inside its elimination, the next pivot is whatever the BLAS's
idamax makes of a nan, which differs between BLAS builds. SciPy refuses
inf outright (check_finite); MATLAB and Julia return what their LAPACK
returns.
THE CHECK (tests/ref_singular.py, part 8) holds what is true now: on
OpenBLAS, LAPACK's answer wherever LAPACK's own has no nan in it, and a
count of the rest; on the built-in kernels, LAPACK's answer or nan
throughout, with the share of nan bounded at twice what was measured (a
planted "inf gives nan everywhere" is 314 of 720 and fails).
THE RULE, for the owner. Three candidates:
  (a) nan in every entry of the answer when A holds an inf, on every
      backend: one line, the same as the nan ruling, and the only one
      that is the same on every machine. Loses [2, 0; 0, inf] \ [1; 1] =
      [0.5; 0].
  (b) the built-in kernels rewritten to LAPACK's order of operations: a
      kernel change (rounding of every solve moves in the last digit; the
      benchmark and 0.1.92's references rerun), and still BLAS-dependent
      where a nan arises.
  (c) leave it: documented, measured, checked.
Recommended: (a).

## 51. Singular to working precision, for the sparse solve — SHIPPED 0.2.5

RULING (owner, 2026-12-16): asked what was recommended for the sparse
solver, which refused an exactly zero pivot and nothing else; to "the
same rule as the dense solve, by a condition estimate from the factors",
"yes, build".
THE RULE is entry 45's: the matrix scaled by powers of two, rows then
columns, until each largest entry is in [1/2, 1); refuse when one over
the norm of its inverse is at most SOLVE_LINE (16 eps).
THE MEANS differ. The dense solve settles a suspect with a QR of its
own. Here:
  screen   how much each of the caller's right-hand sides (up to 8) and
           one fixed probe grew in the solve, in the scaled matrix's
           terms: ||cs .* x|| / ||b ./ rs||. The probe costs one more
           pair of triangular solves. Growth within SOLVE_ZONE (1e4) of
           the line makes a suspect.
  suspect  inverse iteration on S'S, from the probe's solution: a
           transposed solve (new: splu_solve_t) and a solve a step, at
           most three steps, stopping when the growth no longer doubles.
           For a matrix with one small singular value it has arrived
           after the first.
  verdict  refuse when the largest growth seen reaches 1 / SOLVE_LINE.
           The column named is the largest entry of the last iterate:
           the column that weighs most in the dependency.
ONE-SIDED BY CONSTRUCTION. Each growth is ||S^-1 x|| / ||x|| for some x:
a lower bound on the 2-norm of the inverse, which is at most the
Frobenius norm the dense rule reads. So what this refuses, the dense
rule refuses. The reverse can fail (the iteration short of the norm, or
the Frobenius norm above the 2-norm by several small singular values),
and the reference counts it: none in seven sets.
NOT COPIED from the dense solve: three probes (one, plus the caller's
columns; a matrix built so that the one probe is blind is refused
through the caller's column in 55 to 59 of 55 to 59), and the naming of
the FIRST dependent column (that wants the QR).
MEASURED COST. tridiagonal, 20000 unknowns: 2.5 ms where it was 1.9
(scales and norms 0.16, the probe and its solve 0.39). A 60 x 60 grid:
12.5 ms where it was 12.0. bench/baseline.json is recorded again.
CHECKS. tests/ref_spsingular.py: every matrix goes to S \ b and to
dense(S) \ b. Five parts: four families singular before rounding; four
regular (rows and columns over 16 orders); the line, sampled 167 times
between a distance of 1e-9 and 1e-17 from singular, 99 of them between
1e-14 and 1e-16; a null direction the probe cannot see; one it sees a
little of, with b in the range, which only the iteration can refuse.
tests/128_sparse_singular.test: 15 goldens.
PLANTED DEFECTS, and what they taught. Ten in the test itself: eight
failed the reference or a golden at once. "The iteration is not run"
failed by one case in 600, so part five was built to need it (56 of 56
refused with it, 1 without). Four in the transposed solve passed
everything, twice: the iteration does not need a correct transpose to
work, only a vector with some share of the null direction, and nearly
any wrong answer has one. A wrong transpose costs sharpness at the line
(49 of 167 decided differently in the worst of the four, none in two of
them), not refusals. So splu_solve_t is checked directly where a
transpose can be: the sanitizer build takes, in every sparse solve of a
matrix that is nowhere near singular, <A^-1 x, w> against <x, A^-T w>,
and aborts on a difference ("cozy trap:"). The sanitizer run of the
goldens did not count an abort as a failure (it looked for the
sanitizers' own words); it does now, for this trap and for KINDTRAP.

## 50, continued. inf inside a matrix: RULED — SHIPPED 0.2.6

RULING (owner, 2026-12-16, to "shall I make an inf in the matrix give
nan in every entry on every backend?"): "yes". Candidate (a) of entry 50.
THE CHANGE is one condition in mldivide: the early return that answered
nan for a nan in A answers it for an inf as well. A \ b, b / A and
inv(A) come through it, real and complex. The three later tests of
has_inf became dead and are gone.
WHAT IT REACHED THAT WAS NOT FORESEEN. A 1 by 1 matrix: [inf] \ [1] was
[0] on every backend and is [nan] (the rule says "matrix", and a 1 by 1
array is one; 1 / inf, two numbers, is 0). And through that, fsolve: on
sqrt(x) + 1 from 4 the iterates reach 0, where the Jacobian is [inf];
the Newton step had been a zero, which the trust region shrank on until
it gave up, and became a nan, on which the loop's tests are all false:
the golden did not end. fsolve now stops, not converged, at a Jacobian
that is not finite. Fourteen other calls that put an inf into a
Jacobian or Hessian (minimize_newton, minimize_box, minimize_con,
ode23s, mle, expm, eigs, pinv) were run: all end.
THE GOLDEN RUNNER had no time limit, so a golden that did not end was a
suite that did not end. Each input now gets 300 seconds
(GOLDEN_TIMEOUT), where there is a timeout command.
NOT RULED, and measured: an inf in b alone. On dense matrices both
backends give LAPACK's answer (112 of 112).
CHECKS. tests/ref_singular.py part 8 rewritten to the ruling: 1344
systems, inverses and right divisions with inf in the matrix (one, two,
a row, a column, every entry, complex, with a nan as well; sizes 1 to
40) are nan in every entry; 112 with inf in b alone are LAPACK's answer.
tests/129_inf.test: 11 goldens. Two planted defects (the rule taken
out; fsolve's stop taken out): each fails through the suite. The first
attempt at the first did not compile (a variable set and no longer
read, which the build refuses), the old binary ran, and everything
"passed": a planting harness stops when its plant does not build.

## 47, continued. Stata's verdict — SHIPPED 0.2.7

THE RUN. The owner ran est_check.do in Stata, 2026-12-17, and pasted the
comparison: 101 numbers, 55 "disagree".
READING IT. 52 of the 55 differ by 1e-8 to 1.6e-7, in every model, plain
regress included: not a convention. The do-file read the CSV with import
delimited and no asdouble, so the columns were float. MEASURED, not
supposed: est_check.cz on the data rounded to float gives all 55 of
Stata's printed numbers to 13 digits (worst 1.0e-12, the probit).
The other three are the standard errors of ivregress with vce(cluster)
and small, off by 0.84%: the ratio is sqrt(60 / 59) to nine digits. Stata
uses (N - 1) / (N - k) G / (G - 1), regress's factor. est.cz had N / (N -
k) G / (G - 1), from [R] ivregress as read at 0.2.1.
WHAT 0.2.1 HAD IN HAND. linearmodels' clustered, debiased errors use
regress's factor. Entry 47 says so, and set the comparison aside because
it disagreed with the manual as read. It was right and the reading was
not. The comparison is now made (40 checks, 6.2e-14).
CONFIRMED. No factor on ivregress's robust, cluster and hac without
small; n / (n - k) on robust and hac with small (hac was the other
convention said to rest on the manual's silence); e'e / n and z; t on G -
1; the first-stage F from r(singleresults); Sargan; newey; hc2, hc3;
probit and vce(robust) with n / (n - 1).
THE CHECK THAT STAYS. The 55 numbers are committed
(tests/stata/est_check_stata_float.txt) and ref_est.py part 5 compares
est.cz on float-rounded data with them at 1e-10. This is Stata's own
output in the suite, without a second run. The do-file reads doubles
now; a file of all 101 is compared when it is there.
NOT DONE. The 46 numbers that agreed are not in the repository (the
comparison printed only disagreements). The version of Stata is not
recorded. Tightening probit's tolerances in the do-file was tried in
this session and taken out: the defaults agreed to 1e-12.
PLANT. 0.2.1's factor back: two goldens fail, and 123 checks of the
reference (the formula, linearmodels, and three of Stata's numbers).

## 52. Operands that wrapped, and a line freed under its function — SHIPPED 0.2.8

ASKED FOR (owner, 2026-12-17, "yes, do that"): the crash on a matrix
literal of about 70,000 rows (KNOWN_LIMITATIONS since 0.2.5).
THE CAUSE. Bisected to 65,536 exactly. An operand that names a constant
is 16 bits; emit_const and the matrix opcode cast the index to uint16_t,
so the 65,537th constant of a chunk was emitted as index 0. A long
literal took a number for its shape constant and died. The cast is the
defect, and it was in four more places:
  a function with more than 65,536 literals read the wrong constant, in
    silence (65,540 terms and then 123456789 returned 5);
  a record literal's field count wrapped: 70,000 fields ran as garbage
    ("condition must be Bool, got Record");
  a chunk's name index and nested-function index could wrap (not
    reached in practice; refused now).
WHAT WAS DONE. Constants and matrix shapes get a 32-bit operand under
two new opcodes (OP_CONST_LONG, OP_MATRIX_LONG), used only past index
65,535, so no existing bytecode changes. Record counts, names and nested
functions are refused with a message at the limit: a literal is data and
can be any length; nobody writes 65,536 names. Jumps were already
checked ("branch too large for the VM") and had no test; they have one,
and the message says what to do.
CONSIDERED. Folding a literal of constants into one prebuilt array at
compile time: faster, and one constant however long the literal, but it
must reproduce build_matrix's promotion rules at compile time, and it
leaves the wrap in place for everything else. Not done.
FOUND BY THE GOLDENS FOR IT. The second golden line of a session failed
with "undefined name" and a name of noise. vm_eval_program cleared
I->line_borrows_src on entry; eval, run and load call it from inside a
line that is still running; so a line that defined a function and then
ran an inner program lost its own "keep my source", the session freed
the line, and the function's names dangled. A use after free in two
lines of typing, since eval exists; harmless by luck until the memory is
reused, which a 400,000-character eval does at once. The outer line's
yes now survives the inner program (vm_depth > 0 marks "inner").
CHECKS. tests/130_long_literal.test: 29 goldens (sizes 65,535, 65,536,
65,537, 70,000, 300,000; rows of several; strings; a long function; the
refusals and the last allowed sizes; the freed line through eval, run,
load and their nesting). Ten planted defects, each failing through the
suite. The disassembler's two new cases were read by hand on a function
with 65,540 literals: not in the suite (its output is 262,167 lines).

## 53. minimize_box and minimize_con, reviewed — SHIPPED 0.2.8

ASKED FOR: "a review of the convergence tests in minimize_box and
minimize_con", which 0.2.2 had left "as they were".
METHOD. Problems with exact answers, at four scalings of f (as written,
plus 1e9, times 1e6, times 1e-6), on both backends, before any reading
of the code was trusted.
WHAT THE MEASUREMENT SAID (released 0.2.7, default seed).
  minimize_box   100 quadratics in 2 to 6 variables, condition numbers
                 to 1000: converged on 20; the rest up to 0.08 from the
                 minimum after 2000 iterations. 60 bounded likelihoods:
                 converged on 11. Never "converged" and wrong: it said
                 it had failed, and it had.
  minimize_con   augmented Lagrangian: right on f, f + 1e9 and 1e6 f
                 (270 of 270); on 1e-6 f, 66 of 90 further than 1e-4
                 from the minimum, most of them "converged". 15 of 40
                 minimum-variance portfolios on daily returns
                 "converged" up to 0.026 off.
                 SLSQP (NLopt build): 41 of 60 with inequalities wrong
                 on 1e6 f.
So the tests were not the whole of it. In minimize_box the search itself
could not move: its Armijo test asked for a fall of 1e-4 t g'g, counting
the components a bound blocks, and its step was at most 1 whatever f's
scale.
WHAT WAS DONE.
  minimize_box   rewritten as a projected quasi-Newton method (Bertsekas'
                 two-metric projection with a BFGS inverse kept on the
                 free variables): variables within reach of a bound the
                 gradient pushes against move by a scaled gradient step
                 onto it; the others take the BFGS step; the step is
                 searched along its projection, with the fall measured
                 as g'(x(t) - x); 0.2.2's acceptance by the gradient
                 when f cannot show a fall; the "no step, f flat" exit.
                 Converged on the gradient without its blocked
                 components, in the gradient's units.
  tolerance      1e-8 of the gradient's norm at x0, for minimize,
                 minimize_newton and minimize_box. 0.2.2 had 1e-8 (1 +
                 that norm), which is MATLAB's fminunc rule; the 1 is an
                 absolute floor, and a function scaled by 1e-6 met it
                 3.5e-3 from its minimum. Without it a start at rounding
                 ends on the flat exit: measured, converged, 9
                 iterations, 3e-9 of drift.
  BFGS update    skipped when s'y <= 1e-10 |s| |y|, not when <= 1e-12
                 flat.
  minimize_con   the penalty starts at 100 times |grad f(x0)|; every
                 inner search has the one tolerance 1e-8 |grad f(x0)|,
                 not 1e-8 of its own starting gradient (which the
                 penalty inflates: with the first change alone, an
                 inequality problem whose answer is the free minimum
                 was left 8e-5 away). SLSQP is given f over the same
                 scale.
  not finite     a gradient that is not finite at x0: not converged, no
                 search, in all four (all four had said converged).
TRIED AND TAKEN OUT.
  Complementarity in the augmented Lagrangian's test (max(g, -mu/rho)):
  written on a guess about the 8e-5 case, moved no number on twelve
  seeds, removed. The cause was the inner tolerance, found by looking at
  the case.
  Giving SLSQP f minus f(x0): no better on f + 1e9, removed.
LEFT. SLSQP on f + 1e9 (KNOWN_LIMITATIONS). The noise allowance 16 eps
(1 + |f|) in the line searches still has a 1 in it: on 1e-6 f the
augmented Lagrangian takes about three times the iterations (389
against 138), with the same answers. The constraints' units are the
user's.
THE REFERENCE. scipy's SLSQP on a rescaled copy was the first reference
for the portfolios and put 16 of 40 "wrong" after the fix. It was the
reference: off by 0.23 itself. The exact answer of a small quadratic
program is found by trying every active set, and that is what
ref_optim.py part 4 uses.
CHECKS. tests/ref_optim.py parts 3 and 4, twelve seeds, both backends;
tests/131_optim_scale.test, 24 goldens. 21 planted defects, each
failing through the suite; two passed first (the gradient acceptance in
minimize_box, visible on other seeds only, until the bar on the
remaining gradient was set from measurement at 3e-8; Newton's
tolerance, until it was given a function that is not a quadratic).

## 54. The Bool rule — SHIPPED 0.2.9 (closes what entry 39 put to the owner)

THE QUESTION, from entry 39: "either everything that is not a reduction
refuses a Bool and float() is the only door, or Bool counts everywhere a
number is read." Put again on 2026-12-17 with a recommendation (strict);
the owner: "yes, open a pull request".
THE RULE.
  counted          sum, mean, cumsum (and their dim and "omit" forms).
  a mask as a mask whatever returns masks or positions: any, all, find,
                   nnz, sort, order, argmax, argmin, pick, indexing, and
                   min and max of a mask by itself.
  refused          everything else that wants numbers, with
                   "NAME: expected numbers, got Bool (float(x) makes
                   numbers of a mask)".
WHY STRICT. The operators, the matrix literal, assignment and comparison
with a number already keep Bools and numbers apart, by decisions
(entries 35 and 39). "Counts everywhere" would have overturned the four.
Strict only withdraws what was accepted by accident since 0.1.72's
floor (a Bool read as a number is 1 or 0, never bytes).
THE LIST WAS NOT THE LIST. KNOWN_LIMITATIONS named a dozen functions
that took a Bool as a number. A census written before any change
(tests/bool_census.py: every builtin and 28 operator forms, a mask in
each argument position; a call "reads the mask as numbers" when it
answers, the answer is not Bool or String, float(mask) gets the same
answer and another mask gets a different one) found thirty-one builtins
and four operators. The recommendation to the owner had been made from the
dozen.
WHAT THE RECOMMENDATION GOT WRONG. It said min and max would refuse.
max(mask) returns true, a Bool: it reads nothing as a number, and
min(eig(W).values > 0) in the rmt goldens is "all positive" written that
way. They stay for a mask by itself; against numbers they refuse, and
along a dimension, where they did answer in numbers, they point to
any(m, dim) and all(m, dim). Told to the owner with the count, before
the release checks.
THE COUNT, promised before the change. With the rule in force and the
whole suite run: no package, no book example and no manual example fed
a mask to anything that refuses now; one manual transcript changed in
its error text; 18 goldens did, all written at 0.1.72 to pin "1 or 0",
and one std(x > 3).
HOW. One list of names (NO_MASK in eval.c) checked where every builtin
is called; the operators refuse in matmul, mldivide and mpow. One
mechanism in place of thirty edits, and a list a census can read. The
census is in make test: it fails when anything outside the three reads
a mask as numbers, when one of the three stops, and when the list names
something that is not a builtin or does not refuse.
ALSO. sum(x > 1) and cumsum(x > 1) refused a lone Bool (x one number),
where mean counted it: a mask of one counts now. The two operator
refusals that existed name float as well.
FOUND, NOT CHANGED. Two Bools cannot be compared with == or !=, and
there is no xor. Not part of the ruling; in KNOWN_LIMITATIONS.
THE CENSUS'S LIMIT. It tries one to three arguments from a fixed set of
vectors and matrices. A builtin that reads a mask as numbers only for
some other shape is not seen.
RULED THE SAME DAY, no code: `[inf] \ [1]` stays [nan] (entry 50); and
econometrics stops at est.cz until asked for (CHARTER).
CHECKS. 16 planted defects (the gate, a name off the list, a lone Bool,
the three operators, min and max in both forms, the two hints, sum and
cumsum of one, mean put on the list, a name that is no builtin): each
fails the goldens or the census.

## 54, continued. Two Bools compare — SHIPPED 0.2.10

FOUND at 0.2.9 and left, as outside the ruling: `true == false` was
refused ("comparison on non-numbers (Bool, Bool)"). scalar_cmp knew
dates, strings and numbers, and a Bool is none of them. Put to the
owner; 2026-12-18: "yes i do, make this work".
DONE. In scalar_cmp, two Bools answer == and != ; every array form goes
through it (two masks, a Bool against a mask, matrices), so there is
one place. The answer is a Bool or a mask.
NOT DONE, on purpose. An order under `<`. sort, min and max do order
Bools (false first), so the two disagree; the ruling was for == and !=,
and `a < b` between masks has no use that `!a & b` does not say better.
The refusal names what there is. No `xor`: `!=` is it.
ALSO. 0.2.9's hint "float(x) makes numbers of a mask" was printed for a
Bool against a String too. It is printed where the other side is a
number (comparison), or a number or a Bool (arithmetic).
CHECKS. tests/133_bool_equal.test, 25 goldens; six planted defects.

## 55. The REPL in a window: cozy --cute — PROTOTYPE SHIPPED 0.2.11

THE OWNER, 2026-12-18: "one addition that would be very nice is a cozy
GUI version. we already did a tea-qt in another project [...] cozy-qt,
invoked with cozy --cute would be great in addition to cozy --workbench
which we already have. what say you?" Answered with two shapes; then:
"yes, build a prototype of shape B on a branch and open a pull request.
we will add the editor later".
AN OVERRIDE, recorded as one. Entry 9 left the data viewer, the editor
and the debugger out of the workbench, "each waits on its own friction".
No friction transcript was brought for the window: the owner asked for
it, having one for tea. The data viewer ships here on that ruling.
WHAT ENTRY 9 HAD ALREADY LEARNED. The workbench evaluated in process
until 0.1.52 and that was removed as "a second REPL by another name".
tea-qt (gui/tea_qt.cpp in the tea repository, 1,367 lines, read before
answering) owns its prompt and hands lines to tea's core: right for a
command language, and for Cozy the same mistake again, since repl.c is
where continuation, the prompt's commands, the tutor, the demo's Enter
and input()/pause() live.
THE TWO SHAPES. A: the REPL in a child on a pseudo-terminal, as the
workbench does; parity free, but Qt has no terminal widget and the data
pane would get copies over a side channel. B: the REPL in the window's
process, the window supplying lines; panes read memory. Chosen: B.
WHAT WAS SAID AND WAS NOT SO. The proposal said repl_run would be "split
into read a line and handle a line". No split was needed: the REPL
already read through the five functions of lineedit.h, and the host is
a sixth door there (LeHost). repl.c changed in two places (no SIGINT
handler under a host; marks around a diagnostic). It also said Break
would be "the polled flag the browser build uses": it is a flag of its
own, looked at on every pass and every call and not every 16384th, and
at two places the browser's is not (between a map's calls, in pmap's
wait). And "pmap would fork from a process with Qt's threads in it,
which I have not tested": tested on Linux, in the suite; macOS is CI's
to say.
THE DESIGN.
- One C++ file (gui/cozy_qt.cpp), the shell of tea-qt, and a bridge in C
  (gui/cozy_gui.c, cozy_gui.h) because value.h is C23 and C++ cannot
  read it. The window includes no header of the interpreter's.
- Three threads. The REPL's owns the interpreter. One reads a pipe that
  stdout and stderr are both pointed at (one pipe, so their order is
  the order written; stdout line-buffered, as at a terminal). The
  window's draws.
- What the REPL wants to tell the window in order, it tells down that
  pipe: ETX "a line is wanted", EOT "the session is over", SOH and STX
  around a diagnostic. A prompt is therefore drawn after everything
  printed before it by construction. (tea-qt sends a sentinel down two
  pipes and waits for both and for a signal.)
- One lock, Bridge::idle: the REPL's thread holds it except while it
  waits for a line. The window reads the interpreter (workspace, cells,
  names for Tab) only after trying that lock and getting it. CONSIDERED
  and left: keeping a reference to the array on view so that cells could
  be read during a computation (values are copied on write, so a shared
  one is never written). It would rest on every in-place path in eval.c
  checking the count, which no test establishes; a "freeze" build that
  checksums every shared array across the goldens would. TRIGGER: the
  owner wanting to browse data while something long runs.
- Break is cozy_break (eval.h), an atomic the VM reads at a loop's
  back-edge, at the start of a run made inside another, and between two
  calls of a vm_call_each; pmap's wait reads it too. A Break that
  nothing saw is withdrawn when the REPL takes its next line, and one
  pressed between Enter and that moment is raised then: both under the
  lock the line is handed over under.
- exit() cannot run the program's destructors from the REPL's thread
  while the window draws (measured: with the hook taken out, quit(3)
  ends in a segmentation fault): a hook tells the window, which leaves
  by _Exit.
- The plots pane is told of each SVG by a hook in svg_announce (the
  browser's EM_ASM hook, native). The window sets COZY_PLOT_TERM=svg
  unless it is set.
MEASURED. The break check on every back-edge: a 20-million-pass scalar
loop takes 1.10 to 1.13 s with it and 1.11 to 1.13 s without (four
rounds each, same machine); make bench: 0 slower, 0 faster.
FOUND while building (PLAYBOOK has each as a trap):
- An interrupt raised at the start of a statement jumped to a handler
  that had returned. Old (the browser's check stood there since 0.1.51),
  and found by a planted defect that was meant to test something else.
- The end of the session reached the window before the session's last
  line: it came by a signal, the line by the pipe.
- A program the session started held the window's real stderr open: the
  test that closes the window during `system("sleep 20")` measured 20
  seconds for an exit that took 3. (0.1.83's trap, again.)
- Qt's own remarks ("This plugin does not support...") were printed in
  the console, because the console is where stderr goes.
- The thread sanitizer cannot follow Qt's locks: the bridge uses the
  standard library's, and reports are judged by where the access was
  made.
- FOUND BY CI, on the pull request's first run: the macOS job crashed
  closing the window during a loop. The REPL's thread let the lock go
  when the REPL returned, and the window, drawing the last prompt asked
  for, read a workspace that had been freed. Linux did the same read
  and passed. The lock is now kept for good once the session ends, and
  make test-gui-tsan closes the window during a loop five times (the
  old code: heap-use-after-free in each).
- FOUND BY CI, on its second run: with the lock kept, that same close
  took 1.8 s on one macOS build and over 3 on the other. The window
  waited for the lock at each prompt, "250 ms" that were 250 sleeps of
  a millisecond each and longer than that on macOS, for a lock that
  would now never come free. The window no longer waits for the lock
  anywhere: the REPL lets it go BEFORE it says it wants a line, so a
  window that has heard so finds it free, and one that does not find it
  free has nothing to read.
THE TEST (tests/run_gui.py, offscreen). The window's driver types a file
at its prompts; lines that start with #! are checks made while the REPL
waits. tests/gui/parity.txt goes to the terminal too (output on a
pseudo-terminal, input by pipe), and the two streams must be equal from
the first prompt to the end. tests/gui/panes.txt holds what only the
window has. The script counts the checks written and the window counts
the checks made; the two must agree.
NOT DONE. The editor pane (ruled: later). A documentation pane (manual
prints into the console). Colour in the console. Live reading during a
computation (above). A terminal's Ctrl-C (a signal aimed at one thread
that jumps out of malloc would leave the allocator locked for the
others). Killing what `!cmd` started. A desktop entry and an icon
installed. Windows; the browser.
CHECKS. The suite on both backends with the window's test in it (4116
goldens; 120 checks in the window; the stream compared over 40 prompts
and 2535 characters); references 22 of 22 on both; the sanitizer suite on
both; the WebAssembly suite, 4103 of 4103. make test-gui-tsan: some
forty reports a run, all inside Qt, none of an access made by this
repository's code; with the lock taken out of the grid's cell read,
five of them are (the first three on the session pointer and the two
format settings; an earlier probe by hand caught a reference count).
PLANTS. 45 defects, each compiled and failing through bash
tests/run_gui.sh. Of the first forty, seven passed. Five were holes in
the test: a record with columns of unequal length was never viewed; no
name of a loaded package was looked for in the workspace; "not red"
and "shows 1234" were satisfied by the typed line; the map under Break
was interrupted before it began (its range took longer to build than
the Break took to arrive); and the driver ended a session the window
was supposed to end. Two were code: the grid's scroll position was
restored where Qt keeps it, and the list was laid out by force where
it lays itself out; both deleted. One plant was dropped as untestable
as written (the end of the session heard before its last output: the
two arrive in one read or in two as the scheduler likes); the pump was
given one place where every mark waits for what was printed before it,
and the plant on that place fails every time (four runs).
MACOS, from CI (clang, Qt 6.12, Accelerate): it builds with warnings as
errors; the session compared with the terminal and the panes' checks
pass, pmap from the window's process and Break included.
NOT VERIFIED HERE. macOS on a screen (CI runs the test offscreen);
how the window looks and feels on a real screen (seen here only as
offscreen pictures); WSL.


## 56. The Docs pane: the books, help and a pager — SHIPPED 0.2.12

THE OWNER, 2026-12-18, after running the window of entry 55: "we need the
following (1) a window for documentation and help files (2) a
window/facility to load/un load packages like packeur [...] (3) a cozy
theme, with cozy colors, fonts etc [...] (4) a full cozy graphical splash
screen like on the cover of the manual (5) a full pager for manual etc.
(6) a built in editor with reprogrammable key bindings and a few preset
themes like notepad++ and micro emacs".
TWO RULINGS, asked for before building. The splash: "Manual's cover",
the wordmark on cream with the tagline and the version, and not the
painted cover of the book. The editor's presets: "Key maps only", with
colours following the window's theme.
THE ORDER. One release each. (1) and (5) are one piece and come first,
because a pane that shows a book is a pager and a pager that shows a
book is the documentation pane. Then (2); then (3) with (4), which share
the palette and the typefaces; then (6), the largest. This entry is the
first.
THE DESIGN.
- One pane, three things: the seven documents `manual` reads, what help
  or lookfor says of a name, and what `more on` catches.
- THE REPL TELLS THE WINDOW DOWN THE OUTPUT STREAM, as it tells it that
  it wants a line (entry 55): ENQ, a line saying what follows, the text,
  ACK. `manual NAME` sends "doc NAME" and nothing else. A paged entry
  sends "page" and its output. So a page comes after what was printed
  before it and before the next prompt by construction, and the reader
  of the stream has one place that flushes before any mark.
  CONSIDERED: a callback and a queued signal, as plots have. A plot may
  arrive at any time before the prompt; a page that fits is printed in
  the console, and there its place among the other lines is the point.
- ONE LOOKUP. repl.c had the list of documents and the four places a
  file is looked for inside the `manual` command. They are now two
  functions (repl_doc_at, repl_doc_open) that the command, the window's
  menu and the pane all use, so that the pane cannot show a file the
  command would not find, COZY_MANUAL included. The REPL sends the name,
  not the text: the window reads the file by the same function.
- WHO DECIDES WHETHER IT FITS. At a terminal the REPL does, by the
  terminal's rows. Under a host it hands every paged entry over and the
  window decides by the lines its console shows: fewer, and it is printed
  there; otherwise it is the pane's.
- THE PANE DOES NOT HOLD THE SESSION. At a terminal `manual` and a paged
  entry block the REPL until q. Here the prompt is back at once and the
  pane has the keyboard until q. CONSIDERED: blocking the REPL until q,
  which would be the terminal's behaviour exactly. A window can show the
  book and the prompt at once, which is why one opens a window; and a
  session blocked behind a pane the user has closed is a hung program.
- RENDERED BY Qt'S MARKDOWN READER (QTextDocument::setMarkdown).
  Measured before deciding: 100 ms for the manual (126 KB), 68 ms for the
  changelog (286 KB), laid out whole. CONSIDERED: the terminal's own
  rendering (md_render) in a monospace view, for sameness; a window can
  set a table as a table. CONSIDERED: the web page's HTML in a browser
  widget; QtWebEngine is a dependency larger than Cozy.
- HELP IS ASKED OF THE SESSION, on the window's thread, under the lock
  that says the REPL is waiting (entry 55), through one new function in
  eval.c that calls help or lookfor with the output stream pointed at a
  buffer. Nothing is evaluating then, so a raise would have nowhere to
  land: the function sets a landing of its own and restores what it
  found. Asked while the REPL runs, the question waits for the prompt.
- THE KEYS ARE LESS'S, because reading here and reading at a terminal
  should be one habit. What is not less is in KNOWN_LIMITATIONS: find is
  plain text, `N g` in a rendered book is a paragraph, and the pane does
  not block.
- THE CONTENTS DROP FROM A BUTTON. First built as a list beside the text.
  The pane is a dock 400 to 560 pixels wide, and the text needs all of
  it. The first time the pane is asked for, it is widened to 560 if it is
  narrower; after that its width is the user's.
WHAT WAS FOUND WHILE BUILDING.
- Help asked before anything had been evaluated saw no names: the
  interpreter learned of the session's names at the first evaluation.
  Set at the start of the REPL now (PLAYBOOK, "the question asked before
  anything had been said").
- A dock behind another tab is not sent a show event when its tab is
  clicked. The pane's first page was to be loaded on that event, and a
  test that clicked the tab found an empty pane. It listens to the
  dock's own signal.
- The page of keys said "Ctrl with f, b, d, u, n, p, e, y, v does what
  the letter does". n and p are other keys without Ctrl. Found while
  writing the manual's table from the code.
- After the pull request was open, on the picture taken for it: the
  match the status line named was not at the top of the view. The pane
  had widened itself (it does, the first time it is asked for) after the
  place was set, the lines broke anew, and the same number of pixels down
  was another paragraph. A reader keeps its place by the text and not by
  the pixel: on a change of width the line at the top is put back. No
  check had looked at the top line after a find in a rendered book, or
  changed a width at all.
- The macOS job then failed one check of 131: the heading "The window:
  cozy --cute", asked for from the contents, was just above the view.
  WHAT WAS DONE WRONG FIRST: a cause was reasoned out and written down
  as found (the place was taken from the cursor's rectangle, which is as
  tall as the font under the cursor and sits lower where a taller font
  shares the line; this heading has code in it), the place was taken
  from the layout's line instead, and the job failed the same check.
  The reasoning fitted every fact in hand and was wrong.
  WHAT WAS DONE THEN: a probe, appended to that check's failure message,
  sent to the one machine that fails. It said: the heading's block has a
  place and no lines ("box y 19701 h 0 ... 0 lines"), and so have 168 of
  the document's 1800 blocks. Two candidate cures went up together and
  the job passed; then each went up alone on a branch of its own:
  laying the document out afresh when the block asked for has no lines
  passes, setting the page's font on the widget rather than on the
  document fails as before. The first is kept, the second removed.
  WHAT IS NOT KNOWN: why Qt 6.12 on macOS leaves those blocks without
  lines after the whole document has been asked for its size, and Qt 6.4
  on Linux does not. The cure is measured, the cause is not. Taking the
  place from the layout's line (the first, mistaken mend) stays, because
  the relayout is written on it; whether it matters by itself on macOS
  was not measured. The relayout has no planted defect: no test on this
  machine can make a block without lines.
PLANTED DEFECTS: 57, each through `bash tests/run_gui.sh`. First run: 41
caught, 7 did not compile as written, 9 passed. Of the nine: five were
tests that could not fail (PLAYBOOK, "the tally kept beside the thing",
and law 2 of the trap before it) and were rewritten; one was a second
copy of a tested line, and the two were made one; three were places the
script never went (a search begun in the middle of a page, output
arriving while the Output page is on show, a heading of the fourth
level). Run again in full after the changes: 57 of 57 caught. A 58th
came with the fix for the width and was run with three of the others
after it: 4 of 4.
NOT BUILT, and on what trigger.
- Find by regular expression. TRIGGER: the owner typing one.
- A way back after following a link. TRIGGER: the owner following one
  and wanting the place he left.
- Search across all the books from the pane: `lookfor` words does it by
  section today, and prints titles, not places. TRIGGER: its results
  being wanted as links.
- Escapes inside a paged entry are not interpreted or removed (the
  console's reader removes them). Nothing the interpreter prints through
  its own stream has any. TRIGGER: something that does.

## 57. The Packages pane — SHIPPED 0.2.13

THE OWNER, 2026-12-18 (entry 56 has the whole list): "(2) a
window/facility to load/un load packages like packeur (which does not
work in the GUI".
WHAT PACKEUR IS. A menu drawn on a terminal in raw mode: the *.cz files
of the packages directory, a box for each that is loaded, space to
toggle, Enter to apply the lot. In the window there is no terminal; it
read no keys and said "cancelled".
THE DESIGN.
- A pane with the same list, read from the session at every prompt under
  the lock of entry 55: name, whether loaded, how many of its names are
  in the workspace, what it is.
- THE PANE DOES NOT LOAD. A box ticked types load("name") at the prompt
  and a box cleared types clear("label"); the REPL does it, the console
  shows it, the history keeps it, and the next prompt's reading of the
  list says whether it happened. Entry 55's rule (the window evaluates
  nothing) is kept, and the user sees the command he could have typed.
  CONSIDERED: calling load from the window's thread while the REPL waits,
  as help is called (entry 56). Help reads; load runs a file, which can
  print, raise, ask a question or run for a minute, all of which have a
  home in the REPL and none in a pane.
- UNLOADING IS BY LABEL, not by name. clear("dist") clears a variable
  called dist if there is one, and a package's own name is often one of
  its exports (scatter). The label (packages/dist.cz) names the file.
- ONE CHANGE AT A TIME, at once. packeur collects toggles and applies
  them on Enter because a terminal menu has to end. A pane does not.
- WHAT IT IS, in a line: the heading of the package's section of the
  Packages book, which was written for a reader ("probability
  distributions and MCMC"). First built from each file's first comment,
  which is written for whoever opens the file ("GENERATED from BOOK.md by
  tools/gen_demo.py. Do not edit"). The comment is still what a package
  of the user's own gets.
- packeur() under a host calls a hook, and the window brings the pane
  forward.
WHAT WAS FOUND. packeur at an installed cozy drew loaded packages
unticked (PLAYBOOK, "the label that was right where it was written").
Fixed for the terminal and the window by the one function both now use.
NOT BUILT.
- Reloading a package after editing its file (load again does it; no
  button). TRIGGER: the editor, entry to come, where it belongs.
- A package's names as a tree under it. "Its names" asks help, which
  lists them with a line each.
- Packages from $COZY_PATH or a folder of the user's choosing in the
  list. TRIGGER: the owner keeping packages outside packages/.
PLANTED DEFECTS: 35, each through `bash tests/run_gui.sh`. First run: 29
caught, 4 did not compile as written, 2 passed. The two: a filter of two
words was content with either (the test's two words both matched the one
package it expected), and the Load button loaded a loaded package (no
test pressed it on one). Each got a check; the four were rewritten; all
35 were then run on the final code: 35 caught.

## 58. The window's look: two themes from the logo, and the cover — SHIPPED 0.2.14

ASKED (2026-12-18, items 3 and 4 of six): "a cozy theme, with cozy
colors, fonts etc in the stule of the logo" and "a full cozy graphical
splash screen like on the cover of the manual". RULED the same day: the
splash is the Manual's cover (the wordmark on cream, the tagline, the
version), drawn from brand/ and not a new painting.
DECISIONS.
- THE LOGO HAS FIVE COLOURS AND TWO FACES, and a theme is those and
  nothing invented beside them: indigo #2b2a4a, cream #f3e6d3, ember
  #f4a63a, burnt orange #d9552a, terracotta #9b4f36; Caprasimo for the
  word, Poppins for the line under it. The grounds the text stands on
  are the cream lightened (so that the cream itself can be the panes'
  frame) and the indigo.
- TWO THEMES, not one: the logo has a cream version and an indigo
  version (brand/cozy-logo.svg, cozy-logo-dark.svg), and people who work
  on a dark screen should not have to give up the palette.
- WHERE THE FACES GO. Caprasimo is a display face: at 12 points it reads
  in a pane's title and in a heading, and nowhere smaller, so that is
  where it is and the window's words are Poppins. Numbers stay in the
  fixed-width face the user chose: a theme that changed it would move
  every column on the screen.
- A PALETTE, A STYLE SHEET AND AN APPLICATION FONT over Fusion, and no
  widget painted by hand. CONSIDERED: a QStyle subclass (every control
  ours to draw, and ours to keep working on three platforms); a sheet
  for everything (a sheet on a QTextEdit fights the colours the console
  sets for errors and the prompt). The sheet is for what a palette
  cannot say: the titles' face, the rule under them, rounded corners.
- THE DEFAULT IS COZY ONLY FOR A WINDOW NOBODY HAS SET UP. A theme
  already saved, System included, is the user's and stays.
- THE COVER IS PAINTED BY THE PROGRAM from the logo's picture and the
  version it was built with, so that it cannot show last release's
  number. One function paints it, for the splash screen and for About:
  two pictures would drift. Where the logo's file is not found the word
  is set in type.
- IT STAYS A SECOND AND A HALF AT LEAST. The session is at its prompt
  sooner than that, and a picture shown for a blink is a flash. It never
  holds the session back: the REPL starts under it, and a click sends
  the cover away.
- A TEST SHOWS THE COVER ONLY WHEN IT ASKS TO (--splash), and
  --no-splash wins over everything, for scripts and for whoever dislikes
  it more than the menu lets them say.
WHAT WAS FOUND. Errors printed before a theme change kept the old red
(since 0.2.11, between Light and Dark).
The lists' column headings were cut after a change of theme (seen on
the first picture taken, by eye; no check had measured a heading). The
first mend was a least width of 64 pixels, which a planted defect showed
to be the wrong one: the columns are fitted when the list changes, and
were not when the theme does. That is what is mended now, and the least
width is gone. The check written for it (no list wider than its room
while its columns would fit) then failed on something older: a stretched
last column keeps the 100 pixels it had before it was stretched, and
with a long name in the first column the list grew a scroll bar to show
a few pixels. Since 0.2.11; mended in the same function.
FOUND BY CI, on the pull request's first run. The macOS job runs the
suite twice (two backends) and failed the second time: a window "nobody
had set up" came up in the System theme with the cover unticked, which
is what the first run's last session had saved. The tests' scratch HOME
does not move a Mac's preferences (PLAYBOOK, "the scratch home that was
not the home"), so since 0.2.11 `make test` on a Mac had been reading
and writing the real settings of whoever ran it. The place is now named:
COZY_QT_CONFIG, which the window obeys and the tests set, and the test
looks for the file there. The explanation was checked against what the
job printed before it was written down (first run passes, second fails,
on exactly the two values the first leaves); the mend is CI's to
confirm.
NOT BUILT.
- A file of colours to edit, or a theme editor. TRIGGER: the owner
  wanting a colour changed that is not the logo's.
- Themed plots (gnuplot's own colours on white). TRIGGER: the owner
  finding a white plot in the dusk window too bright; it is a gnuplot
  preamble, not a window matter.
- A cover that scales with the screen, an animation, a progress line.
- Syntax colour in the console. TRIGGER: the editor (entry 59) brings a
  highlighter; the console could borrow it.
PLANTED DEFECTS: 45, each through `bash tests/run_gui.sh`. First run of 44:
41 caught, 2 did not compile as written, 1 passed: with one of the three
font files gone the themes still claimed the logo's faces, and no test
had removed a file. Two plants took out the least width that was the
first mend of the cut headings, and what they printed ("Name has 39 px
and needs 51", on the line after the theme changed) showed where the
defect was; they became two plants about fitting the columns when the
theme changes, with a third for the last column's width. Those three,
the two rewritten and the one that had passed were run on the final
code: 6 of 6 caught. The other 39 were not run again. A 46th (COZY_QT_CONFIG
not heard) came with the mend above: caught.

## 59. The window's editor — SHIPPED 0.2.15

ASKED (2026-12-18, the last of six): "a built in editor with
reprogrammable key bindings and a few preset themes like notepad++ and
micro emacs". RULED the same day: "themes" there means sets of keys.
Two maps, Notepad++ and MicroEMACS; colours follow the window's theme;
every binding can be changed, and the changes are a plain text file.
DECISIONS.
- THE EDITOR RUNS NOTHING. Run types run("file") at the prompt, and Run
  the lines hands lines to the console as a paste does. One thing
  evaluates in this program, the REPL's thread, at its prompt (entry
  55); a second way in would need the Break, the pager, input() and the
  history all over again. CONSIDERED: evaluating a buffer in place, as
  the browser workbench does; it has one thread and no prompt to share.
- COMMANDS HAVE NAMES, KEYS POINT AT NAMES. 52 commands in one table;
  a map is sequence -> name. The dialog, the menu, the file, the manual's
  table and the two presets are all read from that table, so a command
  cannot exist in one of them and not in another. `cozy-qt --keys`
  prints the manual's table and the suite compares.
- A SEQUENCE IS ONE KEY OR TWO. MicroEMACS needs Ctrl+X as a prefix;
  nothing needs three. A key that is a prefix cannot also be a command:
  binding one takes the other's away, and the dialog says which.
- A KEY THAT TYPES IS NEVER LOOKED UP. A printable key with no Ctrl, Alt
  or Meta inserts itself, first: otherwise a binding on "K" would eat
  the letter. So such a key is refused as a binding unless a prefix
  comes before it, by the dialog and by the file's reader, with the
  reason.
- THE KEYS FILE HOLDS DIFFERENCES: the map's name, then a line for each
  command whose keys are not the map's. A file of all 52 would freeze
  today's presets into every user's home; a later release that gives a
  new command a key in the preset would never reach them.
- WHAT A MAP DOES NOT NAME IS QT'S. Arrows, Shift to select, Ctrl+Left:
  the Notepad++ map binds 31 commands and leaves the rest to the widget,
  which already does what a Windows editor does.
- THE COLOURS ARE THE LEXER'S RULES, WRITTEN AGAIN. The first version
  took # and % to the end of the line and "..." as strings, and was
  wrong about four things the lexer does: %{ ... %} over lines, '...'
  strings, ' as the transpose after a value, and ... continuing a line.
  Found by reading lexer.c against it before any test was written.
  CONSIDERED: calling the lexer itself for each line. It keeps no state
  between lines that could be handed back, and reports an unterminated
  string as an error where an editor must colour half a line.
- THE RESERVED WORDS COME FROM THE LEXER'S TABLE (lexer_keyword_at), the
  builtins from the completion list the console already uses. Neither
  is written a second time.
- ENTER'S INDENT IS A RULE OF THREE LINES, not a parser: the line's own
  indent, one step more after do, then, else, -> or an open bracket at
  its end (comments and strings set aside), and a line that becomes end,
  else or elseif gives a step back. A word that grows on (endpoint)
  takes the step again.
- PRESETS ARE KEYS ONLY (the ruling). The editor's colours are computed
  from the window's palette, so every theme has them, the two Cozy ones
  included.
- THE KEYS FILE LIVES BESIDE THE WINDOW'S SETTINGS, wherever those are:
  the platform's place, or the directory COZY_QT_CONFIG names (entry
  58: on a Mac the platform's place is not under HOME, and a test must
  not write there).
- `edit` IS A WORD OF THE WINDOW'S PROMPT ONLY. At a terminal the line
  is evaluated as it always was: a script that has a variable called
  edit must not change meaning because a window exists somewhere.
WHAT WAS FOUND.
- `edit` with no file made a new empty buffer each time it was typed.
  It brings the editor forward as it stands.
- Run the lines moved the cursor on even when the session was busy and
  nothing had been run.
- The buffer that was in front was not the one in front after a
  restart: opening the saved files wrote the list back, one file at a
  time, over the entry being read.
- Alt+D killed the space before a word and left the word.
- The status line did not say "mark set" until the cursor moved.
- A line of the keys file that could not be used was said in the status
  line and gone at the first cursor movement. It stays until the keys
  are set again, and the dialog lists every such line.
- quit() at the prompt, or the end of input, ended the program with
  whatever the buffers held unsaved. The session's end asks about each
  buffer with changes, as closing the window does; there is no staying
  then, only saving or not.
- The scratch file a nameless buffer is run from was to be removed by a
  destructor, and the program leaves by _Exit, which runs none. It is
  removed on each of the ways out, and the test looks in the temporary
  directory afterwards.
- A name that begins with a closing word (endpoint, typed in a loop's
  body) was stepped out as `end` is, at its third letter. The step is
  given back when the word grows on.
- Windows line ends are read and written back as Unix ones. Not mended:
  listed in KNOWN_LIMITATIONS.
WHAT THE PLANTED DEFECTS FOUND, beyond weak tests. Two pieces of code
that nothing needed, both removed: a flag that kept the list of open
files from being written while it was being read (what is read is read
before the loop), and a filter that kept reserved words out of the set
of builtins (the colourer asks about reserved words first). And one
test that did not test: the script "typed" into the Find box by setting
its text and then calling the search itself, so the search could be
disconnected from the box and nothing failed. The script types key by
key now.
NOT BUILT.
- Completion in the editor (the console has it). TRIGGER: the owner
  missing it.
- Regular expressions in Find. TRIGGER: the same in the Docs pane
  (entry 56); one decision for both.
- A third map (vi). TRIGGER: someone asking; a modal map needs a mode in
  the dispatcher, which a table of sequences does not give.
- Noticing a file changed on disk. TRIGGER: the first lost edit.
- Evaluating in place, a debugger, breakpoints.
PLANTED DEFECTS: 126 in the end, each through the suite's own entry with
the editor's sessions alone (`COZY_GUI_ONLY=editor bash tests/run_gui.sh`,
18 seconds a plant where the whole run takes two minutes; five of them
were also run through the whole of `bash tests/run_gui.sh`, and were
caught on the same lines). First run of 126: 100 caught, 6 did not
compile as written, 20 passed. Of the twenty: sixteen were places the
script never went (a file opened over a buffer in use; `edit` of a file
that exists; the last buffer closed; Run on a buffer with changes; Enter
on an indented line; a selection that ends at a line's start; a comment
or an unindent on indented lines; the find key from the menu; a
replacement with the cursor off the match; a key that becomes a prefix;
three of the lexer's rules), two were checks that could not fail (the
Find box, above, and a colour compared with the editor's own record of
it where the theme's value was wanted), and two were the unneeded code
above. Each got a check or was removed, the six were rewritten, and 124
were run on that code: 123 caught, 1 passed, a check written with
blanks at the end of its line, which the script's reader drops. It was
rewritten; two plants came with later changes (the count of matches
left in the status line, the keys file's place); the 21 that those
changes concern were run again: 21 caught.

## 60. Keys to the panes, layouts, the key map in the menu — SHIPPED 0.2.17

ASKED (2026-12-19, after a day with the editor of entry 59): "(1)
shortcuts to switch between editor, plots etc. something like ctrl-0,
ctrl-1 etc. (2) a preference editor (3) a way to change the layout, for
example to have the editor below the command window and not to the
right. (4) i don't see a way to switch between editor shortcuts inside
the GUI". This entry is (1), (3) and (4); (2) is entry 61.
DECISIONS.
- CTRL+0 IS THE CONSOLE, CTRL+1 TO 7 THE PANES in the View menu's order
  (Editor, Workspace, Data, Plots, History, Packages, Docs). The owner
  named the keys; the order puts the two places one writes in on 0 and
  1. Ctrl+0 was Default font, which keeps its menu item and loses its
  key: a font is reset once a month and a pane is visited all day. They
  are the window's shortcuts, so they work from every pane; neither key
  map of the editor has a command on Ctrl and a digit.
- A KEY TO A PANE DOES THREE THINGS: shows it, raises it over the tabs
  it shares a place with, and gives the keyboard to the widget in it
  that takes keys (the grid, not the pane's frame). The Plots pane took
  no keys, so it got two: Left and Right. A key that led to a pane
  where nothing can be typed would have been half the feature.
- LAYOUTS ARE PRESETS OVER QT'S DOCKS, NOT A SECOND MECHANISM. Each is
  "the window as it came, and then": the editor moved to the bottom or
  the top area and given half the height, or every pane closed. The
  window's corners belong to the side columns, so a pane above or below
  the console is as wide as the console and no wider. Dragging stays,
  and what is kept between sessions is still the docks' own state, so
  there is no setting that says "below": the arrangement is the setting.
  CONSIDERED: remembering the layout's name and applying it at start;
  that would undo dragging at every start, which is what "the window
  comes back as it was left" forbids.
- "RESET LAYOUT" BECAME THE FIRST LAYOUT, and that one also shows the
  editor in front: a layout named for the editor that left it behind a
  tab would have read as a layout that did nothing.
- THE KEY MAP IS IN THE MENU BECAUSE IT WAS NOT FOUND IN THE DIALOG.
  It had been at the top of Editor, Keys since 0.2.15, under a label
  ("Start from the map") that described what the dialog did with it and
  not what the owner was looking for. Editor, Key map is a radio pair.
- EACH MAP KEEPS ITS CHANGES. Choosing a map used to put it back as it
  came, which was tolerable while the choice sat in a dialog about
  changing keys and is a trap as a menu item: one click to look at the
  other map would have cost every binding. So a map not in use is kept
  beside the one in use, the file has a section for it under its name,
  and "This map as it came" does on purpose what choosing used to do by
  the way. A keys file of 0.2.15 is a file with no sections and reads
  as before.
FOUND ON THE WAY.
- Asking what a plant in the layouts ought to break showed that a
  layout left the editor at the width it came with (400) for the rest
  of the session, since the widening to 620 happens once. A layout is a
  new start now.
- The check of where the keyboard went named the pane and not the
  widget, so a key that gave the keyboard to a pane's frame passed.
  It names the widget's class now, and that found the Plots pane.
NOT BUILT.
- Rebinding the pane keys. TRIGGER: the owner wanting another key; they
  would join the editor's commands in one table, and one dialog.
- Layouts of one's own, by name. TRIGGER: a third arrangement the owner
  keeps rebuilding by dragging.
- The editor on the left; moving the side columns. TRIGGER: asked.
- A note in the keys dialog when a command is given a pane's key (in
  the editor the command wins; KNOWN_LIMITATIONS says so).
PLANTED DEFECTS: 54 in the first run, each through the suite's own
entry with the sessions it concerns (`COZY_GUI_ONLY=editor` or `=window
bash tests/run_gui.sh`, 25 seconds a plant): 42 caught, 2 did not
compile as written, 10 passed. Of the ten, three were code that did
nothing and came out (a condition in the keys file's reader; a show()
of a pane the starting state already shows; a condition on where the
editor stands before it is widened, where the asking changes nothing
anyway), and seven were checks that could not fail: a section written
for a map with no changes (no session visited a map and left it alone);
a map named twice in the file; the dialog's note on a map with changes,
and the dialog's box of maps, which no test had ever driven; the
keyboard given to the frame of the Packages or the Docs pane (the check
named the pane and not the widget); and the editor's height below the
console, checked against a number the window reaches without being
asked. Each got a check. Writing the plants had already taken out four
lines none of them could have caught (an early return and a guard in
choosing a map, a shortcut context that is Qt's default, a record of
the layout chosen that nothing read) and turned the reader's resetting
of the map into a maker of maps, which has nothing to reset. Second
run, 23: the nine left of the twelve, nine for the code written since
(the reader as a maker, Left and Right in Plots, the layouts' new
start), and five of the first run again through the whole of `bash
tests/run_gui.sh`: 23 caught, the five on the lines that caught them
before.

## 61. Preferences — SHIPPED 0.2.18

ASKED (2026-12-19, the second of four; entry 60 has the others): "a
preference editor".
DECISIONS.
- THE DIALOG HOLDS VALUES; THE WINDOW APPLIES THEM, each through the
  function its menu item already called (the theme's, the font's, the
  cover's tick, the key map's, the layout's). There is one path to each
  setting and the dialog is a second door to it, not a second store:
  nothing is kept that the menus do not keep, in the same keys of the
  same file. CONSIDERED: a table of settings with types, from which the
  dialog and the file would both be made. Nine values do not pay for
  it. TRIGGER: the twentieth.
- THREE PAGES, BY WHAT THE OWNER LOOKS AT: Look, Editor, Window. Not by
  where the code keeps them.
- IT HAD TO SET SOMETHING NEW. With only the menus' settings it would
  have been a list of things that could already be done. Three were
  missing and were being asked for by the editor's own text ("a step is
  four spaces"): the step of indent, the line numbers, and whether
  files come back. They are the editor's and live in its part of the
  settings file.
- NOT MODAL, AND ONE OF IT. Apply is there so that a theme or a font
  can be tried with the dialog open; a modal dialog with Apply shows
  the change behind a window that cannot be reached. Asked for twice,
  it is the same dialog.
- CANCEL DOES NOT UNDO APPLY. Apply is "put this on"; undoing it would
  need the window's whole state remembered at opening, the layout
  included, and would undo what was dragged in between. Said in the
  Manual.
- RESTORE DEFAULTS FILLS THE PAGES AND APPLIES NOTHING, so that the
  defaults can be read, and one of them kept back, before OK. The
  default font is "the system's fixed-width font" and is kept as the
  absence of a setting, not as that font's name today.
- A LAYOUT IS PUT ON ONCE. The box starts at "As the panes are now" and
  returns to it after Apply. A layout held as a setting would be put
  on again by every Apply and every start, over whatever was dragged
  (entry 60).
- THE BOX OF FONTS IS A PLAIN LIST: THE FIXED-WIDTH FACES, AND THE FACE
  IN USE. Qt's own box of fonts was written first. Given a face it
  does not list it shows its first face, and in one case of two it
  also takes that face as chosen, so that OK would change the console's
  font when nobody had touched the box. A workaround that remembered
  what the box was given passed its check only because the check met
  the other case, which two plants showed. A list filled here, with
  the face in use added when it is not a fixed-width one, has no such
  case. It matters on the Mac that 0.2.15's tests met, whose own
  fixed-width face is not marked as one.
NOT BUILT.
- Single keys in the dialog: Editor, Keys is that dialog, and a note
  on the Editor page points to it. A button that opened it from here
  was written and taken out: it had to put the chosen map on first, an
  Apply by another name.
- Colours. TRIGGER: the owner wanting one changed; then a file of
  colours, as the keys have a file (entry 58 says the same).
- The pane keys (entry 60), tabs for indent, the language's own
  settings (`format`, `pretty`, `more`): those are the session's.
NOT REACHED BY A TEST, and named: which window is in front when the
dialog is asked for a second time (the offscreen platform has no
front); a system font given in pixels and not points; the item's move
to the application's menu on a Mac.
PLANTED DEFECTS: 75 in the first run, each through the suite's own
entry with the sessions of Preferences (`COZY_GUI_ONLY=prefs bash
tests/run_gui.sh`, 18 seconds a plant): 68 caught, 7 passed. Of the
seven: two were in the workaround for Qt's box of fonts, which went
with the box (above); one was a call that did nothing, since putting a
theme on lays the fonts again, and came out; four were checks that
could not fail. No session changed a font and nothing else, so nothing
showed that a font alone is kept. The line numbers were only ever
turned off together with a layout, whose resizing of the editor laid
the strip out anyway (two plants). The indent of selected lines was
never run at a step other than four. Each got a check. Before the run,
reading the code for what a plant could not catch took out the font
and the map being applied only "if changed", a test for a font with no
name, two bounds that the dialog's boxes already keep, a blocked
signal around the cover's tick, and the hiding of a strip that already
has no width. Second
run, 15: the four that still had their code, six for the box of fonts
as rewritten, and five of the first run again through the whole of
`bash tests/run_gui.sh`: 14 caught, the five on the lines that caught
them before, and one passed, a face listed twice in the box. It got a
check and was caught.

## 62. Lists, as a package — SHIPPED 0.2.21

ASKED (2026-12-19): "do you think that adding lists as a data type to
cozy would make sense". RULED the same day, on the answer below: "yes,
list.cz package is a very good idea and we can keep the core language
intact. build it."
WHAT ENTRY 6 SAID, AND WHAT HAS CHANGED. Entry 6 rejected lists as
Octave's cell array: a second array that holds anything, after which
every function answers "array or list?" for ever. It set a condition for
reopening: a friction transcript that records plus reflection cannot
serve. The repository has them. fred.cz keeps its series in a record
with fields "s" + str(i), because they differ in length; tutor.cz keeps
its lessons the same way; and KNOWN_LIMITATIONS says that `[{a = 1},
{a = 2}]` is refused and that `map` cannot return a record for each
element. Records DO serve, and both times by the same trick of numbered
fields, which is the transcript: the same lines written in two packages
are a missing function, not a missing kind.
DECISIONS.
- A CONTAINER, AND NOT AN ARRAY. What was wrong with the cell array was
  never that it held anything; it was that it sat where arrays sit.
  So a list has no arithmetic, no builtin takes one, and none returns
  one. The crossing is explicit in both directions: `list.from(A)` and
  `list.array(L)`. This is the tensor's rule (entry 6, "a deliberately
  minimal algebra") applied to a second thing.
- A PACKAGE FIRST ("desugar first; opcodes are earned", the charter's
  fourth rule). A list is a record of records, built with `setfield`
  and read with `getfield`. Nothing in the language changed, so nothing
  in the language can have been broken, and the interface can be used
  and found wrong before a kind is cut to fit it.
- ONE NAME IN THE WORKSPACE. `list.map`, not `lmap`: sixteen functions
  whose natural names are `map`, `filter`, `get` and `len` would
  otherwise cover builtins or need prefixes.
- `list.map` TAKES AN ARRAY, AND THE BUILTIN `map` STAYS AS IT IS. The
  pressure point was `map` returning records. Letting `map` return a
  list when its function returns a record would have been the split
  entry 6 feared, entering by the most-used function in the language.
  So the caller says which he wants by which `map` he calls.
- VALUES, NOT PLACES. `list.push(L, x)` returns a list. Records do not
  change, so a list cannot, and a list handed to a function is safe
  from it.
- BLOCKS OF 64. A flat record is copied whole by every `setfield`: 16,000
  pushes took 3.9 s. In blocks, a push copies one block and the table of
  blocks: 10,000 pushes 0.07 s, 100,000 in 3 s. The size is a guess that
  measured well; nothing depends on it but speed.
- INDICES ARE MADE INT BEFORE THEY BECOME NAMES. `str` of a Float follows
  `format`; a name must not (found by the chapter's transcript: a list
  made under `format(4)` had blocks called "b1.000").
- `list.of` TAKES UP TO EIGHT, by eight default arguments and a private
  string that means "not given". The language has no variable number of
  arguments, and a literal syntax for lists would be the core change
  this entry exists to avoid.
CONSIDERED.
- A list kind now. It would be a vector of values: constant-time
  reading, a literal, printing as a list, `pmap` able to return one. It
  costs what the tensor cost (0.1.84): printing, `who`, `save`,
  equality, the kind sweep over every builtin, `pmap`'s wire, the
  browser, the books. Not before the package has been used.
- Flat names (`lpush`, `lget`). Rejected above.
- Rewriting fred.cz and tutor.cz onto it. tutor.cz is not a package and
  runs in the workspace; a nested load would put `list` there for every
  learner. Left as they are, and listed.
NOT BUILT, with triggers.
- THE KIND. TRIGGER: lists of more than a hundred thousand elements in
  real use, or `pmap` over models, or the owner tiring of
  `{list_n = 3, blocks = ...}` at the prompt.
- `list.pmap`. TRIGGER: the kind; `pmap`'s wire carries no record.
- `list.equal`, `list.zip`, `list.find`, removal by position.
  `list.pick` with a mask or positions covers the last two. TRIGGER:
  the second time one is written by hand.
PLANTED DEFECTS: 56 in the package, each run through the suite's
own entries (tests/run.sh, tests/verify_pkgdocs.py, tests/run_manual.sh,
stopping at the first that fails; 50 seconds a plant). Writing them
showed four that nothing would have caught, and each got a test first:
a record with one of a list's two fields taken for a list; a Float
index under `format(4)`, in reading and in setting; and a list inside a
list in `list.view`. First run: 54 caught, 2 passed, both a special
case for the empty list (in `list.array` and `list.sortby`) that did
nothing the general case does not do. They came out. Second run, the 6
around that code: 5 caught, 1 passed, a key that is not one value
(`list.sortby` with a key returning two numbers), which no input tried.
It got one and was caught.
