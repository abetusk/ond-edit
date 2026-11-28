// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

// Output-sensitive global alignment with a per-character cost table.
//
// Engines (docs/ALGORITHM.md describes each one against this file):
//
//   wave  diagonal transition over a reduced cost table (Ukkonen 1985,
//         Myers 1986), alignment in linear space by splitting at the
//         step where an optimal path crosses half its cost (the cost-axis
//         checkpoint of Powell, Allison, Dix 1999)
//   band  banded DP with band doubling, alignment in linear space by
//         Hirschberg splitting inside the band
//   dp    plain quadratic DP, distance only, the reference
//

#include "ondedit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

typedef unsigned char u8;
typedef ond_i64       i64;

#define OND_INF       (INT64_MAX / 4)
#define OND_MAXCOST   1000000000LL
#define OND_BASECELLS 16384

static void seterr(char *err, size_t errlen, const char *msg) {
  if (err && errlen) { snprintf(err, errlen, "%s", msg); }
}

//------------------------------------------------------------------------
// cost table
//------------------------------------------------------------------------

void ond_costs_default(ond_costs *c) {
  int a, b;
  for (a = 0; a < 256; a++) {
    for (b = 0; b < 256; b++) { c->sub[a][b] = ( (a == b) ? 0 : 1 ); }
    c->ins[a] = 1;
    c->del[a] = 1;
  }
}

// A character token is one byte, or 0xHH.
//
static int parse_char(const char *t, int *ch) {
  size_t L = strlen(t);
  char  *end;
  long   v;

  if (L == 1) { *ch = (u8)t[0]; return 0; }
  if ( (L == 4) && (t[0] == '0') && ((t[1] == 'x') || (t[1] == 'X')) ) {
    if ( (!isxdigit((u8)t[2])) || (!isxdigit((u8)t[3])) ) { return -1; }
    v = strtol(t + 2, &end, 16);
    *ch = (int)v;
    return 0;
  }
  return -1;
}

static int parse_value(const char *t, i64 *v) {
  char     *end;
  long long x;

  errno = 0;
  x = strtoll(t, &end, 10);
  if ( (errno != 0) || (end == t) || (*end != '\0') ) { return -1; }
  if ( (x > OND_MAXCOST) || (x < -OND_MAXCOST) ) { return -1; }
  *v = (i64)x;
  return 0;
}

int ond_costs_line(ond_costs *c, const char *line, char *err, size_t errlen) {
  char  buf[1024], *tok[8], *p;
  int   nt = 0, a, b, x, y;
  i64   v;
  char  msg[1200];

  if (strlen(line) >= sizeof(buf)) { seterr(err, errlen, "cost line too long"); return -1; }
  strcpy(buf, line);

  // Tokens end at whitespace; a token starting with '#' starts a comment.
  //
  p = buf;
  while (*p) {
    while ( (*p) && isspace((u8)*p) ) { p++; }
    if ( (!*p) || (*p == '#') ) { break; }
    if (nt == 8) { nt++; break; }
    tok[nt++] = p;
    while ( (*p) && (!isspace((u8)*p)) ) { p++; }
    if (*p) { *p++ = '\0'; }
  }
  if (nt == 0) { return 0; }

  snprintf(msg, sizeof(msg), "bad cost line: '%s'", line);

  if ( (strcmp(tok[0], "match") == 0) || (strcmp(tok[0], "sub") == 0) ) {
    int is_match = ( tok[0][0] == 'm' );

    if (nt == 2) {
      if (parse_value(tok[1], &v) < 0) { seterr(err, errlen, msg); return -1; }
      for (a = 0; a < 256; a++) {
        for (b = 0; b < 256; b++) {
          if ( is_match == (a == b) ) { c->sub[a][b] = v; }
        }
      }
      return 0;
    }
    if ( is_match && (nt == 3) ) {
      if ( (parse_char(tok[1], &x) < 0) || (parse_value(tok[2], &v) < 0) ) {
        seterr(err, errlen, msg);
        return -1;
      }
      c->sub[x][x] = v;
      return 0;
    }
    if ( (!is_match) && (nt == 4) ) {
      if ( (parse_char(tok[1], &x) < 0) ||
           (parse_char(tok[2], &y) < 0) ||
           (parse_value(tok[3], &v) < 0) ) {
        seterr(err, errlen, msg);
        return -1;
      }
      c->sub[x][y] = v;
      return 0;
    }
    seterr(err, errlen, msg);
    return -1;
  }

  if ( (strcmp(tok[0], "ins") == 0) || (strcmp(tok[0], "del") == 0) ) {
    i64 *t = ( (tok[0][0] == 'i') ? c->ins : c->del );

    if (nt == 2) {
      if (parse_value(tok[1], &v) < 0) { seterr(err, errlen, msg); return -1; }
      for (a = 0; a < 256; a++) { t[a] = v; }
      return 0;
    }
    if (nt == 3) {
      if ( (parse_char(tok[1], &x) < 0) || (parse_value(tok[2], &v) < 0) ) {
        seterr(err, errlen, msg);
        return -1;
      }
      t[x] = v;
      return 0;
    }
  }

  seterr(err, errlen, msg);
  return -1;
}

int ond_costs_file(ond_costs *c, const char *path, char *err, size_t errlen) {
  FILE *fp = fopen(path, "r");
  char  line[1024], e2[1200];
  int   lineno = 0;

  if (!fp) {
    snprintf(e2, sizeof(e2), "cannot open cost file '%s'", path);
    seterr(err, errlen, e2);
    return -1;
  }
  while (fgets(line, sizeof(line), fp)) {
    lineno++;
    line[strcspn(line, "\r\n")] = '\0';
    if (ond_costs_line(c, line, e2, sizeof(e2)) < 0) {
      char e3[1400];
      snprintf(e3, sizeof(e3), "%s:%d: %s", path, lineno, e2);
      seterr(err, errlen, e3);
      fclose(fp);
      return -1;
    }
  }
  fclose(fp);
  return 0;
}

const char *ond_engine_name(int engine) {
  switch (engine) {
    case OND_AUTO:    return "auto";
    case OND_WAVE:    return "wave";
    case OND_BAND:    return "band";
    case OND_DP:      return "dp";
    case OND_TRIVIAL: return "trivial";
  }
  return "?";
}

int ond_engine_parse(const char *s) {
  if (strcmp(s, "auto") == 0) { return OND_AUTO; }
  if (strcmp(s, "wave") == 0) { return OND_WAVE; }
  if (strcmp(s, "band") == 0) { return OND_BAND; }
  if (strcmp(s, "dp")   == 0) { return OND_DP; }
  return -1;
}

//------------------------------------------------------------------------
// shared helpers
//------------------------------------------------------------------------

static void present(const u8 *s, i64 n, int *p) {
  i64 i;
  memset(p, 0, 256 * sizeof(int));
  for (i = 0; i < n; i++) { p[s[i]] = 1; }
}

static i64 gcd64(i64 x, i64 y) {
  while (y) { i64 t = x % y; x = y; y = t; }
  return x;
}

