# Cozy changelog

## 0.2.25 — unique on dual numbers and dates

### Fixed
- **`unique` gave a wrong answer for dual and hyper-dual numbers**:
  `unique([dual(1, 1), 2])` was `[1]`. It is an error that names the way to do
  it, `unique(dualval(x))`: two equal values can have different derivatives.
- `unique` of dates gave them as day numbers. They stay dates, and a single
  date is taken too.

## 0.2.24 — complex numbers in the statistics

Asked for from the spreadsheet "better", where a column can hold complex
numbers: every function was tried on them, and these were behind the rest.

### Fixed
- **`"omit"` did nothing for complex data, without a word**: `mean([1i, nan,
  2], "omit")` was nan, and so were `sum` and `demean`. An entry is missing when
  either part is nan, as `isnan` has it. `dropmissing` kept such rows; it
  drops them.

### Added
- `var` and `std` of complex data: the mean of `|z - mean|^2`, a real number.
- `cov` and `corr` of complex data: the second argument is conjugated, as in
  numpy, and a covariance matrix is Hermitian.
- `unique` and `match` find equal complex numbers. (`unique` lists them by real
  part, then imaginary; `sort` still refuses, as they have no order.)
- `outer` of complex vectors, matrices and numbers, up to two axes; nothing is
  conjugated. A tensor is still real.
- `interp1` with a complex `y`, and `integral` of a complex function.

## 0.2.23 — a review of the sandbox

A review of what a formula in the spreadsheet "better" can reach. No way
was found to a file or a process; these are the ways that were found to
something else.

### Fixed
- **A matrix literal could write past the end of its block.** Copies of one
  large array, 43 of 1 x 100,000,000, add up to more columns than 32 bits
  hold; the block was made for the wrapped number and filled for the real
  one. The sizes are added in 64 bits, and more than 100,000,000 a side
  is an error.
- **A sandboxed expression could change the workspace**, and so what every
  other expression computes: `npv = fn r, c -> 0`. Now an error, in
  `cozy_call` and `cozy_compile` once `cozy_sandbox` is on. `cozy_eval` is
  the host's and is as before.
- **`cozy_compile` ran more than one function.** A body of
  `1); let sum = fn x -> 0; (fn -> 2` closed the bracket put around it and
  the rest was run at once, in the workspace, before any call. It is a parse
  error, in the sandbox or not.
- **Sources nested too deeply ended the program** (stack overflow): 20,000
  brackets, a chain of 13,000 `+`, 500 functions inside one another. They
  are errors: see KNOWN_LIMITATIONS.md for the numbers. So is a record in a
  record in a record, 300,000 deep: it is freed without recursion, and
  printed down to 100 levels.
- **A value too large for memory ended the program**; it is an error of the
  line. `speye`, `sparse` and `sprand` checked their sizes against 32 bits
  only and then wrote where no memory had been given.
- A text of more than 4 GB from `+`, `strrep` or `strjoin` is refused before
  it is built (it was cut, or overran). Widths and digits in `fmt` and
  `print` go to 10,000 (a longer one overflowed an Int).
- `abs(-9223372036854775807 - 1)` is a Float; it was negative.
- `besselj` and `bessely` take orders up to 1,000,000: a larger one ran for
  minutes and could not be interrupted.

### Changed
- In the sandbox one array or string takes at most 1.6 GB.

### Checked
- tests/134_too_large.test and tests/embed/test_sandbox_reach.c. Besides,
  some 600,000 random calls and small programs over every function the
  sandbox allows, under the address and undefined-behaviour sanitizers.

## 0.2.22 — Cozy inside another program

For the terminal spreadsheet "better", whose cells are Cozy expressions:
a host can compile a formula once, call it many times with its own
values, and shut the door on files and processes first.

### Added
- **Compiled expressions and typed values in `cozy.h`.** `cozy_compile`
  and `cozy_call`, with `CozyValue` handles that are reference-counted:
  constructors, readers, `cozy_format`.
- **`cozy_sandbox()`.** After it only the builtins on a list of pure
  functions (embed.c, `cozy_pure[]`) run; files, processes, `eval`,
  `load`, printing and `format` are refused. A builtin added later is
  refused until it is put on the list. It cannot be undone in a session.
- **`cozy_set_home(dir)`**: where `load` finds the packages when the
  program is not the cozy binary.
- **`make lib-asan`**: the library under the address and
  undefined-behaviour sanitizers.
- The manual's chapter "Embedding Cozy in a C program" covers all of it.

### Changed
- **`npv(r, cfs)` takes a row or a column** of cash flows; it took only a
  row. The first is still at time 0, undiscounted, as on the HP-12C.

### Checked
- tests/embed/ (from tests/run_embed.sh, in `make test`): compile, call
  and the sandbox, plain and under the sanitizers; the sandbox also in a
  session that never loaded a package.
- `make test` on the built-in kernels and on OpenBLAS with NLopt, and
  `make test-asan`. WebAssembly suite 4199 of 4199.
- The manual's new example was compiled and run by hand; no test runs it.
- Not checked here: the window (no Qt 6 on this machine) and macOS; CI
  runs both.

## 0.2.21 — list.cz: a collection of anything

The owner asked whether lists should be a data type. The answer given
was yes for a container and no for what design entry 6 had rejected (a
second kind of array that every function must then accept), with a
package as the first step. His ruling, 2026-12-19: "list.cz package is a
very good idea and we can keep the core language intact. build it."
Design entry 62.

### Added
- **packages/list.cz.** A list holds any values in order: records,
  functions, matrices of different sizes, other lists. Sixteen
  functions, all under the one name `list`: `list.of`, `list.new`,
  `list.from`, `list.push`, `list.get`, `list.set`, `list.len`,
  `list.cat`, `list.pick`, `list.map`, `list.filter`, `list.fold`,
  `list.sortby`, `list.array`, `list.is`, `list.view`.
- **`list.map(f, xs)` takes an array as well as a list and returns a
  list**, so `f` may return anything. That is the way to get a record
  for each element, which the builtin `map` refuses.
- A chapter in the Packages book (21), with transcripts that run; the
  package in the browser build, in `packeur` and in the window's
  Packages pane.

### Not changed
- **The language.** No new kind, no new syntax, no builtin touched. A
  list is a record (`{list_n = n, blocks = {...}}`) and prints as one;
  `list.view` shows it as a list.

### Found while building it
- A list made under one display format could not be read under another.
  The first version named its blocks with `str(k)` of a number that was
  a Float, and `str` writes a Float as `format` says: "b1" under the
  default and "b1.000" under `format(4)`. Found by the chapter's own
  transcript, which sets `format(4)`. The names are made of whole
  numbers now, which `str` writes one way.
- My comment said `list.from` reads a matrix down its columns. It reads
  along the rows, as `A[k]` does; a test I wrote from the comment said
  so.

### Not done
- A list kind in the core, `list.pmap`, comparing two lists, rewriting
  `fred.cz` and `tutor.cz` (which number their own record fields) onto
  it. KNOWN_LIMITATIONS.md, "Packages", has what follows from a list
  being a record.

### Checked
- tests/128_list.test: 96 inputs. What goes in comes out for every kind
  of value; indices at and around the blocks' edges (64, 65, 128, 129);
  a list made under one `format` read under another; Float indices; the
  refusals, word for word.
- The package's 41 docstring examples run (`help(list.pick)` shows
  them), and the chapter's transcripts in the Packages book.
- Planted defects in the package, each through tests/run.sh, the
  docstring check and the books' transcripts: 56, of which 54 caught
  and 2 passed, both a special case for the empty list that did nothing
  the general case does not; removed. Then 6 around that code: 5
  caught, 1 passed (a sort key of two numbers, which no input tried);
  it got an input and was caught. Four more inputs were written before
  the first run, for defects the plan showed nothing would catch.
- Measured, here, two cores: 10,000 pushes 0.07 s; 100,000 pushes 2.9 s;
  `list.map` over 100,000 0.66 s, `list.filter` 0.43 s, `list.from` 0.21
  s, `list.pick` 0.41 s; reading all 100,000 by `list.get` 0.29 s;
  `list.map` over a million 27 s. A flat record, for comparison: 16,000
  pushes 3.9 s.
- On the built-in kernels and on OpenBLAS with NLopt: `make test` exit 0
  (goldens 4212 of 4212; MANUAL.md 351 of 351, PACKAGES.md 390 of 390,
  BOOK.md 438 of 438 transcripts), `make refs` 22 of 22 agree, `make
  bench` 0 slower and 0 faster, `make test-asan` clean (4212 inputs).
  WebAssembly suite 4199 of 4199, the list's inputs among them: the
  package runs in the browser. The window's test (its Packages pane
  now lists 22), `make test-gui-tsan` and `make test-gui-valgrind` pass.
- Every log of the run (22) was searched for "warning": none.
- Not checked: a list in real use. The interface is a first guess, and
  the point of a package is that it can be found wrong cheaply.

## 0.2.20 — the test that killed the session

The owner's X1 ended his session five times on 2026-12-19 (10:49,
10:52, 10:55, 15:53 and 19:27 by its journal), each time with every
program he had open. The last is tied to this project's test suite by
the journal, line for line; the other four fit it (he was deploying)
and were not each traced.

### Fixed
- **One test input could kill the session it ran in.** Since 0.1.83,
  tests/118_pmap_native.test has made a `pmap` worker die by having it
  start a shell that runs `kill -9 $PPID`. `pmap` kills the other
  workers the moment one dies; a shell whose worker has just been killed
  is an orphan and is adopted, and on a desktop the adopter is the
  session's own manager (`systemd --user`). `$PPID`, read after that, is
  the manager, and the shell killed it with signal 9: the journal's
  "user@1000.service: Main process exited, code=killed, status=9/KILL",
  with `make`, `timeout` and `vmtest-asan` among the processes that went
  with it. Nothing of the kind happens in CI or in the development
  sandbox, where the adopter is a process the test may not signal, so
  the suite was green everywhere but on the one machine it was written
  for. The shell now signals its parent only if the parent is a Cozy
  binary (`vmtest*`, `cozy*`, by name).
- **The program is unchanged.** `pmap` itself only ever signals the
  workers it started, by the process ids `fork` gave it; that was read
  again. The fault was in a test's input.

### Added
- **tests/run.sh refuses to start** if any input sends a signal by
  anything but that guarded form, and says which line.
- **tests/run_orphan.py**, first in `make test` and in `make test-asan`.
  It runs each such input's shell under a parent that is not a Cozy
  binary, which is the orphan's position exactly, and fails if the
  parent is signalled: certain, on every platform. On Linux it then runs
  the inputs themselves 30 times each under a process that adopts
  orphans as a session's manager does.

### Wrong on the way
- The session losses were first put down to the display (a KWin message
  in the journal), then to suspend, then to the memory daemon. Each was
  a guess fitted to one log and each was wrong; the last was tested and
  failed in one command. What found it was the line that says which
  signal ended the user's manager, and the list of processes that died
  with it.
- The first measurement of how often the race is lost (91 of 200 under
  the sanitizer build) was reported to the owner as "a coin-flip for
  each deploy". An hour later, on the same sandbox after a restart, it
  was 3 of 120. The rate belongs to the machine and its state, and the
  owner's is not known.

### Checked
- **Reproduced before the mend.** The old input, run under a process
  that adopts orphans as a session's manager does, got that process
  killed with signal 9: 91 of 200 runs under the sanitizer build and 3
  of 200 under the plain one; later, 3 of 120 under the sanitizer build.
- **After the mend:** tests/run_orphan.py passes on both builds: the two
  shells leave a parent that is not a Cozy binary alone, and 30 runs of
  each input under the adopting process never signalled it.
- **Planted, two defects in the input** (the old line; a guard that lets
  every parent through): tests/run.sh refuses to start for each, naming
  the line, and tests/run_orphan.py fails for each, the parent "ended
  (exit -9)", every time and not by a race.
- On the built-in kernels and on OpenBLAS with NLopt: `make test` exit 0
  (goldens 4116 of 4116, the two inputs still reporting "a worker
  process was killed (signal 9)"; MANUAL.md 351 of 351 transcripts),
  `make refs` 22 of 22 agree, `make bench` 0 slower and 0 faster, `make
  test-asan` clean (4116 inputs). WebAssembly suite 4103 of 4103. The
  window's test, `make test-gui-tsan` and `make test-gui-valgrind` pass
  as in 0.2.19.
- Every log of the run (22) was searched for "warning": none.
- Not checked: the owner's machine, where it happened. The guard reads
  the parent's name with `ps -o comm=`; on Linux that is the binary's
  name, on a Mac its path, of which the last part is taken. CI's Mac
  runs the two inputs with this pull request.
- Not traced: the four earlier losses of the day. Whether each was the
  suite is in the journal (`journalctl -b | grep "user@1000.service:
  Main process exited"`, and whether `vmtest` is among the processes
  killed at that second).

## 0.2.19 — a box clicked while the session is busy

Found in the journal of the owner's X1 on 2026-12-19, while looking for
something else: `coredumpctl` listed one core dump for the day, cozy-qt,
a segmentation fault at 11:00:13 in the suite's own run of
tests/gui/packages.txt.

### Fixed
- **A package's box clicked while something was running could crash the
  window** (0.2.13 to 0.2.18). The click is refused ("the session is
  busy"), and the refusal put the boxes back by making the whole list
  again. That happened inside the box's own "changed" signal, so the
  list's items were freed while Qt was still at work in one of them, and
  Qt then read the freed item. Most runs survived, because the memory
  was handed straight to the new list and looked the same; the owner's
  run of the suite did not. A click with the mouse takes the same path
  as the test's. The refusal now puts each box back in place and frees
  nothing.

### Added
- **`make test-gui-valgrind`** (tests/run_gui_valgrind.py): every script
  of the window under valgrind, which watches Qt's code as well as
  ours, failing on any read or write of memory that is not the
  program's. The window had the thread sanitizer only, and no sanitizer
  build of ours would have seen this: the read was made by Qt's code,
  which we do not compile. It is part of the rite and of CI's Linux job,
  not of `make test` (it takes minutes).
- The test of a box clicked while busy also checks that the list was
  not made again, so the cause is caught at full speed too, and not only
  its effect under valgrind.

### Checked
- **The fault, before the mend, on the program as 0.2.18 shipped it.**
  Valgrind on packages.txt: "Invalid read of size 8", 56 bytes inside a
  block of 96 "free'd" by `PackagesPane::refresh`, called from
  `MainWindow::onPackage`, from the list's `itemChanged`, from the same
  Qt function that then made the read, called from the test's click.
  That is the owner's stack (the click's lambda, then Qt's widgets), with
  the half his core dump could not show. The crash itself was not
  reproduced here as the program stood: with freed memory scribbled over
  (`MALLOC_PERTURB_`) it still passed, the memory being reused at once.
  With the list cleared and not made again inside the click, it died on
  the spot.
- **After the mend:** `make test-gui-valgrind`, all eight scripts, no
  access to memory that is not the program's, and every script's own
  checks passing under it (docs.txt takes 26 minutes there, look.txt 17,
  the rest two or less; side by side, half an hour in all).
- On the built-in kernels and on OpenBLAS with NLopt: `make test` exit 0
  (goldens 4116 of 4116; MANUAL.md 351 of 351 transcripts), `make refs`
  22 of 22 agree, `make bench` 0 slower and 0 faster, `make test-asan`
  clean (4116 inputs). WebAssembly suite 4103 of 4103. The window's test,
  26 lines, and `make test-gui-tsan` pass as in 0.2.18.
- Planted defects, each through the whole of `bash tests/run_gui.sh`: 4,
  of which 2 did not compile as written and were rewritten. All 4
  caught, the old code among them: put back, the suite says "the list
  was made again 1 times" at full speed, without valgrind.
- The other lists of the window (workspace, history, the books'
  contents, the keys dialog) were read for the same shape, a list
  cleared from a slot that one of its own items called: none.
- Every log of the run (22) was searched for "warning": none.
- Not checked: the mend under Qt 6.10, which the owner's machine has and
  where it crashed. Valgrind ran here, and runs in CI, on Ubuntu's Qt
  6.4. CI's valgrind job is new with this pull request and has not run
  before.

## 0.2.18 — Preferences

The last of the four things the owner asked for on 2026-12-19: "(2) a
preference editor". Design entry 61.

### Added
- **File, Preferences (Ctrl+,).** Three pages. Look: the theme, the
  fixed-width font and its size, the cover at start. Editor: the key
  map, a step of indent, line numbers, opening the files that were open.
  Window: a layout to put on. Apply, OK, Cancel and Restore Defaults.
  Each value goes through the item a menu already had for it, so the
  dialog and the menus cannot disagree, and all of it is kept for the
  next session in the file the dialog names.
- **Three things that had no setting**, since a preferences dialog
  with only what the menus already did would have been a second way to
  do the same: a step of indent in the editor (1 to 8 spaces; it was
  four), whether its lines are numbered, and whether the files that
  were open are opened again.

### Changed
- Nothing that was there behaves differently: the menus' items are
  where they were, and a settings file of 0.2.17 reads as it did.

### Not done
- Colours one by one, the keys to the panes, and single editor keys
  are not in the dialog (the last are in Editor, Keys, and the dialog
  says so). Cancel does not undo what Apply did.

### Checked
- On the built-in kernels and on OpenBLAS with NLopt: `make test` exit 0
  (goldens 4116 of 4116; MANUAL.md 351 of 351 transcripts), `make refs`
  22 of 22 agree, `make bench` 0 slower and 0 faster, `make test-asan`
  clean (4116 inputs; kind sweep 141,125 expressions). WebAssembly suite
  4103 of 4103.
- The window's test: 26 lines, all pass. New in it: prefs.txt (102
  checks: every field put on by Apply and by OK, Cancel, the defaults,
  the one dialog, the ranges, a face the system does not call
  fixed-width, the indent at a step of two typed, tabbed and on
  selected lines, the numbers turned off alone), and four sessions that
  keep settings: what was set is there and shown at the next start,
  files are opened again only if asked, the defaults leave no font in
  the file, and a settings file written by hand with an indent of 40 is
  read as 8.
- `make test-gui-tsan` with prefs.txt added to its sessions: no report
  made by this repository's code.
- Planted defects: 75, then 15 (design entry 61). First run: 68 caught,
  7 passed: two in a workaround that was then replaced, one call that
  did nothing, removed, four checks that could not fail, rewritten.
  Second run: 14 caught and 1 passed (a face listed twice), which got a
  check and was caught; five of the first run were caught again through
  the whole of `bash tests/run_gui.sh`.
- The dialog's three pages were looked at in pictures, in the Cozy
  theme, on Linux.
- Every log of the run (21) was searched for "warning": none.
- Not reached by a test, and named in entry 61: which window is in front
  when the dialog is asked for twice; a system font given in pixels; the
  item's place in the application's menu on a Mac. Not seen: a Mac at
  all. CI runs the window's test there with this pull request.
- CI's Mac failed the first push on 1 check of 102: the script expected
  every face in the box to be fixed-width when the dialog opens, and
  that machine's own fixed-width face (American Typewriter, offscreen)
  is not marked as one, so the box listed it as the face in use, which
  is what the box is for. The expectation was this Linux's; the check
  now allows the face in use and nothing else.

## 0.2.17 — keys to the panes, layouts, and the key map in the menu

Three of the four things the owner asked for on 2026-12-19, after a day
with the editor: "(1) shortcuts to switch between editor, plots etc.
something like ctrl-0, ctrl-1 etc. [...] (3) a way to change the layout,
for example to have the editor below the command window and not to the
right. (4) i don't see a way to switch between editor shortcuts inside
the GUI". (2), a preference editor, is the next release. Design entry 60.

### Added
- **A key to each pane.** Ctrl+0 is the console; Ctrl+1 to Ctrl+7 are
  the Editor, Workspace, Data, Plots, History, Packages and Docs. The key
  shows the pane if it was closed, brings it in front of the tabs it
  shares a place with, and gives it the keyboard. They head the View
  menu, and they work from the editor under both key maps.
- **Left and Right in the Plots pane** go to the plot before and the one
  after, once the pane has the keyboard (its key, or a click on the
  plot). Until now the pane took no keys, so a key to it would have led
  nowhere.
- **View, Layout**: the editor beside the console, below it, above it,
  or the console alone. Below and above, the editor is as wide as the
  console and the side columns run the window's height. Each layout
  starts from the window as it came; dragging does the rest, as before,
  and the window keeps the arrangement it was left in.
- **Editor, Key map**: Notepad++ or MicroEMACS, with a mark on the one
  in use. The switch was there since 0.2.15, inside Editor, Keys, at the
  top of a dialog about something else, which is why it was not found.
- **Each key map keeps its own changes.** Until now choosing a map put
  it back as it came, so trying the other map cost every key you had
  set. Now going there and back loses nothing, and the keys dialog has
  "This map as it came" for the map in use. The keys file holds the
  other map's changes under its name in brackets (`[notepad++]`); a file
  written by 0.2.15 or 0.2.16 reads as it did.

### Changed
- **Ctrl+0 is the console.** It was View, Default font, which is still
  in the menu and has no key now.
- **View, "Reset layout" is View, Layout, "Editor beside the console"**,
  which also brings the editor to the front. The panes' own items (shown
  or not) moved into View, Panes shown.

### Fixed
- Found while planning the checks: a layout that started from the window
  as it came left the editor as narrow as it came (400 pixels) the next
  time it was shown beside the console, because the widening happens
  once a session. A layout now counts as a new start.

### Not done
- The pane keys cannot be changed, there is no layout with the editor on
  the left, and an arrangement of your own cannot be named and called
  back (KNOWN_LIMITATIONS.md, "The window").

### Checked
- On the built-in kernels and on OpenBLAS with NLopt: `make test` exit 0
  (goldens 4116 of 4116; MANUAL.md 351 of 351 transcripts), `make refs`
  22 of 22 agree, `make bench` 0 slower and 0 faster, `make test-asan`
  clean (4116 inputs; kind sweep 141,125 expressions). WebAssembly suite
  4103 of 4103.
- The window's test: 24 lines, all pass. New in it: window.txt (102
  checks: each key, where the keyboard is and in which widget, which
  pane is in front, the four layouts by the panes' places and sizes,
  Left and Right in Plots), two sessions that keep a layout for the
  next start, and a session whose keys file must have no section for a
  map that was only visited. editor.txt is 389 checks (354 at 0.2.15):
  the Key map menu, each map's own changes, "This map as it came", the
  dialog's box of maps. The hand-written keys file has sections now, one
  of them for a map that does not exist and one named twice.
- `make test-gui-tsan` with window.txt added to its sessions: no report
  made by this repository's code.
- Planted defects: 54, then 23 (design entry 60). First run: 42 caught,
  2 did not compile as written, 10 passed. The ten were three pieces of
  code that did nothing, removed, and seven checks that could not fail,
  rewritten. Second run, on the code as it ships: 23 of 23 caught, five
  of them through the whole of `bash tests/run_gui.sh`.
- The layouts were looked at in pictures once, at 1280 by 840 on Linux.
- Every log of the run (21) was searched for "warning": none.
- Not seen: any of it on a Mac, where the pane keys are on Command and
  the test triggers menu items without a keyboard. CI runs the window's
  test there with this pull request.

## 0.2.16 — a warning nobody read

The owner's deploy of 0.2.15 printed a compiler warning ("null
destination pointer", eval.c, in `pk_scan`) on its way to "all tests
green", and he asked for it to be fixed.

### Fixed
- **The warning.** It was raised by the sanitizer build only, since
  0.2.13, which wrote the function. In that build the check the
  sanitizer weaves in before `opendir(dir)` ("is the argument null?")
  leaves the compiler a path on which it is, and on that path the next
  `snprintf` writes to nothing. Both callers pass an array, and the
  function now says so before it does anything. Nothing misbehaved: the
  program was right and its build was noisy.
- **It had been on my screen three times.** The checks of 0.2.13, 0.2.14
  and 0.2.15 each ran `make test-asan`, each log carried the warning,
  and each was reported "clean" from its last lines. It is not peculiar
  to GCC 15: GCC 13 raises it here.
- Two older warnings of the same kind, found by searching those logs for
  the word: the WebAssembly build with Ubuntu's emscripten (clang 15)
  objected to `&&` inside two `static_assert`s (eval.c and repl.c, from
  early December). Each is two assertions now.

