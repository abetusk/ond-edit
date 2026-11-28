#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# Run the Python library over a manifest of cases, one output line per
# (case, engine): "case engine cost cigar" or "case engine ERR".
#
# usage: batch.py DIR MANIFEST ENGINES...
#

import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "python"))
import ondedit

def main():
  d, man, engines = sys.argv[1], sys.argv[2], sys.argv[3:]
  for name in open(os.path.join(d, man)).read().split():
    a = open(os.path.join(d, name + ".a"), "rb").read()
    b = open(os.path.join(d, name + ".b"), "rb").read()
    c = ondedit.Costs()
    c.apply_file(os.path.join(d, name + ".costs"))
    for eng in engines:
      try:
        if eng == "dp":
          cost, _st = ondedit.distance(a, b, c, "dp")
          print(name, eng, cost, "-")
        else:
          cost, ops, _st = ondedit.align(a, b, c, eng)
          print(name, eng, cost, ondedit.cigar(a, b, ops) or "-")
      except ondedit.OndError:
        print(name, eng, "ERR")
      sys.stdout.flush()

if __name__ == "__main__":
  main()