static i64 base_cost(const u8 *a, i64 n, const u8 *b, i64 m, const ond_costs *c) {
  i64 i, s = 0;
  for (i = 0; i < n; i++) { s += c->del[a[i]]; }
  for (i = 0; i < m; i++) { s += c->ins[b[i]]; }
  return s;
}

static int grow(void **v, size_t *cap, size_t need, size_t elem) {
  size_t nc;
  void  *p;

  if (need <= *cap) { return 0; }
  nc = ( (*cap) ? (*cap) : 64 );
  while (nc < need) { nc *= 2; }
  p = realloc(*v, nc * elem);
  if (!p) { return -1; }
  *v   = p;
  *cap = nc;
  return 0;
}

//------------------------------------------------------------------------
// reduction
//
// Every character of A is either deleted or paired, every character of B is
// either inserted or paired.  Moving del[a] and ins[b] onto the pairs,
//
//   r(a,b) = sub[a][b] - del[a] - ins[b],
//
// leaves deletions and insertions free and changes every alignment's cost by
// the constant base = sum del(A) + sum ins(B).  With p pairs and q indels,
// 2p + q = n + m, so subtracting lam = min r from each pair and adding -lam
// to each indel changes every cost by the further constant lam (n+m)/2
// after doubling:
//
//   w(a,b) = 2 (r(a,b) - lam) >= 0,   indel cost -lam,
//   original = base + (reduced + lam (n+m)) / 2.
//
// Dividing by G = gcd of all reduced costs keeps levels dense.  When
// lam >= 0, deleting all of A and inserting all of B is optimal.
//
//------------------------------------------------------------------------

typedef struct {
  ond_costs w;
  i64       g, lam, G, wmax;
  int       trivial;
  int       scaled;
  int       ident0;
  i64       unitX;
} reduced_t;

static void reduce(const u8 *a, i64 n, const u8 *b, i64 m, const ond_costs *c, reduced_t *R) {
  int pa[256], pb[256], x, y, first = 1;
  i64 lam = 0, G, r;

  present(a, n, pa);
  present(b, m, pb);

  for (x = 0; x < 256; x++) {
    if (!pa[x]) { continue; }
    for (y = 0; y < 256; y++) {
      if (!pb[y]) { continue; }
      r = c->sub[x][y] - c->del[x] - c->ins[y];
      if ( first || (r < lam) ) { lam = r; first = 0; }
    }
  }

  R->lam     = lam;
  R->trivial = ( first || (lam >= 0) );
  R->scaled  = 1;
  R->ident0  = 1;
  R->g = 1; R->G = 1; R->wmax = 0; R->unitX = 0;
  if (R->trivial) { return; }

  G = -lam;
  for (x = 0; x < 256; x++) {
    if (!pa[x]) { continue; }
    for (y = 0; y < 256; y++) {
      if (!pb[y]) { continue; }
      r = 2 * (c->sub[x][y] - c->del[x] - c->ins[y] - lam);
      G = gcd64(G, r);
    }
  }

  R->G = G;
  R->g = (-lam) / G;
  for (x = 0; x < 256; x++) {
    R->w.ins[x] = R->g;
    R->w.del[x] = R->g;
    if (!pa[x]) { continue; }
    for (y = 0; y < 256; y++) {
      if (!pb[y]) { continue; }
      r = 2 * (c->sub[x][y] - c->del[x] - c->ins[y] - lam) / G;
      R->w.sub[x][y] = r;
      if (r > R->wmax) { R->wmax = r; }
      if ( (x == y) && (r != 0) ) { R->scaled = 0; }
      if ( (r == 0) != (x == y) ) { R->ident0 = 0; }
      if (x != y) {
        if (R->unitX == 0) { R->unitX = r; }
        else if (R->unitX != r) { R->unitX = -1; }
      }
    }
  }

  // unitX > 0: identical pairs cost 0 and every unequal pair the same X,
  // the case the dense engine handles.  With no unequal pair present any X
  // works; take g.
  //
  if (!R->ident0)        { R->unitX = -1; }
  else if (R->unitX == 0) { R->unitX = R->g; }
  if (R->unitX < 0)      { R->unitX = 0; }
}

static i64 unreduce(const reduced_t *R, i64 s, i64 base, i64 n, i64 m) {
  return base + ( (R->G * s) + (R->lam * (n + m)) ) / 2;
}

//------------------------------------------------------------------------
// quadratic DP: reference distance in O(m) memory, and full traceback for
// the small base cases of both engines
//------------------------------------------------------------------------

static i64 dp_distance(const u8 *a, i64 n, const u8 *b, i64 m, const ond_costs *c,
                       ond_stats *st, int *oom) {
  i64 *row = (i64 *)malloc((size_t)(m + 1) * sizeof(i64));
  i64  i, j, diag, up, v, res;

  *oom = 0;
  if (!row) { *oom = 1; return 0; }
  row[0] = 0;
  for (j = 1; j <= m; j++) { row[j] = row[j - 1] + c->ins[b[j - 1]]; }
  for (i = 1; i <= n; i++) {
    diag   = row[0];
    row[0] = row[0] + c->del[a[i - 1]];
    for (j = 1; j <= m; j++) {
      up = row[j];
      v  = diag + c->sub[a[i - 1]][b[j - 1]];
      if ( (up + c->del[a[i - 1]]) < v ) { v = up + c->del[a[i - 1]]; }
      if ( (row[j - 1] + c->ins[b[j - 1]]) < v ) { v = row[j - 1] + c->ins[b[j - 1]]; }
      diag   = up;
      row[j] = v;
    }
  }
  if (st) { st->cells += n * m; }
  res = row[m];
  free(row);
  return res;
}

// Full-matrix DP with traceback, writing ops at ops[*pos...].
// Memory (n+1)(m+1); callers keep this small or one side of length <= 1.
//
static i64 dp_trace(const u8 *a, i64 n, const u8 *b, i64 m, const ond_costs *c,
                    char *ops, i64 *pos, ond_stats *st, int *oom) {
  i64  W = m + 1, i, j, v, res, k, cnt = 0;
  i64 *D = (i64 *)malloc((size_t)((n + 1) * (m + 1)) * sizeof(i64));
  char *rev;

  *oom = 0;
  if (!D) { *oom = 1; return 0; }
  D[0] = 0;
  for (j = 1; j <= m; j++) { D[j] = D[j - 1] + c->ins[b[j - 1]]; }
  for (i = 1; i <= n; i++) {
    D[i * W] = D[(i - 1) * W] + c->del[a[i - 1]];
    for (j = 1; j <= m; j++) {
      v = D[(i - 1) * W + (j - 1)] + c->sub[a[i - 1]][b[j - 1]];
      if ( (D[(i - 1) * W + j] + c->del[a[i - 1]]) < v ) { v = D[(i - 1) * W + j] + c->del[a[i - 1]]; }
      if ( (D[i * W + (j - 1)] + c->ins[b[j - 1]]) < v ) { v = D[i * W + (j - 1)] + c->ins[b[j - 1]]; }
      D[i * W + j] = v;
    }
  }
  if (st) { st->cells += n * m; }
  res = D[n * W + m];

  // Trace back from (n,m), preferring a pair, then a deletion.
  //
  rev = ops + *pos;
  i = n; j = m;
  while ( (i > 0) || (j > 0) ) {
    v = D[i * W + j];
    if ( (i > 0) && (j > 0) &&
         (v == (D[(i - 1) * W + (j - 1)] + c->sub[a[i - 1]][b[j - 1]])) ) {
      rev[cnt++] = 'M'; i--; j--;
    }
    else if ( (i > 0) && (v == (D[(i - 1) * W + j] + c->del[a[i - 1]])) ) {
      rev[cnt++] = 'D'; i--;
    }
    else {
      rev[cnt++] = 'I'; j--;
    }
  }
  for (k = 0; k < (cnt / 2); k++) {
    char t = rev[k];
    rev[k] = rev[cnt - 1 - k];
    rev[cnt - 1 - k] = t;
  }
  *pos += cnt;
  free(D);
  return res;
}

