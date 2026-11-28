<!-- SPDX-License-Identifier: CC0-1.0 (see LICENSE).  Generated from docs/src/PERFORMANCE.md by docs/tools/build_docs.py; edit that file instead. -->

# Performance

All numbers are from one core of the development machine (Linux, gcc 13
`-O2`, Node 24, Python 3.12), with other jobs running, measured with
`/usr/bin/time` (elapsed seconds, peak resident memory).  Inputs come from
[test/gen.py](../test/gen.py): A is random over ACGT and B is A with
substitutions, insertions and deletions at the stated total rate.
Levenshtein costs, `auto` engine, unless stated otherwise.  "align" is
cost plus alignment.

## Scaling

| impl | n | rate | cost | distance | align | peak memory |
|------|---|------|------|----------|-------|-------------|
| C | 10^5 | 1% | 944 | <0.01 s | 0.01 s | 3 MB |
| C | 10^6 | 0.1% | 961 | 0.01 s | 0.02 s | 5 MB |
| C | 10^6 | 1% | 9162 | 0.57 s | 1.34 s | 6 MB |
| C | 10^7 | 0.01% | 923 | 0.03 s | 0.10 s | 31 MB |
| C | 10^7 | 0.1% | 9403 | 0.84 s | 1.93 s | 32 MB |
| JS | 10^5 | 1% | 944 | 0.06 s | 0.15 s | 66 MB |
| JS | 10^6 | 0.1% | 961 | 0.07 s | 0.21 s | 100 MB |
| Python | 10^5 | 1% | 944 | 0.71 s | 1.78 s | 17 MB |
| Python | 10^6 | 0.1% | 961 | 0.83 s | 1.96 s | 27 MB |

The two input strings account for 20 MB of the C figures at n = 10^7.  The
plain DP (`-e dp`) in C takes about 16 s at n = 10^5 whatever the rate.

## Far-apart strings

The `auto` budget (ALGORITHM.md, section 3) bounds the extra work when the
strings turn out to be far apart.

| input (C) | auto | plain DP |
|---|---|---|
| independent random, n = 20000 (falls back to the DP) | 1.06 s | 0.56 s |
| 30% difference, n = 30000 (dense engine finishes) | 0.38 s | 1.27 s |

## Against Powell's implementation

[drpowell/sequence-alignment-checkpointing](https://github.com/drpowell/sequence-alignment-checkpointing),
commit c389cf1, `align2str_checkp` (unit costs only): `ukk_2str` for the
cost, `ukk_checkp` for cost plus alignment, built with `g++ -O2` after
raising its string limit (`MAXSTRING`) and adding `#include <cstring>`.
Same inputs, Levenshtein costs.

| n | rate | cost | Powell distance / align | ondedit (C) distance / align | peak memory Powell / ondedit |
|---|------|------|------------------------|-----------------------------|------------------------------|
| 2·10^4 | 10% | 1734 | 0.02 / 0.05–0.09 s | 0.02 / 0.07–0.09 s | 4.1 / 2.3 MB |
| 2·10^6 | 0.1% | 1873 | 0.10 / 0.27–0.47 s | 0.03 / 0.12–0.15 s | 31 / 8 MB |
| 2·10^6 | 1% | 18354 | 3.4 / 6.7 s | 2.3 / 5.8 s | 32 / 9 MB |
| 2·10^5 | 30% | 47697 | 19.6 / 41.4 s | 18.2 / 39.0 s | 9.4 / 9.3 MB |

The 2·10^6 / 1% row is the range over three repeats of each program
(spread under 0.15 s); the rows with ranges give two separate runs; the
30% row is one run each.
