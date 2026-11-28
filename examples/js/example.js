// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

// Library use from JavaScript with require (Node): Levenshtein costs, then
// a per-character DNA table.  examples/js/example.mjs is the same program
// with import.
//
//   node examples/js/example.js
//

var ondedit = require("../../js/ondedit.js");

function show(A, B, c) {
  var r = ondedit.align(A, B, c);
  process.stdout.write(A + " -> " + B + "\n");
  process.stdout.write("engine " + r.stats.engine + ( r.stats.dense ? "-dense" : "" ) + "\n");
  process.stdout.write("cost " + r.cost + "\n");
  process.stdout.write("cigar " + ondedit.cigar(A, B, r.ops) + "\n");
  process.stdout.write(ondedit.rows(A, B, r.ops));
}

var c = new ondedit.Costs();
show("kitten", "sitting", c);

c.applyText([
  "match 0",
  "sub 3",
  "sub A G 1",
  "sub G A 1",
  "sub C T 1",
  "sub T C 1",
  "ins 2",
  "del 2",
  "ins A 3",
  "del A 3",
  "ins G 1"
].join("\n"));
show("GATTACAGATTACA", "GACTATAGGATTCA", c);