static int small_case(i64 n, i64 m) {
  return ( (n <= 1) || (m <= 1) || (((n + 1) * (m + 1)) <= OND_BASECELLS) );
}

//------------------------------------------------------------------------
// wave engine
//
// Entries are (diagonal k = x - y, x) at an integer score level s.  An
// entry is processed at its level only if it reaches further along its
// diagonal than anything processed before (reach[k]); it then slides over
// zero-cost pairs and pushes its three successors to levels s + w(pair),
// s + g, s + g.  Levels are a ring of buckets of size max(wmax, g) + 1.
//
// With a checkpoint level h > 0 each entry also carries the step on its
// path that crossed from below h to h or above: the source point (px,py)
// at level ps < h and the operation op.  The entry that reaches (n,m)
// is an optimal path, so that step splits the problem into two smaller
// ones with known optimal costs ps and T - ps - cost(op).
//
//------------------------------------------------------------------------

typedef struct { i64 k, x, px, py, ps; int op; } went;

typedef struct { went *v; size_t n, cap; } wvec;

static i64 run_ident(const u8 *a, i64 x, i64 n, const u8 *b, i64 y, i64 m) {
  i64 x0 = x;

#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
  while ( ((x + 8) <= n) && ((y + 8) <= m) ) {
    uint64_t u, v;
    memcpy(&u, a + x, 8);
    memcpy(&v, b + y, 8);
    if (u != v) { return (x - x0) + (__builtin_ctzll(u ^ v) / 8); }
    x += 8;
    y += 8;
  }
#endif
  while ( (x < n) && (y < m) && (a[x] == b[y]) ) { x++; y++; }
  return x - x0;
}

typedef struct {
  wvec  *ring;
  i64    C;
  int    oom;
} wq_t;

static void wq_push(wq_t *q, i64 lev, went e) {
  wvec *v = &q->ring[lev % q->C];
  if (grow((void **)&v->v, &v->cap, v->n + 1, sizeof(went)) < 0) { q->oom = 1; return; }
  v->v[v->n++] = e;
}

// Returns the optimal reduced cost, -1 when out of memory, or -2 once more
// than budget entries (budget > 0) have been processed.  With a known
// optimal cost T >= 0, entries that cannot reach the end diagonal n - m
// within T are dropped: from diagonal k at level s at least g |k - (n-m)|
// remains, and every point of an optimal path meets s + g |k-(n-m)| <= T.
//
static i64 wave_run(const u8 *a, i64 n, const u8 *b, i64 m, const reduced_t *R,
                    i64 h, i64 T, went *fin, i64 budget, ond_stats *st) {
  const ond_costs *w = &R->w;
  i64   g = R->g, s, C, i, x, y, k, idx, res = -1, used = 0;
  i64  *reach;
  wq_t  q;
  went  e0;

  C = ( (R->wmax > g) ? R->wmax : g ) + 1;
  reach  = (i64 *)malloc((size_t)(n + m + 1) * sizeof(i64));
  q.ring = (wvec *)calloc((size_t)C, sizeof(wvec));
  q.C    = C;
  q.oom  = 0;
  if ( (!reach) || (!q.ring) ) { free(reach); free(q.ring); return -1; }
  for (i = 0; i <= (n + m); i++) { reach[i] = -1; }

  memset(&e0, 0, sizeof(e0));
  wq_push(&q, 0, e0);

  for (s = 0; (!q.oom); s++) {
    wvec *cur = &q.ring[s % C];

    if (st) { st->levels++; }
    for (i = 0; i < (i64)cur->n; i++) {
      went e = cur->v[i];
      i64  cs[3];
      int  ops[3], np = 0, t;
      i64  nk[3], nx[3];

      k   = e.k;
      idx = k + m;
      if (e.x <= reach[idx]) { continue; }
      x = e.x;
      y = x - k;
      if (R->ident0) {
        x += run_ident(a, x, n, b, y, m);
        y  = x - k;
      }
      else {
        while ( (x < n) && (y < m) && (w->sub[a[x]][b[y]] == 0) ) { x++; y++; }
      }
      reach[idx] = x;
      if (st) { st->entries++; }
      used++;
      if ( (budget > 0) && (used > budget) ) { res = -2; goto done; }

      if ( (x == n) && (y == m) ) {
        if (fin) { *fin = e; }
        res = s;
        goto done;
      }

      if ( (x < n) && (y < m) ) { cs[np] = w->sub[a[x]][b[y]]; ops[np] = 'M'; nk[np] = k;     nx[np] = x + 1; np++; }
      if (x < n)                { cs[np] = g;                  ops[np] = 'D'; nk[np] = k + 1; nx[np] = x + 1; np++; }
      if (y < m)                { cs[np] = g;                  ops[np] = 'I'; nk[np] = k - 1; nx[np] = x;     np++; }

      for (t = 0; t < np; t++) {
        went ne = e;

        // A successor that cannot pass the current reach on its diagonal
        // would be discarded when its level comes up.
        //
        if (nx[t] <= reach[nk[t] + m]) { continue; }
        if (T >= 0) {
          i64 dk = nk[t] - (n - m);
          if ( (s + cs[t] + (g * ((dk < 0) ? -dk : dk))) > T ) { continue; }
        }
        ne.k = nk[t];
        ne.x = nx[t];
        if ( (h > 0) && (s < h) && ((s + cs[t]) >= h) ) {
          ne.px = x; ne.py = y; ne.ps = s; ne.op = ops[t];
        }
        wq_push(&q, s + cs[t], ne);
      }
    }
    cur->n = 0;
  }

done:
  for (i = 0; i < C; i++) { free(q.ring[i].v); }
  free(q.ring);
  free(reach);
  return ( q.oom ? -1 : res );
}

