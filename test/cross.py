#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# Cross-language check: generate cases, run every engine in C, Python and
# JS, and require identical "cost cigar" lines across the three languages,
# and every cost equal to the quadratic DP reference.
#
# usage: cross.py WORKDIR SEED NCASES MAXLEN [NBIG BIGLEN]
#

import os
import random
import subprocess
import sys

HERE  = os.path.dirname(os.path.abspath(__file__))
ROOT  = os.path.join(HERE, "..")
ALPHA = "ACGTacgtXYZ"
ENG   = [ "auto", "wave", "band", "dp" ]


def cost_lines(rng, sig):
  fam = rng.randint(0, 5)
  al  = ALPHA[:sig]
  L   = [ "# family %d" % fam ]
  if fam == 1:
    L += [ "match %d" % rng.randint(-3, 3), "sub %d" % rng.randint(-3, 8),
           "ins %d" % rng.randint(-2, 6), "del %d" % rng.randint(-2, 6) ]
  elif fam == 2:
    L += [ "ins %d" % rng.randint(1, 6), "del %d" % rng.randint(1, 6) ]
    L += [ "sub %s %s %d" % (x, y, rng.randint(1, 9)) for x in al for y in al if x != y ]
  elif fam == 3:
    L += [ "sub %s %s %d" % (x, y, rng.randint(0, 9)) for x in al for y in al if x != y ]
    L += [ "ins %s %d" % (x, rng.randint(1, 7)) for x in al ]
    L += [ "del %s %d" % (x, rng.randint(1, 7)) for x in al ]
  elif fam == 4:
    L += [ "sub %s %s %d" % (x, y, rng.randint(-6, 9)) for x in al for y in al ]
    L += [ "ins %s %d" % (x, rng.randint(-3, 7)) for x in al ]
    L += [ "del %s %d" % (x, rng.randint(-3, 7)) for x in al ]
  elif fam == 5:
    L += [ "sub 2" ]
    L += [ "sub %s %s 0" % (x, y) for x in al for y in al if (x != y) and (x.lower() == y.lower()) ]
  return L


def make_pair(rng, maxlen, sig):
  al   = ALPHA[:sig].encode()
  mode = rng.randint(0, 3)
  L    = rng.randint(0, maxlen)
  if mode == 0:
    return ( bytes(rng.choice(al) for _ in range(L)),
             bytes(rng.choice(al) for _ in range(rng.randint(0, maxlen))) )
  if mode == 1:   a = bytes(rng.choice(al) for _ in range(L))
  elif mode == 2: a = bytes(al[i % min(2, sig)] for i in range(L))
  else:           a = bytes(al[0] for _ in range(L))
  p = rng.choice([ 0.0, 0.01, 0.05, 0.2 ])
  b = bytearray()
  for ch in a:
    u = rng.random()
    if   u < p / 3:     b.append(rng.choice(al))
    elif u < 2 * p / 3: pass
    elif u < p:         b += bytes([ ch, rng.choice(al) ])
    else:               b.append(ch)
  return a, bytes(b)


