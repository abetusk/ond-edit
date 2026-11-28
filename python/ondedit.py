#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

#
# Output-sensitive global alignment with a per-character cost table.
#
# A port of c/ondedit.c with the same control flow, so that both produce
# the same alignment for the same input.  docs/ALGORITHM.md describes the algorithms.
#
# Library use:
#
#   import ondedit
#   c = ondedit.Costs()
#   c.apply_line("sub a b 3")
#   cost, st = ondedit.distance(b"kitten", b"sitting", c)
#   cost, ops, st = ondedit.align(b"kitten", b"sitting", c)
#   print(ondedit.cigar(b"kitten", b"sitting", ops))
#

import os
import sys

INF       = (2 ** 63 - 1) // 4
MAXCOST   = 1000000000
BASECELLS = 16384

ENGINES = ("auto", "wave", "band", "dp")

# Optional tracing hook, used by docs/figures/make_figures.py to draw the
# figures from real runs.  When set, it is called as _trace(event, data)
# with event one of "dense", "sub", "band".
#
_trace = None


class OndError(Exception):
  pass


class Stats:
  def __init__(self):
    self.engine       = "?"
    self.reduced_cost = 0
    self.levels       = 0
    self.entries      = 0
    self.cells        = 0
    self.band_passes  = 0
    self.fallback     = False
    self.dense        = False


#------------------------------------------------------------------------
# cost table
#------------------------------------------------------------------------

class Costs:

  # sub is flat: sub[a*256 + b] is the cost of pairing A-byte a with B-byte b.
  # Defaults are Levenshtein: match 0, everything else 1.
  #
  def __init__(self):
    self.sub  = [1] * 65536
    for a in range(256):
      self.sub[a * 256 + a] = 0
    self.ins  = [1] * 256
    self.dele = [1] * 256

  def apply_line(self, line):
    toks = []
    for t in line.split():
      if t.startswith("#"):
        break
      toks.append(t)
    if not toks:
      return
    bad = OndError("bad cost line: '%s'" % line)
    kw, nt = toks[0], len(toks)

    if kw in ("match", "sub"):
      is_match = ( kw == "match" )
      if nt == 2:
        v = _parse_value(toks[1], bad)
        for a in range(256):
          for b in range(256):
            if is_match == (a == b):
              self.sub[a * 256 + b] = v
        return
      if is_match and (nt == 3):
        x = _parse_char(toks[1], bad)
        self.sub[x * 256 + x] = _parse_value(toks[2], bad)
        return
      if (not is_match) and (nt == 4):
        x = _parse_char(toks[1], bad)
        y = _parse_char(toks[2], bad)
        self.sub[x * 256 + y] = _parse_value(toks[3], bad)
        return
      raise bad

    if kw in ("ins", "del"):
      t = ( self.ins if kw == "ins" else self.dele )
      if nt == 2:
        v = _parse_value(toks[1], bad)
        for a in range(256):
          t[a] = v
        return
      if nt == 3:
        t[_parse_char(toks[1], bad)] = _parse_value(toks[2], bad)
        return
    raise bad

  def apply_text(self, text, name="costs"):
    for lineno, line in enumerate(text.split("\n"), 1):
      try:
        self.apply_line(line.rstrip("\r"))
      except OndError as e:
        raise OndError("%s:%d: %s" % (name, lineno, e))

  def apply_file(self, path):
    with open(path, "r", encoding="latin-1") as fp:
      for lineno, line in enumerate(fp, 1):
        try:
          self.apply_line(line.rstrip("\r\n"))
        except OndError as e:
          raise OndError("%s:%d: %s" % (path, lineno, e))


# A character token is one byte, or 0xHH.
#
def _parse_char(t, bad):
  if len(t) == 1:
    return ord(t) & 0xFF
  if ( (len(t) == 4) and (t[0] == "0") and (t[1] in "xX") and
       all(ch in "0123456789abcdefABCDEF" for ch in t[2:]) ):
    return int(t[2:], 16)
  raise bad


def _parse_value(t, bad):
  s = ( t[1:] if (t[:1] in "+-") else t )
  if (not s) or (not s.isdigit()) or (not s.isascii()):
    raise bad
  v = int(t)
  if (v > MAXCOST) or (v < -MAXCOST):
    raise bad
  return v


#------------------------------------------------------------------------
# reduction (see c/ondedit.c for the derivation)
#------------------------------------------------------------------------

class Reduced:
  pass


