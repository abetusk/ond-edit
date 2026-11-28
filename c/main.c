// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

// ondedit command line.  Usage is in usage() and docs/API.md.
//

#include "ondedit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(FILE *fp) {
  fprintf(fp,
    "usage: ondedit [options] A B\n"
    "  A, B are file names (raw bytes), or the strings themselves with -s\n"
    "  -s            A and B are literal strings\n"
    "  -c FILE       apply cost lines from FILE\n"
    "  -t LINE       apply one cost line, e.g. -t 'sub a b 3'\n"
    "  --match V     cost of pairing identical characters\n"
    "  --sub V       cost of pairing different characters\n"
    "  --ins V       cost of inserting a character of B\n"
    "  --del V       cost of deleting a character of A\n"
    "  -d            distance only\n"
    "  -p            also print the alignment as rows\n"
    "  -e ENGINE     auto (default), wave, band, dp\n"
    "  -v            statistics on stderr\n"
    "  -h            this help\n"
    "Cost options apply in the order given, on top of Levenshtein costs\n"
    "(match 0, everything else 1).\n");
}

static unsigned char *read_file(const char *path, ond_i64 *len) {
  FILE          *fp = fopen(path, "rb");
  unsigned char *buf = NULL, *p;
  size_t         cap = 0, n = 0, r;

  if (!fp) { return NULL; }
  for (;;) {
    if ((n + 65536) > cap) {
      cap = ( cap ? (2 * cap) : 131072 );
      p = (unsigned char *)realloc(buf, cap);
      if (!p) { free(buf); fclose(fp); return NULL; }
      buf = p;
    }
    r = fread(buf + n, 1, cap - n, fp);
    n += r;
    if (r == 0) { break; }
  }
  fclose(fp);
  *len = (ond_i64)n;
  return buf;
}

int main(int argc, char **argv) {
  ond_costs     *c = (ond_costs *)malloc(sizeof(ond_costs));
  const char    *pos[2];
  int            npos = 0, literal = 0, dist_only = 0, pretty = 0, verbose = 0;
  int            engine = OND_AUTO, i;
  char           err[1500], line[1100];
  unsigned char *a, *b;
  ond_i64        n, m, cost;
  ond_stats      st;

  if (!c) { fprintf(stderr, "out of memory\n"); return 2; }
  ond_costs_default(c);

  for (i = 1; i < argc; i++) {
    const char *o = argv[i];

    if      (strcmp(o, "-s") == 0) { literal = 1; }
    else if (strcmp(o, "-d") == 0) { dist_only = 1; }
    else if (strcmp(o, "-p") == 0) { pretty = 1; }
    else if (strcmp(o, "-v") == 0) { verbose = 1; }
    else if ( (strcmp(o, "-h") == 0) || (strcmp(o, "--help") == 0) ) { usage(stdout); return 0; }
    else if ( (strcmp(o, "-c") == 0) || (strcmp(o, "-t") == 0) ||
              (strcmp(o, "-e") == 0) ||
              (strcmp(o, "--match") == 0) || (strcmp(o, "--sub") == 0) ||
              (strcmp(o, "--ins") == 0) || (strcmp(o, "--del") == 0) ) {
      int rc = 0;

      if ((i + 1) >= argc) { fprintf(stderr, "%s needs an argument\n", o); return 2; }
      i++;
      if (strcmp(o, "-c") == 0) {
        rc = ond_costs_file(c, argv[i], err, sizeof(err));
      }
      else if (strcmp(o, "-t") == 0) {
        rc = ond_costs_line(c, argv[i], err, sizeof(err));
      }
      else if (strcmp(o, "-e") == 0) {
        engine = ond_engine_parse(argv[i]);
        if (engine < 0) { fprintf(stderr, "unknown engine '%s'\n", argv[i]); return 2; }
      }
      else {
        snprintf(line, sizeof(line), "%s %s", o + 2, argv[i]);
        rc = ond_costs_line(c, line, err, sizeof(err));
      }
      if (rc < 0) { fprintf(stderr, "%s\n", err); return 2; }
    }
    else if ( (o[0] == '-') && (o[1] != '\0') && (!literal) ) {
      fprintf(stderr, "unknown option '%s'\n", o);
      usage(stderr);
      return 2;
    }
    else {
      if (npos == 2) { usage(stderr); return 2; }
      pos[npos++] = o;
    }
  }
  if (npos != 2) { usage(stderr); return 2; }

  if (literal) {
    n = (ond_i64)strlen(pos[0]);
    m = (ond_i64)strlen(pos[1]);
    a = (unsigned char *)pos[0];
    b = (unsigned char *)pos[1];
  }
  else {
    a = read_file(pos[0], &n);
    if (!a) { fprintf(stderr, "cannot read '%s'\n", pos[0]); return 2; }
    b = read_file(pos[1], &m);
    if (!b) { fprintf(stderr, "cannot read '%s'\n", pos[1]); return 2; }
  }

  if (dist_only) {
    if (ond_distance(a, n, b, m, c, engine, &cost, &st, err, sizeof(err)) < 0) {
      fprintf(stderr, "%s\n", err);
      return 1;
    }
    printf("cost %lld\n", (long long)cost);
  }
  else {
    char   *ops, *cig;
    ond_i64 nops;

    if (ond_align(a, n, b, m, c, engine, &cost, &ops, &nops, &st, err, sizeof(err)) < 0) {
      fprintf(stderr, "%s\n", err);
      return 1;
    }
    cig = ond_cigar(a, b, ops, nops);
    if (!cig) { fprintf(stderr, "out of memory\n"); return 1; }
    printf("cost %lld\n", (long long)cost);
    printf("cigar %s\n", cig);
    if (pretty) {
      char *rw = ond_rows(a, b, ops, nops, 60);
      if (!rw) { fprintf(stderr, "out of memory\n"); return 1; }
      printf("\n%s", rw);
      free(rw);
    }
    free(cig);
    free(ops);
  }

  if (verbose) {
    fprintf(stderr,
            "engine %s%s%s reduced_cost %lld levels %lld entries %lld cells %lld band_passes %lld\n",
            ond_engine_name(st.engine), ( st.dense ? "-dense" : "" ), ( st.fallback ? "+dp" : "" ), (long long)st.reduced_cost, (long long)st.levels,
            (long long)st.entries, (long long)st.cells, (long long)st.band_passes);
  }
  return 0;
}