//------------------------------------------------------------------------
// dense wave engine
//
// When every unequal pair costs the same X (and identical pairs 0), the
// furthest point on diagonal k at reduced cost s can be pulled from three
// cells: cost s - X on k (pair), s - g on k - 1 (delete), s - g on k + 1
// (insert).  A candidate that does not pass the furthest point already
// reached on its diagonal is dropped, as in the general engine.  Ties
// prefer a pair, then a delete.
//
// Cells are visited in order of f = s + g |k - kend|, kend = n - m, the
// cost so far plus the least cost of reaching the end diagonal.  A cell's
// three sources have f - X, f - 2g or f (the last only for the source
// further from kend), so the cells with f <= S, S the optimal cost, are
// closed under their sources: visiting exactly those gives the values the
// plain cost order gives, and the end (n,m), which has f = s, is reached
// at f = S.  Within one f the cells further from kend come first.  A
// cell can hold a point only if s >= g |k|, so the cells visited are those
// with g |k| <= s <= S - g |k - kend|; when n = m that is about half of
// the cells g |k| <= s <= S that the plain cost order visits.
//
// Each f level is an array over its diagonals, in a ring of
// max(X, 2g) + 1 levels; the arrays span a window of diagonals that
// doubles as needed, so memory is O(max(X,g) S / g), not O(n + m).
//
//------------------------------------------------------------------------

#define OND_NEG (-1)

typedef struct { i64 px, py, ps, op; } dprov_t;

typedef struct {
  i64      lo, hi;
  i64     *x;
  dprov_t *p;
} dlev_t;

typedef struct {
  dlev_t *lev;
  i64    *reach;
  i64     C, wlo, whi;
  int     track;
} dwin_t;

static void dwin_free(dwin_t *D) {
  i64 i;
  if (D->lev) {
    for (i = 0; i < D->C; i++) { free(D->lev[i].x); free(D->lev[i].p); }
  }
  free(D->lev);
  free(D->reach);
}

// Re-home every array onto the diagonal window [wlo, whi].
//
static int dwin_resize(dwin_t *D, i64 wlo, i64 whi) {
  i64  W = whi - wlo + 1, i, k;
  i64 *nr = (i64 *)malloc((size_t)W * sizeof(i64));

  if (!nr) { return -1; }
  for (k = wlo; k <= whi; k++) {
    nr[k - wlo] = ( ((D->reach) && (k >= D->wlo) && (k <= D->whi)) ? D->reach[k - D->wlo] : -1 );
  }
  free(D->reach);
  D->reach = nr;

  for (i = 0; i < D->C; i++) {
    dlev_t  *L = &D->lev[i];
    i64     *x = (i64 *)malloc((size_t)W * sizeof(i64));
    dprov_t *p = NULL;

    if (!x) { return -1; }
    if (D->track) {
      p = (dprov_t *)malloc((size_t)W * sizeof(dprov_t));
      if (!p) { free(x); return -1; }
    }
    for (k = L->lo; k <= L->hi; k++) {
      x[k - wlo] = L->x[k - D->wlo];
      if (D->track) { p[k - wlo] = L->p[k - D->wlo]; }
    }
    free(L->x);
    free(L->p);
    L->x = x;
    L->p = p;
  }
  D->wlo = wlo;
  D->whi = whi;
  return 0;
}

static inline i64 dval(const dlev_t *L, i64 k, i64 wlo) {
  if ( (!L) || (k < L->lo) || (k > L->hi) ) { return OND_NEG; }
  return L->x[k - wlo];
}

typedef struct {
  const u8  *a, *b;
  i64        n, m, X, g, kend, h, hx;
  dwin_t    *D;
} dctx_t;

// Fill cell (f level held in Lf, diagonal k, cost s).  Lx holds the pair
// source level, Ld and Li the delete and insert source levels.  Returns 1
// when the cell reaches (n,m).
//
static inline int dense_cell(const dctx_t *Q, i64 k, i64 s, dlev_t *Lf,
                             const dlev_t *Lx, const dlev_t *Ld, const dlev_t *Li,
                             ond_i64 *valid) {
  dwin_t       *D = Q->D;
  i64           idx = k - D->wlo, cand = OND_NEG, t, sx = 0, sk = 0, sl = 0, x, y;
  int           op = 0;
  const dlev_t *src = NULL;

  if ( (s == 0) && (k == 0) ) {
    cand = 0;
  }
  else {
    if (s >= Q->X) {
      t = dval(Lx, k, D->wlo);
      if ( (t >= 0) && (t < Q->n) && ((t - k) < Q->m) ) {
        cand = t + 1; op = 'M'; sx = t; sk = k; sl = s - Q->X; src = Lx;
      }
    }
    if (s >= Q->g) {
      t = dval(Ld, k - 1, D->wlo);
      if ( (t >= 0) && (t < Q->n) && ((t + 1) > cand) ) {
        cand = t + 1; op = 'D'; sx = t; sk = k - 1; sl = s - Q->g; src = Ld;
      }
      t = dval(Li, k + 1, D->wlo);
      if ( (t >= 0) && ((t - k - 1) < Q->m) && (t > cand) ) {
        cand = t; op = 'I'; sx = t; sk = k + 1; sl = s - Q->g; src = Li;
      }
    }
  }

  if ( (cand < 0) || (cand <= D->reach[idx]) ) {
    Lf->x[idx] = OND_NEG;
    return 0;
  }
  x = cand;
  y = x - k;
  x += run_ident(Q->a, x, Q->n, Q->b, y, Q->m);
  y  = x - k;
  Lf->x[idx]    = x;
  D->reach[idx] = x;
  (*valid)++;

  if (D->track && (Q->hx > 0)) {
    dprov_t *pp = &Lf->p[idx];

    // Column checkpoint: the step from column hx - 1 to hx, or the point
    // (hx, hx - k) inside a run of matches that passes it ('P').
    //
    if ( (op != 0) && (sx < Q->hx) && (cand >= Q->hx) ) {
      pp->px = sx; pp->py = sx - sk; pp->ps = sl; pp->op = op;
    }
    else if ( (cand < Q->hx) && (x >= Q->hx) ) {
      pp->px = Q->hx; pp->py = Q->hx - k; pp->ps = s; pp->op = 'P';
    }
    else if (op != 0) {
      *pp = src->p[sk - D->wlo];
    }
    else {
      pp->px = 0; pp->py = 0; pp->ps = 0; pp->op = 0;
    }
  }
  else if (D->track) {
    dprov_t *pp = &Lf->p[idx];
    if ( (op != 0) && (sl < Q->h) && (s >= Q->h) ) {
      pp->px = sx; pp->py = sx - sk; pp->ps = sl; pp->op = op;
    }
    else if (op != 0) {
      *pp = src->p[sk - D->wlo];
    }
    else {
      pp->px = 0; pp->py = 0; pp->ps = 0; pp->op = 0;
    }
  }
  return ( (x == Q->n) && (y == Q->m) );
}