def _gcd(x, y):
  while y:
    x, y = y, x % y
  return x


def _reduce(a, b, c):
  sa, sb = sorted(set(a)), sorted(set(b))
  R      = Reduced()

  lam = None
  for x in sa:
    for y in sb:
      r = c.sub[x * 256 + y] - c.dele[x] - c.ins[y]
      if (lam is None) or (r < lam):
        lam = r

  R.lam     = lam
  R.trivial = ( (lam is None) or (lam >= 0) )
  R.scaled  = True
  R.ident0  = True
  R.g, R.G, R.wmax = 1, 1, 0
  R.unitX   = 0
  R.sub     = None
  if R.trivial:
    return R

  G = -lam
  for x in sa:
    for y in sb:
      G = _gcd(G, 2 * (c.sub[x * 256 + y] - c.dele[x] - c.ins[y] - lam))

  R.G   = G
  R.g   = (-lam) // G
  R.sub = [0] * 65536
  for x in sa:
    for y in sb:
      r = 2 * (c.sub[x * 256 + y] - c.dele[x] - c.ins[y] - lam) // G
      R.sub[x * 256 + y] = r
      if r > R.wmax:
        R.wmax = r
      if (x == y) and (r != 0):
        R.scaled = False
      if (r == 0) != (x == y):
        R.ident0 = False
      if x != y:
        if R.unitX == 0:
          R.unitX = r
        elif R.unitX != r:
          R.unitX = -1

  # unitX > 0: identical pairs cost 0 and every unequal pair the same X,
  # the case the dense engine handles.  With no unequal pair present any X
  # works; take g.
  #
  if not R.ident0:
    R.unitX = -1
  elif R.unitX == 0:
    R.unitX = R.g
  if R.unitX < 0:
    R.unitX = 0

  # The reduced table as a Costs object, for the DP paths.
  #
  w      = Costs.__new__(Costs)
  w.sub  = R.sub
  w.ins  = [R.g] * 256
  w.dele = [R.g] * 256
  R.w    = w
  return R


def _unreduce(R, s, base, n, m):
  return base + ((R.G * s) + (R.lam * (n + m))) // 2


def _base_cost(a, b, c):
  return sum(c.dele[x] for x in a) + sum(c.ins[y] for y in b)


#------------------------------------------------------------------------
# quadratic DP
#------------------------------------------------------------------------

def _dp_distance(a, b, c, st):
  n, m = len(a), len(b)
  sub, ins, dele = c.sub, c.ins, c.dele
  row = [0] * (m + 1)
  for j in range(1, m + 1):
    row[j] = row[j - 1] + ins[b[j - 1]]
  for i in range(1, n + 1):
    ai     = a[i - 1]
    so     = ai * 256
    dc     = dele[ai]
    diag   = row[0]
    row[0] = row[0] + dc
    for j in range(1, m + 1):
      up = row[j]
      bj = b[j - 1]
      v  = diag + sub[so + bj]
      t  = up + dc
      if t < v:
        v = t
      t = row[j - 1] + ins[bj]
      if t < v:
        v = t
      diag   = up
      row[j] = v
  st.cells += n * m
  return row[m]


# Full-matrix DP with traceback, appending ops to out.  Ties prefer a pair,
# then a deletion.
#
def _dp_trace(a, b, c, out, st):
  n, m = len(a), len(b)
  sub, ins, dele = c.sub, c.ins, c.dele
  W = m + 1
  D = [0] * ((n + 1) * W)
  for j in range(1, m + 1):
    D[j] = D[j - 1] + ins[b[j - 1]]
  for i in range(1, n + 1):
    ai = a[i - 1]
    D[i * W] = D[(i - 1) * W] + dele[ai]
    for j in range(1, m + 1):
      v = D[(i - 1) * W + (j - 1)] + sub[ai * 256 + b[j - 1]]
      t = D[(i - 1) * W + j] + dele[ai]
      if t < v:
        v = t
      t = D[i * W + (j - 1)] + ins[b[j - 1]]
      if t < v:
        v = t
      D[i * W + j] = v
  st.cells += n * m

  rev  = []
  i, j = n, m
  while (i > 0) or (j > 0):
    v = D[i * W + j]
    if ( (i > 0) and (j > 0) and
         (v == (D[(i - 1) * W + (j - 1)] + sub[a[i - 1] * 256 + b[j - 1]])) ):
      rev.append("M")
      i -= 1
      j -= 1
    elif (i > 0) and (v == (D[(i - 1) * W + j] + dele[a[i - 1]])):
      rev.append("D")
      i -= 1
    else:
      rev.append("I")
      j -= 1
  rev.reverse()
  out.extend(rev)
  return D[n * W + m]


