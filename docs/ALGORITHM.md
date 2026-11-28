<!-- SPDX-License-Identifier: CC0-1.0 (see LICENSE).  Generated from docs/src/ALGORITHM.md by docs/tools/build_docs.py; edit that file instead. -->

# Algorithms

This document describes what [c/ondedit.c](../c/ondedit.c) does, function
by function.  Each mechanism described links to the function or line that
implements it; section 8 (bounds) is derived from those descriptions.  The Python and JavaScript ports have the same control flow
and produce the same output (see [Testing](../README.md#testing)); their
function names are listed at the end.

The figures are drawn by
[docs/figures/make_figures.py](figures/make_figures.py) from real runs of the
Python port, through its tracing hook `_trace`.  `make docs` redraws them
and regenerates the links in this file from the current sources;
`test/check_docs.py` fails if a link no longer points at the code it names
or a reference was left unexpanded.

## Terms

| term | meaning |
|---|---|
| A, B | the two byte strings; A is the source, B the target |
| n, m, N | the lengths of A and B, and N = n + m |
| point (x, y) | x characters of A and y characters of B consumed |
| step | from (x, y): right to (x+1, y) deletes A[x]; down to (x, y+1) inserts B[y]; diagonally to (x+1, y+1) pairs A[x] with B[y] |
| alignment | a path of steps from (0, 0) to (n, m); its cost is the sum of its step costs |
| diagonal k | the points with x - y = k; a pair step stays on its diagonal, a delete moves to k + 1, an insert to k - 1 |
| kend | n - m, the diagonal of the end point (n, m) |
| reduced costs | the cost table after the reduction of section 2: pair costs w(a,b) >= 0 (the largest is wmax), one insert/delete cost g >= 1 |
| level s | a reduced cost value |
| S | the optimal reduced cost (sections 4, 5 and 8) |
| furthest point | for a diagonal k and a cost s, the point with the largest x on k that a path of cost s reaches |
| slide | moving down a diagonal over pairs of reduced cost 0 (for most tables: equal characters), which costs nothing |
| reach[k] | the largest x reached on diagonal k so far |
| f | s + g · \|k - kend\|: the cost so far plus the least cost still needed to get from diagonal k to kend |
| checkpoint | a column or cost that every path crosses; recording where the optimal path crosses it splits the problem in two |
| band | the diagonals klo <= k <= khi |

![edit graph](figures/editgraph.svg)

*Figure 1.  The grid of points for A = GATTACA (right) and B = GCATTAC
(down).  The small number at each point is the cost of the cheapest path
from (0,0) to it, from the separate reference DP
[test/reference.py](../test/reference.py).  Grey diagonal segments are
pair steps between equal characters.  Red is the alignment `ondedit.align`
returns.  Dotted lines are diagonals k = -2 ... 2.*

## 1. Cost table and operations

The table is [`ond_costs`](../c/ondedit.h#L29-L33): `sub[a][b]` for pairing byte a of A with
byte b of B, `ins[b]`, `del[a]`, all 64-bit integers.
[`ond_costs_default`](../c/ondedit.c#L44-L51) fills it with Levenshtein costs (pairs of equal
bytes 0, everything else 1).  [`ond_costs_line`](../c/ondedit.c#L82-L160) applies one line of the
cost language (documented in [API.md](API.md#cost-language)); it accepts
values in [-10^9, 10^9] ([`parse_value`](../c/ondedit.c#L70-L80)) and a character as one byte or
`0xHH` ([`parse_char`](../c/ondedit.c#L55-L68)).

An alignment is returned as a string over `M` (pair), `D` (delete), `I`
(insert).  [`ond_ops_cost`](../c/ondedit.c#L1312-L1338) re-costs such a string against the original
table, and [`ond_align`](../c/ondedit.c#L1207-L1310) rejects its own result unless that cost equals
the cost it computed ([`chk = ond_ops_cost`](../c/ondedit.c#L1301)).

## 2. Reduction to one insert/delete cost

[`reduce`](../c/ondedit.c#L273-L333) rewrites the table so that every insert and delete costs the
same g >= 1 and every pair costs w >= 0, without changing which alignments
are optimal.  [`unreduce`](../c/ondedit.c#L335-L337) converts a reduced cost back.

The rewriting rests on counting.  Every character of A is either deleted or
paired, and every character of B is either inserted or paired.  With

    r(a,b) = sub[a][b] - del[a] - ins[b]

an alignment costs `base + sum of r over its pairs`, where
`base = sum del(A) + sum ins(B)` ([`base_cost`](../c/ondedit.c#L221-L226)) is the same for every
alignment, and inserts and deletes cost nothing.  An alignment with p pairs
and q inserts and deletes has 2p + q = n + m.  So, after doubling every
cost, subtracting 2·lam from every pair, with `lam = min r`, and charging
-lam for every insert or delete changes twice the cost by
-2·lam·p - lam·q = -lam·(n + m), the same for every alignment.  `reduce`
takes the minimum over the characters present in A and B and divides the
resulting costs by their gcd G:

    w(a,b) = 2 (r(a,b) - lam) / G,     g = -lam / G
    original cost = base + (G · reduced cost + lam · (n + m)) / 2

When `lam >= 0` (or A or B is empty), no pair is cheaper than deleting and
inserting, and `reduce` sets `trivial`: deleting all of A and inserting all
of B is optimal.

`reduce` also records three facts about the reduced pairs of the characters
present, which the engine choice uses:

- `scaled`: every pair of equal characters has w = 0.  Then two equal
  strings have reduced cost 0, and the cost grows with the differences.
- `ident0`: w = 0 exactly for the pairs of equal characters.
- `unitX`: when `ident0` holds and every pair of unequal characters has the
  same w, that value (g if no unequal pair occurs); otherwise 0.

The table for `examples/costs/dna.txt` (per-character insert and delete
costs) on A = GATTACA, B = GACTATA, as `_reduce` computes it:

| A char | B char | sub | del[A] | ins[B] | r = sub - del - ins | reduced w |
|---|---|---|---|---|---|---|
| A | A | 0 | 3 | 3 | -6 | 0 |
| A | C | 3 | 3 | 2 | -2 | 4 |
| A | G | 1 | 3 | 1 | -3 | 3 |
| A | T | 3 | 3 | 2 | -2 | 4 |
| C | A | 3 | 2 | 3 | -2 | 4 |
| C | C | 0 | 2 | 2 | -4 | 2 |
| C | G | 3 | 2 | 1 | 0 | 6 |
| C | T | 1 | 2 | 2 | -3 | 3 |
| G | A | 1 | 2 | 3 | -4 | 2 |
| G | C | 3 | 2 | 2 | -1 | 5 |
| G | G | 0 | 2 | 1 | -3 | 3 |
| G | T | 3 | 2 | 2 | -1 | 5 |
| T | A | 3 | 2 | 3 | -2 | 4 |
| T | C | 1 | 2 | 2 | -3 | 3 |
| T | G | 3 | 2 | 1 | 0 | 6 |
| T | T | 0 | 2 | 2 | -4 | 2 |

lam = -6, G = 2, reduced insert/delete cost g = 3, scaled = False, unitX = 0 (values of `_reduce` for A = `GATTACA`, B = `GACTATA`).

Here the pair C,C reduces to 2, not 0, because C costs less to insert and
delete than A does; `scaled` is false.

## 3. Choosing an engine

[`choose`](../c/ondedit.c#L1138-L1155) picks the engine, given the user's choice (`auto` by default):

| condition | engine |
|---|---|
| user chose `dp` | plain quadratic DP |
| `trivial` | delete all of A, insert all of B |
| user chose `band` or `wave` | that engine (`band` fails unless [`band_ok`](../c/ondedit.c#L1112-L1136) holds) |
| `scaled` | wave |
| [`band_ok`](../c/ondedit.c#L1112-L1136): pair costs >= 0 and insert/delete costs >= 1 on the characters present | band |
| otherwise | wave |

In `auto` mode the wave engine runs with a budget from [`auto_budget`](../c/ondedit.c#L1101-L1107):
about n·m/12 cells for the dense engine and n·m/64 entries for the general
engine.  When the budget runs out, [`ond_distance`](../c/ondedit.c#L1157-L1205) and [`ond_align`](../c/ondedit.c#L1207-L1310)
fall back to the plain DP over the reduced costs
([`st->fallback = 1`](../c/ondedit.c#L1191)).

## 4. Wave engines

Both wave engines compute the furthest point on each diagonal for each
cost, and stop when the end point (n, m) is reached at the optimal cost.
The general engine visits costs in increasing order; the dense engine visits
them in the order of section 4.1.  A furthest point
is extended by a slide, and a candidate that does not pass `reach[k]` is
discarded.  There are two engines because a per-pair table needs a
different update than a table with one unequal-pair cost.

### 4.1 Dense engine

Used when `unitX > 0`: equal pairs reduce to 0 and every unequal pair to
the same X.  This holds for Levenshtein, and for any table with one match
cost M, one substitution cost greater than M, and one insert and one delete
cost whose sum exceeds M, provided A and B have at least one character in
common.  (When they share none, the cheapest present pair is unequal and
reduces to 0, so `ident0` fails; `sub 0` makes unequal pairs free too, with
the same effect.  The general engine runs in both cases.)  [`wave_dense`](../c/ondedit.c#L754-L832) keeps the furthest point of every
(level, diagonal) cell, and [`dense_cell`](../c/ondedit.c#L673-L747) fills one cell (cost s,
diagonal k) from three earlier cells:

- the pair step from cost s - X on k ([`if (s >= Q->X)`](../c/ondedit.c#L685)),
  allowed when that point is not in the last column or the last row;
- the delete step from cost s - g on k - 1, landing one column right;
- the insert step from cost s - g on k + 1, landing at the same x.

It keeps the largest landing x (ties prefer the pair, then the delete),
drops it if it does not pass `reach[k]`
([`cand <= D->reach[idx]`](../c/ondedit.c#L703)), and slides with
[`run_ident`](../c/ondedit.c#L448-L463), which compares 8 bytes at a time on little-endian machines
and one byte at a time otherwise.

![furthest points](figures/wavefront.svg)

*Figure 2.  The five cells the dense engine fills for the pair of Figure 1.
Cost 0: the slide over G reaches (1,1).  Cost 1: a delete to (2,1), a pair
to (2,2), and an insert to (1,2) followed by a slide over ATTAC to (6,7).
Cost 2: a delete from (6,7) reaches the end (7,7).*

**Visiting order.**  [`wave_dense`](../c/ondedit.c#L754-L832) does not visit cells in order of s
but in order of f = s + g · |k - kend|.  The three sources of a cell have
f - X (the pair), f - 2g (a delete or insert source nearer to kend) or f (a
source further from kend).  So the cells with f <= S, where S is the
optimal reduced cost, need no cell outside that set, and the end point,
which lies on kend where f = s, is reached at f = S.  Within one f the
cells further from kend are filled first
([`for (k = hi; k > kend; k--)`](../c/ondedit.c#L806)), so that a source at the
same f is ready before it is read.  A cell can hold a point only if
s >= g · |k|, so the visited cells are those with
g · |k| <= s <= S - g · |k - kend|.

![diamond](figures/diamond.svg)

*Figure 3.  Cells in the (k, s) plane for n = 120, m = 115, Levenshtein
cost 13.  Grey: the 196 cells with |k| <= s that a plain cost order would
visit.  Blue outline: the 86 cells with f <= 13.  Red: the 86 cells the
dense engine filled.*

**Storage.**  Each f level is an array over its diagonals; the levels form
a ring of max(X, 2g) + 1 slots, since no source is further back than
max(X, 2g) levels.  The arrays cover a window of diagonals; when a level
needs diagonals outside it, `wave_dense` doubles the window and
[`dwin_resize`](../c/ondedit.c#L623-L656) copies the arrays over.  The window starts at about
128 + |n - m| diagonals when the cost is not known in advance.  The memory is
therefore the ring size times the larger of about twice the number of
diagonals touched and about 128 + |n - m|, not proportional to n + m.

### 4.2 General engine

Used for per-pair tables (`unitX = 0`).  The pair cost depends on which two
characters follow the furthest point, so [`wave_run`](../c/ondedit.c#L483-L566) pushes instead of
pulling: after the slide, an entry pushes its three successors to levels
s + w(pair), s + g and s + g ([`cs[np] = w->sub[a[x]][b[y]]`](../c/ondedit.c#L535))
into a ring of max(wmax, g) + 1 buckets
([`C = ( (R->wmax > g) ? R->wmax : g ) + 1`](../c/ondedit.c#L491), [`wq_push`](../c/ondedit.c#L471-L475)).
When a level comes up, an entry is processed only if it passes `reach[k]`
([`if (e.x <= reach[idx])`](../c/ondedit.c#L514)), and a successor is not pushed at
all if it cannot.  Entries are processed in the order they were pushed, so
a diagonal can have more than one processed entry at the same level, each
reaching further than the last.  When the optimal cost T is known (inside
the alignment recursion), successors with
s + cost + g · |k - kend| > T are dropped too
([`if (T >= 0) {`](../c/ondedit.c#L546)).

`reach` is an array over all n + m + 1 diagonals.

## 5. Alignment in linear space

The engines above keep only a few levels, so they cannot trace a path back.
Instead each cell also carries where its path crossed a checkpoint, and the
problem is split there (Powell, Allison, Dix 1999, §4.1).

**What a cell carries.**  In [`dense_cell`](../c/ondedit.c#L673-L747), with a cost checkpoint h, a
cell records the step whose source cost is below h and whose cost is h or
more: the source point, the source cost and the operation.  With a column
checkpoint hx it records either the pair or delete step from column hx - 1
to hx, or, when a slide passes column hx, the point (hx, hx - k) itself
(operation `P`) ([`pp->op = 'P'`](../c/ondedit.c#L725)).  Every other cell copies
the record of the cell it came from.  [`wave_run`](../c/ondedit.c#L483-L566) does the same with a
cost checkpoint.

**Splitting.**  The cell that reaches (n, m) at the optimal cost is an
optimal path, so its record lies on an optimal path, and the cost of the
path up to that record is the optimal cost of the first part.
[`wave_split`](../c/ondedit.c#L840-L853) aligns the part before the record and the part after it,
each with its own known cost, through [`wave_align_rec`](../c/ondedit.c#L855-L878).

- With the dense engine, and when the problem is larger than the base case
  below, the first pass of [`ond_align`](../c/ondedit.c#L1207-L1310) uses the column checkpoint
  hx = n/2 ([`n / 2, -1, &fin`](../c/ondedit.c#L1256)).  It finds the optimal cost
  and the first split in the same pass, so no separate distance pass is run
  (the first-pass variant suggested in §4.1).  Nothing bounds how the cost
  divides between the two parts of this split.
- With the general engine (or a small problem), [`ond_align`](../c/ondedit.c#L1207-L1310) first runs
  a distance pass without a checkpoint ([`wave_top`](../c/ondedit.c#L1092-L1099)).
- Every pass inside [`wave_align_rec`](../c/ondedit.c#L855-L878) uses the cost checkpoint
  h = ceil(T/2) ([`h = (T + 1) / 2`](../c/ondedit.c#L873)): the first part
  costs less than h and the second at most T - h.
- A part with an empty side or zero cost is written out directly.  A part
  with a side of length at most 1 or at most 16384 grid points
  ([`small_case`](../c/ondedit.c#L423-L425)) is solved by the full-matrix DP with traceback
  [`dp_trace`](../c/ondedit.c#L374-L421), which prefers a pair, then a delete.

![split](figures/split.svg)

*Figure 4.  The subproblems `_wave_align_rec` received while aligning
strings of 300 and 298 characters with Levenshtein cost 27, with the base case lowered to
100 grid points so that the recursion is visible.  The first pass split at
column 150 into parts of cost 14 and 13.*

## 6. Band engine

Used for tables where `scaled` is false and [`band_ok`](../c/ondedit.c#L1112-L1136) holds, typically
per-character insert and delete costs.  It works on the original costs, so
in this section g' is the smallest original insert or delete cost of the
characters present and S' the optimal original cost.  A path that leaves
the band [min(0, kend) - e, max(0, kend) + e] ([`band_limits`](../c/ondedit.c#L962-L967)) makes at
least |n - m| + 2e + 2 inserts and deletes, and pairs cost at least 0, so
it costs at least g' · (|n - m| + 2e + 2).  A banded optimum at or below
that bound is therefore the optimum.

- [`band_rows`](../c/ondedit.c#L903-L960) runs the DP row by row over the band only, with one
  sentinel cell on each side of the band, and stops early once every cell
  of a row exceeds the bound.
- [`band_distance`](../c/ondedit.c#L969-L1003) starts at e = max(16, |n - m| / 2) and doubles e until
  the banded optimum is at or below its bound.  Once 8e >= n + m it runs the
  plain DP [`dp_distance`](../c/ondedit.c#L344-L369) over the whole grid instead.
- [`band_align_rec`](../c/ondedit.c#L1005-L1056) aligns in linear space by Hirschberg splitting inside
  the band that the known optimal cost T allows: banded DP from the top to
  the middle row, banded DP on the reversed strings from the bottom to the
  same row, and a split at a column where the two sums equal T.

![band](figures/band.svg)

*Figure 5.  Band passes for DNA strings of 300 and 298 characters with
`examples/costs/dna.txt`.  The first pass (e = 16) stopped when every cell
of a row exceeded its bound of 36; the second (e = 32) found cost 43, at or
below its bound of 68.*

## 7. Plain DP

[`dp_distance`](../c/ondedit.c#L344-L369) is the textbook O(n·m) recurrence with one row of memory.
It computes the cost for the `dp` engine (whose alignment comes from
[`dp_trace`](../c/ondedit.c#L374-L421), limited to 2^24 grid points), it is the reference the tests
compare against, and it is the fallback of section 3.  When the wave budget runs out, the fallback runs it
on the reduced costs, and the alignment then comes from
[`band_align_top`](../c/ondedit.c#L1060-L1077) on the reduced costs, whose band follows from the
known cost.

## 8. Bounds

These are derived from the code, not proved formally.

- **Dense engine distance.**  The visited cells are those with
  g·|k| <= s <= S - g·|k - kend|, at most about S²/g; slides never revisit a
  point of a diagonal, so they add at most min(n, m) per diagonal touched.
  Worst case O((N + S)·S/g); typical inputs are closer to N + S²/g, as in
  Myers' expected-case analysis (Myers 1986).
- **General engine distance.**  Each processed entry strictly increases
  `reach[k]` on its diagonal, so a diagonal has at most min(n, m) + 1
  processed entries, and at most 2S/g + |n - m| + 1 diagonals are touched.
  Each processed entry costs O(1) plus its slide, and slides never revisit
  a point; `reach` takes O(N) to set up: O(min(n, m)·(S/g + |n - m| + 1) +
  N + S).
- **Alignment.**  Every pass inside `wave_align_rec` splits its cost T into
  parts below T/2 + 1 and at most T/2, so on the dense engine, whose pass
  touches about T²/g cells, each recursion level costs about half the one
  above (the argument of Myers 1986 §4.2).  The first column split divides
  S into two parts whose squares add up to at most S², so their passes
  together cost no more than one pass of cost S.  The total is a constant
  times the first pass.  This counts dense-engine cells only: it leaves out
  the slides inside each subproblem, and, for the general engine, the
  separate distance pass that `ond_align` runs before the recursion.
- **Band.**  Each pass costs n times the band width; the widths double, so
  the total is a constant times the last pass, O(n·(|n - m| + S'/g')).
- **Memory.**  Dense engine: O(max(X, 2g)·S/g) beyond the strings.  General
  engine: O(n + m) for `reach`, plus the buckets.  Band: O(S'/g' + |n - m|)
  per row, plus O(n + m) for the reversed copies of A and B made by
  [`band_align_top`](../c/ondedit.c#L1060-L1077), and O(m) when it falls back to [`dp_distance`](../c/ondedit.c#L344-L369).
  The alignment string itself is O(n + m).

## 9. What is not established

- The general wave engine with per-pair costs is supported by the
  randomized comparisons with the plain DP (`test/ctest.c`,
  `test/cross.py`), which have found no failure; no proof is written down
  in this repository.  That keeping only the furthest point per diagonal
  suffices is clear for unit-cost tables (Ukkonen 1985, Myers 1986); for
  per-pair tables it is not established here, in particular for paths that
  reach the last row or column from a point further along a neighbouring
  diagonal.
- Without the reduction, per-character insert and delete costs do break
  the furthest-point method: for A = `ababaabba`, B = `aabbaa`, pairs aa 5,
  ab 0, ba 3, bb 3, insert a 1, b 2, delete a 6, b 1, it gives 22 where the
  optimum is 20.  [test/counterexample.py](../test/counterexample.py) runs
  the unreduced method on this input and checks both numbers; the input is
  the fixture `perchar-counterexample` in [test/cases.tsv](../test/cases.tsv).
- The dense engine's visiting order rests on the closure argument of
  section 4.1, which is not machine-checked.
- Ukkonen 1985 was not read (the copy available had no text layer), nor
  Fickett 1984; the band-doubling idea is not attributed to a checked
  source.

## Names in the three implementations

| C (c/ondedit.c) | Python (python/ondedit.py) | JavaScript (js/ondedit.js) |
|---|---|---|
| [`reduce`](../c/ondedit.c#L273-L333) | [`_reduce`](../python/ondedit.py#L167-L230) | [`reduce`](../js/ondedit.js#L182-L236) |
| [`choose`](../c/ondedit.c#L1138-L1155) | [`_choose`](../python/ondedit.py#L774-L788) | [`choose`](../js/ondedit.js#L717-L728) |
| [`wave_dense`](../c/ondedit.c#L754-L832) | [`_wave_dense`](../python/ondedit.py#L426-L558) | [`waveDense`](../js/ondedit.js#L413-L538) |
| [`wave_run`](../c/ondedit.c#L483-L566) | [`_wave_run`](../python/ondedit.py#L355-L415) | [`waveRun`](../js/ondedit.js#L347-L402) |
| [`wave_split`](../c/ondedit.c#L840-L853) | [`_wave_split`](../python/ondedit.py#L564-L577) | [`waveSplit`](../js/ondedit.js#L543-L556) |
| [`wave_align_rec`](../c/ondedit.c#L855-L878) | [`_wave_align_rec`](../python/ondedit.py#L580-L609) | [`waveAlignRec`](../js/ondedit.js#L558-L576) |
| [`band_rows`](../c/ondedit.c#L903-L960) | [`_band_rows`](../python/ondedit.py#L621-L673) | [`bandRows`](../js/ondedit.js#L587-L632) |
| [`band_distance`](../c/ondedit.c#L969-L1003) | [`_band_distance`](../python/ondedit.py#L682-L699) | [`bandDistance`](../js/ondedit.js#L640-L656) |
| [`band_align_rec`](../c/ondedit.c#L1005-L1056) | [`_band_align_rec`](../python/ondedit.py#L702-L745) | [`bandAlignRec`](../js/ondedit.js#L664-L697) |
| [`dp_distance`](../c/ondedit.c#L344-L369) | [`_dp_distance`](../python/ondedit.py#L245-L270) | [`dpDistance`](../js/ondedit.js#L265-L285) |
| [`dp_trace`](../c/ondedit.c#L374-L421) | [`_dp_trace`](../python/ondedit.py#L276-L314) | [`dpTrace`](../js/ondedit.js#L290-L325) |
| [`ond_distance`](../c/ondedit.c#L1157-L1205) | [`distance`](../python/ondedit.py#L821-L843) | [`distance`](../js/ondedit.js#L766-L784) |
| [`ond_align`](../c/ondedit.c#L1207-L1310) | [`align`](../python/ondedit.py#L846-L904) | [`align`](../js/ondedit.js#L786-L854) |

## References

- E. Ukkonen, Algorithms for approximate string matching, Information and
  Control 64 (1985) 100–118.
- E. W. Myers, An O(ND) difference algorithm and its variations,
  Algorithmica 1 (1986) 251–266.
- D. S. Hirschberg, A linear space algorithm for computing maximal common
  subsequences, Communications of the ACM 18 (1975) 341–343.
- D. R. Powell, L. Allison, T. I. Dix, A versatile divide and conquer
  technique for optimal string alignment, Information Processing Letters
  70 (1999) 127–139.
- D. R. Powell, sequence-alignment-checkpointing,
  https://github.com/drpowell/sequence-alignment-checkpointing (the
  unit-cost implementation the dense engine was compared against; see
  [PERFORMANCE.md](PERFORMANCE.md)).
