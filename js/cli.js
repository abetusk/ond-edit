#!/usr/bin/env node
// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

//
// ondedit command line for Node (same options as the C program).
//

var readFileSync = require("fs").readFileSync;
var ond          = require("./ondedit.js");

const USAGE = `usage: cli.js [options] A B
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
`;

// Cost lines are bytes, as in the C program.
//
function latin1(s) {
  return Buffer.from(s, "utf8").toString("latin1");
}

function main(argv) {
  const c = new ond.Costs(), pos = [];
  let literal = false, distOnly = false, pretty = false, verbose = false, engine = "auto";

  try {
    for (let i = 0; i < argv.length; i++) {
      const o = argv[i];
      if      (o === "-s") { literal  = true; }
      else if (o === "-d") { distOnly = true; }
      else if (o === "-p") { pretty   = true; }
      else if (o === "-v") { verbose  = true; }
      else if ( (o === "-h") || (o === "--help") ) { process.stdout.write(USAGE); return 0; }
      else if ([ "-c", "-t", "-e", "--match", "--sub", "--ins", "--del" ].includes(o)) {
        if ((i + 1) >= argv.length) { process.stderr.write(o + " needs an argument\n"); return 2; }
        const v = argv[++i];
        if (o === "-c") {
          let text;
          try { text = readFileSync(v).toString("latin1"); }
          catch (e) { process.stderr.write("cannot open cost file '" + v + "'\n"); return 2; }
          c.applyText(text, v);
        }
        else if (o === "-t") { c.applyLine(latin1(v)); }
        else if (o === "-e") {
          if (!ond.ENGINES.includes(v)) { process.stderr.write("unknown engine '" + v + "'\n"); return 2; }
          engine = v;
        }
        else { c.applyLine(o.slice(2) + " " + latin1(v)); }
      }
      else if ( (o[0] === "-") && (o.length > 1) && (!literal) ) {
        process.stderr.write("unknown option '" + o + "'\n" + USAGE);
        return 2;
      }
      else {
        if (pos.length === 2) { process.stderr.write(USAGE); return 2; }
        pos.push(o);
      }
    }
  }
  catch (e) {
    if (e instanceof ond.OndError) { process.stderr.write(e.message + "\n"); return 2; }
    throw e;
  }
  if (pos.length !== 2) { process.stderr.write(USAGE); return 2; }

  let a, b;
  if (literal) {
    a = Buffer.from(pos[0], "utf8");
    b = Buffer.from(pos[1], "utf8");
  }
  else {
    try {
      a = readFileSync(pos[0]);
      b = readFileSync(pos[1]);
    }
    catch (e) {
      process.stderr.write("cannot read: " + e.message + "\n");
      return 2;
    }
  }

  let st;
  try {
    if (distOnly) {
      const r = ond.distance(a, b, c, engine);
      st = r.stats;
      process.stdout.write("cost " + r.cost + "\n");
    }
    else {
      const r = ond.align(a, b, c, engine);
      st = r.stats;
      process.stdout.write("cost " + r.cost + "\ncigar " + ond.cigar(a, b, r.ops) + "\n");
      if (pretty) { process.stdout.write("\n" + ond.rows(a, b, r.ops)); }
    }
  }
  catch (e) {
    if (e instanceof ond.OndError) { process.stderr.write(e.message + "\n"); return 1; }
    throw e;
  }

  if (verbose) {
    process.stderr.write("engine " + st.engine + ( st.dense ? "-dense" : "" ) + ( st.fallback ? "+dp" : "" ) +
                         " reduced_cost " + st.reducedCost + " levels " + st.levels +
                         " entries " + st.entries + " cells " + st.cells +
                         " band_passes " + st.bandPasses + "\n");
  }
  return 0;
}

process.exitCode = main(process.argv.slice(2));