def _small_case(n, m):
  return (n <= 1) or (m <= 1) or (((n + 1) * (m + 1)) <= BASECELLS)


#------------------------------------------------------------------------
# wave engine
#------------------------------------------------------------------------

# Length of the run of equal bytes from a[x], b[y]: grow the compared block
# geometrically, then halve inside the block that mismatched.  Each slice
# comparison runs in C, so the work is O(run) plus O(log run) steps here.
#
def _run_ident(a, x, n, b, y, m):
  L = min(n - x, m - y)
  if (L == 0) or (a[x] != b[y]):
    return 0
  lo, step = 1, 8
  while lo < L:
    hi = min(L, lo + step)
    if a[x + lo:x + hi] == b[y + lo:y + hi]:
      lo    = hi
      step *= 2
      continue
    while (hi - lo) > 1:
      mid = (lo + hi) // 2
      if a[x + lo:x + mid] == b[y + lo:y + mid]:
        lo = mid
      else:
        hi = mid
    return lo
  return lo


# Returns (optimal reduced cost, final entry), (-2, None) once more than
# budget entries (budget > 0) were processed.  Entries are
# (k, x, px, py, ps, op).  With a known optimal cost T >= 0, entries that
# cannot reach the end diagonal within T are dropped.
#
def _wave_run(a, b, R, h, T, budget, st):
  n, m   = len(a), len(b)
  w, g   = R.sub, R.g
  C      = max(R.wmax, g) + 1
  reach  = [-1] * (n + m + 1)
  ring   = [[] for _ in range(C)]
  ident0 = R.ident0
  used   = 0

  ring[0].append((0, 0, 0, 0, 0, ""))
  s = 0
  while True:
    cur = ring[s % C]
    st.levels += 1
    for e in cur:
      k   = e[0]
      idx = k + m
      if e[1] <= reach[idx]:
        continue
      x = e[1]
      y = x - k
      if ident0:
        L  = _run_ident(a, x, n, b, y, m)
        x += L
        y += L
      else:
        while (x < n) and (y < m) and (w[a[x] * 256 + b[y]] == 0):
          x += 1
          y += 1
      reach[idx] = x
      st.entries += 1
      used       += 1
      if (budget > 0) and (used > budget):
        return -2, None

      if (x == n) and (y == m):
        return s, e

      succ = []
      if (x < n) and (y < m):
        succ.append((w[a[x] * 256 + b[y]], "M", k, x + 1))
      if x < n:
        succ.append((g, "D", k + 1, x + 1))
      if y < m:
        succ.append((g, "I", k - 1, x))

      for cs, op, nk, nx in succ:

        # A successor that cannot pass the current reach on its diagonal
        # would be discarded when its level comes up.
        #
        if nx <= reach[nk + m]:
          continue
        if (T >= 0) and ((s + cs + (g * abs(nk - (n - m)))) > T):
          continue
        if (h > 0) and (s < h) and ((s + cs) >= h):
          ring[(s + cs) % C].append((nk, nx, x, y, s, op))
        else:
          ring[(s + cs) % C].append((nk, nx, e[2], e[3], e[4], e[5]))
    ring[s % C] = []
    s += 1


#------------------------------------------------------------------------
# dense wave engine (see c/ondedit.c for the derivation)
#
# Cells are visited in order of f = s + g |k - kend|; each f level is a
# slot [lo, hi, x list, provenance list] in a ring of max(X, 2g) + 1.
#
#------------------------------------------------------------------------

