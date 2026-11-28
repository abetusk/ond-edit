#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# Plain quadratic DP over a per-character cost table, written separately
# from the library so that fixture costs do not depend on it.
#

def parse_costs(lines):
  sub  = {}
  ins  = {}
  dele = {}
  base = { "match": 0, "sub": 1, "ins": 1, "del": 1 }
  for line in lines:
    t = line.split("#")[0].split()
    if not t:
      continue
    ch = lambda s: ( int(s[2:], 16) if (len(s) == 4) and s.startswith("0x") else ord(s) )
    if len(t) == 2:
      base[t[0]] = int(t[1])
      if t[0] in ("match", "sub"):
        sub = { p: v for p, v in sub.items() if (p[0] == p[1]) != (t[0] == "match") }
      elif t[0] == "ins":
        ins = {}
      else:
        dele = {}
    elif t[0] == "match":
      sub[(ch(t[1]), ch(t[1]))] = int(t[2])
    elif t[0] == "sub":
      sub[(ch(t[1]), ch(t[2]))] = int(t[3])
    elif t[0] == "ins":
      ins[ch(t[1])] = int(t[2])
    else:
      dele[ch(t[1])] = int(t[2])

  def pair(x, y):
    return sub.get((x, y), base["match"] if (x == y) else base["sub"])
  return pair, (lambda y: ins.get(y, base["ins"])), (lambda x: dele.get(x, base["del"]))


def distance(a, b, lines):
  pair, ins, dele = parse_costs(lines)
  n, m = len(a), len(b)
  D = [ [ 0 ] * (m + 1) for _ in range(n + 1) ]
  for j in range(1, m + 1):
    D[0][j] = D[0][j - 1] + ins(b[j - 1])
  for i in range(1, n + 1):
    D[i][0] = D[i - 1][0] + dele(a[i - 1])
    for j in range(1, m + 1):
      D[i][j] = min(D[i - 1][j - 1] + pair(a[i - 1], b[j - 1]),
                    D[i - 1][j] + dele(a[i - 1]),
                    D[i][j - 1] + ins(b[j - 1]))
  return D[n][m]
