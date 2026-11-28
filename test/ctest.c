// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

// Randomized cross-check of the wave, band and auto engines against the
// quadratic DP.  ond_align itself verifies that each alignment consumes
// both strings and reproduces the reported cost.
//
// usage: ctest SEED TRIALS MAXLEN
//

#include "../c/ondedit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long long rs;

static unsigned long long rnd(void) {
  rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
  return rs;
}

static long long ri(long long lo, long long hi) {
  return lo + (long long)(rnd() % (unsigned long long)(hi - lo + 1));
}

static const char *ALPHA = "ACGTacgtXYZ";

// Table families, chosen to exercise each branch of the reduction.
//
static int make_costs(ond_costs *c, int fam, int sig) {
  int x, y;

  ond_costs_default(c);
  switch (fam) {
    case 0:
      break;
    case 1: {
      long long M = ri(-3, 3), S = ri(-3, 8), I = ri(-2, 6), D = ri(-2, 6);
      for (x = 0; x < 256; x++) {
        for (y = 0; y < 256; y++) { c->sub[x][y] = ( (x == y) ? M : S ); }
        c->ins[x] = I; c->del[x] = D;
      }
      break;
    }
    case 2: {
      long long I = ri(1, 6), D = ri(1, 6);
      for (x = 0; x < sig; x++) {
        for (y = 0; y < sig; y++) {
          c->sub[(int)ALPHA[x]][(int)ALPHA[y]] = ( (x == y) ? 0 : ri(1, 9) );
        }
      }
      for (x = 0; x < 256; x++) { c->ins[x] = I; c->del[x] = D; }
      break;
    }
    case 3:
      for (x = 0; x < sig; x++) {
        for (y = 0; y < sig; y++) {
          c->sub[(int)ALPHA[x]][(int)ALPHA[y]] = ( (x == y) ? 0 : ri(0, 9) );
        }
        c->ins[(int)ALPHA[x]] = ri(1, 7);
        c->del[(int)ALPHA[x]] = ri(1, 7);
      }
      break;
    case 4:
      for (x = 0; x < sig; x++) {
        for (y = 0; y < sig; y++) {
          c->sub[(int)ALPHA[x]][(int)ALPHA[y]] = ri(-6, 9);
        }
        c->ins[(int)ALPHA[x]] = ri(-3, 7);
        c->del[(int)ALPHA[x]] = ri(-3, 7);
      }
      break;
    case 5:
      for (x = 0; x < 256; x++) {
        for (y = 0; y < 256; y++) {
          int lx = ( ((x >= 'A') && (x <= 'Z')) ? (x + 32) : x );
          int ly = ( ((y >= 'A') && (y <= 'Z')) ? (y + 32) : y );
          c->sub[x][y] = ( (lx == ly) ? 0 : 2 );
        }
      }
      break;
  }
  return 0;
}

static void make_pair(unsigned char *a, ond_i64 *n, unsigned char *b, ond_i64 *m,
                      long long maxlen, int sig) {
  long long i, L = ri(0, maxlen), mode = ri(0, 3), j = 0;
  double    p = (double)ri(0, 30) / 100.0;

  if (mode == 0) {
    *n = L;
    *m = ri(0, maxlen);
    for (i = 0; i < *n; i++) { a[i] = (unsigned char)ALPHA[ri(0, sig - 1)]; }
    for (i = 0; i < *m; i++) { b[i] = (unsigned char)ALPHA[ri(0, sig - 1)]; }
    return;
  }

  // A periodic or homopolymer source when mode is 2 or 3.
  //
  *n = L;
  for (i = 0; i < L; i++) {
    if (mode == 1)      { a[i] = (unsigned char)ALPHA[ri(0, sig - 1)]; }
    else if (mode == 2) { a[i] = (unsigned char)ALPHA[i % ((sig > 1) ? 2 : 1)]; }
    else                { a[i] = (unsigned char)ALPHA[0]; }
  }

  // B is A with substitutions, insertions and deletions at rate p.
  //
  for (i = 0; i < L; i++) {
    double u = (double)(rnd() % 1000000) / 1000000.0;
    if (j >= maxlen) { break; }
    if (u < (p / 3)) { b[j++] = (unsigned char)ALPHA[ri(0, sig - 1)]; }
    else if (u < (2 * p / 3)) { continue; }
    else if (u < p) { b[j++] = a[i]; if (j < maxlen) { b[j++] = (unsigned char)ALPHA[ri(0, sig - 1)]; } }
    else { b[j++] = a[i]; }
  }
  *m = j;
}

