// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

// Library use from C: Levenshtein costs, then a per-character DNA table.
//
//   cc -O2 -I../../c -o example example.c ../../c/ondedit.c
//

#include "ondedit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int show(const char *A, const char *B, const ond_costs *c) {
  const unsigned char *a = (const unsigned char *)A, *b = (const unsigned char *)B;
  ond_i64    n = (ond_i64)strlen(A), m = (ond_i64)strlen(B), cost, nops;
  char       err[256], *ops, *cig, *rw;
  ond_stats  st;

  if (ond_align(a, n, b, m, c, OND_AUTO, &cost, &ops, &nops, &st, err, sizeof(err)) < 0) {
    fprintf(stderr, "%s\n", err);
    return -1;
  }
  cig = ond_cigar(a, b, ops, nops);
  rw  = ond_rows(a, b, ops, nops, 60);
  printf("%s -> %s\n", A, B);
  printf("engine %s%s\n", ond_engine_name(st.engine), ( st.dense ? "-dense" : "" ));
  printf("cost %lld\ncigar %s\n%s", (long long)cost, cig, rw);
  free(cig);
  free(rw);
  free(ops);
  return 0;
}

int main(void) {
  ond_costs  *c = (ond_costs *)malloc(sizeof(ond_costs));
  char        err[256];
  const char *dna[] = {
    "match 0", "sub 3",
    "sub A G 1", "sub G A 1", "sub C T 1", "sub T C 1",
    "ins 2", "del 2", "ins A 3", "del A 3", "ins G 1"
  };
  size_t i;

  if (!c) { return 1; }
  ond_costs_default(c);
  if (show("kitten", "sitting", c) < 0) { return 1; }

  for (i = 0; i < (sizeof(dna) / sizeof(dna[0])); i++) {
    if (ond_costs_line(c, dna[i], err, sizeof(err)) < 0) { fprintf(stderr, "%s\n", err); return 1; }
  }
  if (show("GATTACAGATTACA", "GACTATAGGATTCA", c) < 0) { return 1; }
  free(c);
  return 0;
}
