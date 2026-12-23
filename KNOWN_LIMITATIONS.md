# Cozy — Known Limitations

A deliberate, documented list. Most of these are conscious design choices or
deferred work, not bugs. Kept here so they live somewhere durable.

Some entries were inherited from Neutrino (its own file is
heritage/NEUTRINO_KNOWN_LIMITATIONS.md). At 0.1.89 each of those was run
against Cozy; what was no longer true was corrected or removed, and
tests/122_limits.test now executes the ones that can be stated as a line of
code.

## Memory model (refcounting)

Cozy reclaims memory by reference counting. This is the intended design, not
a stopgap: the workload allocates large matrices, and refcounting frees them at
last use (low high-water mark), which also makes the VM's error-path sweep total
and teardown deterministic. We are **not** adding a tracing GC.

- **The dominant closure/scope cycle is gone (value-capture upvalues).** Lexical
  addressing makes a closure capture *snapshots of its free variables*, not the
  enclosing environment, so the old leaking pattern —

      for i = 1:N do let cap = fn x -> x + i; ... end

  no longer forms a cycle: `cap` holds a copied value of `i`, with no edge back to
  the iteration scope. The `E_i ⇄ cap` island that leaked under both the
  tree-walker and the early VM (measured ~38–41 KB / ~500 allocs at N=100) is now
  reclaimed immediately; the case is ASan-clean. A function's own name resolves to
  a non-owning self-slot (slot 0 = the closure at call time), so direct recursion
  doesn't create a self-cycle either.
  - **Residual cyclic garbage is still uncollected**, as refcounting cannot
    reclaim isolated cycles in general. Building one requires a *local* closure
    that captures *itself* by value, which does not arise from ordinary code. A
    Bacon–Rajan trial-deletion collector remains in reserve *only if* measurement
    ever justifies it. Everything is reclaimed at teardown.
  - **Tradeoff of value-capture + self-slot:** *local* mutual recursion (two
    closures in the same local scope referring to each other) is unsupported.
    `let … in` now lets you sequence local bindings, but it is non-recursive
    between siblings and a called function roots its environment at the globals,
    not at the caller's scope — so in `let even = fn n -> … odd … in let odd =
    fn n -> … even … in even(4)`, `even`'s reference to `odd` resolves as a global
    and is undefined at call time. Self-recursion works (the self-slot), and
    **global** mutual recursion is unaffected (globals are late-bound by name).

- **The evaluator is leak-free on the error path.** When a runtime error unwinds
  via `longjmp`, the VM sweeps its operand stack and unwinds any open scopes and
  nested call frames, so in-flight temporaries are released rather than stranded.
  (The original tree-walker leaked here — temporaries lived in scattered C locals
  with nothing to enumerate on unwind; replacing it with the stack VM is what
  fixed it. The tree-walker has since been removed at cutover.)

- **Higher-order / elementwise builtins free their own C-level scratch on error.**
  A builtin that allocates an intermediate buffer and then calls back into a
  closure or a scalar kernel must release that buffer if the call raises (the
  `longjmp` skips ordinary cleanup). `map_unary`, `map_binary`, `map` (HOF), and
  the axis-reduction core `reduce_dim` each wrap their build loop in a local
  `setjmp` and, on unwind, hand the partial result to one shared helper
  (`array_build_abort`) that releases the already-built elements, frees the
  buffer, and re-raises — so the transcendentals, rounding, binary math, and
  axis reductions built on them are leak-free on the error path even if a kernel
  raises mid-array. Any future array-builder should reuse `array_build_abort`.
  (The matrix decompositions and least-squares paths likewise free their C
  buffers before any raise.)

## Coverage

The bytecode VM is the only evaluator: every top-level statement is compiled to
a chunk and executed. There is no interpreter fallback. The full surface —
literals, variables, unary/binop with short-circuit, postfix transpose, ranges,
calls, field access, `if`, `let`, assignment, blocks, child scopes, `while`,
`for`, the `|>` pipe, closures, matrix literals, indexing, and records — is
compiled.

## Numerical

- **`eig` of a defective matrix returns parallel vectors and says nothing.**
  A matrix that is not symmetric gets one eigenvector for each eigenvalue,
  from its Schur form (LAPACK's, or the built-in kernel's). When an
  eigenvalue is repeated and has fewer eigenvectors than copies, the
  vectors returned for it agree to rounding: the two columns of
  `eig([1, 1; 0, 1]).vectors` span one line. A repeated eigenvalue with a
  full set (`eig([2, 0; 0, 2])`) gets independent ones. The symmetric
  (Hermitian) path returns orthonormal vectors.
- **On the built-in kernels, `eig` of a symmetric matrix is slower than
  `eig` of a general one.** Measured at 0.1.91 on two cores: 196 ms
  against 82 ms at 200 x 200, 0.70 s against 0.29 s at 300 x 300. The
  symmetric path is a cyclic Jacobi method written in complex arithmetic
  (it serves Hermitian matrices too), and `svd` is its one-sided relative:
  77 ms at 150 x 150. With OpenBLAS the same two take 3.4 ms and 2.8 ms.
  `bench/baseline.json` keeps both under "eig symmetric 200" and "svd 150".
  A real tridiagonal reduction for the symmetric case has not been written.
- **A rank-deficient rectangular system is refused, not solved.** `A \ b`
  with more rows than columns is least squares by QR, with fewer the
  minimum-norm solution. When a column (or, for a wide matrix, a row) is a
  combination of the ones before it, `\` says which and stops; `pinv(A) * b`
  is the minimum-norm least-squares solution. The test is the column's
  angle to the ones before it, so it does not depend on how the columns
  are scaled; the line is at `4 max(m, n) eps`. A Hilbert matrix of 11
  columns (condition 8e14) is answered and one of 12 (3e16) is refused.
  Since 0.1.92 there is a second half: a matrix of low rank whose leading
  columns are themselves nearly dependent can leave no single small entry
  on the diagonal of R (12 of 7200 such matrices were answered by
  0.1.91), so the norm of the inverse of R, columns scaled to length 1, is
  held to the same line, and the refusal then names the column that weighs
  most in the dependency ("a combination of the others").
  (Until 0.1.89 the test was for an exact zero, which rounding never
  leaves: collinear regressors, the dummy-variable trap included, were
  answered with coefficients of size 1e16.)
- **A square system that is singular to working precision is refused, and
  the line is a line.** `[1, 2, 3; 4, 5, 6; 7, 8, 9] \ [1; 2; 4]` has no
  solution, and since 0.1.92 `\`, `/` and `inv` say so on every backend,
  naming the column (until then the built-in kernels answered with numbers
  of size 1e15 and OpenBLAS refused). The rule: scale the rows, then the
  columns, by powers of two until the largest entry of each is between 1/2
  and 1; refuse when `1 / norm(inv(A))` of that matrix is at most
  `16 eps`. What follows from it:
  - A matrix that is singular before rounding is refused, almost
    always: 2706 of 2706 made six ways, sizes 2 to 200, on both backends
    (`tests/ref_singular.py`), at a distance from singular of at most
    2.4 eps measured this way. "Almost" was found at 0.2.1, by running
    that script on 60 sets of random matrices where 0.1.92 had run one.
    A row that comes out small by cancellation (`M - u (u' M)` where `u`
    is nearly a unit vector) carries the rounding of the large numbers
    it was made from, and the scaling then counts that row in full: one
    such matrix stood 16.8 eps from singular, just past the line, and
    was answered. Of 21,000 singular matrices built that way, 16 were;
    each within a factor of four of the line by the rule computed
    independently. The other way round, of 3,000 matrices of condition
    1e13 whose rows and columns were then spread over 16 orders of
    magnitude, 2 were refused (the powers of two that scale them back do
    not undo the spreading exactly). `rcond(A)` asks beforehand.
  - Bad scaling is not singularity: `[1, 1; 1e-20, 2e-20]`, a diagonal
    matrix over 300 orders of magnitude, and the `X'X` of regressors 16
    orders apart are all answered.
  - Near the line the answer is a judgement. Of generated matrices with
    a condition number of 1e14, at most one in a hundred is refused; of
    those with 1e16.5, at least 98 in a hundred; in between it depends on
    the matrix, and not on its size. A Hilbert matrix of order 11
    (condition 5e14) is answered, of order 12 (2e16) refused. An answered
    system with a condition number of 1e14 has two digits in it:
    `rcond(A)` is still the way to ask beforehand.
  - A matrix built so that every pivot is 1 while it is 2^n from singular
    (upper triangular, 1 on the diagonal, -1 above it) is answered at
    n = 40 and refused at n = 60: nothing in the rule reads the pivots.
  - The test rides in every solve as three extra right-hand sides. On
    all but the smallest systems that was won back, and more, by reading
    the matrix directly and by carrying the right-hand sides in the rows
    of the matrix: against 0.1.91 a lone 300 x 300 solve takes 2.29 ms,
    not 2.73, on the built-in kernels (0.97, not 1.40, on OpenBLAS), and a
    50 x 50 one 21 microseconds, not 32. The smallest pay: a 5 x 5 solve
    takes 0.54 microseconds where it took 0.41, a 2 x 2 one 0.28 where it
    took 0.16.
  The sparse solve applies the same rule since 0.2.5, by other means:
  see "The sparse direct solve" below.
