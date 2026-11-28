#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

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