def _wave_dense(a, b, R, h, hx, T, budget, st):
  n, m  = len(a), len(b)
  X, g  = R.unitX, R.g
  kend  = n - m
  a0, b0 = min(kend, 0), max(kend, 0)
  span  = b0 - a0
  C     = max(X, 2 * g) + 1
  track = (h > 0) or (hx > 0)
  lev   = [ [ 1, 0, None, None ] for _ in range(C) ]
  win   = [ 1, 0 ]
  reach = []
  valid = 0

  def resize(wlo, whi):
    nonlocal reach
    W  = whi - wlo + 1
    nr = [ -1 ] * W
    for k in range(max(wlo, win[0]), min(whi, win[1]) + 1):
      nr[k - wlo] = reach[k - win[0]]
    reach = nr
    for L in lev:
      x = [ -1 ] * W
      p = ( [ None ] * W if track else None )
      for k in range(L[0], L[1] + 1):
        x[k - wlo] = L[2][k - win[0]]
        if track:
          p[k - wlo] = L[3][k - win[0]]
      L[2], L[3] = x, p
    win[0], win[1] = wlo, whi

  def cell(k, s, Lf, Lx, Ld, Li):
    nonlocal valid
    wlo  = win[0]
    idx  = k - wlo
    cand = -1
    op   = ""
    sx = sk = sl = 0
    src  = None
    if (s == 0) and (k == 0):
      cand = 0
    else:
      if (s >= X) and (Lx is not None) and (Lx[0] <= k <= Lx[1]):
        t = Lx[2][idx]
        if (t >= 0) and (t < n) and ((t - k) < m):
          cand, op, sx, sk, sl, src = t + 1, "M", t, k, s - X, Lx
      if s >= g:
        if (Ld is not None) and (Ld[0] <= (k - 1) <= Ld[1]):
          t = Ld[2][idx - 1]
          if (t >= 0) and (t < n) and ((t + 1) > cand):
            cand, op, sx, sk, sl, src = t + 1, "D", t, k - 1, s - g, Ld
        if (Li is not None) and (Li[0] <= (k + 1) <= Li[1]):
          t = Li[2][idx + 1]
          if (t >= 0) and ((t - k - 1) < m) and (t > cand):
            cand, op, sx, sk, sl, src = t, "I", t, k + 1, s - g, Li

    if (cand < 0) or (cand <= reach[idx]):
      Lf[2][idx] = -1
      return False
    x  = cand
    L  = _run_ident(a, x, n, b, x - k, m)
    x += L
    Lf[2][idx] = x
    reach[idx] = x
    valid += 1
    if _trace is not None:
      _trace("dense", { "k": k, "s": s, "f": s + g * abs(k - kend), "start": cand, "end": x, "op": op })

    if track:
      if hx > 0:
        if (op != "") and (sx < hx) and (cand >= hx):
          Lf[3][idx] = (sx, sx - sk, sl, op)
        elif (cand < hx) and (x >= hx):
          Lf[3][idx] = (hx, hx - k, s, "P")
        elif op != "":
          Lf[3][idx] = src[3][sk - wlo]
        else:
          Lf[3][idx] = (0, 0, 0, "")
      else:
        if (op != "") and (sl < h) and (s >= h):
          Lf[3][idx] = (sx, sx - sk, sl, op)
        elif op != "":
          Lf[3][idx] = src[3][sk - wlo]
        else:
          Lf[3][idx] = (0, 0, 0, "")
    return (x == n) and ((x - k) == m)

  r = ( (((T // g) - span) // 2 + 1) if (T >= 0) else 64 )
  r = max(r, 1)
  resize(max(a0 - r, -m), min(b0 + r, n))

  used = 0
  F    = 0
  try:
    while True:
      Lf = lev[F % C]
      Lx = ( lev[(F - X) % C] if (F >= X) else None )
      L2 = ( lev[(F - 2 * g) % C] if (F >= (2 * g)) else None )
      K  = F // g
      st.levels += 1
      if K < span:
        Lf[0], Lf[1] = 1, 0
        F += 1
        continue
      e  = (K - span) // 2
      lo = max(a0 - e, -m)
      hi = min(b0 + e, n)
      if (lo < win[0]) or (hi > win[1]):
        while (((a0 - r) > -m) and ((a0 - r) > lo)) or (((b0 + r) < n) and ((b0 + r) < hi)):
          r *= 2
        resize(max(a0 - r, -m), min(b0 + r, n))

      # This slot last held level F - C; from here on it is level F.
      # Right of kend go inward from hi, left of kend inward from lo,
      # kend last.
      #
      Lf[0], Lf[1] = lo, hi
      for k in range(hi, kend, -1):
        cell(k, F - g * (k - kend), Lf, Lx, L2, Lf)
      for k in range(lo, kend):
        cell(k, F - g * (kend - k), Lf, Lx, Lf, L2)
      if cell(kend, F, Lf, Lx, Lf, Lf):
        idx = kend - win[0]
        if track:
          px, py, ps, op = Lf[3][idx]
          return F, (0, 0, px, py, ps, op)
        return F, (0, 0, 0, 0, 0, "")

      used += (hi - lo + 1)
      if (budget > 0) and (used > budget):
        return -2, None
      F += 1
  finally:
    st.entries += valid


# Emit the alignment of an optimal path of cost T split by fin: a point
# (op 'P') or a step from (px,py) at cost ps.
#
def _wave_split(a, b, R, T, fin, out, st):
  _k, _x, px, py, ps, op = fin
  _wave_align_rec(a[:px], b[:py], R, ps, out, st)
  if op == "P":
    _wave_align_rec(a[px:], b[py:], R, T - ps, out, st)
    return
  out.append(op)
  if op == "M":
    c, lx, ly = R.sub[a[px] * 256 + b[py]], px + 1, py + 1
  elif op == "D":
    c, lx, ly = R.g, px + 1, py
  else:
    c, lx, ly = R.g, px, py + 1
  _wave_align_rec(a[lx:], b[ly:], R, T - ps - c, out, st)


def _wave_align_rec(a, b, R, T, out, st):
  n, m = len(a), len(b)
  if _trace is not None:
    x0 = sum(1 for o in out if o in "MD")
    y0 = sum(1 for o in out if o in "MI")
    _trace("sub", { "x0": x0, "y0": y0, "n": n, "m": m, "T": T })
  if n == 0:
    out.extend("I" * m)
    return
  if m == 0:
    out.extend("D" * n)
    return
  if T == 0:
    if n != m:
      raise OndError("internal error: zero cost with unequal lengths")
    out.extend("M" * n)
    return
  if _small_case(n, m):
    if _dp_trace(a, b, R.w, out, st) != T:
      raise OndError("internal error: base case cost")
    return

  h = (T + 1) // 2
  if R.unitX > 0:
    s, fin = _wave_dense(a, b, R, h, 0, T, 0, st)
  else:
    s, fin = _wave_run(a, b, R, h, T, 0, st)
  if (s != T) or (fin[5] == ""):
    raise OndError("internal error: split")
  _wave_split(a, b, R, T, fin, out, st)


#------------------------------------------------------------------------
# band engine
#------------------------------------------------------------------------

# Banded DP from (0,0) through row `rows` over diagonals [klo,khi].
# Returns the last row as a list of khi-klo+3 values whose index 1 is the
# first band cell (index 0 and the last are INF sentinels), or None once
# every cell of a row exceeds bound.
#
def _band_rows(a, b, c, klo, khi, rows, bound, st):
  m   = len(b)
  W   = khi - klo + 1
  sub, ins, dele = c.sub, c.ins, c.dele
  cur = [INF] * (W + 2)
  jhi = min(-klo, m)
  v   = 0
  for j in range(0, jhi + 1):
    if j > 0:
      v += ins[b[j - 1]]
    cur[(-j) - klo + 1] = v

  for i in range(1, rows + 1):
    prev = cur
    cur  = [INF] * (W + 2)
    jlo  = max(i - khi, 0)
    jhi  = min(i - klo, m)
    ai   = a[i - 1]
    so   = ai * 256
    dc   = dele[ai]
    rmin = INF

    # Column 0 can only be entered by a deletion.
    #
    if jlo == 0:
      p = i - klo + 1
      v = prev[p - 1] + dc
      if v > INF:
        v = INF
      cur[p] = v
      rmin   = v
      jlo    = 1

    base = i - klo + 1
    for j in range(jlo, jhi + 1):
      p  = base - j
      bj = b[j - 1]
      v  = prev[p] + sub[so + bj]
      t  = prev[p - 1] + dc
      if t < v:
        v = t
      t = cur[p + 1] + ins[bj]
      if t < v:
        v = t
      if v > INF:
        v = INF
      cur[p] = v
      if v < rmin:
        rmin = v
    st.cells += (jhi - jlo + 1)
    if rmin > bound:
      return None
  return cur


def _band_limits(n, m, e):
  lo = ( (n - m) if (n < m) else 0 ) - e
  hi = ( (n - m) if (n > m) else 0 ) + e
  return max(lo, -m), min(hi, n)


def _band_distance(a, b, c, g, st):
  n, m = len(a), len(b)
  dn   = abs(n - m)
  e    = max(dn // 2, 16)
  while True:
    if (8 * e) >= (n + m):
      st.band_passes += 1
      return _dp_distance(a, b, c, st)
    klo, khi = _band_limits(n, m, e)
    bound    = g * (dn + (2 * e) + 2)
    st.band_passes += 1
    row = _band_rows(a, b, c, klo, khi, n, bound, st)
    res = ( row[(n - m) - klo + 1] if (row is not None) else INF )
    if _trace is not None:
      _trace("band", { "e": e, "klo": klo, "khi": khi, "bound": bound, "result": ( res if (res < INF) else None ) })
    if res <= bound:
      return res
    e *= 2


def _band_align_rec(a, b, c, g, T, out, st):
  n, m = len(a), len(b)
  if n == 0:
    out.extend("I" * m)
    return
  if m == 0:
    out.extend("D" * n)
    return
  if _small_case(n, m):
    if _dp_trace(a, b, c, out, st) != T:
      raise OndError("internal error: base case cost")
    return

  dn = abs(n - m)
  Wd = T // g
  if Wd < dn:
    raise OndError("internal error: band too narrow")
  e = (Wd - dn) // 2
  klo, khi = _band_limits(n, m, e)

  # Forward to the middle row, and backward on the reversed strings (whose
  # band is the same set of diagonals) to the same row.
  #
  im = n // 2
  F  = _band_rows(a, b, c, klo, khi, im, INF, st)
  Bv = _band_rows(a[::-1], b[::-1], c, klo, khi, n - im, INF, st)

  best, bj, bf, bb = INF, -1, 0, 0
  for j in range(max(im - khi, 0), min(im - klo, m) + 1):
    k  = im - j
    kr = (n - m) - k
    if (kr < klo) or (kr > khi):
      continue
    f = F[k - klo + 1]
    r = Bv[kr - klo + 1]
    if (f >= INF) or (r >= INF):
      continue
    if (f + r) < best:
      best, bj, bf, bb = f + r, j, f, r
  if (best != T) or (bj < 0):
    raise OndError("internal error: band split")

  _band_align_rec(a[:im], b[:bj], c, g, bf, out, st)
  _band_align_rec(a[im:], b[bj:], c, g, bb, out, st)


#------------------------------------------------------------------------
# engine choice and public entry points
#------------------------------------------------------------------------

# Band needs pair costs >= 0 and indel costs >= 1 on the characters
# present.  Returns the smallest indel cost, or None.
#
def _band_ok(a, b, c):
  sa, sb = set(a), set(b)
  gm = INF
  for x in range(256):
    if x in sa:
      if c.dele[x] < 1:
        return None
      gm = min(gm, c.dele[x])
    if x in sb:
      if c.ins[x] < 1:
        return None
      gm = min(gm, c.ins[x])
  for x in sa:
    for y in sb:
      if c.sub[x * 256 + y] < 0:
        return None
  return gm


def _choose(a, b, c, engine, R):
  if engine == "dp":
    return "dp", 1
  if R.trivial:
    return "trivial", 1
  g = _band_ok(a, b, c)
  if engine == "band":
    if g is None:
      raise OndError("band engine needs pair costs >= 0 and insert/delete costs >= 1")
    return "band", g
  if engine == "wave":
    return "wave", 1
  if R.scaled:
    return "wave", 1
  return ( ("band", g) if (g is not None) else ("wave", 1) )


# In auto mode the wave engine stops after about n m / 64 entries (n m / 12
# cells for the dense engine) and a full DP over the reduced costs takes
# over.
#
def _auto_budget(R, n, m):
  if R.unitX > 0:
    return ((n // 4) * (m // 3)) + 4096
  return ((n // 8) * (m // 8)) + 4096


# Distance pass of the wave engine: dense when the table allows it.
#
def _wave_top(a, b, R, budget, st):
  if R.unitX > 0:
    st.dense = True
    return _wave_dense(a, b, R, 0, 0, -1, budget, st)
  return _wave_run(a, b, R, 0, -1, budget, st)


# Text strings are taken as UTF-8.
#
def _as_bytes(s):
  return ( s.encode("utf-8") if isinstance(s, str) else bytes(s) )


def _check_engine(engine):
  if engine not in ENGINES:
    raise OndError("unknown engine '%s'" % engine)


def distance(a, b, costs=None, engine="auto"):
  _check_engine(engine)
  a, b = _as_bytes(a), _as_bytes(b)
  c    = ( costs if (costs is not None) else Costs() )
  st   = Stats()
  n, m = len(a), len(b)
  base = _base_cost(a, b, c)
  R    = _reduce(a, b, c)
  eng, g = _choose(a, b, c, engine, R)
  st.engine = eng

  if eng == "dp":
    return _dp_distance(a, b, c, st), st
  if eng == "trivial":
    return base, st
  if eng == "wave":
    s, _fin = _wave_top(a, b, R, ( _auto_budget(R, n, m) if (engine == "auto") else 0 ), st)
    if s == -2:
      st.fallback = True
      s = _dp_distance(a, b, R.w, st)
    st.reduced_cost = s
    return _unreduce(R, s, base, n, m), st
  return _band_distance(a, b, c, g, st), st


def align(a, b, costs=None, engine="auto"):
  _check_engine(engine)
  a, b = _as_bytes(a), _as_bytes(b)
  c    = ( costs if (costs is not None) else Costs() )
  st   = Stats()
  n, m = len(a), len(b)
  base = _base_cost(a, b, c)
  R    = _reduce(a, b, c)
  eng, g = _choose(a, b, c, engine, R)
  st.engine = eng
  out  = []

  if eng == "dp":
    if ((n + 1) * (m + 1)) > (1 << 24):
      raise OndError("dp engine aligns only up to 2^24 cells; use -d for distance")
    cost = _dp_trace(a, b, c, out, st)
  elif eng == "trivial":
    out.extend("D" * n)
    out.extend("I" * m)
    cost = base
  elif eng == "wave":
    budget = ( _auto_budget(R, n, m) if (engine == "auto") else 0 )

    # Dense tables skip the separate distance pass: the first pass finds
    # the cost and where the optimal path crosses column n/2.
    #
    split = ( (R.unitX > 0) and (not _small_case(n, m)) )
    if split:
      st.dense = True
      s, fin = _wave_dense(a, b, R, 0, n // 2, -1, budget, st)
    else:
      s, fin = _wave_top(a, b, R, budget, st)
    if split and (s >= 0):
      st.reduced_cost = s
      cost = _unreduce(R, s, base, n, m)
      if fin[5] == "":
        raise OndError("internal error: split")
      _wave_split(a, b, R, s, fin, out, st)
    elif s == -2:
      st.fallback = True
      s = _dp_distance(a, b, R.w, st)
      st.reduced_cost = s
      cost = _unreduce(R, s, base, n, m)
      _band_align_rec(a, b, R.w, R.g, s, out, st)
    else:
      st.reduced_cost = s
      cost = _unreduce(R, s, base, n, m)
      _wave_align_rec(a, b, R, s, out, st)
  else:
    cost = _band_distance(a, b, c, g, st)
    _band_align_rec(a, b, c, g, cost, out, st)

  ops = "".join(out)

  # The alignment must consume both strings and cost what was reported.
  #
  if ops_cost(a, b, c, ops) != cost:
    raise OndError("internal error: alignment does not reproduce the cost")
  return cost, ops, st


def ops_cost(a, b, c, ops):
  a, b = _as_bytes(a), _as_bytes(b)
  x = y = s = 0
  n, m = len(a), len(b)
  for op in ops:
    if op == "M":
      if (x >= n) or (y >= m):
        return None
      s += c.sub[a[x] * 256 + b[y]]
      x += 1
      y += 1
    elif op == "D":
      if x >= n:
        return None
      s += c.dele[a[x]]
      x += 1
    elif op == "I":
      if y >= m:
        return None
      s += c.ins[b[y]]
      y += 1
    else:
      return None
  if (x != n) or (y != m):
    return None
  return s


def cigar(a, b, ops):
  a, b = _as_bytes(a), _as_bytes(b)
  out  = []
  x = y = 0
  prev, run = None, 0
  for op in ops:
    if op == "M":
      sym = ( "=" if (a[x] == b[y]) else "X" )
      x += 1
      y += 1
    elif op == "D":
      sym = "D"
      x += 1
    else:
      sym = "I"
      y += 1
    if (sym != prev) and (run > 0):
      out.append("%d%s" % (run, prev))
      run = 0
    prev = sym
    run += 1
  if run > 0:
    out.append("%d%s" % (run, prev))
  return "".join(out)


#------------------------------------------------------------------------
# command line (same options as the C program)
#------------------------------------------------------------------------

USAGE = """usage: ondedit.py [options] A B
  A, B are file names (raw bytes), or the strings themselves with -s
  -s            A and B are literal strings
  -c FILE       apply cost lines from FILE
  -t LINE       apply one cost line, e.g. -t 'sub a b 3'
  --match V     cost of pairing identical characters
  --sub V       cost of pairing different characters
  --ins V       cost of inserting a character of B
  --del V       cost of deleting a character of A
  -d            distance only
  -p            also print the alignment as rows
  -e ENGINE     auto (default), wave, band, dp
  -v            statistics on stderr
  -h            this help
Cost options apply in the order given, on top of Levenshtein costs
(match 0, everything else 1).
"""


# The alignment as blocks of three rows (A, marks, B), width columns per
# block: '|' equal pair, '.' unequal pair, '-' a gap.  Bytes outside
# printable ASCII show as '?'.
#
def rows(a, b, ops, width=60):
  a, b = _as_bytes(a), _as_bytes(b)
  x = y = 0
  out = []
  for start in range(0, len(ops), width):
    ra, rm, rb = [], [], []
    for op in ops[start:start + width]:
      ca = cb = 45
      mk = " "
      if op == "M":
        ca, cb = a[x], b[y]
        x += 1
        y += 1
        mk = ( "|" if (ca == cb) else "." )
      elif op == "D":
        ca = a[x]
        x += 1
      else:
        cb = b[y]
        y += 1
      ra.append( chr(ca) if (32 <= ca < 127) else "?" )
      rb.append( chr(cb) if (32 <= cb < 127) else "?" )
      rm.append(mk)
    out.append("A " + "".join(ra) + "\n  " + "".join(rm) + "\nB " + "".join(rb) + "\n\n")
  return "".join(out)


def main(argv):
  c = Costs()
  pos = []
  literal = dist_only = pretty = verbose = False
  engine = "auto"
  i = 1
  try:
    while i < len(argv):
      o = argv[i]
      if   o == "-s": literal   = True
      elif o == "-d": dist_only = True
      elif o == "-p": pretty    = True
      elif o == "-v": verbose   = True
      elif o in ("-h", "--help"):
        sys.stdout.write(USAGE)
        return 0
      elif o in ("-c", "-t", "-e", "--match", "--sub", "--ins", "--del"):
        if (i + 1) >= len(argv):
          sys.stderr.write("%s needs an argument\n" % o)
          return 2
        i += 1

        # Cost lines are bytes, as in the C program: undo the argv decoding.
        #
        v = argv[i]
        if o != "-c":
          v = os.fsencode(v).decode("latin-1")
        if   o == "-c": c.apply_file(v)
        elif o == "-t": c.apply_line(v)
        elif o == "-e":
          if v not in ENGINES:
            sys.stderr.write("unknown engine '%s'\n" % v)
            return 2
          engine = v
        else:
          c.apply_line("%s %s" % (o[2:], v))
      elif (o[:1] == "-") and (len(o) > 1) and (not literal):
        sys.stderr.write("unknown option '%s'\n" % o)
        sys.stderr.write(USAGE)
        return 2
      else:
        if len(pos) == 2:
          sys.stderr.write(USAGE)
          return 2
        pos.append(o)
      i += 1
  except OndError as e:
    sys.stderr.write("%s\n" % e)
    return 2
  except OSError as e:
    sys.stderr.write("cannot open cost file: %s\n" % e)
    return 2
  if len(pos) != 2:
    sys.stderr.write(USAGE)
    return 2

  if literal:
    a = pos[0].encode("utf-8", "surrogateescape")
    b = pos[1].encode("utf-8", "surrogateescape")
  else:
    try:
      a = open(pos[0], "rb").read()
      b = open(pos[1], "rb").read()
    except OSError as e:
      sys.stderr.write("cannot read: %s\n" % e)
      return 2

  try:
    if dist_only:
      cost, st = distance(a, b, c, engine)
      print("cost %d" % cost)
    else:
      cost, ops, st = align(a, b, c, engine)
      print("cost %d" % cost)
      print("cigar %s" % cigar(a, b, ops))
      if pretty:
        print()
        sys.stdout.write(rows(a, b, ops))
  except OndError as e:
    sys.stderr.write("%s\n" % e)
    return 1

  if verbose:
    sys.stderr.write("engine %s%s%s reduced_cost %d levels %d entries %d cells %d band_passes %d\n" %
                     (st.engine, ( "-dense" if st.dense else "" ), ( "+dp" if st.fallback else "" ), st.reduced_cost, st.levels,
                      st.entries, st.cells, st.band_passes))
  return 0


# Entry point for the installed ondedit-py command.
#
def cli():
  sys.exit(main(sys.argv))


if __name__ == "__main__":
  cli()