// Returns the optimal reduced cost, -1 when out of memory, or -2 once more
// than budget cells (budget > 0) have been visited.  T >= 0, when known,
// only sizes the window.  h > 0 records where the path crosses cost h,
// hx > 0 where it crosses column hx.
//
static i64 wave_dense(const u8 *a, i64 n, const u8 *b, i64 m, const reduced_t *R,
                      i64 h, i64 hx, i64 T, went *fin, i64 budget, ond_stats *st) {
  i64     X = R->unitX, g = R->g, kend = n - m, F, k, lo, hi, r, used = 0, res = -1, valid = 0;
  i64     a0 = ( (kend < 0) ? kend : 0 ), b0 = ( (kend > 0) ? kend : 0 ), span = b0 - a0;
  dwin_t  D;
  dctx_t  Q;

  memset(&D, 0, sizeof(D));
  D.C     = ( (X > (2 * g)) ? X : (2 * g) ) + 1;
  D.track = ( (h > 0) || (hx > 0) );
  D.lev   = (dlev_t *)calloc((size_t)D.C, sizeof(dlev_t));
  if (!D.lev) { return -1; }
  for (F = 0; F < D.C; F++) { D.lev[F].lo = 1; D.lev[F].hi = 0; }

  Q.a = a; Q.b = b; Q.n = n; Q.m = m; Q.X = X; Q.g = g; Q.kend = kend; Q.h = h; Q.hx = hx; Q.D = &D;

  r = ( (T >= 0) ? ((((T / g) - span) / 2) + 1) : 64 );
  if (r < 1) { r = 1; }
  D.wlo = 1; D.whi = 0;
  if (dwin_resize(&D, ( ((a0 - r) < -m) ? -m : (a0 - r) ), ( ((b0 + r) > n) ? n : (b0 + r) )) < 0) {
    dwin_free(&D);
    return -1;
  }

  for (F = 0; ; F++) {
    dlev_t *Lf = &D.lev[F % D.C];
    dlev_t *Lx = ( (F >= X)       ? &D.lev[(F - X) % D.C]       : NULL );
    dlev_t *L2 = ( (F >= (2 * g)) ? &D.lev[(F - (2 * g)) % D.C] : NULL );
    i64     K  = F / g, e;

    if (st) { st->levels++; }
    if (K < span) { Lf->lo = 1; Lf->hi = 0; continue; }
    e  = (K - span) / 2;
    lo = ( ((a0 - e) < -m) ? -m : (a0 - e) );
    hi = ( ((b0 + e) > n)  ?  n : (b0 + e) );
    if ( (lo < D.wlo) || (hi > D.whi) ) {
      while ( (((a0 - r) > -m) && ((a0 - r) > lo)) || (((b0 + r) < n) && ((b0 + r) < hi)) ) { r *= 2; }
      if (dwin_resize(&D, ( ((a0 - r) < -m) ? -m : (a0 - r) ), ( ((b0 + r) > n) ? n : (b0 + r) )) < 0) {
        res = -1;
        goto done;
      }
    }

    // This slot last held level F - C; from here on it is level F.
    //
    Lf->lo = lo;
    Lf->hi = hi;

    // Right of kend: the insert source (k+1) is at this level, so go
    // inward from hi.  Left of kend: the delete source (k-1) is at this
    // level, so go inward from lo.  kend last.
    //
    for (k = hi; k > kend; k--) {
      dense_cell(&Q, k, F - (g * (k - kend)), Lf, Lx, L2, Lf, &valid);
    }
    for (k = lo; k < kend; k++) {
      dense_cell(&Q, k, F - (g * (kend - k)), Lf, Lx, Lf, L2, &valid);
    }
    if (dense_cell(&Q, kend, F, Lf, Lx, Lf, Lf, &valid)) {
      if (fin) {
        i64 idx = kend - D.wlo;
        memset(fin, 0, sizeof(*fin));
        if (D.track) {
          fin->px = Lf->p[idx].px; fin->py = Lf->p[idx].py; fin->ps = Lf->p[idx].ps; fin->op = (int)Lf->p[idx].op;
        }
      }
      res = F;
      goto done;
    }

    used += (hi - lo + 1);
    if ( (budget > 0) && (used > budget) ) { res = -2; goto done; }
  }

done:
  if (st) { st->entries += valid; }
  dwin_free(&D);
  return res;
}

static int wave_align_rec(const u8 *a, i64 n, const u8 *b, i64 m, const reduced_t *R,
                          i64 T, char *ops, i64 *pos, ond_stats *st);

// Emit the alignment of an optimal path of cost T split by fin: either a
// point (op 'P') or a step from (px,py) at cost ps.
//
static int wave_split(const u8 *a, i64 n, const u8 *b, i64 m, const reduced_t *R,
                      i64 T, const went *fin, char *ops, i64 *pos, ond_stats *st) {
  i64 c, lx, ly;

  if (wave_align_rec(a, fin->px, b, fin->py, R, fin->ps, ops, pos, st) < 0) { return -1; }
  if (fin->op == 'P') {
    return wave_align_rec(a + fin->px, n - fin->px, b + fin->py, m - fin->py, R, T - fin->ps, ops, pos, st);
  }
  ops[(*pos)++] = (char)fin->op;
  if (fin->op == 'M')      { c = R->w.sub[a[fin->px]][b[fin->py]]; lx = fin->px + 1; ly = fin->py + 1; }
  else if (fin->op == 'D') { c = R->g; lx = fin->px + 1; ly = fin->py; }
  else                     { c = R->g; lx = fin->px; ly = fin->py + 1; }
  return wave_align_rec(a + lx, n - lx, b + ly, m - ly, R, T - fin->ps - c, ops, pos, st);
}

static int wave_align_rec(const u8 *a, i64 n, const u8 *b, i64 m, const reduced_t *R,
                          i64 T, char *ops, i64 *pos, ond_stats *st) {
  went fin;
  i64  i, s, h;

  if (n == 0) { for (i = 0; i < m; i++) { ops[(*pos)++] = 'I'; } return 0; }
  if (m == 0) { for (i = 0; i < n; i++) { ops[(*pos)++] = 'D'; } return 0; }
  if (T == 0) {
    if (n != m) { return -1; }
    for (i = 0; i < n; i++) { ops[(*pos)++] = 'M'; }
    return 0;
  }
  if (small_case(n, m)) {
    int oom;
    s = dp_trace(a, n, b, m, &R->w, ops, pos, st, &oom);
    return ( ((!oom) && (s == T)) ? 0 : -1 );
  }

  h = (T + 1) / 2;
  s = ( (R->unitX > 0) ? wave_dense(a, n, b, m, R, h, 0, T, &fin, 0, st)
                       : wave_run(a, n, b, m, R, h, T, &fin, 0, st) );
  if ( (s != T) || (fin.op == 0) ) { return -1; }
  return wave_split(a, n, b, m, R, T, &fin, ops, pos, st);
}

//------------------------------------------------------------------------
// band engine
//
// Needs pair costs >= 0 and indel costs >= g >= 1.  A path that leaves the
// diagonal band [min(0,n-m) - e, max(0,n-m) + e] makes at least
// |n-m| + 2e + 2 indels, so costs at least g (|n-m| + 2e + 2); a banded
// optimum at or below that bound is the optimum.  e doubles until it is.
//
//------------------------------------------------------------------------

typedef struct {
  const u8        *a, *b, *ra, *rb;
  i64              N, M, g;
  const ond_costs *c;
  ond_stats       *st;
} bctx;

