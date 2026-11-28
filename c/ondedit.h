// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

// Output-sensitive global alignment with a per-character cost table.
//
// A is the source string, B the target string.  An alignment is a sequence
// of operations:
//
//   'M'  pair A[x] with B[y]   (cost sub[A[x]][B[y]]; a match when equal)
//   'D'  delete A[x]           (cost del[A[x]])
//   'I'  insert B[y]           (cost ins[B[y]])
//
// Costs are integers.  docs/API.md documents these functions and
// docs/ALGORITHM.md the algorithms.
//

#ifndef ONDEDIT_H
#define ONDEDIT_H

#include <stddef.h>
#include <stdint.h>

typedef int64_t ond_i64;

typedef struct {
  ond_i64 sub[256][256];
  ond_i64 ins[256];
  ond_i64 del[256];
} ond_costs;

enum {
  OND_AUTO = 0,
  OND_WAVE = 1,
  OND_BAND = 2,
  OND_DP   = 3,
  OND_TRIVIAL = 4
};

typedef struct {
  int     engine;
  ond_i64 reduced_cost;
  ond_i64 levels;
  ond_i64 entries;
  ond_i64 cells;
  ond_i64 band_passes;
  int     fallback;
  int     dense;
} ond_stats;

void ond_costs_default(ond_costs *c);

// Apply one line of the cost language (see docs/API.md).
// Returns 0 on success, -1 with a message in err on failure.
//
int ond_costs_line(ond_costs *c, const char *line, char *err, size_t errlen);
int ond_costs_file(ond_costs *c, const char *path, char *err, size_t errlen);

const char *ond_engine_name(int engine);
int         ond_engine_parse(const char *s);

// Optimal alignment cost.  Returns 0 on success, -1 with a message in err.
//
int ond_distance(const unsigned char *a, ond_i64 n,
                 const unsigned char *b, ond_i64 m,
                 const ond_costs *c, int engine,
                 ond_i64 *cost, ond_stats *st,
                 char *err, size_t errlen);

// Optimal alignment.  *ops receives a malloc'd string over {M,D,I}
// (not NUL-terminated beyond *nops) that the caller frees.
//
int ond_align(const unsigned char *a, ond_i64 n,
              const unsigned char *b, ond_i64 m,
              const ond_costs *c, int engine,
              ond_i64 *cost, char **ops, ond_i64 *nops, ond_stats *st,
              char *err, size_t errlen);

// Cost of an operation string under c, or -1 in *ok when the string does not
// consume exactly A and B.
//
ond_i64 ond_ops_cost(const unsigned char *a, ond_i64 n,
                     const unsigned char *b, ond_i64 m,
                     const ond_costs *c, const char *ops, ond_i64 nops, int *ok);

// Run-length CIGAR over {=,X,I,D}.  Returns a malloc'd NUL-terminated string.
//
char *ond_cigar(const unsigned char *a, const unsigned char *b,
                const char *ops, ond_i64 nops);

// The alignment as blocks of three rows (A, marks, B), width columns per
// block: '|' equal pair, '.' unequal pair, '-' a gap; bytes outside
// printable ASCII show as '?'.  Returns a malloc'd NUL-terminated string.
//
char *ond_rows(const unsigned char *a, const unsigned char *b,
               const char *ops, ond_i64 nops, ond_i64 width);

#endif
