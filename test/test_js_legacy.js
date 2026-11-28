// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

// The plain-script form js/ondedit.js, loaded the legacy ways:
//
//   require            the shared fixtures, every engine
//   <script> global    run in a fresh context with no module or define;
//                      it must define ondedit on the global object
//   AMD                run with a define() that records the factory
//
// and js/ondedit.mjs must be the file js/make_esm.js generates from it.
//
//   node test/test_js_legacy.js
//

var fs   = require("fs");
var path = require("path");
var vm   = require("vm");
var cp   = require("child_process");

var ROOT   = path.join(__dirname, "..");
var SRC    = fs.readFileSync(path.join(ROOT, "js", "ondedit.js"), "utf8");
var checks = 0, fails = 0;

function check(cond, msg) {
  checks++;
  if (!cond) { fails++; console.log("FAIL: " + msg); }
}

// require: every fixture, every engine.
//
var ond   = require("../js/ondedit.js");
var cases = fs.readFileSync(path.join(__dirname, "cases.tsv")).toString("latin1").split("\n");
cases.forEach(function (line) {
  if ( (!line) || (line[0] === "#") ) { return; }
  var f = line.split("\t"), a = ond.bytes(f[1]), b = ond.bytes(f[2]), c = new ond.Costs();
  f[4].split(";").forEach(function (l) { if (l) { c.applyLine(l); } });
  ond.ENGINES.forEach(function (eng) {
    var r;
    try {
      r = ond.align(a, b, c, eng);
    }
    catch (e) {
      check( (eng === "band") && /band engine needs/.test(e.message), f[0] + "/" + eng + ": " + e.message);
      return;
    }
    check(r.cost === Number(f[3]), f[0] + "/" + eng + " cost " + r.cost);
    check(ond.opsCost(a, b, c, r.ops) === r.cost, f[0] + "/" + eng + " ops");
  });
});

// <script> global: a context without module, exports or define.
//
var win = { TextEncoder: TextEncoder };
vm.createContext(win);
vm.runInContext(SRC, win);
check( (typeof win.ondedit === "object") && (typeof win.ondedit.align === "function"), "global ondedit defined" );
if (win.ondedit) {
  var g = vm.runInContext("var r = ondedit.align('kitten', 'sitting'); r.cost + ' ' + ondedit.cigar('kitten', 'sitting', r.ops)", win);
  check(g === "3 1X3=1X1=1I", "global align: " + g);
}

// AMD: define([], factory).
//
var amd = { TextEncoder: TextEncoder, result: null };
amd.define = function (deps, factory) { amd.result = factory(); };
amd.define.amd = {};
vm.createContext(amd);
vm.runInContext(SRC, amd);
check( (amd.result !== null) && (amd.result.distance("flaw", "lawn").cost === 2), "AMD factory" );
check( !("ondedit" in amd), "AMD does not set a global" );

// The ES module is generated from this file.
//
var r = cp.spawnSync(process.execPath, [ path.join(ROOT, "js", "make_esm.js"), "--check" ]);
check(r.status === 0, "js/ondedit.mjs out of date: " + r.stderr);

console.log("JS legacy loading tests: " + checks + " checks, " + fails + " failures");
process.exitCode = ( fails ? 1 : 0 );
