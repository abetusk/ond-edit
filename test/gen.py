#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# Write a pair of test strings A, B to two files.
#
# usage: gen.py OUT_A OUT_B LENGTH RATE SEED [MODE [ALPHABET]]
#
#   MODE random    A random over ALPHABET (default ACGT)
#        periodic  A = (ALPHABET[0] ALPHABET[1])*
#        homo      A = ALPHABET[0]*
#        indep     A and B independent random strings
#   B is A with substitutions, insertions and deletions, each at RATE/3
#   per character (indep ignores RATE).
#

import random
import sys

def main():
  out_a, out_b, L, rate, seed = sys.argv[1], sys.argv[2], int(sys.argv[3]), float(sys.argv[4]), int(sys.argv[5])
  mode  = ( sys.argv[6] if len(sys.argv) > 6 else "random" )
  alpha = ( sys.argv[7] if len(sys.argv) > 7 else "ACGT" ).encode()
  rng   = random.Random(seed)

  if   mode == "random":   a = bytes(rng.choice(alpha) for _ in range(L))
  elif mode == "periodic": a = bytes(alpha[i % 2] for i in range(L))
  elif mode == "homo":     a = bytes(alpha[0] for _ in range(L))
  elif mode == "indep":    a = bytes(rng.choice(alpha) for _ in range(L))
  else:
    sys.exit("unknown mode " + mode)

  if mode == "indep":
    b = bytes(rng.choice(alpha) for _ in range(L))
  else:
    out = bytearray()
    for ch in a:
      u = rng.random()
      if   u < (rate / 3):     out.append(rng.choice(alpha))
      elif u < (2 * rate / 3): pass
      elif u < rate:           out.append(ch); out.append(rng.choice(alpha))
      else:                    out.append(ch)
    b = bytes(out)

  open(out_a, "wb").write(a)
  open(out_b, "wb").write(b)

if __name__ == "__main__":
  main()
