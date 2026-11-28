#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# Why the reduction exists: the furthest-point method run directly on a
# table with per-character insert and delete costs (no reduction) misses
# the optimum on the fixture perchar-counterexample.  This file holds that
# unreduced method, written only for this check; the library never uses it.
#

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "python"))
sys.path.insert(0, HERE)
import ondedit
import reference


# Furthest point per diagonal, processed in increasing cost, sliding over
# pairs of cost 0, with each step charged its own per-character cost.
#
def unreduced(A, B, sub, ins, dele):
  n, m = len(A), len(B)
  pend, reach = {}, {}

  def push(s, k, x):
    d = pend.setdefault(s, {})
    if x > d.get(k, -1):
      d[k] = x

  push(0, 0, 0)
  s = 0
  while True:
    for k, x in pend.pop(s, {}).items():
      if x <= reach.get(k, -1):
        continue
      y = x - k
      while (x < n) and (y < m) and (sub[(A[x], B[y])] == 0):
        x += 1
        y += 1
      reach[k] = x
      if (x == n) and (y == m):
        return s
      if (x < n) and (y < m):
        push(s + sub[(A[x], B[y])], k, x + 1)
      if x < n:
        push(s + dele[A[x]], k + 1, x + 1)
      if y < m:
        push(s + ins[B[y]], k - 1, x)
    s += 1


A, B  = "ababaabba", "aabbaa"
lines = [ "match a 5", "sub a b 0", "sub b a 3", "match b 3", "ins a 1", "ins b 2", "del a 6", "del b 1" ]
sub   = { ("a", "a"): 5, ("a", "b"): 0, ("b", "a"): 3, ("b", "b"): 3 }
ins   = { "a": 1, "b": 2 }
dele  = { "a": 6, "b": 1 }

got_unreduced = unreduced(A, B, sub, ins, dele)
got_reference = reference.distance(A.encode(), B.encode(), lines)
c = ondedit.Costs()
for l in lines:
  c.apply_line(l)
got_library, _st = ondedit.distance(A, B, c)
print("perchar-counterexample: unreduced method %d, reference DP %d, ondedit %d"
      % (got_unreduced, got_reference, got_library))
ok = (got_unreduced == 22) and (got_reference == 20) and (got_library == 20)
sys.exit(0 if ok else 1)
