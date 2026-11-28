#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# Command-line tests: the three programs print identical output on every
# fixture, report errors with the documented exit codes, and reproduce the
# example outputs in examples/.
#

import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
IMPLS = [ [ os.path.join(ROOT, "c", "ondedit") ],
          [ sys.executable, os.path.join(ROOT, "python", "ondedit.py") ],
          [ "node", os.path.join(ROOT, "js", "cli.js") ] ]

fails = 0
checks = 0


def check(cond, msg):
  global fails, checks
  checks += 1
  if not cond:
    fails += 1
    print("FAIL: " + msg)


def run(cmd, args):
  r = subprocess.run(cmd + args, capture_output=True, cwd=ROOT)
  return r.returncode, r.stdout, r.stderr


for line in open(os.path.join(HERE, "cases.tsv"), encoding="latin-1"):
  if line.startswith("#") or (not line.strip()):
    continue
  f = line.rstrip("\n").split("\t")
  args = []
  for l in f[4].split(";"):
    if l:
      args += [ "-t", l ]
  for extra in ( [], [ "-d" ], [ "-p" ] ):
    outs = [ run(cmd, args + extra + [ "-s", f[1], f[2] ]) for cmd in IMPLS ]
    check(all(o[0] == 0 for o in outs), "%s %s exit codes %s" % (f[0], extra, [ o[0] for o in outs ]))
    check(outs[0][1] == outs[1][1] == outs[2][1], "%s %s outputs differ" % (f[0], extra))
    check(outs[0][1].split(b"\n")[0] == ("cost " + f[3]).encode(), "%s %s cost" % (f[0], extra))

# Errors: a bad cost line and an unknown option exit 2, an engine that
# does not apply exits 1, all with a message on stderr.
#
for args, code in ( ([ "-t", "sub x", "-s", "a", "b" ], 2),
                    ([ "--frob", "-s", "a", "b" ], 2),
                    ([ "-e", "fast", "-s", "a", "b" ], 2),
                    ([ "-c", "no/such/file", "-s", "a", "b" ], 2),
                    ([ "-e", "band", "--sub", "-1", "-s", "ab", "ba" ], 1) ):
  for cmd in IMPLS:
    rc, _out, err = run(cmd, args)
    check(rc == code and len(err) > 0, "%s %s: exit %d expected %d" % (os.path.basename(cmd[-1]), args, rc, code))

# Examples.
#
expected = open(os.path.join(ROOT, "examples", "cli.expected"), "rb").read()
for cmd in IMPLS:
  r = subprocess.run([ "sh", "examples/cli.sh", " ".join(cmd) ], capture_output=True, cwd=ROOT)
  check(r.stdout == expected, "examples/cli.sh with %s" % os.path.basename(cmd[-1]))

expected = open(os.path.join(ROOT, "examples", "example.expected"), "rb").read()
exe = os.path.join(ROOT, "examples", "c", "example")
subprocess.run([ "cc", "-O2", "-I" + os.path.join(ROOT, "c"), "-o", exe,
                 os.path.join(ROOT, "examples", "c", "example.c"), os.path.join(ROOT, "c", "ondedit.c") ],
               check=True)
for cmd in ( [ exe ], [ sys.executable, "examples/python/example.py" ], [ "node", "examples/js/example.js" ],
             [ "node", "examples/js/example.mjs" ] ):
  r = subprocess.run(cmd, capture_output=True, cwd=ROOT)
  check(r.stdout == expected, "example program %s" % cmd[-1])

print("CLI and example tests: %d checks, %d failures" % (checks, fails))
sys.exit(1 if fails else 0)
