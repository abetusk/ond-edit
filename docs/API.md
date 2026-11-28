<!-- SPDX-License-Identifier: CC0-1.0 (see LICENSE).  Generated from docs/src/API.md by docs/tools/build_docs.py; edit that file instead. -->

# API and command line

The same functionality is available from C, Python and JavaScript, and as a
command-line program in each language.  All three give the same costs and
the same alignments for the same input.

- [Cost language](#cost-language)
- [Command line](#command-line)
- [C](#c)
- [Python](#python)
- [JavaScript](#javascript)
- [Statistics](#statistics)

## Concepts

A is the source string, B the target; both are byte strings.  An
alignment is a string of operations:

| op | meaning | cost |
|---|---|---|
| `M` | pair A[x] with B[y] (equal or not) | `sub[A[x]][B[y]]` |
| `D` | delete A[x] | `del[A[x]]` |
| `I` | insert B[y] | `ins[B[y]]` |

`cigar` turns it into run-length form over `=` (equal pair), `X` (unequal
pair), `I`, `D`; `rows` into three text rows.  Costs are integers in
[-10^9, 10^9].  The default costs are Levenshtein: pairs of equal bytes 0,
every other pair, insert and delete 1.

Engines (see [ALGORITHM.md](ALGORITHM.md)): `auto` (default), `wave`,
`band`, `dp`.  `auto` chooses; `dp` is the plain quadratic reference and
aligns at most 2^24 grid points.

## Cost language

One rule per line; later lines override earlier ones.

| line | sets |
|---|---|
| `match V` | every pair of equal characters |
| `match X V` | the pair X,X |
| `sub V` | every pair of different characters |
| `sub X Y V` | A-character X paired with B-character Y |
| `ins V` | inserting any character |
| `ins X V` | inserting X |
| `del V` | deleting any character |
| `del X V` | deleting X |

A character is one byte (`a`) or `0x` and two hex digits (`0x20` for a
space).  A token starting with `#` begins a comment, so the byte `#` is
written `0x23`.  Example, [examples/costs/dna.txt](../examples/costs/dna.txt):

```
# DNA-like table: transitions cheaper than transversions,
# per-character insertion and deletion costs.
#
match 0
sub 3
sub A G 1
sub G A 1
sub C T 1
sub T C 1
ins 2
del 2
ins A 3
del A 3
ins G 1
```

More tables: [examples/costs/](../examples/costs/) (Levenshtein,
insert/delete only, a similarity score, case-insensitive).

## Command line

```
c/ondedit                 [options] A B     (build with make)
python3 python/ondedit.py [options] A B
node js/cli.js            [options] A B
```

| option | effect |
|---|---|
| `-s` | A and B are the strings themselves (default: names of files, read as raw bytes) |
| `-c FILE` | apply the cost lines in FILE |
| `-t LINE` | apply one cost line |
| `--match V`, `--sub V`, `--ins V`, `--del V` | the one-value cost lines |
| `-d` | cost only |
| `-p` | also print the alignment as rows |
| `-e ENGINE` | `auto`, `wave`, `band` or `dp` |
| `-v` | engine and work counters on stderr |
| `-h` | help |

Cost options apply in the order given.  Output is `cost N`, then (without
`-d`) `cigar ...`, then (with `-p`) the rows.  Exit status: 0 on success, 2
for a usage error (bad option, bad cost line, unreadable file), 1 when the
alignment fails (for example `-e band` on a table with negative pair
costs).  A file's trailing newline is part of its string.

These commands and their output come from
[examples/cli.sh](../examples/cli.sh), which the tests run against all
three programs:

```
$ ondedit -s kitten sitting -p
cost 3
cigar 1X3=1X1=1I

A kitten-
  .|||.| 
B sitting


$ ondedit -s kitten sitting -d -c examples/costs/indel-only.txt
cost 5

$ ondedit -s 'Hello World' 'hELLO wORLD' -c examples/costs/case-insensitive.txt
cost 0
cigar 5X1=5X

$ ondedit -s GATTACA GCATGCA -c examples/costs/similarity.txt
cost -5
cigar 1=2X1=1X2=

$ ondedit -c examples/costs/dna.txt examples/data/a.txt examples/data/b.txt -p
cost 7
cigar 7=1X7=1D7=1I5=

A ACGTTGCAAGTCCTAGGCTAACG-TTAGC
  |||||||.||||||| ||||||| |||||
B ACGTTGCTAGTCCTA-GCTAACGTTTAGC


$ ondedit -s ACGT AGGT -t 'sub C G 0'
cost 0
cigar 1=1X2=

$ ondedit -s 'a b' a_b -t 'sub 0x20 _ 0'
cost 0
cigar 1=1X1=
```

## C

Header [c/ondedit.h](../c/ondedit.h); build the library with `make`
(`c/libondedit.a`) or compile `c/ondedit.c` with your program.  C99, no
dependencies.

```
cc -O2 -Ic -o myprog myprog.c c/ondedit.c
cc -O2 -Ic -o myprog myprog.c c/libondedit.a
```

`ond_costs_line`, `ond_costs_file`, `ond_distance` and `ond_align` return 0
on success and -1 on failure, with a message in `err[0..errlen)` (pass NULL
to ignore it); the table says what the others return.  Strings returned through
pointers are allocated with `malloc` and freed by the caller.  `ond_costs`
holds 256 × 256 + 512 costs (about 0.5 MB), so allocate it on the heap.

| declaration | use |
|---|---|
| [`ond_costs`](../c/ondedit.h#L29-L33) | the cost table: `sub[a][b]`, `ins[b]`, `del[a]` |
| [`ond_costs_default`](../c/ondedit.h#L54-L54) | fill with Levenshtein costs (no return value) |
| [`ond_costs_line`](../c/ondedit.h#L59-L59) | apply one cost line |
| [`ond_costs_file`](../c/ondedit.h#L60-L60) | apply every line of a file |
| [`ond_distance`](../c/ondedit.h#L67-L71) | optimal cost only |
| [`ond_align`](../c/ondedit.h#L76-L80) | optimal cost and alignment; `*ops` is a `malloc`'d array of `*nops` characters over `M`, `D`, `I` (not NUL-terminated) |
| [`ond_ops_cost`](../c/ondedit.h#L85-L87) | returns the cost of an operation string; `*ok` is 0 if it does not consume exactly A and B |
| [`ond_cigar`](../c/ondedit.h#L91-L92) | returns a `malloc`'d run-length CIGAR string, NULL when out of memory |
| [`ond_rows`](../c/ondedit.h#L98-L99) | returns the alignment as `malloc`'d rows, `width` columns per block, NULL when out of memory |
| [`ond_engine_name`](../c/ondedit.h#L62-L62), [`ond_engine_parse`](../c/ondedit.h#L63-L63) | engine names `auto`, `wave`, `band`, `dp` (and `trivial`, reported in statistics) to and from `OND_AUTO`, `OND_WAVE`, `OND_BAND`, `OND_DP`; `ond_engine_parse` returns -1 for an unknown name |

Example, [examples/c/example.c](../examples/c/example.c):

```c
// Library use from C: Levenshtein costs, then a per-character DNA table.
//
//   cc -O2 -I../../c -o example example.c ../../c/ondedit.c
//

#include "ondedit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int show(const char *A, const char *B, const ond_costs *c) {
  const unsigned char *a = (const unsigned char *)A, *b = (const unsigned char *)B;
  ond_i64    n = (ond_i64)strlen(A), m = (ond_i64)strlen(B), cost, nops;
  char       err[256], *ops, *cig, *rw;
  ond_stats  st;

  if (ond_align(a, n, b, m, c, OND_AUTO, &cost, &ops, &nops, &st, err, sizeof(err)) < 0) {
    fprintf(stderr, "%s\n", err);
    return -1;
  }
  cig = ond_cigar(a, b, ops, nops);
  rw  = ond_rows(a, b, ops, nops, 60);
  printf("%s -> %s\n", A, B);
  printf("engine %s%s\n", ond_engine_name(st.engine), ( st.dense ? "-dense" : "" ));
  printf("cost %lld\ncigar %s\n%s", (long long)cost, cig, rw);
  free(cig);
  free(rw);
  free(ops);
  return 0;
}

int main(void) {
  ond_costs  *c = (ond_costs *)malloc(sizeof(ond_costs));
  char        err[256];
  const char *dna[] = {
    "match 0", "sub 3",
    "sub A G 1", "sub G A 1", "sub C T 1", "sub T C 1",
    "ins 2", "del 2", "ins A 3", "del A 3", "ins G 1"
  };
  size_t i;

  if (!c) { return 1; }
  ond_costs_default(c);
  if (show("kitten", "sitting", c) < 0) { return 1; }

  for (i = 0; i < (sizeof(dna) / sizeof(dna[0])); i++) {
    if (ond_costs_line(c, dna[i], err, sizeof(err)) < 0) { fprintf(stderr, "%s\n", err); return 1; }
  }
  if (show("GATTACAGATTACA", "GACTATAGGATTCA", c) < 0) { return 1; }
  free(c);
  return 0;
}
```

## Python

Module [python/ondedit.py](../python/ondedit.py), Python 3.8 or later, no
dependencies.  Put `python/` on the path, or install it with
`pip install .` from the repository root (this also installs an
`ondedit-py` command).

Strings may be `bytes`, `bytearray` or `str`; a `str` is encoded as UTF-8,
so a non-ASCII character counts as several bytes.

| name | use |
|---|---|
| `Costs()` | Levenshtein costs; attributes `sub` (flat list, `sub[a*256 + b]`), `ins`, `dele` (lists of 256) |
| `Costs.apply_line(line)`, `apply_text(text)`, `apply_file(path)` | cost lines; raise `OndError` (with the line number for text and files); `apply_file` raises `OSError` for a file it cannot open |
| `distance(a, b, costs=None, engine="auto")` | `(cost, stats)` |
| `align(a, b, costs=None, engine="auto")` | `(cost, ops, stats)`, `ops` a `str` over `M`, `D`, `I` |
| `ops_cost(a, b, costs, ops)` | the cost of `ops`, or `None` if it does not consume exactly A and B |
| `cigar(a, b, ops)` | run-length CIGAR string |
| `rows(a, b, ops, width=60)` | the alignment as rows |
| `ENGINES`, `OndError` | engine names; the exception for bad input |

Example, [examples/python/example.py](../examples/python/example.py):

```python
#!/usr/bin/env python3
#
# Library use from Python: Levenshtein costs, then a per-character DNA
# table.  Run from the repository root or anywhere:
#
#   python3 examples/python/example.py
#

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python"))
import ondedit


def show(A, B, c):
  cost, ops, st = ondedit.align(A, B, c)
  print("%s -> %s" % (A, B))
  print("engine %s%s" % (st.engine, ( "-dense" if st.dense else "" )))
  print("cost %d" % cost)
  print("cigar %s" % ondedit.cigar(A, B, ops))
  sys.stdout.write(ondedit.rows(A, B, ops))


c = ondedit.Costs()
show("kitten", "sitting", c)

c.apply_text("""
match 0
sub 3
sub A G 1
sub G A 1
sub C T 1
sub T C 1
ins 2
del 2
ins A 3
del A 3
ins G 1
""")
show("GATTACAGATTACA", "GACTATAGGATTCA", c)
```

## JavaScript

[js/ondedit.js](../js/ondedit.js) is a plain script with no dependencies
that loads three ways:

```js
var ondedit = require("./js/ondedit.js");         // Node
```

```html
<script src="js/ondedit.js"></script>            <!-- browser: defines ondedit -->
```

```js
define(["ondedit"], function (ondedit) { });     // AMD loaders
```

[js/ondedit.mjs](../js/ondedit.mjs) is the same code as an ES module
(`import * as ondedit from "./js/ondedit.mjs"`), generated from
`ondedit.js` by [js/make_esm.js](../js/make_esm.js) (`make esm`); the tests
fail if it is out of date.  [js/cli.js](../js/cli.js) is the Node command
line.  The code uses `const`, `let`, classes and `TextEncoder`, so it needs
a browser from about 2017 on (not Internet Explorer), or Node 18 or later.

Strings may be `Uint8Array` (a Node `Buffer` works) or JS strings; a JS
string is encoded as UTF-8.  `bytes(s)` makes a `Uint8Array` with one byte
per UTF-16 unit instead (Latin-1).  Costs are JS numbers: an input is
refused when (n + m + 1) × max |cost| could exceed 2^48, which keeps every
sum exact.

| name | use |
|---|---|
| `new Costs()` | Levenshtein costs; `sub` (`Float64Array`, `sub[a*256 + b]`), `ins`, `del` |
| `costs.applyLine(line)`, `applyText(text, name)` | cost lines (Latin-1 strings); throw `OndError` (with the line number for text) |
| `distance(a, b, costs, engine = "auto")` | `{ cost, stats }` |
| `align(a, b, costs, engine = "auto")` | `{ cost, ops, stats }`, `ops` a string over `M`, `D`, `I` |
| `opsCost(a, b, costs, ops)` | the cost of `ops`, or `null` |
| `cigar(a, b, ops)` | run-length CIGAR string |
| `rows(a, b, ops, width = 60)` | the alignment as rows |
| `bytes(s, utf8)` | Latin-1 (or UTF-8) bytes of a JS string |
| `ENGINES`, `OndError` | engine names; the error class for bad input |

Example, [examples/js/example.js](../examples/js/example.js)
([examples/js/example.mjs](../examples/js/example.mjs) is the same with
`import`):

```js
// Library use from JavaScript with require (Node): Levenshtein costs, then
// a per-character DNA table.  examples/js/example.mjs is the same program
// with import.
//
//   node examples/js/example.js
//

var ondedit = require("../../js/ondedit.js");

function show(A, B, c) {
  var r = ondedit.align(A, B, c);
  process.stdout.write(A + " -> " + B + "\n");
  process.stdout.write("engine " + r.stats.engine + ( r.stats.dense ? "-dense" : "" ) + "\n");
  process.stdout.write("cost " + r.cost + "\n");
  process.stdout.write("cigar " + ondedit.cigar(A, B, r.ops) + "\n");
  process.stdout.write(ondedit.rows(A, B, r.ops));
}

var c = new ondedit.Costs();
show("kitten", "sitting", c);

c.applyText([
  "match 0",
  "sub 3",
  "sub A G 1",
  "sub G A 1",
  "sub C T 1",
  "sub T C 1",
  "ins 2",
  "del 2",
  "ins A 3",
  "del A 3",
  "ins G 1"
].join("\n"));
show("GATTACAGATTACA", "GACTATAGGATTCA", c);
```

In a web page, [examples/web/example.html](../examples/web/example.html)
loads `js/ondedit.js` with a script tag and runs the same program, plus a
form for aligning your own strings; open it directly from disk.

The example programs print the same text:

```
kitten -> sitting
engine wave-dense
cost 3
cigar 1X3=1X1=1I
A kitten-
  .|||.| 
B sitting

GATTACAGATTACA -> GACTATAGGATTCA
engine band
cost 6
cigar 2=1X2=1X1=1I4=1D2=
A GATTACA-GATTACA
  ||.||.| |||| ||
B GACTATAGGATT-CA
```

## Statistics

`stats` (C `ond_stats`) describes the work done; it does not affect the
result.

| C | Python | JS | meaning |
|---|---|---|---|
| `engine` | `engine` | `engine` | engine used: `wave`, `band`, `dp` or `trivial` |
| `dense` | `dense` | `dense` | the wave engine used its dense form |
| `fallback` | `fallback` | `fallback` | `auto` gave up on the wave engine and ran the plain DP |
| `reduced_cost` | `reduced_cost` | `reducedCost` | optimal cost in reduced units (wave engine) |
| `levels` | `levels` | `levels` | wave engine: levels processed (for the dense engine, f levels including empty ones); 0 for the band engine |
| `entries` | `entries` | `entries` | furthest points processed |
| `cells` | `cells` | `cells` | DP cells computed |
| `band_passes` | `band_passes` | `bandPasses` | band-doubling passes |
