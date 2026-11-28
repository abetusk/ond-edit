<!-- SPDX-License-Identifier: CC0-1.0 (see LICENSE) -->

# ond-edit

Optimal global alignment (edit distance with an alignment) of two byte
strings, with a cost for every pair, insertion and deletion of characters,
in **C**, **Python** and **JavaScript**.

The running time grows with the alignment cost rather than with the
product of the lengths: two 10-million-character strings that differ in
0.01% of positions align in 0.1 s.  Memory stays linear in the input
length in every case.  When the strings are far apart the running time is
quadratic; the default mode is designed to stay within about twice the
plain DP there (1.9× measured on independent random strings).

- Per-character costs: a table for every (A-character, B-character) pair,
  and per-character insertion and deletion costs, from a command-line flag
  or a cost file.  Negative costs (similarity scores) are allowed.
- Cost plus a full alignment, as CIGAR, an operation string, or text rows.
- One algorithm, three implementations with identical output, a library
  API and a command-line program in each language.
- No dependencies beyond a C99 compiler, Python 3.8 or Node 18.

## AI disclosure

Nearly the entirety of the work for this project was done by Claude (Opus 5.5).

## Quick start

```
make                       # builds c/ondedit and c/libondedit.a
c/ondedit -s kitten sitting -p
```

```
cost 3
cigar 1X3=1X1=1I

A kitten-
  .|||.|
B sitting
```

The same in the other languages, with a per-character cost table:

```
python3 python/ondedit.py -c examples/costs/dna.txt examples/data/a.txt examples/data/b.txt
node js/cli.js            -c examples/costs/dna.txt examples/data/a.txt examples/data/b.txt
```

As a library:

```python
import ondedit                                   # python/ondedit.py
c = ondedit.Costs()
c.apply_line("sub a e 0")                        # pairing a with e is free
cost, ops, stats = ondedit.align("grape", "grepe", c)
print(cost, ondedit.cigar("grape", "grepe", ops))   # 0 2=1X2=
```

```js
var ondedit = require("./js/ondedit.js");        // or <script src="js/ondedit.js">
var r = ondedit.align("kitten", "sitting");
console.log(r.cost, ondedit.cigar("kitten", "sitting", r.ops));   // 3 1X3=1X1=1I
```

`js/ondedit.js` also works as a plain `<script>` in a web page (it defines
`ondedit`; see [examples/web/example.html](examples/web/example.html)), and
`js/ondedit.mjs` is the same code as an ES module.

```c
#include "ondedit.h"                             /* cc -Ic prog.c c/ondedit.c */
ond_costs *c = malloc(sizeof(ond_costs));
ond_costs_default(c);
ond_align(a, n, b, m, c, OND_AUTO, &cost, &ops, &nops, NULL, err, sizeof(err));
```

[docs/API.md](docs/API.md) documents the command line, the cost language,
and the C, Python and JavaScript APIs, with complete examples from
[examples/](examples/).

## How it works

![furthest points](docs/figures/wavefront.svg)

The cost table is first rewritten so that every insertion and deletion
costs the same, without changing which alignments are optimal.  Then, for
each cost, only the furthest point reached on each diagonal of the edit
graph is kept, and runs of equal characters are passed for free, in the
manner of Ukkonen (1985) and Myers (1986).  When the table has one match
cost, one larger substitution cost and one insert and one delete cost
(Levenshtein, for example), cells are visited in order of cost so far plus
least remaining cost, which for strings of equal length skips
about half of them.  The alignment is recovered in linear space by
recording where the optimal path crosses a checkpoint and splitting there
(Powell, Allison, Dix 1999).  Tables where the rewriting cannot make equal
characters free use banded DP with band doubling instead, when all pair
costs are at least 0 and all insert and delete costs at least 1; otherwise
the general furthest-point engine runs.

[docs/ALGORITHM.md](docs/ALGORITHM.md) describes each step against the
code that carries it out, with figures drawn from real runs.

## Performance

C, Levenshtein costs, one core:

| n | difference | cost | distance | alignment | peak memory |
|---|---|---|---|---|---|
| 10^6 | 0.1% | 961 | 0.01 s | 0.02 s | 5 MB |
| 10^6 | 1% | 9162 | 0.57 s | 1.34 s | 6 MB |
| 10^7 | 0.1% | 9403 | 0.84 s | 1.93 s | 32 MB |

The plain DP takes 16 s at n = 10^5.  On the unit-cost inputs measured,
the C program is faster than the reference checkpointing implementation
of Powell and uses up to 4× less memory.
[docs/PERFORMANCE.md](docs/PERFORMANCE.md) has the full measurements,
including Python and JavaScript.

## Testing

```
make test         # about 20 s on the development machine
make test-long    # adds larger randomized runs, several minutes
```

[test/run_tests.sh](test/run_tests.sh) runs:

- unit tests in each language over shared fixtures
  ([test/cases.tsv](test/cases.tsv)), whose expected costs come from a
  separate plain DP ([test/reference.py](test/reference.py));
- the three command-line programs on every fixture, which must print
  identical output, and the examples against their recorded output;
- randomized comparisons of every engine against the plain DP in C
  ([test/ctest.c](test/ctest.c)): random, mutated, periodic and
  homopolymer strings under scalar, per-pair, per-character, negative and
  zero-cost tables;
- randomized cases on which C, Python and JavaScript must print identical
  costs and alignments ([test/cross.py](test/cross.py));
- the furthest-point method without the reduction on the input where it
  fails ([test/counterexample.py](test/counterexample.py));
- checks that every documentation link into the code still points at what
  it names, and that every source file carries its license tag (data
  files, recorded outputs and PNG figures are exempt).

Every alignment is also re-costed against the original table inside
`align` before it is returned.

## Repository layout

| path | contents |
|---|---|
| [c/](c/) | `ondedit.h`, `ondedit.c` (library), `main.c` (command line) |
| [python/ondedit.py](python/ondedit.py) | Python library and command line |
| [js/](js/) | `ondedit.js` (plain script: `require`, `<script>` or AMD), `ondedit.mjs` (ES module, generated by `make_esm.js`), `cli.js` (Node command line) |
| [examples/](examples/) | cost tables, example programs (C, Python, JS with `require` and `import`, a web page), CLI examples, expected output |
| [docs/](docs/) | algorithm, API, performance; `src/` holds the sources of these pages, `figures/` the figures and the script that draws them |
| [test/](test/) | test suite |

`make docs` redraws the figures and regenerates `docs/*.md` from
`docs/src/`.  It needs matplotlib.

## Limitations

- Costs are integers in [-10^9, 10^9].  In JavaScript, (n + m) × max |cost|
  must stay below about 2^48.
- Strings are bytes.  A UTF-8 character outside ASCII counts as several
  bytes.
- The method's correctness for per-pair tables is tested extensively, not
  proved; [docs/ALGORITHM.md](docs/ALGORITHM.md#9-what-is-not-established)
  lists what is not established.

## License

[CC0 1.0 Universal](LICENSE): dedicated to the public domain.  Each source
file carries an SPDX tag; the data files in `examples/data/` and the
recorded outputs `examples/*.expected` are covered by the same dedication.
