// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

// Run the JS library over a manifest of cases, one output line per
// (case, engine): "case engine cost cigar" or "case engine ERR".
//
// usage: node batch.mjs DIR MANIFEST ENGINES...
//

import { readFileSync, writeSync } from "node:fs";
import * as ond from "../js/ondedit.mjs";

const [ dir, man, ...engines ] = process.argv.slice(2);
for (const name of readFileSync(dir + "/" + man, "latin1").split(/\s+/).filter((s) => s)) {
  const a = readFileSync(dir + "/" + name + ".a");
  const b = readFileSync(dir + "/" + name + ".b");
  const c = new ond.Costs();
  c.applyText(readFileSync(dir + "/" + name + ".costs").toString("latin1"), name);
  for (const eng of engines) {
    let line;
    try {
      if (eng === "dp") {
        line = name + " " + eng + " " + ond.distance(a, b, c, "dp").cost + " -";
      }
      else {
        const r = ond.align(a, b, c, eng);
        line = name + " " + eng + " " + r.cost + " " + (ond.cigar(a, b, r.ops) || "-");
      }
    }
    catch (e) {
      if (!(e instanceof ond.OndError)) { throw e; }
      line = name + " " + eng + " ERR";
    }
    writeSync(1, line + "\n");
  }
}