- **An `inf` inside the matrix gives nan in every entry of the answer**
  (ruled at 0.2.6), for `A \ b`, `b / A` and `inv(A)` of a square matrix,
  real or complex, on every backend: the rule for a nan in the matrix,
  extended. Until then it was what elimination made of the inf, and that
  depended on the backend: measured at 0.2.4 on 720 systems, OpenBLAS
  gave LAPACK's answer every time and the built-in kernels gave it nine
  times in ten and nan throughout otherwise. What the rule gives up:
  `[2, 0; 0, inf] \ [1; 1]` was `[0.5; 0]` and is `[nan; nan]`. A 1 by 1
  matrix is a matrix: `[inf] \ [1]` is `[nan]`, where `1 / inf` (two
  numbers) is 0 as it always was (put to the owner and ruled to stay,
  2026-12-17: a rule with an exception at size 1 changes a program
  written for n unknowns when n is 1). Not covered by the rule: an `inf` in
  `b` alone (what the elimination makes of it; LAPACK's answer on both
  backends for 112 of 112 systems, `tests/ref_singular.py` part 8), a
  matrix that is not square (least squares carries nan as before), and
  `lu`, `det` and `rcond`, which answer as they did. `fsolve` stops,
  not converged, at a point where its Jacobian is not finite.
- **At the ends of the number format a solve can be wrong and not say
  so.** Rows more than about 300 orders
  of magnitude apart: the multiplier that eliminates the small row
  underflows to zero. Subnormal entries: `[1e-310, 0; 0, 2e-310] \
  [1e-310; 1e-310]` is `[1; 0.5]` on the built-in kernels and `[nan; inf]`
  on OpenBLAS. Entries above 9e307: a sound 3 x 3 system came back with
  `-inf` in it, on both. A matrix that is SINGULAR at those ends is still
  refused.
- **`ksmooth` needs a positive-definite `Q`, constant matrices, and doubles.**
  A deterministic state component (zero variance — the companion form of the
  HP filter or of a local linear trend) is refused: the precision form needs
  `Q^{-1}`. Lags of a state belong in the measurement lags of `H`, which
  covers mixed frequency. `F`, `Q`, `H`, `R` are constant in time (per-period
  precision weights `wy`, `wx` are the time-varying part), and the kernel is
  real-valued, so dual numbers do not flow through it (design entry 31).

- **`hess` and `jacobian` cost one pass for each variable or pair.** `hess`
  makes k(k+1)/2 hyper-dual passes and `jacobian` k dual passes whatever
  the number of outputs; each pass costs about two evaluations of `f`
  (three to eight where `f` factors a matrix: "Derivatives pass through",
  below).
  `grad` no longer does (0.1.85): from 8 variables it is reverse mode, a
  few evaluations of `f` whatever k is. See "Reverse mode answers or
  declines" below for what that does not cover.

- **`expm` works in complex arithmetic for every matrix.** A real matrix gets
  a real answer but pays for the complex products: two to four times what a
  real implementation would cost. It uses the degree-13 Pade approximant at
  every norm, which is as accurate as the lower degrees for small matrices
  and a few products dearer.
- **`nullspace` returns a basis, not the basis.** Each column's sign is fixed
  (its largest entry is positive), but with two or more columns any rotation
  of them spans the same space, and which one comes back depends on the
  backend. Test `A * N` and `N' * N`; do not compare entries across machines.
- **`match` and the set functions compare numbers exactly.** 0.1 + 0.2 is not
  a member of [0.3]. Round the keys first, or key on integers and strings.

- **`mcmc.metropolis` is a random walk, tuned only in burn-in.** Its
  efficiency falls as one over the number of parameters: about a fifth of
  the draws are worth keeping for one parameter, a few percent for ten, and
  by a few dozen it is the wrong tool (Hamiltonian Monte Carlo on the exact
  gradients is parked with its trigger, design entry 38). The parameters are
  continuous. A density with separated modes is not crossed; chains started
  in different modes are caught by R-hat, chains started in one are not.
  When the parameters differ by orders of magnitude and no `scale` is given
  the tuning finds the scales but spends burn-in on it — with a 5000-step
  burn-in and standard deviations of 0.001 and 1000, R-hat was still 1.09.
  The random numbers for a chain are drawn up front, `(burn + n) x k`
  doubles of memory per chain.
- **`mcmc.ess` and `mcmc.rhat` are the classic estimators.** Split R-hat and
  the Geyer-truncated effective size of BDA3 (ArviZ's `method = "split"` and
  `method = "mean"`), not the rank-normalized versions: on a heavy-tailed
  posterior they can look better than they should.
- **`fft` is one-dimensional.** A matrix is transformed column by column;
  there is no two-dimensional transform, no real-input variant that returns
  half the spectrum, and no `fftshift`. A length that is not a power of two
  costs about six times as much (Bluestein's algorithm; under 128 the sum is
  taken directly), and needs about eight times the data in working memory.
- **`interp1` is one-dimensional, real, and outside automatic
  differentiation.** No interpolation on a grid in two variables; complex
  `y` is refused (interpolate `real` and `imag`); and dual numbers do not
  pass through it, so an objective that reads a table needs `fdjac` or a
  gradient written by hand. `x` must already be increasing, with no
  repeats. `"spline"` has the not-a-knot ends only (no natural or clamped
  spline), and there is no smoothing spline.
- **`fsolve` finds one root, of a square system, on a dense Jacobian.** Which
  root depends on the start; it does not look for others. As many equations
  as unknowns only (for more equations, minimize the sum of squares). Each
  iteration costs one dual pass per unknown and a dense solve: fine for
  tens of unknowns, slow for thousands. It does not scale the unknowns, so
  a system whose variables differ by many orders of magnitude should be
  rescaled by hand. `converged` is a statement about `|f|`: a function
  that only approaches zero (`1 / x`) satisfies it far out.