// Banded DP from (0,0) through row `rows` over diagonals [klo,khi].
// prev and cur each hold khi-klo+3 values: one INF sentinel on each side
// of the band.  The last row is returned as a pointer to its first band
// cell (indexed by k - klo), or NULL once every cell of a row exceeds
// bound.
//
static i64 *band_rows(const u8 *a, const u8 *b, i64 m, const ond_costs *c,
                      i64 klo, i64 khi, i64 rows, i64 bound,
                      i64 *prev, i64 *cur, ond_stats *st) {
  i64        W = khi - klo + 1, i, j, jlo, jhi, idx, v, t, rmin, dcost;
  i64       *tmp;
  const i64 *subrow, *ins = c->ins;

  // Shift past the left sentinel so that index -1 and W are valid.
  //
  prev++;
  cur++;

  for (idx = -1; idx <= W; idx++) { cur[idx] = OND_INF; }
  jhi = ( (-klo < m) ? -klo : m );
  v = 0;
  for (j = 0; j <= jhi; j++) {
    if (j > 0) { v += ins[b[j - 1]]; }
    cur[(-j) - klo] = v;
  }

  for (i = 1; i <= rows; i++) {
    tmp = prev; prev = cur; cur = tmp;
    for (idx = -1; idx <= W; idx++) { cur[idx] = OND_INF; }
    jlo    = ( ((i - khi) > 0) ? (i - khi) : 0 );
    jhi    = ( ((i - klo) < m) ? (i - klo) : m );
    subrow = c->sub[a[i - 1]];
    dcost  = c->del[a[i - 1]];
    rmin   = OND_INF;

    // Column 0 can only be entered by a deletion.
    //
    if (jlo == 0) {
      idx = i - klo;
      v   = prev[idx - 1] + dcost;
      if (v > OND_INF) { v = OND_INF; }
      cur[idx] = v;
      rmin     = v;
      jlo      = 1;
    }

    // Sentinels make every neighbour readable; sums past INF are clamped.
    //
    for (j = jlo; j <= jhi; j++) {
      idx = i - j - klo;
      v   = prev[idx] + subrow[b[j - 1]];
      t   = prev[idx - 1] + dcost;
      if (t < v) { v = t; }
      t   = cur[idx + 1] + ins[b[j - 1]];
      if (t < v) { v = t; }
      if (v > OND_INF) { v = OND_INF; }
      cur[idx] = v;
      if (v < rmin) { rmin = v; }
    }
    if (st) { st->cells += (jhi - jlo + 1); }
    if (rmin > bound) { return NULL; }
  }
  return cur;
}

static void band_limits(i64 n, i64 m, i64 e, i64 *klo, i64 *khi) {
  i64 lo = ( (n < m) ? (n - m) : 0 ) - e;
  i64 hi = ( (n > m) ? (n - m) : 0 ) + e;
  *klo = ( (lo < -m) ? -m : lo );
  *khi = ( (hi > n)  ?  n : hi );
}

static i64 band_distance(const u8 *a, i64 n, const u8 *b, i64 m, const ond_costs *c,
                         i64 g, ond_stats *st) {
  i64  dn = ( (n > m) ? (n - m) : (m - n) ), klo, khi, bound, res;
  i64  e = ( ((dn / 2) > 16) ? (dn / 2) : 16 );
  i64 *p0, *p1, *row;
  int  oom;

  // Starting at e >= |n-m|/2 keeps each pass within a constant factor of
  // its 2e term, so the passes form a geometric series.
  //
  for (;;) {

    // Once the band would cover a quarter of the grid, run the plain DP
    // over all of it.
    //
    if ( (8 * e) >= (n + m) ) {
      if (st) { st->band_passes++; }
      res = dp_distance(a, n, b, m, c, st, &oom);
      return ( oom ? -1 : res );
    }
    band_limits(n, m, e, &klo, &khi);
    bound = g * (dn + (2 * e) + 2);
    p0 = (i64 *)malloc((size_t)(khi - klo + 3) * sizeof(i64));
    p1 = (i64 *)malloc((size_t)(khi - klo + 3) * sizeof(i64));
    if ( (!p0) || (!p1) ) { free(p0); free(p1); return -1; }
    if (st) { st->band_passes++; }

    row = band_rows(a, b, m, c, klo, khi, n, bound, p0, p1, st);
    res = ( row ? row[(n - m) - klo] : OND_INF );
    free(p0);
    free(p1);
    if (res <= bound) { return res; }
    e *= 2;
  }
}

static int band_align_rec(const bctx *X, i64 i0, i64 n, i64 j0, i64 m, i64 T,
                          char *ops, i64 *pos) {
  const u8 *a = X->a + i0, *b = X->b + j0;
  const u8 *ra = X->ra + (X->N - i0 - n), *rb = X->rb + (X->M - j0 - m);
  i64  i, dn, Wd, e, klo, khi, im, j, jlo, jhi, k, best = OND_INF, bj = -1, bf = 0, bb = 0;
  i64 *p0, *p1, *q0, *q1, *F, *Bv;

  if (n == 0) { for (i = 0; i < m; i++) { ops[(*pos)++] = 'I'; } return 0; }
  if (m == 0) { for (i = 0; i < n; i++) { ops[(*pos)++] = 'D'; } return 0; }
  if (small_case(n, m)) {
    int oom;
    i64 s = dp_trace(a, n, b, m, X->c, ops, pos, X->st, &oom);
    return ( ((!oom) && (s == T)) ? 0 : -1 );
  }

  dn = ( (n > m) ? (n - m) : (m - n) );
  Wd = T / X->g;
  if (Wd < dn) { return -1; }
  e = (Wd - dn) / 2;
  band_limits(n, m, e, &klo, &khi);

  p0 = (i64 *)malloc((size_t)(khi - klo + 3) * sizeof(i64));
  p1 = (i64 *)malloc((size_t)(khi - klo + 3) * sizeof(i64));
  q0 = (i64 *)malloc((size_t)(khi - klo + 3) * sizeof(i64));
  q1 = (i64 *)malloc((size_t)(khi - klo + 3) * sizeof(i64));
  if ( (!p0) || (!p1) || (!q0) || (!q1) ) { free(p0); free(p1); free(q0); free(q1); return -1; }

  // Forward to the middle row, and backward (on the reversed strings, whose
  // band is the same set of diagonals) to the same row.
  //
  im = n / 2;
  F  = band_rows(a,  b,  m, X->c, klo, khi, im,     OND_INF, p0, p1, X->st);
  Bv = band_rows(ra, rb, m, X->c, klo, khi, n - im, OND_INF, q0, q1, X->st);

  jlo = ( ((im - khi) > 0) ? (im - khi) : 0 );
  jhi = ( ((im - klo) < m) ? (im - klo) : m );
  for (j = jlo; j <= jhi; j++) {
    i64 kr, f, r;
    k  = im - j;
    kr = (n - m) - k;
    if ( (kr < klo) || (kr > khi) ) { continue; }
    f = F[k - klo];
    r = Bv[kr - klo];
    if ( (f >= OND_INF) || (r >= OND_INF) ) { continue; }
    if ( (f + r) < best ) { best = f + r; bj = j; bf = f; bb = r; }
  }
  free(p0); free(p1); free(q0); free(q1);
  if ( (best != T) || (bj < 0) ) { return -1; }

  if (band_align_rec(X, i0, im, j0, bj, bf, ops, pos) < 0) { return -1; }
  return band_align_rec(X, i0 + im, n - im, j0 + bj, m - bj, bb, ops, pos);
}

