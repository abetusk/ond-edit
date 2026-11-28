// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

// Unit tests for the JS library: the shared fixtures in test/cases.tsv,
// every engine, the cost-line parser and the helpers.
//
//   node --test test/test_js.mjs
//

import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { createRequire } from "node:module";
import * as ond from "../js/ondedit.mjs";

const legacy = createRequire(import.meta.url)("../js/ondedit.js");

const CASES = readFileSync(new URL("./cases.tsv", import.meta.url)).toString("latin1")
  .split("\n").filter((l) => l && !l.startsWith("#")).map((l) => {
    const f = l.split("\t");
    return { name: f[0], a: ond.bytes(f[1]), b: ond.bytes(f[2]), cost: Number(f[3]),
             lines: f[4].split(";").filter((x) => x) };
  });

function costsOf(lines) {
  const c = new ond.Costs();
  for (const l of lines) { c.applyLine(l); }
  return c;
}

test("fixtures, every engine", () => {
  for (const k of CASES) {
    const c = costsOf(k.lines);
    for (const eng of ond.ENGINES) {
      let d, r;
      try {
        d = ond.distance(k.a, k.b, c, eng).cost;
        r = ond.align(k.a, k.b, c, eng);
      }
      catch (e) {
        assert.equal(eng, "band", k.name + "/" + eng + ": " + e.message);
        assert.match(e.message, /band engine needs/);
        continue;
      }
      assert.equal(d, k.cost, k.name + "/" + eng);
      assert.equal(r.cost, k.cost, k.name + "/" + eng);
      assert.equal(ond.opsCost(k.a, k.b, c, r.ops), k.cost, k.name + "/" + eng);
    }
  }
});

test("parser forms", () => {
  const c = new ond.Costs();
  for (const l of [ "match 2", "sub 5", "sub a b 7   # comment", "match x 9", "ins 3", "ins 0x41 4",
                    "del 1 # a comment" ]) { c.applyLine(l); }
  const o = (s) => s.charCodeAt(0);
  assert.equal(c.sub[o("a") * 256 + o("a")], 2);
  assert.equal(c.sub[o("a") * 256 + o("c")], 5);
  assert.equal(c.sub[o("a") * 256 + o("b")], 7);
  assert.equal(c.sub[o("x") * 256 + o("x")], 9);
  assert.equal(c.ins[o("A")], 4);
  assert.equal(c.ins[o("B")], 3);
});

test("parser errors", () => {
  const c = new ond.Costs();
  for (const bad of [ "sub", "sub a 1", "sub ab c 1", "ins 1 2 3", "match 1.5", "del 0xZZ 1",
                      "sub 2000000000", "frob 1" ]) {
    assert.throws(() => c.applyLine(bad), ond.OndError, bad);
  }
  assert.throws(() => c.applyText("sub 1\nins x\n", "t"), /t:2:/);
});

test("import and require give the same API", () => {
  const names = Object.keys(ond).filter((k) => k !== "default").sort();
  assert.deepEqual(names, Object.keys(legacy).sort());
  assert.deepEqual(Object.keys(ond.default).sort(), names);
  const a = ond.align("GATTACAGATTACA", "GACTATAGGATTCA"), b = legacy.align("GATTACAGATTACA", "GACTATAGGATTCA");
  assert.equal(a.ops, b.ops);
});

test("helpers", () => {
  const r = ond.align("kitten", "sitting");
  assert.equal(r.cost, 3);
  assert.equal(ond.cigar("kitten", "sitting", r.ops), "1X3=1X1=1I");
  assert.equal(ond.rows("kitten", "sitting", r.ops), "A kitten-\n  .|||.| \nB sitting\n\n");
  assert.equal(ond.distance("café", "cafe").cost, 2);
  const c = new ond.Costs();
  assert.equal(ond.opsCost("ab", "ab", c, "M"), null);
  assert.equal(ond.opsCost("ab", "ab", c, "MMM"), null);
  assert.equal(ond.opsCost("ab", "ab", c, "DDII"), 4);
  assert.throws(() => ond.distance("a", "b", null, "fast"), ond.OndError);
});