int main(int argc, char **argv) {
  long long   seed, trials, maxlen, t;
  ond_i64     n, m, ref, got, nops;
  unsigned char *a, *b;
  ond_costs  *c = (ond_costs *)malloc(sizeof(ond_costs));
  char        err[1500], *ops;
  ond_stats   st;
  long long   bad = 0, runs = 0, eng_runs[5] = { 0, 0, 0, 0, 0 }, fallbacks = 0, banded = 0, hsplit = 0, dsplit = 0;
  int         engines[3] = { OND_WAVE, OND_BAND, OND_AUTO }, e;

  if (argc != 4) { fprintf(stderr, "usage: ctest SEED TRIALS MAXLEN\n"); return 2; }
  seed   = atoll(argv[1]);
  trials = atoll(argv[2]);
  maxlen = atoll(argv[3]);
  rs     = (unsigned long long)seed * 2654435761ULL + 88172645463325252ULL;
  a = (unsigned char *)malloc((size_t)maxlen + 1);
  b = (unsigned char *)malloc((size_t)maxlen + 1);

  for (t = 0; t < trials; t++) {
    int fam = (int)ri(0, 5), sig = (int)ri(1, 4);

    if (fam == 5) { sig = (int)ri(2, 8); }
    make_costs(c, fam, sig);
    make_pair(a, &n, b, &m, maxlen, sig);
    if (ond_distance(a, n, b, m, c, OND_DP, &ref, &st, err, sizeof(err)) < 0) {
      fprintf(stderr, "dp failed: %s\n", err);
      return 1;
    }

    for (e = 0; e < 3; e++) {
      int rc;

      rc = ond_distance(a, n, b, m, c, engines[e], &got, &st, err, sizeof(err));
      if ( (rc < 0) && (engines[e] == OND_BAND) && strstr(err, "band engine needs") ) { continue; }
      runs++;
      eng_runs[st.engine]++;
      if (st.fallback) { fallbacks++; }
      if ( (st.engine == OND_BAND) && ((n + m) > 128) ) { banded++; }
      if ( (rc < 0) || (got != ref) ) {
        bad++;
        if (bad <= 5) {
          fprintf(stderr, "DIST MISMATCH trial %lld fam %d engine %s n %lld m %lld ref %lld got %lld %s\n",
                  t, fam, ond_engine_name(engines[e]), (long long)n, (long long)m, (long long)ref, (long long)got, ( (rc < 0) ? err : "" ));
        }
        continue;
      }
      rc = ond_align(a, n, b, m, c, engines[e], &got, &ops, &nops, &st, err, sizeof(err));
      if ( (rc < 0) || (got != ref) ) {
        bad++;
        if (bad <= 5) {
          fprintf(stderr, "ALIGN FAIL trial %lld fam %d engine %s n %lld m %lld ref %lld got %lld %s\n",
                  t, fam, ond_engine_name(engines[e]), (long long)n, (long long)m, (long long)ref, (long long)got, ( (rc < 0) ? err : "" ));
        }
        continue;
      }
      if ( ((st.engine == OND_BAND) || st.fallback) && (((n + 1) * (m + 1)) > 16384) ) { hsplit++; }
      if ( st.dense && (!st.fallback) && (n > 1) && (m > 1) && (((n + 1) * (m + 1)) > 16384) ) { dsplit++; }
      free(ops);
    }
  }
  printf("seed %lld trials %lld maxlen %lld runs %lld (wave %lld band %lld trivial %lld; auto fallback %lld, banded rows %lld, band split %lld, dense split %lld) failures %lld\n",
         seed, trials, maxlen, runs, eng_runs[OND_WAVE], eng_runs[OND_BAND], eng_runs[OND_TRIVIAL],
         fallbacks, banded, hsplit, dsplit, bad);
  return ( bad ? 1 : 0 );
}