// Linear-space alignment in the band given the optimal cost T.
//
static int band_align_top(const u8 *a, i64 n, const u8 *b, i64 m, const ond_costs *c,
                          i64 g, i64 T, char *ops, i64 *pos, ond_stats *st) {
  bctx X;
  u8  *ra = (u8 *)malloc((size_t)n + 1), *rb = (u8 *)malloc((size_t)m + 1);
  i64  i;
  int  rc = -1;

  if ( ra && rb ) {
    for (i = 0; i < n; i++) { ra[i] = a[n - 1 - i]; }
    for (i = 0; i < m; i++) { rb[i] = b[m - 1 - i]; }
    X.a = a; X.b = b; X.ra = ra; X.rb = rb;
    X.N = n; X.M = m; X.g = g; X.c = c; X.st = st;
    rc = band_align_rec(&X, 0, n, 0, m, T, ops, pos);
  }
  free(ra);
  free(rb);
  return rc;
}

//------------------------------------------------------------------------
// engine choice and public entry points
//
// In auto mode the wave engine gets a budget of about n m / 64 entries
// (n m / 12 cells for the dense engine; see auto_budget).  Past it, the strings
// are far apart and a full DP over the reduced costs is cheaper; the
// alignment then comes from Hirschberg splitting inside the band that the
// known optimal cost allows.
//
//------------------------------------------------------------------------

// Distance pass of the wave engine: dense when the table allows it.
//
static i64 wave_top(const u8 *a, i64 n, const u8 *b, i64 m, const reduced_t *R,
                    i64 budget, ond_stats *st) {
  if (R->unitX > 0) {
    if (st) { st->dense = 1; }
    return wave_dense(a, n, b, m, R, 0, 0, -1, NULL, budget, st);
  }
  return wave_run(a, n, b, m, R, 0, -1, NULL, budget, st);
}

static i64 auto_budget(const reduced_t *R, i64 n, i64 m) {

  // A dense cell costs about 10 DP cells, a general-engine entry about 48.
  //
  if (R->unitX > 0) { return ( (n / 4) * (m / 3) ) + 4096; }
  return ( (n / 8) * (m / 8) ) + 4096;
}

// Band needs pair costs >= 0 and indel costs >= 1 on the characters
// present; *g gets the smallest indel cost.
//
static int band_ok(const u8 *a, i64 n, const u8 *b, i64 m, const ond_costs *c, i64 *g) {
  int pa[256], pb[256], x, y;
  i64 gm = OND_INF;

  present(a, n, pa);
  present(b, m, pb);
  for (x = 0; x < 256; x++) {
    if (pa[x]) {
      if (c->del[x] < 1) { return 0; }
      if (c->del[x] < gm) { gm = c->del[x]; }
    }
    if (pb[x]) {
      if (c->ins[x] < 1) { return 0; }
      if (c->ins[x] < gm) { gm = c->ins[x]; }
    }
  }
  for (x = 0; x < 256; x++) {
    if (!pa[x]) { continue; }
    for (y = 0; y < 256; y++) {
      if ( pb[y] && (c->sub[x][y] < 0) ) { return 0; }
    }
  }
  *g = gm;
  return 1;
}

static int choose(const u8 *a, i64 n, const u8 *b, i64 m, const ond_costs *c, int engine,
                  const reduced_t *R, i64 *g, char *err, size_t errlen) {
  int bok;

  if (engine == OND_DP) { return OND_DP; }
  if (R->trivial) { return OND_TRIVIAL; }
  bok = band_ok(a, n, b, m, c, g);
  if (engine == OND_BAND) {
    if (!bok) {
      seterr(err, errlen, "band engine needs pair costs >= 0 and insert/delete costs >= 1");
      return -1;
    }
    return OND_BAND;
  }
  if (engine == OND_WAVE) { return OND_WAVE; }
  if (R->scaled) { return OND_WAVE; }
  return ( bok ? OND_BAND : OND_WAVE );
}

int ond_distance(const unsigned char *a, ond_i64 n,
                 const unsigned char *b, ond_i64 m,
                 const ond_costs *c, int engine,
                 ond_i64 *cost, ond_stats *st,
                 char *err, size_t errlen) {
  reduced_t *R = (reduced_t *)malloc(sizeof(reduced_t));
  ond_stats  dummy;
  i64        base, s, g = 1;
  int        eng;

  if (!st) { st = &dummy; }
  memset(st, 0, sizeof(*st));
  if (!R) { seterr(err, errlen, "out of memory"); return -1; }

  base = base_cost(a, n, b, m, c);
  reduce(a, n, b, m, c, R);
  eng = choose(a, n, b, m, c, engine, R, &g, err, errlen);
  if (eng < 0) { free(R); return -1; }
  st->engine = eng;

  if (eng == OND_DP) {
    int oom;
    s = dp_distance(a, n, b, m, c, st, &oom);
    if (oom) { free(R); seterr(err, errlen, "out of memory"); return -1; }
    *cost = s;
  }
  else if (eng == OND_TRIVIAL) {
    *cost = base;
  }
  else if (eng == OND_WAVE) {
    int oom = 0;

    s = wave_top(a, n, b, m, R, ( (engine == OND_AUTO) ? auto_budget(R, n, m) : 0 ), st);
    if (s == -2) {
      st->fallback = 1;
      s = dp_distance(a, n, b, m, &R->w, st, &oom);
    }
    if ( oom || (s < 0) ) { free(R); seterr(err, errlen, "out of memory"); return -1; }
    st->reduced_cost = s;
    *cost = unreduce(R, s, base, n, m);
  }
  else {
    s = band_distance(a, n, b, m, c, g, st);
    if (s < 0) { free(R); seterr(err, errlen, "out of memory"); return -1; }
    *cost = s;
  }
  free(R);
  return 0;
}