### Changed
- **Warnings are errors in the two sanitizer builds** (`make test-asan`,
  which the deploy runs, and the window's thread-sanitizer build), as
  they are in the release build, so the next one stops the deploy
  instead of scrolling past it. One warning is let through in the
  thread-sanitizer build, by name and on purpose: `-Wclobbered` on
  vm.c's `st`, the one the release build's flags already allow.
- CI compiles the sanitizer objects with every compiler it has: GCC 13
  (as before, in the suite), GCC 15 and the newest GCC, and the Mac's
  clang, which `deploy.sh` uses there and nothing in CI had tried.

### Checked
- On the built-in kernels and on OpenBLAS with NLopt: `make test` exit 0
  (goldens 4116 of 4116; MANUAL.md 351 of 351 transcripts), `make refs`
  22 of 22 agree, `make bench` 0 slower and 0 faster, `make test-asan`
  clean (4116 inputs; kind sweep 141,125 expressions). WebAssembly suite
  4103 of 4103. The window's test and `make test-gui-tsan` pass as in
  0.2.15.
- Before the mend, the sanitizer objects were compiled here with
  warnings as errors: the build stopped on the owner's warning, word for
  word. After it: built.
- Every log this run left (21 of them) was searched for "warning": none.
  The thread-sanitizer build was then compiled from nothing, since an
  incremental build reprints nothing: one, the `-Wclobbered` named
  above.
- GCC 15, the newest GCC and the Mac's clang compile the sanitizer
  objects in CI for the first time with this pull request: theirs to
  say.

## 0.2.15 — the window's editor

Item (6) of the owner's list of 2026-12-18, the last of the six: "a built
in editor with reprogrammable key bindings and a few preset themes like
notepad++ and micro emacs". Ruled the same day: the presets are two sets
of keys, and the colours follow the window's theme. Design entry 59.

### Added
- **The Editor pane** of `cozy --cute`: scripts in tabs beside the
  session. Line numbers, the language's colours by the lexer's own rules
  (reserved words, builtins, numbers, strings, comments, `%{ ... %}`
  included, and a `'` after a value left alone as the transpose), the
  bracket's partner marked, an indent that follows `do`, `then`, `else`,
  `->` and open brackets and steps back at `end`, `else` and `elseif`.
- **`edit [file]`** at the window's prompt opens a file in it, or a new
  buffer of that name; alone, it brings the editor forward. At a
  terminal `edit` is not a command, as before.
- **Run the file** (F5) saves and types `run("file")` at the prompt.
  **Run the lines** (Ctrl+Return) types the selected lines, or the
  cursor's line and moves on. The editor runs nothing itself: the lines
  go through the console and into the history.
- **Find as you type**, with the count of matches, wrapping, and a
  pattern's capital letters deciding the case; **replace** one or all
  (all is one undo); **go to a line**.
- **Two key maps, Notepad++ and MicroEMACS**, and **every binding yours
  to change**: Editor, Keys lists the 52 commands; a command takes one
  key or a prefix and a key, and as many as you give it. The keys are a
  plain text file (the map's name, and a line for each command that
  differs), read at start; a line that cannot be used is named and the
  rest apply.
- F1 in the editor asks for help on the name at the cursor.
- `cozy-qt --keys` prints the commands and both maps' keys as the table
  the Manual carries; `make test` compares the two.
- The files that were open, and the one in front, come back with the
  window. Closing the window asks about each buffer with changes, and
  so does a session that ends by itself (`quit()`, the end of input).

### Checked
- On the built-in kernels and on OpenBLAS with NLopt: `make test` exit 0
  (goldens 4116 of 4116; MANUAL.md 351 of 351 transcripts), `make refs`
  22 of 22 agree, `make bench` 0 slower and 0 faster, `make test-asan`
  clean (4116 inputs; kind sweep 141,125 expressions). WebAssembly suite
  4103 of 4103.
- The window's test: the 408 checks of 0.2.14 as they were, and 390 for
  the editor: `tests/gui/editor.txt` 354, the keys kept in their file
  and read back, with a file written by hand and its bad lines, 26, a
  buffer in use and the last buffer closed 8, a session that ends by
  itself with changes in a buffer 2. The Manual's table of 52 commands
  is compared with `cozy-qt --keys`.
- `make test-gui-tsan`, with the editor's session added: 0 reports of an
  access made by this repository's code.
- 126 planted defects in the end, through the suite's entry with the
  editor's sessions alone (`COZY_GUI_ONLY=editor bash tests/run_gui.sh`);
  five were also run through the whole of it and caught on the same
  lines. First run: 100 caught, 20 passed, 6 did not compile as written.
  The twenty led to sixteen new checks, two checks rewritten because
  they could not fail, and two pieces of unneeded code removed (design
  entry 59). Then 124 run again: 123 caught, and the one that passed
  was a check that a blank at the end of its line had emptied. After
  the last changes the 21 plants they concern: 21 caught.
- macOS is CI's to say, and said three things. The MicroEMACS map is
  made on another modifier there, so a script's keys would have found
  nothing bound (seen before the job ran; under the test driver the map
  is left as written). One check went by the width of letters: the
  editor's face in that job is American Typewriter, not of fixed pitch,
  and "down" keeps the place across the line, not the column (the
  driver was made to name the face, and the next log did). And the two
  checks of Run while the session is busy ran a loop of four million
  passes, which that machine finishes before the check looks; they run
  a loop that lasts until Break, as the other panes' busy checks do.
  After those: the three plants about running while busy, 3 caught;
  `make test` and `make test-gui-tsan` here. Nobody has tried either
  key map on a Mac.

## 0.2.14 — the window in Cozy's colours, and the cover

Items (3) and (4) of the owner's list of 2026-12-18: "a cozy theme, with
cozy colors, fonts etc in the stule of the logo" and "a full cozy
graphical splash screen like on the cover of the manual". Design entry
58.

### Added
- **Two themes drawn from the logo**, in View, Theme beside System, Light
  and Dark. **Cozy**: the logo's cream for the ground, its indigo for
  the text, burnt orange and ember for what is chosen or pointed at.
  **Cozy dusk**: the same on the indigo. In both, the panes' titles and
  the books' headings are set in the wordmark's face (Caprasimo), the
  window's own words in the tagline's (Poppins), the prompt takes the
  accent colour, and buttons and boxes are rounded as the letters are.
  The console's fixed-width face is still View, Console font.
- **A window nobody has set up starts in Cozy.** A theme chosen is kept,
  as before.
- **The cover.** The Manual's cover (the wordmark on cream, the version,
  the project's address) is shown while the session starts, until the
  first prompt and for a second and a half at the least; a click sends
  it away. View, "Show the cover at start" turns it off, and
  `cozy --cute --no-splash` leaves it out once.
- **Help, About Cozy** shows the cover.
- `make install` puts the two typefaces in `share/cozy/fonts`.
  `brand/fonts` gains Poppins Regular (SIL Open Font License, with the
  Light that was there).

### Fixed
- Since 0.2.11: an error printed before the theme was changed kept the
  old theme's red (the darker red of a light ground, on a dark one).
  What the console has drawn is recoloured with the theme.
- The Workspace and Packages lists cut their column headings short
  ("Nam") after a change of theme: a heading in another face and padding
  needs another width, and the columns were fitted only when the list
  changed. They are fitted when the theme changes too.
- Since 0.2.11, on a Mac: `make test` read and wrote the window's
  settings in the user's own preferences. The tests move HOME to a
  scratch directory, and Qt on a Mac keeps settings in the preferences
  whatever HOME says. Found by the macOS job, which runs the suite twice
  in one account and failed the second time on what the first had left
  (the theme and the cover's tick). `COZY_QT_CONFIG=DIR` now names where
  the window keeps its settings, the tests set it, and anyone else may.
- Since 0.2.11: the Workspace list grew a horizontal scroll bar as soon
  as its first two columns left the third fewer than 100 pixels (a long
  name was enough). The last column takes the room there is, and cuts
  its text with an ellipsis.

### Checked
- On the built-in kernels and on OpenBLAS with NLopt: `make test` exit 0
  (goldens 4116 of 4116; MANUAL.md 351 of 351 transcripts), `make refs`
  22 of 22 agree, `make bench` 0 slower and 0 faster, `make test-asan`
  clean (4116 inputs; kind sweep 141,125 expressions). WebAssembly suite
  4103 of 4103.
- The window's test, 408 checks: the eight sessions of 0.2.13 as they
  were (333), `tests/gui/look.txt` 57, the cover at start and
  `--no-splash` 3, what is kept from one session to the next 7, the
  typefaces installed, absent, and one file of three missing 8.
- Light, Dark, Cozy and Cozy dusk are measured for legibility as they
  are put on (WCAG's contrast ratio; System is the platform's): text on its three grounds at 7 to 1 or better, errors and
  links at 4.5, the prompt, a heading and what is chosen at 3.
- `make install` to a scratch prefix, then the installed window asked
  whether it has the typefaces and the wordmark: it has. CI's install
  smoke asks the same.
- `make test-gui-tsan`: 0 reports of an access made by this repository's
  code.
- 46 planted defects, each through `bash tests/run_gui.sh`. First run of
  44: 41 caught, 2 did not compile as written, 1 passed (two font files
  of three were taken for all three: no test removed one). It got a
  test. Two of the plants were about a least width for column headings,
  which they showed to be the wrong mend (design entry 58); they were
  replaced by two about fitting the columns, and one was added for the
  last column. Those six were run on the final code: 6 caught. The other
  39 were not run again after that change, which touched the lists'
  columns and nothing they plant.
- After the macOS job's failure (above) the change was checked here by
  `make test` on both backends, `make test-gui-tsan`, and the plant
  below; the reference scripts, the benchmark, the sanitizer run and the
  WebAssembly suite were not run again, since only the window's start-up
  and the test runner changed. One more planted defect (COZY_QT_CONFIG
  not heard): caught.
- macOS is CI's to say. Nobody has looked at the themes there.

## 0.2.13 — the window's Packages pane

The second of the owner's six of 2026-12-18: "a window/facility to load/un
load packages like packeur (which does not work in the GUI". Design entry
57.

### Added
- **The Packages pane** of `cozy --cute`: what `packeur` draws on a
  terminal, as a list. Every package on offer, a box that says whether it
  is loaded, how many of its names are in the workspace, and what it is
  (the heading of its section of the Packages book; for a package the
  book does not have, the head of its file's first comment). A filter
  box narrows the list by words of the name or the description.
- **The pane types; the REPL loads.** A box ticked puts `load("name")` at
  the prompt and a box cleared puts `clear("label")` there, as a line in
  the console and in the history. The list is read from the session
  again at every prompt, so a load that failed leaves its box empty.
  While something runs the box goes back and the pane says why.
- "In the book" (or a double-click) opens the package's section of the
  Packages book in the Docs pane; "Its names" asks `help` about a loaded
  package.
- `packeur` typed in the window brings the pane forward. (It printed
  "cancelled" there.)

### Fixed
- **`packeur` at an installed cozy drew a loaded package's box empty**,
  and toggling it loaded the package a second time where it should have
  unloaded it. The box was looked up by the label a package has in a
  build tree (`packages/dist.cz`); installed, the label is
  `../share/cozy/packages/dist.cz`. Found while giving the pane the
  same list: the lookup is one function now, by the label `load` itself
  gives the file.
  `tests/run_packeur.sh` has the scenario, and 0.2.12 built without the
  change fails it. (Earlier releases were not built to see how far
  back it goes.)

### Checked
- On the built-in kernels and on OpenBLAS with NLopt: `make test` exit 0
  (goldens 4116 of 4116; MANUAL.md 351 of 351 transcripts), `make refs`
  22 of 22 agree, `make bench` 0 slower and 0 faster, `make test-asan`
  clean (4116 inputs; kind sweep 141,125 expressions). WebAssembly suite
  4103 of 4103.
- The window's test, 333 checks in eight sessions: parity 62 (2535
  characters and 40 prompts equal to the terminal's), panes 55, docs
  133, the installed books 10, packages 52, the installed packages 12,
  `COZY_MANUAL` 6, the history file 3.
- `tests/run_packeur.sh`: 5 scenarios. The fifth is the installed
  layout, and 0.2.12 built without this change fails it ("loaded 1;
  cleared 0" where a loaded package was toggled).
- `make test-gui-tsan`, with the Packages session added: 0 reports of
  an access made by this repository's code.
- 35 planted defects, each through `bash tests/run_gui.sh`. First run:
  29 caught, 2 passed, 4 did not compile as written. The two that
  passed (the filter content with any one of its words; the button
  loading a package that is loaded) each got a check, the four were
  rewritten, and all 35 were run on the final code: 35 caught.
- macOS is CI's to say.

## 0.2.12 — the window reads: the books, help and a pager

The owner, 2026-12-18, after running 0.2.11: "we need the following (1) a
window for documentation and help files [...] (5) a full pager for manual
etc.", with four more pieces that follow one release each (a pane for
packages, a theme and a splash screen, an editor). Design entry 56.

### Added
- **The Docs pane** of `cozy --cute`. `manual`, `manual book`, `manual
  packages` and the other documents open in it, rendered from their
  Markdown: headings, tables, the examples on a ground of their own, the
  books' pictures. The Help menu lists the seven documents. A Contents
  button drops the list of headings; links to a heading or to another of
  the documents are followed.
- **Help in the pane.** A box takes a name (`eig`, `norm.pdf`, a loaded
  package) and shows what `help` prints, or several words and shows what
  `lookfor` finds. F1 in the console asks about the name at the cursor.
  The session answers while it waits at a prompt; asked during a
  computation, help arrives with the prompt.
- **A pager.** With the text in focus the keys are less's: space, b, d,
  u, j, k, g, G, `N g`, `N %`, `/`, `?`, n, N, h, q, and the Ctrl forms.
  A line under the text says where you are: document, section, percent,
  match k of n. `more on` works in the window now: an entry's output
  with more lines than the console shows goes to the pane's Output page.
- `tests/gui/docs.txt` drives all of it in `make test` where Qt is
  installed (133 checks), with two more sessions: the books and their
  pictures found in `../share/cozy` from an installed binary, and
  `COZY_MANUAL`.

### Changed
- In the window `manual` no longer prints the whole book into the
  console, and `more on` no longer does nothing. At a terminal both are
  what they were.
- One list of documents, and one place that looks for them
  (`repl_doc_open`), serves the `manual` command, the window's menu and
  the pane, `COZY_MANUAL` included.
- The interpreter knows the session's names from the start of the REPL,
  not from the first evaluation (a host may ask about a name first).
  Nothing a terminal session can see changes.

### Fixed
- Found while building: help asked of a session that had evaluated
  nothing yet could not see any name. No released version asked.
- Found on the picture taken for the pull request: a pane made wider or
  narrower breaks its lines anew, and the text then stood somewhere else
  (the first time the pane is asked for it widens itself, so a section
  opened at that moment was missed). The line at the top is put back
  there after the width changes.
- Found by the macOS job (Qt 6.12), which failed one check: the section
  "The window: `cozy --cute`", chosen from the contents, was put just
  above the view. A probe sent to that job showed the heading's block
  with a place and no lines in it ("box h 0, 0 lines"; 168 of the
  manual's 1800 blocks were so), and a place taken from such a block is
  the place of its upper edge only. When the block asked for has no
  lines the document is laid out afresh and the place is asked again.
  The two runs that tell: the job passes with that change alone and
  fails with the other candidate alone (the page's font set on the
  widget), which was therefore not kept. Why Qt drops those lines there
  and not on Linux (Qt 6.4) is not known.
- A wrong account of that failure was written here first and has been
  taken out: that a place was found by the cursor's rectangle, which
  sits lower in a line that a taller font shares. It was a guess; the
  job failed the same check with it mended. The place is still taken
  from the layout's line and not from the cursor's rectangle, since the
  relayout is written on it; whether that alone changes anything on
  macOS was not measured. (PLAYBOOK, "the cause written down before it
  was seen".)

### Checked
- On the built-in kernels and on OpenBLAS with NLopt: `make test` exit 0
  (goldens 4116 of 4116; MANUAL.md 351 of 351 transcripts), `make refs`
  22 of 22 agree, `make bench` 0 slower and 0 faster, `make test-asan`
  clean (4116 inputs; kind sweep 141,125 expressions). WebAssembly suite
  4103 of 4103.
- The window's test, 269 checks in six sessions: the parity session as
  before (62 checks; 2535 characters and 40 prompts equal to the
  terminal's), panes 55, docs 133, the books found from an installed
  binary 10, `COZY_MANUAL` 6, the history file 3.
- `make test-gui-tsan`, with the Docs session added: 0 reports of an
  access made by this repository's code. With the lock taken out of the
  pane's call for help: 2 (the runner now reads the sanitizer's reports
  before it reads the session's verdict, so that both are printed).
- 58 planted defects, each through `bash tests/run_gui.sh`. First run of
  57: 41 caught, 9 passed, 7 did not compile as written. The nine are in
  design entry 56 with what each led to. After those changes all 57 were
  run again: 57 caught. The 58th came with the last fix (the reader's
  place when the pane's width changes) and was run with three of the
  others after it: 4 of 4 caught. After the change to how a place is
  found the four that move the text to a place were run again: 4 of 4.
  The relayout for a block without lines has no plant: nothing here
  (Linux, Qt 6.4) makes such a block, so no test on this machine can
  fail without it. The macOS job is its test.
- macOS is CI's to say, and said so three times: the failure, the probe,
  and the two runs that separated the candidates (above).

## 0.2.11 — the REPL in a window (a prototype)

The owner, 2026-12-18: "one addition that would be very nice is a cozy GUI
version [...] cozy-qt, invoked with cozy --cute would be great in
addition to cozy --workbench which we already have", and then "yes, build a prototype of shape B on a branch
and open a pull request. we will add the editor later". Design entry 55.

### Added
- **`cozy --cute`**: the REPL in a window. A console with the terminal's
  keys, and beside it four panes: the workspace (`who`, as a list, after
  every prompt), any array, table, record or sparse matrix as a grid, the
  session's plots, and the history. The program is `cozy-qt`, one C++
  file over Qt 6 (`gui/`), the shell of tea-qt. `make install` builds and
  installs it where Qt 6 and pkg-config are found (Debian and Ubuntu:
  `qt6-base-dev qt6-svg-dev`; macOS: `brew install qt`) and says so where
  they are not; nothing else in the build needs them.
- **It is the same REPL.** The window does not evaluate anything: it runs
  `repl_run`, the terminal's, on a thread, and answers where the line
  editor answers. The prompt's commands, entries of several lines,
  `input`, `pause`, the demo and the tutor are therefore the terminal's.
  `make test` types one session into both and compares what the window
  was given to draw with what the terminal printed, character for
  character (40 prompts, 2535 characters).
- **Break** (toolbar, menu, Ctrl-C) stops what runs at the next pass of a
  loop, the next call from inside a builtin, between two elements of a
  `map` or a reduction, and in `pmap`'s wait. It is a flag the VM looks
  at, not a signal; one long builtin finishes first.
- The Data pane copies nothing: a cell is printed from the interpreter's
  memory when it is drawn, and only while the REPL waits for a line.

### Fixed
- **An interrupt at the start of a statement jumped to a handler that had
  returned.** The VM looked for an interrupt at the start of every run,
  a statement's own included, where no error handler is set yet. The
  browser's check has stood there since 0.1.51; it looks every 16384th
  time, so it would take a Ctrl-C that fell exactly there (not
  reproduced in the browser). The window's Break is looked at every
  time, and a planted defect that left one standing crashed the window
  at the next line. The look is made inside another run only.

### For hosts of the REPL (C)
- `lineedit.h`: `LeHost`, `le_set_host`, `le_hosted`, `le_names`. A host
  supplies the lines; the REPL around them is unchanged. `eval.h`:
  `cozy_break`, the flag. `gui/cozy_gui.h` is what the window uses: the
  REPL, Break, the workspace listing and a value as a grid of printed
  cells, in plain C.
- Under a host the REPL installs no SIGINT handler and brackets each
  diagnostic with SOH and STX, so the host can set it apart.
- `exit()` and a plot written to a file tell the host (hooks in eval.c).

### Testing
- `tests/run_gui.py` (in `make test` where cozy-qt is built; skipped
  elsewhere, required in CI): the session typed into terminal and window;
  120 checks of the panes, the keys, Tab, a paste of several lines,
  Break in each place it is looked for, the history file, closing the
  window, `quit`, and `cozy --cute` with and without a cozy-qt to start.
- `make test-gui-tsan`: the window under the thread sanitizer, through
  both sessions and through closing the window during a loop. No access
  made by this repository's code may be reported; with the lock taken
  out of the grid's cell read, five are. (Closing during a loop is there
  because the macOS job crashed on it: the window read the workspace
  after the session had freed it. Linux did the same and passed.)
- 45 planted defects, each failing through the suite's own entry
  (`bash tests/run_gui.sh`). Seven passed the test's first version: five
  were holes in the test and are closed, two were code that did nothing
  and is deleted.

### Not done
- No editor pane ("later"), no documentation pane. What the window does
  not do is in KNOWN_LIMITATIONS.md, "The window".

## 0.2.10 — two Bools compare

The owner's ruling of 2026-12-18 on what 0.2.9 found and left: "yes i
do, make this work".

### Added
- **`==` and `!=` between Bools**, for two Bools, two masks of one
  shape, and a Bool against a mask. `true == false` was refused with
  the numbers' message ("comparison on non-numbers (Bool, Bool)"), so
  two masks could not be compared at all. The answer is a mask: it
  counts, selects and negates like any other. `!=` is the exclusive or.
- `<`, `<=`, `>` and `>=` between Bools stay refused, and say what
  there is: "Bools compare with == and != only". (`sort`, `min` and
  `max` put false first, as they did.)

### Fixed
- The refusals of 0.2.9 named `float(x)` as the way out of a Bool
  against a string as well, where it is none. `true == "a"` and
  `true + "a"` are refused without it.

### Testing
- tests/133_bool_equal.test (25 goldens). Six planted defects, each
  failing the goldens.

## 0.2.9 — the Bool rule

Three rulings of the owner, 2026-12-17: the Bool rule, strict; `[inf] \
[1]` stays `[nan]`; no more econometrics for now.

### Changed: a mask is counted by three functions and refused by the rest
- **The rule.** `sum`, `mean` and `cumsum` count a mask. What returns
  masks or positions takes it as a mask (`any`, `all`, `find`, `nnz`,
  `sort`, `order`, `argmax`, `argmin`, `pick`, indexing, and `min` and
  `max` of a mask by itself, which return a Bool). Everything else that
  wants numbers refuses it and names `float(x)`.
- **What refuses now and answered before**, reading the mask as 1 or 0:
  `var`, `std`, `median`, `quantile`, `cov`, `corr`, `cumprod`, `sumsq`,
  `diff`, `norm`, `det`, `inv`, `diag`, `kron`, `eig`, `svd`, `lu`, `qr`,
  `schur`, `expm`, `pinv`, `rank`, `rcond`, `nullspace`, `fft`, `ifft`,
  `match`, `hdual`, `prod` with a dimension; `min` and `max` of a mask
  against numbers, and along a dimension (`any(m, dim)` and `all(m,
  dim)` are those); the matrix product, the matrix power, `\` and `/`.
  KNOWN_LIMITATIONS listed a dozen of these. A census of every builtin
  found thirty-one.
- `x' * (y > 0)` is now `x' * float(y > 0)`. Nothing in the packages,
  the book or the manual's examples needed changing.
- The refusals that existed say the way out as well: "arithmetic on
  non-numbers (Float, Bool): float(x) makes numbers of a mask".

### Fixed
- `sum(x > 1)` and `cumsum(x > 1)` were refused when `x` was one number
  (the comparison is then one Bool, not an array). They count it.

### Not changed
- `[inf] \ [1]` is `[nan]`: ruled to stay. A rule that changed at size
  1 would make a program written for n unknowns behave differently at
  n = 1. `1 / inf` is 0.
- Two Bools cannot be compared: `true == false` is refused, as it
  always was, and there is no `xor`. Found here, not changed: it is not
  part of the ruling.

### Testing
- tests/bool_census.py, in `make test`: 56,676 calls, every builtin
  and 28 operator forms with a mask in each argument position. It fails
  when anything but the three reads a mask as numbers, when one of the
  three stops, and when the list in eval.c names something that is not
  a builtin or does not refuse.
- tests/132_bool_rule.test (37 goldens). 18 older goldens that pinned
  "a Bool is 1 or 0" now pin the refusal and the `float` form.
- 16 planted defects, each failing through the suite.

## 0.2.8 — the long literal; a line freed under its function; minimize_box and minimize_con reviewed

Three things the owner asked for ("yes, do that"): the crash on a
70,000-row literal, a review of the convergence tests of `minimize_box`
and `minimize_con`, and the charter's heading. The first two each
uncovered more than was asked.

### Fixed: the language
- **A matrix literal of 65,536 or more numbers crashed Cozy**
  (KNOWN_LIMITATIONS since 0.2.5). A constant's index in the bytecode
  was 16 bits and was emitted modulo 65536, so the literal took a number
  for its shape. Past the 65,536th constant the index is 32 bits. A
  literal of a million numbers is read in 0.26 s.
- **A function with more than 65,536 literals in it read the wrong one,
  and said nothing**: same cause. `fn x -> (x + 1; x + 2; ...; 123456789)`
  with 65,540 terms before the last returned 5.
- **A record literal of more than 65,535 fields ran as garbage** (its
  count wrapped): 70,000 fields gave "condition must be Bool, got
  Record". It is refused in words. So are more than 65,536 different
  names, or nested functions, in one function.
- **A function defined on a line that then ran `eval`, `run` or `load`
  kept names pointing into freed memory.** `let f = fn x -> sin(x);
  eval("2")` and then `f(1)` on the next line was a use after free, in
  every session since `eval` exists: usually harmless by luck, and
  "undefined name" with a name of noise when the memory had been reused.
  The inner program reset the one flag that tells a session a line is
  still needed. Found by the goldens for the long literal.

### Fixed: optim.cz
- **`minimize_box` did not get there.** It was projected steepest
  descent with a step of at most 1, and its test of decrease counted the
  gradient components that a bound blocks. On 100 well-conditioned
  quadratics in 2 to 6 variables it converged on 20 and left the rest up
  to 0.08 from the minimum after 2000 iterations; on 60 likelihoods with
  bounded coefficients it converged on 11. It is now a projected
  quasi-Newton method: variables held by a bound stay, the others take a
  BFGS step, the step is searched along its projection. All 480
  quadratics and 60 likelihoods converge, in 51 iterations at most (180
  with 20 to 40 variables), on twelve seeds.
- **`minimize_con` lost a small objective under its penalty.** The
  augmented Lagrangian started the penalty at 100 whatever the size of
  `f`. The variance of a portfolio of daily returns is in the 1e-4s: 15
  of 40 minimum-variance portfolios came back `converged` further than
  1e-4 from the exact weights, the worst by 0.026, after thousands of
  iterations. The penalty now starts at 100 times the norm of `f`'s
  gradient, and the inner searches share one tolerance in `f`'s units.
  80 of 80 portfolios are right to 1.8e-7, in 0.3 s where they took 21.
- **On the NLopt build, `minimize_con` lost the constraints under a
  large objective**: of 60 quadratics times 1e6 with inequalities, SLSQP
  left 41 further than 1e-4 from the minimum (the worst by 510) and
  reported 40 as not converged.
  It is now given `f` over the norm of its gradient at the start: 60 of
  60.
- **`minimize` on a function a millionth the size** stopped 3.5 from
  the minimum after 500 iterations: its curvature test was a flat
  1e-12, which a small function does not pass. It is relative to the
  step.
- **`converged` was true at a start where the gradient is not finite**
  (`-sqrt(x) + x^2` from 0), in `minimize`, `minimize_newton`,
  `minimize_box` and `minimize_con`. It is false, at once.

### Changed
- **The tolerance of `minimize`, `minimize_newton` and `minimize_box` is
  1e-8 of the gradient's norm at the starting point**, no longer 1e-8 of
  one plus that norm. A function scaled down is the same problem. A
  search started where the gradient is already at rounding ends on "no
  step, and `f` is flat", converged, as before.
- `minimize_box` on a jump in `f` stops below it, not converged. It used
  to cross and report converged.

### Not fixed
- With a constant of 1e9 on `f`, the SLSQP path answers to about 1e-4
  and sometimes spends its 20000 evaluations and says it has not
  converged: the constant leaves 1e-7 of noise in `f`'s value, and SLSQP
  judges steps by that value. The augmented Lagrangian judges them by
  the gradient and gets 1e-7. See KNOWN_LIMITATIONS.
- A jump over a long literal (in an `if`, a loop, a default) is refused:
  "branch too large for the VM". The message now says what to do.

### Testing
- tests/130_long_literal.test (29 goldens), tests/131_optim_scale.test
  (24 goldens).
- tests/ref_optim.py parts 3 and 4: 480 bounded quadratics (exact, by
  bounded least squares), 60 bounded likelihoods (judged by the
  conditions of a minimum), 360 constrained quadratics and 80 portfolios
  (exact, by trying every active set), at four scalings of `f`, on
  either backend; twelve seeds.
- 31 planted defects (10 in the bytecode and the session flag, 21 in
  optim.cz): each fails through the suite. Two passed at first and the
  tests were strengthened.
- scipy's SLSQP, tried as the reference for the portfolios, was itself
  off by 0.23. The reference is now exact.

### Documentation
- CHARTER: "the four founding capabilities".

## 0.2.7 — Stata's verdict on est.cz: one factor wrong, corrected

The owner ran tests/stata/est_check.do in Stata (2026-12-17). Every
convention est.cz took from the manuals at 0.2.1 is what Stata computes,
but one.

### Fixed
- **`iv` with `cov = "cluster"` and `small = true` used the factor
  `n / (n - k) * G / (G - 1)`; Stata's is `(n - 1) / (n - k) * G / (G -
  1)`, as `regress`.** The standard errors were too large by
  `sqrt(n / (n - 1))`: 0.84% at n = 60, 0.05% at n = 1000. Nothing else
  in a result moves but what is computed from them (t, p, the
  intervals). Without `small`, and for `ols`, nothing changes.

### Confirmed by Stata, unchanged
- `regress` (classical, robust, hc2, hc3, cluster), `newey`, `ivregress
  2sls` (classical, robust, cluster, hac, and each with `small` but the
  one above), the first-stage F, Sargan's statistic, `probit` and its
  `vce(robust)`. Of the two conventions 0.2.1 listed as resting on the
  manual's wording, "hac" with `small` (`n / (n - k)`) is right, and the
  cluster factor with `small` was the wrong one.

### Testing
- **tests/stata/est_check_stata_float.txt: 55 numbers printed by Stata.**
  The do-file of 0.2.1 read the data without `asdouble`, so Stata held
  it as float, and 52 numbers that are right differed from est.cz's in the
  eighth digit. On the data rounded to float, est.cz gives all 55 to the
  13 digits Stata printed (worst 1.0e-12), and tests/ref_est.py part 5
  now checks that on every run.
- est_check.do reads doubles (`asdouble`). Its file of all 101 numbers,
  est_check_stata.txt, is still to be made; the reference script says so
  until it is there.
- tests/ref_est.py: the cluster factor with `small` in the written-out
  formula is Stata's, and linearmodels' clustered, debiased errors are
  compared as well (40 checks, worst 6.2e-14). 0.2.1 had left that
  comparison out because it disagreed with the manual as read.
- One planted defect (0.2.1's factor back): two goldens and 123 checks
  of the reference fail, three of them against Stata's own numbers.

### Documentation
- KNOWN_LIMITATIONS: the Estimation entry says what Stata confirmed; the
  sentence on the ends of the number format has its own entry again.
- CHARTER: the current-task paragraph no longer lists as approved what
  has shipped.

## 0.2.6 — an inf in the matrix gives nan in every entry, on every backend

Design entry 50, ruled. The owner's answer to "shall an inf in the
matrix give nan in every entry on every backend?": "yes".

### Changed
- **`A \ b`, `b / A` and `inv(A)` of a square matrix with an `inf` in it
  are nan in every entry**, real or complex, as for a nan in the matrix
  since 0.1.92. It had been what elimination made of the inf, which
  differed by backend (0.2.4). `[2, 0; 0, inf] \ [1; 1]` was `[0.5; 0]`
  and is `[nan; nan]`; `[inf] \ [1]` was `[0]` and is `[nan]`. An `inf`
  in `b` alone, least squares, `lu`, `det` and `rcond` are as they were.

### Fixed
- **`fsolve` did not end** where its Jacobian was not finite and the
  solve returned nan (with this release: `fsolve(fn x -> sqrt(x) + 1,
  4)`, a golden since 0.1.79). It stops there, not converged.
- **tests/run.sh waited for ever on an input that did not end.** Each
  input has 300 seconds (`GOLDEN_TIMEOUT`), in the ordinary and the
  sanitizer run, where the system has a `timeout` command.

### Testing
- tests/ref_singular.py part 8, rewritten to the ruling: 1344 solves,
  inverses and right divisions with `inf` in the matrix are nan in every
  entry; 112 with `inf` in `b` alone are LAPACK's answer.
- tests/129_inf.test: 11 goldens.
- Two planted defects, each failing through the suite. Fourteen calls
  that put an `inf` into a Jacobian or Hessian elsewhere in the packages
  were run to see that they end.

### Documentation
- KNOWN_LIMITATIONS.md: the `inf` entry is the rule and its edges.
- PLAYBOOK.md: one trap.

## 0.2.5 — the sparse solve refuses a matrix that is singular to working precision

Design entry 51. The owner's ruling on the recommendation for the sparse
solver: "yes, build".

### Changed
- **`S \ b` with a sparse `S` that is singular to working precision is
  refused**, naming a column: "left division: the sparse matrix is
  singular to working precision: column 4 is a combination of the
  others". Until now only an exactly zero pivot was refused, and a
  singular matrix whose pivots came out as 1e-17 was answered with
  numbers of size 1e16. The rule is the dense solve's (0.1.92); it is
  applied by an estimate from the factors, which never refuses a matrix
  the dense solve would answer. Answers that were sound are unchanged to
  the bit. `lu(S)` is unchanged.

### Performance
- The test costs one more pair of triangular solves: a tridiagonal
  system of 20000 unknowns takes 2.5 ms where it took 1.9, a 60 x 60 grid
  12.5 ms where it took 12.0. Baselines recorded again.

### Testing
- tests/ref_spsingular.py (22 reference scripts now), with the dense
  solve as the reference: 188 matrices singular before rounding, all
  refused by both; 168 regular, answered alike; 167 at the line, decided
  alike; 55 that the probe cannot see and 56 that it barely sees,
  refused.
- tests/128_sparse_singular.test: 15 goldens.
- Fourteen planted defects in eval.c and splu.c. Ten in the test: all
  fail the reference or a golden, one of them only after a fifth part
  was added to the reference. Four in the new transposed solve passed
  everything: the estimate does not depend on that routine being right,
  only sharp. It is now checked directly, by a dot-product identity in
  the sanitizer build on every sparse solve.
- tests/run.sh --asan counts an abort from a self-check ("cozy trap:",
  "KINDTRAP") as a failure. It counted only the sanitizers' own reports,
  so such an abort in a golden was "clean".

### Found, not fixed
- A matrix literal of about 70,000 rows crashes the interpreter (a
  segmentation fault; 0.2.4 as well). In KNOWN_LIMITATIONS.md.

## 0.2.4 — inf inside a matrix: measured and checked; it differs by backend

Design entry 50. No behaviour changes. The owner asked for the standard
behaviour to be recommended; the recommendation ("keep it: it is what
LAPACK does") was made on five cases and the check approved afterwards
shows it was wrong for one system in ten on the built-in kernels.

### Testing
- tests/ref_singular.py, part 8: 720 systems and inverses with `inf` in
  the matrix or in `b`, against numpy's LAPACK. With OpenBLAS: LAPACK's
  answer every time. On the built-in kernels: LAPACK's answer in 86 to
  91 of a hundred, nan in every entry in the rest, never anything else.
  Nine seeds on each backend. A planted "inf gives nan everywhere" fails.

### Documentation
- KNOWN_LIMITATIONS.md: the `inf` entry says what was measured, and that
  a rule is not yet made.
- design entry 50: three candidate rules; nan in every entry is
  recommended.
- PLAYBOOK.md: one trap.

## 0.2.3 — ols and iv take a table and names; missing = "drop"

Design entry 49. The owner asked what to do about "no formulas, and rows
with nan are refused"; this was the suggestion, and the ruling was "yes,
build".

### Added
- **The table form.** `ols(t, "y", ["x1", "x2"][, opts])` and `iv(t, "y",
  exogenous, endogenous, instruments[, opts])`, `t` a record of columns
  (`readtable`, table.cz). The constant is added, last and named `_cons`,
  unless `const = false`; coefficients are named by their columns, in
  Stata's order; `cluster` and `w` may name columns. The matrix forms
  are unchanged.
- **`missing = "drop"`**, in both forms: rows with nan in the data, the
  weights or numeric cluster labels are dropped. The default still
  refuses them with a count. With `cov = "hac"` only rows at the ends
  may be dropped.
- Every result of `ols` and `iv` has `used` (the rows that went in) and
  `dropped` (how many did not).

### Testing
- tests/ref_est.py, part 4b: 30 data sets with nan in them against
  statsmodels on the complete rows. Agrees on seeds 1 to 6 and its own.
- tests/127_est_table.test: 40 goldens.
- Seventeen planted defects: each fails the reference or a golden.

### Documentation
- PACKAGES.md section 20: "A table and names", with a session.
- KNOWN_LIMITATIONS.md: what the table form is not (no interactions, no
  factor variables), and how missing rows are treated.

## 0.2.2 — minimize and minimize_newton converge near a minimum, and say so truthfully

Design entry 48. The stall found while building est.cz; the owner's
ruling: "agree, fix it".

### Fixed
- **The line search of `minimize` and `minimize_newton` judged every step
  by the fall of the function**, which within rounding of a minimum is
  noise. On 300 likelihoods 11 runs of `minimize` and 5 of
  `minimize_newton` ran out of iterations with the gradient just above
  the tolerance. A step whose function values cannot be told apart is
  now judged by the exact gradient (the slope along the step must fall).
- **`converged` was a test on `1 + |f|`.** `minimize(fn x -> 1e9 + (x[1]
  - 3)^2 + 2 * (x[2] + 1)^2, [0; 0])` returned its starting point as
  converged, three away from the minimum. The tolerance is now 1e-8 of
  `1 + ||g(x0)||`: adding a constant to `f` no longer changes the answer.
- **A search that could not move `x` kept going to the iteration limit.**
  It now stops: `converged` is true if the function is flat to rounding
  there, and false if it is not (a jump in `f`).

### Changed
- For a function whose value is much larger or smaller than its gradient
  at the start, `minimize` and `minimize_newton` stop at a different
  point than they did. On the 300 likelihoods: none fails to converge,
  3491 BFGS iterations where there were 8835, and the estimates are
  within 2.4e-8 of statsmodels'. No golden or documented example moved.

### Testing
- tests/ref_optim.py (21 reference scripts now): the 300 likelihoods
  against statsmodels, with iteration limits from what was measured, and
  six functions with known minima.
- tests/126_optim_search.test: 11 goldens.
- Nine planted defects: each fails the reference or a golden (two did
  not on the first run, and the checks were tightened until they did).
- tests/ref_optim.py and tests/ref_est.py take `REF_SEED`, as
  ref_singular.py does since 0.2.1, and each agrees on seeds 1 to 12.

### Documentation
- KNOWN_LIMITATIONS.md: what `converged` means now; the "found, not
  fixed" entry is gone. est.cz keeps its Newton finish, with the
  measurement that says why (6e-7 without, 4e-15 with).
- PLAYBOOK.md: two traps.

## 0.2.1 — est.cz follows Stata's conventions

Design entry 47. The owner's ruling on the two conventions 0.2.0
reported: "make compatible with stata".

### Changed (numbers move)
- **`iv` is `ivregress 2sls`.** The variance divides by `n`, the
  statistics are z with p from the normal (`r.df` is `inf`), and
  "robust" and "cluster" carry no small-sample factor. 0.2.0 used `n - k`
  and t throughout. `iv(y, X, Z, {small = true})` is `ivregress ...,
  small`: `n - k`, t, `n / (n - k)` on "robust", `n / (n - k) * G / (G -
  1)` and t on `G - 1` with clusters; for "classical" and "robust" that
  is what 0.2.0 returned. `r.sigma` follows (`e'e / n` unless small), and
  `r.small` says which.
- **"hac" in `ols` is `newey`**: multiplied by `n / (n - k)`. 0.2.0 had no
  factor.
- **`mle` with `cov = "robust"` is `ml`'s `vce(robust)`**: the sandwich
  times `n / (n - 1)`.

### Added
- "hac" in `iv` (`lags`), as `ivregress ..., vce(hac bartlett #)`.
- tests/stata/: `est_check.do` runs 16 regressions in Stata on a
  committed data set and writes 101 numbers; `est_check.cz` prints the
  same from est.cz; `compare.py` compares. `tests/ref_est.py` compares
  with Stata's file whenever it is in the repository, and says "NOT
  COMPARED" until then.

### Testing
- tests/ref_est.py: Stata's formulas from [R] ivregress, [TS] newey and
  [P] _robust written out in numpy; all eight `iv` covariances (four
  kinds, with and without small), their p-values and degrees of freedom,
  on 40 data sets; linearmodels and statsmodels where they share the
  convention. Worst disagreement 2.9e-13 on a standard error. Eleven
  planted defects, one for each branch changed: all fail it.
- tests/125_est.test: 91 goldens (77); four moved with the conventions.

### Fixed (a test that depended on the machine, and a claim it had supported)
- **tests/ref_singular.py failed on CI for this release**, on a part of
  0.1.92 this release does not touch. Its matrices are random and built
  with numpy's LAPACK, so they differ in the last digit between machines;
  0.1.92 had run it with one seed on one machine. Run on other seeds
  (`REF_SEED`), 8 of the first 12 failed. Three causes, none a wrong
  answer by `\`: a residual bar that elimination does not promise when
  rows are 16 orders apart (LAPACK's own residual misses it the same
  way; the bar is now LAPACK's on the same system); counts of generated
  cases with floors set at their value for one seed; and matrices that,
  as stored, are at the line and may go either way. The last is a fact
  about the rule and is in KNOWN_LIMITATIONS.md now: of 21,000 matrices
  singular before rounding and made by a cancellation, 16 were answered.
  The script agrees on seeds 1 to 60, and the 20 planted defects of
  0.1.92 were run against it again.
- tests/run_refs.py prints a failing script's complaints, not only its
  last line: on a CI runner the log file is gone with the machine.

### Documentation
- KNOWN_LIMITATIONS.md, "Estimation": the conventions are from Stata's
  manuals and not yet from Stata, and which two rest on a manual's
  wording; where est.cz differs on purpose; `wald`'s p-values under
  1e-16 are 0, ruled as fine.
- PLAYBOOK.md: one trap. CHARTER.md: the rulings of 2026-12-16.

## 0.2.0 — estimation: ols, iv and mle, with standard errors

Design entry 46. The third of the three pieces the owner approved on
2026-12-16, and what 0.2.0 was defined as.

### Packages
- **est.cz** (`load("est")`): three estimators, each returning a record
  with `b`, `se`, `V`, `t`, `p` and a `table` to `view`.
  - `ols(y, X[, opts])`: least squares by QR. `cov` is "classical",
    "robust" (HC1), "hc0" to "hc3", "cluster" (with `cluster` = labels)
    or "hac" (Newey-West, `lags`); `w` gives weights; `names` names the
    coefficients. Also `resid`, `fitted`, `sigma`, `r2`, `n`, `k`, `df`.
  - `iv(y, X, Z[, opts])`: two-stage least squares, with the first-stage
    F of each endogenous regressor and Sargan's test of the instruments
    beyond the ones needed.
  - `mle(f, x0[, opts])`: maximum likelihood for a log likelihood you
    write, returning one number or one entry an observation. The gradient
    and the Hessian are exact; `cov` is "hessian", "opg" or "robust" (the
    sandwich). Also `loglik`, `grad`, `H`, `aic`, `bic`.
  - `wald(r, R[, q])` tests `R b = q`; `delta(r, g)` gives a function of
    the estimates with its standard error, by the exact Jacobian.
- Regressors or instruments that are not independent are refused by
  name ("regressor 3 (x plus one) is a combination of the regressors
  before it"), and so is a parameter a likelihood does not identify.

### Language
- **`qr(A, "thin")`**: Q with min(m, n) columns and R with as many rows.
  The Q of `qr(A)` is m by m, which for a regression of 100,000
  observations is 80 GB.

### Testing
- tests/ref_est.py (20 reference scripts now) against statsmodels 0.15
  and linearmodels 7.1: `ols` with six covariance estimators and with
  weights on 60 data sets, `iv` on 40, `mle` on 24 probit, logit and
  Poisson models and 8 normal regressions, `wald` and `delta` on 30.
  Every number agrees to 1e-10 or better. 27 planted defects in the
  package: 27 fail it.
- tests/125_est.test: 77 goldens, the refusals among them. Five planted
  defects in `qr(A, "thin")`: four failed the goldens as they stood;
  the fifth (rounding left below the diagonal of R) passed them and
  the reference, and has a golden now. Three in the package's rank
  test: each fails a golden.
- bench/cases.txt: two cases for the package (`ols` with robust errors
  on 2000 x 5, a probit by `mle` on 400 observations: 1.1 ms and
  1.0 ms on both backends); 40 cases, baselines recorded again.

### Documentation
- PACKAGES.md, section 20, with three worked sessions.
- KNOWN_LIMITATIONS.md: "Estimation", with what is not there.
- CHARTER.md: the three pieces are shipped; nothing is in hand.
- PLAYBOOK.md: three traps.

## 0.1.92 — singular to working precision is refused; nan in a matrix is nan

Design entry 45. Two rulings of the owner (2026-12-16), each ending a
difference between backends.

### Language
- **A square system that is singular to working precision is refused**, by
  `A \ b`, `b / A`, `inv(A)` and `A ^ -k`, on every backend and in the
  same words, and the column is named:
  `[1, 2, 3; 4, 5, 6; 7, 8, 9] \ [1; 2; 4]` is "left division: matrix is
  singular to working precision: column 3 is a combination of the columns
  before it; pinv(A) * b gives the minimum-norm least-squares solution".
  Until now the built-in kernels answered that system with numbers of
  size 1e15 and no message, and OpenBLAS refused it.
- The rule: scale the rows, then the columns, by powers of two until the
  largest entry of each is between 1/2 and 1; refuse when
  `1 / norm(inv(A))` of that matrix is at most 16 eps. In terms of a
  condition number the line falls between 1e15 and 1e16 at any size.
- **Badly scaled is not singular.** `[1, 1; 1e-20, 2e-20] \ [1; 1]`, a
  diagonal matrix over 300 orders of magnitude and the `X'X` of
  regressors sixteen orders apart are answered, as before.
- **A nan anywhere in the matrix makes every entry of the answer nan**,
  from `\`, `/` and `inv`, on every backend. OpenBLAS used to report a
  singular matrix (LAPACK's pivot search steps over a nan). A nan in one
  right-hand side stays in its column, as it did.
- Refusals from `inv` begin "inv:" and those from `/` "right division:"
  and speak of rows; all of them used to say "left division".
- **Rectangular systems: low rank is refused even when no one column
  gives it away.** The rank test of 0.1.89 reads the diagonal of R. A
  matrix of low rank whose leading columns are themselves nearly
  dependent can leave nothing small there: 12 of 7200 such matrices were
  answered. The norm of the inverse of R is now held to the same line,
  and the refusal names the column that weighs most in the dependency.

### Not changed
- The sparse solver refuses an exactly zero pivot and nothing else.
- `inf` inside a matrix gives whatever elimination makes of it.
- `rcond`, `det`, `lu`, `pinv` and the decompositions.

### Cost, and speed
- Three extra right-hand sides ride along in every dense solve. Against
  0.1.91, with the test: a lone 300 x 300 solve takes 2.29 ms, not 2.73,
  on the built-in kernels and 0.97, not 1.40, on OpenBLAS; a 50 x 50 one
  21 microseconds, not 32; `inv` and solves with many right-hand sides
  are unchanged to 8% faster. The smallest systems pay: 0.54 microseconds
  for a 5 x 5 solve (0.41), 0.28 for a 2 x 2 (0.16).
- What paid for it: a matrix of doubles is copied into the kernel's
  buffer, not fetched entry by entry; and in the built-in kernel up to 16
  right-hand sides ride in the rows of the matrix, with the back
  substitution done a row at a time. The answers are the same to the bit
  (48 systems compared with 0.1.91's).
- bench/cases.txt gains three cases that the first draft of the test
  would have failed badly: a badly scaled 300 x 300 system (ten times
  slower in that draft), a 5 x 5 solve in a loop, a 50 x 50 solve.

### Testing
- tests/ref_singular.py (`make refs`, 19 scripts now): 2706 matrices
  singular before rounding, made six ways, every one refused and the
  named column checked; regular matrices answered with residuals at
  rounding level; the grey zone decided as the rule computed
  independently decides; badly scaled systems answered; nan; complex;
  and matrices built so that the null direction hides from the probes.
  All agree on tier0 and on OpenBLAS + NLopt.
- tests/ref_lstsq.py gains 3960 rectangular matrices of low rank.
- tests/124_singular.test: 60 goldens, the same file on every backend.
- 19 defects were planted, one in each branch of the new code. 18 fail a
  reference or a golden. The nineteenth (the probes' solutions read
  unscaled) is a defect of speed only, and shows as a factor of ten in
  the new benchmark case.

### Documentation
- MANUAL.md, "Linear algebra": the square case and the line.
- KNOWN_LIMITATIONS.md: two entries that said "differs by backend, waits
  for a ruling" are replaced by what was ruled; a new one for `inf`.
- PLAYBOOK.md: four traps (the threshold with a tail; singular, or in
  different units; the check that cost more than the work; five checkers
  that could not be trusted).

## 0.1.91 — the reference scripts run in CI; timings have a baseline

Design entry 44. Nothing in the language changes.

### Testing
- **`make refs` runs every reference script** (tests/ref_*.py: Cozy
  against numpy, scipy, pandas, sympy, ArviZ and Dynare) and gives one
  verdict. What a script needs is read from its imports; a script that
  cannot run here is skipped and named, and `COZY_REQUIRE_REFS=1` makes
  that a failure. All 18 agree on tier0 and on OpenBLAS + NLopt.
- **CI runs them** (a new job, refs) on both Linux backends, with the
  Python versions in tests/requirements-refs.txt and Dynare 6.0.
- **Three references that only printed now end in a verdict.**
  ref_dsge.py, ref_dsge2.py and ref_occbin.py compute the numbers that
  71_dsge, 78_dsge2 and 77_occbin pin as literals. tests/refpins.py now
  checks that every such literal is a number the reference produces: 478
  literals, 458 looked up and 20 that are rounding dust and only counted.
- **The 28-variable model has a reference.** Its second-order solution in
  78_dsge2.test was computed with Dynare by hand at 0.1.34. ref_dsge2.py
  now writes the fixture out in Dynare's language and solves it: Dynare
  6.0 gives the pinned numbers to 2.5e-10.
- ref_dsge.py also solves the small three-equation model that 71_dsge
  uses to test the reader; its three literals had no source either.

### Timings
- **`make bench`** times 35 cases (bench/cases.txt) and compares with
  bench/baseline.json for the backend built; **`make bench-record`**
  rewrites that baseline. Ratios are divided by their median, so the
  comparison reads the same on a faster or slower machine. Baselines are
  recorded for tier0 and for OpenBLAS + NLopt.
- `make test` runs every case once, so a case cannot stop working
  unnoticed.

### Documentation
- MANUAL.md said `eig(rand(300))` was about 158 times faster with
  OpenBLAS. That was true of kernels long since rewritten: it is 7.8
  times. The README quotes the baseline and says where it is.
- KNOWN_LIMITATIONS.md: on the built-in kernels `eig` of a symmetric
  matrix is slower than `eig` of a general one (196 ms against 82 ms at
  200 x 200).
- CHARTER.md: what is in hand, and what 0.2.0 is.
- PLAYBOOK.md: three traps (the reference that only printed; the
  speed-up that outlived its kernels; the benchmark that timed the
  neighbours).

## 0.1.90 — derivatives through `\`, `/`, `inv`, `det` and `chol`

Design entry 43. A likelihood with a covariance matrix in it now has an
exact gradient and an exact Hessian.

### Language
- **`A \ B`, `B / A`, `inv(A)`, `det(A)` and `chol(A)` take matrices of
  duals and hyper-duals**, and are recorded on the tape. So `grad`,
  `tapegrad`, `hess` and `jacobian` pass through them, and the optimizers
  in optim.cz with them. Until now each of the five refused.
- The value part of the answer is the real function's, to the bit: the
  real kernel computes it, and the derivative parts are a correction
  made of products and of solves with the real matrix. Nothing is
  factored in dual arithmetic.
- `det` keeps its derivatives at a singular matrix, where it has them:
  `det([dual(1, 1), 2; 2, 4])` is `0 + 4 eps`. Up to 4 x 4 it is
  differentiated as the polynomial it is, so integer matrices give exact
  derivatives.
- `\`, `inv` and `chol` refuse what they refuse for a real matrix
  (singular, not positive definite), with the same words.
- `A ^ -k` of a dual matrix follows, being `inv`.
- Not least squares: `A \ b` with a matrix that is not square is refused
  when either side carries a derivative, and names the normal equations.
  Not the decompositions: `eig`, `svd`, `lu`, `qr`, `schur`, `pinv`,
  `rank`, `expm`, `rcond` take real matrices as before; their refusal now
  lists what does differentiate.

### Fixed
- **`det` of a real matrix with a nan in it was 0 on OpenBLAS** (nan on
  the built-in kernels). LAPACK's pivot search steps over a nan and can
  then report a singular matrix. It is nan on every backend now. Found
  by running the new goldens on the second backend. (`\` and `inv` have
  the same difference, an error instead of nan; that is recorded in
  KNOWN_LIMITATIONS and not changed here.)

### Checked
- tests/ref_adlinalg.py, four independent checks, on both backends:
  derivative parts along random directions against numpy's complex step
  (sizes 1 to 40: first order to 2e-15 of scale); the builtins against
  the same functions written in Cozy an element at a time and
  differentiated by what already existed (162 functions, n to 4: forward
  4e-16, tape 4e-16, Hessians 4e-14); tapegrad against forward
  directions (30 functions to n = 40: 3e-16); and `det` near and at
  singular matrices against exact rational arithmetic (first and second
  derivatives to 1e-11 of a cofactor at every condition number).
- Twelve defects planted one at a time (a missing second pass, a wrong
  sign, a dropped term, a plane swapped, the value part not restored,
  ...): the script fails on each, by 5 to 212 checks.
- tests/ref_tape.py: its sweep of every builtin and operator form now
  meets these five on the tape; 1869 expressions answered both ways and
  agree.
- tests/123_adlinalg.test: 98 goldens.

### Measured
Two cores. The log density of 300 observations whose covariance depends
on 3 parameters, by `chol` and a solve with the factor: `f` 10 ms; a
forward pass 35 ms for each parameter; the tape 105 ms whatever their
number (49 ms of it building the covariance an element at a time); a
Hessian 81 ms for each pair. On OpenBLAS: 4.5, 14, 65 (48) and 29 ms.

3762 goldens; 225 builtins.

## 0.1.89 — the limitations file, executed; collinear regressors refused

KNOWN_LIMITATIONS.md carried entries inherited from Neutrino. Each was run
against Cozy. Four were false, and one of the four was false because the
code was wrong, not the sentence.

### Fixed
- **`A \ b` with collinear columns returned coefficients of size 1e16.**
  The file said a rank-deficient rectangular system is refused. The test
  behind that was "a diagonal entry of R is exactly zero", which rounding
  never leaves: a constant with a dummy for every group (the
  dummy-variable trap), a duplicated regressor, a wide system with a
  repeated row were all answered, with numbers like `-3.3e16`. The test
  is now the angle between each column and the ones before it, which does
  not depend on how the columns are scaled. The refusal names the column
  (for a wide matrix, the row) and points to `pinv(A) * b`. `/` says "right
  division" and names rows. nan in the data is still nan in the answer.
  Checked by tests/ref_lstsq.py: 600 deficient matrices of four kinds, all
  refused with the right column named (on 0.1.88: none of the 600); 330 of
  full rank, polynomial regressors and Hilbert matrices among them, all
  answered and right.

### Documents
- KNOWN_LIMITATIONS.md: the title said Neutrino. Removed: "there is no
  getfield/setfield" and "only strfind is missing" (all three exist, and
  `setfield` adds a field). Rewritten to what the code does: `eig`'s
  eigenvectors (from the Schur form, not inverse iteration; a defective
  matrix gets parallel vectors), rectangular `\` (above), the plotting
  entry ("deferred to the successor language": this is the successor),
  reseeding (`now()` exists). Added, each one run: string patterns are
  literal; nothing holds records but a record; a square system singular
  only to rounding is answered with numbers of size 1e15 and no message by
  the built-in kernels, and refused on OpenBLAS.
- **tests/122_limits.test** executes the sentences of that file that can
  be written as a line of code, 39 of them, so the next one to go stale
  fails a golden.
- CHARTER.md: "Current task" still described 0.0.5. Rewritten.
- MANUAL: collinear regressors under "Linear algebra".

3664 goldens; 225 builtins.

## 0.1.88 — kind, elt, and the kernels at -O3

Design entry 42.

### Language
- **`kind(x)`** names what a value is, with the names the error messages
  use: `"Int"`, `"Float"`, `"Bool"`, `"String"`, `"Complex"`, `"Date"`,
  `"Dual"`, `"HDual"`, `"Null"`, `"Array"`, `"Sparse"`, `"Tensor"`,
  `"Record"`, `"Closure"`, `"Builtin"`.
- **`elt(x)`** names what an array holds (`"Float"`, `"String"`, ...); an
  empty array still knows. A sparse matrix holds `"Float"` or `"Complex"`,
  a tensor `"Float"`. Of any other value, `elt(x)` is `kind(x)`.
- Both answer for every value and neither raises. Kinds are strict, so
  code written for more than one kind has to ask before an operator
  refuses; until now the packages asked by trying an operation and
  catching the error.

### Packages
- `table.cz` and `sparselin.cz` ask with `kind` and `elt` where they used
  `try`. Checked on 1754 calls with arguments of every kind, before and
  after: the same calls succeed and fail, with the same answers and
  messages, except for the next item.
- **`eigs` refuses an argument that is not a matrix of numbers**, and names
  what it got. Its old test for a sparse matrix was also true of a Bool, a
  string, a record or a function, and such an argument was reported as
  "A - sigma I cannot be factored ... if sigma is an eigenvalue, move it a
  little".

### Build
- **The built-in kernels (`linalg_tier0.c`) are compiled at `-O3`**; every
  other file stays at `-O2`. Measured with GCC 13 on x86-64: the matrix
  product is 1.8 times as fast (9.9 to 5.5 ms at 300 x 300), `\` 1.2 times
  and `eig` 1.15 times. `-O3` on every file was measured too and is a net
  loss (the interpreter's loop 28% slower, `sort` nearly twice as slow).
  Nothing changes with OpenBLAS or Accelerate, which replace that file.
  `make KERNEL_OPT=` gives the old build. An existing build tree rebuilds
  once.

### Documentation
- The README gave the built-in `eig(rand(300))` as 20.6 s, a figure from
  0.1.6. It is 0.33 s; the paragraph now carries what was measured at
  this release.

3625 goldens; 225 builtins.

## 0.1.87 — a limitation that was no longer one

### Documentation
- KNOWN_LIMITATIONS still said that `grad` costs one pass per parameter and
  that reverse mode "is not built". It was built at 0.1.85. The paragraph
  now says what remains true (`hess` and `jacobian` are forward mode).
  Design entry 37's parked note points to the entry that built it.

No change to the language or the library. 3535 goldens; 223 builtins.

## 0.1.86 — Windows, by WSL

Piece 11 of design entry 41, and the last.

### Documentation
- **Windows.** There is no Windows build; Cozy runs under WSL as the
  Linux program. The README has the commands, from `wsl --install` to
  `make install`. The Linux half was run on Ubuntu 24.04 (what WSL
  installs, and what CI runs); the Windows half is Microsoft's documented
  command and has not been run by the project.
- KNOWN_LIMITATIONS lists what a native port would have to replace.

No change to the language or the library. 3535 goldens; 223 builtins.

## 0.1.85 — reverse mode: a gradient from one evaluation

Piece 10 of design entry 41.

### Added
- **`tapegrad(f, x)`**: the gradient of `f` at `x` in reverse mode. `f` is
  evaluated once on values that record what is done to them, and the
  record is played backwards: every partial derivative at once, for a few
  evaluations of `f` however many variables there are.
- **`grad` (autodiff.cz) uses it from 8 variables up**, and forward mode
  below that or wherever the tape declines. Nothing that worked stops
  working; the optimizers in optim.cz gain without a change. A Poisson
  likelihood, 20000 observations and 100 coefficients: the gradient took
  0.77 s and takes 0.02 s.

### How it is built
- No new kind. While a tape records, the eps part of a dual number names
  a node of the record where it used to hold a number. The derivative
  rules are not written a second time: each weight is asked of the
  forward-mode code. An operation the tape was never taught makes a
  refusal, not a wrong number.

### Limits worth knowing
- It raises (and `grad` falls back) on a derivative that is not finite,
  and on `pmap`, `dual()` or another `tapegrad` inside `f`.
- `hess` and `jacobian` are forward mode still.
- Only the matrix product is recorded whole; long elementwise
  computations cost the tape 5 to 50 evaluations of `f`.

Checked against forward mode over every builtin and operator form
(`tests/ref_tape.py`: 21984 expressions).
3535 goldens (3482); 223 builtins (222).

## 0.1.84 — tensors

Piece 9 of design entry 41.

### Added
- **`Tensor`**, a new kind: real numbers on 3 to 8 axes. `tensor(dims)`
  makes zeros, `tensor(dims, values)` fills one. `T[i, j, k]` is an
  element; an Int index drops its axis and a colon or range keeps it, so
  `T[1, :, :]` is a matrix like any other and `T[2, 3, :]` a column.
  Assignment takes a number or a value of the selected shape. `end`
  works on every axis.
- **The algebra**: `T + S` and `T - S` for one shape, `T * 2`, `T / 2`,
  `T + 1`, `-T`; **`contract(A, B, i, j)`** (sum over an axis of each;
  lists for several pairs; `contract(T, i, j)` for a trace);
  **`outer(a, b, ...)`**; **`permute(T, p)`**. Operands may be matrices
  and vectors. Nothing broadcasts, and anything left with two axes or
  fewer is an ordinary matrix, column or number.
- **`coskew(X)`** and **`cokurt(X)`**: the co-skewness and co-kurtosis
  tensors of the columns of `X`. A portfolio's third moment is `coskew`
  contracted with the weights three times. 5000 x 30 takes 0.02 s.
- **`third(f)`** in autodiff.cz: the tensor of third derivatives, the
  exact Hessian differenced once (about nine digits).
- `ndims(x)`; `size`, `numel` and `reshape` take a tensor; `save` writes
  one; `who` lists one.

### Fixed
- The check of every builtin's help example had been checking none ("0
  of 0 verified", since the table moved out of eval.c). It runs all 266
  now and fails on an empty count. `today`'s example had never worked.

### Limits worth knowing
- Reals only. No elementwise product of two tensors, no comparison, no
  `sum` or `abs` of one: take a slice, or `reshape(T, 1, numel(T))`.
- A row or a column is a vector to `outer` and `contract`. Where an
  extent is 1 this can surprise; see KNOWN_LIMITATIONS.

Checked against NumPy and SciPy on 1832 results (`tests/ref_tensor.py`).
3482 goldens (3329); 222 builtins (215).

## 0.1.83 — pmap: map on all the cores

Piece 8 of design entry 41.

### Added
- **`pmap(f, A)`**: `map(f, A)` with the calls shared among worker
  processes, one per core (`pmap(f, A, workers)` to say how many). Each
  worker starts as a copy of the session, so `f` sees every global,
  captured value and loaded package it would see in `map`; only results
  come back. Eight calls of a 3-million-step loop: 1.10 s in `map`,
  0.56 s on two cores.
- **Random numbers by position.** Each call draws from a stream fixed by
  `rng` and the element's place in `A`: the answer is the same on one
  worker or sixteen, and on another machine.
- **A row or a column from `f` is a row of the answer**, in `map` and in
  `pmap`: `map(fn x -> [x, x^2], [1, 2, 3])` is a 3 x 2 matrix. A
  replication returns its estimates and the simulation comes back as a
  matrix. (A reduction, `sum[k = 1:n] ...`, still wants numbers.)
- A call that raises is reported with its element (`pmap: element 4:
  ...`), the first in the order of the elements, and the other workers
  are stopped. What the calls print appears in the order of the elements.
  Ctrl-C stops the job and leaves no worker behind.
- In the browser, and inside a worker, `pmap` makes the calls in
  sequence on the same streams: the same numbers, no faster.

### Fixed
- `map` stored a complex result among duals as a dual (`2i` became
  `2eps`), and made dates of numbers returned among dates. Both are
  refused now, as a matrix literal refuses them.

### Limits worth knowing
- What a call changes (a global it assigns) stays in its worker. Results
  are numbers, strings, or rows of them; not Records.
- Starting costs 0.3 ms and each element half a microsecond: `pmap` is
  for calls that do real work.
- No Windows build (WSL is Linux).

Checked against `map` itself on 950 generated cases
(`tests/ref_pmap.py`), and from outside the session for interrupts and
killed workers (`tests/run_pmap.py`). 3329 goldens (3224); 215 builtins
(214).

## 0.1.82 — the sparse direct solve; a few eigenvalues

Piece 7 of design entry 41.

### Added
- **`S \ b` for a sparse `S`**: a direct solve by sparse LU with pivoting
  (it used to be refused). `b` is a dense column or a matrix of right-hand
  sides. A tridiagonal system of 200000 unknowns takes 0.02 s; a 200 x 200
  grid, 40000 unknowns, one second.
- **`lu(S)`** of a sparse matrix returns `{L, U, p, q}` with sparse factors,
  and **`lusolve(F, B)`** solves from them, so one factorization serves
  many right-hand sides.
- **`eigs(A, k)`** in sparselin.cz: the `k` eigenvalues of largest
  magnitude, and their eigenvectors, of a sparse or dense matrix;
  **`eigs(A, k, sigma)`** the `k` nearest `sigma` (0 for the smallest).
  An eigenvalue that occurs twice is returned twice.

### Limits worth knowing
- Real square sparse matrices. The ordering keeps fill inside a band, so
  banded and grid problems are fast and a matrix with nonzeros scattered at
  random is not (nor is it in SuperLU): use `cg` there.
- `eigs` on a matrix that is not symmetric, with eigenvalues close
  together, can take seconds where ARPACK takes tenths.

Checked against SuperLU and ARPACK (SciPy) by `tests/ref_sparse.py`.
3224 goldens (3175); 214 builtins (213).

## 0.1.81 — the distributions take arrays

Piece 6 of design entry 41.

### Changed
- **Every `pdf`, `pmf`, `cdf`, `inv`, `logpdf` and `logpmf` in dist.cz takes
  arrays**, for `x` and for each parameter (arrays of one shape; a number
  goes with every element). `norm.pdf([-1, 0, 1], 0, 1)` is three
  densities; `sum(norm.logpdf(y, X * b, s))` is a regression's log
  likelihood, and dual numbers pass through it. A million normal log
  densities take 0.06 s, where mapping the old function over them took
  0.19 s.
- A point outside the support is 0 (or `-inf` for a log density) in its
  own element. `pdf`, `pmf` and `cdf` refuse a parameter that is out of
  range anywhere in an array; the log densities return `-inf` there, as
  they did for a single value.
- A call with one `x` costs about twice what it did (0.4 microseconds for
  `norm.logpdf`): numbers and arrays share one implementation.

Values are unchanged: `tests/ref_dist.py` agrees with SciPy as before, and
836 array calls equal one call per element exactly. 3175 goldens (3136).

## 0.1.80 — table.cz: sort, group, join

Piece 5 of design entry 41.

### Added
- **table.cz**, a new package for tables, which in Cozy are what
  `readtable` returns: records of columns. Nine functions:
  `sortby(t, keys[, dir])` (several keys, each ascending or descending,
  stable), `groupby(t, keys[, aggs])` (summaries are a record of functions
  of each group's rows), `join(a, b, keys[, how])` (inner, `"left"`,
  `"outer"`; several keys; many-to-many), `rows(t, i)`, `select`,
  `rename`, `stack`, `nrows`, and `view(t[, n])`, which prints a table in
  aligned columns.

### Fixed
- The manual said `readtable` rejects a column of text. It has returned
  one as strings for some time; the paragraph now says so.
- `reshape` of an empty array passed a null pointer to memcpy (harmless in
  practice, undefined in C; found by the sanitizer on a table with no
  rows).

Checked against pandas by `tests/ref_table.py` (199 comparisons). At
200000 rows: a two-key sort 0.12 s, 5000 groups 0.11 s, a join 0.17 s.
3136 goldens (3061); 18 packages (17).

## 0.1.79 — interpolation, systems of equations, differential equations

Piece 4 of design entry 41.

### Added
- **`interp1(x, y, xq[, method[, outside]])`**, a builtin: interpolation
  through a table by `"linear"` (the default), `"nearest"`, `"previous"`,
  `"next"`, `"pchip"` (shape-preserving cubic) or `"spline"` (not-a-knot
  cubic, as Octave's). Outside the range of `x` it gives `nan`, or a number
  you name, or with `"extrap"` the end piece continued. A matrix `y` is a
  series per column.
- **`fsolve(f, x0)`** in optim.cz: n equations in n unknowns, by Newton's
  method on the exact Jacobian inside a trust region. Returns
  `{x, fx, iters, converged}`; `converged` is false where the system has no
  root nearby. A step that would leave the domain of `f` is shortened, not
  fatal. `opts.jac`, `opts.tol`, `opts.maxit`.
- **`jacobian(f)`** in autodiff.cz (exact, one dual pass per input) and
  **`fdjac(f)`** in optim.cz (central differences, for an `f` that dual
  numbers cannot pass through).
- **ode.cz**, a new package: **`ode45(f, tspan, y0)`** (Dormand-Prince, the
  one to try first) and **`ode23s(f, tspan, y0)`** (Rosenbrock, for stiff
  problems, on an exact Jacobian). `tspan = [t0, t1]` returns every step;
  more than two times returns the solution exactly at those. `ode45` passes
  dual numbers through, so the derivative of a solution by a parameter is
  one more solve, and it accepts complex equations.
- **`atan2` and `hypot` differentiate**: first and second derivatives
  through dual and hyper-dual numbers. They refused both.

### Fixed
- `hypot` or `atan2` of a hyper-dual and a dual read one as the other's
  bits; the internal readers of dual numbers are now total.
- Fifteen two-argument builtins (`atan2`, `mod`, `beta`, `besselj`, ...)
  refused a string as "min/max: undefined for strings". Each now says its
  own name.
- macOS CI failed 0.1.77 on a timing comparison in the dual-array tests;
  the three comparisons now retry.

Checked against SciPy by `tests/ref_interp.py`, `tests/ref_solve.py`
(MINPACK's test systems) and `tests/ref_ode.py` (`ode45` takes the same
steps as `RK45` in 18 runs; `ode23s` against Radau at 1e-12). 3061
goldens (2923); 213 builtins (212); 17 packages (16).

## 0.1.78 — fft, ifft

Piece 3 of design entry 41.

### Added
- **`fft(x)`, `ifft(X)`**: the discrete Fourier transform and its inverse,
  in numpy's and Octave's convention, for any length in `n log n` time (a
  power of two is fastest; a prime about six times slower). A matrix is
  transformed column by column; `fft(x, n)` pads with zeros or cuts. A
  million points take about a second on the built-in backend.

### Changed
- **`mcmc.ess` is about fifteen times faster on long chains** (0.06 s at
  80000 draws, from about a second): its autocovariances are computed with
  the transform instead of blocked matrix products. The values agree with
  ArviZ to 5e-14, as before.

Checked against `numpy.fft` by `tests/ref_fft.py`. 2923 goldens (2893);
212 builtins (210).

## 0.1.77 — try: carrying on after an error

Piece 2 of design entry 41.

### Added
- **`try(f)`** calls a function of no arguments and answers whether or not
  it raises: a record `{ok, value, error, trace}`. **`try(f, default)`**
  answers the value, or the default if it raised. The call to protect is
  written inside the function: `try(fn -> fit(draw), nan)`. A loop of a
  thousand fits survives the three that fail.
- No new syntax: `try` is a builtin, like `fzero` and `minimize`, which
  also take your code as a function.
- An interrupt is not caught, so Ctrl-C stops a loop of `try` as it stops
  any loop. What the function did before raising is not undone.

2893 goldens (2864); 210 builtins (209).

## 0.1.76 — pinv, rank, nullspace, expm; order, argmax, match; sets

The first of eleven pieces (design entry 41: owner, "let's beef up the
numerical primitives and language itself first + scale").

### Added
- **`pinv(A)`, `rank(A)`, `nullspace(A)`**: the Moore-Penrose inverse, the
  rank, and an orthonormal basis of the null space, for a matrix of any
  shape, real or complex. Three readings of one SVD with one rule for what
  is zero (below `max(m, n) * eps` times the largest singular value; a
  second argument gives an absolute tolerance).
- **`expm(A)`**: the matrix exponential, by scaling and squaring with the
  degree-13 Pade approximant.
- **`order(x)`**: the positions that sort a vector, so `x[order(x)]` is
  `sort(x)` and `names[order(score, "desc")]` ranks one array by another.
  Stable; numbers or strings; nan last in both directions.
- **`sort(x, "desc")`**.
- **`argmax(x)`, `argmin(x)`**: the position of the first largest or
  smallest element. A missing element is an error that says so;
  `argmax(x, "omit")` passes over the missing.
- **`match(x, table)`**: the position of each element of `x` in `table`, 0
  where absent. The primitive under membership and joins.
- **`set.cz`**: `ismember`, `union`, `intersect`, `setdiff` over arrays of
  numbers or strings. `load("set")`.

### Fixed
- **A decomposition of a String matrix answered with numbers.**
  `svd(["a", "b"]).S` was `[1.3e14]` (the string's pointer); `eig`, `lu`,
  `qr`, `chol`, `schur` and `rcond` did the same, and a Date matrix gave the
  bits of its double. They refuse, as `det` and `inv` did. This was the
  bug of 0.1.72 in a third function that reads a value's bytes; the
  sanitizer build's sweep covers it now.
- **`svd` could return nan on the built-in backend** (and so in the
  browser) when two or more columns were exactly dependent on the rest: of
  random 5x5 matrices with only two nonzero rows, more than half. One
  dependent column was never enough. OpenBLAS and Accelerate builds were
  not affected.

Checked against numpy and scipy by `tests/ref_linalg.py`. 2864 goldens
(2762); 209 builtins (201).

## 0.1.75 — a package's function is named as you call it

Addendum to design entry 40 (owner, on 0.1.74: "the help behavior and in
general function calls are inconsistent. i have to do help(norm.pdf) but
the function name is listed as dist_norm").

### Fixed
- **`help(norm.pdf)` was headed `dist_norm_pdf(x, mu, sigma)`**: the name
  the package's file gives the function, which since 0.1.74 nobody outside
  the package can type. It is headed `norm.pdf(x, mu, sigma)`, the
  description no longer repeats the signature, and the same holds for a
  function held in a variable. A helper reached through `eval("name",
  "pkg")` keeps its own name and is called "package helper, not exported".
- **`help("dist")` left `norm` out** of the package's list (it found the
  builtin `norm` that the record covers), and listed no record at all:
  only functions had a line. Each record is listed with what it holds
  (`norm   pdf cdf inv rand logpdf`).
- **An error's trace named `dist_norm_pdf (line 91)`** — line 91 of what?
  A package's function is named as it is called, with its file: `in
  norm.pdf (packages/dist.cz line 91)`. Helpers keep their own names.
- The prompt read memory it had just freed after rewriting `lookfor
  words` into a call (the tests that follow looked at the old line). No
  wrong behavior was seen; the pointer is renewed.

### Added
- **`help norm.pdf`, `help dist`, `who dist`, `who dist sorted`** at the
  prompt, in the terminal and in the browser: the words go bare, as
  `lookfor`'s already did. `help` and `who` alone, or with a parenthesis,
  are the calls they always were, and a variable called `who` still works.

2762 goldens (2760); 60 script checks (46).

## 0.1.74 — packages have names of their own: export()

Design entry 40, which overrides entry 7 (owner, on 147 lines of `who`
after one `load`: "is there a way to organize this better?"; then "we need
B", three rulings, and "do this for all other packages").

### Fixed
- **A variable of yours could change what a package computed.** Every
  helper of a loaded package was a workspace global, and a package's
  functions looked their names up there. `let dist_pi = 3; norm.pdf(0, 0,
  1)` answered 0.408248 without a word; `let dist_isint = 5` made
  `binom.pmf` fail; `keep("norm")` stranded `norm.cdf` on an undefined
  name; and loading a package overwrote a variable that shared a helper's
  name. None of these can happen now.

### Added
- **`export("name", ...)`** at the top level of a file makes it a
  package. Its `let`s go into a table of its own; the workspace gets the
  exported names and nothing else, and `who` lists those as the package.
  A package's functions read their own names and the standard library,
  never the workspace. A file without an export line loads as it always
  did.
- **All fifteen library packages are packages.** Loaded together they put
  122 names in the workspace, where 0.1.73 put 385: `dist` 17 (of 147),
  `dsge`, `nowcast`, `fred` and `phys` one record each, `symb` 25 (of 42),
  `optim` 10 (of 15), `astro` 16 (of 23), `finance` 17 (of 19),
  `sparselin` 3 (of 5), `autodiff` 3 (of 4); `ts`, `poly`, `rmt` and
  `scatter` export everything they define.
- **`load` checks a package when it loads it.** Every name the package's
  functions use must be its own or the standard library's — in every
  function, called or not — or the load fails, naming the function and the
  name. A package that fails gives the workspace nothing.
- **A package builds on packages.** `load` inside a package's file makes
  the loaded exports that package's names too (and the workspace's, as
  before: `load("optim")` still gives you `grad`). A package already
  loaded is not run a second time for it.
- **`eval(code, "pkg")`** reads and assigns a loaded package's own names,
  helpers included: `eval("dist_pi", "dist")`. For looking inside, and for
  testing a helper.

### Changed
- **A helper is no longer callable from the prompt.** `dist_Phi`,
  `sl_norm`, `op_dot`, the `dg_` functions and their like were never
  documented, but they were reachable; they are reached through
  `eval("name", "pkg")` now. The book used two of them (`dist_Phi` in the
  probit problem, `sl_norm` in the sparse one) and uses `norm.cdf` and
  `max(abs(...))` instead; the numbers are the same.
- **`lookfor` lists a package function by the name you call it by**
  (`binom.cdf`, `dsge.irf`, not `dist_binom_cdf`, `dsge_irf`), and no
  longer lists four helpers that cannot be called.
- **`help`** names the package of a package's function from the function
  itself; `help(dsge)` no longer adds a line about `who("dsge")`, which
  now has one name to list. `who` says "1 name".
- **`save`** writes a package's function held in a variable as
  `eval("name", "pkg")` (its source names helpers the workspace does not
  have), and refuses one made inside a package, such as `d(sin)`.
- **`run()` of a package is refused**, before any of it lands in the
  workspace: a package is loaded.
- The hint "it lives in packages/x.cz" is given for exported names only
  (194, from 458). It had been offering `i`, a `let` inside a function of
  dist.cz.
- Speed: one to two percent slower on the three timings taken (a loop of
  calls, package calls, an MCMC run), which is also what this release
  measures with the old interpreter loop put back: not distinguishable
  from zero here. Design entry 40 has the figures.
- `demo.cz` and `tutor.cz` are not packages: they run in the workspace
  what you would have typed. KNOWN_LIMITATIONS has a Packages section.
- PACKAGES.md "Writing your own" teaches the package law in place of the
  helper-prefix convention; `make test` fails a library package without an
  export line. 2760 goldens (2715).

## 0.1.73 — refused calls leave nothing behind

Addendum to design entry 39 (owner: "let's fix this now").

### Fixed
- **Nine builtins and the matrix power leaked memory when they refused an
  argument.** `var`, `std`, `median`, `cov`, `corr`, `quantile`, `diff`,
  `hdual`, `betainc` over an array, and a string or date matrix raised to a
  power: each
  allocated its buffer or its result and then raised from the loop that
  filled it (`quantile("ab", [1, 2, 3])`, `var(["a", "b"])`,
  `betainc([0.2, 2.5], 2, 2)`). Every refusal that depends only on the
  arguments is now made before anything is allocated. The messages are the
  same; `quantile` also refuses a `nan` probability.
- **`diff` of dates gives days.** `diff([date(2026, 1, 1), date(2026, 2,
  1)])` printed `[1970-02-01]`: the 31 days had been stored back as a date.
  It is `[31]`.
- **`hdual` with an empty array argument** read an element the array does
  not have; it is refused.
- **`det` and `inv` of a string or date matrix** read the elements as
  numbers; they are refused, as matrix division has been since 0.1.72.
- **`date(1e300, 1, 1)`** cast 1e300 to an integer (undefined); the parts
  of a date must lie between -1e9 and 1e9.
- `inv(zeros(0, 0))` and the product of empty matrices passed a null
  pointer to `memcpy`/`memset`; the answers were right and still are.

### Changed
- **`tests/run_kinds.py` runs with leak detection on and a wider net**:
  matrices of strings and dates, complex and dual arrays, empty arrays,
  `nan`, `inf`, `1e300`, a sparse matrix. 118680 expressions, most of them
  refusals, about a minute in `make test-asan`. On 0.1.72 it flags 332.
  2715 goldens (2671).
- KNOWN_LIMITATIONS no longer lists the leaks.

## 0.1.72 — int() and float(); a value read as the wrong kind

Design entry 39 (owner: "what kind of conversion functions do you see as
useful? we already have scalar()"; then "build both and fix the bool
assignment").

### Added
- **`int(x)`**: a whole Float as an Int, a Bool as 1 or 0, elementwise; an
  Int passes through. `/`, `floor`, `ceil`, `round` and `trunc` give Floats
  and dimensions and indices must be Int, so `zeros(int(n / 2), 1)`. It
  never rounds: `int(3.5)` is refused, `int(floor(3.5))` is 3.
- **`float(x)`**: an Int as a Float, a Bool as 1.0 or 0.0, elementwise;
  Float, complex and dual pass through. `float(x > 0)` is the dummy
  variable that `x .* (x > 0)` could not make.
- **The errors name the way out.** Where an Int is demanded and a Float
  arrives (an index, an index array, `zeros`/`ones`, `eye`, `reshape`,
  `linspace`) the message ends "int(x) makes an Int of a whole Float".
- **`tests/run_kinds.py`, in `make test-asan`**: every builtin and operator
  called with every kind of value, in a build (`COZY_KIND_TRAP`) where
  reading a value as the wrong kind aborts. 49450 expressions, about five
  seconds. 2671 goldens (2554).

### Fixed
- **Assigning a Bool into a numeric array stored its bytes as a number.**
  `let x = [1.5, 2]; x[1] = true` left 4.94066e-324 in `x` (0 in an Int
  array) — equal to neither 0 nor 1. A number assigned into a Bool array
  turned the array numeric and mangled the Bools in it, and a Date and a
  number crossed the same way. Assignment now keeps numbers, Strings, Bools
  and Dates apart, as the matrix literal always has, and says how to cross:
  "cannot assign Bool elements into a numeric array — float(b) or int(b)
  makes the number".
- **`pick` on string arrays crashed.** `pick(mask, ["a", "b"], ["c", "d"])`
  freed strings still in use (a segfault). It works; `a` and `b` must be of
  one kind, where before strings against numbers gave garbage.
- **The same misread elsewhere**, found by the sweep. `mod`, `rem`, `atan2`
  and `hypot` read a Bool's bytes or a record's pointer as a number;
  `betainc` a Bool array; `date("ab", 2, 2)` gave year 0. They now want real
  numbers and say so. `diag` of a Bool vector was all zeros and is 1 on the
  diagonal; two-argument `min` and `max` of a Bool against a number, `norm`,
  `det`, `inv` and the matrix divisions on Bool matrices now take the Bool
  as 1 or 0, as the reductions and the matrix product always did. Matrix
  division of string arrays is refused.

### Changed
- `packages/dist.cz` uses `int()` where it used `numel(1 : v)`.
- MANUAL: the explicit crossings, in the section on types.

### Known limits (KNOWN_LIMITATIONS.md)
- Which functions count a Bool as 1 or 0 and which refuse it is two lists
  without a rule; `float(mask)` works everywhere.
- Eight builtins leak their scratch when they refuse an argument
  (`quantile`, `hdual`, `var`, `std`, `median`, `cov`, `corr`, `diff`):
  found by the sweep, not fixed here.

## 0.1.71 — discrete distributions, priors and MCMC in dist.cz

Design entry 38 (owner: "one thing i missed is discrete distributions and
MCMC in the dist package").

### Added
- **Six discrete distributions**: `binom`, `poisson`, `geom`, `nbinom`,
  `hyper`, `dunif`, each a record with `pmf`, `cdf`, `inv`, `rand` and
  `logpmf`. `cdf(x)` is defined for every real x and comes from the
  incomplete beta and gamma functions (exact tails, nothing summed);
  `inv(p)` is the smallest k with `cdf(k) >= p`. `geom` and `nbinom` count
  failures (support from 0); `hyper(N, K, n)` is population, marked, drawn.
- **Four more continuous families, the usual priors**: `gam` (shape and
  RATE), `invgam` (shape and scale), `betadist` (`beta` is the builtin
  function), `lognorm`, each with `pdf`, `cdf`, `inv`, `rand` and `logpdf`.
- **Log densities on every distribution**, the six that existed included:
  `norm.logpdf`, `student.logpdf`, ... They are finite where the density
  underflows, flow dual numbers, and return `-inf` — not an error — both
  outside the support and for a parameter outside its domain, so they can be
  the terms of a log posterior.
- **`mcmc.metropolis(logp, x0, n, opts = {})`**: draws from any density
  given by its log. Random-walk Metropolis; step size and proposal
  covariance are tuned during a discarded burn-in (windows that double in
  length) and then frozen, so the kept draws come from a fixed kernel. Four
  chains by default; options `burn`, `chains`, `scale`, `adapt`; `x0` may be
  a matrix of starts. Returns `{draws, logp, accept, mean, sd, ess, rhat, n,
  burn, chains}`. About 500000 iterations a second for one parameter and
  130000 for ten.
- **`mcmc.ess`, `mcmc.rhat`, `mcmc.summary`**: effective sample size and
  split R-hat (the estimators of BDA3; they agree with ArviZ's
  `method = "mean"` and `method = "split"` to 1e-13), and the posterior
  table. Chains that never moved report `nan`.
- `tests/ref_dist.py`: the independent reference (SciPy, ArviZ) for the
  whole package; `tests/101_dist_discrete.test`, `tests/102_mcmc.test` and
  an extended `tests/34_dist.test` carry its numbers. 2554 goldens (2381).

### Changed
- `help(norm)` and the other five original records list five functions,
  not four (`logpdf`). Nothing that existed changed its value.
- PACKAGES.md chapter 1 is rewritten around the larger package; its one
  transcript that printed an error above the command that caused it now
  prints it below.

### Known limits (KNOWN_LIMITATIONS.md)
- A random walk: efficiency falls as one over the number of parameters.
  Hamiltonian Monte Carlo on the exact gradients is parked with its trigger
  (entry 38).
- The diagnostics are the classic ones, not rank-normalized.
- There is no conversion from a whole Float to an Int; the package uses
  `numel(1 : v)`.

## 0.1.70 — a build that does not depend on the register allocator

### Fixed
- **0.1.69 did not build on one of the owner's machines.** GCC there stopped
  in `eval.c` (`matmul_boxed`: "variable 'tmp' might be clobbered by
  'longjmp'", `-Wclobbered`, an error under `-Werror`). CI's GCC 13 and 14
  do not raise it at `-O2`. The warning is decided after register
  allocation, so which locals it names depends on the compiler version and
  the `-O` level: at `-O1`, GCC 13 and 14 name `st` in `vm_take`, GCC 14 also
  `m` in `bi_demean`, and neither names `tmp`. All three are set before
  their `setjmp` and not changed after it, which C defines; the binary was
  never wrong.
  - The buffer pointer the error handler reads is now `Value *volatile tmp`
    at all six `array_build_abort` sites, beside `volatile size_t done`.
    Everything the handler reads is volatile; no compiler has to be trusted
    with it.
  - `-Wclobbered` stays a warning and is no longer an error
    (`-Wno-error=clobbered`), where the compiler has it. Clang does not, and
    refuses the flag under `-Werror`, so the Makefile asks first.
  - CI has a new job that builds both configurations with the newest GCC
    (the `gcc:latest` image), warnings as errors.
  - Nothing changes at run time. On a machine that meets a new warning
    before CI does: `make WERROR=` (PLAYBOOK, "Trap: the warning that
    follows the register allocator").
- **`make test`, and so `./deploy.sh`, failed on a machine without node.**
  The browser tests skip when Playwright is missing, but the recipe named
  `node` itself, so with no node installed make stopped with "node: No such
  file or directory" after everything else had passed. They now run through
  `tests/run_browser.sh`, which looks for node first and skips without it
  (or fails where `COZY_REQUIRE_BROWSER` is set, as in CI). A new check in
  the suite, `tools/check_suite_tools.py`, refuses a `test` recipe that
  names any program other than bash, sh, python3 or timeout, and runs the
  wrapper with an empty PATH to see that it skips.
- A `.cozy_history` file had been committed at the top of the repository (a
  session's history, written there because HOME was unset). It is removed
  and ignored.

## 0.1.69 — the word is the logo; arrays of duals at speed

### Changed
- **Gradients and Hessians by dual numbers are about twenty times faster.**
  An operation on an array of duals used to box every element and send it
  through the scalar code. It now runs in a typed loop, as Float arrays do.
  Measured on a Poisson likelihood with OpenBLAS (N observations, k
  parameters; the analytic gradient is there for scale):

  | | 0.1.68 | 0.1.69 |
  |---|---|---|
  | `grad`, N = 2000, k = 20 | 48 ms | 3 ms |
  | `hess`, N = 2000, k = 20 | 628 ms | 64 ms |
  | `grad`, N = 20000, k = 50 | 3.0 s | 0.14 s |
  | `grad`, N = 20000, k = 100 | 11.1 s | 0.52 s (analytic: 0.03 s) |

  - What takes the loops, for duals and hyper-duals alike: `+ - .* ./ .\ .^`
    and unary minus (array with array, with a Float or Int array, with a
    scalar on either side); `exp log log2 log10 sqrt abs sin cos tan sinh
    cosh tanh asin acos atan asinh acosh atanh cbrt erf erfc gamma lgamma
    floor ceil round trunc`; `sum(A)`, `mean(A)`, `sumsq(A)`; and the
    matrix product `*`.
  - **The numbers do not change.** The elementwise loops, the functions and
    the sums call the same arithmetic as the scalar code, on the same
    operands in the same order, so results are identical to the bit
    (`tests/100_dual_arrays.test` checks every operator, every operand shape
    and every function against the element-by-element computation, for
    equality). Anything a loop does not handle (a Bool or a String across
    from a dual, dual with hyper-dual, a power or a root that would be
    complex) goes to the old code, which gives the same answer or the same
    error as before.
  - The matrix product is the one exception: it is computed as real
    products of the value and derivative parts (through the BLAS when there
    is one), so it agrees with the old code to rounding, as the Float
    product already did. If any entry of the answer is not finite, the old
    code computes the product instead, so `inf` and `nan` behave as before.
  - What is not changed: `grad` still makes one pass per parameter, so its
    cost grows with k (about 2 evaluations of f per parameter now; it was
    about 10). Removing that needs reverse mode (a tape), which is a
    separate decision (design entry 37).
  - Still on the old code for dual arrays: `sum(A, dim)` and the other
    reductions, comparisons, indexing, transpose.
- **A Float matrix product no longer copies its operands.** `X * t` with a
  20000-by-50 `X` took 2.6 ms and takes 0.9 ms.
- **The logo is the word alone** (owner's choice): "cozy" in a fat soft
  serif with two stacked drop shadows, in the same palette. The ringed o of
  0.1.68 is dropped: a ringed dot is a bullseye, and that is another
  company's well-known mark.
  - Where a mark is needed alone (app icon, favicon, REPL banner) it is the
    **c**, cream on the indigo tile.
  - The typefaces are Caprasimo (the word) and Poppins Light (the tagline),
    both under the SIL Open Font License and kept in `brand/fonts/` with
    their licences. The generator no longer needs a font installed.
  - New file: `brand/cozy-logo-mono.svg`, the word in one color without
    shadows.
  - Regenerated everywhere the logo appears: `brand/`, the README, the web
    pages' header mark, favicons and social card, the REPL banner, the title
    pages of the three PDFs.

### Fixed
- **A Bool matrix times a Float matrix gave garbage.** `[true, false] *
  [1.5; 2.5]` printed `[9.88131e-324]`; it is `[1.5]`. (Bool with Int was
  right.) Found while rewriting the product; in the language since 0.0.47.
- **A matrix product that ended in an error leaked memory.** A product with
  no meaning (dual with complex, a Bool matrix with a dual one) raised its
  error without releasing the cells it had built. Found by the sanitizer
  run on the new tests; as old as the product.

## 0.1.68 — the o is the pit: the logo, again

### Changed
- **The logo is redrawn** (owner's choice, from six candidates): the o of
  "cozy" is the conversation pit seen from above. The letter's own ring is
  the edge of the floor, inside it a ring of sectional, at the centre the
  ember. There is no separate mark beside the word any more; where one is
  needed alone (app icon, favicon, REPL banner) it is that o on the indigo
  tile. The typeface, the palette and the tagline are unchanged.
  - The mark of 0.1.66 (three nested squircles) needed explaining and
    blurred at 16 px. This one is a letter of the name, and is the
    clearest of the candidates at 16 px.
- **Everywhere the logo appears is regenerated**: the kit in `brand/`; the
  README; the web pages' header mark, favicons and social-preview card;
  the REPL's start-up banner (inline image and half-block forms); the
  title pages of the three PDFs.
  - The wordmark sits centred in a band of the old width, so the README,
    the books and the title pages needed no layout change.
  - The banner now draws the tile too, so the cream ring has its ground
    on a light terminal as on a dark one. Its width is unchanged (16
    columns).
- **The tagline is paths, not live text.** The lockup SVGs no longer
  depend on a font being installed to look right.

## 0.1.67 — scripts that show their work, and finding things

### Added
- **`run("file.cz")`: run a script from inside a session.** It behaves
  exactly as `cozy file.cz` does from the shell: every statement that does
  not end in `;` shows its value. Until now the same file printed its
  values from the shell and nothing from the prompt, because the only way
  to run it there was `load`, which is quiet.
  - `run("file.cz", "quiet")` and `cozy --quiet file.cz` (or `-q`) silence
    the echo; only `print` writes. A script run from inside a quiet file
    is quiet too.
  - `run` takes the path as written. `run("optim")` says that is a package
    and to `load` it.
  - A run script's names are plain workspace names; `who` does not group
    them under the file, as it does for `load`.
  - `load` is unchanged: quiet, searched for by name. It is the verb for
    packages and libraries of definitions; `run` is the verb for scripts.
- **`sumsq(A)`, `sumsq(A, dim)`**: the sum of squares. For a residual
  vector it is u'u as a true scalar, so `sumsq(u) / (n - k)` needs no cast.
  A complex entry counts |z|².
- **`demean(v)`, `demean(A, dim)`**: the data minus its mean. A matrix must
  say which means (`demean(A, 1)` for columns, `demean(A, 2)` for rows);
  `demean(A)` on a matrix is an error that says so, not the grand mean.
- **`"omit"` works together with a dimension**, and on more functions.
  - New: `mean(X, 1, "omit")`, `sum(X, 2, "omit")`, `median(X, 1, "omit")`,
    `var(X, 0, 1, "omit")`, `std(X, 0, 1, "omit")`, `min(X, [], 1, "omit")`,
    `max(X, [], 1, "omit")`. These were errors.
  - New: `var(x, "omit")`. `std` had it; `var` did not.
  - `sumsq` and `demean` take `"omit"` too. `demean` leaves the missing
    values missing.
  - `"omit"` is always the last argument. A column or row with nothing
    left gives `nan` (its `sum` is 0).
- **`lookfor("words")`**, and `lookfor words` at the prompt: find a function
  by what it does. It searches
  - the names and descriptions of every builtin;
  - every documented package function, loaded or not, and says which
    package to `load`;
  - the text of the manual, the book and the packages guide, section by
    section.
  All the words must appear; case does not matter.

### Changed
- **Help for the reductions says what they accept.** `sum`, `mean`, `var`,
  `std`, `median`, `min`, `max` and `prod` now list every form, say which
  way dimension 1 and 2 go, and show a matrix example along each
  dimension and with `"omit"`. `mean`, `sum` and `std` accepted `"omit"`
  before but their help did not mention it.
- `help` on a name that is not defined ends "lookfor("name") searches
  descriptions". One golden changed for this (`tests/96_help_bare.test`).
- `cozy --help` and the man page describe the echo rule and `--quiet`.

### Tests
- 88 golden cases (`tests/99_reduce_run_lookfor.test`).
- `tests/run_script.sh`, in `make test`: 46 checks on what the one-line
  goldens cannot hold — echo from the shell and from `run`, the quiet
  forms, nesting, error recovery, `who`, and the `lookfor` listings.
  Five deliberate breaks of the code each turn it red.
- `tools/gen_lookfor_index.py --check`, in `make test`: the package index
  `lookfor` searches is generated from the packages' docstrings.

### Why
- The owner ran an outside script by hand and listed what got in the way:
  no `demean` or `sumsq`; no way to search by keyword; `help(mean)` silent
  about `"omit"` and dimensions; and one file printing differently from
  the shell and the prompt. Ruling on the last: files echo by default
  everywhere, the semicolon is how a script suppresses a line, and quiet
  is on request (design docket entry 36).

## 0.1.66 — the pit from above: a new mark

### Changed
- **The logo mark is redrawn** (owner's idea): three nested squircles
  around the ember, the conversation pit seen from above, open on one side
  where you walk in. The opening also makes it a C. The palette, the
  wordmark and the tagline are unchanged.
  - The old mark, three nested arcs under the ember, read as a Wi-Fi
    symbol upside down, left half its tile empty and blurred at 16 px.
- **Everywhere the mark appears is regenerated**: the kit in `brand/`; the
  README lockups; the web pages' header mark, favicons and social-preview
  card; the REPL's start-up banner (inline image and half-block forms); the
  title pages of the three PDFs.
  - In the banner the mark is now 16 columns wide (it was 25), so the
    wordmark sits 9 columns further left. It still appears from 72 columns.
- **`tools/gen_logo.py` now refreshes every copy under `docs/`** when run
  with no argument: the three PNG copies, the social-preview card (it had
  no generator), and the favicon and header mark inlined in `index.html`,
  `nowcast.html` and `dsge.html`. One command updates the mark everywhere
  but the banner and the PDFs, which keep their own generators.
- `BANNER_MARK_COLS` is generated into `banner_mark.inc` with the mark,
  instead of being restated in `repl.c`.

### Fixed
- **The pages' inline SVG favicon never loaded.** Its `data:` URI held raw
  double quotes inside a double-quoted `href`, which ends the attribute at
  the first one, so browsers fell back to `favicon-32.png`. The generator
  now writes the URI with single quotes and `%23` for `#`.

## 0.1.65 — the explicit crossings: `scalar` and `tile`

### Added
- **`scalar(x)`: the element of a 1x1 array, as a true scalar.** A matrix
  product is always a matrix, so `u' * u` is `[14]`, and a 1x1 array does
  not broadcast: `(u' * u) * eye(2)` is a shape error. `scalar(u' * u) *
  eye(2)` is the way to say it.
  - A scalar passes through. Any other shape, a record, a function or a
    sparse matrix is refused.
  - It also serves where a real scalar is required: `if scalar(u' * u) > 3`.
  - The product stays a matrix on purpose. With one regressor `X' * X` is
    1x1, and `inv`, `diag` and `chol` go on accepting it.
- **`tile(v, A)`: `v` stretched to `A`'s shape.** Only scalars broadcast by
  themselves; this is the explicit form for a row or a column.
  - `X - tile(mean(X, 1), X)` demeans the columns; `X .* tile(w, X)`
    weights the rows. In a pipe: `mean(X, 1) |> tile(@, X)`.
  - `v` may be a scalar, a 1x1 array, a row as wide as `A`, a column as
    tall, or already `A`'s shape. `A` may be sparse; `v` may not.
  - A vector lying the wrong way is told that its transpose fits. A count
    as the second argument is told that that is `repmat`.
  - It is `repmat` with the counts read off `A` and the fit checked.
    Strings, complex numbers and duals travel as they do there.
- **The shape errors name the way out.**
  - A mismatch with a 1x1 side, in `*`, `\`, `/` and the elementwise
    operators, ends "a 1x1 array is not a scalar: wrap it in scalar()".
  - An elementwise mismatch where a row or a column would fit ends "only
    scalars broadcast: stretch the row or column with tile(v, A)".
  - Other mismatches read as before.
- 58 golden cases (`tests/98_scalar_tile.test`); a manual section with
  executed transcripts; design docket entry 35.

### Changed
- `repmat`'s one-line description says "A repeated in an m-by-n grid of
  copies" (it said "tile A into …", which now names another function).

### Why
- An outside translator (the Economic Modeling Studio) wrote Cozy from the
  manuals alone and logged the two places where the textbook formula did
  not carry over: `u' * u` and a column against a matrix. Neither rule
  changes. Each now has an explicit crossing, and the errors point to it.
- Returning a scalar from a 1x1 product was considered and rejected:
  one-regressor code would break (`inv(4)` is an error).

## 0.1.64 — a quiet sanitizer build

### Fixed
- **The sanitizer build printed a warning in `eval.c`** (`bi_ksmooth`:
  "'%d' directive output may be truncated", `-Wformat-truncation`). The
  buffers for the record keys `P1` … `P400` were 8 bytes, which is enough
  (the longest key is 5), but at `-O1` GCC cannot see that the index is
  small. They are 16 bytes now. Nothing changes at run time. The warning
  had been there since 0.1.59 and only in `make test-asan`: the main build
  compiles at `-O2`, where GCC does see the bound, so `-Werror` never met
  it.

## 0.1.63 — the repository is the release

### Changed
- **`deploy.sh` no longer takes a tarball.** Usage is `./deploy.sh
  [--no-test]`, run in a checkout of main. It reads the version from
  `version.h`, builds from clean with the best backends the machine has
  (the autodetection is unchanged), runs `make test` on that configuration
  and `make test-asan`, and tags `vX.Y.Z`.
  - It changes nothing in the tree: no untar, no `rsync --delete`, no
    commit, and no re-exec from a temp copy (it can no longer overwrite
    itself).
  - It refuses, before building, unless the checkout is on main, clean
    (untracked files count), has everything `origin/main` has, has a
    CHANGELOG entry at the top for the version, and the tag is free —
    locally and on the remote.
  - After the suite it refuses if the build or the suite changed the tree:
    what passed would not be the commit.
  - `main` is pushed only as a fast-forward. The `merge -s ours` fallback
    is gone: on a rejected push it stops and asks for `git pull --ff-only`.
    A tag whose push is rejected is removed locally.
  - Handed a `.tar.gz`, it says tarballs are no longer deployed.
- **Why**: since 0.1.23 work has reached main as pull requests, so a
  tarball is no longer the complete intended state. The old script would
  have replaced main with any snapshot it was given and merged the
  replacement as "ours" (LESSONS, "The snapshot that outlived its law").

### Added
- **`tests/run_deploy.sh`, in `make test`**: the real script runs against a
  scratch repository and a scratch remote. Fifteen refusals, each checked
  to leave the remote as it was (including a remote that moves while the
  suite runs, which must not be overwritten), and three releases, each
  checked to put an annotated tag on exactly HEAD. Removing any one guard
  from the script turns the test red.
- README: a "Releasing" section.

### Documentation
- PLAYBOOK: the release rite ends "pull request → merge → `./deploy.sh`";
  new entry "The repository is the release". Three entries are marked
  superseded, with the reason, and kept: "two-workstation deploys diverge",
  "Delivery names carry the version", "deploy.sh improvements apply one
  release late".
- CHARTER: a baton for the change of convention; the tarball restore line
  is marked superseded.
- LESSONS: "The snapshot that outlived its law".

### Recorded here
- Three changes were merged after 0.1.62 without a version of their own and
  ship under this number: the logo kit (`brand/`, `tools/gen_logo.py`) and
  its use in the README, the books' front pages and the web pages; the mark
  in the REPL banner, as an inline image where the terminal draws one
  (iTerm2 and kitty protocols, xterm.js in the browser) and in half-blocks
  elsewhere, with `COZY_BANNER_IMAGE=iterm|kitty|none` to override; title
  pages for the three PDFs.
- Versions 0.1.23 to 0.1.62 have no tags: they were merged, not deployed.

## 0.1.62 — the tutor

### Added
- **`tutor`: learn Cozy at its own prompt**, in the manner of vimtutor.
  - Sixteen lessons, 91 steps:
    - arithmetic and `ans`, names (and why a typo is an error);
    - arrays and masks, matrices and the dot operators, linear algebra with
      `\`;
    - functions, defaults, sections and closures;
    - pipes (`|>`, `@`, `~>`, `|>>`, fan-out);
    - blackboard notation (`sum[k = 1:n]`, `where`, chained comparisons);
    - control flow as expressions, records and packages, missing data;
    - complex numbers, and duals for exact derivatives;
    - reproducible randomness; text, dates and tables; the solvers;
    - finding your way, and why the language is built as it is.
  - You type at the ordinary prompt, with the real line editor and error
    messages. The tutor checks each entry's text, value and error, says ✓
    or what is wrong, and moves on.
  - While it runs: `hint` (twice: the answer), `skip`, `back`, `again`,
    `lessons`, and Enter turns a page. `tutor off` leaves; `tutor` resumes
    from `~/.cozy_tutor`; `tutor N` opens lesson N; `tutor restart` starts
    over.
  - It works in the browser playground too.
- **How it is built**: the lessons and their checks are Cozy
  (`packages/tutor.cz`). The REPL starts them and hands each entry to the
  lesson (`tutor_after`, with the entry's text, value and error). It maps
  the tutor's words to `tutor_cmd` only while the tutor runs (otherwise they
  are ordinary names) and keeps the place.
- **`tests/run_tutor.py` plays the whole tutor** through the REPL with every
  step's answer: all 73 checks must pass, the only errors must be the two
  the lessons teach, and the place must be saved. It also checks every
  command. A change to the language that breaks a lesson breaks the build.

### Changed
- The startup banner now begins "new here? type tutor".
- `tutor` typed in a script says it is a REPL command, like `manual`.

## 0.1.61 — data from FRED

### Added
- **`fred.cz`: FRED series into nowcasting panels.**
  - `fred.series(id)` fetches a series by its FRED id from the public CSV
    download (no API key; curl or wget). It keeps the file in a cache
    directory (`opts.dir`, default `fred`), reads it from there afterwards
    without the network, and fetches again on `opts.refresh`. Each series'
    frequency comes from its own dates.
  - `fred.panel(ids, opts)` puts series of any frequencies on one weekly or
    monthly calendar. Daily series are averaged; monthly and quarterly values
    sit in the last week or month of their period, where `nowcast.cz` looks.
    It takes `start` and `skip` (`fred.pandemic` turns March–September 2020
    into missing values).
  - Ids are checked before they reach the shell.
- **`fred.us`, a starter set of public-domain US series**: real GDP,
  industrial production, payrolls, retail sales, unemployment, housing
  starts, initial and continuing claims, and the 10y–2y spread. It comes
  with transformations, aggregations and the model that does best on it,
  measured on real data from 2010 to 2026 without the pandemic: monthly
  with two factors, whose quarterly path follows published GDP at a
  correlation of 0.88 (a weekly model, or one factor, about 0.3).
- **The nowcast page gets FRED series.** A FRED box (the starter set
  prefilled) asks FRED directly; browsers refuse, since FRED does not allow
  other sites to read it, so the page hands over one-click download links
  and reads the files dropped back in. A file is recognized as FRED's by
  its format and name (`GDPC1.csv`), and known ids get their usual
  transformation. Loading the starter set applies its settings.
- **Two new model settings on the page**: the sample's start, and
  "treat March–September 2020 as missing".
- **Tests run offline**: a snapshot of the starter set in `tests/data/fred`
  (since 2015, 104 KB) serves 13 golden cases, the package guide's
  transcript, and the browser test. In the browser test it stands in for
  FRED, both readable and refused, and the starter set's exported script
  must reproduce the page.

## 0.1.60 — honest bands: parameter uncertainty and the published figure's noise

### Added
- **`nowcast.bootstrap(f, opts)`: parameter uncertainty** by the parametric
  bootstrap (Pfeffermann and Tiller). For each of B draws (default 100):
  simulate data from the fitted model with the real data's gaps,
  re-estimate by EM from the fit's parameters (ten steps, a fixed number:
  a tolerance would let a draw stop a step apart on another BLAS, and the
  bands differ in the third digit), and re-smooth the real data with the
  draw. `nowcast` and `path` then fold the draws' spread into `sd`
  (`sdfilter` and `sdparam` are the parts; their variances add, Hamilton's
  1986 form, so the band never narrows). Draw b uses `rng(seed + b)`, so
  draws can be added in pieces and repeat exactly; a draw whose EM failed is
  dropped and counted. Starting each draw at the fit's parameters is enough:
  on the weekly example the parameters' sd is 0.0195 after 3, 5, 10 or 20
  steps and 0.0199 run to a tolerance of 1e-8 (a hundred times the work).
- **`sdnoise` and `sdpred`.** The band for a figure that will be published
  must include the series' own noise, not only the common component:
  `sdpred` = sqrt(sd^2 + sdnoise^2), from `nowcast` and, at the series' own
  frequency, `path`. On the weekly example GDP's nowcast has a common
  component known to 0.04, parameters adding 0.02, and its own noise 0.20.
  The truth is 0.6 predictive standard errors away, against 2.8 of the old
  ones. In-sample, errors standardized by `sdpred` have a spread of about
  one (0.88 on the test panel, against 5.5 by `sd`), and the suite checks it.
- **The page's bands are for the published figure.** The cards and the fan
  chart use `sdpred` and break it into its parts. The tracker (no published
  weekly or monthly GDP) shows the common component's band. A new setting,
  "Parameter uncertainty", sets the bootstrap draws (default 50; about 3
  seconds on the weekly example in the browser, in pieces with progress).
  The exported script runs the same bootstrap and reproduces the page's
  bands; the browser test checks it.

### Changed
- `fit`'s EM loop is now `nc_em`, shared with the bootstrap.
- **The factors' sign is fixed**: the principal-components start turns each
  factor so its largest weight is positive. An eigenvector's sign is
  arbitrary and LAPACKs differ, so OpenBLAS builds estimated the mirror
  image of the reference build's factor. Nowcasts were the same, but the
  bootstrap, which simulates from the loadings, drew different data and
  the bands differed by 6%. CI's cross-build page test caught it: the
  OpenBLAS build's script against the browser's engine.

## 0.1.59 — nowcasting with weekly and daily data, GDP week by week, and a convergence report

### Added
- **Weekly nowcasting models.** `nowcast.cz` takes a panel at a weekly
  base (one column per week, dated by its last day) as well as a monthly
  one. Monthly and quarterly series sit in their period's last week and
  load on exactly its weeks: four or five to a month, thirteen or fourteen
  to a quarter, each pattern a measurement row sharing the series' loading
  and variance, so the M-step pools them and stays exact. The aggregation is
  per series: `"mm"` (growth of the period's average level, from a growth per
  base period; Mariano and Murasawa's weights, built for any calendar) or
  `"mean"`. A series' mean is per base period, so periods of different
  lengths get the right intercept. `nowcast.panel` reads the base frequency
  from the dates and each series' frequency from where its values sit;
  `nowcast.data` takes `freq`, `freqs` and `dates`; `nowcast.transform`
  takes the panel, so a monthly series in a weekly panel changes on its
  previous month. Monthly panels give the same results as before.
- **`nowcast.path(f, name, freq)`: the target at any frequency** from the
  panel's own up, with standard errors: GDP week by week, month by month,
  quarter by quarter beside the published values. Brute-force checked in
  the suite: the monthly and quarterly paths are the growth of each
  period's average level rebuilt from the weekly path and the dates alone.
- **How the EM ended.** `fit` records `status` (`"converged"`, `"maxit"`,
  `"failed"`), `message`, `change` and `warnings`. It stops and keeps the
  last good parameters when the log-likelihood falls or stops being
  finite, or an M-step breaks the model (a non-finite parameter, a factor
  covariance that is not positive definite). It warns of factors that are
  not stationary and of a series fitted exactly. `nowcast.report(f)` prints
  it all.
- **The nowcast page, at any frequency.** Daily, weekly, monthly and
  quarterly files (each series' frequency from its own dates). A weekly or
  monthly model (daily data averaged to it). Lower-frequency series
  aggregated by their transformation (changes as changes, levels as
  averages). A tracker chart of the target at every finer frequency
  (weekly and monthly GDP, optionally annualized). A convergence report
  that says plainly when EM did not converge or failed, and why.
- **Three examples on the page**: the monthly one; a weekly tracker
  (daily market data, weekly claims, card spending and rail traffic, five
  monthly indicators, quarterly GDP, each ending where its release
  calendar puts it); and a missing-data panel (a late start, a suspended
  survey, a discontinued series, irregular releases, a second quarterly
  series starting late). They are generated from a known model by
  `tools/gen_nowcast_examples.py` (pure Python, checked by `make test`),
  which also writes them to `data/` for scripts, with the weekly example's
  true GDP growth. The browser test runs both new examples, and the
  weekly one's exported script reproduces the page's nowcast exactly.

### Changed
- **`ksmooth` accepts up to 400 measurement lags** (was 24), enough for a
  quarter of weeks by Mariano and Murasawa's weights (27) with room to
  spare; the `P1`, `P2`, … field names are generated.
- A lower-frequency observation whose period reaches back before the
  panel's first period is no longer used (the smoother treated the missing
  earlier states as zero). The default `nowcast(f, name)` of such a series
  is the whole period holding the panel's last base period, past the end of
  the data if need be.

## 0.1.58 — small matrix products on one thread too

### Fixed
- **`A * B` on small matrices had the same OpenBLAS wake cost as `inv`
  did** (0.1.57). OpenBLAS threads a product once m·n·k passes 64³, so a
  100×100 product woke the whole worker pool; measured on 4 cores, threads
  only pay from about 300×300, and one thread is as fast or faster below
  that. A product with fewer multiply-adds than a 160×160×160 one now runs
  on one thread, real and complex. The test is on work, not shape, so a
  long thin product (4000×5 by 5×4000) still gets the threads. With
  0.1.57's guard on every LAPACK kernel (solve and `\`, `inv`, `det`,
  `eig`, `svd`, `chol`, `schur`, `ordschur`), every OpenBLAS call Cozy makes
  is now covered; the Kalman kernels use their own loops and never called
  OpenBLAS.

## 0.1.57 — the cursor blinks to the open paren; small LAPACK calls on one thread

### Added
- **Blink-matching-paren, as readline had it.** Typing `)`, `]` or `}`
  puts the cursor on the matching opening bracket for half a second, then
  back. A key typed meanwhile ends the blink and is kept; fast typing and
  pastes never wait (if a key is already pending there is no blink). In
  the terminal and in the browser. Vendored isocline change, recorded in
  third_party/isocline/COZY.md; checked at a real pty by
  tests/run_lineedit.py.

### Fixed
- **Small dense linear algebra was slow with OpenBLAS** — `inv(rand(100))`
  took 5-50 ms at the REPL on a many-core laptop, about what
  `inv(rand(1000))` takes. OpenBLAS threads LU from 100x100 up, and each
  threaded call wakes its whole worker pool; from idle, on a CPU in deep
  power-saving states, that wake costs far more than the 0.3 ms of work.
  The OpenBLAS backend now runs LAPACK calls on matrices smaller than
  160x160 on one thread (restoring the thread count afterwards) and
  leaves larger ones and matrix multiplication to OpenBLAS's own
  threading. Measured on 4 cores: one thread is as fast or faster below
  160, threads win from 200. Accelerate builds are unchanged.

## 0.1.56 — help(dist): quotes optional everywhere

### Changed
- **`help(name)` is `help("name")`.** A name written bare inside
  `help(...)` is now looked up, not evaluated. Before, `help(dist)` failed
  with `undefined name 'dist'` (a package is a file, not a value), and
  `help(tic)` started the timer instead of describing it, so the quoted
  form was the only one that always worked (the 0.1.29 rule). Now
  `help(dist)`, `help(ts)`, `help(norm)`, `help(norm.cdf)`, `help(tic)` and
  `help(nosuch)` all answer, with or without quotes. Inside a function,
  `help(x)` on a local variable or parameter still describes its value.
- **A package that is not loaded yet says how to load it:**
  `help(dist)` before loading answers
  `'dist' is a package that is not loaded: load("dist"), then help(dist)`.
- **Asked by name, a variable's help shows its shape** (`a 2x3 Float
  array`) as the bare form always did, not just its type.

## 0.1.55 — no more `make clean` between configurations

### Fixed
- **`make install` then `make test` failed to link** with
  `undefined reference to nlopt_create`. Install builds with OpenBLAS and
  NLopt, plain `make` builds tier0, and both shared `build/obj/`: make saw
  an up-to-date `eval.o` (the NLopt one) and linked it without `-lnlopt`.
  Each BACKEND/OPTIM pair now builds in its own tree,
  `build/obj-BACKEND-OPTIM/`. A flags stamp in each tree recompiles it when
  `CC` or `CFLAGS` change, and a link stamp relinks `cozy`, `vmtest` and
  `libcozy.a` whenever the configuration differs from the last link.
  Switching back and forth costs a relink, not a rebuild, and `make install`
  no longer cleans (your everyday tier0 objects survive it). CI now builds
  openblas+nlopt, then tier0, then openblas+nlopt again without a clean and
  checks which one it linked.

## 0.1.54 — make install brings the books

### Fixed
- **`manual` works after `make install`.** The install copied packages,
  data and docs but not the books, so an installed `cozy` started outside
  the source tree answered `manual: MANUAL.md not found`, and the
  installed workbench's Docs pane came up empty. `make install` now puts
  MANUAL, BOOK, PACKAGES, CHANGELOG, LESSONS, DESIGN_NOTES and README in
  `share/cozy`, where both already looked. CI's install smoke runs
  `manual book` from /tmp to keep it that way.

## 0.1.53 — macOS by CI only

The project no longer has Apple hardware. The macos CI job (the full
suite with Accelerate and NLopt, then tier0, on every pull request) is
now the only macOS verification, and the docs say so.

### Changed
- **The browser tests are required in CI.** The Linux job installs
  Playwright and Chromium and sets `COZY_REQUIRE_BROWSER=1`, which turns
  the browser tests' polite "playwright not installed, skipping" into a
  failure. Both playground engines, the browser/terminal parity screen and
  the nowcast page now gate every pull request, not just local runs.
- **KNOWN_LIMITATIONS: the Apple Silicon workbench BLAS gap** is marked
  UNVERIFIED and presumed fixed. It was measured (0.0.46-48) on the old
  daemon-shaped workbench, which 0.1.52 replaced with the ordinary REPL
  on a pty; with no Mac and runners too noisy for a 12-19 ms difference,
  it cannot be re-measured. The owner-side experiments are gone.
- **PLAYBOOK, CHARTER:** "the owner's Mac deploy is the acceptance run"
  and the open MacBook formality become the macos CI job.

## 0.1.52 — one page, two engines, the same screen (terminal stage 3)

The last stage of design entry 34: the native workbench runs the native
REPL in the same xterm.js page as the browser, and a test holds the two
engines to the same screen for the same keys.

### Changed
- **`cozy --workbench` is the native REPL in your browser.** The server
  forks `repl_run()` — what `./cozy` runs — onto a pseudo-terminal and
  relays it to docs/index.html: keys in, bytes out (long-polled HTTP), the
  page's size as the pty's, Ctrl-C as a real SIGINT, your real files and
  `~/.cozy_history`. The page finds it at `/native-ping`; on GitHub Pages,
  or with `?engine=wasm`, the WebAssembly engine answers instead. The
  line-mode workbench page (docs/workbench.html) and its in-process
  `/eval` are retired, with tools/gen_page_pkgs.py and tests/run_page.js.
- **The workbench is locked to its page.** Every request that reaches the
  REPL or the disk carries a per-session token that only a page served by
  the workbench can read, and the Host must be localhost — before, any web
  page could POST to `/eval` on a running workbench.
- **One notice for both engines.** Before each prompt the REPL writes the
  workspace listing as a private escape sequence (OSC 5379); the page's
  terminal catches it, whichever engine wrote it.
- **The built-in pager natively** when `COZY_PAGER=builtin` (the workbench
  sets it), so `manual` looks the same on both engines; `manual` also
  finds the books beside the binary from any directory.

### Added
- **The parity test** (tests/run_playground_page.js): its 21 checks run on
  both engines, and then the same keys — editing, completion, history,
  multi-line entries, Ctrl-C at the prompt and in a loop, input, pause,
  errors, help, the demo and its pauses, the manual's pager, packeur, who —
  go into a fresh session of each, and the two screens must match from the
  first prompt on (238 lines today, character for character).

## 0.1.51 — the browser runs the terminal's REPL (terminal stage 2)

The playground is now the native REPL itself — `repl.c` and the isocline
line editor, compiled to WebAssembly and run in a Web Worker — drawn by
xterm.js (design entry 34). The page's own JavaScript REPL is gone, and
with it the differences: what the terminal does, the browser does.

### Changed
- **docs/index.html is a terminal.** Line editing, Tab completion of
  names and paths, history with up/down and Ctrl-R (kept across visits),
  multi-line entries with the `...>` prompt, Ctrl-C at the prompt and to
  stop a running loop, Ctrl-D to end the session (a key starts another),
  `manual` with a pager, `pretty`, `format`, `more` — the same code as
  natively. `input()`, `pause()`, the demo and `packeur` read the same
  keyboard as everything else; no modal dialogs, no special cases.
- **The side panes never evaluate.** Plots, Workspace and the Packages
  ticks follow a notice the REPL sends before each prompt; ticking a
  package, the Run button and the chips type at the prompt, visibly.
- **On touch screens** a line field and Tab, arrow and Ctrl-C buttons type
  into the same terminal.
- **`input()` and `pause()` at a terminal use the line editor** (natively
  too), and Ctrl-C there interrupts, as SIGINT did; a prompt containing
  `[` or `\` is now shown as written (isocline read it as markup — the
  demo's "[ Enter for the next problem ]" vanished).
- The native workbench (`cozy --workbench`) serves the line-mode page,
  kept as docs/workbench.html.

### Added
- WebAssembly: `cozy_repl()` and the terminal glue in wasm_api.c (keys
  from the page with Asyncify, the page's size, a notice before each
  prompt); the browser's Ctrl-C, polled by the VM at loop back-edges and
  calls about every 40 ms; isocline's keyboard and size for the browser
  (`__EMSCRIPTEN__`, marked COZY); a built-in pager where there is no
  `less`. xterm.js 5.5.0 vendored in docs/vendor/xterm (MIT).
- **tests/run_playground_page.js** types at the browser terminal key by
  key and reads xterm's screen: editing, completion, history (and across a
  reload), Ctrl-C at the prompt and in a loop, input, pause, the demo with
  its pauses, the manual's pager, packeur, every pane, Ctrl-D — the
  browser's counterpart of tests/run_lineedit.py.

## 0.1.50 — one line editor everywhere (terminal stage 1)

The first of three stages that make the browser REPL behave exactly like
the terminal one (design entry 34). This stage replaces GNU readline with
an editor compiled into Cozy, so that stage 2 can run the same editor, and
the same REPL, in the browser.

### Changed
- **Line editing is isocline** (third_party/isocline, MIT, vendored with
  a few small marked changes), not GNU readline: no library to install or
  detect, no macOS libedit differences. At the prompt: Emacs keys
  (Ctrl-A/E, Ctrl-K/U/W, Alt-B/F, arrows), history with up/down and
  Ctrl-R search, persisted to `~/.cozy_history` (a multi-line entry is one
  item), Tab completion of names — keywords, builtins, your own — and of
  file names inside a string, highlighted matching brackets, Ctrl-C to
  abandon an entry or stop a computation, Ctrl-D to leave. `input()` at
  the terminal is edited the same way. Not carried over: `~/.inputrc` and
  vi mode. In Ctrl-R search, Enter takes the entry found into the line; a
  second Enter runs it. What you type while a computation runs is kept for
  the next prompt, as with readline, and so is what you type before the
  first prompt appears (isocline's own terminal handling discarded both —
  on macOS it waited at startup for the terminal's color table and ate the
  keys typed meanwhile; changed here).
- The demo's bare-Enter step no longer lands in the history as `next`.
- `make READLINE=0` is gone (nothing to turn off).

### Added
- **tests/run_lineedit.py**: the REPL in a pseudo-terminal, typed at as a
  person would — editing keys, history within and across sessions, Ctrl-R,
  completion of names and paths, multi-line entries, Ctrl-C at the prompt
  and during a computation, typing ahead, input(), the demo's stepping,
  Ctrl-D — run by
  `make test`. It replaces the completion smoke test, whose failures
  `make test` used to ignore.

## 0.1.49 — the demo in the browser

### Fixed
- **demo() in the playground kept asking for the section number.** Three
  faults behind one symptom:
  - The page called the engine plainly, so at the first `pause()` the
    call returned early (Asyncify suspends) and the page took the command
    as finished. It then ran its workspace refresh into the waiting demo,
    which tore down the demo's output: the rest of the section went to the
    browser's console, the remaining pauses stopped waiting, and the menu
    loop went straight back to its prompt. The page now calls with
    `ccall(..., {async: true})`, so a command ends when it ends; commands
    queue one at a time; and the engine refuses a second command while one
    is suspended instead of breaking it.
  - `input()` was a modal `window.prompt`, raised before the menu above
    it reached the screen, so the question came with no menu to answer
    from. It is now asked in the terminal: what was printed and the prompt
    appear first, you type the answer at the terminal's own prompt, and it
    is echoed in place. (Pages without the terminal keep `window.prompt`;
    the nowcast page's worker never asks.)
  - The stepping tour (`demo5`, then Enter for the next problem) never
    advanced on a bare Enter: the page looked for the "Enter for the next
    problem" marker only in its own messages, not in results.
- **`demo5` typed at demo()'s section prompt** — as its menu suggests — now
  plays section 5, instead of being "unrecognized" and asking again.

### Added
- **tests/run_playground_page.js**: the playground in Chromium (Playwright;
  skipped without it) — demo()'s menu, sections and prompt in the terminal,
  pauses stepped with Enter, the stepping tour, input() and pause() in the
  terminal, and nothing lost to the console.

## 0.1.48 — the nowcasting page meets a browser cache

### Fixed
- **"Cannot read properties of undefined (reading 'apply')" on Estimate.**
  A browser (or the CDN in front of GitHub Pages) that still held the
  0.1.46 cozy.js paired it with the 0.1.47 page: the old engine starts and
  loads the nowcast package, but lacks cozy_set_matrix, and the first call
  to it failed. The page's worker now loads `cozy.js?v=<hash of the
  bundle>`, a URL no cache has seen; tools/gen_dsge_page.py stamps the hash
  whenever the bundle is rebuilt and `make test` refuses a stale stamp. An
  engine that is still too old is named as such, with the reload to fix
  it, instead of failing on first use. Reproduced and checked in Chromium
  with the 0.1.46 bundle served under the 0.1.47 page.

## 0.1.47 — the nowcasting page

Phase 3: `docs/nowcast.html`, a nowcasting app for economists on the
`nowcast` package, running Cozy in the browser (design entry 33).

### Added
- **docs/nowcast.html.** Drop in CSV, TSV or Excel files — monthly and
  quarterly series in one file or several, dates as 2024-03-31, 2024-03,
  2024M03, 2024Q1, Q1 2024, Mar 2024 or 31.03.2024; a quarterly series is
  recognised and moved to its quarter's third month, several values in a
  month are averaged. A table of the series with a suggested
  transformation for each (editable), then a model in three choices
  (target, factors, how quarterly series aggregate). Out come the
  backcast, nowcast and forecast with 90% bands, a fan chart, the factor,
  the ragged edge of the data, and the EM path with live progress; then
  the news decomposition against an earlier vintage — an uploaded file, or
  the same data with the latest months held back — as a waterfall and a
  table; then the Cozy script, the cleaned data and the results to
  download. The script run by the native interpreter gives the page's
  numbers exactly. Everything stays in the browser.
- **docs/nowcast-standalone.html**, the page as one file (offline, mailable),
  generated by tools/gen_dsge_page.py, which now makes both standalone pages.
- **`nowcast.transform(Y, codes, quarterly)`**: level, diff, pct, logdiff,
  yoy — a quarterly series' previous period is three months back.
- **`nowcast.fit` option `last`**: EM in pieces (the page's progress bar)
  stops and ends exactly where one run would.
- **WebAssembly API**: `cozy_set_matrix(name, data, rows, cols)`,
  `cozy_get_matrix(name)` and `cozy_get_dims()` — numbers in and out
  without formatting or parsing text; the bundle also runs in a Web
  Worker (`-sENVIRONMENT=web,worker`; the pause latch uses globalThis).
- **tests/run_nowcast_page.js**: the page in Chromium (Playwright; skipped
  without it), served and standalone — the engine in its worker, two files
  through the file input, dates in five styles, estimation, news that adds
  up, and the exported script reproducing the page's nowcast natively.
  Measured there at scale: 200 series x 30 years imported in 0.2 s,
  estimated with 3 factors in 1 s, news in 1.5 s, the page live meanwhile.
- Links to the page from the playground, the DSGE page and the README.

## 0.1.46 — nowcasting

Phase 2 of the nowcasting app: the `nowcast` package, a mixed-frequency
dynamic factor model on the `ksmooth` kernel, with the two kernel outputs
it needed (design entry 32).

### Added
- **packages/nowcast.cz** — `nowcast.panel` (a monthly table with a date
  column; quarterly series detected), `nowcast.data` (the same from a
  matrix), `nowcast.fit` (principal-components start, then EM: Banbura and
  Modugno's, for iid idiosyncratic errors; the log-likelihood never
  falls), `nowcast.model` (no estimation: known parameters, or the start),
  `nowcast.nowcast` (value and standard error of any series in any month),
  `nowcast.update` (new data, same parameters), `nowcast.extend` (months to
  forecast into) and `nowcast.news` (Banbura and Modugno's decomposition,
  exact: revisions first, then each series' new releases against what the
  revised data expected, adding up to the change). Quarterly series load
  on the monthly factors through Mariano-Murasawa (`agg = "mm"`, the
  default) or averaging (`"mean"`) weights — measurement lags of the
  smoother, so the state is the factors alone.
- **`ksmooth` options `stats` and `fit`.** `stats = true` returns the EM
  sufficient statistics (`S00`, `S10`, `S11`; per series `Syy`, `Sys`,
  `Sss`, `nT` over the periods it entered); `fit = true` the fitted signal
  `yhat` for every series and period, and `ysd` with the covariances. Both
  computed in C, so an EM step over 200 series is one smoothing run plus a
  millisecond-scale M-step: 23 ms per iteration native and 33 ms in
  WebAssembly, for 200 series x 360 months, 3 factors, ten of the series
  quarterly.
- **tests/ref_nowcast.py**: the source application's data and nowcasts
  (reproduced to 1e-7), an independent dense EM (agrees to 1e-15) and
  Banbura and Modugno's news formula from the joint Gaussian (1e-15);
  tests/87_nowcast.test; tests/data/app2_nowcast.csv.
- PACKAGES.md section 15.

## 0.1.45 — the Kalman smoother, as one banded system

`ksmooth(Y, model[, opts])` smooths a linear Gaussian state-space model by
solving `J X = h` for the whole state path at once — the simultaneous form
of the Kalman/RTS smoother, from github.com/micomrkaic/Kalman-Smoother. It
is the numerical core of a nowcasting app to come; this release is the
kernel (design entry 31).

### Added
- **`ksmooth`.** The model is a record `{F, Q, H, R[, a0, P0, c, d]}`; `Y`
  is series x periods with `NaN` for what is missing. The result has the
  smoothed path `x` (column 1 is `x_0`), `sd`, the covariance blocks `P`,
  the cross blocks `P1`, `P2`, ..., the marginal `loglik`, `logdetJ`,
  `nobs` and the bandwidth `lags`. Options: `cov = false`, and precision
  weights `wy` (per period, or per series and period on a diagonal `R`)
  and `wx` (per period).
- **Measurement lags instead of companion states.** `H = [H0, H1, ...,
  Hp]` loads `y_t` on `x_t .. x_{t-p}`: a quarterly series that averages a
  monthly factor is `[1/3, 1/3, 1/3]` on it. The lags widen the band of
  `J`, not the state, and `Q` keeps no zero variances — a `Q` that is not
  positive definite is an error that says where the lag belongs.
- **kalman.c**, the kernel, pure C without the interpreter: banded block
  Cholesky, triangular solves, and the Takahashi recurrence for the blocks
  of `J^{-1}` inside the band. Series are folded into state-sized blocks
  once per missing-data pattern, so the cost is in states, not series:
  200 series x 360 months with 30% gaps, 4 factors and 2 lags, full
  covariances, in 10 ms native and 19 ms in WebAssembly.
- **tests/ref_ksmooth.py**, an independent dense reference (numpy; not run
  by `make test`): 200 random models agree to 8e-12, the log-likelihood
  taken from the Gaussian marginal of `y` directly; also checked against
  the original Python package.
- Manual: "State space: the Kalman smoother", with a nowcast whose standard
  error uses the cross blocks.

### Known limitations
- `Q` must be positive definite, the matrices are constant in time, and
  dual numbers do not flow through the kernel (KNOWN_LIMITATIONS.md).

## 0.1.44 — the body of a reduction, inline

The item 0.1.43 left: `r[k = a:b] body` made a function of the body each
time the line ran, and called it for every element. Where the body cannot
tell the difference, there is now no function at all.

Milliseconds, best of seven over several runs, built-in backend:

| | 0.1.43 | 0.1.44 |
|---|---|---|
| `sum[k = 1:3] k * r`, 100,000 times in a loop | 34.4 | 23.6 |
| `prod[k = 1:5] (1 + r / k)`, 100,000 times | 63.9 | 52.1 |
| `sum[k = 1:100] k * r`, 10,000 times | 40.7 | 38.6 |
| `sum[k = 1:1000000] k * k` | 41.0 | 41.1 |
| `sum[k = 1:1000000] 1 / k ^ 2` | 65.1 | 65.6 |

A third off a short reduction in a loop, which is where the function
was most of the cost. Nothing for a long one: per element the loop costs
what the call did (the instruction count halved; the time is in getting
forty-byte values in and out of memory, as before).

### Changed
- **The body runs as a loop in the frame that wrote it.** For
  `r[k = src] body` -- and `(src ~> fn k -> body) |> r` written out --
  the compiler emits `RED_BEGIN`, the body, `RED_STEP` (take the value,
  fetch the next `k`, jump back) and `RED_END`. `k` is a local of the
  enclosing frame, and what the body reads from outside it reads
  directly. No closure is made, nothing is captured, no frame is pushed
  per element. The results go to the same collector `map` uses, so the
  kind of the answer, the errors for results that will not go in an
  array, and the reducer's call are what they were.
- **A function is still made whenever being one could be told apart.**
  As a function the body returns from itself, has no `@` of an outer
  pipe, and sees the enclosing function's locals as they were when the
  reduction began, assigning only to its own copies. So a body that
  contains `return`, a free `@`, or an assignment to a local or captured
  variable of an enclosing function is compiled exactly as before; so is
  a reduction whose reducer or range expression assigns or declares
  something. Assigning a global, or a variable the body declares itself,
  is no obstacle. `break` and `continue` in a body still may not reach a
  loop outside it, and `end` still does not mean an index outside it.

### What shows
- **A backtrace no longer lists the body as a function.** An error in
  the body of `sum[k = 1:n] ...` inside `f` used to print
  `in <fn> (line 1)` above `in f (line 1)`; the anonymous line is gone,
  since there is no such function. (Where the body is still compiled as
  one, it is still listed.)
- **Recursion through a reduction is as deep as plain recursion.**
  `let f = fn n -> if n == 0 then 0 else sum[k = 1:1] f(n - 1) end`
  used to take a run of the VM, on the C stack, for every level. It now
  takes a frame, like any call.

### Fixed
- **Deep recursion through `map` or a reduction was a segmentation
  fault.** The limit on nested runs of the VM was a count, 1800, chosen
  to stay inside the C stack; at some five kilobytes a level it did not.
  0.1.41 and 0.1.42 crashed from about 1,790 levels, 0.1.43 from about
  1,500 (it kept 2 KB of numbers in each level; that is undone). In the
  browser the JavaScript engine's stack gave out between 300 and 400
  levels and ended the session with a RangeError. Both are now the error
  "maximum call depth exceeded": natively the C stack is measured and
  the limit is three quarters of what the process was given (about
  1,100 levels with the usual eight megabytes; `COZY_STACK_BUDGET` sets
  it for an embedding on a small thread stack); in WebAssembly the count
  is 200. Found while checking what inlining did to recursion depth.

### Verified
- tests/85_inline.test: 57 cases. 51 were generated from the 0.1.43
  binary: bodies that read, assign and shadow what is around them, at
  top level and inside functions; every reason a body stays a function,
  each with an answer that would be different inline; `break`,
  `continue`, `end` and `@` in a body; errors in the range, the body and
  the reducer; five reductions nested. Six are the recursion depths
  above.
- 6,000 random programs written at that boundary (about three
  reductions in five compile inline, two as functions), and the 8,000
  random reductions and maps of the last two releases, printed at 17
  digits by 0.1.43 and 0.1.44: identical once the anonymous backtrace
  line is set aside. 7,500 of them under the sanitizers: clean.
- The golden suite (2049 inputs) under both backends, the sanitizers
  and WebAssembly, built with GCC 13, GCC 14 and clang; the stress
  workout.

### Not done
- A long reduction is no faster. What it costs now is the VM itself:
  four instructions per element for `k * k`, and a forty-byte value
  copied at each.
- `x ~> f` on its own (a map with no reduction) still calls a function
  per element even when `f` is written in place.

## 0.1.43 — reductions without the arrays nothing reads

The item 0.1.42 left: `r[k = a:b] body` built the range, mapped it into
a second array, and reduced that. Asked for as "one pass"; what shipped
is narrower than that, and the reason is below.

Milliseconds, best of seven, built-in backend:

| | 0.1.42 | 0.1.43 |
|---|---|---|
| `sum[k = 1:3] k * r`, 100,000 times in a loop | 43.0 | 34.6 |
| `prod[k = 1:5] (1 + r / k)`, 100,000 times | 72.7 | 64.3 |
| `sum[k = 1:100] k * r`, 10,000 times | 44.7 | 42.1 |
| `sum[i = 1:300] sum[j = 1:300] i * j` | 3.7 | 3.5 |
| `sum[k = 1:1000000] k * k` | 48.2 | 41.8 |
| `sum[k = 1:1000000] 1 / k ^ 2` | 71.4 | 64.9 |

A fifth off a short reduction in a loop, a tenth off a long one.

### Changed
- **An Int range under an index is counted, not built.** `sum[k = 1:n]`
  hands 1, 2, ... n to the body from a counter; the array `1:n` is never
  made. (`int_range_count` and `int_range_at` are now the one place that
  says how many elements such a range has and what the k-th is;
  `make_range` fills its array from them.) A Float or date range, or any
  other source, is made as before.
- **A short `sum` or `prod` allocates nothing.** For the builtin `sum`
  and `prod` over at most 256 elements the results are kept on the C
  stack and the reducer reads them there. A three-term sum inside a loop
  used to make and free two arrays each time round.
- The compiler recognises `(x ~> f) |> r` -- which is what the index
  notation is -- and emits one call (`bi_map_reduce`) instead of a map
  and a call of `r`. `r` is still whatever the name means when the line
  runs: a `sum` you have redefined, `max`, `cumsum`, a function of your
  own all get the array they always got.

### What "one pass" turned out to mean
- A version that reduced as the results arrived, keeping no record of
  them, was written and measured first. It was **slower** for Int
  results: 54 ms per million against 47. Folding element by element
  costs more than a tight reduction afterwards; and the numbers had to
  be recorded anyway, because a result of another kind arriving late (a
  complex number at the 300th term, a dual from the second) must be able
  to hand the whole array to the general path, or the answer changes.
  So the results are still collected, by the same run `map` uses, and
  `sum` and `prod` add and multiply exactly the numbers they always did.
  Nothing about the arithmetic is new in this release, which is why
  there is no table of cases where the answer could differ.

### Fixed
- **`cumsum` and `cumprod` leaked their result** when an element was
  not a number (`cumsum(["a", "b"])` raises, and the array being filled
  was left behind).
- **`sort` of an empty array** handed `qsort` a null pointer, which the
  C standard does not allow even for no elements.
  Both found by the sanitizers on the generated reductions below, one of
  whose reducers was `cumsum` and one `sort`.

### Verified
- tests/84_reduce.test: 92 cases, every one generated from the 0.1.42
  binary: each shape of range, the other sources, the kind of the result
  for every late arrival (Float, complex, dual, Bool, string, null),
  Int sums and products that overflow, 255, 256 and 257 elements,
  reducers of every sort including a redefined `sum`, the order in which
  the reducer, the function and the range are evaluated and in which
  errors come.
- 10,000 random sessions of reductions printed at 17 digits by 0.1.42
  and 0.1.43: identical, errors and backtraces included. 5,000 of them
  under the sanitizers: clean, after the two fixes above.
- The golden suite (1992 inputs) under both backends, the sanitizers
  and WebAssembly, built with GCC 13, GCC 14 and clang; the stress
  workout.

### Not done
- A long reduction still makes the array of results (eight bytes an
  element) before reducing it. Doing without would need reducers that
  can be fed in pieces and resumed, for every kind of element; see
  above for why a fold on the side is not that.
- The closure for the body is still made each time the line runs (two
  allocations), which is most of what a three-term sum now costs beyond
  its three calls.

## 0.1.42 — the sum with its index, at speed

`map`, and with it `x ~> f` and the indexed reductions (`sum[k = a:b]`,
`prod`, `max`, ...), which are a map and a reduction. The notation the
language is proudest of was the slow way to write a sum; it is now the
fast one.

Milliseconds, best of five, built-in backend, a million elements:

| | 0.1.41 | 0.1.42 | the same loop written out |
|---|---|---|---|
| `sum[k = 1:n] 1 / k ^ 2` | 143 | 71 | 103 |
| `sum[k = 1:n] k * k` | 112 | 50 | 80 |
| `sum(1:n ~> (_ * 2))` | 112 | 48 | |
| `sum(map(fn t -> t * t + 1, x))`, x Float | 120 | 58 | |
| `map(fn k -> k, 1:n)` alone | 78 | 26 | |

For scale, on the same machine: Python's
`sum(1 / k ** 2 for k in range(1, n + 1))` takes 65, Octave's
`sum(arrayfun(@(k) 1/k^2, 1:n))` 2450 and its `for` loop 830. The
vectorised form, `sum(1 ./ (1:n) .^ 2)`, is still the fastest way to say
it in Cozy (16) and in NumPy (2.4).

### Changed
- **All the calls of a `map` are made in one run of the VM.** Each
  element used to be a `call_value`: a run of the VM of its own, with a
  jump buffer saved and restored, a `setjmp`, a VM taken and returned.
  `vm_call_each` (nrt.h) runs the function once per element inside a
  single run. When the function returns, its result is handed to the
  caller and the next argument is put into the same frame: the closure
  stays in slot 0, the locals are emptied, the instruction pointer goes
  back to 0.
- **Numbers are not boxed on the way to the array.** The results were
  collected as forty-byte values -- forty megabytes for a million
  elements, touched once -- and packed at the end. While every result is
  an Int or a Float they are written straight into the array that is
  returned: Ints until the first Float arrives, which turns what is
  there into Floats in place. At the first result of any other kind
  (complex, a string, a date, a dual, null) the numbers so far are boxed
  after all and the general path, unchanged, carries on. This was the
  larger half of the gain; the temporary cost more than the calls did.
- **A square is answered without a call.** `x ^ 2` for an Int that fits
  and for a Float joins the two-number operators the VM answers inline
  (`binop_numbers`), giving what the general path gives: 2,332 power
  expressions over awkward values print the same in 0.1.41 and 0.1.42.

### Fixed
- **`map` with a function that returns Bool for some elements and
  numbers for others.** The Bools were stored as if they were numbers:
  `map(fn k -> if k > 2 then true else k end, 1:4)` was `[1, 2, 0, 0]`,
  and with Floats the `true`s came out as 4.94e-324. It is an error now
  ("map: the function returned Bool for some elements and numbers for
  others"), the one a matrix literal gives for `[true, 2]`. All Bool is
  a logical array, as before.

### Verified
- tests/83_map.test: 71 cases, 64 of them generated from the 0.1.41
  binary: the kind of the result for every order in which Ints, Floats,
  complex numbers, strings, dates and nulls can arrive; a clean frame
  for every call (skipped lets, early returns, a return from inside an
  index, defaults, loops left by `break`); builtins and wrong things as
  the function; errors in the middle; the pipe and the reductions; a
  million elements with the kind changing at the last one.
- 6,000 random sessions of maps, pipes and reductions (functions that
  print, assign globals, return early, raise, return every kind, call
  `map` themselves) run through 0.1.41 and 0.1.42: 5,706 identical in
  output and errors; the other 294 contain the Bool mixture above and
  are identical once those statements are taken out. 3,000 of them
  under the sanitizers: clean.
- The golden suite (1900 inputs) under both backends, the sanitizers
  and WebAssembly, built with GCC 13, GCC 14 and clang; the stress
  workout.

### Not done
- An indexed reduction still builds its range and the mapped array
  before reducing them (two arrays of n numbers); fusing the three would
  save that. A reduction over three elements costs about 400 ns, nearly
  all of it setting up.
- The numerical routines that call your function (`fzero`, `integral`,
  the optimisers) still start a run of the VM per evaluation.
- `x ^ 3` and other powers go the general way.

## 0.1.41 — builds with GCC 14

### Fixed
- **0.1.38, 0.1.39 and 0.1.40 did not compile with GCC 14** (Debian 13's
  compiler): `eval.c:559: variable 'n' might be clobbered by 'longjmp'`,
  an error because warnings are. The fast path for elementwise
  arithmetic added in 0.1.38 is called at the top of a function that
  goes on to call `setjmp`; GCC 14 inlines it there, and then reports
  its loop bound as a local that a `longjmp` might clobber. It cannot --
  the fast path has returned before `setjmp` is reached -- but the build
  stops all the same. The three fast paths (`ew_fast`, `cmp_fast`,
  `logical_fast`) are now kept out of line, so a function that calls
  `setjmp` holds only what it needs across the jump. Nothing computes
  differently; the cost is one call per array operation.
  Reported by the owner from `make install`. CI had not seen it because
  it built with GCC 13 only.

### Changed
- CI's Linux job now also builds with GCC 14, with and without
  OpenBLAS and NLopt, before running the suite.

### Verified
- Every source file compiled at -O2 with GCC 13, GCC 14 and clang,
  warnings as errors: clean. The golden suite (1829 inputs) on a GCC 14
  build and on the usual one, under both backends and the sanitizers.

### Not done
- At -O1 and -Os GCC (13 and 14) says the same of the VM's own pointer
  in `vm_run`, and at -O3 it warns about a date label that `snprintf`
  might truncate. Both are older than this series and neither is the
  build the Makefile makes (-O2); they are noted, not fixed.

## 0.1.40 — globals remembered, the pool retired

The two items 0.1.39 left: the idle pool of environments, and globals
still found through a hash of their name on every use.

Milliseconds, best of five, built-in backend, a million passes:

| | 0.1.39 | 0.1.40 |
|---|---|---|
| `w = w + i * i`, `w` a global | 65 | 59 |
| the same with long names (`total_consumption`, `beta_discount`) | 95 | 71 |
| `s = s + sq(i)`, `sq` a function of yours | 78 | 72 |
| `s = s + sin(i) * cos(i)` | 124 | 113 |
| long names and `sin(i)` at the prompt, three packages loaded | 140 | 101 |

The gain grows with the length of the names, because what is saved is
hashing them. A loop over locals is unchanged (it never looked anything
up).

### Changed
- **A use of a global remembers where it found it.** Each place a
  global is read or assigned in compiled code keeps the slot of the
  session's environment where the name was last found, and goes straight
  there next time. It is a checked shortcut, like the hash index of
  0.1.38 that it sits in front of. The environment has a generation that
  changes whenever a binding is added, so a remembered place is believed
  only while nothing has been added (nothing can have shadowed it), the
  slot is still in range, and it still holds the very string it held.
  `clear`, `keep` and the load groups remove bindings by editing the
  environment directly and tell nobody; after a removal the slot holds
  another binding or none, the test fails, and the ordinary lookup
  answers and remembers afresh.
- **The pool of environments is gone.** 0.1.38 kept dropped scopes for
  reuse; since 0.1.39 there are no scopes, and the only environment ever
  made is the session's. `env_new` allocates and `env_free` frees again;
  the `kept` name strings and `env_pool_drain` went with the pool
  (about sixty lines of value.c).

### Fixed
- **The elementary functions read anything as a number.** `sin`, `cos`,
  `tan`, `exp`, `log`, `log10`, `log2`, the hyperbolic and inverse
  functions, and `floor`, `ceil`, `round`, `trunc` took whatever they
  were given as if it were a Float: `sin("s")`, `sin(sin)` and
  `cos({a = 1})` printed the pointer as a number, different every run;
  `log(true)` was -744.44; `floor([true, false])` was `[0, 0]`;
  `sin(null)` was 0. They are errors now ("sin: expected a number, got
  String"; "expected numbers, got an array of Bool"). `sqrt`, `abs`,
  `gamma` and the other real-only functions already refused. A Date is
  still accepted (it is a number of days), as before. Found, like the
  `map` bug of 0.1.39, by a generator of random programs whose two
  interpreters printed different noise.

### Verified
- tests/82_globals.test: 63 cases. The 43 about remembered places were
  generated from the 0.1.39 binary and must be answered the same: a
  function that reads a global which is then assigned, redefined,
  shadowed, cleared, defined again; a global appearing or going in the
  middle of a loop that uses it; a removal that moves other globals;
  assignment through a remembered place, and to a name that is only the
  library's.
- 10,000 random sessions (four functions that read and assign globals,
  then a dozen statements that `let`, assign, `clear`, `keep` and `eval`
  definitions of the same names, some inside loops, with the functions
  called in between) run through 0.1.39 and 0.1.40: identical output
  and errors, once the pointers that 0.1.39 printed as numbers are
  masked. The 10,000 scoping programs of 0.1.39 again, a quarter of
  them: identical. 4,000 of the two kinds under the sanitizers: clean.
- The golden suite (1829 inputs) under the built-in and the OpenBLAS
  backend, under the sanitizers and under WebAssembly; the stress
  workout.

### Not done
- Dispatch, 40-byte values and a VM run per element of `map` and the
  indexed reductions are where they were (design entry 26).

## 0.1.39 — locals are slots

The item 0.1.38 listed as not done. A loop variable, a `let` inside a
loop, a block or a function, and the `@` of a pipe used to be names: an
environment was made for every pass of a loop and every block, and each
use of a variable searched the chain of them by name. They are slots of
the function's frame now, decided when the code is compiled; a use is an
index. Names remain for globals only.

Milliseconds, best of five, built-in backend, the same machine (CPython
3 runs the first line in 32):

| a million passes unless said | 0.1.38 | 0.1.39 |
|---|---|---|
| `s = s + i * i` in a function | 93 | 55 |
| the same with Floats (`s = s * 0.999 + i / 7`) | 92 | 67 |
| the same typed at the prompt (`s` a global) | 88 | 61 |
| the same calling `sin(i)` | 110 | 78 |
| two nested loops with a `let` in the body | 141 | 84 |
| a pipe in the body, half a million passes | 64 | 42 |
| a `while` loop (Collatz from 27, 3000 times) | 62 | 41 |
| `fib(25)`, 250,000 calls | 19.5 | 12.2 |

### Changed
- **Every local is a frame slot.** The compiler already knew, for each
  name, whether it was a local, a captured variable or a global; for
  locals other than parameters it then threw that away and emitted a
  lookup by name. It now gives each a slot. `OP_SCOPE_PUSH` and
  `OP_SCOPE_POP` are gone, and a frame no longer carries an environment.
  What a scope means is kept exactly:
  - a scope's slots are emptied where the scope ended (the end of a
    block, of each pass of a loop, on `break` and `continue`), so a value
    is released when it used to be, and a `let` of one pass is not there
    in the next;
  - a `let` written where it may be skipped -- in parentheses, as in
    `if c then (let q = 1) end` -- is read with a test: when it has not
    run, the name means what it means outside, as it did when the
    chain of scopes was searched;
  - closures still take the value a local has when they are made;
  - `eval`, `who` and `names` work on the session, as they always did.
    (Design entry 25 parked this change on the belief that `eval` could
    see locals. It never could: `for i = 1:2 do eval("i") end` was an
    error before and is the same error now.)
- **The VM keeps its place in registers.** With the lookups gone, the
  profile showed the interpreter loop waiting on itself: the instruction
  pointer and the stack pointer lived in memory and were loaded back,
  incremented and stored for every byte decoded and every value pushed.
  They are local variables now, written through to memory at each change
  so that the error path and backtraces read what they always read. Two
  numbers are combined, and a number is copied, without a call
  (`binop_numbers`, shared with `apply_binop`, so there is one copy of
  the rule). Every chunk ends in an explicit return, which removes an
  end-of-code test before each instruction.
- A function may have at most 255 locals alive at once (parameters
  included); beyond that it is a compile error that says so. Scopes give
  their slots back, so this counts the deepest nesting, not the number of
  `let`s in the function. Before, the compiler's table of locals had 256
  places and no check.

### The behaviour that changes
Two corners, both a `let` in bare parentheses (not `let .. in`, not a
`let` in a block):
- **As the whole body of a function it defined a global.**
  `let f = fn x -> (let w = x); f(3); w` printed 3. `w` is the function's
  local now, like every other `let` in a function, and the last `w` is an
  undefined name.
- **When skipped, it hid a parameter of the same name.**
  `let f = fn q -> (if q > 5 then (let q = 0) end; q); f(1)` was an
  "undefined name 'q'" (or the value of a global `q`, if there was one):
  the search went from the function's scopes straight to the session.
  It is 1 now -- the parameter. The same holds for a variable captured
  from an enclosing function.

### Fixed
- **`map` (and so `~>` and `sum[k = ...]`) with a function that returns
  an Array, a Record or a function.** The result was packed as if it
  were a number, the pointer read as a complex:
  `sum[k = 1:3] [k, 2 * k]` printed `1.39563e-309+0i`, a different
  number every run. It is an error now ("map: the function must return a
  number or a string for each element, got Array"), as is a function
  that returns strings for some elements and numbers for others (the
  numbers used to become empty strings). Found by the generator below,
  whose two interpreters printed different noise. A function returning
  null is still accepted and packed as zero, as before, so that
  `x ~> print;` keeps working as a for-each.

### Verified
- tests/81_slots.test: 83 cases. The 62 that say what a scope means were
  generated from the 0.1.38 binary and must be answered the same; the
  rest pin the two corners above, the limit of 255, and `map`.
- 10,000 random programs about scoping (nested loops and blocks,
  shadowing, skipped lets, closures, pipes, `break`, `continue`,
  `return`, errors in the middle) run through 0.1.38 and 0.1.39: the
  output and the error of every one are identical. 2,500 of them under
  the address and leak sanitizers: clean.
- The golden suite (1766 inputs) under the built-in and the OpenBLAS
  backend, under the sanitizers, and under WebAssembly; the stress
  workout; the bytecode goldens regenerated and read.

### Not done
- The VM still spends about fifteen machine instructions per bytecode
  on dispatch and copies 40-byte values; a scalar loop is now a little
  under twice CPython's time. What is left is the shape of the
  interpreter (design entry 26), not a lookup.
- `sum[k = 1:n]` and `map` start a run of the VM for every element
  (about 100 ns each); this release does not touch that.
- The pool of recycled environments that 0.1.38 added for loop scopes
  has nothing left to recycle (only the session's environment is ever
  made). It is harmless and is left in place for this release.

## 0.1.38 — the same answers, sooner

A release about speed. Nothing computes a different number, with one
exception stated below that makes a result more exact, not less. The
whole golden suite is unchanged; in addition the old and the new
interpreter were run side by side on about 48,000 expressions built from
awkward values (nan, inf, signed zeros, Ints at the edge of overflow,
negative bases, mixed kinds) and printed at 17 significant digits: the
outputs are identical to the character.

Seconds, best of three, on four cores, OpenBLAS build (NumPy 2.5.3 and
Octave 8.4.0 on the same machine for scale):

| | 0.1.37 | 0.1.38 | NumPy | Octave |
|---|---|---|---|---|
| symmetric `eig`, n = 1000, with vectors | 0.81 | 0.13 | 0.08 | 1.03 |
| `svd`, n = 1000, with vectors | 2.18 | 0.26 | 0.27 | 2.09 |
| `sum(sin(x) .^ 2 + cos(x) .^ 2)`, 5 million | 1.40 | 0.14 | 0.08 | 0.17 |
| `(x + y) .* (x - y) ./ (1 + x)`, 5 million | 1.08 | 0.09 | | |
| `sum(0.25 < x < 0.75)`, 5 million | 0.22 | 0.03 | | |
| `sum(x)`, 5 million | 0.084 | 0.004 | | |
| `sort(x)`, 5 million | 2.22 | 0.24 | 0.04 | 0.55 |
| `sum[k = 1:1000000] 1 / k ^ 2` | 0.21 | 0.10 | | |
| a scalar loop of a million passes | 0.133 | 0.092 | 0.031 | 0.56 |
| the same loop calling `sin`, three packages loaded | 0.30 | 0.11 | | |
| `A * B`, `A \ b`, `inv(A)`, n = 1000 | 0.018, 0.023, 0.045 | 0.016, 0.021, 0.036 | 0.007, 0.009, 0.026 | 0.011, 0.015, 0.030 |

### Changed
- **Elementwise work on Int and Float arrays runs over the numbers
  themselves.** The operators (`+ - .* ./ .\ .^`, a scalar on either
  side), the comparisons, `&` and `|` on masks, the unary functions
  (`exp log sin cos tan sinh cosh tanh asin acos atan asinh acosh atanh
  log10 log2 sqrt cbrt abs floor ceil round trunc erf erfc gamma
  lgamma`),
  and `sum`, `mean`, `min`, `max` used to box every element into a
  Value, send it through the kernel that serves the whole numeric tower,
  and scan the results again to choose the array's type. That remains
  the definition, and the path for complex, dual, string and mixed
  arrays. For Int and Float operands the type of the answer is known
  before the loop starts, and the loop now does the same operations in
  the same order on the raw doubles or int64s. Where one element would
  change the answer's type the fast path stands aside and the general
  one decides, exactly as before: an Int sum or product that overflows
  (the array becomes Float), a negative base with a fractional exponent,
  `sqrt` or `log` of a negative number (the array becomes complex).
- **`sort`, `unique`, `median` and `quantile` sort numbers as numbers.**
  They called the C library's `qsort` on boxed values, or through a
  comparison function invoked for every pair. Arrays under 4096 elements
  are now merge-sorted in place of that; longer ones are radix-sorted by
  bytes on a key that orders as the numbers do. The order is the one the
  comparison defined (ascending, NaNs last), and it is now stable by
  construction: equal elements, and so 0 and -0, stay in the order they
  came. glibc's `qsort` happened to do that; macOS's does not promise to.
- **A scope no longer costs an allocation.** Every pass of a loop and
  every block made an environment (one calloc, three reallocs, a strndup
  per name) and freed it. Dropped environments are kept, with their
  arrays and name strings, and handed out again.
- **Large environments are indexed.** The global environment holds the
  standard library, every loaded package and your variables, and a name
  was found by comparing strings down the list: the more packages
  loaded, the slower every reference to a builtin. Environments of 24
  names or more keep a hash table from name to slot. The table is only
  ever a shortcut -- a hit is checked against the slot, and a miss falls
  back to the scan that was always the definition -- because `clear`,
  `keep` and the load groups edit the global environment directly.
- **Two numbers are combined without ceremony.** `a + b`, `a * b`,
  `a < b` and the rest on two Ints or Floats are answered at the top of
  the operator dispatch, with the semantics of the general kernel (Int
  overflow promotes to Float, division is Float).
- **The VM's stacks are reused.** `map`, `fzero`, `integral`, the
  optimisers and the index-bound reductions start a run of the VM for
  every call of the function they are given; each run allocated and
  freed four stacks.
- **LAPACK's divide-and-conquer drivers** (OpenBLAS and Accelerate
  builds): the symmetric and Hermitian eigenproblems use `dsyevd` and
  `zheevd`, the SVD `dgesdd` and `zgesdd`, in place of the QR-iteration
  drivers `dsyev`, `zheev`, `dgesvd`, `zgesvd`. They are what NumPy
  calls. On the test matrices the residuals and the orthogonality of the
  vectors are slightly better than before (2e-15 and 5e-14 at n = 400,
  against 5e-15 and 1e-13), and every golden and transcript prints what
  it printed. The built-in backend (and so the browser) is unchanged.

### The one number that can change
- **`x ^ 2` and `x .^ 2` are `x * x`.** `pow(x, 2)` in the C library is
  accurate to a little over half a unit in the last place; `x * x` is the
  correctly rounded square. The two agreed on every value tried here,
  but they are not guaranteed to, and when they differ the product is
  the exact one. The scalar and the array kernels both use it, so they
  agree with each other everywhere (tests/80_fastpaths.test holds them
  together).

### Verified
- tests/80_fastpaths.test: 104 cases at the edges of the fast paths --
  Int overflow inside an array, the complex tower entered by one
  element, nan and inf, an Int compared with a Float, signed zeros
  through `sort` and `min`, the array kernels held against the scalar
  ones element by element, a workspace of sixty names with a builtin
  shadowed and cleared, a loop body's variable not outliving its pass.
- The whole suite under both the built-in and the OpenBLAS backend, the
  sanitizer suite (1683 inputs, leak-clean with the pools in place), the
  stress workout.

### Not done
- Variables other than parameters are still found by name at run time.
  A scalar loop is 1.4 times faster than it was and about four times
  slower than CPython's; resolving `let` and loop variables to slots at
  compile time would close most of that, and is a change to the compiler
  and to what `eval` can see, not to a kernel (design entry 25).

## 0.1.37 — Cozy beside NumPy and Octave

### Added
- **COMPARE.md**: seven small tasks, each written in Cozy, in Python with
  NumPy (and SciPy where NumPy has no counterpart) and in Octave. It is
  not a claim that Cozy is shorter; for plain array arithmetic it is
  about as terse as Octave. The examples are the ones where the notation
  carries its meaning and the others do not:
  - a chained comparison, `mean(-1.96 < z < 1.96)`, which is an error on
    a NumPy array and in Octave quietly answers 1;
  - a column minus a row, which Cozy refuses and the other two stretch
    into a 3x3 table, reporting a mean squared error of 1.33 for a
    perfect fit;
  - a sum with its index (`sum[t = 1:n]`) and its constants (`where`);
  - a description of a sample by fan-out, and a pipeline that reads in
    the order things happen;
  - the Greeks of an option from the price function alone, by `d`;
  - a logistic regression whose standard errors come from the exact
    Hessian: 1.761 and 0.629, where SciPy's default gives 1.751 and
    Octave's `fminunc` 1.75 and 0.62, unless the gradient and Hessian are
    derived by hand and supplied;
  - a symbolic derivative from the standard packages.
  It ends with where Cozy does not win: arrays of more than two
  dimensions, broadcasting when it is meant, and everything around the
  language.
- **`make compare`** (tools/compare_check.py) runs the Python and Octave
  transcripts of COMPARE.md: the Python ones as doctests in one session,
  the Octave ones through one Octave process, each compared with the
  output printed in the document. It is outside `make test` because the
  suite must not depend on NumPy, SciPy and Octave; a missing one is
  announced, not passed over. Last run with NumPy 2.5.3, SciPy 1.18.1 and
  Octave 8.4.0: 37 Python and 30 Octave examples.

### Verified
- The Cozy transcripts of COMPARE.md (30) are run by `make test` with
  those of the manual, the packages guide and the book, and its tables
  are in the documentation lint.
- Writing it was a small instance of the rule it lives under. Two of the
  outputs first typed for the other languages were wrong in the last
  digit (Octave prints the standard deviation as 3.9720, NumPy the mean
  as 4.6000000000000005); the checker refused both.

## 0.1.36 — second order with correlated shocks, inside

### Changed
- **dsge: the second-order terms are computed by an internal routine that
  takes the shocks' covariance matrix**, `dg_second(m, p, ybar, P, Q, S)`,
  and the means by `dg_mean2(s, S)`. `dsge.solve2` and `dsge.mean2` call
  them with a diagonal covariance and return exactly what they returned
  before; the package's own shocks remain independent. A caller with
  correlated shocks — the DSGE workbench, which reads them from a model
  file's `shocks` block — passes the whole matrix. Only the correction
  for risk (`s2`) and the means depend on it: each pair of shocks adds
  its covariance times the curvature of the equations along the two
  first-order responses. The derivatives are with respect to the shocks
  themselves, so a shock with no variance still has its columns in `Gxu`
  and `Guu`.

### Validated
- **Against Dynare 6.0 with correlated shocks**: Collard's model with
  shocks of different sizes and a correlation of 0.4 (`twocorr` in
  tests/ref_dsge2.py). `ghs2` and the second-order mean agree to every
  digit Dynare prints (1e-12). Six new cases in tests/78_dsge2.test,
  among them that a diagonal covariance reproduces `dsge.solve2` to the
  bit.

## 0.1.35 — the built-in kernels, at every scale and ten times faster

### Fixed
- **`svd` returned wrong singular values for a matrix in small units**
  (built-in backend, which is also the browser's; found while profiling
  the dsge solver). The one-sided Jacobi kernel stopped when the sum of
  squared inner products of the columns fell below 1e-28 — an absolute
  number. With entries of about 1e-7 or less that was true after the
  first sweep, whatever state the columns were in:
  `svd([1, 2, 3; 4, 5, 6; 7, 8, 10] * 1e-9).S` came back as
  `[17.41, 0.683, 0.582] * 1e-9`, not `[17.41, 0.875, 0.197] * 1e-9`,
  with a `U` whose columns were not orthogonal. Two columns are now left
  alone once they are orthogonal to rounding relative to their own
  lengths (LAPACK's test in dgesvj), the sweeps stop when a sweep
  leaves every pair alone, and the matrix is scaled by a power of two
  first so that nothing over- or underflows when squared.
- **`eig` of a symmetric matrix with entries below about 1e-15 returned
  its diagonal** (built-in backend): `eig([2, 1; 1, 2] * 1e-16).values`
  was `[2e-16; 2e-16]`, not `[1e-16; 3e-16]`. The same absolute
  threshold, in the two-sided Jacobi kernel; the same cure.
- **`eig` of a matrix that is not symmetric was wrong in small units, on
  every backend.** The test for symmetry and the rule that calls a
  small real or imaginary part noise were relative to 1, not to the
  matrix. Below about 1e-9 a matrix was taken for a symmetric one
  (`eig([1, 2; 3, 4] * 1e-10)` returned the eigenvalues of a different
  matrix), and below about 1e-12 every eigenvalue was noise and came
  back as 0. Both are now relative to the largest entry:
  `eig(A * c).values` is `c * eig(A).values` for any `c > 0` that keeps
  the entries in range.
- **`eig` returned the same eigenvector twice for an eigenvalue that
  occurs twice with two independent eigenvectors** (built-in backend):
  each vector came from inverse iteration, and both started from the
  same guess. See the new kernel below.
- **`svd` left a column of zeros in `U` where a singular value is exactly
  zero** (built-in backend): `svd(ones(4, 3)).U` did not have
  orthonormal columns. The column is now completed to a unit vector
  orthogonal to the others, as the contract says and LAPACK does.
- The Schur kernels scale a very large or very small matrix by a power
  of two, not by its largest entry, so the scaling is exact and the
  eigenvalues of a triangular matrix are its diagonal to the last bit
  at every scale.

### Added
- **`rcond(A)`: the reciprocal condition number in the 1-norm**,
  `1 / (norm1(A) * norm1(inv(A)))`. 1 for the identity, of the size of
  rounding for a matrix singular to working precision, exactly 0 where
  elimination meets a zero pivot. It is the cheap question to ask
  before a solve: one LU factorisation through the same kernels as
  `A \ b`, where the ratio of the extreme singular values costs an
  SVD. The inverse's norm is computed, not estimated (LAPACK's dgecon
  and MATLAB's rcond estimate it), so the answer is the same on every
  backend to rounding. nan in, nan out; an infinite entry gives 0.

### Changed
- **The built-in `eig` of a general matrix is computed from its Schur
  form.** The eigenvalues are the diagonal of `T`; each eigenvector is
  a back substitution in `T`, carried back by `U` (LAPACK's ztrevc).
  All the vectors together cost about what the Schur form costs. The
  kernel this replaces ran inverse iteration on the whole matrix, six
  solves of an n × n system for each eigenvalue — n⁴ work. For a
  random 40 × 40 matrix: 7.7 ms before, 1.1 ms now.
- **The built-in `svd` and symmetric `eig` no longer run every sweep
  they are allowed.** The absolute thresholds that were wrong for small
  matrices were unreachable for large ones (forty columns of ordinary
  size never got the sum of squares below 1e-28), so each call ran all
  sixty, or a hundred, sweeps. A random 40 × 40 `svd`: 12 ms before,
  1.7 ms now.
- **dsge: the decision-rule solver is ten times faster on the built-in
  backend** (owner's request). It asked, on every pass of cyclic
  reduction, whether the pivot matrix was close to singular, and asked
  with an SVD: 98 of the 100 ms it spent on Smets and Wouters (2007)
  were that question. It now asks `rcond`. With the new `eig` for the
  roots and one factorisation instead of two per pass:

  | one first-order solve, ms | 0.1.34 | 0.1.35 |
  |---|---:|---:|
  | Smets–Wouters (40 variables), built-in | 90 | 14 |
  | the same, OpenBLAS | 16 | 13 |
  | the same, WebAssembly | 125 | 31 |
  | Fernández-Villaverde (28 variables), built-in | 61 | 6 |
  | the same, WebAssembly | 82 | 12 |

  The built-in backend is now as fast as LAPACK at these sizes; what is
  left is mostly the interpreter, not the kernels. The solution does
  not change: the 2-norm condition number and the 1-norm one differ by
  a factor of two to four on these models, six orders of magnitude from
  the threshold either is compared with.

### Verified
- **stress/kernels.cz** (in `make stress`): about 3,200 checks of `svd`,
  `eig` and `rcond` on matrices of every size to 40 and every scale
  from 1e-150 to 1e150, real and complex, rank deficient, graded,
  repeated, defective, triangular, cyclic — reconstruction,
  orthogonality, order, traces, known spectra. Green on the built-in
  kernels and on OpenBLAS. No test before this one used a matrix whose
  entries were not of ordinary size, which is how the scale bugs lived.
- tests/79_kernels.test: 58 cases pinning the same rules.
- Every existing test passes unchanged on both backends: no number that
  was right before has moved in the digits the tests pin.

## 0.1.34 — second-order solutions

### Added
- **`dsge.solve2(m, over)` solves a model to second order** (owner's
  request). It returns what dsge.solve returns and the second-order
  terms of the decision rule
  `y = ybar + P y(-1) + Q e + 1/2 [Gxx (x ⊗ x) + 2 Gxu (x ⊗ e) + Guu (e ⊗ e) + s2]`
  with `x` the state variables as they were last period: `Gxx`, `Gxu`,
  `Guu` (Dynare's ghxx, ghxu, ghuu), `s2` (ghs2, the correction for
  risk), `states` and `order = 2`.
  - The second derivatives are exact. The Hessian of the equations is
    never formed: each column the solution needs is the Hessian applied
    to two first-order directions, and that is one pass of the
    equations on hyper-dual numbers seeded with those directions —
    `(nx + k)(nx + k + 1) / 2` passes for `nx` states and `k` shocks.
  - `Gxx` solves a generalized Sylvester equation in `n nx²` unknowns.
    On the complex Schur forms of `M \ A` and `Pxx` — `schur`, the
    reason it was added in 0.1.31 — it separates into `nx²` triangular
    systems of order `n`. A product of two stable roots meeting an
    unstable one (a resonance) is reported, not divided by.
  - `Gxx` is made exactly symmetric in its two state arguments.
- **`dsge.simulate2(s, T)`**: a simulated path with the second-order
  terms, pruned (Kim, Kim, Schaumburg and Sims): the first-order path
  feeds the second-order correction and never the other way, so the
  path cannot explode.
- **`dsge.irf2(s, shock, T, size)`**: responses to an innovation of
  `size` standard deviations from the steady state. To second order
  twice the shock is not twice the response and a negative shock is not
  the mirror image of a positive one.
- **`dsge.mean2(s)`**: the unconditional means to second order — the
  steady state, shifted by risk and by the curvature of the rule.
- The first-order functions (dsge.irf, dsge.moments, dsge.vardecomp,
  dsge.simulate) accept a second-order solution and read its
  first-order part.

### Validated
- **Against Dynare 6.0, `stoch_simul(order = 2)`** (tests/ref_dsge2.py
  runs it; tests/78_dsge2.test pins its numbers): ghxx, ghxu, ghuu,
  ghs2, the second-order mean and a pruned simulation of forty periods
  for a fixed path of shocks, on the growth model, Collard's model with
  labour and two shocks, and a model with a labour choice — agreement
  to 1e-11 or better relative to each quantity's size, 2e-14 on the
  simulated path.
- **At medium scale**: Fernández-Villaverde's New Keynesian model
  (Dynare's NK_baseline.mod: 28 variables, 11 states, 5 shocks,
  translated by the DSGE workbench's reader into
  tests/data/nk_baseline.cz) — every coefficient to 1e-11, in 0.2 s.
- And Dynare's fs2000 (cash in advance, leads of two periods) to 1e-13,
  once its lead is given an auxiliary variable the way Dynare gives it
  one — see the note.

### Notes
- **A lead of two periods needs care at second order.** `x(+2)` inside
  a nonlinear term cannot be replaced by `x1(+1)` with `x1 = x(+1)`:
  that takes the expectation of a curved function at the wrong date.
  The curvature terms come out right and `s2`, and with it the mean,
  come out wrong (on fs2000, by six times). The whole term needs the
  variable: `z = g(x(+1))`, then `z(+1)`. Dynare's preprocessor does
  this silently; this package asks for one lead per variable, so the
  choice is the modeller's, and the package's header now says how to
  make it. The DSGE workbench's reader makes the first-order choice
  automatically — correct for what it computes today, and a thing to
  change before it offers second order.
- Scope: independent shocks, as everywhere in the package. Third order
  is not written; neither are second-order moments beyond the mean.
- tests/78_dsge2.test (60 cases).

## 0.1.33 — occasionally binding constraints

### Added
- **`dsge.occbin(ref, alt, opts)` solves a model with one occasionally
  binding constraint** (owner's request): the piecewise-linear method
  of Guerrieri and Iacoviello (2015), which Dynare ships as OccBin.
  `ref` is the model while the constraint is slack, `alt` the model
  while it binds — the same variables and shocks, an equation or two
  different. `opts.shocks` is a record of innovation columns by shock
  name, each a surprise; `opts.bind` is a function of the path (a
  record of columns in levels) saying where the constraint is violated,
  `opts.relax` where it lets go (default: where bind is false). The
  result holds `path` and `linear` (with and without the constraint, as
  records of columns like dsge.simulate's), `binding` (the periods in
  which it binds) and `iterations`.
  - Both regimes are linearised at the reference steady state with the
    package's exact dual-number Jacobians; the binding regime keeps the
    constant by which that steady state violates it. For a guessed set
    of binding periods the rules x(s) = P(s) x(s-1) + d(s) are solved
    backward from the last one, the path is run forward, and bind and
    relax are evaluated on it; the guess is replaced by what the path
    implies until the two agree. Each period starts from the previous
    period's guess, moved up by one.
  - What cannot be solved is said: a guess that will not settle (with
    the period), a constraint still binding at the horizon, a binding
    regime that leaves the variables undetermined, a reference regime
    without a unique stable solution.
  - **Validated against Dynare 6.0's OccBin** on two models and the same
    surprise shocks (tests/ref_occbin.py runs Dynare; tests/77_occbin
    .test pins its numbers): the New Keynesian model with a floor on the
    policy rate — the rate on the floor for eight quarters, a positive
    shock later — and a growth model in which investment cannot fall
    below a fraction of its steady-state level, with a Lagrange
    multiplier, over sixty periods and two binding spells. The paths
    agree to rounding error (4e-16 on the second).
- **`dsge.zlb()`**: a ready-made pair of regimes, the three-equation New
  Keynesian model with a floor on the interest rate, and the `bind`
  test that goes with it.

### Fixed
- **A variable shadowing a builtin constant could not be assigned in a
  loop.** `let e = 0; for t = 1:3 do e = e + t end; e` was 0. Lookup
  took the newest binding of a name and assignment the oldest, so with
  `let e = ...` on top of the constant `e`, an assignment from an inner
  scope went to the constant: the variable kept its value and the
  constant was overwritten until restart. Assignment now finds the
  binding lookup finds. Found while building a shock vector named `e`
  for the Dynare comparison.
- **Assigning to a builtin without `let` silently destroyed it**:
  `sin = 4`, or `pi = 3` inside a loop or a function, overwrote the
  standard library's own slot, which `clear` could not bring back. The
  standard library is shadowed, never assigned: this is now an error
  that says to write `let pi = ...`.

### Notes
- Scope: one constraint (two regimes). Two constraints make four
  regimes; the backward recursion is the same, the guess is a pair of
  sequences, and it is not written.
- The piecewise-linear solution is certainty-equivalent between
  regimes: agents expect no further shocks, so there is no
  precautionary behaviour ahead of the constraint. That is the
  method's own limit, and Dynare's.
- tests/77_occbin.test (31 cases), nine more in 74_robust.test.

## 0.1.32 — the power operator joins the tower; ordschur

### Added
- **`ordschur(s, select)` reorders a Schur form** (owner's request; the
  residue of 0.1.31). Given `s = {U, T}` from schur it returns
  `{U, T, k}` with the selected eigenvalues moved to the top-left of
  `T`, `k` of them, and `U*T*U'` unchanged — so the first `k` columns of
  `U` are an orthonormal basis of the selected invariant subspace.
  `select` is a logical vector over the diagonal of `T`, or a keyword:
  `"udi"` / `"udo"` (inside / outside the unit disc), `"lhp"` / `"rhp"`
  (negative / positive real part). The selected eigenvalues keep their
  order among themselves, and so do the others.
  - Built-in kernels: neighbouring diagonal blocks are exchanged one
    pair at a time. In the complex form that is a plane rotation; in
    the real form, with 1x1 and 2x2 blocks, it is LAPACK's dlaexc by
    the direct route — a small Sylvester equation gives the invariant
    subspace of the lower block, a Householder QR of it gives the
    orthogonal exchange, the exchange is tried on a copy of the two
    blocks and applied only if what must vanish does, and the 2x2
    blocks are put back in standard form. A LAPACK build calls dtrsen
    and ztrsen. Both answer the same question the same way: a stable
    partition.
  - Two eigenvalues that must pass each other and are equal to
    rounding cannot be exchanged stably; ordschur raises an error
    naming that, and never returns a form it could not complete.
  - Which eigenvalue a keyword selects is decided above the seam, from
    `T` itself, so the two backends cannot disagree about it.
  - stress/schur.cz gains 3,480 reorderings — keywords and random
    selections, real and complex forms, sizes to 30 — checked for
    reconstruction, orthogonality, shape, the count, the selected set
    and its order. Both backends pass near 1e-14.
- **Complex exponentiation.** `z^w` for a complex base or exponent was
  "not supported yet"; it is `exp(w log z)` now, principal value, with
  integer exponents of ordinary size multiplied out exactly (`(1i)^2`
  is `-1+0i` with nothing in the zero) and `0^w` given its limits.

### Changed
- **`^` is part of the complex tower** (owner: "so that (-9)^(1/3) will
  not return nan anymore"). A negative real base with a fractional
  exponent has no real value; C's pow says nan, and so did Cozy, while
  `sqrt(-4)` went complex. `^` now returns the principal value, as
  `sqrt` and `log` do: `(-9)^(1/3)` is `1.04004+1.80141i`, `(-4)^0.5`
  is exactly `2i` (the quarter turns are special-cased, so no 1e-16
  appears where a zero belongs). An integer exponent keeps a real base
  real; `cbrt` is the real cube root; nan and inf stay with pow. With
  dual numbers the case stays an error — dual and complex do not mix —
  and the message says so.

### Fixed
- **A `for` loop over an array of strings corrupted the heap**: the VM
  took the element arr_get lends for a string as if it were given, and
  released the array's own string once per pass. `for w = ["a", "b"] do
  ... end` freed both; the next use of the array read freed memory.
  Found by the sanitizer build running the new ordschur stress loop
  (`for word = ["udi", "udo", "lhp", "rhp"]`), not by any golden: no
  test had ever looped over strings.

### Notes
- tests/75_power.test (31 cases), 76_ordschur.test (27), three more in
  74_robust.test for the loop.
- Design entry 19's residue shrinks to QZ and a Sylvester solver.

## 0.1.31 — schur, and nan that behaves

### Added
- **`schur(A)` returns `{U, T}` with `A = U*T*U'`** (owner's request:
  the Schur form is what second-order DSGE solutions and Sylvester
  equations are built on, and eig's vectors are no substitute for an
  orthogonal basis). A real matrix gets the real form: `U` orthogonal,
  `T` upper triangular except for a 2-by-2 block per complex-conjugate
  pair of eigenvalues, in LAPACK's standard form (equal diagonal
  entries, off-diagonal entries of opposite sign) and exactly zero
  below. `schur(A, "complex")` gives the triangular form with the
  eigenvalues on the diagonal; a complex matrix always gets that one.
  - The built-in kernels are new (linalg_tier0.c): Householder
    reduction to Hessenberg form, Francis's double-shift QR for the
    real form and a Wilkinson-shift QR for the complex one, the
    transformations accumulated, exceptional shifts against cycling,
    and a matrix of extreme size scaled first. A LAPACK build calls
    dgees and zgees. The seam (linalg.h) gains `schur` and `schur_d`.
  - The order of the eigenvalues along `T` is the backend's and is
    documented as unspecified; the goldens (tests/73_schur.test) pin
    what every Schur form satisfies, not digits. stress/schur.cz runs
    about nine hundred matrices — dense of every size to 40, orthogonal,
    skew, cyclic, companion, graded, triangular, defective, sizes from
    1e-300 to 1e300 — through reconstruction, orthogonality, shape and
    spectrum checks; both backends pass with errors near 1e-14.
- **`"omit"` on `min`, `max` and `quantile`**, as on mean, sum, std and
  median: `max(x, "omit")`, `quantile(x, p, "omit")`.

### Fixed
- **nan is missing data and now behaves like it everywhere** (owner:
  "this is important"; design entry 15 said nan propagates, and five
  builtins did not agree):
  - `sqrt`, `log`, `log10`, `log2`, `asin`, `acos`, `acosh`, `atanh` of
    a nan returned a COMPLEX nan — and so turned a real array with one
    missing value complex (`sqrt([4.0; nan])` was `[2+0i; nani]`). The
    domain test was "in range, else complex", and nan is not in range.
    A nan now stays a real nan; a real number outside the domain goes
    complex as before.
  - `max(nan, 1)` was 1 while `max(1, nan)` was nan, and `max([1, nan,
    3])` was 3 while `max([nan, 1])` was nan: a bare comparison keeps
    whichever operand it started with. `min` and `max` — elementwise,
    over an array, along a dimension — now return nan if any operand
    is.
  - `sort([3, nan, 1])` came back unsorted: the comparison was not a
    total order. nan sorts last.
  - `median` and `quantile` of data with a nan returned an ordinary
    number picked by that broken ordering. They return nan.
  - `sign(nan)` was 0. It is nan.
- **eig took a complex matrix for Hermitian without looking at its
  diagonal**: if the off-diagonal part was Hermitian the imaginary
  parts of the diagonal were silently dropped. `eig([1+2i])` was 1;
  `eig([1+2i, 1; 1, 3-1i])` returned two real numbers.
- **eig on the built-in kernels returned all zeros for a cyclic shift**
  (a permutation matrix `[0, 1, 0; 0, 0, 1; 1, 0, 0]`): the shifted QR
  step maps such a matrix to itself, the loop ran out, and the code
  "accepted the diagonal". The iteration now takes an exceptional shift
  every tenth step, and if a block still fails to converge eig raises
  an error instead of returning numbers that are not eigenvalues.
- **Complex division overflowed past 1e154**: it computed the square of
  the divisor's modulus. `(1+1i)/1e200` was 0 and
  `(1e200+1e200i)/(2e200+1e200i)` was nan. It is Smith's algorithm
  now; dividing by a real number is exact in each part.

- **`mean(x, "omit")` leaked the filtered copy when every value was
  missing** (and any "omit" call that then raised did): the copy is now
  released on the error path too. Found by the sanitizer rite on the
  new `max(x, "omit")`.

### Changed
- **The built-in eig and schur isolate eigenvalues by permutation
  first** (the permuting half of LAPACK's balancing). A row or column
  that is zero off the diagonal marks an eigenvalue that can be read
  off; what remains is iterated. A lower-triangular matrix used to go
  through the full QR iteration, and a 34-by-34 random one — far from
  normal — came back with eigenvalues wrong in the third digit, where
  LAPACK returned its diagonal exactly. So does Cozy now; block-
  triangular matrices (a recursive model's transition matrix) gain the
  same way.
- A matrix with a nan or inf entry gives eig and schur results of nan
  by an explicit test, not by an iteration that happened to give up.

### Notes
- All four eig and division bugs were found by stress/schur.cz, whose
  spectrum check compares the eigenvalues on `T` with eig's: every
  disagreement turned out to be eig. The stress battery is worth more
  than the feature's own goldens.
- Left alone, and worth knowing: `x^y` with a negative base and a
  fractional exponent returns nan (`(-8)^(1/3)`), where `sqrt(-4)` goes
  complex. The power operator is not part of the complex tower.
- tests/72_nan.test (38 cases), 73_schur.test (37), 74_robust.test (21).

## 0.1.30 — Cozy as a library

### Added
- **`make lib` builds build/libcozy.a, and cozy.h declares the API**
  (owner's request: the SDL simulations of econ-sims were cut off from
  the dsge package; this is the bridge). embed.c is the native twin of
  wasm_api.c — one persistent session, source in as text — with what a
  C host needs on the way back: `cozy_eval` returns what the source
  printed, `cozy_ok` says whether it ran clean, and **`cozy_matrix`
  hands a numeric global over as doubles**, row-major, so a host never
  parses printed digits. `cozy_scalar` and `cozy_string` read the other
  two kinds a host wants.
- **A package can ride inside the host**: `cozy_eval` takes a whole
  file's text, so a program can carry dsge.cz as a string and need
  neither load() nor a packages directory — the way a browser build, or
  a binary run from anywhere, uses a package.
- doc/embed_example.c solves the New Keynesian model and reads P and Q
  into C; the manual's new section shows it, and tests/run_embed.sh
  (part of `make test`, under whatever BACKEND and OPTIM are in force)
  compiles and runs it together with tests/embed_test.c — 24 checks of
  the API: text out, errors flagged and survived, float, integer and
  logical arrays as doubles, complex refused, four results held at once,
  Gali's closed form read back from a model solved inside the library.

### Notes
- One session per process, not thread-safe: the same contract as the
  browser API. embed.c compiles under Emscripten too (it supplies the
  pause stub a wasm build needs), so a wasm host can link the same file.

## 0.1.29 — help, with or without quotes

### Changed
- **help(x) and help("name") now agree** (owner's objection: why
  `help("dsge")` but `help(dsge.solve)`?). The split was real — a bare
  argument is a value, a quoted one a name — but two cases fell through
  it: `help(dsge)` said only "a Record value", and `help("dsge.solve")`
  said there was no such name.
  - **help on a record lists its fields**, one line each: a function
    with the first line of its docstring (minus the "name(args): "
    lead), anything else with what it is. A record used as a namespace
    thereby has a table of contents: `help(dsge)`, `help(norm)`. Handed
    the value, help finds the global that holds that very record, so
    the lines read `dsge.solve`, not `.solve`.
  - **A dotted name is a path into a record**: `help("dsge.solve")`
    shows what `help(dsge.solve)` shows; a wrong field says which
    record lacks it.
  - **help("dsge") shows the record**, with one more line naming the
    package of the same name. A package without a record of its own
    (`help("ts")`) lists as before.
  The rule that remains: the quoted form always works; the bare form
  works when the thing is a value (a package file is not, and a
  zero-argument function would run).

### Fixed
- **help("norm") after load("dist") described the builtin norm**, not
  the record that shadows it: the lookup scanned the builtins first.
  It now takes the user's binding first, as a bare name does.

### Notes
- dsge.cz's docstrings open with a line that stands alone, since that
  line is now a row of `help(dsge)`; the packages guide shows the
  listing and tells package authors to do the same.
- help's output is multi-line, so it is pinned by manual transcripts
  (MANUAL "Help for your own functions", PACKAGES section 14), not by
  the one-line goldens.

## 0.1.28 — the manual pages in color under any PAGER

### Fixed
- **`manual` printed its colors as text** (owner's report, with the
  screenshot: `ESC[1;36mContentsESC[0m` down the page). The REPL pipes
  the rendered books to $PAGER and fell back to `less -R` only when the
  variable was unset; with a bare `PAGER=less` — the commonest setting
  there is — less was never told -R and showed every escape literally.
  The REPL now appends -R to $LESS for the pager it starts (once per
  session; the last option wins, and pagers other than less do not read
  the variable), so the manual, `manual packages`, `manual book` and
  `more on` output page in color whatever PAGER and LESS say.
- tests/run_pager.py drives ./cozy on a pty: the pager's environment
  with LESS unset and preset, and the real case, PAGER=less. It fails on
  0.1.27 in all three and is part of `make test`.

## 0.1.27 — the PDFs print their Greek

### Fixed
- **Blank characters in the three PDFs**: Latin Modern, the books'
  typeface, has no Greek letters, no Unicode super/subscripts and no
  integral, prime, ring or approximately-equal sign, so XeLaTeX printed
  86 "Missing character" warnings and left 86 blanks — pi nineteen
  times, the beta and theta of the unicode-identifier examples, the
  exponent of 10^-5. doc/pdf_glyphs.tex (passed to pandoc by `make pdfs`)
  now draws each of the 25 characters with TeX's own math and
  super/subscript machinery: no new font, the typeface unchanged, zero
  warnings. In code blocks each substitute sits in a box one character
  wide, so columns stay aligned.
- The integral and the prime needed care: unicode-math gives those two a
  math-only meaning at \begin{document}, so the header redefines them
  there — unicode-math's meaning in math mode, the text form elsewhere.

### Notes
- A character outside the 25 will still print blank and still warn;
  add a line to doc/pdf_glyphs.tex when a book starts using one.
  `make pdfs` output is the place to look (the verdict is the log).

## 0.1.26 — the playground lists every package

### Fixed
- **dsge and ts were missing from the playground's Packages pane**
  (owner's report, with the screenshot): the pane was drawn from a
  hand-written `var PKGS = [...]` in docs/index.html, last edited at
  twelve packages. The line is now GENERATED from packages/*.cz by
  tools/gen_page_pkgs.py, and `make test` runs it with --check — the
  generator pattern, applied where it was missing.
- **Unticking a package now unloads it by path** —
  `clear("packages/dsge.cz")`, not `clear("dsge")`. clear() looks for a
  variable before a package, and dsge.cz defines a record named dsge, so
  the short form removed the record and left the other thirty names
  loaded, the box still ticked. The path is unambiguous for every
  package; dsge.cz's header says the same for the prompt.

### Notes
- Verified in a headless browser: fourteen boxes; ticking dsge loads it
  and dsge.solve answers; unticking leaves no packages/dsge.cz in who.

## 0.1.25 — the dsge guide fits the page; PDFs rebuilt

### Changed
- **PACKAGES.md section 14 reflowed for print**: the three transcripts
  that ran off the PDF page are rewritten in shorter lines (the model
  record built from named pieces; two periods of responses instead of
  four; the bisected Taylor edge as a named predicate), and the
  worked-example table now uses `m` and `s` so its cells no longer
  overprint each other. Same content, every transcript re-captured.
- The indeterminacy error ends "; many stable paths" (was "...satisfy
  the model") — one line of an 80-odd column transcript.

### Fixed
- **MANUAL.pdf, BOOK.pdf and PACKAGES.pdf rebuilt** (make pdfs): they
  still carried 0.1.22's text — no dsge section, the old package list.
  The 0.1.23 and 0.1.24 rites skipped this step for want of XeLaTeX in
  the session container; `apt-get install texlive-xetex lmodern
  texlive-latex-recommended texlive-fonts-recommended` supplies it on
  Debian and Ubuntu.

## 0.1.24 — three DSGE models, live in the page

### Added
- **docs/dsge.html** (owner's request): three interactive demos of the
  dsge package, solved in the browser by the wasm interpreter on every
  slider move — nothing precomputed. (1) The stochastic growth model:
  responses to a technology shock in small multiples, with the textbook
  calibration as a grey reference, and steady-state ratios as tiles.
  (2) The three-equation New Keynesian model: responses of the gap,
  inflation and the policy rate to a policy or natural-rate shock.
  (3) Its determinacy region over the policy rule: 1,152 calls of
  `dsge.bk`, drawn a row per animation frame, with the analytic Taylor
  principle overlaid; clicking the map moves the rule in (2). An
  indeterminate rule dims the responses and says why.
- Each demo shows its equations exactly as compiled, the Cozy code that
  last ran, and its numbers as a table. Charts are inline SVG drawn by
  the page (no libraries, no network), sized one unit per CSS pixel,
  with a crosshair tooltip, keyboard reading, and light and dark themes.
- **docs/dsge-standalone.html**: the same page as one file, the bundle
  written inline — for saving, mailing, or opening from a disk.
  tools/gen_dsge_page.py generates it; `make wasm` runs the generator
  and `make test` checks the copy is current (--check).
- The playground header links to the demos; the README names them.

### Notes
- Verified in a headless browser (not part of `make test`): the page's
  first-period New Keynesian responses equal the packages guide's, and
  every map cell agrees with kappa (phi_pi - 1) + (1 - beta) phi_x > 0
  under a tilted calibration.

## 0.1.23 — dsge.cz, a mini Dynare

### Added
- **packages/dsge.cz** (owner's request): write a DSGE model the way
  Dynare's model block reads — `x(+1)`, `x(-1)`, parameters by name, one
  equation per string — and get its steady state, first-order solution,
  impulse responses, simulations, theoretical moments and variance
  decomposition. `dsge.model(spec)` compiles the equations once into a
  residual function (a small tokenizer rewrites the timing notation and
  `eval` compiles the result); `dsge.steady`, `dsge.bk` and `dsge.solve`
  take the model plus an optional record of parameter overrides, so
  calibration loops re-solve without recompiling. `dsge.irf` and
  `dsge.simulate` return records of columns (the `readtable` table
  shape).
- **A record namespace** (the namespace law, owner's choice): the public
  face is the record `dsge` — model, steady, bk, solve, irf, simulate,
  moments, vardecomp, rbc, nk — so short names like `solve` and `irf`
  never enter the workspace. The functions behind it are `dsge_*` and
  the helpers `dg_*`, ordinary globals that `keep()` must spare.
- **Exact derivatives throughout**: the steady state is damped Newton
  on `f(y, y, y, 0) = 0` and the linearisation is one dual-number pass
  per column — no step size anywhere.
- **Cyclic reduction** (Dynare's `dr = cycle_reduction`) solves
  `A P^2 + B P + C = 0`: linear solves only, so the package runs on the
  tier0 kernels and in the browser. The Blanchard-Kahn count is read
  from the solution's own eigenvalues (the roots of the factor it leaves
  behind); when no solvent is found, a shift-and-invert eigenproblem on
  the companion pencil supplies the count for the error message. Unit
  roots count as stable, as in Dynare.
- **`dsge.bk` returns the verdict as a value** ("determinate",
  "indeterminate", "explosive") instead of raising, so a determinacy
  region is something to compute: the packages guide bisects the Taylor
  principle with `fzero` over `dsge.bk(...).ok` and recovers the analytic
  edge.
- **Two ready-made models**: `dsge.rbc()` (stochastic growth) and
  `dsge.nk()` (the three-equation New Keynesian model, Gali's
  calibration).
- **Cross-checked against an independent solver**: tests/ref_dsge.py
  (SymPy derivatives, SciPy's fsolve, ordered QZ and Lyapunov solver —
  nothing shared with the package) on the growth model, Hansen's
  eight-variable model with labour, and the New Keynesian model, whose
  responses also match Gali's closed form. tests/71_dsge.test holds the
  references as closeness assertions (backend-invariant by construction)
  plus twenty-one teaching-error cases.

### Notes
- Scope is first order, one lead and one lag per variable, independent
  shocks; the errors name the way through (an auxiliary variable for
  longer leads and lags, an AR(1) variable for a lagged shock).
- Decision-rule zeros are written `0.0 - x` rather than `-x`: a negated
  zero prints as `-0`, which would make transcripts backend-dependent.
- The packages guide gains section 14 and its worked-example table
  (registered in tools/gen_package_tables.py); README and the man page
  list the package.
- Conformance edits for the longer package list: the `ls("packages")`
  transcripts in MANUAL.md and BOOK.md Problem 3.4 (whose count of names
  containing "s" goes from 7 to 8), and demo.cz regenerated from the book.

## 0.1.22 — help for every function, by the docstring law

### Added
- **Package and user functions get builtin-grade help** (owner's
  request, with the before/after transcript): the comment block
  directly above `let NAME = fn ...` is NAME's docstring. The parser
  captures it (a span into the source closures already keep), and
  help(NAME) renders signature-from-code (defaults included),
  description, provenance ("package function, 2 arguments
  (packages/finance.cz)" or "your function"), and the block's e.g.
  lines — the exact shape builtin help has.
- **Every package example is executed by the suite**: `e.g. EXPR %=
  EXPECTED` lines run after load() and must print EXPECTED
  (tests/verify_pkgdocs.py, now in make test), and the same script
  lints that every package function carries a description and an
  example (or an `internal:` block). 150 examples across the eleven
  packages, all verified; demo.cz's generator emits its own.
  tools/pkgdoc_fill.py fills `%= ?` placeholders from the interpreter.
- **help("pkg")** lists a loaded package's functions with their first
  line; **help("name")** asks by name — the way to read about a
  zero-argument function without autocalling it. data/cube.cz ships as
  the smallest demonstration; the manual and package guide state the law.

### Fixed (found by writing the examples — see LESSONS, "Documenting is
### auditing")
- **finance.cz shadowed the today and datestr builtins** (its JDN-era
  date section predated the Date kind): loading finance broke
  datestr(date(...)) and made today() return 2.46e6. The section now
  rides on the Date kind — days, dateadd (returns a Date), dow, days360
  — and datenum/daterec/datestr/today/fin_pad2 are gone. Conformance
  edit recorded: 38_finance's date pins and PACKAGES.md's finance table
  follow.
- **ts.cz shadowed the diff builtin**: its NaN-headed difference is now
  `change(x, k = 1)`.
- **hdual collapsed a 1-element array to a scalar**, so the Hessian's
  seeded pass was not indexable and minimize_newton failed in one
  dimension; it now keeps array shape like dual does. Goldens added.
- bond_* docstrings state n = YEARS to maturity, which the code and
  goldens always meant (the old header comment said periods).

## 0.1.21 — make install builds the real thing

### Fixed
- **make install built tier0 with no optimizer** (owner's catch): it
  took plain make's defaults. It now autodetects exactly as deploy.sh
  does — Darwin: Accelerate; Linux: OpenBLAS by link test; both: nlopt
  (brew prefix honored) — announces the configuration, NOTEs any
  fallback with the install command, cleans first (no cross-config
  stale objects), and honors explicit BACKEND=/OPTIM= overrides. Plain
  make stays tier0 by design. Verified: a bare make install here
  produced buildinfo() = {openblas, nlopt}; an explicit
  BACKEND=tier0 OPTIM=none install was honored.

## 0.1.20 — the browser gets NLopt, and takes the suite (audit item 7)

### Added
- **NLopt in the browser**: a vendored C subset of NLopt 2.11
  (third_party/nlopt — the C algorithms and API, StoGO/AGS omitted, a
  hand-written nlopt_config.h for wasm32) compiles into the web
  bundle. buildinfo().optim reports "nlopt" in the tab; nlmin runs
  SLSQP, L-BFGS, BOBYQA, COBYLA there; the optim package dispatches
  exactly as on the desktop; backtraces thread through the wasm NLopt
  frames. Bundle grows 1.59 -> 2.07 MB. WASM_OPTIM=none keeps the
  pure path.
- **The wasm rite — make test-wasm**: vmtest compiled to WebAssembly
  for node and the ENTIRE golden suite run through it (1161 goldens
  green; packeur's browser decline is the one native-only golden, by
  marker). The browser build is now conformance-tested on every
  release and in CI (new wasm job), not assumed. The suite found its
  first browser fact at once: BOBYQA lands identically to native to
  five digits.
- Transcript-posture fix: Problem 15.10 pinned a derivative-free
  method's landing to 1e-3 (and had honestly recorded false); the pin
  is now the invariant 1e-2 and reads true on both platforms.
- LAPACK-to-wasm remains parked with its trigger (tier0's real kernels
  already cover solve/det/matmul in the browser; eig/svd stay
  hand-rolled there).

## 0.1.19 — a citizen of the machine: install, man page, CI, pinned wasm

### Added
- **make install / uninstall** (PREFIX ?= ~/.local): the CLI, a
  cozy-workbench launcher (serves the browser UI and opens it), every
  runtime asset (packages, sample data, the docs bundle), and the man
  page. One resolution law everywhere — load(), ls(), packeur,
  readtable's data files, and the workbench's docs try the path as
  given, then beside the binary, then exe_dir()/../share/cozy — so an
  installed cozy works from any directory and a development tree
  always wins when present (verified: the installed binary ran
  load("ts"), ls("packages"), readtable("data/gdpq.csv"), and the
  full workbench from /tmp).
- **man cozy** (doc/cozy.1): synopsis, options, the language in four
  lines, package resolution, environment (COZY_PATH, COZY_PLOT_TERM,
  OPENBLAS_NUM_THREADS), files, building. --help and -h added to the
  binary.
- **CI** (.github/workflows/ci.yml, audit item 5): every push runs
  tier0 + openblas+nlopt + ASan + an install smoke on Linux AND
  accelerate+nlopt on macOS — the Mac acceptance layer mechanized;
  the charter baton's standing formality becomes a per-commit robot.
- **Pinned wasm toolchain** (tools/wasm.Dockerfile + make wasm-docker,
  audit item 6): the Ubuntu emscripten recipe frozen as an image,
  ending the per-reset re-derivation tax; image verified by its own
  sanity line at build (registry unreachable from the dev container —
  first docker build runs on an owner machine).

## 0.1.18 — the time-series workbench (entries 15+16, finished story)

### Added
- **packages/ts.cz**: lag, change, growth, movavg (same length, NaN
  heads — entry 15's "omit"/dropmissing machinery applies directly),
  hpfilter (Hodrick-Prescott by dense solve; lambda = 1600 default),
  acf/pacf (Durbin-Levinson), arfit (AR(p) least squares with
  {c, phi, sigma, resid}). Entry 13's defaults carry the API:
  lag(x) is one period, hpfilter(y) quarterly-smoothed.
- **Date ranges**: date : step-days : date now works (the entry 16
  design's weekly-sampling claim, honored at last) and produces a
  Date column.
- **Date tick labels on every plot backend** (the docketed residue):
  a Date x-axis labels its ticks by calendar — years past ~3y,
  year-month past ~4 months, full dates below — in svg, ascii, and
  gnuplot (explicit xtics).
- **Problem 15.11**: data/gdpq.csv (shipped, wasm-embedded), a holey
  dated quarterly series read, typed, growth-rated across the hole,
  "omit"-averaged, dropmissing-cleaned, HP-filtered — entries 15 and
  16 doing one workday's job in a single verified fence.
- **save() finished to its design**: Date values serialize as
  date("...") (to the second); loaded packages save as load lines
  with their members skipped (small files, current packages); in the
  browser a save also hands the viewer the file as a download.
- Conformance edit, recorded: 45_files' min-package-name-length pin
  relaxes for ts.cz; PACKAGES.md gains section 13 with an executed
  AR(1) transcript (acf decays, pacf cuts off, arfit recovers 0.6).

## 0.1.17 — errors name the whole call chain

### Added
- **Backtraces**: a runtime error now appends the closure call chain,
  innermost first — "in inner (line 1) / in middle (line 1)" — walking
  the live VM frames (and the chain of nested VMs, so errors inside
  objectives that nlmin or map re-enter keep their trace through the
  C trampolines). Captured in runtime_error itself, before any
  unwinding. Function names come from the let-binding (anonymous
  lambdas show <fn>); eight frames shown, the rest counted. The
  highest-value daily-driver item from the quality audit: one wrong
  index three closures under minimize used to report one bare line.
- strfind audit note: the audit listed it missing; the tree already
  had it (overlapping matches, [] on miss) — verified, deduplicated
  from an accidental re-add, no behavior change.

## 0.1.16 — packeur, and the heritage refresh (Neutrino 2.33.0 harvest)

### Added
- **packeur, the package picker**: a zero-argument TUI (autocalls
  bare) listing the .cz packages beside the session — arrows and j/k
  move, space toggles, Enter applies, q/ESC cancels. Checkboxes
  reflect live shelves; applying loads the newly checked through
  bi_load and clears the newly unchecked through lg_clear_shelf,
  factored out of clear("name") so both share one mechanism (the
  upstream cross-cut). Raw termios + ANSI reverse video, no ncurses.
  Headless (piped stdin): drawing is skipped, keys ride the same
  stdin, EOF cancels — tests/run_packeur.sh drives four key
  scenarios in make test (printf uses octal \033; dash does not know
  \x1b), and golden 68 pins EOF-cancel. wasm declines with a pointer
  to load() and the Packages tab.
- **Heritage refresh**: LESSONS gains the overflow-era law ("when two
  evaluation paths of the same expression disagree, one is
  confessing") and the PLAYBOOK gains the heritage-refresh rule
  itself — case law transfers with the code at every sync.
- This completes the Neutrino 2.29-2.33 reconciliation list: items
  1-8 all implemented or verified equivalent.

## 0.1.15 — load finds its packages (Neutrino 2.32.x harvest)

### Added
- **The load search path**: load("dist") now resolves bare names
  through packages/NAME, packages/NAME.cz, NAME.cz in the CWD, each
  colon-dir in $COZY_PATH (Cozy's own variable — no NEUTRINO_PATH
  transition, there is no installed base), and beside the running
  binary (readlink /proc/self/exe on Linux, _NSGetExecutablePath on
  macOS, empty in wasm). Names already ending .cz — exactly what
  ls("packages") hands out — are never double-suffixed, so
  ls("packages") ~> load works. A miss names every place searched.
- **ls exe-relative fallback**: a bare directory name that fails to
  open retries beside the binary, so ls("packages") works from
  anywhere a symlinked cozy does.
- **Tidy shelf labels**: who shows packages/dist.cz, not the absolute
  exe-dir path, from a symlinked session.
- Conformance edit, recorded: 32_load's miss pin becomes "cannot
  find" (the richer error), per the upstream note. New goldens in
  67_load_path.test; the manual gains "Where load looks"; the wasm
  teach lines say load("dist").

## 0.1.14 — tier0 learns the real fast paths (Neutrino 2.30-2.31 harvest)

### Changed
- **tier0 solve, det, and float matmul run flat real kernels** (ported
  from Neutrino v2.30.0/v2.30.1/v2.31.0): plain-double partial-pivot
  elimination with restrict row pointers replaces the promote-to-Cplx
  shims, and Float x Float matmul gets the i-k-j streaming kernel
  (C[i,:] += a_ik * B[k,:]) instead of boxing every multiply-add
  through scalar dispatch. Measured here: A*B at n=600 from the boxed
  loop's seconds to 0.10 s; solve at n=1000 to 0.04 s. Pivoting by
  fabs (== hypot(x,0)) and real division (== Smith's c_div on
  zero-imag) make results BIT-IDENTICAL — zero golden recaptures, per
  the upstream claim, now verified against 1138 goldens.
- **The chief beneficiary is the browser**: native builds already had
  these speeds through the LAPACK seam; the wasm build is tier0 by
  construction and inherits the kernels wholesale — the tab where
  quick calculations actually happen gets the 2.30-2.31 era for free.
- Parity goldens from upstream's promotion suite added (prod(1:20)
  and 2^62 stay exact Int; prod(1:25) promotes to 1.55112e+25).

## 0.1.13 — the repo stops carrying machine code

### Fixed
- **A fresh Linux clone failed to link: "arena.o: file format not
  recognized"** (owner's X1): deploy committed the tree including
  build/, so a Mac deploy had pushed Mach-O objects into git; on a
  clone, equal checkout mtimes made make skip the compile and link
  Apple code on Linux. Now: .gitignore covers build/ and the
  binaries; deploy.sh runs make clean before git add and evicts
  previously-committed artifacts (git rm --cached) — the next deploy
  from any machine heals the repository, and clone size stops
  growing by a build tree per release. Trap ledgered with its tell:
  a strange link failure means first find the object that was never
  compiled. Remedy on an already-poisoned clone: make clean.

## 0.1.12 — the probe learns where Homebrew lives

### Fixed
- **brew-installed NLopt was invisible on Apple Silicon** (owner's
  Mac: brew said "already installed", the probe said "not found"):
  Homebrew on ARM Macs installs under /opt/homebrew, which clang does
  not search by default. The Makefile now asks brew --prefix and
  carries -I/-L for it (and /usr/local for Intel Macs) through BOTH
  the probe and the build — the same treatment readline had from
  birth. deploy.sh's autodetection probe gets the identical fix, so
  a Mac deploy assembles accelerate+nlopt instead of silently noting
  the backend absent. PLAYBOOK trap extended: every darwin probe and
  its build must share the brew paths.

## 0.1.11 — the Makefile learns to speak make 3.81

### Fixed
- **make BACKEND=accelerate OPTIM=nlopt died on macOS with "invalid
  syntax in conditional"** (owner's Mac, first reunion build): Apple
  ships GNU make 3.81 (2006, GPLv3 freeze), and 3.81 treats a '#'
  inside a function invocation as a comment start — the nlopt header
  probe echoed '#include <nlopt.h>' and left its ifeq unbalanced. The
  probe now uses $(CC) -E -include nlopt.h /dev/null, which needs no
  hash character. Trap recorded in the PLAYBOOK with its general law:
  Makefile code must parse under make 3.81.
  Note the probe still fires correctly on the Mac after brew install
  nlopt; without it, the failure names that exact remedy.

## 0.1.10 — the binding-regime debt, parked by ruling

### Design
- **Docket entry 17**: the one-binding-regime cleanup (@ by name vs
  slots) is consciously deferred — an override of the charter's
  fix-from-day-one list, recorded as overrides are. Reviewed and
  ledgered: zero measurable runtime cost (hot paths are slot-bound by
  the _@e rewrite); the debt is trap surface for future binder-shaped
  features. Trigger written: the cleanup runs FIRST when any such
  feature next enters the docket, with byte-for-byte goldens as the
  acceptance bar.

## 0.1.9 — default parameter values (entry 13)

### Added
- **fn x, tol = 1e-8 -> ...** — trailing parameters may carry
  defaults, evaluated at call time, left to right, in the function's
  own scope, so a later default can reference any earlier parameter
  (fn a, b = a * 2, c = a + b -> ...). An absent argument takes the
  default; so does an explicit null, which skips a middle parameter
  while supplying a later one. Arity becomes a range everywhere: the
  <fn/1..3> display, who, and both call paths' error messages
  ("expects 1 to 2 argument(s)").
- **One earned opcode** (the desugar-first ledger stays honest):
  OP_ARGDEF slot,off — the VM pads absent arguments with null and a
  compiled prologue fills null slots from their defaults. Sections,
  elementwise-pipe rewrites, and binder desugars build lambdas
  without defaults and compile exactly as before.
- Non-trailing defaults are a parse error with a teaching message;
  a 658-program fuzz batch mixing defaults with sections, pipes, and
  higher-order calls runs ASan-clean; the manual's Functions section
  gains an executed transcript.

## 0.1.8 — dates (entry 16)

### Added
- **The Date kind, thirteenth of the family**: days since 1970-01-01
  UTC in a double, fractional time-of-day, printing as
  "2024-03-15" — so comparison, sorting, ranges, mask filtering, and
  lag-by-subtraction all worked the moment the kind existed. Strict
  dimensional algebra in the strictness-doctrine tradition:
  Date + number is a Date, Date - Date is days, anything else is a
  caught mistake ("dates: only date +- number ... are defined").
- **date("2024-03-15") / date(y, m, d), datestr, today, and the
  extractors** year/month/day/quarter/weekday (Monday = 1), all
  column-aware, on Hinnant's civil-calendar algorithms (leap day
  golden included).
- **readtable auto-types ISO date columns** (mixed columns fall back
  to strings; holes are NaN) — with entry 15, a CSV of dated, holey
  data now loads into the workday view directly: t.date is dates,
  quarter(t.date) extracts, mean(t.gdp, "omit") summarizes,
  dropmissing(t) cleans.
- Residue for the next session, recorded in the docket: plot date
  tick labels, and the time-series book problem.

## 0.1.7 — missing values, the composable way (entry 15)

### Added
- **ismissing** — NaN worn with intent on numerics, "" on strings;
  composes with mask indexing (x[!ismissing(x)] was already the skip
  idiom and remains it).
- **readtable reads NA / NaN / nan cells as NaN** (empty cells already
  did — a quiet inheritance the audit surfaced); a hole no longer
  poisons the parse.
- **dropmissing(t)** — row-wise deletion on a record of columns, the
  data-frame convention Cozy already had.
- **"omit" on mean, sum, std, and median** — one shared filter hook,
  so the one-liner works when the mask idiom is ceremony.
  No new value kind, no validity bitmaps: missing IS NaN, per entry
  15's recorded design and the data-frame lesson (the best feature
  required no features).

## 0.1.6 — entries 15 and 16: missing values and dates, designed

### Design
- **The next capability arc, designed and docketed** (owner's ruling:
  "dates + missing values is critical"): entry 15 — missing IS NaN,
  embraced, with a thin layer (ismissing, hole-tolerant readtable,
  dropmissing, "omit" reductions) and no new storage; entry 16 — a
  Date kind represented as an epoch-day double, adding display and
  strict dimensional algebra (Date - Date is days; Date * anything is
  an error) atop machinery that already works on doubles. Missing
  first, dates second; each ships with a book problem on real holey
  time-series data. Docket-only release so the designs survive the
  session.

## 0.1.5 — integer overflow becomes mathematics, not wraparound

### Changed (owner's catch: 3^84 wrapped to a misleadingly signed int
### while fzero, entering through floats, saw the truth)
- **Integer overflow now PROMOTES to float** in scalar add/sub/mul/pow
  (checked via __builtin_*_overflow) and in the int matmul fast path
  (which falls to the double path on first overflow). Ints remain
  exact within +-2^63; beyond it results become mathematics —
  f(3) = -1.19725e+40 in the REPL now agrees with what fzero always
  saw. Neutrino's LESSONS marked the Int/Float split "undecided,
  honestly"; this decides it, retiring the documented-wrap footgun.
- **Conformance edit, recorded**: the v1.0 fuzzing-campaign goldens
  that pinned wrap semantics (INT64_MAX * 2 -> -2 and kin) are
  amended to pin promotion — per the charter's provision that
  conformance goldens may be amended as recorded edits. The range
  guards and UB-safety those goldens also protect are untouched.
- The manual's Int row states the new rule.

## 0.1.4 — the binder reads as mathematics

### Added (ledger arc 4)
- **minimize[x = x0] f(x)** — the charter's own sketch of capability
  3's surface, live: for minimize, maximize, and nlmin the
  index-bound notation desugars to name(fn x -> body, x0). Every
  other callable keeps sigma's reduction meaning; the optimizer
  phrases previously always arity-erred, so the redirect changes the
  meaning of zero working programs (the chain-release tradition).
  Goldens cover both readings side by side; the manual states the
  rule. Entry 13 (default parameters) is queued as the next session's
  opening task — a language-core change owed a fresh context's full
  care.

## 0.1.3 — dgeev, and the first build-conditional transcript

### Added (ledger arcs 1-2, owner's overrides recorded as overrides)
- **Real nonsymmetric eig runs dgeev** (entry 10's last residue): the
  paired-column eigenvector format is unpacked (conjugate pairs from
  Re/Im column pairs) into the existing complex buffers, so the
  sort/phase-anchor/snap downstream stays single-path. 1.16x at n=400
  — eigenwork dominates, unlike the d-family's big wins — with
  reconstruction at 3.6e-14 and zero golden casualties.
- **Build-conditional transcripts, and Problem 15.10**: a fence tagged
  cozy-nlopt verifies only on builds carrying the backend and is
  SKIPPED WITH AN ANNOUNCEMENT elsewhere — never silently. The demo
  leaves such fences book-only. First use: least absolute deviations
  by BOBYQA — an objective with a kink at every data point, minimized
  without a derivative, landing on the sample median to 1e-3.

## 0.1.2 — deploy stops deploying with its predecessor

### Fixed
- **The v0.1.1 deploy built tier0 despite shipping autodetection**
  (owner's catch, buildinfo in hand): deploy.sh untars the new tree
  over itself, and bash keeps executing the OLD inode — so a deploy
  improvement always ran one release late. deploy.sh now re-execs
  from a temp copy of itself before touching the tree; the running
  script can never be the one being replaced. Trap recorded in the
  PLAYBOOK. Immediate remedy on any machine that deployed v0.1.1:
  make clean && make BACKEND=openblas OPTIM=nlopt (or simply run the
  next deploy — the script on disk is already the detecting one).

## 0.1.1 — deploy assembles the best machine it can find

### Changed
- **./deploy.sh now builds the fastest configuration the host
  supports, in one step** (owner's ruling): Darwin gets Accelerate;
  Linux probes for OpenBLAS by link test; both probe for nlopt.h —
  and every fallback prints a NOTE naming the exact install command
  (libopenblas-dev, libnlopt-dev, brew install nlopt). The deploy's
  own suite run uses the same detected flags, so the verdict
  certifies the binary that was actually built. Plain make is
  unchanged (tier0, zero dependencies). The wasm bundle needs no
  compilation at deploy time: it ships prebuilt in every tarball and
  deploy publishes docs/ to GitHub Pages as-is.

## 0.1.0 — the four capabilities, real

This is a milestone, not a diff. The charter named four founding
capabilities; as of this version all four are implemented, tested, and
in daily-driver shape:

- **Sparse matrices** — a first-class sparse kind with legible
  sparsity, explicit dense/sparse crossings, and iterative solvers
  that never densify (Problem 15.1 is the demo).
- **External LAPACK** — build-time backends (tier0, OpenBLAS,
  Accelerate); real inputs run real routines: solve, det, symmetric
  eig, svd, chol, and gemm, with measured speedups from 3x to 267x
  and one result-shaping path shared by every backend.
- **First-class differentiation** — dual and hyper-dual numbers as
  value kinds (exact gradients and Hessians through user code), and
  total ast(f) quotation for symbolic work in packages.
- **Optimization** — OPTIM=nlopt links NLopt behind a seam: nlmin
  (SLSQP, L-BFGS, BOBYQA, COBYLA) fed exact dual derivatives, with
  the optim package dispatching automatically and the pure augmented
  Lagrangian retained as tier0 and the browser story.

Acceptance at the milestone: 1107 goldens, 429 book transcripts, the
demo replaying all 64 problems, ASan/UBSan clean, the suite green
under both OPTIM=none and OPTIM=nlopt on two Linux machines. The one
open formality — the MacBook's accelerate+nlopt run — is recorded in
the charter baton and lands when the owner and the machine are in the
same city.

Also in this release: the manual's backends section documents
OPTIM=nlopt and the dispatch behavior; the charter carries the 0.1.0
baton.

## 0.0.62 — the missing header names its package

### Fixed
- **OPTIM=nlopt without the library died at a bare fatal error**
  (owner's Debian build; the apt package is libnlopt-dev, which
  nobody guesses from "nlopt"): the Makefile now probes for nlopt.h
  before compiling and fails with the install command for both
  Debian/Ubuntu and Homebrew. The trap-almanac class: a build flag's
  failure message must name its remedy.

## 0.0.61 — NLopt behind the seam (entry 14, steps 1-2)

### Added
- **OPTIM=nlopt build backend and the nlmin builtin**: SLSQP, L-BFGS,
  BOBYQA, COBYLA over one options record ({alg, eq, ineq, lb, ub,
  xtol, maxeval}), with Cozy's EXACT dual-number derivatives feeding
  the gradient algorithms — objective gradients and constraint
  Jacobians alike come from dual passes through the user's closures;
  no finite differences anywhere. The callback discipline from the
  docket entry is implemented: a runtime error in user code is
  trapped in the trampoline, force-stops NLopt cleanly, and re-raises
  after its frames unwind. buildinfo() gains the optim field.
- **minimize_con/maximize_con dispatch to SLSQP** when built with
  OPTIM=nlopt; the augmented Lagrangian remains the tier0 path and
  what wasm ships. Measured on the book's life-cycle problem:
  14631 iters unconverged (0.0.58) -> 0.07 s (0.0.59's tuned AL) ->
  0.00056 s with SLSQP + exact gradients. minimize_newton is NOT
  dispatched: exact hyper-dual Newton is Cozy's own jewel.
- **The suite is green under BOTH builds** — the 15.5/15.6 fences
  moved to build-invariant fixed precision per the transcript posture
  (pin invariants, not iterate tails); nlmin documented in the TSV
  (help, reference, emacs mode regenerate); buildinfo golden and
  manual transcript updated for the fourth field.
- Mac: brew install nlopt, then make BACKEND=accelerate OPTIM=nlopt.

## 0.0.60 — entry 14: the optimization backend seam, chartered

### Design
- **Docket entry 14 written and trigger FIRED** (owner's ruling after
  0.0.59's AL stall): a build-time optimization backend seam in the
  image of the linalg seam — OPTIM=nlopt, one nlmin builtin, optim.cz
  dispatching by buildinfo, tier0 pure implementations kept forever
  for wasm and conformance, and Cozy's exact dual gradients feeding
  NLopt's SLSQP/LBFGS with no finite differences anywhere. Callback
  error discipline, transcript posture (pin invariants, not
  iterates), and a five-step release ladder are in the entry. This is
  the charter's founding capability 3 arriving the chartered way:
  through a friction transcript.

## 0.0.59 — the augmented Lagrangian stops standing still

### Fixed (owner: Problem 15.5 visibly slow in the demo)
- **minimize_con burned its full budget at the exact answer**: under
  large rho the inner BFGS's gradient test is unreachable, so the
  outer loop's "viol tiny AND inner converged" gate never tripped —
  14631 iterations, converged=false, ~1.5 s of standing still. Two
  changes: convergence now also accepts constraints-satisfied plus
  iterate-stalled-between-outers (norm(x - xprev) <= 1e-10*(1+|x|)),
  and the initial penalty starts at rho=100 (was 10), pulling the
  constraint in fewer outer rounds. The life-cycle problem: 14631
  iters/1.5 s unconverged -> converged in 0.07 s. The book's 15.5
  and 15.6 fences were recaptured by execution (last-digit drift; the
  budget-residual bound honestly restated at 1e-8, which is what
  rho=100 delivers); every other golden and transcript passed
  unchanged.

## 0.0.58 — Enter advances, everywhere, under test

### Fixed (owner's third demo report — the instability ends here)
- **Plain Enter now advances the stepper in the terminal REPL too**:
  the menu promised "Enter steps" but only the workbench page mapped
  it; the REPL ignored blank lines. The REPL now sends next on a bare
  Enter whenever a section is mid-tour (globals hold demo_cursec > 0)
  — the same mapping the page applies, so the marker line is true on
  both surfaces.
- **The guided tour's menu prompt says what Enter does** ("q or Enter
  quits") — pressing Enter at the menu quit silently before, reading
  as breakage. An attempted "Enter re-shows the menu" variant is dead:
  it infinite-loops at EOF (input() returns "" forever) and cost one
  timed-out test run to learn.
- **The interaction paths are now suite-tested through the real REPL
  binary**: run_demo.sh drives Enter-stepping (demo9 + three blank
  lines -> three problems) and the guided tour (demo() -> 9 -> q)
  end to end, with timeouts. Three releases of interface churn came
  from changing behavior without a test on the behavior; the gestures
  themselves are now goldens.

## 0.0.57 — Problem 9.3, at last

### Fixed
- **Chapter 9's problems ran 9.1, 9.2, 9.9** (owner spotted it in the
  demo, which faithfully replays the book): the namespace problem was
  misnumbered at insertion in 0.0.27 — the same insertion-bug family
  as the historical two-10.6s incident, which taught the
  duplicate-numbers lint but not a GAP lint. Renumbered to 9.3
  (headers only; transcripts untouched), the full-book audit found no
  other chapter affected, and run_manual.sh now also requires
  consecutive numbering from 1 within each chapter — the demo replays
  the books, so their numbering is user-facing twice over. PDFs
  rebuilt per the 0.0.51 discipline.

## 0.0.56 — the demo interface, settled

### Fixed (owner's ruling after three releases of churn — owned)
- **One interface, both surfaces, one gesture**: demo() runs the
  guided tour (menu, pick a number, plain Enter advances via pause) —
  unchanged in the REPL since 0.0.53. In the workbench, where evals
  are one-shot HTTP and pause cannot block, the PAGE now maps a bare
  Enter to a step whenever a problem is waiting (armed by the
  "[ Enter for the next problem ]" marker) — so the gesture is
  identical: hit Enter, the next problem plays. demo3 (etc.) still
  jumps straight into a section on either surface; the menu text now
  says exactly this and nothing else. The interface churn across
  0.0.53-55 (demo(k) removed, next introduced, labels lagging) is
  owned in this entry; the lesson is the screen-is-the-spec principle
  applied to interaction: the gesture the user already knows (Enter
  advances, as in pause) beats any new word.

## 0.0.55 — the workbench speaks demo and pretty

### Fixed (owner's workbench session, three findings)
- **The workbench now steps the demo natively**: demo1..demo15 start a
  section (autocallable — type the word), and next plays one problem
  per eval — click-through, literally, one HTTP round-trip per step.
  The menu now advertises this real interface instead of the dead
  demo(k) form left over from the redesign. The generator emits the
  whole stepper, so the book remains the single source; the REPL's
  guided demo() tour is unchanged.
- **input() and pause() can no longer hang the workbench**: a one-shot
  HTTP eval reading the SERVER's stdin would block the server (and the
  browser) forever — under --workbench they now return immediately
  ("" and null). This is what made interactive demo() unusable there;
  the stepper needs neither.
- **pretty on works in the workbench** ("pretty on|off" is REPL
  frontend command sugar, absent from the server): serve.c gains a
  command layer mirroring repl.c's — pretty toggles the shared
  value-layer flag, and manual/more answer with pointers to their
  browser-native equivalents (the Docs tab; the scrollbar).

## 0.0.54 — docket entry 13: default parameter values, parked

### Design
- **Entry 13 added to the docket** (owner's ruling after the arity
  discussion): default parameter values — fn x, tol = 1e-8 -> ... —
  as the minimal extension closing the closure/builtin arity
  asymmetry. Additive syntax under the inheritance contract; design
  questions (definition- vs call-time evaluation, earlier-parameter
  references) recorded in the entry; variadics explicitly out of
  scope. Trigger written: friction transcripts — an API sprouting an
  awkward name family or null-placeholder calls. Docket-only release
  so the entry survives the session; the repository is the only
  memory the project has.

## 0.0.53 — demo() answers bare

### Fixed
- **demo() with no argument errored** (owner's catch): Cozy closures
  have fixed arity, and demo was fn(k). Redesigned better than the
  original: demo is now a ZERO-argument interactive loop — the menu
  prints, input() reads the section choice, the section plays with
  Enter advancing between problems, and control returns to the menu
  (a plays everything, q or Enter quits). Bare demo autocalls too.
  The suite pipes the a path headless; the generator emits the whole
  interface, so the book remains the single source.

## 0.0.52 — the demo becomes the book, mechanically

### Changed (owner's ruling: same structure, same examples, forever)
- **packages/demo.cz is now GENERATED from BOOK.md** by
  tools/gen_demo.py: book chapters are demo sections, problems are
  replayable steps. demo() lists the sections; demo(k) plays section
  k one problem at a time, Enter advancing; demo(0) plays everything
  (64 problems), which is what the suite runs headless. Every line
  shown is a transcript input from the book, executed live by eval —
  the "what you read is what runs" principle of the old demo, raised
  one level: now the BOOK is what you read.
- **The sync is a law with teeth**: gen_demo.py --check is wired into
  make test, so the demo cannot drift from the book — editing the
  book regenerates the demo; hand-editing the demo fails the suite.
- Session-state hygiene the replay taught: the demo maintains ans
  (eval does not) and resets format(6) at problem boundaries (book
  transcripts are fresh sessions; the demo is one long one); the two
  workspace-surgery problems (clear/keep) stay book-only by rule,
  since replaying them would destroy the demo itself.
- The old hand-written demo opened with a NEUTRINO banner — six
  releases of identity work missed a string inside a package. Hand-
  maintained parallels rot; generated ones cannot. PLAYBOOK entry.

## 0.0.51 — the documentation audit

### Fixed (owner's audit: "make sure nothing is stale — be thorough")
- **All three PDFs were 28 releases stale** (mtime Aug 9, era 0.0.22):
  make pdfs lives outside the suite by necessity (TeX), and the
  release sequence forgot it — rebuilt, and verified by EXTRACTION:
  BOOK.pdf contains Problems 15.5-15.9 (pdftotext-grepped), MANUAL.pdf
  the new type row, vignettes still embedded (pdfimages: 21). The
  discipline is now a PLAYBOOK entry naming both no-automatic-check
  derived artifacts (PDFs, wasm bundle).
- **The manual said "eleven value kinds" and omitted HDual from the
  type table** — stale since 0.0.24. Now twelve, with an HDual row
  (literals, print form, and what it is: two nilpotent directions
  whose product carries an exact second derivative — the engine under
  hess and minimize_newton).
- **ast(f) had a table row but no prose**: it now stands beside
  body(f) in the reflection paragraph, with the Taylor problem as its
  showcase pointer.
- Swept for other stale claims (kind counts, kernel counts, builtin
  counts, package counts) across MANUAL/BOOK/PACKAGES/READMEs: clean.

## 0.0.50 — five problems from the working econometrician

### Added (BOOK chapter 15, Problems 15.5-15.9, owner's brief:
### "maximal Cozy idiom"; every transcript captured by execution)
- **15.5 Life-cycle consumption**: five-period savings under a
  present-value budget — utility in sigma notation, one equality,
  maximize_con; the Euler equation (growth = βR to four digits) falls
  out rather than being imposed. Discussion carries a precedence
  lesson learned live: sigma's body extends through trailing additive
  terms, so (sum[...] ...) - W needs its parentheses — the first
  draft "converged" to a budget five times wealth.
- **15.6 Minimum variance**: the allocation solved numerically and
  checked against the closed form w* = Σ⁻¹1/1'Σ⁻¹1 to 1e-5.
- **15.7 GMM**: endogenous regressor generated, overidentified linear
  IV estimated in two steps, Hansen J ≈ 1.12 correctly unrejected.
  Design lesson from a gate: dual gradients cannot pass \, so the
  weight matrix inverts once OUTSIDE the objective — precompute what
  the parameter doesn't touch; autodiff flows through matmul.
- **15.8 Taylor by quotation**: ast quotes the typed sin, ddx
  differentiates the tree k times, show + eval read the derivative
  back at 0 — EXACT coefficients (1, -1/6, 1/120, -1/5040) — and a
  four-series ascii plot shows T1/T3/T7 against sin.
- **15.9 Probit by Newton**: the likelihood as the textbook writes it
  (sigma over observations, Φ from dist.cz), minimize_newton in five
  iterations for 600 observations, standard errors from the EXACT
  observed information inv(hess(-ℓ)) — no derivative differenced.

### Fixed
- **The transcript verifier's '#' annotation rule ate plot glyphs**:
  15.8's four-series plot uses '#' for its fourth series, and the
  verifier stripped \s+#.* from expected lines. Annotations now use
  %, symmetric on both sides (help() prints its own % examples), so
  it is a normalization rather than an expected-side rewrite.

## 0.0.49 — the hunt closes with a measurement, not a guess

### Documented
- **The workbench BLAS gap is now a documented platform cost, not an
  open bug**: the owner's instrumented sessions show a roughly fixed
  12-19 ms per-call overhead on Apple Silicon, AMORTIZING with size
  (2.1x at gemm n=1000, 1.18x at n=2000) — which falsifies the
  core-class and thread-count theories outright (both predict constant
  ratios) and survives both QoS levers (per-thread attribute, 0.0.47;
  dispatch-context entry, 0.0.48). Best remaining hypothesis is
  cold-start of Accelerate's parked pool between commands; the two
  discriminating experiments are recorded in KNOWN_LIMITATIONS, and a
  persistent warm compute thread is parked as docket entry 12 with
  those experiments as its trigger — per the house stop-rule: after
  two falsified levers, measurement and a written trigger beat a third
  guess. The terminal is the benchmarking surface.

## 0.0.48 — the eval enters through the front door of GCD

### Changed
- **Workbench evals on Darwin now enter through dispatch_sync_f on the
  USER_INTERACTIVE global queue** (plain C, no blocks runtime),
  replacing the 0.0.47 pthread worker: the owner's measurements show
  the 1.5x BLAS gap survives an explicit per-thread QoS attribute, and
  Accelerate parallelizes via GCD — whose pool QoS follows the
  DISPATCH context, the one lever not yet pulled. Falsifiable as
  before: workbench inv/gemm should match the terminal. If this lever
  also fails to move it, the remaining hypothesis is thread-COUNT
  policy, discriminated by VECLIB_MAXIMUM_THREADS=1 on both surfaces
  (documented in the changelog as the next experiment), and the gap
  becomes a documented platform cost rather than a bug hunt.

## 0.0.47 — matmul joins the fast world (entry 10, phase 3)

### Fixed
- **Matrix multiply ran the boxed interpreter loop — 12 seconds for
  A*A at n=1000** (the owner's profiling experiment found it: A*A was
  equally slow on both surfaces while inv flew, exonerating the
  scheduler and indicting the operator itself). Typed paths now:
  int*int stays exact int64 with the documented wrap; real goes
  through double buffers to dgemm (or a raw-double loop on tier0 —
  8x by de-boxing alone); complex to zgemm; dual/hyper-dual keep the
  boxed loop, whose scalar chain rules are the point. gemm rides the
  seam via the C^T = B^T A^T row-major identity, zero copies.
  Measured: OpenBLAS A*A(1000) 12.1s -> 0.045s (267x); tier0 1.49s.
- **One golden repaired on principle**: dgemm leaves -1e-17 where the
  boxed sum left +0, and round(-eps) printed -0 — the rounding family
  now canonicalizes its zero. Goldens define the language; -0 from
  round defines nothing.
- **Workbench inv gap, next instrument**: A*A parity across surfaces
  proved process scheduling innocent; each /eval now runs on a worker
  thread with explicit QOS_CLASS_USER_INTERACTIVE on Darwin, the
  strongest request the API offers for Accelerate's pool. Falsifiable
  on the owner's Mac as before.

## 0.0.46 — the Darwin rule, applied to its author

### Fixed
- **The QoS call failed to compile on macOS**: pthread_set_qos_class_
  self_np is an Apple extension, and strict _POSIX_C_SOURCE hides it —
  the exact class the 0.0.42 playbook trap documents, whose own remedy
  list ("_DARWIN_C_SOURCE alongside when BSD APIs are genuinely
  needed") the author then failed to apply one release later. serve.c
  now defines _DARWIN_C_SOURCE under __APPLE__ beside the strict
  macro; Linux unchanged, and the INADDR_LOOPBACK fallback stays
  (harmless, and it guards non-Darwin strict platforms too).

## 0.0.45 — the workbench claims a performance core

### Fixed
- **Workbench evals ran ~1.5x slower than the terminal on Apple
  Silicon, same binary, same backend** (owner's measurement: 0.042s vs
  0.028s for inv(1000), with tic/toc inside the process so HTTP is
  exonerated — and 0.042 is NOT the complex-funnel signature, so the
  real-dispatch fix stands). Cause: a process blocked on accept() reads
  as background work to the macOS scheduler and is relegated to
  efficiency cores. The server now declares QOS_CLASS_USER_INTERACTIVE
  on Darwin at startup; Linux is untouched. Untestable in this
  container — the owner's Mac remains the acceptance layer, third
  lesson in that ledger from one week of deploys.

## 0.0.44 — versions that agree with themselves

### Fixed, and owned
- **The workbench banner showed 0.0.41 on a 0.0.43 install** (owner's
  catch): the leading version belonged to the WASM BUNDLE, which the
  0.0.42 and 0.0.43 hotfix rites shipped STALE — the wasm-rebuild step
  was skipped twice while rushing Mac fixes, exactly the "stale bundle
  serves stale docs" law the rite exists to enforce. Owned in the
  ledger; the bundle is rebuilt at every bump again. The banner rewrite
  now takes the version from the native ping wholesale, so even a
  future skew shows the COMPUTING engine's number.
- **The workbench's slower inv() was a stale server process**: 0.047s
  at n=1000 is the complex-funnel signature — a pre-0.0.36 cozy
  --workbench still running from days earlier. The server's startup
  line now prints its version and backend (replacing a placeholder
  that literally said "this binary's backend"), so a stale server
  identifies itself in one glance at the terminal that started it.

## 0.0.43 — clang reads what gcc forgives

### Fixed
- **An uninitialized-bool load flagged by UBSan on the owner's Mac**
  (clang instruments what gcc folds away): two indexing paths declared
  bool rs, cs and the one-index branch silenced the unused cs with
  (void)cs — which is still an lvalue-to-rvalue LOAD of an
  indeterminate bool, and Darwin's clang found the 143 sitting there.
  Both declaration sites now initialize; behavior unchanged on every
  correct path. Second lesson from the same deploy: the Mac toolchain
  is an adversarial reviewer this Linux/gcc container cannot imitate —
  the owner's make test-asan under Apple clang is a lattice layer of
  its own.

## 0.0.42 — the Mac deploy unbroken

### Fixed
- **serve.c failed to compile on macOS** (owner's deploy transcript):
  strict _POSIX_C_SOURCE makes Darwin headers hide BSD-heritage
  symbols, and INADDR_LOOPBACK is one — glibc leaks it through, Apple
  does not, and the Linux container cannot catch what only a Mac
  header set refuses. Guarded fallback define (the loopback address is
  eternal); no behavior change anywhere. Trap recorded in PLAYBOOK:
  each new platform is an adversarial reviewer, and strict-POSIX on
  Darwin is a known interrogation technique.

## 0.0.41 — one banner, one truth

### Fixed
- **The workbench banner's version line now states the computing
  engine, not the booting module** (owner's third catch, and the right
  ruling: rewriting beats appending). When the native server is
  detected, the page rewrites "0.0.41 (wasm, built ...)" IN PLACE to
  "0.0.41 · openblas backend · native engine" in the warm accent, and
  the "packages are preloaded" line becomes the mode-neutral truth.
  On GitHub Pages / file:// nothing rewrites and the wasm line stands
  correctly. The two appended clarification lines from 0.0.39/0.0.40
  are gone — the banner itself is now honest.

## 0.0.40 — the engine line lands where eyes land

### Fixed
- **The native-engine announcement printed before the wasm banner** and
  was buried above the splash (owner's second catch: timings proved
  native OpenBLAS was computing while the visible banner still said
  wasm). Native detection resolves in milliseconds; the wasm module
  boots slower and writes its banner afterward. The announcement now
  waits for the terminal to boot, so it lands directly BELOW the
  splash in the warm accent — plus one honest clarification for native
  mode: packages are not preloaded there; the Packages tab or load(...)
  brings them in.

## 0.0.39 — the workbench names its engine

### Fixed
- **The workbench terminal claimed "(wasm)" while evals ran natively**
  (owner's catch): the banner belongs to the wasm module that boots the
  page, and the native-detection line neither named the backend nor
  stood out. /native-ping now reports "cozy <version> <backend>", and
  on detection the page prints, in the banner's warm accent: "native
  engine: v0.0.39 · openblas backend — evals run in the local cozy
  process, not wasm", plus an immediate workspace refresh. The wasm
  banner above it remains truthful about what booted the page; the
  engine line states what computes.

## 0.0.38 — entry 11: sessions stop hoarding their history

### Fixed
- **Session arena retention** (the stress suite's day-one catch, owner-
  scheduled): sessions retained every line's parse arena and source
  unconditionally — ~50 KB per eval, 110 MB peak over a 2000-eval
  session. Two coordinated changes: the environment now OWNS its
  binding names (copied at define, freed at all five drop sites), so a
  plain let no longer pins its line; and the compiler flags lines whose
  compiled output genuinely borrows source pointers — lambdas (via
  chunk->src), record literals, and the fan-out desugar's record
  emission (non-owning keys, a site the AST-level flag missed and the
  BOOK's verified transcripts caught) — with all four session hosts
  (REPL, vmtest, wasm, the workbench server) retaining arena+src only
  when flagged. Measured: 2000 closure-free evals now peak at 2.6 MB.
  The stress suite's plateau bound flips from reporting to ENFORCING —
  the acceptance criterion entry 11 wrote for itself.
- The lattice earned this one twice over: the 0.0.28 session-block
  goldens caught the env-name use-after-free within seconds of the
  first attempt, and the book harness caught the fan-out gap.

## 0.0.37 — real routines, phase 2: eig, svd, chol

### Changed
- **Symmetric eig, svd, and chol now run real LAPACK on real inputs**
  (entry 10 phase 2, owner's schedule): dsyev/dgesvd/dpotrf behind new
  eig_sym_d/svd_d/chol_d seam entries, tier0 carrying parity wrappers.
  Design choice that keeps invariance cheap: the real kernels do the
  O(n^3) work, then convert into the existing complex buffers, so every
  downstream shaping step — eigenvalue sorting, the tolerance-aware
  phase anchor, the singular-value snap, real demotion — remains
  single-path. Measured under OpenBLAS at n=400, same binary: symmetric
  eig 0.099s vs 0.342s complex (3.5x), svd 0.115s vs 0.356s (3.1x),
  chol 3.6ms; reconstruction residuals at machine precision.
- Real NONSYMMETRIC eig remains complex-funneled, recorded with its
  trigger: dgeev's paired-column eigenvector format earns its
  unpacking when a profiled hot path asks.

## 0.0.36 — real data on real routines (entry 10, phase 1)

### Changed
- **Real matrices now dispatch to real LAPACK** (owner's ruling: "run
  float on float/double matrices and complex algorithms on complex
  matrices alone — not only faster, but more accurate"): the kernel
  seam grows solve_d/det_d; OpenBLAS (and therefore Accelerate — same
  source) calls dgesv/dgetrf when both operands are real, and tier0
  carries parity wrappers. One funnel covers everything: \, /, inv,
  det, and negative matrix powers all ride mldivide. Measured on
  inv(700) under OpenBLAS, same binary, same matrix: 0.051s real path
  vs 0.097s complex-typed — 1.9x, the predicted flop ratio — with the
  result exactly real by construction (dgesv arithmetic has no
  imaginary residue to snap; the accuracy half of the ruling).
- Phase 2 recorded in the docket with triggers: dsyev/dgesvd/dpotrf
  real paths; real nonsymmetric eig stays complex-funneled until
  dgeev's paired-column format earns its unpacking.
- Full stress battery green under both backends on the new path.
- **One golden repaired for the right reason**: the poly table's worked
  example fit y = x^2 + 1, whose middle coefficient is analytically
  ZERO — the table was pinning ulp noise (complex funnel -8.3e-16,
  dgesv 6.1e-16), fragile under any backend change. The example now
  fits x^2 + x + 1: every coefficient O(1), printing-stable, verified
  byte-identical under tier0 and OpenBLAS. Goldens define the
  language; a golden pinning noise defines nothing.

## 0.0.35 — the workout: a stress tier above the rite

### Added
- **make stress** (owner's request: "give this version a proper
  workout"), heavier than make test and outside it, same law — the
  verdict is the exit code. Four tiers: a randomized, seeded PROPERTY
  BATTERY (inv/mldivide residuals, det·det(inv)=1, eig and svd
  reconstruction, transpose laws, reduction identities, at eight random
  sizes); a CALCULUS battery (dual derivatives and hyper-dual second
  derivatives against finite differences at a dozen points; Newton
  one-step on random PD quadratics against the analytic solution, BFGS
  agreeing); SPARSE at equivalence sizes against dense and cg on a
  3000-node system; and PARSER FUZZ under ASan — 400 seeded lines of
  token soup that must produce clean errors, never sanitizer hits —
  plus a 2000-eval long-session tier asserting peak RSS plateaus.
  Green under tier0 and OpenBLAS.

### Found by the new suite, on its first run
- **Session arena retention** (docket entry 11, KNOWN_LIMITATIONS): the
  long-session tier measured peak RSS climbing 8.6 -> 112.7 MB over
  2000 closure-free evals — every line's parse arena is retained for
  closure-source lifetime, unconditionally. The tier reports the growth
  with an explicit in-code waiver and flips to enforcing when the fix
  lands. A stress suite that finds a real retention cost on day one is
  a stress suite earning its keep.

### Design
- Docket entry 10 opened, trigger already fired by the owner's
  benchmark: the tier-1 complex funnel makes real inv() pay zgetrf/
  zgetri prices versus Octave's dgetrf/dgetri — a real-typed fast path
  is scheduled as the next backend session.

## 0.0.34 — the packages pane grows up: checkboxes, one truth

### Fixed
- **The packages pane's load button never worked**: its click handler
  called writeLine/scroll, which live inside the terminal IIFE — the
  same scope boundary that bit the pane's first build — so every click
  died on a silent ReferenceError. All pane wiring now goes through the
  window.nuTerm bridge that exists precisely for code outside the IIFE.

### Changed
- **Load buttons are now checkboxes whose state is DERIVED from the
  workspace** (the owner's design, and the better one): after every
  eval the pane re-reads who and ticks exactly the packages whose load
  groups exist — so a load("...") typed at the prompt ticks the box,
  and the box never lies. Ticking loads; unticking unloads via the
  group-aware clear("pkg") (verified: clears the package's names,
  leaves everything else, and the teaching hint returns for its names).
  A failed toggle reverts the box and prints the error. Simulated
  end-to-end under jsdom: load issued, state follows who both ways.

## 0.0.33 — the banner names its backend

### Changed
- **The splash's version line now includes the linalg backend** (e.g.
  "v0.0.33 · tier0 backend · built ..."), born from a real friction
  transcript: the owner benchmarked a plain `make` build on the X1 and
  read 2.6s inversions as breakage — it was tier0, the zero-dependency
  default, doing exactly what it does. The single fact that determines
  whether a session is fast is now on screen at startup; `make
  BACKEND=openblas` (or accelerate) remains the explicit opt-in, per
  the portability-first default.

## 0.0.32 — the workbench: RStudio ergonomics, Cozy engines

### Added
- **cozy --workbench [port]** (design entry 9, owner's ruling): a tiny
  localhost HTTP server — POSIX sockets, ~180 lines, zero dependencies,
  127.0.0.1 only by hard scope — serving the playground page and
  answering POST /eval through the NATIVE interpreter: Accelerate or
  OpenBLAS speed, real filesystem, persistent workspace. Verified over
  curl: stateful evals, package loads, and plot_N.svg landing for the
  plot pane (the server sets COZY_PLOT_TERM=svg).
- **The page grew panes**: Workspace (live who, refreshed after every
  eval) and Packages (the twelve packages with one-click loads) join
  Plots/Editor/Docs; eval routing is dual-engine — the page detects the
  local native server and says so in the terminal, and the embedded
  wasm engine remains the zero-install fallback for GitHub Pages and
  file://. Native plots arrive by polling GET /plots. The browser is
  the rendering surface; the compute engine is whichever is best
  available.
- tests/run_page.js extended for the async routing; both phases green.
  docs/README.md documents the workbench and its scope fence.

## 0.0.31 — quotation goes total

### Changed
- **ast(f) now quotes the whole grammar** — the v1 residue trigger
  fired on its first real encounter (the owner quoted op_dot, whose
  body uses .*): elementwise operators (emul/ediv/epow/eldiv), \ as
  ldiv, comparisons, and/or/not, all three pipes, calls of any arity
  ({op="call", f, argc, a1..aN} — single-argument named calls keep
  symb's {op=name, l} shape), indexing, field access, ranges, matrix
  literals (row/matrix lists), both transposes, if with and without
  else, let (and let..in), assignment, blocks, while/for/break/
  continue/return, nested fn (recursive, with its own params row), and
  non-constant exponents ({op="pow", l, r}; constants keep symb's n).
  Package bodies quote whole: ast(op_bt).body.op is "block".
  The validator remains as the seam for future node kinds. Nine new
  goldens; the symb integration golden unchanged.

## 0.0.30 — ast(f): the founding capability list, completed

### Added
- **ast(f) quotation** (design entry 4b, the last unbuilt item on the
  charter's capability list, by owner's schedule): a closure's body as
  a symb.cz-style record tree — {op = "add"/"sub"/"mul"/"div", l, r},
  {op = "pow", l, n} with symb's numeric exponent, {op = "const", v},
  {op = "var", name}, single-argument calls as {op = <name>, l}, unary
  minus as multiplication by -1 for symb compatibility; params exposed
  as a string row. Implementation reparses the closure's RETAINED
  SOURCE (the same store body() prints), so no AST lifetime machinery
  was needed. v1 scope is the symb expression subset; if/loops/
  indexing/multi-arg calls/non-constant exponents gate with teaching
  errors, residue trigger written.
- **The chartered payoff is a golden**: show(simp(ddx(ast(fn x -> x^2 +
  sin(x)).body))) == "((2 * x) + cos(x))" — symbolic differentiation
  of what you typed, symb.cz unmodified. tests/63_ast.test: 11 goldens.

With this, every capability on the founding list is shipped: sparse,
external LAPACK (three backends), optimization (constrained, Newton),
and first-class differentiation — duals, hyper-duals, and quotation.

## 0.0.29 — the doc table moves to a data file

### Changed
- **The 174-row builtin doc table now lives in doc/builtins.tsv** (the
  charter's second fix-from-day-one debt): plain tab-separated text —
  name, signature, description, category, help examples — with
  tools/gen_doc_table.py as THE one escaper producing doc_table.inc,
  which eval.c #includes. The escaping bug class the charter named is
  dead: nobody hand-writes C string literals for documentation again.
- **All readers read the one source**: gen_reference and gen_emacs_mode
  now parse the TSV instead of regexing eval.c — their --check passes
  byte-identically, closing the two-parsers-one-truth lesson for good
  — and gen_doc_table's own --check joins the lattice, so a TSV edit
  without regeneration refuses the suite. help() output is unchanged
  to the byte.

## 0.0.28 — session-block goldens: the charter's oldest debt, paid

### Added
- **Golden session blocks**: an input line beginning with '.. ' chains
  onto the previous case's session — lets, loads, ans, indexed
  assignment, and the seeded rng carry across the chain, so stateful
  behavior is finally golden-testable instead of hiding in the manual
  harness. The runner replays each chain's prefix into one vmtest
  process (vmtest already held one Interp across stdin — the
  fresh-session constraint lived in run.sh all along); every case still
  reports independently, error cases work mid-chain (the current line
  must add no stdout and its message must appear on stderr), and flat
  cases run byte-identically to before. tests/62_sessions.test
  demonstrates ten chained shapes. This was the first item on the
  charter's fix-from-day-one list.

## 0.0.27 — namespaces, taught where readers read

### Changed
- **The manual's namespace story grows from one sentence to the whole
  law** (owner's audit: "sufficiently described?" — honestly, no): the
  load section now covers the manifest (fields), the dynamic door
  (getfield), sibling calls through the record's own global name, and
  the law — a record namespace hides the face, never the body — with a
  pointer to the authoring convention in the packages guide.
- **BOOK gains Problem 9.9**, "A namespace is a record that grew up":
  the pattern demonstrated in four verified transcript lines, and the
  keep() trap staged deliberately in prose (the book harness pins
  stdout, so the error is narrated rather than transcribed) with the
  discussion explaining why it fires and how the tag-prefix convention
  defends against it.

## 0.0.26 — the error that teaches the load line

### Added
- **Undefined-name errors now teach package loads**, born from a real
  friction transcript: the owner typed minimize into a fresh session
  and got a bare "undefined name". The error now reads: undefined name
  'minimize' — it lives in packages/optim.cz; load("packages/optim.cz")
  first. The name -> package table (pkg_hints.h, 174 names) is
  GENERATED from packages/*.cz by tools/gen_pkg_hints.py with --check
  wired into make test, so it can never go stale — the generator
  pattern, twelfth application. Unknown names that match no package
  stay a plain error. Three goldens pin the shapes.

## 0.0.25 — Greek at last: UTF-8 identifiers

### Added
- **UTF-8 identifiers**, asked by the owner: any byte with the high bit
  set is an identifier character (start or continue), so α, β, θ, σ, λ,
  ℓ, π_hat, Δ — the whole econometrics alphabet — are ordinary names in
  variables, functions, parameters, and record fields. Two lines in the
  lexer, zero Unicode tables, and purely additive by construction:
  every such program was "unexpected character" before, so no legal
  program changes meaning. Names compare by BYTES (normalization is the
  user's concern — documented); keywords stay ASCII. Known cosmetic:
  who's column padding counts bytes, so multibyte names sit slightly
  off-grid. tests/61_unicode_idents.test pins six shapes including a
  Greek-named objective handed to minimize.

## 0.0.24 — hyper-duals: exact Hessians and true Newton

### Added
- **VAL_HDUAL + ELT_HDUAL** (entry 4a's Hessian increment, the owner's
  schedule): hyper-duals a + b*eps1 + c*eps2 + d*eps1eps2 as a fifth
  numeric rank and a dense element type — a fixed four-double immediate,
  the same architectural pattern that made dual land cleanly (the
  jet-the-Hessian-needs, not the general jet). One chain-rule helper
  (hd_chain with f, f', f'') serves every unary kernel; the macro
  families each gained a second-derivative expression. sizeof(Value)
  grows 32 -> 40; the setjmp-copy assert's bound moves with a recorded
  rationale (boxing would put refcount churn in every arithmetic op).
- **Builtins** hdual(x, s1, s2[, s12]) (elementwise with scalar
  broadcast — hdual(x, e_i, e_j) seeds two directions at once),
  hdualval, hdual12 — accessors total on plain numbers.
- **hess(f)** in autodiff.cz: the exact Hessian, one pass per index
  pair, symmetry filled. **minimize_newton / maximize_newton** in
  optim.cz: true Newton on exact derivatives with Levenberg damping;
  on a positive-definite quadratic the first step lands on the minimum
  — golden-pinned at iters == 1, the method's signature. Rosenbrock:
  21 iterations to the exact [1; 1].
- tests/60_hessian.test: 22 goldens, equalities throughout.

### Promotion law (extended, gated everywhere)
- int/float lift into hyper-dual; **hyper-dual mixes with neither
  complex nor dual** (seeding both directions is what hdual's two
  slots are for) — arithmetic, comparisons, literals, index-assign,
  sparse, and every linalg/norm/binary-kernel gate extended.
- gamma/lgamma refuse hyper-duals: their second derivative needs
  trigamma, not implemented — recorded docket residue with trigger.

## 0.0.23 — entry 7 reviewed; the rite gains a lint

### Design (entry 7: namespaces — the last unreviewed docket item)
- **Review conducted by execution, every claim re-verified in Cozy**:
  sibling recursion through a record's own global name works (late
  binding); getfield is the dynamic door (landed 0.0.6, satisfying the
  entry's one open condition); who's load groups arrived intact from
  upstream 2.28 (packages/optim.cz 11 names — clutter solved
  orthogonally, as the baton predicted); and the pack-then-prune trap
  reproduced verbatim — keep() of a record of optimizer faces killed
  the first call on the helpers the record hid. The design stands:
  records are the module system, no new kind.
- **Ruling recorded** (same logic as the entry's own anti-decision):
  the three instrument packages — autodiff, optim, sparselin — are
  grandfathered flat. Short daily-typed faces (d, grad, minimize, cg)
  are the feature; helpers are already tag-prefixed (ad_, op_, sl_).
  Record namespaces are the recommendation for future large-API
  packages.
- **The namespace law is now written where authors read**: PACKAGES.md
  "Writing your own" carries the pattern, the late-binding law, the
  helper-prefix convention, and the trap — "a record namespace hides
  the face, never the body." (The section also no longer claims the
  language has four packages.)

### Added
- **Release lint** (charter fix-from-day-one debt, paid):
  tools/check_release.py refuses the suite when CHANGELOG.md lacks an
  entry for version.h's version — wired into make test, python-only so
  it can never be environment-gated into a dead guard, and verified to
  FIRE before being trusted (run against the stale state first, per
  the 0.0.17 lesson).

## 0.0.22 — the owner's vignettes

### Changed
- **BOOK.md carries the owner's new vignette set**: a title-page plate
  and twenty chapter/appendix illustrations (chapters 1-14, appendices
  A-F), replacing the vin*.png placeholders; references carry alt text;
  the 14th file's "ifiom" typo corrected to "idiom" on import; PNGs
  losslessly optimized (34.3 -> 28.7 MB). Chapter 15 and Appendix G
  have no plates yet — flagged for the owner. Tarball and BOOK.pdf grow
  accordingly (~30 MB each; the art is the payload).
- **BOOK.pdf now genuinely embeds the art** (--resource-path resolves
  vignettes/ under docs/), verified by pdfimages: 21 images.
- **make pdfs**: all three books from one target, exit codes bare.

### Fixed, and owned
- **The 0.0.18 "PDFs rebuilt" claim was false**: lmodern.sty had been
  removed as collateral of the emscripten apt work, pandoc failed on
  every run — silently, behind > /dev/null — and releases 0.0.18-0.0.21
  shipped the Aug-8 Neutrino-era PDFs under a changelog saying
  otherwise. Caught at 0.0.22 by mtime; lmodern restored; all three
  PDFs truly rebuilt and image-verified. Ledgered in LESSONS.md as a
  second, self-inflicted occurrence of the grep-that-hid-the-verdict
  class, with the audit habit recorded: after "regenerated X", stat X.

## 0.0.21 — one word, warmly: the nancyj splash

### Changed
- **The splash is now just "Cozy"**, set in figlet's nancyj — the
  Cooper Black of ASCII fonts: fat, round, and unmistakably 1970s
  (owner's call: simplify, one word, seventies-cozy lettering). The
  hearth scene retires after one release; the wordmark, tagline, and
  version line share one left margin. Same face everywhere: REPL
  (color and plain), the web page's banner(), and both logos.
- print_banner rebuilt wholesale from a generated template rather than
  patched — the third banner edit in three releases had made the
  function regex-hostile; whole-function replacement is the durable
  editing strategy for generated-art code.

### Fixed
- **GitHub Pages instructions restored to docs/README.md** — the
  0.0.20 rewrite dropped the "Enabling Pages" section, and the owner
  hit exactly the failure it prevented: Pages enabled with the default
  root folder renders README.md as the site (no root index.html). The
  fix is Settings -> Pages -> branch main, folder /docs; now
  documented again, with the failure mode named.

## 0.0.20 — the trace sweep: the codebase speaks Cozy

### Changed
- **Systematic sweep of every Neutrino trace outside heritage and
  history**, prompted by the owner catching "Neutrino builtins" in the
  help header. Fixed: the help header itself; every C source and header
  file banner comment (~20 files); the --sample program's title;
  demo.cz's header and prompt; every package header ("for Neutrino" ->
  "for Cozy"); cozy-mode.el's docstrings, group, and URL (which still
  pointed at micomrkaic/Neutrino); docs/README.md (rewritten — it
  documented neutrino.js at the old Pages URL); .gitattributes (mapped
  the extinct .nu extension; now maps .cz); the Makefile and test-runner
  comments; run_dis.sh's NEUTRINO env override (now COZY).
- **The wasm API is now cozy_init/cozy_eval/cozy_version** (was nu_*),
  renamed in wasm_api.c, the Makefile export list, and index.html's
  call sites together; the page's internal module global is window.COZY
  (was NU) and the stream/pause latch globals are __cozy* (were __nu*).
  Bundle rebuilt; the renamed API is verified end to end by the page
  test against the real bundle.
- **Golden test data de-Neutrinoed** (conformance edits, recorded):
  the strings suite now exercises "cozy language" (same coverage:
  concatenation, indexing, end-arithmetic, case, containment — with
  the pleasing accident that s[1] + s[6:9] spells "clang"), and the
  records suite's sample name is "cozy". 1046 goldens green.
- **tests/run_page.js exercised for real for the first time in this
  container** (jsdom installed from the allowlisted npm registry): its
  stub still mocked window.Neutrino and _nu_* — the jsdom-gated cousin
  of 0.0.17's dead-guard lesson — and phase 2 caught a genuine
  sequencing bug during this work (bundle exporting _nu_* while the
  page called _cozy_*). Fixed and green against the real bundle.

Deliberate lineage survives on purpose: heritage/ is Neutrino's own
literature; CHANGELOG history is history; and prose that says
"inherited from Neutrino" says something true.

## 0.0.19 — the hearth: a new splash

### Changed
- **The banner is now a sleeping cat by the fire** — the owner's call:
  the mug read as tea, and TEA is the owner's econometrics package; a
  cat asleep at the hearth is coziness without the collision. Same
  scene everywhere: the REPL banner (color and plain branches, cat in
  grey, flames warm, log in ember), both logos (brand/ and docs/), and
  the web page's banner(), which — found during this work — was still
  drawing NEUTRINO in ASCII art: the 0.0.18 identity pass caught
  strings, not artwork. The page's tagline is also corrected ("a small
  functional array language" -> "a heavier numerical language, warmly
  held").
- **The wordmark is now figlet-standard**: the owner's eye caught the
  misalignment — the hand-drawn z carried a stray | (| (_) |/ /|) and
  row five doubled a slash (\___//___|). The glyphs are taken from
  figlet's standard font verbatim and the composed banner was verified
  by rendering, not by squinting at source.
- Version/tagline indentation aligned; wasm bundle rebuilt so the
  browser reports 0.0.19.

## 0.0.18 — the documentation becomes Cozy's own

### Changed
- **Full identity-and-accuracy pass over every document**, prompted by the
  owner: the manual, book, packages guide, README, and the served web
  page all titled and spoke as Neutrino, and some claims were actively
  wrong — NEUTRINO_PLOT_TERM/`_OUT` (renamed at 0.0.7), `./neutrino`,
  `~/.neutrino_history`, "nine value kinds", "frozen at 2.x", nine
  packages. Everything now states Cozy's truth: eleven value kinds
  (Dual and Sparse in the type table), COZY_ env vars, cozy binaries
  and history, twelve packages, active development under the charter.
  Deliberate lineage mentions remain (the oscillation pun is retired
  with a nod). The eval doc row and mode-line name are fixed at their
  generator sources.
- **README rewritten for Cozy**: capabilities (duals, sparse, three
  backends with the measured eig timings), status, the twelve packages,
  build matrix including BACKEND= and wasm targets, and a sample
  session captured by execution — including dualeps(dual(3,1)^2) = 6.
- **New logos**: brand/logo.png and docs/logo.png now render Cozy's own
  REPL banner (the steaming mug, warm on navy); the old assets spelled
  Neutrino, including the one GitHub Pages served. index.html identity
  updated (title, og tags, header, book titles, GitHub link).
- **All three PDFs rebuilt** from the current markdown (they predated
  even the rename).

### Added
- **BOOK chapter 15, "The Cozy instruments"**: four problems with
  verified transcripts — a sparse Laplacian solved by cg without
  densifying; exact derivatives (machine vs hand derivative agreeing
  digit for digit, the Rosenbrock gradient exactly zero at the
  minimum); a constrained portfolio (eq + ineq via the augmented
  Lagrangian); and the estimation idiom (closure factories, NLLS
  recovering truth from noise, the GMM/MLE generalization in prose).
  BOOK transcripts: 358 -> 381, all captured by execution.
- Manual: Dual and Sparse rows in the value-kind table; contents entry
  for the dual-numbers section.

## 0.0.17 — the guard behind the wrong gate

### Fixed
- **The emacs-mode drift check now runs in every environment**: it is
  pure python but sat behind the "is emacs installed" gate, so it was
  dead in the emacs-less dev container from birth — a 0.0.12 hand edit
  to cozy-mode.el (the exact drift the generator exists to prevent)
  shipped through four green suites until the owner's X1, which has
  emacs, caught it. The gate now covers only the emacs-batch smoke
  test. Ledgered: a guard that only runs where a tool happens to be
  installed certifies everywhere else.
- **gen_emacs_mode uses gen_reference's exact full-row regex**: its
  looser four-field pattern matched a { "y", "m", ... } unit-key array
  in datestr's implementation, so the editor list carried a phantom
  builtin named y and the two generators reported different counts
  (172 vs 171) from the same table. One table, one regex, one truth:
  171 builtins, everywhere.
- editors/cozy-mode.el regenerated by the (now trustworthy) generator.

## 0.0.16 — the Accelerate acceptance: two findings, both fixed

### Fixed
- **Eigenvector phase anchor is now tolerance-aware** (eval.c): the
  "largest entry real > 0" convention selected its anchor by strict
  comparison, so vectors with tied component magnitudes (any 2-state
  Markov stationary problem) let last-ulp noise choose — differently
  per backend, found by the owner's Accelerate run. The anchor is now
  the FIRST entry within 1e-12 relative of maximal: deterministic on
  tier0, OpenBLAS, and Accelerate. Same class and same medicine as
  0.0.11's conjugate-pair sort. One BOOK transcript recaptured to the
  canonical sign.
- **The Fourier chapters no longer pin architecture-dependent noise**:
  displayed ~1e-16 coefficients (x86 libm dust that ARM rounds
  differently) are now chopped by a zap helper defined in the
  transcripts — the spectra display as the exact patterns the
  mathematics says, identically on every platform, and the "floats
  saying zero" teaching moved into prose where it belongs. Ledgered in
  LESSONS.md: platform-dependent output is the time-dependent-golden
  class wearing a new coat.

### Verified
- Full suite green under tier0 and OpenBLAS in-session; the Accelerate
  verdict on the owner's MacBook is the acceptance for this release
  (expected: 1046 + 625 all green, exit 0). Benchmarks from the Mac,
  recorded: inv(rand(400)) 0.031s, eig(rand(300)) 0.088s — Accelerate
  beats our OpenBLAS eig timing by 1.5x; tier0 by 234x.

## 0.0.15 — the Accelerate backend (charter sentence, completed)

### Added
- **BACKEND=accelerate**: the charter's performance clause names it —
  "build-time LAPACK backends; Accelerate on macOS" — and the increment
  is exactly what the seam promised: linalg_openblas.c travels
  UNCHANGED, because Accelerate exports the same Fortran LAPACK symbols
  under the LP64 interface (32-bit ints, matching the declared
  externs). One name macro (COZY_LAPACK_NAME) and one Makefile branch
  (-framework Accelerate); buildinfo().backend reports "accelerate".

### Verification status (recorded honestly)
- tier0 and openblas: full suite green in-session, both backends, as
  always. accelerate: this container cannot execute macOS, so the
  acceptance run is the owner's — `make BACKEND=accelerate test` on
  the MacBook is the verdict, per the lattice's top layer. The goldens
  never pin a backend name (cross-tier law since 0.0.5), so a green
  run there certifies without edits.

## 0.0.14 — the browser catches up: wasm bundle rebuilt

### Changed
- **docs/cozy.js rebuilt** after ten releases of recorded staleness
  (since 0.0.4): the browser now carries sparse matrices, dual numbers,
  autodiff.cz, optim.cz, the .cz package extension, all five books at
  current text, and the cozyPlot hook — verified by execution under
  node: dualeps(dual(3,1)^2) = 6 and the Cobb-Douglas constrained
  maximum [1.8; 2.8] run inside the bundle.
- **EXPORT_NAME Neutrino -> Cozy** (the last machine-name rename
  residue, waiting on exactly this rebuild); docs/index.html updated.
- **make wasm-ubuntu**: the container recipe as a target — clang-15's
  four C23 shims plus NODE_PATH — so the wasm build is a session
  capability again, exactly as it was in the Neutrino era. The full
  apt/dpkg path is recorded in PLAYBOOK ("The Ubuntu emscripten
  recipe").

### Added
- Design docket entry 8: tier-1 optimization backend (NLopt), parked
  as WHEN, not if, by the owner's ruling — with the design sketch,
  the per-evaluation-callback caveat, license diligence note, and two
  written triggers.

## 0.0.13 — optimization: the capability stack completes

### Added
- **packages/optim.cz** (design entry 3, one release after its blocker
  fell): `minimize(f, x0)` / `maximize(f, x0)` — BFGS with an
  inverse-Hessian update and Armijo backtracking on autodiff's exact
  gradients, returning {x, fx, iters, converged}. Maximization is
  negation, shipped as a first-class name. `minimize_box` /
  `maximize_box(f, x0, lb, ub)` by gradient projection. `minimize_con`
  / `maximize_con(f, x0, cons)` for general constraints by augmented
  Lagrangian, cons = {eq, ineq} (either or both; record reflection
  checks which) — and the inner solver IS minimize: solvers as
  packages, composing with themselves. The AL's max(0, mu + rho g) is
  dual-differentiable one-sided at the kink, so the same autodiff
  machinery drives the constrained case with no special code.
- tests/59_optim.test: invariant asserts only (convergence flags,
  residual norms, known optima within tolerance). No linalg kernel is
  involved anywhere in the package, so the goldens are backend-
  invariant by construction. The chartered use case is a golden: the
  Cobb-Douglas budget maximum lands on the analytic (a m / p, b m / q).
- The pipeline that proves the thesis: Rosenbrock from (-1.2, 1) to
  [1; 1], and a constrained utility maximum, with no hand-written
  derivative or Lagrangian algebra anywhere in user code.

### Design
- Function form now; the `minimize[x = x0]` binder syntax is PARKED in
  the docket as pure desugar onto this core, with a written trigger —
  desugar first, syntax is earned. Entries 1-4a of the founding
  docket are now all shipped or reviewed.

## 0.0.12 — dual numbers: derivatives become language values

### Added
- **VAL_DUAL + ELT_DUAL** (design entry 4a, scoped by the owner's ruling
  that multivariate minimization drives everything): dual scalars a+b*eps
  with eps^2 = 0 as a fifth numeric rank, AND dual as a dense element
  type — because grad over array arguments IS the deliverable. The
  funnel architecture paid off completely: scalar_arith_k's rank-3 case
  makes every elementwise op, matmul, kron, dot, trace, and reduction
  flow duals with zero changes to those functions.
- **Chain rules across the whole kernel library**: sin, cos, tan, exp,
  log, sqrt, cbrt, the inverse and hyperbolic families, log2/log10,
  gamma/lgamma (via digamma), erf/erfc; pow with the exact integer rule
  and exp·log for real exponents; abs -> sign (one-sided at the kink,
  sign(0) = 0); floor/ceil/round/trunc/sign -> derivative exactly 0.
- **Builtins** dual(a, b) (elementwise; dual(x, seed) seeds a
  direction), dualval(x), dualeps(x) — the accessors TOTAL on plain
  numbers so constant branches differentiate to 0.
- **packages/autodiff.cz**: d(f) and grad(f). The engine is one line:
  d = fn f -> fn x -> dualeps(f(dual(x, 1))). grad seeds e_i per
  component in x's own shape. The Rosenbrock gradient vanishes at
  [1; 1] in the packages guide, no hand-written derivative anywhere.
  Entry 3 (optimization) is now unblocked.
- tests/58_autodiff.test: every derivative assert is EQUALITY — dual
  arithmetic is exact, so the goldens are too.

### Promotion law (stated once, gated everywhere)
- int/float lift into dual (eps = 0). **Dual and complex do not mix** —
  a recorded rejection (duals replace complex-step differentiation);
  arithmetic, comparisons, matrix literals, and index-assignment all
  gate with a teaching error naming dualval. Sparse and dual do not
  meet. Dense linalg kernels (eig/svd/\/det/lu/qr/chol), norm, and the
  real binary kernels (atan2/hypot/mod/rem) gate rather than silently
  drop the derivative — every refusal names the differentiable route.
- Comparisons read the VALUE PART: conditionals inside differentiated
  functions take the branch the values take.

### Fixed
- **value_retain's positional immediacy test** (`kind >= VAL_STRING`)
  dereferenced the new immediate kind's doubles as a pointer; replaced
  with an explicit kind_is_heap switch. Ledgered in LESSONS.md: range
  tests over append-only enums break at the end, where appends land.

## 0.0.11 — tier-1: the seam pays off

### Added
- **linalg_openblas.c** — the LinalgKernels table answered by LAPACK
  (OpenBLAS): solve->zgesv, det->zgetrf, eig_herm->zheev,
  eig_gen->zgeev, svd->zgesvd, chol->zpotrf. `make BACKEND=openblas`;
  eval.c unchanged, exactly as the 0.0.5 seam promised. Row/column-
  major marshalling lives in the backend; det exploits det(A)=det(A^T)
  to skip its transpose entirely.
- **Measured** (benchmarks beat adjectives): inv(rand(400)) 0.142s ->
  0.028s (5x); eig(rand(300)) 20.6s -> 0.131s (158x).

### Changed
- **Backend-invariance conventions in eval.c** (the screen is the spec;
  ordering and display are language law, not backend accident): (1)
  eigenvalue components within 1e-12 relative of zero snap to exact
  zero before the pair sort — zgeev's 2.8e-17 noise neither prints nor
  reorders; (2) singular values below 1e-12 of s[0] snap to zero; (3)
  the eigenpair sort treats real parts equal within tolerance as equal
  (a conjugate pair's 2±1e-16 no longer flips order with the backend's
  rounding). All three use the 1e-12 relative rule that already decided
  eigenvalue realness. tier0 output is bit-identical before and after.

### Verified
- The conformance suite as backend-equivalence harness, for real: all
  990 goldens AND all 606 verified transcripts pass byte-identically
  under BOTH backends. Four goldens initially failed under openblas —
  every one traced to the noise/ordering class above and fixed in the
  language layer, never by weakening a golden.

## 0.0.10 — packages speak .cz

### Changed
- **The package extension is .cz** (was .nu, the Neutrino residue kept
  deliberately at 0.0.7 and unkept deliberately now, by owner decision).
  20 files renamed (packages/, tests/dis/, tests/data/), 42 files
  edited: every load()/ls()/save() string in goldens, books, doc-table
  examples, test harnesses, generators, and the emacs mode's
  auto-mode-alist. load() itself never had extension logic — filenames
  are strings — so the language changed not at all.
- **Conformance edits, recorded per the charter**: inherited goldens
  and transcripts naming package files were amended (.nu -> .cz). These
  pin environmental facts, not semantics — the same amendable class as
  version strings and the exact package list. "Every Neutrino program
  is a valid Cozy program" survives: no grammar, builtin, or meaning
  changed; a Neutrino script calling load("dist.nu") needs its file
  renamed, nothing else.
- Fixed in passing: the emacs mode header still read "Editing support
  for Neutrino" — a straggler from the 0.0.7 rename.
- Deliberate keep: heritage/ verbatim, changelog history, and the
  charter's lineage prose ("symb.nu-style") — true statements about
  Neutrino, whose files were .nu.

## 0.0.9 — sparse linear algebra, the designed way

### Added
- **packages/sparselin.nu**: `cg(A, b)` (conjugate gradient, SPD solve
  -> {x, iters, relres}) and `powerit(A)` / `powerit_from(A, x0)`
  (dominant eigenpair by power iteration with Rayleigh estimate) — pure
  Cozy on the founding kernel S * v, per entry 1's law that solvers are
  packages. Goldens assert invariants only: residuals, known spectra
  (the path Laplacian's 2 + sqrt(2)), CG's finite termination (3x3 in
  3), never iteration internals.
- **Teaching gates on the dense kernels**: eig/svd/chol/det/lu/qr on a
  sparse argument now name the way through (sparselin.nu, or
  f(dense(S)) if it fits) via one central gate in the to_cplx
  marshaller; inv's gate also explains why sparse inverses are usually
  unwanted (they are dense). Fixed in passing: inv and det on sparse
  previously produced misleading "expected a square matrix" rejections.
- Suite: 990 goldens (976 + 14).

### Notes
- The 200x200 sprandn+CG transcript in PACKAGES.md is the trigger
  workload entry 1 originally waited for, now solved without forming a
  dense matrix — the founding-kernel scope validated.
## 0.0.8 — sparse lands (entry 1 core, owner-triggered)

### Added
- **The sparse value kind**: SpObj (CSR; float/complex), a separate kind
  so every builtin that does not know sparse rejects it by type — the
  strings-retrofit mechanism applied at the foundation. Print form and
  who legibility per the ratified design (`sparse RxC, nnz = N` +
  triplet lines, capped).
- **The promotion law, live**: S+S, S-S, S.*S, k*S, S/k, -S, S' stay
  sparse (exact cancellation drops entries; k=0 empties); S+scalar,
  mixed dense, S==S, S\b, S*S gate with teaching errors naming
  dense(S) or the iterative path. All in one sparse_binop above the
  math, mirroring the linalg seam split (sparse.c owns CSR, eval.c
  owns dims, messages, and the law).
- **The founding kernel**: sparse-matvec (S * dense column), complex-
  aware. CG-class solvers are now writable as packages.
- **Constructors**: sparse(A), sparse(i, j, v, m, n) (1-based,
  duplicates summed, zeros dropped), dense(S), nnz (sparse and dense),
  speye(n), and — the owner's additions — sprand/sprandn(m, n, d),
  drawing distinct positions from the reproducible session RNG.
  Their goldens assert nnz/dims/bounds, never values: the sampling
  stream is an implementation detail, not a contract.
- Scalar reads S[i, j] (in-bounds, strict); slice reads are recorded
  docket residue with their own trigger.
- Suite: 976 goldens (947 + 29); the new kind is invisible to all 947
  inherited ones by construction.

### Process
- Entry 1's trigger was overridden by the owner; the override is
  recorded in the docket per the parked-design law.

## 0.0.7 — the rename (neutrino baggage, once and for all)

### Changed
- **Every name the machine uses is now cozy.** The rename rule: machine
  names change, lineage prose stays. Renamed: deploy.sh's tarball path
  (cozy/version.h — the reference that broke the 0.0.6 deploy) and usage;
  COZY_VERSION/COZY_BUILT and every include guard (NEUTRINO_*_H ->
  COZY_*_H); env vars COZY_PLOT_TERM/COZY_PLOT_OUT/COZY_MANUAL (C and
  every test harness together); the transcript prompt in all three books
  and the verifier's prefix (the correlated pair changed atomically —
  947 goldens and 597 re-executed transcripts arbitrate); editors/
  cozy-mode.el with cozy- symbols throughout and run-cozy; docs/cozy.js
  and the page; the readline app name; /usr/local/share/cozy; workspace
  save headers; usage strings; truthful re-chosen doc examples
  (upper("cozy") %= "COZY" and friends — executed claims, so blind
  substitution was not an option).
- **Module.cozyPlot** replaces the wasm plot hook; docs/index.html
  defines the old name as an alias until the wasm bundle rebuild (the
  bundle is prebuilt and still calls the old hook — remove the alias
  after the next emcc build). The browser editor's localStorage key
  also renamed; old drafts are orphaned, acceptable at 0.0.x.

### Kept, deliberately
- The `.nu` extension and load("x.nu"): inherited language surface,
  referenced by conformance goldens — renaming it would break the
  machine-checked "every Neutrino program is a valid Cozy program"
  invariant. If ever revisited, it goes through the docket.
- heritage/ verbatim (the frozen record), changelog history, and every
  true lineage statement in comments and books.
- nrt.h: inert residue, nothing couples to it; recorded here so the
  keep is a choice, not an oversight.

## 0.0.6 — the userland-unblocking pair

### Added
- **`strfind(s, pat)`** — every 1-based start position of pat in s
  (overlapping counted), [] if none: the one genuine string-extraction
  gap from heritage/KNOWN_LIMITATIONS.md, chartered "fix from day one".
  Pattern-directed slicing is now indexing, not a character scan.
- **Record reflection (design entry 5)**: `getfield(r, name)` (dynamic
  read, strict error on missing — mirroring literal access) and
  `setfield(r, name, v)` (a NEW record, field replaced in place or
  appended; the source record untouched). Construction is the {} fold,
  per the entry's repair note — no parallel-array constructor, which
  would require the heterogeneous container entry 6 rejects. Generic
  record map/merge, k=v parsing, and serialization round-trips now
  live in userland. Ownership law inside: a reflection-built record
  strdups every key and sets owns_keys — the field name arrives as a
  refcounted string whose bytes do not outlive it, and owns_keys is
  record-wide, so mixed borrowed/owned keys would free source pointers.
- **Sparse design ratified (entry 1, 2026-08-08)**: separate value kind,
  the zero-preserving promotion law, reads-yes/writes-no indexing,
  triplet print form, builtins-only surface, matvec as the sole founding
  kernel with CG-class solvers as packages. Four rejections recorded;
  the seam question sub-parked; the implementation trigger unchanged.
- Suite: 947 goldens (930 + 17), 143 + 101 + 353 verified transcripts.

## 0.0.5 — the dispatch seam

### Added
- **The LAPACK dispatch seam (design entry 2), cut while cheapest.** New
  `linalg.h` / `linalg_tier0.c`: one `LinalgKernels` table — solve, det,
  eig_herm, eig_gen, svd, chol — operating on raw buffers with status-code
  failures; eval.c's six shells now marshal, dispatch through
  `cozy_linalg()`, and keep every error message and observable convention
  (the Hermitian test, eigenpair ordering, the general path's phase rule)
  above the seam. The hand-rolled kernels moved verbatim; `inv` still
  routes through solve, matching its future dgesv mapping. QR/lstsq stay
  in eval.c until a tier-1 backend gives the table a reason to widen.
- **`make BACKEND=tier0`** — the build-time backend switch. Only tier0
  exists; a future `linalg_accelerate.c`/`linalg_openblas.c` is a new
  Makefile branch and zero eval.c changes. The tier0 file also rides the
  wasm bundle (tier 2) until a CLAPACK build earns its way in.
- **`buildinfo()`** -> {backend, version, built}: the introspection entry 2
  declares non-negotiable. Six goldens (tests/53_buildinfo.test) assert
  structure and the version cross-check only — never the backend string,
  never the timestamp — so the conformance suite stays a backend-
  equivalence harness by law.

### Fixed
- **The unguarded reference generator (ledgered in LESSONS.md).**
  tools/gen_reference.py had no --check mode and nothing ran it in make
  test: a doc-table edit without regeneration would have shipped a stale
  builtin reference under a green suite — found when this release's
  buildinfo row needed the manual regenerated by hand. Now: --check wired
  into the test target, proven to fire red on a corrupted cell before
  being trusted.
- Suite: 930 goldens (924 + 6), 139 + 101 + 353 verified transcripts,
  ASan clean at -O1 including the new translation unit. Deferred to an
  emcc machine: the wasm rebuild (docs/neutrino.js still carries 0.0.4).

## 0.0.4 — re-sync at Neutrino 2.28.0: the full harvest

### Inherited
- Everything through Neutrino v2.28.0, notably: the invisible-alias whof
  fix and autocall explainer (2.19.3); systematic format modes —
  format("fixed"/"sci"/"auto", d) — with the five money problems
  recaptured in fixed-decimals (2.20.x); the golden-section integrator
  launch that survives symmetric-zero traps, found by the Fourier
  fan-out, plus Problem 10.6 (2.21.0); mean(mask) joining its reduction
  family (2.22.0); Appendix G "Two languages, five problems" with both
  fairness audits baked in (2.23.x); the demo tour rebuilt on eval —
  single-source honesty — with pause() pacing (2.24.0) and real browser
  waiting via Asyncify (2.26.0); the Fourier synthesis pair 10.7/10.8
  — a corner smooths, a jump rings (2.25.x); who's load groups — 
  packages collapse to shelves (2.27.0); and clear("package") unloading
  a shelf whole (2.28.0). 924 goldens, 136 + 101 + 353 verified
  transcripts, versioned-tarball delivery law.
- Cozy's own soul carries forward unchanged: CHARTER, the seven-entry
  design docket (design/DESIGN_NOTES.md), the mug banner, cozy> prompt,
  .cozy_history, and the heritage/ mirrors refreshed to current law.
- Prior cozy release notes preserved in COZY_CHANGELOG_HISTORY.md.


---

*Neutrino lineage below (inherited changelog):*

## 0.0.3 — the namespace law

### Added
- **Design entry 7: records are the module system.** No module kind, no
  import syntax — package namespaces are records plus the reflection
  pair, with dist.nu as the production precedent. The entry records the
  interpreter-verified law that shapes it: globals resolve at call time,
  so pack-then-prune breaks packages (helpers stay global; hide them by
  convention), while the same late binding grants free mutual recursion
  through the record's own name. Neutrino itself stays flat-plus-
  subrecords by explicit anti-decision (transcript churn buys nothing).

## 0.0.2 — the re-sync

### Added
- **Everything Neutrino learned since the fork.** Cozy 0.0.1 froze at
  Neutrino 2.13.1; this release re-syncs to 2.19.2, inheriting by the
  conformance contract: the symb parser and textbook printer with
  tofun/ffun/dfun (string in, function out), the demo tour package,
  elseif/eval/names/input/pause (the five owner-sanctioned additions —
  eval("r." + name) is the reflection wall's first door), the lit svg
  legend, the vignette plates and og-card, the two-workstation deploy
  (merge -s ours), and the PLAYBOOK's verdict law. 905 goldens, 159
  builtins, 113 + 99 + 318 verified transcripts — all green under the
  Cozy name before any Cozy-original code exists.
- **strfind remains the recorded string gap** (indexing and slicing were
  inherited all along); the reflection pair getfield/setfield remains
  design entry 5, with eval as the interim read-half.

## 0.0.1 — the fork

### Added
- **Cozy exists.** The full Neutrino 2.13.1 tree forked under the Cozy
  name, per the charter's founding task: binary renamed (cozy), REPL
  prompt (cozy> ), a new banner (the mug — the machine that handles the
  particles gently), --version, history file (.cozy_history), and the
  workbench page retitled. Version 0.0.1.
- **The founding documents merged into the repository**: CHARTER.md at
  the root, design/DESIGN_NOTES.md (six designs: sparse, LAPACK backend
  tiers, optimization, the jet family, record reflection, the type
  inventory — every one carrying a Neutrino friction receipt), and
  heritage/ (PLAYBOOK, LESSONS, KNOWN_LIMITATIONS, the Neutrino README).
- **Conformance inherited whole**: the complete golden suite (895),
  the three verified books (105 + 92 + 304 transcripts), doclint, the
  generators, ASan — all green under the Cozy name before any new code.
  Deliberately unrenamed: NEUTRINO_* environment variables and the
  version.h macro names (lift compatibility; a recorded task), and every
  heritage document verbatim.
