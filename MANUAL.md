# The Cozy Manual

![Cozy](brand/cozy-logo.png)

*A small functional array language — user manual for the language, the REPL, and
the tools.*

This manual covers Cozy as implemented: every example below was executed
against the interpreter and shows its actual output. For a quick pitch and build
instructions see the [README](README.md); for the honest list of sharp edges see
[KNOWN_LIMITATIONS](KNOWN_LIMITATIONS.md).

## Contents

1. [Getting started](#1-getting-started)
2. [The REPL](#2-the-repl)
3. [Values and types](#3-values-and-types)
4. [Operators and expressions](#4-operators-and-expressions)
5. [Variables and scope](#5-variables-and-scope)
6. [Control flow](#6-control-flow)
7. [Functions](#7-functions)
8. [Arrays and matrices](#8-arrays-and-matrices)
9. [Linear algebra](#9-linear-algebra)
10. [Complex numbers](#10-complex-numbers)
— [Dual numbers and exact derivatives](#10b-dual-numbers-and-exact-derivatives)
11. [Special functions and statistics](#11-special-functions-and-statistics)
12. [Random numbers](#12-random-numbers)
13. [Plotting](#13-plotting)
14. [Data files](#14-data-files)
15. [Output and formatting](#15-output-and-formatting)
16. [Scripts and tools](#16-scripts-and-tools)
— [The window: `cozy --cute`](#the-window-cozy---cute)
— [Editors](#editors)
17. [Builtin reference](#17-builtin-reference)
18. [Grammar summary](#18-grammar-summary)

---

## 1. Getting started

Build (a C23 compiler and `libm`, nothing else — see the README for macOS
notes; on Windows, Cozy runs under WSL as the Linux program, and the
README has the commands):

```sh
make -j$(nproc)   # ./cozy, the REPL (parallel; plain 'make' works too)
make test         # golden suite + codegen goldens
```

The banner shows the version, when the binary was built, and when the
session started. `cozy --version` prints the same from the command line.
Start the REPL and type an expression; its value echoes back:

```
cozy> 2 + 3 * 4
14
cozy> [1, 2; 3, 4] * [5; 6]
[ 17
   39 ]
```

A trailing `;` evaluates a statement but suppresses the echo. `#` and `%` both
start a comment that runs to end of line. Ctrl-D exits; Ctrl-C cancels the
current input.

## 2. The REPL

The interactive shell adds conveniences on top of the language. None of them
apply to scripts — they are REPL features.

**New to Cozy? Type `tutor`.** Sixteen short lessons — arithmetic and
`ans`, names, arrays and matrices, linear algebra, functions, pipes, the
blackboard notation (`sum[k = 1:n]`, `where`, chained comparisons), control
flow, records and packages, missing data, complex and dual numbers,
randomness, text and dates and tables, the solvers, finding your way, and
why the language is built the way it is. Like vimtutor, it runs at the
ordinary prompt: you type what a step asks, with the real line editor and
the real error messages, and the tutor checks what you typed and what it
gave, says so, and moves on. While it runs, `hint` nudges (twice: the
answer), `skip`, `back`, `again` and `lessons` do what they say, and a bare
Enter turns a page. `tutor off` leaves; `tutor` carries on where you
stopped (the place is kept in `~/.cozy_tutor`), `tutor 7` opens lesson 7,
`tutor restart` starts over. It works in the browser playground too. The
lessons are a package, `packages/tutor.cz`, and the test suite plays every
one of them with its answer, so the tutor cannot fall out of step with the
language.

**Commands** (typed bare, not as function calls):

| Command | Effect |
|---|---|
| `help` / `help(x)` / `help("name")` | catalogue of all builtins / details plus usage examples for one function, or the fields of a record / the same, asked by name |
| `who` | your variables, with type and shape; `who("records")`, `who("functions")`, `who("vars")`, add `"sorted"` |
| `whov` / `whof` / `whor` / `whos` | shorthands: vars, functions, records, everything-sorted |
| `version` | the interpreter version, as a string |
| `clear()` / `clear("a", ...)` | remove all user variables / the named ones (builtins are safe) |
| `keep("a", ...)` | remove all user variables *except* the named ones (the complement of `clear`) |
| `mem` | workspace size and peak process memory |
| `format …` | number display: `format("fixed", 2)`, `format(8)` (significant), `format long`, `format` to show |
| `pretty on\|off` | aligned multi-line matrix display (default on in the REPL) |
| `manual [doc]` | page a rendered document: `manual`, `manual packages`, `manual changelog`, `manual lessons`, `manual design` |
| `TAB` | complete builtins, your names, and keywords; inside a `"quoted string"` it completes file paths |
| `more on\|off` | page long output through `$PAGER` (default off) |
| `!cmd` | run a shell command (`!ls`, `!git status`) |
| `dis(f)` | disassemble a function's bytecode |

`keep` names what survives; everything else goes, standard library
untouched:

```
cozy> let rate = 0.0575; let n = 360; let scratch = 99; let tmp = [1, 2, 3];
cozy> keep("rate", "n"); who
  rate         float      = 0.0575
  n            int        = 360
```


Every builtin's help includes executable examples with their actual output —
the examples are machine-verified against the interpreter, like this manual:

```
cozy> help(median)
  median(A) | median(A, dim) | median(..., "omit")
      median of all elements, or along a dimension: dim 1 works down each column and gives a row, dim 2 works across each row and gives a column. nan is missing data and propagates; "omit" (always the last argument) skips it
      builtin, 1 to 3 arguments
      e.g.  median([1, 2, 3, 4])              % 2.5
            median([1, 9; 2, 5; 6, 7], 1)     % [2, 7]
            median([1, 9; 2, 5; 6, 7], 2)     % [5; 3.5; 6.5]
            median([1, nan, 3], "omit")       % 2
            median([1, nan; 2, 5; 6, 7], 1, "omit")  % [2, 6]
```

When you know what you want but not what it is called, `lookfor` searches by
description: the builtins, every package function (loaded or not — it says
which package to `load`), and the text of the manual, the book and the
packages guide, section by section. Several words must all appear.

```
cozy> lookfor("kalman")
  builtins — help(name) for the forms and examples
    ksmooth        simultaneous Kalman smoother: solves J X = h for the state path of {F, Q, H = [H0,…
  books — read with: manual, manual book, manual packages
    manual         State space: the Kalman smoother
    manual         2. The REPL
    manual         Linear algebra
    packages       15. nowcast.cz — nowcasting with a mixed-frequency factor model
```

At the prompt the words can go bare: `lookfor robust standard errors`.

**Autocall.** A bare name that is a zero-argument builtin or closure is called:
`who`, `help`, `rand` work without parentheses, and so does your own `let f =
fn -> 42; f`.

**Line editing.** The prompt is a full line editor (isocline, built in): the
usual Emacs keys (Ctrl-A/E, Ctrl-K/U/W, Alt-B/F, arrows), history with
up/down and Ctrl-R search (persisted to `~/.cozy_history`; a multi-line entry
is one item), Tab completion on builtin and variable names — and on file
names inside a string, so `load("tests/da` Tab works — and matching
brackets highlighted. Ctrl-C abandons the entry (or stops a running
computation), Ctrl-D on an empty line exits. `input()` is edited the same
way. Multi-line constructs continue with a `     ...>` prompt until the
`end` arrives.

**Display defaults.** The REPL prints matrices as aligned blocks (`pretty on`)
and numbers in a terse 6-significant-digit format; both are configurable — see
[Output and formatting](#13-output-and-formatting).

**The working directory.** `pwd`, `cd("dir")`, and `ls` are ordinary
builtins, so they work bare at the prompt (shell muscle memory intact) *and*
as values: `ls` returns a string array you can pipe, and `cd` actually
changes the interpreter's directory — which `!cd` cannot (the shell escape
runs in a child process). Globs work: `ls("*.cz")`. Flags belong to the
shell escape: `!ls -la`.

```
cozy> ls("packages")
["astro.cz"; "autodiff.cz"; "demo.cz"; "dist.cz"; "dsge.cz"; "est.cz"; "finance.cz"; "fred.cz"; "list.cz"; "nowcast.cz"; "ode.cz"; "optim.cz"; "phys.cz"; "poly.cz"; "rmt.cz"; "scatter.cz"; "set.cz"; "sparselin.cz"; "symb.cz"; "table.cz"; "ts.cz"; "tutor.cz"]
cozy> cd("packages");
cozy> load("dist.cz"); norm.cdf(0, 0, 1)
0.5
cozy> cd("..");
```

**`ans` — the last value you saw and didn't name.** Every echoed
expression statement rebinds `ans`; `let` statements don't (their result has
a name), semicolon-suppressed statements don't, and `load()`ed files don't
(they don't echo; a script you `run` does echo, so it sets `ans` as typing
it would). One rule: *if a value printed without a name, it's in
`ans`* — the screen is the spec. `ans` is an ordinary global: it shows in
`who`, `clear("ans")` removes it, and a `let ans = ...` of your own is legal
and simply gets overwritten by your next anonymous result.

```
cozy> 3 + 4
7
cozy> ans * 2
14
cozy> sqrt(ans)
3.74166
cozy> let named = ans
3.74166
cozy> 9 * 9
81
cozy> let x = 1
1
cozy> ans
81
cozy> ans + 100;
cozy> ans
81
cozy> s * 2 where s = 50
100
cozy> ans
100
cozy> who
  ans          int        = 100
  named        float      = 3.74166
  x            int        = 1
```

Note the quiet guarantees in that transcript: `ans` survived both the
`let` and the suppressed statement — it can never hold something you didn't
see — and a `where`-qualified expression sets it like any other, because a
where clause is an anonymous expression, not a named binding. This differs from Octave, where `3 + 4;` sets `ans` silently and
scripts clobber it as a side effect.

## 3. Values and types

**Identifiers** are `[A-Za-z_]` plus any UTF-8 byte above ASCII, then
digits too — so Greek reads naturally: `let α = 0.05`, `let θ = [1; 2]`,
`{μ = 1, σ = 2}.σ`, `minimize(ℓ, θ0)`. Names compare by *bytes*: two
visually identical characters in different Unicode normalizations are
different names (type your α one way). Keywords stay ASCII.

Cozy has thirteen value kinds. The scalar kinds:

| Type | Literals | Notes |
|---|---|---|
| `Int` | `42`, `-7` | 64-bit signed, exact; overflow PROMOTES to Float (3^84 is 1.19725e+40, not a wrapped integer) |
| `Float` | `3.14`, `1e-9`, `2.5e3` | IEEE double |
| `Bool` | `true`, `false` | distinct from numbers: `1 == true` is an error |
| `Complex` | `2i`, `1 + 3i`, `2.5i` | double re/im pair |
| `Dual` | `dual(2, 3)`, prints `2+3eps` | value + derivative pair, `eps^2 = 0`; see the dual numbers section |
| `HDual` | `hdual(3, 1, 1)`, prints `3+1eps1+1eps2+0eps12` | hyper-dual: two nilpotent directions whose product survives, so one pass carries an exact second derivative in the `eps12` slot; `hdual12` reads it — the engine under `hess` and `minimize_newton` |
| `Date` | `date("2024-03-15")`, prints `2024-03-15` | a calendar date: days since 1970-01-01 UTC in a double (fractional time-of-day); strict algebra — `Date + number` is a Date, `Date - Date` is days, anything else errors; `readtable` auto-types ISO columns |
| `String` | `"hello"` | byte strings: `+` concatenates, comparisons are lexicographic, `s[i]`/`s[a:b]` index bytes (see the Strings section) |
| `Null` | `null` | the "no value" value; a suppressed or valueless statement yields it |

And the compound kinds: `Array` (the 2-D numeric matrix — every array is
rows x cols; a scalar is *not* a 1x1 array — `scalar(x)` crosses over), `Record` (`{x = 1, y = 2}`, fields
via `.x`), `Function` (builtins and closures), `Sparse` (CSR sparse
matrices — see the sparse matrices section), and `Tensor` (reals on three
to eight axes — see the tensors section).

The type discipline is strict rather than coercive: `Bool` does not silently
become a number in arithmetic or comparison (`1 == true` errors), and mixing
`Bool` with numerics in an array literal, or assigning one into an array of
the other, is an error. The one deliberate blur:
`Int` and `Float` compare and combine freely (`5 == 5.0` is `true`), and `/`
always produces a `Float` (`4 / 2` is `2.0`).

Where a kind must change, a function says so — the explicit crossings:
`int(x)` and `float(x)` between the numeric kinds and from `Bool`,
`scalar(x)` from a 1x1 array, `dense(S)` from a sparse matrix, `dualval(x)`
from a dual, `num(s)` and `str(x)` to and from strings.

`int` is the one you meet first. Dimensions and indices must be `Int`, and
`/`, `floor`, `ceil`, `round` and `trunc` all give a `Float`, so half of an
even number is not yet a dimension. The error names the way out, and `int`
never rounds — a `Float` that is not whole is refused, because only you know
which of the four rounding functions was meant:

```
cozy> let n = 6;
cozy> zeros(n / 2, 1)
error: dimensions must be Int — int(x) makes an Int of a whole Float
cozy> zeros(int(n / 2), 1)'
[0, 0, 0]
cozy> int(7 / 2)
error: int: 3.5 is not a whole number — floor, ceil, round or trunc makes one
cozy> int(floor(7 / 2))
3
```

`float` turns a condition into a number, which is how a dummy variable is
made; `int` does the same when a count is wanted. Arithmetic on the `Bool`
itself is refused:

```
cozy> let x = [3.5; 1; 2];
cozy> x .* (x > 1.5)
error: arithmetic on non-numbers (Float, Bool): float(x) makes numbers of a mask
cozy> x .* float(x > 1.5)
[3.5; 0; 2]
cozy> [ones(3, 1), float(x > 1.5)]
[1, 1; 1, 0; 1, 1]
cozy> int(x > 1.5)'
[1, 0, 1]
```

The rule for a mask has three parts. `sum`, `mean` and `cumsum` count it.
What returns masks or positions takes it as a mask: `any`, `all`, `find`,
`nnz`, `sort`, `order`, `argmax`, `pick`, indexing, and `min` and `max` of a
mask by itself. Everything else that wants numbers refuses it and names
`float`:

```
cozy> let x = [3.5; 1; 2];
cozy> let m = x > 1.5;
cozy> [sum(m), mean(m)]
[2, 0.666667]
cozy> [max(m), any(m), all(m)]
[true, true, false]
cozy> var(m)
error: var: expected numbers, got Bool (float(x) makes numbers of a mask)
cozy> var(float(m))
0.333333
cozy> x' * m
error: matrix product: expected numbers, got Bool (float(x) makes numbers of a mask)
cozy> x' * float(m)
[5.5]
```

Two masks compare with `==` and `!=`, and the answer is a mask; `!=` is
the exclusive or. A mask against numbers is a mix, and is refused:

```
cozy> let x = [3.5; 1; 2];
cozy> let m = x > 1.5;
cozy> (m == [true; true; false])'
[true, false, false]
cozy> (m != (x > 3))'
[false, false, true]
cozy> m == 1
error: comparison on non-numbers (Bool, Int): float(x) makes numbers of a mask
```

Floating point behaves like floating point:

```
cozy> 0.1 + 0.2 == 0.3
false
cozy> 5 / 0
inf
```

Division by zero yields `inf`/`nan` rather than an error — test with
`isfinite`/`isnan` where it matters.

`nan` also stands for a missing value, and it is treated the same way
everywhere: **it propagates**. Arithmetic with a `nan` is `nan`; so are
`min` and `max` of a `nan` and anything else, on either side, and `median`
or `quantile` of data that contains one. A `nan` is never a reason to go
complex (`sqrt(nan)` is `nan`, not a complex number), and `sort` puts
`nan`s last. To leave the missing values out instead, say so: `"omit"` on
`sum`, `mean`, `var`, `std`, `median`, `quantile`, `min`, `max`, `sumsq` and
`demean`, or the mask `x[!isnan(x)]`. `"omit"` is always the last argument,
and it works along a dimension too: `mean(X, 1, "omit")` is each column's
mean over the values that column has. A column with nothing left is itself
missing (`nan`; its `sum` is 0).

```
cozy> max([3, nan, 4])
nan
cozy> max([3, nan, 4], "omit")
4
cozy> sort([3, nan, 1])
[1, 3, nan]
```

### What a value is: `kind` and `elt`

Kinds are strict: an operator refuses the kinds it does not take, and says
which it got. Code written for more than one kind asks first. `kind(x)`
gives the name of what `x` is, the same name the error messages use:

```
cozy> kind(2)
"Int"
cozy> kind(2.0)
"Float"
cozy> kind([2, 3])
"Array"
cozy> kind("two")
"String"
cozy> kind({a = 2})
"Record"
cozy> kind(speye(3))
"Sparse"
```

The names are `"Int"`, `"Float"`, `"Bool"`, `"String"`, `"Complex"`,
`"Date"`, `"Dual"`, `"HDual"`, `"Null"`, `"Array"`, `"Sparse"`, `"Tensor"`,
`"Record"`, `"Closure"` (a function written in Cozy) and `"Builtin"`.
An array is an `"Array"` whatever it holds, and a 1x1 array is one too.
`elt(A)` says what it holds:

```
cozy> elt([2, 3])
"Int"
cozy> elt([2, 3.5])
"Float"
cozy> elt(["a"; "b"])
"String"
cozy> elt([2, 3] > 2)
"Bool"
cozy> elt(zeros(0, 1))
"Float"
cozy> elt("a")
"String"
```

An empty array still knows what it is made of. A sparse matrix holds
`"Float"` or `"Complex"`, a tensor `"Float"`. Of a value that is none of
the three, `elt(x)` is `kind(x)`: so `elt(x) == "String"` is true of a
string and of an array of strings, which is the question a function that
takes either wants answered. Both functions answer for every value and
neither raises. The answers are strings, to compare and to branch on:

```
cozy> let isnum = fn x -> any(elt(x) == ["Int"; "Float"; "Complex"]);
cozy> [isnum(3), isnum([1.5, 2]), isnum("3"), isnum([true])]
[true, true, false, false]
cozy> let what = fn x -> if kind(x) == "Array" then elt(x) + "s" else kind(x) end;
cozy> what(["a"; "b"])
"Strings"
cozy> what(7)
"Int"
```

## 4. Operators and expressions

From loosest to tightest binding:

| Level | Operators | Notes |
|---|---|---|
| pipe | `\|>` `\|>>` `~>` | left-assoc; see [Functions](#7-functions) |
| logical or | `\|\|` | short-circuit |
| logical and | `&&` | short-circuit |
| elementwise or | `\|` | on logicals/arrays |
| elementwise and | `&` | on logicals/arrays |
| comparison | `== ~= < <= > >=` | elementwise on arrays -> logical array |

**Chained comparisons.** Relational operators chain the way mathematics
writes them: `a < b < c` means `a < b` **and** `b < c`, with the middle
term evaluated exactly once. Chains must run in one direction — `{<, <=}`,
`{>, >=}`, or all `==`; mixing directions is a parse error (write
`(a < b) & (b > c)` for that), and `!=` never chains, because `a != b != c`
would not mean "all distinct". The conjunction is the elementwise `&`, so a
chain over an array is a mask — counting draws in a band is one `sum`:

```
cozy> 0 <= 0.5 < 1
true
cozy> let z = [-1, 0.5, 0.8, 3]; sum(0 < z < 1)
2
cozy> rng(1); sum(-1.96 < randn(1, 100) < 1.96) >= 90
true
```

| range | `a:b`, `a:step:b` | inclusive; float steps fine |
| additive | `+ -` | |
| multiplicative | `* / .* ./ \ .\` | `*` is the **matrix** product on matrices; `.*` elementwise; `\` left division (solve) |
| unary | `- ! ~` | binds looser than `^`: `-2^2` is `-4` |
| power | `^ .^` | right-assoc: `2^3^2` is `512`; `^` on a square matrix is the matrix power; a negative base with a fractional exponent is complex (`(-8)^(1/3)`) |
| postfix | `'` `.'` `f(x)` `a[i]` `.field` | `'` is **conjugate** transpose, `.'` plain |

The `.`-prefixed operators are the elementwise family, exactly as in Octave:

```
cozy> [1, 2, 3] .* [4, 5, 6]
[4, 10, 18]
cozy> 2 .^ [1, 2, 3]
[2, 4, 8]
cozy> [1i, 2]'          # conjugate transpose
[  -1i
  2+0i ]
```

Scalars broadcast against arrays in every elementwise operation (`[1, 2] + 1`
is `[2, 3]`); two arrays must agree in shape exactly. To combine a matrix with
a row or a column, say so: `tile(v, A)` stretches `v` to `A`'s shape.

```
cozy> let X = [1, 2; 3, 4; 5, 6];
cozy> X - tile(mean(X, 1), X)          # demean the columns
[ -2  -2
   0   0
   2   2 ]
cozy> X .* tile([1; 10; 100], X)       # weight the rows
[   1    2
   30   40
  500  600 ]
cozy> X - mean(X, 1)
error: shape mismatch: 3x2 vs 1x2 — only scalars broadcast: stretch the row or column with tile(v, A)
```

`tile` takes a scalar, a row as wide as `A` or a column as tall, and nothing
else: a vector lying the wrong way is an error that says so, never a guess.
(`repmat(A, m, n)` is the general form, m-by-n copies of anything; and for
this particular job there is `demean(X, 1)`.)

A matrix product is always a matrix. An inner product or a quadratic form is
therefore a 1x1 array, not a scalar, and a 1x1 array does not broadcast.
`scalar(x)` is the explicit crossing:

```
cozy> let u = [1; 2; 3];
cozy> u' * u
[14]
cozy> (u' * u) * eye(2)
error: matmul inner dimensions disagree: 1x1 * 2x2 — a 1x1 array is not a scalar: wrap it in scalar()
cozy> scalar(u' * u) * eye(2)
[ 14   0
   0  14 ]
```

The product stays a matrix on purpose: with a single regressor `X' * X` is
1x1, and `inv`, `diag` and `chol` go on accepting it. `scalar` raises on any
other shape, and `dot(u, u)` gives the scalar directly.

## 5. Variables and scope

`let name = value` is the binding **statement**: at the top level it creates a
global; inside a loop body or block it creates a local scoped to that construct.
A bare `name = value` (no `let`) is **assignment**: it walks outward through the
enclosing scopes and updates the nearest existing `name` — this is how a loop
body updates an accumulator defined outside it.

`let name = value in body` is the binding **expression**: `name` is visible only
in `body`, and the whole thing evaluates to `body`. Bindings nest and shadow:

```
cozy> let a = 1 in a + (let a = 100 in a) + a
102
```

## 6. Control flow

`if` is an expression:

```
cozy> let x = 5; if x > 3 then "big" else "small" end
"big"
```

The `else` branch is optional; if the condition is false and there is no
`else`, the result is `null`. Conditions must be `Bool` — a number is not a
condition.

Loops are statements (they yield `null`):

```
cozy> let s = 0; for i = 1:10 do s = s + i end; s
55
cozy> let n = 1; while n < 100 do n = n * 2 end; n
128
```

`break` leaves the nearest loop, `continue` skips to its next iteration, and
`return [value]` exits the enclosing function. All three are safe anywhere —
including mid-expression (`acc + (if bad then continue else v end)`): the VM
restores the loop's stack state on a non-local exit.

**Block expressions** sequence statements inside parentheses; the value is the
final expression, and `let` bindings are local to the block:

```
cozy> (let x = 3; let y = 4; sqrt(x*x + y*y))
5
cozy> (let q = 7; q); q
error: undefined name 'q'          % block locals do not leak
```

This is the natural shape for a multi-step function body.

### `elseif` (since 2.19)

Chains share a single closing `end`; each condition is tried in order:

```
cozy> if 1 > 2 then "a" elseif 3 > 2 then "c" else "d" end
"c"
cozy> let sign_ = fn x -> if x < 0 then -1 elseif x == 0 then 0 else 1 end
<fn/1>
cozy> [sign_(-7), sign_(0), sign_(4)]
[-1, 0, 1]
```

## 7. Functions

`fn params -> expr` is a lambda; its body is one expression (use a block
expression or `let … in` for multiple steps). Functions are values: bind them,
pass them, return them.

```
cozy> let f = fn x -> x ^ 2 + 1; f(3)
10
cozy> let add = fn a -> fn b -> a + b; add(2)(5)   # currying
7
cozy> let g = fn x -> (let s = x * x; s + 1); g(4)
17
```

Closures capture by value at creation. Recursion works through the function's
own name.

**Sections.** A parenthesised expression containing `_` becomes a lambda; each
`_` is a fresh parameter, left to right: `(_ + 1)` is `fn x -> x + 1`,
`(_ * _)` takes two arguments.

**map.** `map(f, A)` applies `f` elementwise: `map((_ * 10), [1, 2, 3])` is
`[10, 20, 30]`. The answer has the shape of `A`. When `f` returns a row or
a column for each element, each becomes one row of the answer — `n`
elements and `m` values each make an `n` x `m` matrix:

```
cozy> map(fn x -> [x, x^2], [1, 2, 3])
[ 1  1
  2  4
  3  9 ]
```

**The pipe.** `x |> rhs` feeds a value forward. If `rhs` mentions `@`, the pipe
binds `@` to `x` and evaluates `rhs`; if `rhs` is a bare callable, the pipe
applies it:

```
cozy> [1, 2, 3, 4] |> sum(@) |> sqrt
3.16228
cozy> 5 |> @ + 1
6
cozy> 9 |> sqrt              # bare callable: sqrt(9)
3
```

**Index-bound reductions.** Sigma notation, executable: `f[k = R] E`
applies any callable `f` to the body `E` evaluated at each `k` in `R` —
sugar for `R ~> (fn k -> E) |> f`, so `sum`, `prod`, `max`, `mean`, or your
own function all reduce. The binder is scoped to the body; the body binds
loose, exactly like a `fn` body, so `sum[k = 1:3] k + 1` sums `k + 1`
per term — parenthesize the reduction to operate on its result, and
likewise to qualify the range with a `where`:
`(sum[k = 1:n] k ^ 2) where n = 3`.

```
cozy> sum[k = 1:100] 1 / k ^ 2
1.63498
cozy> pi ^ 2 / 6
1.64493
cozy> let q = [0.1, 0.2, 0.15]; prod[j = 1:3] (1 - q[j])
0.612
cozy> sum[i = 1:4] sum[j = 1:4] (i == j)
4
```

**Where clauses.** Any expression can name its constants after the fact, the
way mathematics writes them: `expr where a = 1, b = -3`. Bindings are
sequential (later ones may use earlier ones — not vice versa), scoped to that
one expression (they never leak, and they shadow without damaging outer
names), and the clause binds looser than everything else in the expression,
so a whole pipeline can be qualified at its end. It is pure sugar for a
`let..in` chain. The former `where(...)` builtin is now `find(mask)` (indices
of true) and `pick(mask, a, b)` (elementwise select).

```
cozy> let y = a * x ^ 2 + b * x + c where a = 1, b = -3, c = 2, x = 4
6
cozy> sqrt(h) where hs = 3, h = hs + 1
2
cozy> 1:n ~> (@ ^ 2) |> sum where n = 5
55
cozy> b
```

Pipes chain left to right, which reads as a data-flow pipeline.

**The elementwise pipe `~>`.** Where `|>` feeds the *whole* value, `~>` feeds
each *element*: `x ~> f` is `map(f, x)`. The same right-hand-side rules apply,
with one deliberate twist: under `~>`, `@` binds the **element**, not the whole
array. The operator extends the whole-vs-elementwise distinction
(`*` vs `.*`) to pipelines. (In Neutrino, Cozy's ancestor, it was said the
elementwise pipe oscillates; the pun retires with the name — the operator
does not.) `~>` always means the map primitive itself, so
shadowing the name `map` cannot change what the operator does.

```
cozy> [0.5, 1.5, 2.5] ~> (@ * 2) ~> floor
[1, 3, 5]
cozy> 1:5 ~> (@ ^ 2) |> sum
55
cozy> [1, 2, 3] ~> (fn x -> x * 10)
[10, 20, 30]
```

**The tee pipe `|>>`.** Exactly `|>`, but the value flowing through is printed
(echo style) before being passed on — pipeline debugging without dismantling
the pipeline. Swap `|>` for `|>>` at the stage you want to watch, then swap
back:

```
cozy> [3, 1, 4, 1, 5] |>> sort |>> unique |> length
[3, 1, 4, 1, 5]
[1, 1, 3, 4, 5]
4
```

**Fan-out.** When the right-hand side of `|>` (or `|>>`) is a record literal,
each field's callable is applied to the piped value, and the result is a
record of results with the same keys — a `describe()` composed from syntax:

```
cozy> [2.1, 3.7, 1.4, 5.0] |> {n = length, mu = mean, sd = std, top = max}
{n = 4, mu = 3.05, sd = 1.61761, top = 5}
```

Fan-out is one level deep and whole-value only (`~>` into a record is an
error). A non-callable field is a type error, and `@` inside the fan-out
record is rejected: each field already receives the piped value as its
argument.


### Default parameter values

Trailing parameters may carry defaults — `fn x, tol = 1e-8 -> ...` —
evaluated at call time, left to right, inside the function's own scope,
so a later default may reference any earlier parameter. An absent
argument takes its default; so does an explicit `null`, which lets a
call skip a middle parameter while supplying a later one. A function
with defaults reports its arity as a range (`<fn/1..3>`), and calling
outside the range names the range in the error.

```
cozy> let bisect = fn f, a, b, tol = 1e-10 -> fzero(f, a, b)
<fn/3..4>
cozy> let root = fn f, a, b, tol = 1e-10, verbose = false -> fzero(f, a, b)
<fn/3..5>
cozy> root
<fn/3..5>
cozy> let g = fn a, b = a * 2, c = a + b -> [a; b; c]
<fn/1..3>
cozy> g(10)'
[10, 20, 30]
cozy> g(10, null, 99)'
[10, 20, 99]
```

### Help for your own functions

`help(f)` on a function you or a package defined shows its signature
(taken from the code, defaults included), the comment block written
directly above its `let` as the description, and that block's `e.g.`
lines as examples — the same shape builtin help has. `help(pkg)` lists
a loaded package's functions with their first line. The package guide states the docstring law and
how the suite verifies every package example.

**With or without quotes.** `help(name)` and `help("name")` are the
same: a name written bare inside `help(...)` is looked up, not evaluated
(0.1.56). So `help(dist)` lists a package, `help(tic)` describes `tic`
instead of starting the timer, and a name that is not defined gets an
answer rather than an error — including, for a package not yet loaded,
how to load it. A record lists its fields, one line each — so a record
used as a namespace shows what it offers — and a dotted name is a path
into a record, quoted or not. Inside a function, `help(x)` on a local
variable or parameter describes its value. A package's function is shown
under the name you call it by (`norm.cdf`), which is also the name an
error's trace gives it, with its file and line. At the prompt the
parentheses can go too: `help norm.cdf`, `help dist`, and likewise
`who dist`.

```
cozy> help(dist)
  'dist' is a package that is not loaded: load("dist"), then help(dist)
cozy> help(tic)
  tic
      start the wall-clock timer (monotonic)
      builtin, 0 arguments
      e.g.  tic                               % starts the timer
cozy> load("packages/dist.cz")
cozy> help(norm)
  norm — a record of 5 functions
    norm.pdf         normal density at x.
    norm.cdf         normal distribution function.
    norm.inv         normal quantile (the inverse CDF), 0 < p < 1.
    norm.rand        a column of n normal draws (seeded by rng).
    norm.logpdf      ln of the normal density; -inf if sigma <= 0.
  help(norm.pdf) or help("norm.pdf") for any one of them
cozy> help("norm.cdf")
  norm.cdf(x, mu, sigma)
      normal distribution function.
      package function, 3 arguments  (packages/dist.cz)
      e.g.  norm.cdf(1.96, 0, 1)                 % 0.975002
cozy> help("norm.nope")
  'norm' has no field 'nope' (help on the record lists its fields)
```

```
cozy> let sq = fn x, p = 2 -> x^p
<fn/1..2>
cozy> help(sq)
  sq(x, p = 2)
      your function, 1 to 2 arguments
```

Write a comment block directly above a `let` in a file you load and it
becomes the description; an `e.g.` line becomes the example (`data/cube.cz`
ships as the smallest demonstration):

```
% cube(x): x to the third power.
% e.g. cube(2)   %= 8
let cube = fn x -> x^3
```

```
cozy> load("data/cube.cz")
cozy> help(cube)
  cube(x)
      x to the third power.
      package function, 1 argument  (data/cube.cz)
      e.g.  cube(2)   % 8
```

### When something goes wrong

A runtime error names the whole call chain, innermost frame first —
captured at the moment of the error, so errors raised inside closures
that optimizers or `map` re-enter keep their trace:

```
cozy> let inner = fn x -> x[5]
cozy> let middle = fn v -> inner(v) * 2
cozy> middle([1; 2])
error:  index 5 out of bounds (1..2)
    in inner (line 1)
    in middle (line 1)
```

Line numbers are relative to where each function was defined (its file
line under `load`, its own line at the prompt). Deep recursion shows
the first eight frames and counts the rest.

**Carrying on after an error.** `try(f)` calls a function of no arguments
and answers either way: a record `{ok, value, error, trace}`, where `ok`
says which happened, `value` is what `f` returned, `error` is the message
and `trace` the frames above. `try(f, default)` is shorter when the
message is not wanted: the value, or the default. The call to protect is
written inside the function, so a loop of a thousand fits survives the
three that fail:

```
cozy> let fit = fn A -> chol(A)[1, 1];
cozy> try(fn -> fit([4, 2; 2, 3]), nan)
2
cozy> try(fn -> fit([1, 2; 2, 1]), nan)
nan
cozy> let r = try(fn -> fit([1, 2; 2, 1])); r.ok
false
cozy> r.error
"chol: matrix is not positive definite"
```

`error(r.error)` raises it again. An interrupt is not caught: Ctrl-C
stops a loop of `try` like any other loop.

### In parallel: `pmap`

`pmap(f, A)` is `map(f, A)` with the calls shared among worker processes
— one for each core, or as many as a third argument says. The answer is
`map`'s; it arrives sooner when each call does real work. A simulation is
the usual case: each replication returns its estimates as a row, and the
rows come back as a matrix.

```
cozy> rng(1); let x = randn(200, 1) + 0.5;
cozy> let boot = fn i -> ( let s = x[randi(200, 200, 1), 1]; [mean(s), std(s)] );
cozy> let B = pmap(boot, 1 : 2000);
cozy> size(B)
[2000, 2]
cozy> [std(B[:, 1]), std(x) / sqrt(200)]
[0.0710411, 0.070559]
cozy> rng(1); let x = randn(200, 1) + 0.5; all(all(pmap(boot, 1 : 2000, 1) == B))
true
```

A worker starts as a copy of the session as it stands: `boot` reads `x`
there exactly as it would in `map`, and so it is with every global, every
captured value and every loaded package. Nothing has to be handed over.
Four things follow from the workers being copies, and they are the whole
of what there is to know.

*What a call changes stays in its worker.* Only its result comes back: a
number, a string, or a row or column of them. An assignment to a global
made inside `f` is made to the worker's copy and is gone with it; under
`map` the same assignment would stay. A function for `pmap` returns what
it has to say.

*Each call draws from a random stream of its own.* The stream is fixed by
the session's generator and the element's position, so the answer is the
same with one worker or sixteen, and the same tomorrow after the same
`rng(seed)`. (`pmap` itself takes one draw from the session's stream. The
numbers are not the ones `map` would have drawn: `map` hands the calls
one stream in turn.) The last line above is the same job from the same
seed on a single worker.

*A call that raises ends the whole.* The error names the element — the
first, in the order of the elements, whose call raised — and the workers
that are past it are stopped. To let the rest go on, protect the call:

```
cozy> pmap(fn a -> chol([4, 2; 2, a])[2, 2], [3, 1, 0])
error: pmap: element 2: chol: matrix is not positive definite
cozy> pmap(fn a -> try(fn -> chol([4, 2; 2, a])[2, 2], nan), [3, 1, 0])
[1.41421, nan, nan]
```

*What the calls print appears in the order of the elements*, whichever
worker finishes first, and Ctrl-C stops them all.

Starting the workers costs about a third of a millisecond, a few
milliseconds in a session that holds tens of megabytes; each element costs
about half a microsecond more than in `map`. So `pmap` pays when a call
takes longer than that — a fit, a simulation, a solve — and loses to `map`
on `fn x -> x^2`. With the OpenBLAS backend each worker keeps its linear
algebra to one thread: the workers are the threads.

In the browser there are no processes to start, and inside a worker a
further `pmap` starts none: there the calls run one after another, each
on the stream it would have had. The numbers are the same everywhere.

## 8. Arrays and matrices

Matrix literals use `,` between columns and `;` between rows; every array is
two-dimensional and **1-indexed**. `[]` is the empty array.

**Indexing** supports scalars, ranges, `:` (everything along a dimension),
`end` (the last index, with arithmetic), index vectors (gather), and logical
masks:

```
cozy> let A = [1, 2, 3; 4, 5, 6]
[ 1  2  3
  4  5  6 ]
cozy> size(A)
[2, 3]
cozy> A[2, 3]          # element
6
cozy> A[1, :]          # row
[1, 2, 3]
cozy> A[:, 2]          # column
[ 2
  5 ]
cozy> A[end, end]
6
cozy> let v = [10, 20, 30, 40]; v[2:3]
[20, 30]
cozy> v[v > 15]        # logical mask
[20, 30, 40]
cozy> v[[1, 4]]        # gather
[10, 40]
```

**Indexed assignment** works with the same selectors, copy-on-write:
`A[1, 2] = 9`, `v[v < 0] = 0`, `A[2, :] = [7, 8, 9]`. The target must be a
plain name and indices must be in range (no auto-growing).

`unique(A)` returns the sorted distinct elements — vectors keep their
orientation, matrices flatten to a row. `sort(A)` sorts ascending and
`sort(A, "desc")` descending; `order(x)` gives the positions that would
sort a vector, so `x[order(x)]` is `sort(x)` and `names[order(score,
"desc")]` ranks one array by another. The order is stable (equal elements
stay as they came), and nan is last in both directions: a missing value is
not the largest. `argmax(x)` and `argmin(x)` are the position of the first
largest or smallest element, and `match(x, table)` the position of each
element of `x` in `table`, 0 where it is absent — membership and table
joins are built on it (`load("set")` for `ismember`, `union`, `intersect`
and `setdiff`).

```
cozy> let score = [70, 95, 82]; let who = ["ana", "bo", "cy"];
cozy> who[order(score, "desc")]
["bo", "cy", "ana"]
cozy> argmax(score)
2
cozy> match(["cy", "dee"], who)
[3, 0]
```

**Logical arrays** come from comparisons and drive masking and counting:
`sum(A > 2)` counts, `any`/`all` test, `find(mask)` gives 1-based positions,
`pick(mask, a, b)` selects elementwise.

**Construction and reshaping**: `zeros`, `ones`, `eye`, `diag`, `linspace`,
`reshape` (row-major), `repmat`, `tile` (stretch a row or column to a
matrix's shape), ranges `1:n`. **Reductions** take an optional
dimension: `sum(A, 1)` down columns, `sum(A, 2)` across rows,
`max(A, [], dim)` for the extrema.

**Descriptive statistics** follow the same conventions. `var` and `std`
normalize by N-1 by default (`var(A, 1)` divides by N), `median` handles even
counts by averaging, and `quantile` uses linear interpolation between order
statistics (the NumPy default):

```
cozy> let x = [2, 7, 4, 9, 3]
cozy> var(x)
8.5
cozy> quantile(x, [0.25, 0.5, 0.75])
[3, 4, 7]
```

`cov(X)` and `corr(X)` treat a matrix's **columns as variables** and rows as
observations, returning the p x p covariance / Pearson correlation matrix
(`cov` takes the same `w` normalization as `var`). On two vectors they return
the scalar: `cov(x, y)`, `corr(x, y)`. A constant column has no correlation to
speak of — those entries are `nan`:

```
cozy> corr([1, 2, 3, 4, 5], [2, 1, 4, 3, 5])
0.8
```

## 9. Linear algebra

`*` is the matrix product; `\` solves. Square systems use LU with partial
pivoting; non-square `\` is least squares — overdetermined gives the LS fit,
underdetermined the minimum-norm solution.

```
cozy> [2, 1; 1, 3] \ [3; 5]
[ 0.8
  1.4 ]
cozy> [1, 1; 1, 2; 1, 3] \ [1; 2; 2]     # regression: intercept, slope
[ 0.666667
       0.5 ]
```

Regressors that are not independent are refused, and the offending column
is named. Here a constant and a dummy for each of two groups (the
dummy-variable trap):

```
cozy> let X = [1, 1, 0; 1, 0, 1; 1, 1, 0; 1, 0, 1; 1, 1, 0];
cozy> X \ [1; 2; 3; 4; 6]
error: left division: matrix is rank-deficient: column 3 is a combination of the columns before it; pinv(A) * b gives the minimum-norm least-squares solution
cozy> pinv(X) * [1; 2; 3; 4; 6]
[  2.11111
   1.22222
  0.888889 ]
```

A square system is held to the same standard. A matrix that would be
singular if its entries were exact, and is not quite because they were
rounded, has no solution worth the name: elimination meets a pivot of
1e-17 where the true one is zero and returns numbers of size 1e15. Cozy
refuses it, in the same words whichever linear-algebra backend it was
built with, and `inv` does too:

```
cozy> [1, 2, 3; 4, 5, 6; 7, 8, 9] \ [1; 2; 4]
error: left division: matrix is singular to working precision: column 3 is a combination of the columns before it; pinv(A) * b gives the minimum-norm least-squares solution
cozy> inv(0.1 * [1, 2, 3; 4, 5, 6; 7, 8, 9])
error: inv: matrix is singular to working precision: column 3 is a combination of the columns before it; pinv(A) is the pseudo-inverse
```

Badly scaled is not singular. Rows or columns in wildly different units
are scaled away before the question is asked, so these are answered:

```
cozy> [1, 1; 1e-20, 2e-20] \ [1; 1]
[ -1e+20
   1e+20 ]
cozy> [1, 0.5e16; 0.5e16, 1e32] \ [1; 1e16]     # the X'X of regressors sixteen orders apart
[     0.666667
   6.66667e-17 ]
```

The line: with the rows and then the columns scaled so that the largest
entry of each is between 1/2 and 1, the matrix is refused when
`1 / norm(inv(A))` (the Frobenius norm) is at most `16 eps`, which is
when it is that close to a matrix that is exactly singular. In terms of
a condition number the line is between 1e15 and 1e16, at any size: a
Hilbert matrix of order 11 is answered, one of order 12 is not. A nan
or an inf anywhere in the matrix makes every entry of the answer nan.

The decompositions return records, so the pieces have names:

| Call | Returns | Identity |
|---|---|---|
| `lu(A)` | `{L, U, p}` | `P*A = L*U` |
| `qr(A)` | `{Q, R}` | `A = Q*R` |
| `chol(A)` | `L` | `L*L' = A` (Hermitian PD) |
| `svd(A)` | `{U, S, V}` | `A = U*diag(S)*V'` |
| `eig(A)` | `{values, vectors}` | `A*V = V*diag(values)` |
| `schur(A)` | `{U, T}` | `A = U*T*U'`, `U` unitary |
| `ordschur(s, select)` | `{U, T, k}` | the same, with `k` chosen eigenvalues first |

`eig` handles both Hermitian matrices (Jacobi; real ascending eigenvalues,
orthonormal vectors) and general ones (from the Schur form; complex
pairs come out right). All of it is complex-capable — `'` being the conjugate
transpose is what makes the identities hold. `kron(A, B)` is the Kronecker
product, `det`, `inv`, `rcond`, `trace`, `norm`, `dot` round out the set.

Four more are readings of those. `pinv(A)` is the Moore-Penrose inverse
(for any shape: `pinv(A) * b` is the least-squares solution of smallest
norm), `rank(A)` the number of singular values that are not zero, and
`nullspace(A)` an orthonormal basis of the vectors `A` sends to zero, one
per column. The three share one SVD and one rule for what counts as zero
(a singular value below `max(m, n) * eps` times the largest; a second
argument sets an absolute tolerance instead), so they cannot disagree.
`expm(A)` is the matrix exponential — the solution of `x' = A x` at time 1
— by scaling and squaring.

```
cozy> let A = [1, 2, 3; 4, 5, 6; 7, 8, 9];
cozy> rank(A)
2
cozy> nullspace(A)'
[-0.408248, 0.816497, -0.408248]
cozy> pinv([1, 2; 2, 4])
[ 0.04  0.08
  0.08  0.16 ]
cozy> expm([0, 1; 0, 0])
[ 1  1
  0  1 ]
```

Each column of `nullspace` has its largest entry positive, which fixes
the sign; when there are several columns, which orthonormal basis of the
space you get is the backend's choice (any rotation of it is as good), so
test `A * N` and `N' * N`, not the entries.

The units of a matrix do not matter to any of them: `svd(A * c).S` is
`c * svd(A).S` and `eig(A * c).values` is `c * eig(A).values` for any
positive `c`, whether the entries are of size 1e-150 or 1e150.

`rcond(A)` says how safe `A \ b` is before you ask for it: 1 for a
perfectly conditioned matrix, about 1e-16 for one that is singular to
rounding, exactly 0 for one where elimination meets a zero pivot. It
costs one factorisation, where the ratio of the extreme singular values
costs an SVD.

```
cozy> rcond([2, 0; 0, 4])
0.5
cozy> rcond([1, 2; 2, 4])
0
cozy> rcond([1, 2, 3; 4, 5, 6; 7, 8, 9]) < 1e-15
true
```

`schur` is the decomposition to reach for when eigenvectors are not to be
trusted — a matrix always has a Schur form, and `U` is always perfectly
conditioned. For a real matrix both factors are real: `T` is upper
triangular except for a 2-by-2 block on the diagonal for each
complex-conjugate pair of eigenvalues (equal diagonal entries, off-diagonal
entries of opposite sign). `schur(A, "complex")` gives the fully triangular
form instead, with the eigenvalues on the diagonal of a complex `T`; a
complex matrix always gets that form.

```
cozy> let A = [1, 2; 3, 4]; let s = schur(A);
cozy> s.T[2, 1]
0
cozy> max(abs(s.U * s.T * s.U' - A)) < 1e-12
true
cozy> let R = [0, -1; 1, 0];              # a rotation: eigenvalues i and -i
cozy> schur(R).T                          # real form: one 2-by-2 block
[  0  -1
   1   0 ]
cozy> sort(imag(diag(schur(R, "complex").T)))'
[-1, 1]
```

The order of the eigenvalues along the diagonal of `T` is not specified
(it can differ between a build on the built-in kernels and one on LAPACK);
`eig` sorts, `schur` does not. To choose the order, hand the form to
`ordschur` with a selection: a logical vector with one entry per diagonal
position of `T`, or a keyword — `"udi"` and `"udo"` for the eigenvalues
inside and outside the unit disc, `"lhp"` and `"rhp"` for those with
negative and positive real part. The selected eigenvalues move to the front
in the order they had, `k` says how many there are, and the first `k`
columns of `U` are then an orthonormal basis of their invariant subspace —
the stable subspace of a linear model is `ordschur(schur(A), "udi")`.

```
cozy> let A = [0.5, 1, 0; 0, 2, 1; 0, 0, -0.25];
cozy> let o = ordschur(schur(A), "udi");
cozy> o.k
2
cozy> format(6); diag(o.T)'
[0.500000, -0.250000, 2.00000]
cozy> let V = o.U[:, 1 : 2];              # A maps span(V) into itself
cozy> max(abs(A * V - V * o.T[1 : 2, 1 : 2])) < 1e-12
true
```

In the real form a 2-by-2 block moves as a whole (marking either of its
positions selects the pair). Two eigenvalues that have to pass each other
and agree to about sixteen digits cannot be exchanged stably, and
`ordschur` says so instead of returning a damaged form.

## 10. Complex numbers

The imaginary literal is a number followed by `i`. Complex values propagate
through arithmetic and the math library; results stay complex (`1i * 1i` is
`-1+0i`, not `-1`). `real`, `imag`, `conj`, `angle` access the parts, `abs` is
the modulus. Functions with limited real domains return complex off it:
`sqrt(-4)` is `2i`, `log(-1)` is `3.14159i`, `asin(2)` is complex. A `nan`
is not "off the domain": it stays a real `nan`, so one missing value in a
real array does not turn the whole array complex.

The power operator follows the same rule. A negative base with a
fractional exponent has no real value, and `^` gives the principal complex
one — the root of smallest argument, as `sqrt` does; an integer exponent
keeps a real base real. The real cube root is `cbrt`. Complex bases and
exponents work throughout (`z^w` is `exp(w * log(z))`, with integer powers
multiplied out exactly).

```
cozy> (-8)^(1/3)
1+1.73205i
cozy> cbrt(-8)
-2
cozy> (-8)^2
64
cozy> (-4)^0.5
2i
cozy> (1i)^(1i)
0.20788+0i
```

**Statistics.** `sum`, `mean`, `prod` and the cumulative sums take complex
data, and `"omit"` leaves out an entry when either of its parts is `nan`.
`var` and `std` measure the spread `|z - mean|`, so they are real. `cov(x, y)`
is the mean of `x` times the conjugate of `y`, each less its mean: a covariance
matrix is Hermitian, with the variances on its diagonal. Complex numbers have
no order, so `sort`, `min`, `max`, `median` and `quantile` refuse them;
`unique` and `match` only look for equal ones, and take them. `integral` takes
a complex integrand along the real line, and `interp1` a complex `y`.

```
cozy> var([1i, 2, 5])
6.66667
cozy> cov([1i, 2, 5], [1, 2i, 3])
2.5+0.166667i
cozy> mean([1i, nan, 2], "omit")
1+0.5i
cozy> integral(fn t -> exp(1i * t), 0, 1)
0.841471+0.459698i
```

**The Fourier transform.** `fft(x)` is the discrete Fourier transform of a
vector and `ifft` its inverse, in the convention of numpy and Octave:
entry `k` is the sum of `x[j] * exp(-2 pi i (j-1)(k-1) / n)`, and the
inverse has the other sign and divides by `n`. Any length works, in time
`n log n` (a power of two is fastest; a prime costs about six times as
much). A matrix is transformed column by column; `fft(x, n)` pads with
zeros or cuts to `n` entries first. The answer is always complex: take
`real` of an inverse you know to be real.

```
cozy> fft([1, 2, 3, 4])
[10+0i, -2+2i, -2+0i, -2-2i]
cozy> real(ifft(fft([1, 2, 3, 4])))
[1, 2, 3, 4]
cozy> let t = (0 : 63) / 64; let X = fft(sin(2 * pi * 5 * t));
cozy> find(abs(X) > 1)
[6, 60]
```

A sine of 5 cycles in 64 samples is two spikes: at entry 6 (frequency 5,
since entry 1 is frequency 0) and at its mirror image, as the transform of
anything real is conjugate-symmetric.

## 10b. Dual numbers and exact derivatives

A dual number is `a + b*eps` with `eps^2 = 0` — the derivative-carrying
sibling of complex. `dual(a, b)` builds one (elementwise over arrays),
`dualval`/`dualeps` read the parts, and both accessors are total on plain
numbers (`dualval(7)` is `7`, `dualeps(7)` is `0`), so a function whose
branch returns a constant still differentiates. Arithmetic and the whole
transcendental library apply the chain rule exactly: no step size, no
differencing. Comparisons read the value part, so conditionals inside a
differentiated function take the branch the values take (the derivative
of `abs` at its kink is one-sided). Dual and complex do not mix — that
is the promotion law, and mixing them is an error naming `dualval`.
Derivatives pass through elementwise operations, `*`, reductions and,
of linear algebra, through `\`, `/`, `inv`, `det` and `chol` (below). The
decompositions (`eig`, `svd`, `lu`, `qr`, `schur`) and what is built on
them (`pinv`, `rank`, `expm`, `rcond`) take real matrices only.

What it costs: an operation on an array of duals takes about twice the
time of the same operation on plain numbers, and gives the numbers the
scalar rules give, to the bit. A derivative in one direction is therefore
about two evaluations of the function. A gradient is one direction per
parameter, so `grad(f)` on k parameters costs about 2k evaluations of
`f`: exact, and fine for tens of parameters. With hundreds, a gradient
written by hand is much cheaper where one is known.

```
cozy> dual(3, 1) * dual(3, 1)
9+6eps
cozy> sin(dual(0, 1))
1eps
cozy> dualeps(sqrt(dual(4, 1)))
0.25
```

**Hyper-duals carry second derivatives**: `hdual(x, s1, s2)` seeds two
directions at once (`eps1^2 = eps2^2 = 0`, their product survives), and
`hdual12` reads the exact mixed partial from one pass — `hdual12(hdual(3,
1, 1)^2)` is exactly `2`. The same promotion law applies twice over:
hyper-dual mixes with neither complex nor dual. `gamma`/`lgamma` refuse
hyper-duals (their second derivative needs trigamma — a recorded
residue).

**Reverse mode: the whole gradient from one evaluation.** A dual pass
gives the derivative in one direction, so a gradient in forward mode costs
one pass for each variable. `tapegrad(f, x)` evaluates `f` once, on values
that record every operation done to them (a tape), and plays the record
backwards: the derivative by every element of `x` at once, for the price
of a few evaluations of `f` whatever the size of `x`. The numbers are
forward mode's, to rounding.

```
cozy> let A = [1, 2; 3, 4; 5, 6];
cozy> tapegrad(fn b -> sum((A * b) .^ 2), [1.0; -1.0])'
[-18, -24]
cozy> (2 * A' * (A * [1.0; -1.0]))'
[-18, -24]
```

A matrix product is one entry on the tape however large it is, so a
likelihood built on `X * b` differentiates at the cost of two more such
products. Where reverse mode cannot answer it raises, and forward mode
still can: a value or derivative that is not finite, `pmap` or `dual()`
inside `f`, hyper-duals, a tape inside a tape.

**Linear algebra with derivatives in it.** `A \ b`, `b / A`, `inv(A)`,
`det(A)` and `chol(A)` take matrices of duals: in forward mode, on the
tape, and with hyper-duals. So a likelihood with a covariance matrix in it
has an exact gradient and an exact Hessian:

```
cozy> load("autodiff");
cozy> let r = [1; -1; 0.5];
cozy> let S = fn t -> t[1] * [1, t[2], t[2] ^ 2; t[2], 1, t[2]; t[2] ^ 2, t[2], 1];
cozy> let f = fn t -> (let L = chol(S(t)); let z = L \ r; -sum(log(diag(L))) - dot(z, z) / 2);
cozy> grad(f)([1.5; 0.4])'
[-0.0449735, -1.91988]
cozy> tapegrad(f, [1.5; 0.4])'
[-0.0449735, -1.91988]
cozy> hess(f)([1.5; 0.4])
[ -0.606702    1.91484
    1.91484   -6.38745 ]
```
That is the log density of `r` under a covariance `S(t)`, by its Cholesky
factor. The value part of each answer is what the function gives for a
real matrix, to the bit, and the derivative parts follow the usual rules
(`d(A \ b) = A \ (db - dA x)` and so on), computed with the same kernels:

```
cozy> [dual(4, 1), 2; 2, 3] \ [1; 2]
[ -0.125+0.046875eps
     0.75-0.03125eps ]
cozy> det([dual(1, 1), 2; 2, 4])
4eps
```
The second is a singular matrix. `det` is a polynomial in its entries and
keeps its derivative there (4, the cofactor of the entry that moves);
`\`, `inv` and `chol` refuse what they refuse for real matrices. Two
things do not carry derivatives. Least squares: a matrix that is not
square is refused when duals are involved, and the normal equations,
`(A' * A) \ (A' * b)`, are the way to write it. And `norm`, which says
what to write instead.

`load("packages/autodiff.cz")` turns all of this into `d(f)`, `grad(f)`,
and `hess(f)` — see the packages guide. `grad` chooses for itself:
forward mode up to seven variables, the tape from eight, and forward
mode again wherever the tape declines.

## 11. Special functions and statistics

The special-function set is chosen as *primitives* from which the classical
distributions are one-liners:

```
cozy> let normcdf = fn x -> 0.5 * erfc(-x / sqrt(2))
cozy> normcdf(1.96)
0.975002
cozy> norminv(0.975)
1.95996
```

`gammainc(x, a)` is the regularized lower incomplete gamma — the chi-square CDF
is `gammainc(x/2, k/2)`. `betainc(x, a, b)` is the regularized incomplete beta —
Student-t and F CDFs fall out of it. `erf`/`erfc`, `beta`/`lbeta`,
`gamma`/`lgamma`, `digamma`, and integer-order Bessel `besselj`/`bessely`
complete the set. All are real-domain, elementwise over arrays, and validated
against SciPy.

### Root finding, minimization, integration

These three take a **function argument** — a closure or builtin — and call it
repeatedly. `fzero(f, a, b)` finds a root by Brent's method (`f(a)` and `f(b)`
must differ in sign); `fminbnd(f, a, b)` minimizes on an interval and returns
`{x, fx}`; `integral(f, a, b[, tol])` integrates adaptively (Simpson with
Richardson estimate; finite limits; default tolerance 1e-10). Closures capture
data, so parameterized problems read naturally — a bond's yield to maturity:

```
cozy> let cf = [100, 100, 100, 1100]
cozy> let npv = fn r -> sum(cf ./ ((1 + r) .^ (1:4))) - 1000
cozy> format(6); fzero(npv, 0.01, 0.3)
0.100000
```

A divergent or wildly oscillatory integrand fails with an error rather than a
wrong answer; infinite limits are rejected — substitute to a finite domain
first.

Systems of equations and differential equations are packages, written in
Cozy on exact derivatives: `fsolve(f, x0)` in `optim.cz` solves n equations
in n unknowns, and `ode45` and `ode23s` in `ode.cz` solve initial value
problems. See the packages guide.

### Interpolation

`interp1(x, y, xq)` reads a table between its lines: the points `(x, y)`
are joined, and the curve is evaluated at `xq`. `x` must increase. The
fourth argument picks how the points are joined:

| Method | The curve between the points |
|---|---|
| `"linear"` (the default) | straight lines |
| `"nearest"`, `"previous"`, `"next"` | steps: the closest point (a tie goes to the later one), the one before, the one after |
| `"pchip"` | cubics that keep the shape of the data: no bump or dip the data do not have |
| `"spline"` | cubics with continuous curvature (not-a-knot ends, as in Octave): smoother, and it overshoots at a jump |

```
cozy> let year = [2019, 2020, 2021, 2022, 2023]; let gdp = [100, 96.2, 101.9, 104.3, 106.8];
cozy> interp1(year, gdp, 2021.5)
103.1
cozy> interp1(year, gdp, [2019.5, 2021.5], "pchip")
[97.0312, 103.216]
cozy> interp1(year, gdp, [2019.5, 2021.5], "spline")
[95.8594, 103.553]
cozy> interp1(year, gdp, 2020.5, "previous")
96.2
```

The spline dips to 95.86 in the middle of 2019, below both of its
neighbours: it is the smoothest curve through the points, not the most
cautious one. Where the data step or flatten, `"pchip"` is the safer
choice:

```
cozy> interp1(1 : 6, [0, 0, 0, 1, 1, 1], [2.5, 3.5, 4.5], "spline")
[-0.125, 0.5, 1.125]
cozy> interp1(1 : 6, [0, 0, 0, 1, 1, 1], [2.5, 3.5, 4.5], "pchip")
[0, 0.5, 1]
```

Outside the range of `x` the answer is `nan`, since the table says nothing
there. A fifth argument changes that: a number to give instead, or
`"extrap"` to continue the end piece.

```
cozy> let year = [2019, 2020, 2021, 2022, 2023]; let gdp = [100, 96.2, 101.9, 104.3, 106.8];
cozy> interp1(year, gdp, [2018, 2024])
[nan, nan]
cozy> interp1(year, gdp, [2018, 2024], "linear", "extrap")
[103.8, 109.3]
```

A matrix `y` with a row per point is a series per column, all interpolated
at once. The result has the shape of `xq` (a number in, a number out), or
a row per query when `y` is a matrix.

### Strings

Strings are byte sequences (UTF-8 passes through but is not interpreted;
`length` and indexing count bytes). `+` concatenates; `==`, `!=`, `<` and
friends compare lexicographically, shorter prefixes first; indexing uses the
same machinery as arrays, so ranges, `end`, and even permutations work:

```
cozy> let s = "cozy"
"cozy"
cozy> s[1:3] + "!" + s[end]
"coz!y"
cozy> "apple" < "banana"
true
```

The library: `upper`, `lower`, `trim`, `contains(s, sub)`,
`startswith(s, p)`, `endswith(s, p)`, `strrep(s, old, new)`. Two bridges:
`str(x)` gives any value's display text as a string, `num(s)` parses a
string as a number (Int if exact, else Float). And `fmt(tmpl, ...)` is
`print`'s template engine returning a string instead of printing:

```
cozy> fmt("run {} done in {:.2f}s", 3, 1.234)
"run 3 done in 1.23s"
```

Strings also form **arrays**: `["a", "bb"; "c", "dd"]` is a 2x2 String
matrix (mixing strings with numbers in one matrix is an error). Indexing,
slicing, `end`, transpose, `reshape`, `sort`, and `unique` all work, and
elementwise operations do what a data-frame user hopes:

```
cozy> let names = ["si", "at", "de", "si"]
cozy> names == "si"
[true, false, false, true]
cozy> names[names == "si"]
["si", "si"]
cozy> ["pre_", "un_"] + "fix"
["pre_fix", "un_fix"]
```

Numeric reductions (`min`, `max`, `sum`, `norm`, …) refuse string arrays
rather than computing nonsense, and assignment cannot mix kinds: a String
cell never silently becomes a number, nor the reverse.

`strsplit(s, sep)` and `strjoin(a, sep)` convert between strings and string
arrays; `fields(r)` returns a record's field names as a string column;
`readtable` loads non-numeric CSV columns as string arrays (quoted cells,
RFC-4180 style, are handled); `writecsv` writes string matrices with proper
quoting; and plots take `{labels = ["low", "high"]}` for multi-series
legends alongside the older `label1`, `label2`, … form.

String-and-number arithmetic is still an error — there is no implicit
conversion in either direction; use `str` and `num` to cross the bridge.

### Where, not just whether: `strfind` — and dynamic record fields

`contains` says whether a pattern occurs; `strfind(s, pat)` says where —
every 1-based start position (overlapping occurrences count), `[]` if
none. Since strings index like arrays, pattern-directed slicing is now a
one-liner instead of a character scan. And the record reflection pair
closes the mirror-image gap: `getfield(r, name)` reads a field named at
runtime (strict error if absent, like literal access), and
`setfield(r, name, v)` returns a *new* record with the field replaced or
appended — records stay immutable values, and construction is a fold:
grow `{}` one `setfield` at a time. Generic column statistics, record
merge, k=v parsing, and serialization round-trips now live in packages.

```
cozy> let s = "key=value"; s[strfind(s, "=")[1]+1 : end]
"value"
cozy> strfind("mississippi", "ss")
[3; 6]
cozy> let t = {yr = [2024; 2025], cpi = [3.1; 2.4]}; fields(t) ~> (fn nm -> mean(getfield(t, nm)))
[2024.5; 2.75]
cozy> fields({} |> setfield(@, "lo", 1) |> setfield(@, "hi", 2))
["lo"; "hi"]
```

### Packages: `load`

`load("file.cz")` runs a file in the current session; its `let` bindings
persist afterwards. A file of definitions is loaded as just that: every
name becomes the workspace's. Example:

```
cozy> load("tests/data/mathlib.cz")
cozy> cube(4)
64
cozy> geo.hyp([3, 4])
5
```

A file that ends with `export("name", ...)` is a **package**, and every
standard package is one. Its `let`s go into a table of its own; the
workspace gets the exported names and nothing else, and `who` lists
those as the package. A package's functions read their own names and the
standard library — never the workspace — so a variable of yours cannot
change what a package computes, and `keep()` and `clear` cannot take a
helper from under a function you kept. `load` checks every name a package
uses when it loads it. `eval(code, "pkg")` reads a loaded package's own
names, for looking inside. The authoring rules are in the packages guide
under "Writing your own".

```
cozy> load("tests/data/shapes.cz")
cozy> circle_area(2)
12.5664
cozy> let sh_pi = 3; circle_area(2)
12.5664
cozy> eval("sh_pi", "shapes")
3.14159
```

A record of closures makes a namespace inside either kind of file:
`fields(r)` is the manifest, `getfield(r, name)` the dynamic door, and
sibling fields may call each other through the record's own name
(`stats.z` calling `stats.se` works, because functions look names up at
call time).

`save("ws.cz")` writes the whole workspace — every variable and function —
as reloadable source; restore it with `load("ws.cz")`. The file is plain
Cozy, so it is readable and editable. Functions that capture variables
(closures made by other functions) cannot be serialized and refuse with a
clear message; a failed save leaves no file behind. `body(f)` prints a
function's retained source, and `ast(f)` goes one further — the body as a
walkable record tree ({op, l, r, ...}, symb-compatible), which is how the
book's Taylor problem differentiates `sin` symbolically seven times.
`body(f)` prints the
source of a user-defined function:

```
cozy> let cube = fn x -> x^3
cozy> body(cube)
fn x -> x^3
```

Expressions may span lines wherever a `(`, `[`, or `{` is open — newlines
there are plain whitespace (matrix rows still take an explicit `;`). At the
top level a newline ends the statement, and the REPL reads continuation
lines automatically while a bracket is open.

Packages validate their inputs with `error` and `assert`:

```
cozy> let f = fn x -> (assert(x > 0, "f needs x > 0, got {}", x); sqrt(x))
cozy> f(-4)
error: f needs x > 0, got -4
```

The standard packages — distributions, polynomials, finance, and the solar almanac — are documented with verified examples in PACKAGES.md. Packages can `load` other packages (nesting is capped, so circular loads
error cleanly). Closures capture by value, so packages are libraries of
functions rather than stateful modules. Errors inside a loaded file are
reported with the file name; a parse error includes its line and column
within the file.

### Masks and reductions

Comparisons on arrays yield Bool masks, and the reductions treat
`true` as 1: `sum` of a mask counts, `mean` of a mask is the fraction —
the one-line statistic for any condition.

```
cozy> let mask = [1, 5, 2, 8, 3] > 2.5
[false, true, false, true, true]
cozy> sum(mask)
3
cozy> mean(mask)
0.6
```

### Along a dimension, and around the mean

Every reduction takes a dimension as its second argument: 1 works down each
column and gives a row, 2 works across each row and gives a column. With no
dimension it takes all the elements (`mean(X)` is the grand mean).

```
cozy> let X = [1, 2; 3, 6; 5, 1];
cozy> mean(X, 1)
[3, 3]
cozy> mean(X, 2)
[1.5; 4.5; 3]
cozy> demean(X, 1)
[-2, -1; 0, 3; 2, -2]
cozy> sumsq(demean(X, 1), 1)
[8, 14]
cozy> demean(X)
error: demean: a 3x2 matrix has column means and row means — say which: demean(A, 1) for columns, demean(A, 2) for rows
```

`demean` subtracts the mean: of a vector, or of each column (`demean(X, 1)`)
or row (`demean(X, 2)`) of a matrix — a matrix has to say which. `sumsq` is
the sum of squares, `sum(A .^ 2)` said once: for a residual vector `u` it is
`u'u` as a true scalar, so a regression's variance estimate is
`sumsq(u) / (n - k)`. `var` and `std` take their normalization before the
dimension (`std(X, 0, 1)`), and `min` and `max` an empty placeholder
(`max(X, [], 1)`), because their second argument already means something.

## 12. Random numbers

The generator is xoshiro256** seeded through splitmix64, and it is
**reproducible by default**: every fresh session starts from the same fixed
seed, so a script's random draws are stable run to run. `rng(seed)` reseeds —
same seed, same stream. `rand`, `randn`, `randi` draw uniform, normal, and
integer variates, scalar or matrix-shaped (`rand(3)`, `randn(2, 4)`).

## 13. Plotting

Plotting has three backends. **Natively** the default is **gnuplot**, out of
process — a soft dependency: the language works without it, and `plot`
reports cleanly if it is missing (`plot: gnuplot failed (exit 127) — is
gnuplot installed?`). Setting `COZY_PLOT_TERM=ascii` renders
deterministic text plots into the terminal instead, and
`COZY_PLOT_TERM=svg` writes standalone `plot_N.svg` files (dark
palette). In the **browser** the default is the SVG backend, rendered into
the workbench's Plots pane. For scatter plots, `packages/scatter.cz` wraps
the `style = "points"` path every backend honors.

`plot(y)` plots a vector against its index; `plot(x, y)` plots pairs; if `y` is
a **matrix**, each column is a separate series. An optional trailing argument is
either a gnuplot style string (`"points"`, `"lines lw 2"`, `"impulses"`) or an
options record. The svg and ascii backends honor the marker family by
substring — any style mentioning `point`, `circle`, or `dot` draws markers,
everything else draws lines — so `"circle"` means the same thing on every
backend:

```
cozy> let x = linspace(0, 10, 200)
cozy> plot(x, map(sin, x), {title = "sin(x)", xlabel = "x", grid = true})
```

Recognised options: `title`, `xlabel`, `ylabel`, `style` (strings); `logx`,
`logy`, `grid` (booleans); `xrange`, `yrange` (`[lo, hi]` vectors) to fix an
axis instead of letting gnuplot choose; and legend labels — `label` for a
single series, `label1`, `label2`, ... for several (unlabeled series keep the
`series k` default):

```
cozy> let t = (linspace(0, 6.28, 100))';
cozy> plot(t, [map(sin, t), map(cos, t)], {label1 = "sin", label2 = "cos"})
``` `hist(y)` draws a histogram
(`hist(y, nbins)` to choose the bin count; the default follows Sturges' rule),
and accepts the same trailing options record:

```
cozy> rng(7)
cozy> hist(randn(1, 5000), 40)
```

A word of caution that `yrange` exists to address: gnuplot auto-ranges the
y-axis to the data, which can make pure sampling noise look like structure. A
histogram of 100 000 uniform draws in 20 bins has bin counts of 5000 +/- 69
(one binomial standard deviation) — auto-ranged, that +/-1.4% wiggle fills the
whole plot and looks alarming; anchored at zero it is the flat wall it should
be:

```
cozy> hist(rand(1, 100000), 20, {yrange = [0, 6000]})
```

Plots open in a gnuplot window that outlives the command (`gnuplot -persist`).
For scripted rendering, two environment variables redirect output —
`COZY_PLOT_TERM` sets the gnuplot terminal and `COZY_PLOT_OUT` the
file:

```sh
COZY_PLOT_TERM="pngcairo size 800,500" COZY_PLOT_OUT=fig.png \
  ./cozy script.cz
```

(`COZY_PLOT_TERM="dumb size 76,20"` draws ASCII plots straight into the
terminal, which is occasionally exactly what you want.) Complex data is
rejected — plot `real(z)`, `imag(z)`, or `abs(z)` explicitly.

## 14. Data files

`readcsv(file)` reads a numeric CSV into a Float matrix; `writecsv(file, A)`
writes one at full precision, so values **round-trip bit-exactly**. Empty
cells become `nan` (missing data), Windows line endings are tolerated, and
`{delim = ";", skip = n}` options handle other separators and preamble lines.
Ragged rows and non-numeric cells are errors that name the row and column.

`readtable(file)` reads a CSV whose first line is a header and returns a
**record of column vectors**, keys sanitized from the column names
(`"GDP Growth (%)"` becomes `gdp_growth`; duplicates get `_2`, `_3`, ...).
This is Cozy's data frame — named columns plus the existing mask
machinery:

```
cozy> writecsv("/tmp/m.csv", [1, 2; 3, 4]); readcsv("/tmp/m.csv")
[ 1  2
  3  4 ]
```

```
cozy> let d = readtable("tests/data/macro.csv")
cozy> mean(d.gdp_growth)
1.93333
cozy> d.cpi[d.year >= 2021]
[  nan
     8 ]
```

For a headerless file use `readcsv` — `readtable` will take the first line as
a header regardless of its content. A column containing text (country names,
tickers) comes back as a column of strings, and one of ISO dates as dates.

To sort such a table, group it or join it with another, load the table
package: `sortby`, `groupby`, `join`, `rows`, `view` and a few more, all on
records of columns (packages guide, table.cz).

### Where load looks

A bare name — `load("dist")` — searches, in order: the literal path,
`packages/NAME` and `packages/NAME.cz`, `NAME.cz` in the current
directory, each colon-separated directory in `$COZY_PATH`, and finally
beside the running binary (so a symlinked `cozy` finds its own
packages from anywhere). Names already ending `.cz` — exactly what
`ls("packages")` hands out — are never double-suffixed, and a miss
names every place searched. `ls` with a bare directory name falls back
beside the binary the same way.

## 15. Output and formatting

Number display has one rule worth internalizing: **`format(n)` sets
significant digits** (printf `%g`), which is why `format(2)` shows
100.51 as `1.0e+02` — two significant digits genuinely cannot spell
100.51. When you want *decimals* — bills, prices, fixed-width tables —
say so explicitly with the systematic two-argument form:

- `format("fixed", d)` — d digits after the point (`%f`): the bill mode.
- `format("sci", d)` — scientific with d decimals (`%e`).
- `format("auto", d)` — d significant digits (`%g`); `format(d)` is its
  shorthand.
- `format` with no arguments reports the current setting;
  `format("default")` restores the terse startup style. The Octave-style
  names (`"short"`, `"long"`, `"short f"`, `"long f"`, `"short e"`,
  `"long e"`) remain as presets.

```
cozy> let bill = 87.40; bill * 1.15
100.51
cozy> format(2)
cozy> bill * 1.15
1.0e+02
cozy> format("fixed", 2)
cozy> bill * 1.15
100.51
cozy> ans / 4
25.13
cozy> format("sci", 3)
cozy> ans
2.513e+01
cozy> format
format: scientific, 3 decimals
cozy> format("default")
```

Strings interpolate with `fmt`, and `print` shares its template
semantics (`{}` placeholders; double the braces for literals).

## 15b. Strings as code, and the keyboard (since 2.19)

`eval` runs a string as Cozy code in the current session and returns
its last value — which, among other things, gives dynamic record access:
`eval("w." + col)`. `names` is the programmatic sibling of the `who`
family (whose printed tables are unchanged): your workspace names as a
sorted string column, with `"vars"`/`"funcs"` selectors.

```
cozy> eval("2 + 2")
4
cozy> let w = {temp = [21.5; 19.8], rain = [0; 4.2]};
cozy> let col = "temp"; eval("w." + col)
[21.5; 19.8]
cozy> let a = 1; let f = fn x -> x; names("vars")
["a"; "ans"; "col"; "w"]
cozy> names("funcs")
["f"]
```

`input("prompt")` reads one line from the keyboard as a string, and
`pause()` waits for Enter. At the prompt — a terminal, or the browser's,
which is the same REPL — both are edited like any line, and Ctrl-C
interrupts the computation that asked.
Interactive by nature, so shown here rather than machine-replayed (under
a pipe they consume the next stdin line; `tests/run_io.sh` checks exactly
that):

```
let name = input("who are you? ");
print("hello, " + name)
pause("press Enter for the plot...")
```

### Binding builtins: functions are values, commands autocall

`version` is a function; `let v = version` stores *the function* (like
`let s = sin`), which `whof` lists. A bare zero-argument builtin —
including through an alias — autocalls at the top level and prints its
result; in argument position it does not, so `length(v)` measures the
function value (1). To store the *result*, call it: `let w = version()`
— then `w` is an ordinary string variable. (The version string itself is
suppressed below with `;` so this page never goes stale.)

```
cozy> let v = version
<builtin version>
cozy> whof
  v            builtin
cozy> length(v)
1
cozy> let w = version();
cozy> w == version()
true
cozy> names("vars")
["ans"; "w"]
```

### Which kernels answered: buildinfo

`buildinfo()` returns a record identifying the build: `backend` names the
linear-algebra kernel table linked into this binary (`"tier0"` is the
zero-dependency hand-rolled set; accelerated backends are a build-time
choice — `make BACKEND=...` — never a language-visible one), `version`
matches `version()`, and `built` embeds the compile date and time. A
production tool whose user cannot tell an accelerated backend from the
fallback kernels is not verifiable; this is the introspection that makes
the difference visible. Build with `make BACKEND=openblas` for LAPACK-backed kernels
(measured at 0.1.91: `eig(rand(300))` eight times faster than on tier0,
`svd` of a 150 x 150 matrix 27 times; `bench/baseline.json` has the list);
`make` alone keeps the zero-dependency tier0. Either way the language is
identical — the conformance suite passes byte-for-byte under both.

Optimization has the same shape of choice, orthogonal to the linear
algebra: `make OPTIM=nlopt` (Debian/Ubuntu: `libnlopt-dev`; macOS: `brew
install nlopt`) links NLopt and enables the `nlmin` builtin — SLSQP,
L-BFGS, BOBYQA, and COBYLA behind one options record, with gradients and
constraint Jacobians supplied EXACTLY by Cozy's dual numbers rather than
finite differences. `minimize_con` and `maximize_con` in the optim
package dispatch to SLSQP automatically when `buildinfo().optim` says
`"nlopt"`; without the backend they run the pure augmented-Lagrangian
path. The browser build carries NLopt too — a vendored C subset
compiled into the bundle — so the tab optimizes with the same
algorithms as the desktop. `minimize_newton`
never dispatches: exact hyper-dual Newton is native Cozy either way.

The optimizers also have a binder surface, the index-bound notation
generalized from sigma: `minimize[x = x0] f(x)` reads as mathematics and
desugars to `minimize(fn x -> f(x), x0)` — likewise `maximize` and
`nlmin`. For every other callable, `f[k = R] E` keeps its reduction
meaning; the optimizer names are special-cased because a minimization
binds a starting point, not a range.
(The transcript below shows only the record's
shape: the backend name varies by build and the timestamp by the minute,
so this page never goes stale.)

```
cozy> fields(buildinfo())
["backend"; "version"; "built"; "optim"]
cozy> let b = buildinfo();
cozy> b.version == version()
true
```

### Sparse matrices

A sparse matrix is its own kind of value — CSR storage, float or complex —
built by `sparse(A)` from a dense matrix or `sparse(i, j, v, m, n)` from
1-based triplets (duplicates summed, zeros never stored), plus `speye(n)`,
`sprand(m, n, d)`, and `sprandn(m, n, d)` (both drawing from the session's
reproducible RNG). `dense(S)` crosses back; `nnz` counts stored entries;
`who` shows `sparse RxC, nnz = N`. The promotion law is stated once:
zero-preserving operations stay sparse (`S + S`, `S .* S`, `k * S`, `-S`,
`S'`), the founding kernel is sparse-matrix × dense-column (`S * v`), and
anything that would silently densify — `S + 1`, `S == S` — is an
error that names the way through (`dense(S)` if you meant it). Indexing
reads are scalar for now: `S[i, j]`.

`S \ b` solves a sparse system directly, by a sparse LU factorization
with pivoting; `b` is a dense column, or a matrix of right-hand sides, and
the answer is dense. To solve with the same matrix many times (the steps
of a simulation), factor once with `lu(S)` and call `lusolve(F, b)`. The
iterative solvers of `sparselin.cz` (`cg`, and `eigs` for a few
eigenvalues) need only `S * v` and are the path for systems too large or
too scattered to factor.

```
cozy> let S = sparse([0, 5; 3, 0]); S
sparse 2x2, nnz = 2
  (1,2)  5
  (2,1)  3
cozy> S * [10; 100]
[500; 30]
cozy> let T = sparse([1; 2; 2], [1; 1; 2], [4; 7; 9], 3, 3); nnz(T)
3
cozy> nnz(sprand(100, 100, 0.05))
500
```

```
cozy> let S = sparse([4, 1, 0; 1, 3, 1; 0, 1, 2]);
cozy> S \ [1; 2; 3]
[ 0.222222
  0.111111
   1.44444 ]
cozy> let F = lu(S); fields(F)'
["L", "U", "p", "q"]
cozy> lusolve(F, [1; 2; 3])
[ 0.222222
  0.111111
   1.44444 ]
```

### Tensors

An array has two axes. A `Tensor` has three to eight: real numbers, one
for each combination of indices. It is a kind of its own, with a small
algebra — make one, index it, add two of a shape, scale by a number,
reorder the axes, take outer products, and contract — and one rule that
keeps it small: **whatever is left with two axes or fewer is an ordinary
matrix, column or number.** A slice of a tensor is a matrix like any
other, and every function in this manual applies to it.

```
cozy> let T = tensor([2, 3, 4], 1 : 24);
cozy> size(T)
[2, 3, 4]
cozy> T[2, 3, 4]
24
cozy> T[1, :, :]
[  1   2   3   4
   5   6   7   8
   9  10  11  12 ]
cozy> T[2, 3, :]'
[21, 22, 23, 24]
cozy> T[:, :, 1 : 2]
2x3x2 tensor
[1, :, :]
[  1   2
   5   6
   9  10 ]
[2, :, :]
[ 13  14
  17  18
  21  22 ]
```

`tensor(dims)` is zeros; `tensor(dims, values)` takes the values row by
row, the last index running fastest (as a matrix is written). An index is
given for every axis. An Int takes one position and its axis is gone; a
colon, a range, a list or a mask keeps the axis with what it selected.
Two axes left make a matrix, one a column, none a number; three or more,
a tensor still. Assignment takes a number (for everything selected) or a
value of the shape the same indexing would return:

```
cozy> let T = tensor([2, 2, 2]);
cozy> T[1, :, :] = [1, 2; 3, 4];
cozy> T[2, :, :] = 10 * T[1, :, :];
cozy> T[2, 2, 1]
30
```

`T + S` and `T - S` want one shape; `T * 2`, `T / 2`, `T + 1` and `-T`
act on every element. No other operator applies, and nothing broadcasts:
the three functions below are the rest of the algebra.

- `outer(a, b, ...)` is every product of one element from each argument,
  on the axes of all of them in turn: two vectors give the matrix
  `a * b'`, three a tensor of three axes.
- `contract(A, B, i, j)` sums over axis `i` of `A` against axis `j` of
  `B`; the result has `A`'s other axes, then `B`'s. A matrix product is
  `contract(A, B, 2, 1)`. Vectors of Ints for `i` and `j` sum over
  several pairs at once, and `contract(T, i, j)` is the trace of one
  tensor over two of its own axes.
- `permute(T, p)` reorders the axes: axis `k` of the result is axis
  `p[k]` of `T` (what `'` does for a matrix).

```
cozy> let x = [1; 2; 3];
cozy> let M = outer(x, x, x); size(M)
[3, 3, 3]
cozy> M[1, 2, 3]
6
cozy> let A = [1, 2; 3, 4]; let B = [5, 6; 7, 8];
cozy> contract(A, B, 2, 1)
[ 19  22
  43  50 ]
cozy> contract(M, [1; 1; 1], 3, 1)
[  6  12  18
  12  24  36
  18  36  54 ]
cozy> contract(M, 1, 2)'
[14, 28, 42]
cozy> size(permute(tensor([2, 3, 4]), [3, 1, 2]))
[4, 2, 3]
```

To these functions a row or a column is a vector, with one axis, and a
matrix has two. (Name axis 2 of a row or column and it is taken as the
matrix it also is; this matters only where an extent is 1.)

**Where they come from.** Two places, mainly. The third and fourth
moments of several series are tensors: `coskew(X)` and `cokurt(X)` are
to skewness and kurtosis what `cov(X)` is to variance, and a portfolio's
third moment is the co-skewness contracted with the weights three times.

```
cozy> rng(7); let X = randn(500, 3) .^ 3;
cozy> let w = [0.5; 0.3; 0.2];
cozy> let M3 = coskew(X); size(M3)
[3, 3, 3]
cozy> let m3 = contract(contract(contract(M3, w, 3, 1), w, 2, 1), w, 1, 1)
-8.60331
cozy> let p = X * w; mean((p - mean(p)) .^ 3)
-8.60331
```

And differentiation raises rank: the gradient of a function of several
variables is a vector, its Hessian a matrix, and the next derivative has
three axes. `third(f)` in autodiff.cz returns it (the exact Hessian,
differenced once: about nine digits).

```
cozy> load("autodiff")
cozy> let f = fn x -> x[1]^2 * x[2] * x[3];
cozy> let T = third(f)([1.0; 2.0; 3.0]); size(T)
[3, 3, 3]
cozy> T[1, 1, 2]
6
```

`ndims(x)` is the number of axes (2 for any array), `size(T)` the extent
of each, `reshape(T, r, c)` the elements laid out as a matrix, and `save`
writes a tensor as the call that makes it.

### State space: the Kalman smoother

`ksmooth(Y, model[, opts])` smooths a linear Gaussian state-space model by
solving one sparse linear system, `J X = h`, where `J` is the posterior
precision of the whole state path — the simultaneous form of the Kalman/RTS
smoother. `Y` is series × periods, and `NaN` marks a missing observation
(gaps, ragged edges, mixed frequencies). The model is a record:

    x_t = F x_{t-1} + c + w_t,                    w_t ~ N(0, Q)
    y_t = H_0 x_t + H_1 x_{t-1} + ... + H_p x_{t-p} + d + v_t,   v_t ~ N(0, R)
    x_0 ~ N(a0, P0)

`F`, `Q`, `H` and `R` are required; `H = [H0, H1, ..., Hp]` puts lags of the
state into the measurement equation, so a quarterly series that averages a
monthly factor is `H = [1/3, 1/3, 1/3]` on that factor — no companion states,
no zero variances in `Q` (a `Q` that is not positive definite is an error
that says so). `R` is a matrix, or its variances when it is diagonal. `a0`
defaults to zeros; omit `P0` for a diffuse prior. `c` and `d` are intercepts,
one column or one per period.

The result holds the smoothed path `x` (states × periods+1: column 1 is
`x_0`), its standard deviations `sd`, the covariance blocks `P` (block `t`
is `Cov(x_t | Y)`, laid side by side), the cross-covariance blocks `P1`,
`P2`, ... up to the bandwidth `lags` (`Cov(x_t, x_{t-k} | Y)`, `NaN` where
`t < k`), the marginal log-likelihood `loglik`, `logdetJ` and `nobs`.
Options: `cov = false` skips the covariances; `wy` and `wx` are precision
weights per period (`R / wy_t`, `Q / wx_t`), or for a diagonal `R`, `wy` may
be series × periods — the hook for robust (Student-t) smoothing by iterated
reweighting. `fit = true` adds the fitted signal `yhat = E[H s_t + d | Y]`
for every series and period, missing ones included (a nowcast is one of
these), and `ysd`, its standard deviation without the measurement noise.
`stats = true` adds the sums an EM step needs, `stats.S00`, `S10`, `S11`
for the transition and, per series over the periods it entered, `Syy`,
`Sys`, `Sss` and the count `nT` — `nowcast.cz` estimates a factor model
from nothing else. The cost is linear in the periods and the series fold into
small state-sized blocks first: 200 series over 360 months smooth in
milliseconds, in the browser too.

```
cozy> let Y = [1.2, 0/0, 2.9, 3.1];
cozy> let s = ksmooth(Y, {F = 0.9, Q = 1, H = 1, R = 0.5, P0 = 4});
cozy> size(s.x)
[1, 5]
cozy> s.nobs
3
cozy> s.sd[3] > s.sd[2]
true
```

A nowcast: one monthly indicator and a quarterly series observed in the
third month of each quarter, with the second quarter not yet in. The
quarter's value is the mean of its three months; its variance needs the
cross blocks, which is why they are returned.

```
cozy> let Y = [0.4, 0.9, 1.3, 0.8, 0/0, 0/0; 0/0, 0/0, 0.9, 0/0, 0/0, 0/0];
cozy> let mdl = {F = 0.7, Q = 0.25, H = [1, 0, 0; 1/3, 1/3, 1/3], R = [0.1; 0.05], P0 = 0.5};
cozy> let s = ksmooth(Y, mdl); s.lags
2
cozy> format(4); let nowcast = mean(s.x[5:7])
0.5829
cozy> let v = (s.P[5] + s.P[6] + s.P[7] + 2 * (s.P1[6] + s.P1[7] + s.P2[7])) / 9; sqrt(v)
0.3839
```

## 16. Scripts and tools

`cozy file.cz` runs a script (top level is a statement sequence; `#`/`%`
comments). A script is a saved session, and it behaves like one: every
statement shows its value unless it ends in `;`, exactly as at the prompt.
The semicolon is how a script keeps a line to itself; `print` is for what it
means to say.

`run("file.cz")` does the same from inside a session, so a script reads the
same from the shell and from the prompt, and what it defines stays in the
workspace:

```
cozy> run("tests/data/script.cz")
42
b is 43
cozy> b
43
cozy> run("tests/data/script.cz", "quiet")
b is 43
```

The script there is three lines: `let a = 6 * 7` (echoed), `let b = a + 1;`
(kept quiet by its semicolon) and a `print`. To silence a whole script
without editing it, say so: `run("file.cz", "quiet")` at the prompt,
`cozy --quiet file.cz` (or `-q`) from the shell. A script run from inside a
quiet one is quiet too.

There are two verbs because there are two kinds of file. **`run` is for
scripts**: the path as you wrote it, echo on, and the names it makes are
simply yours. **`load` is for packages and libraries** of definitions: it
searches for the name (`load("optim")`), runs quietly — a hundred
definitions should not print a hundred lines — and `who` groups what it
defined under the file. `load("myfile.cz")` on a script still works and is
the same as running it quietly.

The binary also exposes the compiler pipeline:

| Invocation | Shows |
|---|---|
| `cozy --tokens file.cz` | the token stream |
| `cozy --ast file.cz` | the parse tree |
| `cozy --dis file.cz` | the compiled bytecode, statement by statement |

`tic` starts a monotonic wall-clock timer and `toc()` returns the elapsed
seconds — bare `toc` as a statement echoes it, but in an expression position
write `toc()` (a bare name is a value reference, as with any function):

```
cozy> tic; let A = randn(100, 100); let B = A * A; toc() < 60
true
```

`vmtest` is the headless driver used by the test suite: it reads stdin line by
line and echoes each result, so `printf 'sum(1:100)\n' | ./vmtest` prints
`5050`. `dis(f)` disassembles from inside the language. The golden suite
(`make test`) and its ASan twin (`make test-asan`) are how changes prove
themselves; `tests/dis/` pins the emitted bytecode for core constructs.

**SVG plots.** `COZY_PLOT_TERM=svg` makes `plot` and `hist` write
`plot_N.svg` files instead of using gnuplot or ASCII. The browser build uses
this by default: plots appear in the page's Plots panel, and "download new
files" saves them.

## The window: `cozy --cute`

`cozy --cute` opens the REPL in a window of its own. The program behind it
is `cozy-qt`; it needs Qt 6 to build, and `make install` builds and installs
it where Qt 6 is found (Debian and Ubuntu: `sudo apt install qt6-base-dev
qt6-svg-dev`; macOS: `brew install qt`). Where it is not found nothing else
changes, and `cozy --cute` says what to install.

It is the REPL of section 2 and not a second one. The window stands where
the line editor stands: the same code asks for each line and the window
supplies it. So the prompt's commands (`help norm`, `who`, `format long`,
`pretty off`, `!ls`), entries that run over several lines, `input`,
`pause`, `tutor` and the demo are what they are at a terminal. A session
typed into both is compared character for character in `make test`.

Around the console there are seven panes. Each has a key that goes to
it, each can be dragged, stacked as a tab, floated or closed, and the
window comes back as it was left.

| Pane | What it shows |
|---|---|
| Workspace | What `who` lists, after every prompt: loaded packages first, then your names. Double-click an array, a table, a record or a sparse matrix to open it in Data; anything else, to put its name at the prompt. |
| Data | One value as a grid, printed in the current `format`. An array is itself. A record whose fields are columns of one length is a table, a column to a field. Any other record is the list of its fields, and a field that has a grid opens with a double-click (the "up" button goes back). A sparse matrix is its stored entries: row, column, value. The grid follows the name: at the next prompt it shows what the name holds then. |
| Plots | Every plot of the session, newest first shown, with arrows to the earlier ones. The window sets `COZY_PLOT_TERM=svg` unless you have set it, so `plot` and `hist` write `plot_N.svg` in the working directory as section 16 describes, and the pane keeps a copy. |
| History | The entries of this session and of earlier ones (the terminal's `~/.cozy_history`). Double-click runs one again. |
| Docs | The documents `manual` reads, help on any name, and output paged under `more on`: a reader with the keys of `less`, described below. |
| Editor | Scripts in tabs, with the language's colours, two key maps and keys you can change; it runs a file or its lines through the prompt. Described below. |
| Packages | The packages on offer, a box for each that says whether it is loaded: what `packeur` draws on a terminal. Tick a box and `load("name")` is typed at the prompt; clear it and `clear("packages/name.cz")` is. "In the book" (or a double-click) opens the package's section of the Packages book, and "Its names" asks `help` about a loaded one. Typing `packeur` brings the pane forward. |

**A key to each pane.** They head the View menu, and they work wherever
the keyboard is, the editor included:

| Key | Goes to |
|---|---|
| Ctrl+0 | the console |
| Ctrl+1 | the Editor |
| Ctrl+2 | the Workspace |
| Ctrl+3 | Data |
| Ctrl+4 | Plots |
| Ctrl+5 | History |
| Ctrl+6 | Packages |
| Ctrl+7 | Docs |

The key shows the pane if it was closed, brings it to the front if it is
a tab behind another, and gives it the keyboard: the arrows then move in
the workspace's list or the grid, Left and Right go through the plots,
and the Docs pane's reading keys work.
On a Mac the keys are on Command. (Until 0.2.17 Ctrl+0 was View, Default
font. That item is still there and has no key.)

**The layout.** View, Layout puts the panes in one of four arrangements
in one step:

| Layout | What it is |
|---|---|
| Editor beside the console | the window as it comes, with the editor in front: to the right of the console |
| Editor below the console | the console above and the editor under it, between the side columns |
| Editor above the console | the same, the other way up |
| The console alone | every pane closed; a pane's key brings it back |

Each starts from the window as it came, so the first of them also undoes
whatever dragging has done (it stands where "Reset layout" stood).
Dragging a pane by its title still puts it anywhere a layout does not,
and View, Panes shown opens and closes them one at a time. The
arrangement is kept for the next session.

The keys at the prompt are the terminal's. On macOS they are on the
Control key, as in Terminal; Command-C and Command-V copy and paste.

| Key | Does |
|---|---|
| Ctrl-A, Ctrl-E | start, end of the line |
| Ctrl-B, Ctrl-F | back, forward one character |
| Ctrl-K, Ctrl-U | delete to the end, to the start of the line |
| Ctrl-W, Ctrl-Y | delete the word before the cursor; put back what was deleted last |
| Up, Down, Ctrl-P, Ctrl-N | earlier and later entries |
| Ctrl-R | search the history backwards as you type; again for the next older match; Esc gives the line back |
| Tab | complete a name, or a file name inside a string; several candidates are listed above the prompt |
| Ctrl-C | with text selected (Linux): copy it. Otherwise Break |
| Ctrl-D | on an empty line: end the session. Otherwise delete the character under the cursor |
| Ctrl-L | clear the console |

An entry recalled from the history may have several lines; Enter sends them
one after another. Text pasted with newlines in it is typed line by line in
the same way, and what follows its last newline stays on the line.

**Break** (the toolbar button, the Session menu, Ctrl-C) stops what is
running and returns to the prompt. It is not a terminal's Ctrl-C: it is
seen at the next pass of a loop, the next call of a function, between two
elements of a `map` or a reduction, and by `pmap` while it waits for its
workers. One long builtin (`eig` of a large matrix) finishes first, and so
does a shell command. At a question (`input`, `pause`) or in the middle of
an entry, Break abandons it, as Ctrl-C does at a terminal.

**The Docs pane** is where the window reads. Three things arrive there.

- *The books.* `manual`, `manual book`, `manual packages` and the other
  documents of section 2 open in it, rendered, and so do the first entries
  of the Help menu. The Contents button lists the headings of the document
  on show; a click goes to one. A link to a heading, or to another of the
  documents, is followed.
- *Help.* The box marked "help on a name, or words" asks the session: a
  name (`eig`, `norm.pdf`, a loaded package) gets what `help` prints for
  it, and several words get what `lookfor` finds. **F1** in the console
  asks about the name the cursor stands in. `help eig` typed at the prompt
  prints in the console, as at a terminal. The session answers while it
  waits at a prompt: asked during a computation, help comes when the
  prompt does.
- *Paged output.* After `more on`, an entry's output that has more lines
  than the console shows goes to the pane's Output page, and anything
  shorter is printed as always.

The pane takes the keyboard when something arrives, as a pager does, and
`q` gives it back. Unlike a pager it does not hold the session: the prompt
has already returned. With the text in focus the keys are those of `less`:

| Key | Does |
|---|---|
| Space, f, PgDn | forward a page |
| b, PgUp, Backspace | back a page |
| d, u | forward, back half a page |
| j, e, Enter, Down | forward a line; `5j`, five lines |
| k, y, Up | back a line |
| g, <, Home | the top; `120g`, line 120 of help or of paged output (in a book, paragraph 120) |
| G, >, End | the bottom |
| `40%`, `40p` | 40 percent of the way down |
| / | find: type in the Find box, and the first match from the top of the view downwards is shown as you type. Enter keeps it and returns to the text; Shift-Enter steps the other way |
| ? | the same, upwards |
| n, N | the next match in the direction of the search; the one the other way |
| h | a page with these keys |
| q, Esc | back to the console |

Ctrl-F and Ctrl-V page forward, Ctrl-B back; Ctrl-D and Ctrl-U move half a
page; Ctrl-N and Ctrl-E, Ctrl-P and Ctrl-Y a line. A pattern with a capital
letter in it matches case, and any other ignores it. The line under the
text says where you are, as the prompt of `less` does: the document, the
section, how far down, and which match of how many.

**The look** is chosen in View, Theme. System, Light and Dark are plain.
Cozy and Cozy dusk are drawn from the logo: its cream, indigo, burnt
orange and ember, the first on cream and the second on indigo, with the
panes' titles and the books' headings in the wordmark's face (Caprasimo)
and the window's own words in the tagline's (Poppins). The prompt takes
the accent colour; what is typed and printed stays in the fixed-width
face of View, Console font, which no theme changes. A window nobody has
set up starts in Cozy, and the choice is kept.

**Preferences** (File, Preferences, or Ctrl+,) puts on three pages what
the menus set one thing at a time, and three things no menu has:

| Page | What it sets |
|---|---|
| Look | the theme; the fixed-width font of the console, the editor and the grid, and its size; whether the cover is shown while the session starts |
| Editor | the key map; a step of indent, 1 to 8 spaces (4 as it comes); whether the lines are numbered; whether the files that were open are opened again the next time |
| Window | a layout to put on |

Apply puts the values on and leaves the dialog open; OK does the same
and closes it; Cancel closes it and changes nothing more (what Apply did
stays). Restore Defaults fills the pages with the window as it comes to
someone who has set nothing (the Cozy theme, the system's fixed-width
font, the Notepad++ map, four spaces, the editor beside the console) and
changes nothing until Apply or OK; it does not touch the keys you
changed in either map. The layout is put on once: the box starts at "As
the panes are now" and goes back to it after Apply, since a layout is a
place to start from and the panes can be dragged from there. A step of
indent is for what is typed from then on; it does not indent again what
is already there. Everything on these pages is kept for the next
session, in the file the dialog names at the bottom. On a Mac the item
is in the application's menu, where that system puts it.

**The cover.** While the session starts the window shows the Manual's
cover: the wordmark on its cream, the version, and where the project
lives. It goes at the first prompt (after a second and a half at the
least, so that it can be seen), or at a click. View, "Show the cover at
start" turns it off for good, `cozy --cute --no-splash` for once, and
Help, About Cozy shows it again.

**The editor** is the seventh pane: scripts in tabs, beside the session
that runs them. `edit model.cz` at the prompt opens a file there (a file
that does not exist yet is a new buffer of that name, written when it is
first saved), and `edit` alone brings the editor forward as it stands.
The files that were open are opened again the next time (unless
Preferences says not to).

It runs nothing itself. **Run the file** (F5) saves the buffer and types
`run("model.cz")` at the prompt; **Run the lines** (Ctrl+Return) types the
selected lines there, or the line the cursor is on and then moves down
one, so a script can be walked through a line at a time. Both are lines
in the console and in the history like any you typed, and both need the
prompt: while something runs the editor says so and does nothing. A
buffer that has no file yet is run from a scratch copy and stays unsaved.
F1 asks for help on the name at the cursor, in the Docs pane.

What it does as you type: Enter keeps the line's indent and adds a step
after `do`, `then`, `else`, `->` or an open bracket; a line that becomes
`end`, `else` or `elseif` steps back out. Tab indents the selected lines
(or moves to the next stop), Shift+Tab takes a step off; a step is four
spaces, or what Preferences says. The bracket at the cursor and its partner are marked. The
language is coloured by the lexer's own rules: reserved words, builtins,
numbers, strings (a `'` after a value is the transpose and not a quote),
and comments, `%{ ... %}` over several lines included.

**Find** (Ctrl+F) opens a line under the text and searches as you type;
the status line says which match of how many. The find key again, or F3,
goes to the next match, Shift+F3 to the one before, and the search wraps
and says so. Enter keeps the place and Esc goes back to where the search
began. A pattern with a capital letter in it matches case. **Replace**
(Ctrl+H) adds a second box: Enter there replaces the match the cursor is
on and goes to the next, and All (Alt+Enter) replaces every match, as one
step to undo. **Go to a line** (Ctrl+G) takes a number.

**The keys are yours.** There are two maps, and Editor, Key map says
which is in use and changes it at a click. Editor, Keys opens the list
of every command with its keys in that map; give any command other keys:
one key (`F6`, `Ctrl+J`) or a prefix and a key (`Ctrl+C D`), and several
for one command if you like. A key taken from another command is named.
A key that types a character (`K`, `Shift+K`) cannot be a command's
unless a prefix comes first. Each map keeps the changes made to it:
going to the other map and back finds them as they were, and "This map
as it came" in the dialog undoes them for the map in use. The Editor
menu shows the keys as they are now. The two maps:

- **Notepad++**: Ctrl+S, Ctrl+F, Ctrl+D to duplicate a line, Ctrl+Q to
  comment, and the rest as that editor has them. What the map does not
  name does what any Qt text box does (the arrows, Ctrl+Left, Shift to
  select).
- **MicroEMACS**: movement on Ctrl+F, B, N, P, A and E, Ctrl+K and Ctrl+Y
  to kill and yank, a mark (Ctrl+Space) and Ctrl+W, incremental search on
  Ctrl+S and Ctrl+R, and Ctrl+X as a prefix (Ctrl+X Ctrl+S saves). It is
  that editor's keys on this editor's commands, not an emulation: there
  are no numeric arguments, no macros and one kill to yank. On a Mac
  this map is on the Control key.

The keys are kept in a text file, which the dialog names
(`~/.config/cozy/cozy-qt/keys` on Linux; `DIR/cozy/keys` where
`COZY_QT_CONFIG=DIR` is set), and it can be written by hand.
It holds the map in use and one line for each command whose keys differ
from the map's; the changes kept for the other map follow under its name
in brackets:

```
map = microemacs
save = Ctrl+X Ctrl+S, F2
duplicate-line = Ctrl+C D
recenter =

[notepad++]
comment = Ctrl+J
```

A line the window cannot use is named in the editor's status line and
in the dialog, and the other lines still apply. Every command, with its
keys in the two maps:

| Command | Notepad++ | MicroEMACS | Does |
|---|---|---|---|
| `new` | `Ctrl+N` | `Ctrl+X Ctrl+N` | a new, empty buffer |
| `open` | `Ctrl+O` | `Ctrl+X Ctrl+F` | open a file |
| `save` | `Ctrl+S` | `Ctrl+X Ctrl+S` | save the buffer |
| `save-as` | `Ctrl+Alt+S` | `Ctrl+X Ctrl+W` | save it under another name |
| `close` | `Ctrl+W` | `Ctrl+X K` | close the buffer |
| `next-buffer` | `Ctrl+PgDown`, `Ctrl+Tab` | `Ctrl+X B`, `Ctrl+X X` | the next buffer |
| `prev-buffer` | `Ctrl+PgUp`, `Ctrl+Shift+Tab` | `Ctrl+X P` | the buffer before |
| `run` | `F5` | `Ctrl+C Ctrl+C`, `F5` | save the buffer and run it |
| `run-lines` | `Ctrl+Return`, `F9` | `Ctrl+C Ctrl+R`, `Ctrl+Return` | run the selected lines, or this line and move to the next |
| `undo` | `Ctrl+Z` | `Ctrl+/`, `Ctrl+X U`, `Ctrl+_` | undo |
| `redo` | `Ctrl+Shift+Z`, `Ctrl+Y` | `Alt+_` | redo |
| `cut` | `Ctrl+X` | `Ctrl+W` | cut the selection (kill the region) |
| `copy` | `Ctrl+C` | `Alt+W` | copy the selection |
| `paste` | `Ctrl+V` | `Ctrl+Y` | paste (yank) |
| `select-all` | `Ctrl+A` | `Ctrl+X H` | select everything |
| `duplicate-line` | `Ctrl+D` |  | duplicate the line, or the selected lines |
| `delete-line` | `Ctrl+L` |  | delete the line, or the selected lines |
| `move-line-up` | `Ctrl+Shift+Up` | `Alt+Up` | move the line, or the selected lines, up one |
| `move-line-down` | `Ctrl+Shift+Down` | `Alt+Down` | move them down one |
| `comment` | `Ctrl+/`, `Ctrl+Q` | `Alt+;` | comment the lines, or uncomment them if all are comments |
| `indent` | `Tab` | `Tab` | indent the selected lines; with none, to the next stop |
| `unindent` | `Shift+Tab` | `Shift+Tab` | take one indent off the line, or the selected lines |
| `left` |  | `Ctrl+B`, `Left` | back a character |
| `right` |  | `Ctrl+F`, `Right` | forward a character |
| `up` |  | `Ctrl+P`, `Up` | up a line |
| `down` |  | `Ctrl+N`, `Down` | down a line |
| `word-left` |  | `Alt+B`, `Ctrl+Left` | back a word |
| `word-right` |  | `Alt+F`, `Ctrl+Right` | forward a word |
| `line-start` | `Home` | `Ctrl+A`, `Home` | the start of the line (its first non-blank, then column 1) |
| `line-end` |  | `Ctrl+E`, `End` | the end of the line |
| `page-up` |  | `Alt+V`, `Ctrl+Z`, `PgUp` | up a page |
| `page-down` |  | `Ctrl+V`, `PgDown` | down a page |
| `top` |  | `Alt+<`, `Ctrl+Home` | the top of the buffer |
| `bottom` |  | `Alt+>`, `Ctrl+End` | the bottom of the buffer |
| `goto-line` | `Ctrl+G` | `Alt+G` | go to a line by its number |
| `set-mark` |  | `Alt+.`, `Ctrl+Space` | set the mark here: movement selects from it |
| `swap-mark` |  | `Ctrl+X Ctrl+X` | exchange the cursor and the mark |
| `kill-line` |  | `Ctrl+K` | kill to the end of the line (at the end: the line break) |
| `kill-word` |  | `Alt+D` | kill the word after the cursor |
| `kill-word-back` |  | `Alt+Backspace` | kill the word before the cursor |
| `delete-char` |  | `Ctrl+D` | delete the character under the cursor |
| `open-line` |  | `Ctrl+O` | open a line: break here and stay |
| `transpose` |  | `Ctrl+T` | exchange the two characters around the cursor |
| `recenter` |  | `Ctrl+L` | bring the cursor's line to the middle of the view |
| `quit` | `Esc` | `Ctrl+G` | abandon: a prefix typed, a search, the mark, the selection |
| `find` | `Ctrl+F` | `Ctrl+S` | find, forward, as you type |
| `find-back` |  | `Ctrl+R` | find, backward |
| `find-next` | `F3` |  | the next match |
| `find-prev` | `Shift+F3` |  | the match before |
| `replace` | `Ctrl+H` | `Alt+%`, `Alt+R` | find and replace |
| `help` | `F1` | `Alt+?`, `F1` | help on the name at the cursor |
| `console` | `F12` | `Ctrl+X O` | to the console |

What the window does not do is listed in KNOWN_LIMITATIONS.md under "The
window". The short of it: the editor is for scripts and runs them through
the prompt, there is no colour in the console beyond the prompt and the
red of an error,
the Docs pane's Find is plain text and not a regular expression, the Data
pane cannot be read while a computation runs (cells it had not drawn show
a dot until the prompt returns), and nothing in it can be edited.

## Embedding Cozy in a C program

`make lib` builds `build/libcozy.a`: the interpreter without its REPL,
behind the functions of `cozy.h`. A C program opens a session, hands
it Cozy source as text, and reads results back — printed, as the REPL
would show them, or as numbers. The numbers do not go through text:
`cozy_matrix` hands over a global's elements as doubles, row-major.

```c
#include <stdio.h>
#include "cozy.h"

int main(void)
{
    cozy_open();
    cozy_eval("load(\"dsge\")");
    cozy_eval("let s = dsge.solve(dsge.model(dsge.nk()), {phi_pi = 1.5});"
              "let P = s.P; let Q = s.Q;");
    if (!cozy_ok()) { fputs(cozy_output(), stderr); return 1; }

    int n, k, rows, cols;
    const double *P = cozy_matrix("P", &n, &cols);     /* y = P y(-1) + Q e */
    const double *Q = cozy_matrix("Q", &rows, &k);
    printf("inflation's response to a policy shock: %.6f\n", Q[1 * k + 1]);
    printf("persistence of the natural rate:        %.6f\n", P[3 * n + 3]);
    return 0;
}
```

    make lib
    cc -I. doc/embed_example.c build/libcozy.a -lm -o embed_example

| Function | What it does |
|---|---|
| `cozy_open()` | start the session; once, first |
| `cozy_eval(source)` | run a line, several statements or a whole file's text; returns what it printed |
| `cozy_ok()` | whether the last `cozy_eval` ran without a parse or runtime error |
| `cozy_output()` | the text the last `cozy_eval` returned |
| `cozy_matrix(name, &rows, &cols)` | a numeric global as doubles, row-major; a scalar is 1 x 1; `NULL` if absent or not real numeric |
| `cozy_scalar(name, &value)` | a numeric global as one double |
| `cozy_string(name)` | a string global |
| `cozy_set_home(dir)` | where `load` finds the packages: a Cozy checkout or an installed `share/cozy`; before the first `load` |
| `cozy_version()` | the interpreter's version |

A host that evaluates one formula many times, a spreadsheet for example,
compiles it once and calls it with values of its own:

```c
cozy_open();
cozy_set_home("/path/to/cozy");          /* the directory that holds packages/ */
cozy_eval("load(\"finance\")");          /* trusted setup first */
cozy_sandbox();                          /* then nothing but pure functions */

char err[256];
double col[3] = {1, 2, 3}, d;
CozyExpr *f = cozy_compile("x, y", "sum(x) / y", err, sizeof err);
CozyValue *a[2] = { cozy_mat(3, 1, col), cozy_num(2) };
CozyValue *r = cozy_call(f, a, 2, err, sizeof err);
if (r && cozy_to_double(r, &d)) printf("%g\n", d);          /* 3 */
cozy_release(r); cozy_release(a[0]); cozy_release(a[1]);
cozy_expr_free(f);
```

| Function | What it does |
|---|---|
| `cozy_compile(params, body, err, n)` | compile `fn params -> body` once; `NULL` and a message on a parse error |
| `cozy_call(f, args, nargs, err, n)` | call it; `NULL` and a message on a runtime error |
| `cozy_expr_free(f)` | free it |
| `cozy_null()`, `cozy_bool(b)`, `cozy_num(x)`, `cozy_mat(rows, cols, data)`, `cozy_str(s)` | make a value; matrices are row-major |
| `cozy_retain(v)`, `cozy_release(v)` | hold a value, let it go; values are reference-counted and never change |
| `cozy_kind(v)`, `cozy_dims(v, &rows, &cols)` | what a value is, and its size |
| `cozy_to_double(v, &x)`, `cozy_copy_matrix(v, out, cap)`, `cozy_to_string(v)`, `cozy_field(rec, name)` | read a value |
| `cozy_format(v)` | the text the prompt would show; the caller frees it |
| `cozy_sandbox()`, `cozy_is_sandboxed()` | from here on only the builtins on the pure list run |

`cozy_sandbox` cannot be undone in a session. After it, files, processes,
`eval`, `load`, printing and `format` are refused with an error, so load
packages before the call. The list is one of what is allowed: a builtin
added to Cozy later is refused until its name is put there. A compiled
expression can no longer change the workspace either: `npv = fn r, c -> 0`
is an error, so one formula cannot alter what another one computes, while
names it declares with `let` are its own, and `cozy_eval`, which is the
host speaking, still defines and assigns. One array or string may take at
most 1.6 GB. How long a call runs, and what many values take together, are
left to the host. `make lib-asan`
builds the same library with the address and undefined-behaviour
sanitizers, for a host that tests itself under them.

There is one session per process and it is not thread-safe. A returned
matrix belongs to the library; four may be held at once before the oldest
buffer is reused, so copy what must last. Because `cozy_eval` accepts a
whole file's text, a host can carry a package inside itself — as a string
compiled into the program — and need neither `load` nor a packages
directory at run time; that is how a program built for the browser, or one
meant to run from anywhere, uses a package. A build with `BACKEND=openblas`
or `OPTIM=nlopt` makes a library that needs those libraries at link time
too. The example above is `doc/embed_example.c`, which `make test` compiles
and runs (`tests/run_embed.sh`), along with a test of every function.

## Editors

**Emacs.** `editors/cozy-mode.el` provides a major mode for `.cz` files:
syntax highlighting (the builtin list is generated from the interpreter's own
documentation table, so it cannot drift), `%` comments, block-aware
indentation, and an inferior REPL. Put the file on your `load-path` and
`(require 'cozy-mode)`; then `M-x run-cozy` starts the REPL, and from
any `.cz` buffer `C-c C-r` sends the region, `C-c C-b` the buffer,
`C-c C-l` loads the file, `C-c C-z` jumps to the REPL. On GitHub, a
`.gitattributes` rule highlights `.cz` as Octave — close enough until
linguist learns Cozy.

### The workspace stays readable: load groups

`load` remembers which names each file defined, and `who` collapses
every loaded file to one summary line — so after a package-heavy
session your own definitions stay findable at a glance. `who("name")`
(the file's basename, or its full path) opens a shelf in full;
`who("all")` restores the flat listing; the kind filters
(`who("functions")`, `who("vars")`, ...) remain flat, as before.

```
cozy> load("packages/scatter.cz")
cozy> let zq = 5
5
cozy> who
  packages/scatter.cz      3 names   (who("scatter") to list)
  zq           int        = 5
cozy> who("scatter")
  scatter      function   (2 params)
  scatter_titled function   (3 params)
  jitter       function   (2 params)
```

Re-loading a file replaces its shelf; `clear`ed names drop from the
counts; and `clear("scatter")` unloads a whole shelf — every member
removed, the summary line gone, your own names untouched (a variable
with the same name as a shelf wins the dispute). The registry follows
names, not values — a rebound name stays on its shelf.

```
cozy> load("packages/scatter.cz")
cozy> let zq = 5
5
cozy> clear("scatter"); who
  packages/scatter.cz      2 names   (who("scatter") to list)
  zq           int        = 5
```


## 17. Builtin reference

*Generated from the interpreter's own documentation table (the same data
`help` shows), so it cannot drift from the implementation.*

### Core & introspection

| Signature | Description |
|---|---|
| `print(...) \| print(tmpl, ...)` | print values; template fills {} in order; {:[-][w][.p][f\|e\|g]} formats a hole ({{ }} literal) |
| `fields(r)` | the record's field names, as a string column |
| `getfield(r, name)` | dynamic field read; error if the record has no such field |
| `setfield(r, name, v)` | a new record with the field replaced or appended; r is untouched |
| `error(msg) \| error(tmpl, ...)` | raise a runtime error (fmt-style template) |
| `assert(cond) \| assert(cond, tmpl, ...)` | error unless cond is true |
| `try(f) \| try(f, default)` | call f(), a function of no arguments, and answer whether or not it raises: try(f) gives {ok, value, error, trace} (value is null and error the message if it raised); try(f, default) gives the value, or default if it raised. Wrap the call to protect: try(fn -> fit(x)). An interrupt is not caught |
| `version` | the interpreter version, as a string |
| `buildinfo()` | build introspection -> {backend, version, built}; backend names the linear-algebra kernels |
| `now` | current local date and time: {y, m, d, h, mi, s} |
| `whov \| whov("sorted")` | your variables only (shorthand for who("vars")) |
| `whof \| whof("sorted")` | your functions only (shorthand for who("functions")) |
| `whor \| whor("sorted")` | your records only (shorthand for who("records")) |
| `whos` | the whole workspace, sorted by name (who("sorted")) |
| `who \| who("functions", "sorted") \| who("pkg")` | list the workspace: a loaded package as one line, then your names; who("pkg") lists what a package exports; filter by "records"/"functions"/"vars", add "sorted" for name order. At the prompt the words can go bare: who dist |
| `help / help(x) / help("name") / help name` | help lists every builtin; help(name) or help("name") describes a function, lists a record's fields or what a loaded package exports, or follows a path such as norm.cdf (a package's function is shown under the name it is called by); a bare name is looked up, not run. At the prompt the words can go bare: help norm.cdf. To find a function by what it does, lookfor("words") |
| `lookfor("words") \| lookfor words` | find things by what they do: searches the names and descriptions of every builtin and every package function (loaded or not: it says which package to load) and the text of the manual, the book and the packages guide, section by section. Several words must all appear; case does not matter. The bare-words form works at the prompt |
| `system(cmd)` | run a shell command string; return its exit status |
| `dis(f)` | disassemble a function's bytecode (compiler/VM introspection) |
| `format / format(n) / format(mode, digits)` | number display: format(n) sets SIGNIFICANT digits; format("fixed", d) / format("sci", d) / format("auto", d) set the mode and digits explicitly; format() shows the current setting |
| `size(x)` | [rows, cols] of x (a scalar is 1x1); for a tensor, the extent of each of its axes |
| `scalar(x)` | the element of a 1x1 array as a true scalar (a matrix product is always a matrix: u' * u is 1x1); a scalar passes through |
| `int(x)` | a whole Float as an Int, a Bool as 1 or 0 (elementwise; an Int passes through). Never rounds: floor, ceil, round or trunc first — they give Floats, and dimensions and indices must be Int |
| `float(x)` | an Int as a Float, a Bool as 1.0 or 0.0 (elementwise; Float, complex and dual pass through): float(x > 0) is the dummy variable |
| `kind(x)` | what x is, by the name the error messages use: "Int", "Float", "Bool", "String", "Complex", "Date", "Dual", "HDual", "Null", "Array", "Sparse", "Tensor", "Record", "Closure" (a function written in Cozy) or "Builtin". Answers for every value and never raises. An array is an "Array" whatever it holds, a 1x1 array included: elt says what it holds |
| `elt(x)` | what an array holds, by the same names as kind: "Int", "Float", "Bool", "String", "Complex", "Date", "Dual" or "HDual". An empty array still knows. A sparse matrix holds "Float" or "Complex" and a tensor "Float". Of anything that is not one of the three, elt(x) is kind(x), so elt(x) == "String" asks "a string or strings?" of any value |
| `length(x)` | longest dimension of x (0 if empty) |
| `numel(x)` | number of elements (rows*cols; for a tensor, the product of its extents) |
| `save("file.cz")` | write all variables and functions as reloadable source (restore with load) |
| `body(f)` | print the source of a user-defined function |
| `load("name" \| "file.cz")` | run a package or a library of definitions in the current session, quietly; bare names search packages/, $COZY_PATH, and beside the binary (a miss names every place tried). A file of plain definitions: its let-bindings persist and who groups them under the file. A package (a file with an export line, as every standard package is): the workspace gets the exported names only, see export. For a script that should show its work, run("file.cz") |
| `export("name", ...)` | at the top level of a file that load() reads: name what the workspace gets. A file with an export line is a package with names of its own: its other lets stay inside it, its functions read those names and the standard library (never the workspace), and who lists the exported names as the package. load checks every name the package's functions use, and refuses the file if one is neither its own nor the standard library's. A file without an export line is loaded as plain definitions, every name the workspace's |
| `run("file.cz") \| run("file.cz", "quiet")` | run a script in the current session, exactly as cozy file.cz does from the shell: every statement that does not end in ; shows its value. The path is taken as written (cd and pwd say where you are). "quiet" silences the echo, leaving only print(); a script run from inside a quiet file is quiet too |
| `eval("code") \| eval("code", "pkg")` | run a string as Cozy code in this session; returns the last value. With the name of a loaded package that has an export line, the string reads and assigns that package's own names, helpers included: the door for looking inside and for testing a helper (it adds no names) |
| `names() \| names("vars"\|"funcs")` | your workspace names as a sorted string column (the programmatic who) |
| `clear() \| clear("a", ...)` | remove all user variables, or the named ones; clearing a shadow restores the standard-library original |
| `keep("a", "b", ...)` | remove all user variables except the named ones (the complement of clear) |
| `mem` | print workspace size (variables) and peak process memory |
| `tic` | start the wall-clock timer (monotonic) |
| `toc` | seconds elapsed since tic |
| `ast(f)` | quote a function: its body as a symb-style record tree ({op, l, r, ...}); params as a string row |
| `date("2024-03-15") \| date(y, m, d)` | a calendar Date (days since 1970-01-01 UTC, fractional time); strict algebra: Date +- number -> Date, Date - Date -> days, anything else errors |
| `datestr(d)` | a date rendered "YYYY-MM-DD[ HH:MM:SS]" as a string |
| `today()` | the current UTC date |
| `year(d)` | calendar year of a date or date column |
| `month(d)` | calendar month (1-12) of a date or date column |
| `day(d)` | day of month of a date or date column |
| `quarter(d)` | calendar quarter (1-4) of a date or date column |
| `weekday(d)` | day of week, Monday = 1 .. Sunday = 7 |
| `packeur` | interactive package picker: a checklist of the .cz packages beside the session (arrows/jk move, space toggles, Enter applies, q cancels); headless stdin drives it in scripts |

### Strings

| Signature | Description |
|---|---|
| `upper(s)` | uppercase (ASCII bytes) |
| `lower(s)` | lowercase (ASCII bytes) |
| `trim(s)` | strip leading and trailing whitespace |
| `contains(s, sub)` | true if sub occurs in s |
| `startswith(s, p)` | true if s begins with p |
| `endswith(s, p)` | true if s ends with p |
| `strrep(s, old, new)` | replace every occurrence of old with new |
| `str(x)` | the display text of any value, as a string |
| `num(s)` | parse a string as a number (Int if exact, else Float) |
| `fmt(tmpl, ...)` | print's template, returned as a string instead of printed |
| `strsplit(s, sep)` | split a string on a separator, giving a string row vector |
| `strfind(s, pat)` | 1-based start positions of every occurrence of pat in s (overlapping), [] if none |
| `strjoin(a, sep)` | join a string array with a separator |

### REPL commands

| Signature | Description |
|---|---|
| `exit \| exit(code)` | end the session (also: quit) |
| `manual [doc]` | page rendered documentation: manual, manual book\|packages\|changelog\|lessons\|design\|readme |
| `pretty on\|off` | aligned multi-line matrix display (default on in the REPL) |
| `more on\|off` | page long output through $PAGER |
| `tutor [N \| restart \| off]` | the interactive tutor: lessons at the prompt that check what you type (hint, skip, back, again, lessons while it runs); tutor resumes where you stopped, tutor N opens lesson N |

### Solvers

| Signature | Description |
|---|---|
| `fzero(f, a, b)` | root of f in [a, b] (Brent; f(a), f(b) must differ in sign) |
| `fminbnd(f, a, b)` | minimum of f on [a, b] (Brent) -> {x, fx} |
| `integral(f, a, b[, tol])` | definite integral (adaptive Simpson, finite limits; default tol 1e-10); f(x) may be complex |
| `interp1(x, y, xq[, method[, outside]])` | interpolate the points (x, y) at xq; x increasing. method: "linear" (default), "nearest", "previous", "next", "pchip" (shape-preserving cubic) or "spline" (not-a-knot cubic). Outside the range of x: nan, or the number given as the fifth argument, or "extrap" to continue the end piece. A matrix y is a series per column. y may be complex: each part is interpolated |

### Data files

| Signature | Description |
|---|---|
| `readcsv(file[, opts])` | numeric CSV -> Float matrix; empty cells are nan; opts: {delim, skip} |
| `writecsv(file, A[, opts])` | matrix -> CSV, full precision (round-trips); opts: {delim} |
| `readtable(file[, opts])` | CSV with a header -> record of column vectors named from the header |
| `pwd` | the current working directory, as a string |
| `cd("dir") \| cd` | change the working directory (persists, unlike !cd); bare cd goes home |
| `ls \| ls("dir") \| ls("*.cz")` | directory listing as a string array (globs supported) |
| `input("prompt")` | read one line from the keyboard as a string (edited like the prompt; Ctrl-C interrupts) |
| `pause() \| pause("msg")` | wait for Enter before continuing (Ctrl-C interrupts) |

### Plotting

| Signature | Description |
|---|---|
| `plot(y) \| plot(x, y) \| plot(x, Y, opts)` | line plot via gnuplot; Y columns are series; opts: style string or {title, xlabel, ylabel, style, logx, logy, grid, xrange, yrange, label, label1..labelN} |
| `hist(y[, nbins][, opts])` | histogram via gnuplot; opts as in plot (yrange to anchor the axis, label for the legend) |

### sparse

| Signature | Description |
|---|---|
| `sparse(A) / sparse(i, j, v, m, n)` | a sparse (CSR) matrix from a dense one, or from 1-based triplets (duplicates summed) |
| `dense(S)` | the dense matrix a sparse one represents (the explicit gate in the promotion law) |
| `nnz(A)` | the number of stored nonzeros (sparse) or nonzero entries (dense) |
| `speye(n)` | the n-by-n sparse identity |
| `sprand(m, n, d)` | a sparse m-by-n matrix with ~d*m*n uniform(0,1) entries at distinct random positions |
| `sprandn(m, n, d)` | like sprand with standard-normal values |

### Array construction

| Signature | Description |
|---|---|
| `zeros(r, c)` | r-by-c matrix of zeros |
| `ones(r, c)` | r-by-c matrix of ones |
| `eye(n)` | n-by-n identity matrix |
| `diag(x)` | vector -> diagonal matrix; matrix -> its diagonal as a column |
| `linspace(a, b, n)` | row of n points evenly spaced from a to b inclusive |
| `reshape(A, r, c)` | reinterpret A's elements as r-by-c (row-major), element count must match. A tensor may be given: its elements laid out as a matrix, the last index running fastest |
| `repmat(A, m, n)` | A repeated in an m-by-n grid of copies |
| `tile(v, A)` | v stretched to A's shape: a scalar, a row as wide as A or a column as tall (only scalars broadcast by themselves) |

### Reductions

| Signature | Description |
|---|---|
| `sum(A) \| sum(A, dim) \| sum(..., "omit")` | sum of all elements, or along a dimension: dim 1 works down each column and gives a row, dim 2 works across each row and gives a column. nan is missing data and propagates; "omit" (always the last argument) skips it |
| `prod(A) \| prod(A, dim)` | product of all elements, or along a dimension: dim 1 works down each column and gives a row, dim 2 works across each row and gives a column |
| `cov(X[, w]) \| cov(x, y[, w])` | covariance matrix of X's columns (rows = observations), or scalar cov of two vectors; w as in var. Of complex data, the mean of x times the conjugate of y, less their means: a Hermitian matrix |
| `corr(X) \| corr(x, y)` | Pearson correlation matrix of X's columns, or scalar correlation of two vectors; complex data as in cov |
| `var(A) \| var(A, w) \| var(A, w, dim) \| var(..., "omit")` | variance (of complex data the mean of \|z - mean\|^2, a real number); w = 0 divides by N-1 (the default; [] also means it), w = 1 by N. Along a dimension: dim 1 works down each column and gives a row, dim 2 works across each row and gives a column. nan is missing data and propagates; "omit" (always the last argument) skips it |
| `std(A) \| std(A, w) \| std(A, w, dim) \| std(..., "omit")` | standard deviation (the square root of var, same w and same forms). Along a dimension: dim 1 works down each column and gives a row, dim 2 works across each row and gives a column. nan is missing data and propagates; "omit" (always the last argument) skips it |
| `median(A) \| median(A, dim) \| median(..., "omit")` | median of all elements, or along a dimension: dim 1 works down each column and gives a row, dim 2 works across each row and gives a column. nan is missing data and propagates; "omit" (always the last argument) skips it |
| `quantile(x, p) \| quantile(x, p, "omit")` | quantile(s) of the data at probability p (scalar or vector); linear interpolation; nan propagates, "omit" skips it |
| `mean(A) \| mean(A, dim) \| mean(..., "omit")` | mean of all elements, or along a dimension: mean(A, 1) is the row of column means, mean(A, 2) the column of row means. nan is missing data and propagates; "omit" (always the last argument) skips it |
| `sumsq(A) \| sumsq(A, dim) \| sumsq(..., "omit")` | sum of squares, sum(A .^ 2) said once: u'u as a scalar, a residual sum of squares. Along a dimension: dim 1 works down each column and gives a row, dim 2 works across each row and gives a column. A complex entry counts \|z\|^2. nan is missing data and propagates; "omit" (always the last argument) skips it |
| `demean(v) \| demean(A, dim) \| demean(..., "omit")` | the data minus its mean. A vector needs nothing more; a matrix must say which means: demean(A, 1) takes each column's mean off that column, demean(A, 2) each row's. With "omit" the means skip nan, which stays nan in the result |
| `min(A) \| min(a, b) \| min(A, [], dim) \| min(..., "omit")` | smallest element; elementwise min of two; or along a dimension (the [] holds the place of b): dim 1 works down each column and gives a row, dim 2 works across each row and gives a column. nan is missing data and propagates; "omit" (always the last argument) skips it |
| `max(A) \| max(a, b) \| max(A, [], dim) \| max(..., "omit")` | largest element; elementwise max of two; or along a dimension (the [] holds the place of b): dim 1 works down each column and gives a row, dim 2 works across each row and gives a column. nan is missing data and propagates; "omit" (always the last argument) skips it |
| `any(mask) \| any(mask, dim)` | true if any element is nonzero/true (overall or along dim) |
| `all(mask) \| all(mask, dim)` | true if every element is nonzero/true (overall or along dim) |

### Constants

| Signature | Description |
|---|---|
| `pi` | 3.14159..., the circle constant |
| `e` | 2.71828..., Euler's number |
| `eulergamma` | 0.57722..., the Euler-Mascheroni constant |
| `phi` | 1.61803..., the golden ratio |
| `eps` | machine epsilon for Float (2^-52) |
| `inf` | positive infinity (Float) |
| `nan` | not-a-number (Float); nan never equals anything, itself included |

### Array utilities

| Signature | Description |
|---|---|
| `unique(A)` | sorted distinct elements; vectors keep orientation, matrices flatten to a row; every nan is kept, last; complex numbers go by real part, then imaginary |
| `sort(A) \| sort(A, "desc")` | ascending sort, or descending with "desc": a vector as a whole, a matrix by column; nan sorts last in both directions |
| `find(mask)` | 1-based positions of nonzero/true elements (row-major) |
| `order(x) \| order(x, "desc")` | the positions that sort a vector: x[order(x)] is sort(x). Stable (equal elements keep their order); nan last in both directions; numbers or strings |
| `argmax(x) \| argmax(x, "omit")` | position of the first largest element (row-major, as find counts). A missing element (nan) is an error; "omit" passes over the missing |
| `argmin(x) \| argmin(x, "omit")` | position of the first smallest element (row-major, as find counts). A missing element (nan) is an error; "omit" passes over the missing |
| `match(x, table)` | for each element of x, the position of its first occurrence in table, or 0; shaped as x. Numbers among numbers, strings among strings; nan matches nothing; complex numbers match when both parts are equal. Membership and joins are built on it (load("set") for ismember, union, intersect, setdiff) |
| `pick(mask, a, b)` | elementwise select: a where the mask is true, else b |
| `cumsum(A)` | cumulative sum along a vector, or down each column |
| `cumprod(A)` | cumulative product along a vector, or down each column |
| `diff(A)` | consecutive differences along a vector, or down each column |
| `flipud(A)` | reverse row order (flip up-down) |
| `fliplr(A)` | reverse column order (flip left-right) |

### Mathematical functions

| Signature | Description |
|---|---|
| `abs(x)` | absolute value, or complex magnitude |
| `sqrt(x)` | square root (complex result for negative reals; nan stays a real nan) |
| `cbrt(x)` | real cube root |
| `exp(x)` | e raised to the x (complex-aware) |
| `log(x)` | natural logarithm (complex for negatives; nan stays a real nan) |
| `ln(x)` | natural logarithm (alias for log) |
| `log10(x)` | base-10 logarithm (complex for negatives) |
| `log2(x)` | base-2 logarithm (complex for negatives) |
| `sign(x)` | -1 / 0 / +1 by sign (nan for nan); z/\|z\| for complex |
| `floor(x)` | round toward -infinity (componentwise on complex) |
| `ceil(x)` | round toward +infinity (componentwise on complex) |
| `round(x)` | round to nearest (componentwise on complex) |
| `trunc(x)` | round toward zero |
| `hypot(a, b)` | sqrt(a^2 + b^2) without overflow (elementwise; differentiates through dual numbers) |
| `mod(a, b)` | modulo, result takes the sign of b (elementwise) |
| `rem(a, b)` | remainder, result takes the sign of a (elementwise) |
| `gamma(x)` | gamma function (real, elementwise) |
| `erf(x)` | error function (real, elementwise) |
| `erfc(x)` | complementary error function 1 - erf(x) |
| `beta(a, b)` | beta function (a, b > 0, elementwise) |
| `lbeta(a, b)` | log of the beta function |
| `gammainc(x, a)` | regularized lower incomplete gamma P(a, x) (the chi^2 CDF) |
| `betainc(x, a, b)` | regularized incomplete beta I_x(a, b) (Student-t / F CDFs) |
| `norminv(p)` | standard normal quantile (inverse CDF) |
| `digamma(x)` | digamma psi(x) = d/dx log gamma(x) |
| `besselj(n, x)` | Bessel function of the first kind, integer order n |
| `bessely(n, x)` | Bessel function of the second kind, integer order n (x > 0) |
| `lgamma(x)` | log of \|gamma(x)\| (real, elementwise) |

### tensor

| Signature | Description |
|---|---|
| `tensor(dims) \| tensor(dims, values)` | a tensor: real numbers on 3 to 8 axes, with the extents in dims. Zeros, or the values (a real array or a tensor with as many elements, taken row by row, the last index running fastest; or one number for all). T[i, j, k] is an element; an Int index drops its axis and a colon or range keeps it, and what is left with two axes is a matrix, with one a column: T[1, :, :] is a matrix like any other. Tensors add to one of their own shape and scale by a number; see contract, outer, permute |
| `contract(A, B, i, j) \| contract(T, i, j)` | sum over axis i of A against axis j of B (which must have one extent); the result has A's other axes, then B's. i and j may be vectors of Ints, to sum over several pairs at once. A and B are tensors, matrices or vectors: contract(A, B, 2, 1) of two matrices is A * B. With one operand, contract(T, i, j) is its trace over two of its own axes. A result with two axes is a matrix, with one a column, with none a number |
| `outer(a, b, ...)` | the outer product: every product of one element from each argument, on the axes of all of them in turn. outer(u, v) of two vectors is the matrix u * v.'; three vectors make a tensor of three axes. The arguments are vectors, matrices, tensors or numbers (2 to 8 of them, 8 axes at most). Complex ones are not conjugated, and give at most two axes: a tensor is real |
| `permute(T, p)` | the axes of a tensor reordered: axis k of the result is axis p[k] of T (for a matrix this is the transpose, A') |
| `ndims(x)` | how many axes x has: 3 to 8 for a tensor, 2 for an array (a matrix, a vector) or a sparse matrix, 0 for a number or anything else |
| `coskew(X)` | the co-skewness tensor of the columns of X (rows are observations): element [i, j, k] is the mean of z_i * z_j * z_k, z being X less its column means. Three axes of n for n columns. A moment: divided by the number of rows. The third moment of the portfolio X * w is this contracted with w three times |
| `cokurt(X)` | the co-kurtosis tensor of the columns of X (rows are observations): element [i, j, k, l] is the mean of z_i * z_j * z_k * z_l, z being X less its column means. Four axes of n for n columns; divided by the number of rows |

### autodiff

| Signature | Description |
|---|---|
| `tapegrad(f, x)` | the gradient of f at x in reverse mode: f is evaluated once on values that record every operation done to them (a tape), and the record is played backwards, which gives the derivative by every element of x at once. A column, one entry for each element of x (a number for a number). The cost is a few evaluations of f whatever the size of x, where forward mode (dual) costs one pass for each element. It raises where reverse mode cannot answer: a value or derivative that is not finite, pmap or dual() inside f, an operation the tape does not reach. grad in autodiff.cz uses it from 8 variables up and falls back to forward mode when it raises |
| `dual(a, b)` | the dual number a + b*eps with eps^2 = 0 (elementwise; dual(x, seed) seeds a derivative direction) |
| `dualval(x)` | the value part of a dual; a plain number passes through (total, so constant branches differentiate) |
| `dualeps(x)` | the eps (derivative) part of a dual; 0 for a plain number |
| `hdual(x, s1, s2)` | the hyper-dual x + s1*eps1 + s2*eps2 (optional 4th arg seeds eps1*eps2); one pass carries an exact mixed second partial |
| `hdualval(x)` | the value part of a hyper-dual; plain numbers pass through |
| `hdual12(x)` | the eps1*eps2 (second-derivative) part; 0 for a plain number |

### Linear algebra

| Signature | Description |
|---|---|
| `kron(A, B)` | Kronecker product: (m x n) kron (p x q) -> (mp x nq) |
| `dot(a, b)` | inner product of two vectors |
| `norm(x) \| norm(x, p)` | vector p-norm (p = 1 or 2, default 2); matrix Frobenius norm |
| `trace(A)` | sum of the diagonal |
| `det(A)` | determinant via LU. Takes a matrix of duals or hyper-duals: det keeps its derivatives at a singular matrix (it is a polynomial in the entries) |
| `inv(A)` | matrix inverse (solves A \ I). A matrix that is singular to working precision is refused, as by A \ b, and the dependent column named; a nan or an inf in A makes every entry nan. Takes a matrix of duals or hyper-duals, as A \ B and B / A do: d inv(A) = -inv(A) dA inv(A) |
| `rcond(A)` | reciprocal condition number in the 1-norm, 1 / (norm1(A) * norm1(inv(A))): 1 is perfect, about 1e-16 is singular to rounding, 0 is singular. It does not see through bad scaling, as the test in A \ b does: rcond([1, 0; 0, 1e-20]) is 1e-20 and the system is sound |
| `lu(A)` | LU with partial pivoting -> {L, U, p}, so P*A = L*U. A sparse A gives {L, U, p, q} with sparse triangular factors and A[p, q] = L*U (the columns are reordered too, to keep the factors sparse); lusolve uses it |
| `lusolve(F, B)` | solve A x = B from F = lu(A) of a sparse A: the factorization is done once and each call is two triangular solves. B is a column, or a matrix of right-hand sides |
| `qr(A) \| qr(A, "thin")` | Householder QR -> {Q, R} (real or complex). qr(A) has Q square, m by m. qr(A, "thin") has Q with min(m, n) columns and R with as many rows: the one to use when A has far more rows than columns (a regression's X) |
| `chol(A)` | Cholesky factor L (lower), L*L' = A (SPD / Hermitian PD). Reads the lower triangle of A. Takes a matrix of duals or hyper-duals: 2 * sum(log(diag(chol(S)))) is log det(S) with its derivatives |
| `ksmooth(Y, model[, opts])` | simultaneous Kalman smoother: solves J X = h for the state path of {F, Q, H = [H0, ..., Hp], R[, a0, P0, c, d]}; NaN in Y is missing -> {x, sd, P, P1.., loglik, logdetJ, nobs, lags}; opts {cov, wy, wx, stats (EM sums), fit (yhat, ysd)} |
| `eig(A)` | eigendecomposition -> {values, vectors}; Hermitian (ascending real) or general (complex) |
| `schur(A) \| schur(A, "complex")` | Schur decomposition -> {U, T}, A = U*T*U' with U unitary. Real A: T quasi-triangular, a 2x2 block per complex pair of eigenvalues; "complex", or complex A: T triangular |
| `ordschur(s, select)` | reorder a Schur form s = {U, T} -> {U, T, k}: the selected eigenvalues come first, k of them, and U*T*U' is unchanged. select: a logical vector over the diagonal of T, or "udi" / "udo" (inside / outside the unit disc), "lhp" / "rhp" (negative / positive real part) |
| `svd(A)` | thin SVD -> {U, S, V}, A = U*diag(S)*V' (S descending) |
| `pinv(A) \| pinv(A, tol)` | Moore-Penrose inverse of a matrix of any shape, by the SVD: pinv(A) * b is the least-squares solution of smallest norm. Singular values not above tol (default max(m, n) * eps * the largest) are treated as zero |
| `rank(A) \| rank(A, tol)` | the number of singular values above tol (default max(m, n) * eps * the largest) |
| `nullspace(A) \| nullspace(A, tol)` | an orthonormal basis of { x : A x = 0 }, one vector per column (n by n - rank; no columns if only 0 is sent to 0). The largest entry of each column is positive; with several columns, which basis of the space is returned depends on the backend |
| `expm(A)` | the matrix exponential of a square matrix, real or complex (scaling and squaring with the degree-13 Pade approximant); exp(A) is the elementwise one |

### Trigonometric & hyperbolic

| Signature | Description |
|---|---|
| `sin(x)` | sine (complex-aware, elementwise) |
| `cos(x)` | cosine (complex-aware, elementwise) |
| `tan(x)` | tangent (complex-aware, elementwise) |
| `asin(x)` | arcsine (complex outside [-1, 1]) |
| `acos(x)` | arccosine (complex outside [-1, 1]) |
| `atan(x)` | arctangent (complex-aware) |
| `atan2(y, x)` | two-argument arctangent (elementwise; differentiates through dual numbers) |
| `sinh(x)` | hyperbolic sine (complex-aware) |
| `cosh(x)` | hyperbolic cosine (complex-aware) |
| `tanh(x)` | hyperbolic tangent (complex-aware) |
| `asinh(x)` | inverse hyperbolic sine (complex-aware) |
| `acosh(x)` | inverse hyperbolic cosine (complex below 1) |
| `atanh(x)` | inverse hyperbolic tangent (complex outside (-1, 1)) |

### Complex accessors

| Signature | Description |
|---|---|
| `real(z)` | real part (elementwise) |
| `imag(z)` | imaginary part (elementwise) |
| `conj(z)` | complex conjugate (elementwise) |
| `angle(z)` | argument atan2(im, re) (elementwise) |
| `arg(z)` | argument atan2(im, re) (alias for angle) |
| `fft(x) \| fft(x, n)` | discrete Fourier transform of a vector, entry k = sum of x[j] exp(-2 pi i (j-1)(k-1)/n) (numpy and Octave convention); any length, n log n time. A matrix is transformed column by column; fft(x, n) pads with zeros or cuts to n entries first. The answer is complex |
| `ifft(X) \| ifft(X, n)` | inverse discrete Fourier transform: the other sign, divided by n, so ifft(fft(x)) is x. Complex; real(ifft(X)) when the answer is known to be real |

### Random numbers

| Signature | Description |
|---|---|
| `rng(seed)` | reseed the generator (xoshiro256**); same seed, same stream |
| `rand() \| rand(n) \| rand(r, c)` | uniform draws on [0, 1) |
| `randn() \| randn(n) \| randn(r, c)` | standard-normal draws |
| `randi(imax[, r, c]) \| randi([lo, hi], ...)` | uniform random integers |

### Predicates

| Signature | Description |
|---|---|
| `isnan(x)` | elementwise test for NaN -> logical |
| `isinf(x)` | elementwise test for +/-Inf -> logical |
| `isfinite(x)` | elementwise test for a finite value -> logical |

### Higher-order functions

| Signature | Description |
|---|---|
| `map(f, A)` | apply f to each element of A, returning an array of results in the shape of A. If f returns a row or a column for each element, each becomes a row of the answer: n elements and m values each give an n x m matrix |
| `pmap(f, A) \| pmap(f, A, workers)` | map(f, A) with the calls shared among worker processes (one per core, or as many as workers says): the same answer, sooner when each call does real work. A worker starts as a copy of the session, so f sees everything it would see in map; what a call changes stays in its worker, and only its result comes back (a number, a string, or a row or column of them). Each call draws random numbers from a stream of its own, fixed by rng and the element's position, so the answer does not depend on the number of workers. A call that raises is reported with its element. In the browser, and inside a worker, the calls run in sequence with the same streams |

### optimization

| Signature | Description |
|---|---|
| `nlmin(f, x0, opts?)` | professional minimization (NLopt; exact dual gradients); opts: {alg = "slsqp"\|"lbfgs"\|"bobyqa"\|"cobyla", eq, ineq, lb, ub, xtol, maxeval} |

### statistics

| Signature | Description |
|---|---|
| `ismissing(x)` | true where a value is missing: NaN in numerics, "" in strings; composes with mask indexing (x[!ismissing(x)]) |
| `dropmissing(t)` | remove every row of a record-of-columns where any column is missing (NaN or "") |

## 18. Grammar summary

Reserved words: `let in fn if then else end true false null for while do break
continue return`.

```
program    := statement*
statement  := 'let' NAME '=' expr            # binding (global at top level)
            | NAME '=' expr                  # assignment (walks scopes)
            | lvalue '[' indices ']' '=' expr
            | 'for' NAME '=' expr 'do' statement* 'end'
            | 'while' expr 'do' statement* 'end'
            | 'break' | 'continue' | 'return' expr?
            | expr
expr       := 'let' NAME '=' expr 'in' expr
            | 'if' expr 'then' expr ('else' expr)? 'end'
            | 'fn' NAME* '->' expr
            | '(' statement (';' statement)* ')'     # block expression
            | expr binop expr | unop expr | expr postfix
            | NAME | literal | '[' rows ']' | '{' fields '}'
            | expr '|>' expr | expr '|>>' expr | expr '~>' expr
            | expr relop expr relop expr ...   (* one direction; middles bound once *)
            | expr 'where' name '=' expr (',' name '=' expr)*
            | expr '[' name '=' expr ']' expr   (* index-bound reduction *)
postfix    := "'" | ".'" | '(' args ')' | '[' indices ']' | '.' NAME
```

Statements separate by newline or `;` (a trailing `;` also suppresses the REPL
echo). Comments run from `#` or `%` to end of line.

---

*Every example in this manual was executed against the current interpreter;
the builtin reference is generated from the source. If you find a discrepancy,
that is a bug — please report it.*