int ond_align(const unsigned char *a, ond_i64 n,
              const unsigned char *b, ond_i64 m,
              const ond_costs *c, int engine,
              ond_i64 *cost, char **ops_out, ond_i64 *nops, ond_stats *st,
              char *err, size_t errlen) {
  reduced_t *R = (reduced_t *)malloc(sizeof(reduced_t));
  ond_stats  dummy;
  char      *ops;
  i64        base, s, g = 1, pos = 0, i, chk;
  int        eng, rc = 0, ok;

  if (!st) { st = &dummy; }
  memset(st, 0, sizeof(*st));
  ops = (char *)malloc((size_t)(n + m + 1));
  if ( (!R) || (!ops) ) { free(R); free(ops); seterr(err, errlen, "out of memory"); return -1; }

  base = base_cost(a, n, b, m, c);
  reduce(a, n, b, m, c, R);
  eng = choose(a, n, b, m, c, engine, R, &g, err, errlen);
  if (eng < 0) { free(R); free(ops); return -1; }
  st->engine = eng;

  if (eng == OND_DP) {
    if ( ((n + 1) * (m + 1)) > (1LL << 24) ) {
      seterr(err, errlen, "dp engine aligns only up to 2^24 cells; use -d for distance");
      rc = -1;
    }
    else {
      int oom;
      s = dp_trace(a, n, b, m, c, ops, &pos, st, &oom);
      if (oom) { rc = -1; }
      *cost = s;
    }
  }
  else if (eng == OND_TRIVIAL) {
    for (i = 0; i < n; i++) { ops[pos++] = 'D'; }
    for (i = 0; i < m; i++) { ops[pos++] = 'I'; }
    *cost = base;
  }
  else if (eng == OND_WAVE) {
    int  oom = 0, split = 0;
    went fin;

    // Dense tables skip the separate distance pass: the first pass finds
    // the cost and where the optimal path crosses column n/2.
    //
    if ( (R->unitX > 0) && (!small_case(n, m)) ) {
      st->dense = 1;
      split = 1;
      s = wave_dense(a, n, b, m, R, 0, n / 2, -1, &fin, ( (engine == OND_AUTO) ? auto_budget(R, n, m) : 0 ), st);
    }
    else {
      s = wave_top(a, n, b, m, R, ( (engine == OND_AUTO) ? auto_budget(R, n, m) : 0 ), st);
    }
    if ( split && (s >= 0) ) {
      st->reduced_cost = s;
      *cost = unreduce(R, s, base, n, m);
      rc = ( (fin.op == 0) ? -1 : wave_split(a, n, b, m, R, s, &fin, ops, &pos, st) );
    }
    else if (s == -2) {
      st->fallback = 1;
      s = dp_distance(a, n, b, m, &R->w, st, &oom);
      if ( oom ) { rc = -1; }
      else {
        st->reduced_cost = s;
        *cost = unreduce(R, s, base, n, m);
        rc = band_align_top(a, n, b, m, &R->w, R->g, s, ops, &pos, st);
      }
    }
    else if (s < 0) { rc = -1; }
    else {
      st->reduced_cost = s;
      *cost = unreduce(R, s, base, n, m);
      rc = wave_align_rec(a, n, b, m, R, s, ops, &pos, st);
    }
  }
  else {
    s = band_distance(a, n, b, m, c, g, st);
    if (s < 0) { rc = -1; }
    else {
      *cost = s;
      rc = band_align_top(a, n, b, m, c, g, s, ops, &pos, st);
    }
  }
  free(R);

  if (rc < 0) {
    free(ops);
    seterr(err, errlen, "internal error or out of memory during alignment");
    return -1;
  }

  // The alignment must consume both strings and cost what was reported.
  //
  chk = ond_ops_cost(a, n, b, m, c, ops, pos, &ok);
  if ( (!ok) || (chk != *cost) ) {
    free(ops);
    seterr(err, errlen, "internal error: alignment does not reproduce the cost");
    return -1;
  }
  *ops_out = ops;
  *nops    = pos;
  return 0;
}

ond_i64 ond_ops_cost(const unsigned char *a, ond_i64 n,
                     const unsigned char *b, ond_i64 m,
                     const ond_costs *c, const char *ops, ond_i64 nops, int *ok) {
  i64 i, x = 0, y = 0, s = 0;

  *ok = 1;
  for (i = 0; i < nops; i++) {
    if (ops[i] == 'M') {
      if ( (x >= n) || (y >= m) ) { *ok = 0; return -1; }
      s += c->sub[a[x]][b[y]]; x++; y++;
    }
    else if (ops[i] == 'D') {
      if (x >= n) { *ok = 0; return -1; }
      s += c->del[a[x]]; x++;
    }
    else if (ops[i] == 'I') {
      if (y >= m) { *ok = 0; return -1; }
      s += c->ins[b[y]]; y++;
    }
    else {
      *ok = 0;
      return -1;
    }
  }
  if ( (x != n) || (y != m) ) { *ok = 0; return -1; }
  return s;
}

char *ond_cigar(const unsigned char *a, const unsigned char *b,
                const char *ops, ond_i64 nops) {
  size_t cap = 64, len = 0;
  char  *out = (char *)malloc(cap), sym, prev = 0;
  i64    i, x = 0, y = 0, run = 0;
  char   num[32];

  if (!out) { return NULL; }
  out[0] = '\0';
  for (i = 0; i <= nops; i++) {
    if (i < nops) {
      if (ops[i] == 'M') { sym = ( (a[x] == b[y]) ? '=' : 'X' ); x++; y++; }
      else if (ops[i] == 'D') { sym = 'D'; x++; }
      else { sym = 'I'; y++; }
    }
    else {
      sym = 0;
    }
    if ( (sym != prev) && (run > 0) ) {
      int L = snprintf(num, sizeof(num), "%lld%c", (long long)run, prev);
      if (grow((void **)&out, &cap, len + (size_t)L + 1, 1) < 0) { free(out); return NULL; }
      memcpy(out + len, num, (size_t)L);
      len += (size_t)L;
      out[len] = '\0';
      run = 0;
    }
    prev = sym;
    run++;
  }
  return out;
}

char *ond_rows(const unsigned char *a, const unsigned char *b,
               const char *ops, ond_i64 nops, ond_i64 width) {
  i64    nblk = ( (nops + width - 1) / width ), i, x = 0, y = 0, start, L;
  size_t cap  = (size_t)(nblk * (3 * (width + 3) + 1)) + 1, len = 0;
  char  *out  = (char *)malloc(cap), *ra, *rm, *rb;

  if (!out) { return NULL; }
  ra = (char *)malloc((size_t)width + 1);
  rm = (char *)malloc((size_t)width + 1);
  rb = (char *)malloc((size_t)width + 1);
  if ( (!ra) || (!rm) || (!rb) ) { free(out); free(ra); free(rm); free(rb); return NULL; }

  for (start = 0; start < nops; start += width) {
    L = 0;
    for (i = start; (i < nops) && (i < (start + width)); i++) {
      unsigned char ca = '-', cb = '-';
      char          mk = ' ';
      if (ops[i] == 'M') {
        ca = a[x++];
        cb = b[y++];
        mk = ( (ca == cb) ? '|' : '.' );
      }
      else if (ops[i] == 'D') { ca = a[x++]; }
      else                    { cb = b[y++]; }
      ra[L] = ( ((ca >= 32) && (ca < 127)) ? (char)ca : '?' );
      rb[L] = ( ((cb >= 32) && (cb < 127)) ? (char)cb : '?' );
      rm[L] = mk;
      L++;
    }
    ra[L] = rm[L] = rb[L] = '\0';
    len += (size_t)snprintf(out + len, cap - len, "A %s\n  %s\nB %s\n\n", ra, rm, rb);
  }
  out[len] = '\0';
  free(ra); free(rm); free(rb);
  return out;
}