- **The sparse direct solve is real, square and banded in spirit.** `S \ b`
  and `lu(S)` take a real square sparse matrix (a complex one is refused;
  a rectangular one has no sparse least squares). The columns are ordered
  by reverse Cuthill-McKee, which keeps fill inside a band: a tridiagonal
  system of 200000 unknowns takes 0.02 s and a 200 x 200 grid (40000
  unknowns) one second, but a 300 x 300 grid takes five, with 36 million
  entries in the factors; SuperLU with a minimum-degree ordering needs 5
  million and 0.2 s (measured). A matrix whose
  nonzeros are scattered at random fills in under ANY ordering: 20000
  unknowns with three entries a row took 145 s here and 37 to 104 s in
  SuperLU; that is `cg` territory. `lu(S)` costs about twice `S \ b`
  (it builds the factors as values). There is no sparse Cholesky, and
  the right-hand side is dense.
- **`S \ b` refuses a sparse matrix that is singular to working
  precision, by an estimate** (0.2.5). The rule is the dense one, but a
  sparse matrix cannot afford the dense test's QR: the solve reads how
  much the right-hand sides and one probe grew, and for a suspect pushes
  that up with three steps of inverse iteration on the factors it has.
  Everything it finds is a lower bound on the number the dense rule
  reads, so it never refuses a matrix `dense(S) \ b` would answer; it
  could answer one the dense solve would refuse. Measured against the
  dense solve on seven sets of matrices (`tests/ref_spsingular.py`): of
  188 singular before rounding, refused 188 each time; of 167 at the line
  (a tridiagonal matrix shifted to within 1e-9 to 1e-17 of an
  eigenvalue), decided as the dense solve decides, 167; of 55 to 59 built
  so that the probe cannot see the null direction, all refused (the
  caller's right-hand side sees it). The refusal names the column that
  weighs most in the dependency, where the dense one names the first
  dependent column when it can: `[0.1, 0.2, 0.3; 0.4, 0.5, 0.6; 0.7,
  0.8, 0.9]` is "column 2" sparse and "column 3" dense, both true.
  `lu(S)` does not test: it returns the factors. The cost is one more
  pair of triangular solves and two passes over the matrix: 0.6 ms on a
  tridiagonal system of 20000 unknowns that took 1.9 (the worst case, a
  solve that is nearly free), 0.5 ms on a 60 x 60 grid that takes 12.
- **What one function, or one statement, can hold.** A literal of any
  length is read (a million numbers in 0.26 s; until 0.2.8 one of 65,536
  crashed). The limits that remain are refused in words: a record
  literal of more than 65,535 fields; more than 65,536 different names,
  or functions written inside, in one function or statement; and a jump
  of more than 65,535 bytes of compiled code, which a literal of 21,843
  numbers inside an `if`, a loop, `&&`, `||` or a default argument
  needs. Set the literal in a variable first.
  Expressions nest at most 1000 deep, functions written inside functions
  100, and a chain of operators such as `1 + 1 + ...`, or of `elseif`, has
  at most 3000 links (each was a crash at some depth until 0.2.23). An
  array has at most 100,000,000 rows and as many columns.
- **`eigs` finds a few eigenvalues at the edge of the spectrum, or near a
  shift.** Interior eigenvalues need the shift (which factors `A - sigma
  I`; a complex shift needs a dense matrix). A matrix that is not symmetric
  is handled in complex arithmetic, about four times the work. When the
  wanted eigenvalues are close together convergence takes thousands of
  products (a random 3000 x 3000 matrix: 7 s for six eigenvalues, where
  ARPACK takes 0.2 s for as many products): raise `opts.m`. Every answer
  is confirmed by a second pass from a fresh direction, which doubles the
  cost of an easy problem; an eigenvalue of multiplicity above two costs
  another pass for each further copy.
- **table.cz is nine functions on records of columns, not a data-frame
  library.** No reshaping between long and wide (pivot), no rolling or
  lagged operations within groups (group, then use ts.cz on each), no
  joins on inequalities or nearest keys, no writing a table with text
  columns back to a file (`writecsv` is numeric). `groupby` calls each
  summary once per group on a copy of the group's rows: 5000 groups of
  200000 rows take a tenth of a second, a million groups would not. A
  left or outer join needs a missing value for the rows without a match,
  and only numbers (`nan`) and strings (`""`) have one: a date or Bool
  column on the side that can be missing is refused when a row lacks a
  match. `view` pads by characters, so non-ASCII text misaligns. Two
  packages may export the same name and the later load wins silently
  (`show` is symb.cz's, which is why the table printer is `view`).
- **`ode45` and `ode23s` are the whole of ode.cz.** No event detection (stop
  when a function of the solution crosses zero: integrate in pieces and
  use `fzero` on an interpolant), no boundary value problems, no delay
  equations, no implicit equations `M y' = f` or `F(t, y, y') = 0`.
  `ode23s` is second order and its answer is ten to a hundred times `rtol`
  away at tight tolerances; a stiff problem that needs eight digits needs
  a higher-order implicit method (Radau, BDF), which is not built. It
  inverts a dense n x n matrix every step and takes the Jacobian by n dual
  passes: for hundreds of unknowns (a discretized PDE) it is slow. A
  solver that fails raises an error and does not return the part of the
  solution it had.
- **Step sizes are not portable to the last digit.** An adaptive solver
  sets each step from an error estimate that is a difference of nearly
  equal numbers, so the order of a summation shows in it. Measured against
  SciPy's `RK45` (the same formula, summed in another order): the same
  number of steps in every run tried, a stiff problem at the stability
  limit included (9066 steps in both), with step sizes equal to 10 digits
  at the default tolerance and to between 5 and 10 at `rtol = 1e-10`. The
  solution at a requested time agreed to 1e-11 throughout.
- **Some distribution functions are computed an element at a time.** All
  of them take arrays (0.1.81), and the densities, masses and their logs
  are array formulas (about 0.06 microseconds an element). But a quantile
  with no closed form is a root search for each element, and the
  distribution functions of `student`, `fdist`, `betadist`, `binom`,
  `nbinom` and `hyper` call the incomplete beta function (or a sum) once
  for each: about a microsecond an element, more for the quantiles. A
  call with a single `x` costs about twice what it did before 0.1.81
  (0.4 microseconds for `norm.logpdf`), the price of one code path for
  numbers and arrays. Dual numbers pass through the log densities, and
  through the distribution functions and quantiles that are closed
  formulas (`norm`, `lognorm`, `expo`, `unif`); not through those built
  on the incomplete gamma or beta function, or on a search. Quantiles
  with no closed form are roots of the CDF by `fzero` and are right to about
  1e-12 in probability, which in a flat tail is not many digits of the
  quantile (F(1, 1) at p = 1 - 1e-6 is 4e11, correct to five digits).
  `rand` is inversion: exact, reproducible, one uniform per draw, and a
  microsecond or two per draw for the ones measured (`binom`, `gam`).
- **A mask is counted by `sum`, `mean` and `cumsum`, and refused by
  everything else that wants numbers** (ruled at 0.2.9, design entry 54).
  `float(mask)` and `int(mask)` make numbers of it, and the refusal says
  so. What returns masks or positions takes a mask as a mask: `any`,
  `all`, `find`, `nnz`, `sort`, `order`, `argmax`, `argmin`, `pick`,
  indexing, and `min` and `max` of a mask by itself (they return a Bool;
  against numbers, and along a dimension, they refuse). So `x' * (y > 0)`
  is refused and `x' * float(y > 0)` is the count-weighted sum; `var(d)`
  of a dummy is `var(float(d))`. Until 0.2.9 thirty-one builtins and the
  matrix product, power and divisions read a mask as 1 or 0, and which
  did was history. `tests/bool_census.py` holds the rule for every
  builtin with the argument shapes it tries (one to three arguments,
  small vectors and matrices); a builtin that reads a mask only in some
  other shape would get past it.
- **Bools are equal or not; under the operators they have no order.**
  `==` and `!=` work between two Bools and between masks (0.2.10; `!=`
  is the exclusive or, and there is no `xor` by name). `<`, `<=`, `>`
  and `>=` between Bools are refused, while `sort`, `min` and `max` put
  false before true. A Bool against a number is refused by all six.

## Windows

- **There is no native Windows build, and none is planned** (the
  owner's ruling in design entry 41: "document WSL; no port"). Under WSL the system
  is Ubuntu and Cozy is the Linux program: the README has the commands.
  What a port would have to replace is all POSIX: `fork`, pipes and
  `poll` (pmap), `sigaction` and `sigprocmask` (Ctrl-C), `termios` (the
  key-by-key reader), `popen` and `system` (gnuplot, the pager, `!cmd`),
  `open_memstream` (captured output), `readlink` (finding the packages),
  and the workbench's sockets. The Linux half of the WSL instructions is
  verified (Ubuntu 24.04, the CI system); the Windows half is Microsoft's
  documented `wsl --install` and has not been run by the project, which
  has no Windows machine.

## The browser REPL

- **Ctrl-C reaches loops and calls, not one long builtin.** The browser has
  no signals: the VM looks for a pending Ctrl-C about every 40 ms at loop
  back-edges and calls, so a running loop stops promptly, but a single long
  builtin (`eig` of a large matrix, say) finishes first. Natively SIGINT
  interrupts anywhere.
- **Keys typed during a computation are not echoed until read.** A tty
  echoes type-ahead as it arrives; the browser's terminal shows it when
  the next prompt reads it. Nothing is lost either way.
- **No shell.** `!cmd` says so; `ls`, `cd` and `pwd` are builtins and work.
  `manual` and `more on` page with a small built-in pager (space, Enter, q)
  instead of `less`.

## The window (`cozy --cute`, cozy-qt; a prototype at 0.2.11, design entries 55 to 61)

- **A prototype.** A console, the workspace, a data grid, the plots, the
  history, the books and help (0.2.12), the packages (0.2.13), a look
  and a cover of its own (0.2.14), and an editor (0.2.15): the six
  things asked for on 2026-12-18. No debugger. It is built only where Qt 6 and pkg-config are installed;
  `cozy --cute` elsewhere says what to install.
- **Break is not Ctrl-C.** At a terminal Ctrl-C is a signal and interrupts
  anywhere. In the window the REPL is one thread of several and a signal
  cannot be aimed at it safely, so Break raises a flag that the VM looks
  at: at every pass of a loop, at every call made from inside a builtin
  (`fzero`, `minimize`, `integral` calling your function), between two
  elements of a `map` or a reduction, and in `pmap`'s wait for its
  workers. One long builtin (`eig` of a large matrix, a 3000 x 3000
  product) finishes first, and a shell command (`!cmd`, `system`) is not
  reached at all. Closing the window during something Break cannot reach
  ends the program after three seconds, and a shell command the session
  started is left running.
- **The Data pane reads only while the REPL waits.** It copies nothing: a
  cell is printed out of the interpreter's memory when it is drawn. While
  a computation runs that memory is the computation's, so cells already
  drawn keep their text and the others show a dot until the prompt
  returns, and a value opened meanwhile is shown at the next prompt.
  Nothing can be edited in the grid. A tensor has no grid (a
  slice of one is a matrix, and has); a sparse matrix is shown as its
  stored entries, not as a matrix.
- **The console is not a terminal.** No colour (errors are red; nothing
  else is) and no pager in it: what a terminal session pages, the Docs
  pane shows (next entry), and `packeur`'s menu is the Packages pane. A
  program started with `!cmd` that asks the keyboard a question gets no
  answer. Keys pressed while something runs are not kept for the next
  prompt.
- **The editor is for scripts.** One view of one buffer at a time, in
  tabs. No completion, no folding, no second cursor, no split, no search
  across files, and Find is plain text and not a regular expression.
  UTF-8 only, and a file with Windows line ends is written back with
  Unix ones. A step of indent is four spaces and Tab never types a tab
  character. A file changed on disk by another program while it is open
  is not noticed: saving writes over it. Buffers that never had a file
  are not kept for the next session (closing the window asks about them
  first).
- **It runs nothing.** Run saves the file and types `run("file")` at the
  prompt; Run the lines types them there as a paste would. Both need the
  prompt: while something runs, or at a question, the editor says the
  session is busy. A buffer with no file is run from a scratch file in
  the temporary directory, removed when the window closes.
- **`edit` is the window's word.** Under `cozy --cute`, `edit` and
  `edit file` at the prompt are commands, so a variable called `edit`
  is not shown by typing its name alone there (`print(edit)` shows it).
  At a terminal nothing changes.
- **The colours know words, not meaning.** A builtin's name used as a
  variable is coloured as the builtin. The builtins are the names the
  session had when the window opened: the functions of a package loaded
  later are not coloured.
- **The MicroEMACS map is that editor's keys, not that editor.** No
  numeric arguments, no keyboard macros, no windows, one kill and not a
  ring. Alt+F and Alt+B move by words as Qt does (to the start of the
  next word). Neither map has been tried on a Mac: there the Notepad++
  map's Ctrl is the Command key, as Qt has it, the MicroEMACS map is on
  the Control key, and the keys dialog writes those two as "Ctrl" and
  "Meta". The tests press the MicroEMACS map's keys as they are written
  for Linux on every platform, so the exchange of the two on a Mac is
  code that no test runs.
- **A key that types cannot be bound alone.** `K` or `Shift+K` is a
  command's key only after a prefix (`Ctrl+X K`). While the editor has
  the keyboard its keys come before the window's: Ctrl+L deletes a line
  there under the Notepad++ map and clears the console in the console.
- **The Cozy themes have been looked at on Linux only.** Cozy and Cozy
  dusk are a palette, a style sheet and two typefaces over Qt's Fusion
  style, so every theme but System gives up the platform's own widgets
  (on a Mac, its buttons and tabs). The tests check colours, faces and
  the cover's picture on Linux and macOS; nobody has looked at the
  themes on a Mac. The two faces are files: `brand/fonts` beside the
  binary, or `share/cozy/fonts` once installed. Where they are not
  found the themes keep their colours and use the system's face. The
  fixed-width face of the console, the history and the grid belongs to
  View, Console font, and to no theme. Plots are drawn by gnuplot on a
  white ground in every theme. Colours cannot be changed one by one:
  there are five themes and no file of colours to edit.
- **The keys to the panes are fixed.** Ctrl+0 to Ctrl+7 (0.2.17) are
  the window's and cannot be given to other panes or to other keys. The
  editor's commands can be rebound, and a command given `Ctrl+3` there
  has that key while the editor has the keyboard (the editor's keys come
  first, as with Ctrl+L below); the keys dialog does not say that the
  window had it, and from every other pane the key still goes to Data. On a
  Mac they are Command+0 to Command+7 by Qt's rule, which no one has
  pressed: the tests trigger the menu's items and compare their keys,
  on Linux and macOS alike, and do not go through a keyboard.
- **Four layouts, and dragging.** View, Layout has the editor beside,
  below or above the console, and the console alone. There is none with
  the editor on the left, none that moves the side columns, and no way
  to name an arrangement of your own and call it back: the window keeps
  the one it was left in and no other. A layout starts from the window
  as it came, so it docks a floating pane again and undoes dragging. Each
  layout was checked by where its panes are (which side of the console,
  and by their pixels); the proportions were looked at once, on Linux.
- **Preferences is the menus' settings in one place, and three more**
  (0.2.18: a step of indent, line numbers, opening files again). It
  does not set colours one by one, the keys to the panes, or single
  keys of the editor (Editor, Keys), and nothing of the language:
  `format`, `pretty` and `more` are the session's and are typed, in the
  window as at a terminal. Cancel does not undo what Apply did. A step
  of indent is spaces; there are no tabs, and text already written is
  not indented again. The box of fonts lists the fixed-width faces the
  system reports, and the face in use when it is not one of them (the
  system's own, on a machine that does not mark it as fixed-width); it
  does not show each face in itself, as a font dialog does. The dialog
  was looked at on Linux, in the Cozy theme. On a
  Mac the item moves to the application's menu by Qt's rule, which the
  tests do not see: they trigger the item and its key's owner.
- **Where the window keeps its settings** (theme, fonts, the layout, the
  cover's tick, the editor's indent and numbers) is the platform's place for them: `~/.config/cozy` on
  Linux, the user's preferences on a Mac. `COZY_QT_CONFIG=DIR` keeps
  them in `DIR/cozy/cozy-qt.ini` instead, and the editor's keys beside
  them in `DIR/cozy/keys`. The history is the terminal's
  `~/.cozy_history` either way.
- **The cover is one picture of one size** (640 by 420, sharper on a
  dense screen, not larger on a large one). It shows the version and
  the address, as the Manual's cover does, and no progress.
- **The Packages pane types; it does not load.** A box ticked or cleared
  puts `load("name")` or `clear("label")` at the prompt, replacing
  whatever was being typed there, and the line goes into the history
  like any other. It works only at the prompt: while something runs, or
  at a question, the box goes back and the pane says why. The list is
  the packages directory the session would load from (the working
  directory's `packages/`, else the one beside the binary, else the
  installed one); a package loaded from anywhere else is in the
  workspace and not in this list. Nested loads show: tick `optim` and
  `autodiff`, which it loads, is ticked with it; clear `optim` and
  `autodiff` stays. A package is "loaded" while any of its names is in
  the workspace. What a package "is" comes from the heading of its
  section in the Packages book, and for a package of your own from the
  first sentence of its file's first comment.
- **The Docs pane is a reader, and not less.** Its keys are less's, but:
  - *It does not hold the session.* At a terminal `manual` and a paged
    entry stop the REPL until `q`. Here the prompt is back at once and
    the pane keeps the keyboard until `q` or Esc; a click in the console
    has the same effect.
  - *Find is plain text*, not a regular expression, and it wraps at the
    ends (saying so). A pattern with a capital letter in it matches
    case; any other does not.
  - *`N g` is line N on a page of lines* (help, paged output). In a
    rendered book the lines are the pane's and change with its width:
    there `N g` is paragraph N, and `N %` is the stable way to a place.
  - *The books are rendered by Qt's Markdown reader*, not by the
    terminal's `manual` or by GitHub, so a table or a list can break
    differently. A picture is fitted to the pane's width when the page
    is loaded and is not fitted again when the pane is resized.
  - *Links.* One to a heading of the page, or to another of the seven
    documents `manual` reads, is followed. One to any other file
    (KNOWN_LIMITATIONS.md, from the manual's first paragraph) is not,
    and the line under the text says so. One to a web address is handed
    to the desktop's browser; the suite has no desktop, and does not
    check that.
  - *Output holds one entry's output*, the last one paged. Under
    `more on` an entry's output arrives when the entry ends, as at a
    terminal: nothing is shown while it runs.
  - *Help is asked of the session*, so it needs the REPL to be waiting
    (asked while something runs, it is answered at the next prompt) and
    a package's names need the package loaded, as `help` does.
- **`input()` inside `pmap` is refused in the window** ("interrupted"): a
  worker is a copy of the session and has no window to ask. (At a
  terminal the workers all read the terminal, which the manual says not
  to do.)
- **Plots are files first.** The window sets `COZY_PLOT_TERM=svg`, so
  each plot is written as `plot_N.svg` in the working directory, numbered
  from 1 in every session, and the pane shows a copy. Set
  `COZY_PLOT_TERM` yourself (to a gnuplot terminal) and plots go to
  gnuplot's own window, and the pane stays empty.
- **One history file, two writers.** The window appends its entries to
  `~/.cozy_history`, the terminal's file, in the terminal's form. A
  terminal session rewrites the whole file from what it has in memory
  each time it adds an entry, so with a terminal and a window open at
  once, the window's entries can be lost from the file (they stay in the
  window).
- **macOS is seen by CI only**, and offscreen: the suite's window test
  runs there, so what the console is given and what the panes hold are
  checked, and how it looks on a Mac's screen is not. The project has no
  Apple hardware.
- **Not in the browser, not on Windows.** The browser has the page;
  under WSL the window needs WSL's own support for graphical programs,
  which the project has not tried.

## Packages (0.1.74, design entry 40)

- **`demo.cz` and `tutor.cz` are not packages.** They run in the workspace
  what you would have typed, and the prompt reads the tutor's state from
  workspace variables; a package reads no workspace. Their names (43 and
  30) are the workspace's while they are loaded, under their own lines in
  `who`.
- **A re-loaded package's old table lives until exit.** A function held
  from before the re-load keeps working on the old table; the memory is
  freed when the session ends. A long session that re-loads a large
  package many times grows by one copy of its values each time.
- **An exported variable is a copy.** The workspace gets the value the
  variable had when the file finished; a package's function that assigns
  it later changes the package's own. Export a function that returns it.
- **`save` cannot write a function made inside a package** (one returned
  by a package's function, such as `d(sin)`); it says so. A package's
  top-level function held in a variable is saved as
  `eval("name", "pkg")`, which needs the package loaded first — `save`
  writes the `load` lines first.
- **`who` does not list a package's own names.** `eval("name", "pkg")`
  reads one; the file is the list.
- **dist's `norm` record still covers the builtin `norm` in the workspace**
  after `load("dist")`. Inside other packages the builtin is the builtin.
- **A list is a package and a record, not a kind** (list.cz, 0.2.21,
  design entry 62). What follows from that:
  - *It prints, and is listed, as the record it is.* A list typed at the
    prompt shows `{list_n = 2, blocks = {...}}`; `who` says "record (2
    fields)"; `kind` says "Record". `list.view` shows it as a list. The
    Data pane of the window shows its two fields, not its elements.
  - *Any record with the fields `list_n` and `blocks` is taken for one.*
    `list.is` looks for those two names and no further.
  - *No builtin knows it.* `sum`, `sort`, `map` and indexing with `L[i]`
    refuse a list, as they refuse any record; it is `list.get` and
    `list.map`. `numel(L)` does not refuse: it answers 1, a record being
    one value, where `list.len(L)` was meant. A loop over a list is
    `for i = 1:list.len(L)`. No builtin returns a list either.
  - *`pmap` cannot return a record*, so not a list, and there is no
    `list.pmap`.
  - *`list.of` takes at most eight values.* A function here has a fixed
    number of arguments; more are pushed, or two lists joined. One
    string, the one the package uses to mean "no argument", cannot be
    given to `list.of` (it can be pushed).
  - *It is for thousands of elements.* Blocks of 64: a hundred thousand
    pushes take 3 s and a hundred thousand elements built by `list.map`
    under a second, but a million take half a minute by `list.map` and
    far longer by pushes, and reading element i searches a table of
    n / 64 names. A core kind would be a vector of values and none of
    this.
  - *Two lists are not compared.* `==` refuses records, so it refuses
    lists; there is no `list.equal`.
  - *`fred.cz` and `tutor.cz` still number their own fields* (`s1`, `s2`):
    they were written before this and were not rewritten.

## Estimation (est.cz, 0.2.0; Stata's conventions from 0.2.1)

- **What is there is ols, iv (two-stage least squares) and mle.** No GMM,
  no VAR, no panel estimators (fixed effects are dummies you add, or
  demeaning you do), no limited-information estimators beyond 2SLS, no
  bootstrap. Each is a short program on what is there; none is a function.
- **No formulas; a table and names instead (0.2.3).** `ols(t, "y", ["x1",
  "x2"])` and `iv(t, "y", exog, endog, instruments)` take columns of a
  table by name, add the constant and name the coefficients. There is
  no `y ~ x1 + x2`, no interactions, no factor variables: a category is
  one 0/1 column for each level but one, which you make (a column of
  strings is refused as a regressor, saying so). `mle` has no table
  form: its likelihood is a function you write.
- **Rows with nan are refused unless you ask** (`missing = "drop"`).
  Stata drops them without being asked; here the result of a regression
  on fewer rows than it was given says so (`dropped`, `used`), and the
  default refuses with a count. With `cov = "hac"` rows are dropped only
  from the two ends: an interior gap would make neighbours of
  observations that are not. `resid` and `fitted` are for the rows used.
  A missing cluster label that is a string (`""`) is not recognized as
  missing: only nan is.
- **`mle` needs a starting point where the likelihood is finite, and
  parameters of ordinary size.** It maximizes without constraints: a
  variance is `exp` of a parameter, a probability a logistic of one, and
  `delta` brings the standard error back. A likelihood that is flat in
  some direction is refused ("does not identify parameter k"), by the
  same test that refuses a singular matrix.
- **The conventions are Stata's, and Stata has been asked once.** `ols`
  is `regress` and `newey`, `iv` is `ivregress 2sls` (with `small = true`
  for its `small`), `mle`'s "robust" is `ml`'s `vce(robust)`. They were
  taken from the manuals at 0.2.1; no session of this project has Stata.
  The owner ran `tests/stata/est_check.do` (16 regressions, 101 numbers)
  on 2026-12-17. One convention was wrong and is corrected (0.2.7): `iv`
  with clusters and `small` uses `(n - 1) / (n - k) * G / (G - 1)`, as
  `regress`, not `n / (n - k) * G / (G - 1)`. Everything else agreed.
  What that run does and does not establish:
  - That do-file read the data as float. 46 numbers agreed with est.cz
    to 1e-8 all the same; the other 55 are in
    `tests/stata/est_check_stata_float.txt`, and est.cz on the data
    rounded to float gives each to the 13 digits printed
    (`tests/ref_est.py` part 5, every run).
  - A run in doubles of all 101 has not been made. The do-file now reads
    doubles; its output, `est_check_stata.txt`, is compared whenever it
    is in the repository.
  - One data set, 60 rows, 12 clusters of 5. The version of Stata is not
    recorded. Weights, `missing = "drop"`, `wald` and `delta` are not in
    the do-file; they are checked against statsmodels, linearmodels and
    written-out formulas only.
- **Where est.cz and Stata differ on purpose.** `lags` for "hac" has a
  default, `floor(4 (n / 100)^(2/9))`; `newey` requires `lag()` and
  `ivregress`'s hac uses `n - 2` lags when given none. The first-stage F
  is the classical one whatever `cov` is. There is no LIML or GMM.
- **p-values below about 1e-300 are 0, and `wald`'s below 1e-16 are.**
  The t and normal tails are computed directly; the chi-squared and F
  tails are one minus the distribution function, which is 0 once the
  true p is under 1e-16. Ruled at 0.2.1 as fine: a p that small is
  reported as 0 by every package's display. After `iv` without `small`,
  `wald` gives the chi-squared test only, as Stata's `test` does.
- **`qr(A, "thin")` is the built-in Householder code on every backend**,
  in complex arithmetic: 0.9 s for a 100,000 x 20 matrix. `ols` on that
  matrix takes about that long.
- **`minimize`, `minimize_newton` and `minimize_box` stop at a gradient
  of 1e-8 of the starting one, not at rounding.** (0.2.2. Until then the
  tolerance was 1e-8 of `1 + |f|`: 16 of 300 likelihoods ran out of
  iterations just above it, and `1e9 + (x - 3)^2` was "converged" at its
  starting point, three away from the minimum. Until 0.2.8 it was 1e-8
  of one plus the starting norm, which a function scaled down by a
  million met while still far away.) A search started very near a
  minimum is therefore asked for more than it can deliver, and ends on
  the other exit below, converged. On 300 likelihoods that leaves the
  estimates within 2.4e-8 of statsmodels', relative. `mle` adds Newton
  steps judged by the gradient alone and gets to 4e-15. `converged` can
  also be true with the gradient above the tolerance: when no step can
  move `x` and the fall the direction promised is under rounding in `f`,
  the function is at its minimum as far as it can be evaluated. A jump in
  `f` across the path ends the search with `converged = false`, where it
  used to spend the 500 iterations. A gradient that is not finite at the
  starting point ends it at once, not converged.
- **`minimize_box` is a quasi-Newton method, and stores a matrix.** It
  keeps an n by n inverse Hessian, as `minimize` does: fine for hundreds
  of variables, not for tens of thousands. Measured (0.2.8,
  `tests/ref_optim.py` part 3, twelve seeds): 480 bounded quadratics
  with condition numbers to 1000 converge in at most 51 iterations (180
  with 20 to 40 variables and a third of them on bounds), within 7e-7 of
  the exact answer. A minimum that is flat to fourth order is found to
  1e-3, as by `minimize`.
- **`minimize_con` reads the constraints in the units you write them.**
  A constraint counts as satisfied within 1e-7, absolutely: write
  constraints whose values are of order 1. The objective's units do not
  matter since 0.2.8 (it is weighed by its gradient at the starting
  point); if that gradient is zero or not finite there, the objective is
  taken as it is. Measured (`tests/ref_optim.py` part 4, twelve seeds,
  360 quadratics and 80 portfolios against exact answers): the augmented
  Lagrangian is within 7.5e-6 in at most 389 iterations; SLSQP, on the
  NLopt build, within 3.8e-8 in at most 49.
- **A large constant on the objective costs SLSQP half its digits.**
  With 1e9 added to `f`, `f`'s value carries 1e-7 of rounding noise,
  and SLSQP judges its steps by that value: on the NLopt build
  `minimize_con` is then within 2.4e-4 at worst, and for about one
  problem in fifteen spends its 20000 evaluations and reports
  `converged = false`. The augmented Lagrangian (the default build, and
  `minimize_con_al` on any) accepts steps by the gradient there and is
  unaffected. Subtract the constant.

## Language features

- **`try` catches; it does not undo.** What the function did before it
  raised stays done: a variable it assigned keeps the new value, the random
  stream has moved on, a file it wrote is written. An interrupt is not
  caught at all. The trace keeps the first eight frames, as an error report
  does.

- **`pmap` is `map` in copies of the session, and the copies do not talk.**
  A worker returns its results and nothing else: an assignment to a
  global made inside the function is made to the worker's copy and is
  lost with it (under `map`, and in the browser, the same assignment
  stays). A result is what `map` accepts: a number, a string, or a row or
  column of them. A Record, a table or a function does not come back; a
  worker that has more to say writes a file. What follows is measured on
  a two-core Linux machine, 0.1.83.
  - *It costs something to start.* 0.3 ms for two workers in a fresh
    session, 2 to 4 ms in one holding 72 MB, and half a microsecond for each
    element beyond what `map` takes (100000 trivial calls: 3 ms in `map`,
    48 ms in `pmap`). Results come back at about half a gigabyte a
    second. Eight calls of a 3-million-step loop: 1.10 s in `map`, 0.56 s
    on two workers.
  - *The elements are dealt round, not balanced.* Worker `w` of `W` takes
    elements `w`, `w + W`, `w + 2W`, ...; a worker that finishes early
    does not take over another's. Costs that rise steadily along the array
    are shared fairly; one that repeats with period `W` falls on one
    worker.
  - *One raise ends the job*, and what the other workers had finished is
    discarded. Wrap the call in `try` to keep it.
  - *A worker's linear algebra runs on one thread* with the OpenBLAS
    backend (six inversions of a 500 x 500 matrix: 0.13 s in `map` on two
    BLAS threads, 0.07 s on two workers). With Accelerate nothing is
    set, and what it does in a worker has not been measured: the project
    has no Apple hardware, and CI runs the goldens there, not timings.
  - *A `pmap` inside a worker runs in sequence there*, on the same random
    streams: the answer is unchanged, and nothing more is started.
  - *A command a worker started with `system()` outlives it* if the job is
    stopped by a raise or an interrupt; the worker itself does not.
    `input()` and `pause()` in a worker read the session's terminal, all
    of them at once: do not.
  - *Random numbers are by position, so they are not `map`'s.* `pmap(f,
    xs)` and `map(f, xs)` agree for a function that draws nothing; for one
    that draws, `pmap` agrees with itself for every number of workers,
    and in the browser.
  - *In the browser the calls run in sequence*: there are no processes to
    start. The answer is the same and nothing is faster.
  - *No Windows build*; under WSL it is Linux.

- **A tensor is a small kind, on purpose.** Real numbers on 3 to 8 axes,
  at most 100 million of them. It can be made, indexed, sliced, added to
  one of its own shape, scaled by a number, permuted, built by `outer`
  and contracted. That is all (design entry 6: "a deliberately minimal
  algebra", and no broadcasting). In particular:
  - *No elementwise product of two tensors, no comparison, no `abs`,
    `sum` or `max` of one.* Every builtin not written for tensors refuses
    one by type. The route to all of them is a slice, which is a matrix
    (`T[1, :, :]`), or `reshape(T, 1, numel(T))`, which is every element
    in a row.
  - *Nothing with two axes is a tensor.* A slice, a contraction or an
    outer product that leaves two axes returns a matrix, one a column,
    none a number. So an array with one row or one column is a vector to
    `outer` and `contract` (one axis), and a result of two axes that
    happens to have an extent of 1 is read as a vector by the next call.
    Naming axis 2 of such an operand in `contract` has it read as the
    matrix it is; `outer` has no such door. It shows only at extents of
    1.
  - *Complex, dual and Int tensors do not exist.* The values are
    doubles. A function cannot be differentiated through a tensor; that
    is why `third` differences the Hessian (about nine digits) and is not
    exact as `grad` and `hess` are.
  - *Speed, measured (0.1.84, two cores).* `coskew` of 5000 x 30: 0.02
    s; `cokurt` of 2000 x 20: 0.02 s (NumPy's einsum: 0.15 s and 1.0 s).
    A contraction is two copies and one matrix product, so it is as fast
    as the backend's product: 60 x 60 x 60 against itself over one pair
    of axes, a result of 13 million numbers, takes 0.41 s on the
    built-in kernels and 0.11 s on OpenBLAS (NumPy's tensordot: 0.05 s);
    against a vector, 0.9 ms (NumPy: 0.04 ms). An element read in a loop
    costs 60 ns and a write 150 ns: fill a tensor by slices
    (`T[:, :, k] = A`), not by elements.
  - *A tensor is not a result of `map` or `pmap`*, nor an element of an
    array; a record holds one.

- **Reverse mode answers or declines; it does not answer differently.**
  `tapegrad(f, x)` records one evaluation of `f` and plays it back. Where
  it answers, the gradient is forward mode's to rounding (the additions
  are made in another order). It raises, and `grad` then takes the
  forward pass, when:
  - a value or a derivative along the way is not finite (forward mode
    decides what `inf * 0` is; the tape does not try);
  - `f` uses `pmap`, `dual()` or `dualeps`, hyper-duals, or another
    `tapegrad` (a tape inside a tape): so `hess` is still hyper-duals,
    one pass for each pair of variables, and there is no Hessian by
    reverse mode;
  - an operation combines derivative parts somewhere the tape was not
    taught. None is known: every builtin and operator form is run both
    ways by `tests/ref_tape.py`, and the only declines are the ones above.
    If one appears the answer is still right, and slower.
  - an error raised inside `f` is caught by a `try` inside `f` while a
    derivative was being worked out.
  What it does not do:
  - *Of linear algebra it carries `\`, `/`, `inv`, `det` and `chol`*
    (0.1.90), as forward mode does and no more: see "Derivatives pass
    through" below. A solve costs the tape an inverse.
  - *Only a matrix product is recorded whole.* Everything else is
    recorded an element at a time, 24 bytes an operation, so a likelihood
    over 20000 observations costs the tape about as much as 5 to 50
    evaluations of `f`, not the 3 a tape of whole arrays would. Measured,
    Poisson, 20000 x 100: `f` 3.9 ms, the tape 21 ms, forward mode 0.77 s
    (built-in kernels); 1.1 ms, 14 ms and 0.25 s on OpenBLAS. Below about
    8 variables forward mode is the faster, which is where `grad` draws
    its line. The tape is limited to 60 million operations (1.4 GB).
  - *A value that escapes* (`f` assigns an intermediate to a global) is a
    dual number whose eps part means nothing once the gradient is done.
  - `f` is evaluated once by the tape and once for each variable by
    forward mode; a function that prints, or draws random numbers, shows
    the difference.

- **Derivatives pass through `\`, `/`, `inv`, `det` and `chol`, and through
  no other matrix function** (0.1.90, design entry 43). In forward mode, on
  the tape and with hyper-duals; the value part of the answer is the real
  function's, to the bit.
  - *Not least squares.* `A \ b` with a matrix that is not square is
    refused when either side carries a derivative. The normal equations,
    `(A' * A) \ (A' * b)`, are square and do; they square the condition
    number, as they always did.
  - *Not the decompositions.* `eig`, `svd`, `lu`, `qr`, `schur`, and
    `pinv`, `rank`, `nullspace`, `expm`, `rcond` take real matrices only,
    and `norm` refuses a dual. So there is no derivative of an eigenvalue
    and no `expm` of a matrix of parameters.
  - *Not sparse, not complex.* A sparse matrix and a dual do not mix
    (`dense(S)` if it fits), nor do complex and dual.
  - *What it costs, measured* (two cores, 0.1.90): the log density of 300
    observations whose covariance depends on 3 parameters, by `chol` and
    a solve with the factor. `f` takes 10 ms. A forward pass, 35 ms for
    each parameter; the tape, 105 ms whatever their number; a Hessian, 81
    ms for each pair. On OpenBLAS: 4.5, 14, 65 and 29 ms. Nearly half of
    the tape's time on the built-in kernels, and three quarters on
    OpenBLAS (48 ms on both), is not linear algebra: it is the
    covariance being built an element at a time, 90000 entries (the tape
    records only a matrix product whole; above).
  - *On the tape a solve forms the inverse* of the value matrix, a
    constant the backward pass can transpose. With one right-hand side
    that is most of the cost: at n = 300 on the built-in kernels the
    inverse takes 14 ms and the solve itself 2.7. Off the tape the
    correction is a second solve, and no inverse is formed.
  - *`det` changes method with size.* Up to 4 x 4 it is expanded as the
    polynomial it is: the derivatives of an integer matrix are exact, and
    a zero is a zero. From 5 x 5 it goes by the inverse, or by the SVD
    where `rcond` is under 1e-4 or the matrix is singular, and a
    derivative that is exactly zero comes out as 1e-16 of the others. The
    SVD is slow on the built-in kernels: 0.23 s at n = 200, fifty
    inverses.
  - *Near a singular matrix the derivatives of `\` and `inv` are as good
    as the solve*, a relative error of about `eps cond`, and at one they
    are refused with it. `det`'s are good to 1e-11 of a cofactor at
    every condition number measured, a singular matrix included.
  - *`chol` reads the lower triangle*, as it does of a real matrix. What
    only the upper triangle depends on does not enter the derivative.
- **Block expressions sequence statements.** `( s1; s2; … ; expr )` is a scoped
  statement sequence whose value is the final expression — usable as a function
  body, a pipe stage, or anywhere an expression is expected, with `let` bindings
  local to the block. (Outside a block, parentheses still group a single
  expression.) `break`, `continue`, and `return` are safe anywhere inside one,
  including mid-expression: each loop records its value-stack base and a
  non-local exit releases any in-flight temporaries back to it.
- **Indexed assignment is name-targeted and bounded.** `a[i] = x` (and slices,
  gather, mask, `:`, `end`, 2-D) works with copy-on-write, but the target must be
  a plain name (`a`, not `rec.field[i]` or `a[i][j]`), indices must be in range
  (no auto-growing an array by assigning past its end), and the value is either a
  scalar (broadcast) or an array whose element count matches the selection.
- **`_` sections cannot reuse a hole.** Each `_` is a distinct positional slot;
  a single section cannot reference the same hole twice.

- **The RNG is reproducible by default.** Unlike Octave (which seeds from
  entropy), Cozy starts every session from a fixed seed, so `rand`/`randn`/
  `randi` produce the same stream until you call `rng(seed)`. This is intentional
  — reproducibility by default — but means you must reseed if you want
  different runs: `rng` takes an integer, and the clock supplies one
  (`let t = now(); rng(t.h * 3600 + t.mi * 60 + t.s)`).
- **Plotting: no per-point sizes or colors.** The plot backends draw each
  series in one style; bubble charts and per-point color maps would need
  backend changes and are not built.
  `packages/scatter.cz` covers plain scatter via `style = "points"`.
- **String patterns are literal.** `contains`, `strfind`, `startswith`,
  `endswith`, `strsplit` and `strrep` match the characters given. There
  are no regular expressions, no wildcards and no case-insensitive forms
  (`lower` both sides first).
- **Nothing holds records but a record.** A record's fields can be read
  and set by name (`getfield`, `setfield`, which also adds a field; there
  is no way to remove one), and a record can hold records. But an array
  holds numbers, strings, dates and Bools: `[{a = 1}, {a = 2}]` is refused,
  and `map` and `pmap` cannot return a record for each element. A list of
  fitted models is `list.of(m1, m2)` from the list package (0.2.21, below),
  which is itself a record; there is no list in the language.

## Sessions retain every line's parse arena — RESOLVED 0.0.38 (entry 11)

Fixed: the compiler flags lines whose compiled output borrows source
pointers (closures via chunk->src; record literals and fan-out records via
non-owning keys), and sessions retain arena+src only for those; the env
now OWNS its binding names (copied at define, freed at every drop site),
so plain lets no longer pin their line. Measured: 2000 closure-free evals
peak at 2.6 MB where they peaked at 110 MB. The stress plateau bound is
enforcing. Historical entry below, kept for the record.

## (historical) Sessions retain every line's parse arena (found 0.0.35)

Closures point into their chunk's source, so the REPL retains each line's
arena and source for the life of the session — unconditionally, including
lines that created no closure. Cost: ~50 KB per eval; a 2000-eval session
peaks above 100 MB. Harmless for normal interactive use, real for very
long sessions and the workbench server. The fix (docket entry 11): free
the arena when compilation produced no closure, or refcount chunks so
retention follows actual references. The stress suite's long-session tier
reports the growth and will enforce a plateau once the fix lands.

## Workbench BLAS calls on Apple Silicon: an old measurement that can no longer be checked

0.0.46-48, on the owner's Apple Silicon machine (tic/toc inside the
process, so HTTP excluded): workbench gemm/inv trailed the terminal REPL
by a roughly fixed 12-19 ms per call (2.1x at gemm n=1000, 1.18x at
n=2000). Per-thread QoS (0.0.47) and dispatch onto the USER_INTERACTIVE
queue (0.0.48) changed nothing; the leading hypothesis was cold-start of
Accelerate's thread pool in a daemon-shaped process that sat idle between
commands.

That design is gone. Since 0.1.52 the workbench does not evaluate in a
daemon: it runs the ordinary REPL (the code `./cozy` runs) on a
pseudo-terminal, so a workbench calculation and a terminal calculation are
the same process doing the same thing. If the cold-start hypothesis was
right, the gap went with the daemon.

It cannot be confirmed: the project no longer has Apple hardware, and
shared CI runners are too noisy to resolve a 12-19 ms difference. macOS
support is verified by CI only (the macos job runs the full suite with
Accelerate and NLopt on every pull request), which proves correctness, not
timings. Status: UNVERIFIED, presumed fixed by the 0.1.52 redesign. The
terminal remains the surface to benchmark on. Whoever next has a Mac:
`tic(); A * B; toc()` at n=1000, workbench vs terminal, settles it.

## Scalar loops are interpreted (measured 0.1.39)

Until 0.1.39 every variable except a parameter was found by name at run
time, and a million passes of `s = s + i * i` took about 0.09 s. Locals
are frame slots now (design entry 26) and the same loop takes about
0.055 s: a little under twice CPython, a tenth of Octave. What remains is
the interpreter itself: about fifteen machine instructions of dispatch
per bytecode, and values of 40 bytes copied whole. (A global costs a
little more than a local; since 0.1.40 each use remembers where it found
the name.) Array code does not pay any of
this (the loop is inside the kernel), which is where numerical work
belongs in this language. `sum[k = 1:n]` and `map` cost about as much
per element as a pass of a loop since 0.1.42 (they used to start a run
of the VM for each element); `fzero`, `integral` and the optimisers
still start one for each evaluation of your function, about 100 ns.
Such runs nest on the C stack when your function calls one of them in
turn: about 1,100 deep with an eight-megabyte stack (200 in the
browser), then "maximum call depth exceeded". A reduction written with
its index does not nest this way since 0.1.44, unless its body returns
or assigns a local of the function around it.
Status: DOCUMENTED COST.

## Nowcasting has no daily model (0.1.59)

`nowcast.cz` models at a weekly or monthly base; daily series enter
averaged to weeks (or months). A daily base is possible in principle —
the calendar weights generalize — but a month of days by Mariano and
Murasawa's weights is about 60 measurement lags and a quarter about 180,
and one EM step then takes one to nine seconds natively on ten years of
data: minutes for an estimate. Weekly averages keep the signal the factor
needs (weekly activity indexes are built the same way). The fix, if it is
ever wanted, is a cheaper aggregation for long windows — cumulator states
instead of measurement lags — not a bigger lag budget.