def main():
  work, seed, ncases, maxlen = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
  nbig   = ( int(sys.argv[5]) if (len(sys.argv) > 5) else 0 )
  biglen = ( int(sys.argv[6]) if (len(sys.argv) > 6) else 0 )
  rng    = random.Random(seed)
  os.makedirs(work, exist_ok=True)

  names = []
  for i in range(ncases + nbig):
    big = ( i >= ncases )
    sig = rng.randint(1, 4)
    L   = cost_lines(rng, sig)

    # Large cases use tables whose identical pairs reduce to cost 0, where
    # the wave engine is output-sensitive (Python DP and band runs at this
    # size would take too long).
    #
    while big and (L[0] not in ("# family 0", "# family 2")):
      L = cost_lines(rng, sig)
    if L[0] == "# family 5":
      sig = rng.randint(2, 8)
      L   = [ L[0], "sub 2" ] + [ "sub %s %s 0" % (x, y) for x in ALPHA[:sig] for y in ALPHA[:sig]
                                   if (x != y) and (x.lower() == y.lower()) ]
    if big:
      al = ALPHA[:max(sig, 2)].encode()
      a  = bytes(rng.choice(al) for _ in range(biglen))
      b  = bytearray()
      for ch in a:
        u = rng.random()
        if   u < 0.0033: b.append(rng.choice(al))
        elif u < 0.0066: pass
        elif u < 0.01:   b += bytes([ ch, rng.choice(al) ])
        else:            b.append(ch)
      b = bytes(b)
    else:
      a, b = make_pair(rng, maxlen, sig)
    name = "c%05d" % i
    open(os.path.join(work, name + ".a"), "wb").write(a)
    open(os.path.join(work, name + ".b"), "wb").write(b)
    open(os.path.join(work, name + ".costs"), "w").write("\n".join(L) + "\n")
    names.append(name)
  open(os.path.join(work, "manifest"), "w").write("\n".join(names[:ncases]) + "\n")
  open(os.path.join(work, "manifest_big"), "w").write("\n".join(names[ncases:]) + "\n")
  BIG = [ "auto", "wave" ]

  # C: one process per call; dp only as distance, the reference.
  #
  cout = []
  for idx, name in enumerate(names):
    base = os.path.join(work, name)
    for eng in ( ENG if (idx < ncases) else (BIG + [ "dp" ]) ):
      args = [ os.path.join(ROOT, "c", "ondedit"), "-c", base + ".costs", "-e", eng ]
      if eng == "dp":
        args.append("-d")
      r = subprocess.run(args + [ base + ".a", base + ".b" ], capture_output=True)
      if r.returncode != 0:
        cout.append("%s %s ERR" % (name, eng))
        continue
      out  = r.stdout.decode().split("\n")
      cost = out[0].split()[1]
      cig  = ( (out[1].split(" ", 1)[1] or "-") if (eng != "dp") else "-" )
      cout.append("%s %s %s %s" % (name, eng, cost, cig))

  def run(cmd):
    out = []
    for man, engs in (("manifest", ENG), ("manifest_big", BIG)):
      r = subprocess.run(cmd + [ work, man ] + engs, capture_output=True, check=True)
      out += [ l for l in r.stdout.decode().split("\n") if l ]
    return out

  pout = run([ sys.executable, os.path.join(HERE, "batch.py") ])
  jout = run([ "node", os.path.join(HERE, "batch.mjs") ])

  # C ran dp on the large cases as the reference only.
  #
  cbig = set(names[ncases:])
  cref = [ l for l in cout if not ((l.split()[0] in cbig) and (l.split()[1] == "dp")) ]

  bad = 0
  ref = {}
  for l in cout:
    f = l.split()
    if f[1] == "dp":
      ref[f[0]] = f[2]
  errs = sum(1 for l in cout if l.endswith(" ERR"))
  for lc, lp, lj in zip(cref, pout, jout):
    f = lc.split()
    ok = ( (lc == lp == lj) and ((f[2] == "ERR") or (f[2] == ref[f[0]])) and
           ((f[2] != "ERR") or (f[1] == "band")) )
    if not ok:
      bad += 1
      if bad <= 5:
        print("MISMATCH\n  C  %s\n  py %s\n  js %s\n  dp %s" % (lc[:200], lp[:200], lj[:200], ref.get(f[0])))
  if not (len(cref) == len(pout) == len(jout)):
    bad += 1
    print("line counts differ: C %d py %d js %d" % (len(cout), len(pout), len(jout)))
  print("cases %d (large %d) lines %d (band not applicable %d) mismatches %d" %
        (len(names), nbig, len(cref), errs, bad))
  return ( 1 if bad else 0 )


if __name__ == "__main__":
  sys.exit(main())
