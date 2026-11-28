#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# Unit tests for the Python library: the shared fixtures in test/cases.tsv
# (expected costs re-derived with test/reference.py), every engine, the
# cost-line parser and the helpers.
#

import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "python"))
sys.path.insert(0, HERE)
import ondedit
import reference


def load_cases():
  out = []
  for line in open(os.path.join(HERE, "cases.tsv"), encoding="latin-1"):
    if line.startswith("#") or (not line.strip()):
      continue
    f = line.rstrip("\n").split("\t")
    out.append((f[0], f[1].encode("latin-1"), f[2].encode("latin-1"), int(f[3]),
                [ l for l in f[4].split(";") if l ]))
  return out


CASES = load_cases()


def costs_of(lines):
  c = ondedit.Costs()
  for l in lines:
    c.apply_line(l)
  return c


class Fixtures(unittest.TestCase):

  def test_reference_agrees(self):
    for name, a, b, cost, lines in CASES:
      with self.subTest(name):
        self.assertEqual(reference.distance(a, b, lines), cost)

  def test_every_engine(self):
    for name, a, b, cost, lines in CASES:
      c = costs_of(lines)
      for eng in ondedit.ENGINES:
        with self.subTest(name + "/" + eng):
          try:
            d, _st = ondedit.distance(a, b, c, eng)
            got, ops, _st = ondedit.align(a, b, c, eng)
          except ondedit.OndError as e:
            self.assertEqual(eng, "band")
            self.assertIn("band engine needs", str(e))
            continue
          self.assertEqual(d, cost)
          self.assertEqual(got, cost)
          self.assertEqual(ondedit.ops_cost(a, b, c, ops), cost)


class Parser(unittest.TestCase):

  def test_forms(self):
    c = ondedit.Costs()
    c.apply_line("match 2")
    c.apply_line("sub 5")
    c.apply_line("sub a b 7   # comment")
    c.apply_line("match x 9")
    c.apply_line("ins 3")
    c.apply_line("ins 0x41 4")
    c.apply_line("del 1 # a comment")
    self.assertEqual(c.sub[ord("a") * 256 + ord("a")], 2)
    self.assertEqual(c.sub[ord("a") * 256 + ord("c")], 5)
    self.assertEqual(c.sub[ord("a") * 256 + ord("b")], 7)
    self.assertEqual(c.sub[ord("x") * 256 + ord("x")], 9)
    self.assertEqual(c.ins[ord("A")], 4)
    self.assertEqual(c.ins[ord("B")], 3)

  def test_errors(self):
    c = ondedit.Costs()
    for bad in [ "sub", "sub a 1", "sub ab c 1", "ins 1 2 3", "match 1.5", "del 0xZZ 1",
                 "sub 2000000000", "frob 1" ]:
      with self.subTest(bad):
        self.assertRaises(ondedit.OndError, c.apply_line, bad)

  def test_text_error_has_line(self):
    c = ondedit.Costs()
    with self.assertRaises(ondedit.OndError) as cm:
      c.apply_text("sub 1\nins x\n", "t")
    self.assertIn("t:2:", str(cm.exception))


class Helpers(unittest.TestCase):

  def test_text_strings(self):
    cost, ops, _st = ondedit.align("kitten", "sitting")
    self.assertEqual(cost, 3)
    self.assertEqual(ondedit.cigar("kitten", "sitting", ops), "1X3=1X1=1I")
    self.assertEqual(ondedit.rows("kitten", "sitting", ops),
                     "A kitten-\n  .|||.| \nB sitting\n\n")

  def test_utf8(self):
    cost, _st = ondedit.distance("café", "cafe")
    self.assertEqual(cost, 2)

  def test_ops_cost_rejects(self):
    c = ondedit.Costs()
    self.assertIsNone(ondedit.ops_cost(b"ab", b"ab", c, "M"))
    self.assertIsNone(ondedit.ops_cost(b"ab", b"ab", c, "MMM"))
    self.assertEqual(ondedit.ops_cost(b"ab", b"ab", c, "DDII"), 4)

  def test_unknown_engine(self):
    self.assertRaises(ondedit.OndError, ondedit.distance, b"a", b"b", None, "fast")


if __name__ == "__main__":
  unittest.main()
