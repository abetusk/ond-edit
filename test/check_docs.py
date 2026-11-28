#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# Every link from the documentation into the source, written
# [`name`](../c/ondedit.c#L10-L20), must point at lines that contain name.
#

import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
LINK = re.compile(r"\[`([^`]+)`\]\(((?:\.\./)?[^)#]+)#L(\d+)(?:-L(\d+))?\)")

fails = links = 0
for doc in [ "README.md", "docs/ALGORITHM.md", "docs/API.md", "docs/PERFORMANCE.md" ]:
  path = os.path.join(ROOT, doc)
  if not os.path.exists(path):
    continue
  text_all = open(path).read()
  for left in re.findall(r"\{\{[^\n]*?\}\}", text_all):
    fails += 1
    print("FAIL: %s: unexpanded reference %s" % (doc, left))
  for name, target, lo, hi in LINK.findall(text_all):
    links += 1
    src  = os.path.normpath(os.path.join(os.path.dirname(path), target))
    lo   = int(lo)
    hi   = int(hi or lo)
    text = open(src).read().split("\n")[lo - 1:hi]
    if not any(name in l for l in text):
      fails += 1
      print("FAIL: %s: `%s` not in %s lines %d-%d" % (doc, name, target, lo, hi))
print("documentation references: %d links, %d failures" % (links, fails))
sys.exit(1 if fails else 0)
