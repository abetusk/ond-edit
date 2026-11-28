// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

// Unit tests for the C library: the shared fixtures in test/cases.tsv,
// every engine, the cost-line parser and the helpers.
//
//   cc -O2 -Ic -o test/test_c test/test_c.c c/ondedit.c && test/test_c test/cases.tsv
//

#include "ondedit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails = 0, checks = 0;

#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; fprintf(stderr, "FAIL: " __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

static void fixtures(const char *path) {
  FILE      *fp = fopen(path, "r");
  static char line[1 << 16];
  ond_costs *c = (ond_costs *)malloc(sizeof(ond_costs));
  int        engines[4] = { OND_AUTO, OND_WAVE, OND_BAND, OND_DP }, e;

  if ( (!fp) || (!c) ) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
  while (fgets(line, sizeof(line), fp)) {
    char      *f[5], *p = line, err[1500], *ops, *l;
    int        nf = 0, ok;
    long long  expect;
    ond_i64    n, m, cost, nops;
    ond_stats  st;

    if ( (line[0] == '#') || (line[0] == '\n') ) { continue; }
    line[strcspn(line, "\n")] = '\0';
    f[nf++] = p;
    while ( (*p) && (nf < 5) ) { if (*p == '\t') { *p = '\0'; f[nf++] = p + 1; } p++; }
    if (nf != 5) { fprintf(stderr, "bad fixture line\n"); exit(2); }
    expect = atoll(f[3]);
    ond_costs_default(c);
    for (l = strtok(f[4], ";"); l; l = strtok(NULL, ";")) {
      if (ond_costs_line(c, l, err, sizeof(err)) < 0) { fprintf(stderr, "%s\n", err); exit(2); }
    }
    n = (ond_i64)strlen(f[1]);
    m = (ond_i64)strlen(f[2]);
    for (e = 0; e < 4; e++) {
      const unsigned char *a = (const unsigned char *)f[1], *b = (const unsigned char *)f[2];
      int rc = ond_distance(a, n, b, m, c, engines[e], &cost, &st, err, sizeof(err));
      if ( (rc < 0) && (engines[e] == OND_BAND) && strstr(err, "band engine needs") ) { continue; }
      CHECK( (rc == 0) && (cost == expect), "%s/%s distance %lld expected %lld", f[0],
             ond_engine_name(engines[e]), (long long)cost, expect);
      rc = ond_align(a, n, b, m, c, engines[e], &cost, &ops, &nops, &st, err, sizeof(err));
      CHECK( (rc == 0) && (cost == expect), "%s/%s align %lld expected %lld", f[0],
             ond_engine_name(engines[e]), (long long)cost, expect);
      if (rc == 0) {
        CHECK( ond_ops_cost(a, n, b, m, c, ops, nops, &ok) == expect && ok, "%s/%s ops cost", f[0],
               ond_engine_name(engines[e]));
        free(ops);
      }
    }
  }
  fclose(fp);
  free(c);
}

static void parser(void) {
  ond_costs  *c = (ond_costs *)malloc(sizeof(ond_costs));
  char        err[1500];
  const char *good[] = { "match 2", "sub 5", "sub a b 7   # comment", "match x 9", "ins 3", "ins 0x41 4",
                         "del 1 # a comment", "" };
  const char *bad[]  = { "sub", "sub a 1", "sub ab c 1", "ins 1 2 3", "match 1.5", "del 0xZZ 1",
                         "sub 2000000000", "frob 1" };
  size_t i;

  ond_costs_default(c);
  for (i = 0; i < (sizeof(good) / sizeof(good[0])); i++) {
    CHECK( ond_costs_line(c, good[i], err, sizeof(err)) == 0, "parser rejected '%s'", good[i]);
  }
  CHECK( c->sub['a']['a'] == 2, "match 2" );
  CHECK( c->sub['a']['c'] == 5, "sub 5" );
  CHECK( c->sub['a']['b'] == 7, "sub a b 7" );
  CHECK( c->sub['x']['x'] == 9, "match x 9" );
  CHECK( c->ins['A'] == 4, "ins 0x41 4" );
  CHECK( c->ins['B'] == 3, "ins 3" );
  for (i = 0; i < (sizeof(bad) / sizeof(bad[0])); i++) {
    CHECK( ond_costs_line(c, bad[i], err, sizeof(err)) < 0, "parser accepted '%s'", bad[i]);
  }
  free(c);
}

static void helpers(void) {
  ond_costs *c = (ond_costs *)malloc(sizeof(ond_costs));
  const unsigned char *a = (const unsigned char *)"kitten", *b = (const unsigned char *)"sitting";
  char      err[256], *ops, *cig, *rw;
  ond_i64   cost, nops;
  int       ok;

  ond_costs_default(c);
  CHECK( ond_align(a, 6, b, 7, c, OND_AUTO, &cost, &ops, &nops, NULL, err, sizeof(err)) == 0, "align" );
  cig = ond_cigar(a, b, ops, nops);
  rw  = ond_rows(a, b, ops, nops, 60);
  CHECK( strcmp(cig, "1X3=1X1=1I") == 0, "cigar %s", cig );
  CHECK( strcmp(rw, "A kitten-\n  .|||.| \nB sitting\n\n") == 0, "rows" );
  CHECK( (ond_ops_cost((const unsigned char *)"ab", 2, (const unsigned char *)"ab", 2, c, "M", 1, &ok), !ok), "short ops" );
  CHECK( ond_ops_cost((const unsigned char *)"ab", 2, (const unsigned char *)"ab", 2, c, "DDII", 4, &ok) == 4 && ok, "DDII" );
  CHECK( ond_engine_parse("fast") < 0, "engine parse" );
  free(cig); free(rw); free(ops); free(c);
}

int main(int argc, char **argv) {
  if (argc != 2) { fprintf(stderr, "usage: test_c CASES.tsv\n"); return 2; }
  fixtures(argv[1]);
  parser();
  helpers();
  printf("C unit tests: %d checks, %d failures\n", checks, fails);
  return ( fails ? 1 : 0 );
}
