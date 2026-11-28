// SPDX-License-Identifier: CC0-1.0
//
// To the extent possible under law, the authors have waived all copyright
// and related or neighboring rights to this file (CC0 1.0 Universal, see
// LICENSE).
//

// Output-sensitive global alignment with a per-character cost table.
//
// A port of c/ondedit.c with the same control flow, so that both produce
// the same alignment for the same input.  docs/ALGORITHM.md describes the
// algorithms.
//
// Strings are Uint8Array (a Node Buffer works) or JS strings (taken as
// UTF-8).  Costs are JS numbers, so every possible total must stay below
// 2^53; distance() and align() check a bound and throw when an input could
// pass it.
//
// This one file loads three ways:
//
//   Node:     var ondedit = require("./ondedit.js");
//   browser:  <script src="ondedit.js"></script>   (defines window.ondedit)
//   AMD:      define(["ondedit"], function (ondedit) { ... });
//
// js/ondedit.mjs, the ES module form, is generated from this file by
// js/make_esm.js.
//
//   var c = new ondedit.Costs();
//   c.applyLine("sub a b 3");
//   var r = ondedit.align("kitten", "sitting", c);
//   console.log(r.cost, ondedit.cigar("kitten", "sitting", r.ops));
//

(function (root, factory) {
  if ( (typeof module === "object") && module.exports ) {
    module.exports = factory();
  }
  else if ( (typeof define === "function") && define.amd ) {
    define([], factory);
  }
  else {
    root.ondedit = factory();
  }
}( ( (typeof globalThis !== "undefined") ? globalThis : this ), function () {
  "use strict";

  // ---- begin body: js/make_esm.js copies the lines up to "end body" ----
  //

  const INF       = Math.floor(Number.MAX_SAFE_INTEGER / 4);
  const MAXCOST   = 1000000000;
  const BASECELLS = 16384;

  const ENGINES = [ "auto", "wave", "band", "dp" ];

  class OndError extends Error {}

  const OP_M = 77, OP_D = 68, OP_I = 73, OP_P = 80;

  function newStats() {
    return { engine: "?", reducedCost: 0, levels: 0, entries: 0, cells: 0, bandPasses: 0, fallback: false, dense: false };
  }

  // Latin-1 bytes of a JS string, one byte per UTF-16 unit (low 8 bits), or
  // UTF-8 when utf8 is true.
  //
  function bytes(s, utf8) {
    if (utf8) { return new TextEncoder().encode(s); }
    const out = new Uint8Array(s.length);
    for (let i = 0; i < s.length; i++) { out[i] = s.charCodeAt(i) & 0xFF; }
    return out;
  }

  //------------------------------------------------------------------------
  // cost table
  //------------------------------------------------------------------------

  class Costs {

    // sub is flat: sub[a*256 + b] is the cost of pairing A-byte a with
    // B-byte b.  Defaults are Levenshtein: match 0, everything else 1.
    //
    constructor() {
      this.sub = new Float64Array(65536).fill(1);
      for (let a = 0; a < 256; a++) { this.sub[a * 256 + a] = 0; }
      this.ins = new Float64Array(256).fill(1);
      this.del = new Float64Array(256).fill(1);
    }

    // line is a string of byte values (Latin-1); see docs/API.md.
    //
    applyLine(line) {
      const toks = [];
      for (const t of line.split(/[ \t\n\v\f\r]+/)) {
        if (t === "") { continue; }
        if (t[0] === "#") { break; }
        toks.push(t);
      }
      if (toks.length === 0) { return; }
      const bad = new OndError("bad cost line: '" + line + "'");
      const kw = toks[0], nt = toks.length;

      if ( (kw === "match") || (kw === "sub") ) {
        const isMatch = ( kw === "match" );
        if (nt === 2) {
          const v = parseValue(toks[1], bad);
          for (let a = 0; a < 256; a++) {
            for (let b = 0; b < 256; b++) {
              if (isMatch === (a === b)) { this.sub[a * 256 + b] = v; }
            }
          }
          return;
        }
        if ( isMatch && (nt === 3) ) {
          const x = parseChar(toks[1], bad);
          this.sub[x * 256 + x] = parseValue(toks[2], bad);
          return;
        }
        if ( (!isMatch) && (nt === 4) ) {
          const x = parseChar(toks[1], bad), y = parseChar(toks[2], bad);
          this.sub[x * 256 + y] = parseValue(toks[3], bad);
          return;
        }
        throw bad;
      }

      if ( (kw === "ins") || (kw === "del") ) {
        const t = ( (kw === "ins") ? this.ins : this.del );
        if (nt === 2) { t.fill(parseValue(toks[1], bad)); return; }
        if (nt === 3) { t[parseChar(toks[1], bad)] = parseValue(toks[2], bad); return; }
      }
      throw bad;
    }

    // text is the file content as a Latin-1 string.
    //
    applyText(text, name) {
      const lines = text.split("\n");
      for (let i = 0; i < lines.length; i++) {
        try {
          this.applyLine(lines[i].replace(/\r$/, ""));
        }
        catch (e) {
          throw new OndError((name || "costs") + ":" + (i + 1) + ": " + e.message);
        }
      }
    }
  }

  // A character token is one byte, or 0xHH.
  //
  function parseChar(t, bad) {
    if (t.length === 1) { return t.charCodeAt(0) & 0xFF; }
    if (/^0[xX][0-9a-fA-F]{2}$/.test(t)) { return parseInt(t.slice(2), 16); }
    throw bad;
  }

  function parseValue(t, bad) {
    if (!/^[+-]?[0-9]+$/.test(t)) { throw bad; }
    const v = Number(t);
    if ( (v > MAXCOST) || (v < -MAXCOST) ) { throw bad; }
    return v;
  }

  //------------------------------------------------------------------------
  // reduction (see c/ondedit.c for the derivation)
  //------------------------------------------------------------------------

  function present(s) {
    const p = new Uint8Array(256);
    for (let i = 0; i < s.length; i++) { p[s[i]] = 1; }
    const out = [];
    for (let x = 0; x < 256; x++) { if (p[x]) { out.push(x); } }
    return out;
  }

  function gcd(x, y) {
    while (y) { const t = x % y; x = y; y = t; }
    return x;
  }

  function reduce(a, b, c) {
    const sa = present(a), sb = present(b);
    const R  = { lam: null, trivial: true, scaled: true, ident0: true, g: 1, G: 1, wmax: 0, unitX: 0, sub: null, w: null };

    let lam = null;
    for (const x of sa) {
      for (const y of sb) {
        const r = c.sub[x * 256 + y] - c.del[x] - c.ins[y];
        if ( (lam === null) || (r < lam) ) { lam = r; }
      }
    }
    R.lam     = lam;
    R.trivial = ( (lam === null) || (lam >= 0) );
    if (R.trivial) { return R; }

    let G = -lam;
    for (const x of sa) {
      for (const y of sb) {
        G = gcd(G, 2 * (c.sub[x * 256 + y] - c.del[x] - c.ins[y] - lam));
      }
    }
    R.G   = G;
    R.g   = (-lam) / G;
    R.sub = new Float64Array(65536);
    for (const x of sa) {
      for (const y of sb) {
        const r = 2 * (c.sub[x * 256 + y] - c.del[x] - c.ins[y] - lam) / G;
        R.sub[x * 256 + y] = r;
        if (r > R.wmax) { R.wmax = r; }
        if ( (x === y) && (r !== 0) ) { R.scaled = false; }
        if ( (r === 0) !== (x === y) ) { R.ident0 = false; }
        if (x !== y) {
          if (R.unitX === 0) { R.unitX = r; }
          else if (R.unitX !== r) { R.unitX = -1; }
        }
      }
    }

    // unitX > 0: identical pairs cost 0 and every unequal pair the same X,
    // the case the dense engine handles.  With no unequal pair present any X
    // works; take g.
    //
    if (!R.ident0)            { R.unitX = -1; }
    else if (R.unitX === 0)   { R.unitX = R.g; }
    if (R.unitX < 0)          { R.unitX = 0; }

    // The reduced table as a Costs object, for the DP paths.
    //
    const w = Object.create(Costs.prototype);
    w.sub = R.sub;
    w.ins = new Float64Array(256).fill(R.g);
    w.del = new Float64Array(256).fill(R.g);
    R.w   = w;
    return R;
  }

  function unreduce(R, s, base, n, m) {
    return base + ((R.G * s) + (R.lam * (n + m))) / 2;
  }

  function baseCost(a, b, c) {
    let s = 0;
    for (let i = 0; i < a.length; i++) { s += c.del[a[i]]; }
    for (let i = 0; i < b.length; i++) { s += c.ins[b[i]]; }
    return s;
  }

  // Every partial cost, original or reduced, is at most 4 (n+m) max|cost|
  // in absolute value; keep that below 2^53 / 8 so INF sums stay exact too.
  //
  function checkRange(a, b, c) {
    let mx = 1;
    for (let i = 0; i < 65536; i++) { mx = Math.max(mx, Math.abs(c.sub[i])); }
    for (let i = 0; i < 256; i++) { mx = Math.max(mx, Math.abs(c.ins[i]), Math.abs(c.del[i])); }
    if ((4 * (a.length + b.length + 1) * mx) > (Number.MAX_SAFE_INTEGER / 8)) {
      throw new OndError("input too large for exact JS numbers: (n+m) * max|cost| must stay below 2^48");
    }
  }

  //------------------------------------------------------------------------
  // quadratic DP
  //------------------------------------------------------------------------

  function dpDistance(a, b, c, st) {
    const n = a.length, m = b.length, sub = c.sub, ins = c.ins, del = c.del;
    const row = new Float64Array(m + 1);
    for (let j = 1; j <= m; j++) { row[j] = row[j - 1] + ins[b[j - 1]]; }
    for (let i = 1; i <= n; i++) {
      const ai = a[i - 1], so = ai * 256, dc = del[ai];
      let diag = row[0];
      row[0] = row[0] + dc;
      for (let j = 1; j <= m; j++) {
        const up = row[j], bj = b[j - 1];
        let v = diag + sub[so + bj], t = up + dc;
        if (t < v) { v = t; }
        t = row[j - 1] + ins[bj];
        if (t < v) { v = t; }
        diag   = up;
        row[j] = v;
      }
    }
    st.cells += n * m;
    return row[m];
  }

  // Full-matrix DP with traceback, appending ops to out.  Ties prefer a
  // pair, then a deletion.
  //
  function dpTrace(a, b, c, out, st) {
    const n = a.length, m = b.length, sub = c.sub, ins = c.ins, del = c.del, W = m + 1;
    const D = new Float64Array((n + 1) * W);
    for (let j = 1; j <= m; j++) { D[j] = D[j - 1] + ins[b[j - 1]]; }
    for (let i = 1; i <= n; i++) {
      const ai = a[i - 1];
      D[i * W] = D[(i - 1) * W] + del[ai];
      for (let j = 1; j <= m; j++) {
        let v = D[(i - 1) * W + (j - 1)] + sub[ai * 256 + b[j - 1]];
        let t = D[(i - 1) * W + j] + del[ai];
        if (t < v) { v = t; }
        t = D[i * W + (j - 1)] + ins[b[j - 1]];
        if (t < v) { v = t; }
        D[i * W + j] = v;
      }
    }
    st.cells += n * m;

    const rev = [];
    let i = n, j = m;
    while ( (i > 0) || (j > 0) ) {
      const v = D[i * W + j];
      if ( (i > 0) && (j > 0) &&
           (v === (D[(i - 1) * W + (j - 1)] + sub[a[i - 1] * 256 + b[j - 1]])) ) {
        rev.push(OP_M); i--; j--;
      }
      else if ( (i > 0) && (v === (D[(i - 1) * W + j] + del[a[i - 1]])) ) {
        rev.push(OP_D); i--;
      }
      else {
        rev.push(OP_I); j--;
      }
    }
    for (let k = rev.length - 1; k >= 0; k--) { out.push(rev[k]); }
    return D[n * W + m];
  }

  function smallCase(n, m) {
    return ( (n <= 1) || (m <= 1) || (((n + 1) * (m + 1)) <= BASECELLS) );
  }

  function pushRun(out, op, count) {
    for (let i = 0; i < count; i++) { out.push(op); }
  }

  //------------------------------------------------------------------------
  // wave engine
  //
  // Each bucket of the level ring is a flat array of 6-number entries
  // (k, x, px, py, ps, op).
  //
  //------------------------------------------------------------------------

  // Returns [optimal reduced cost, final entry], or [-2, null] once more than
  // budget entries (budget > 0) were processed.  With a known optimal cost
  // T >= 0, entries that cannot reach the end diagonal within T are dropped.
  //
  function waveRun(a, b, R, h, T, budget, st) {
    const n = a.length, m = b.length, w = R.sub, g = R.g, ident0 = R.ident0;
    const C     = Math.max(R.wmax, g) + 1;
    const reach = new Float64Array(n + m + 1).fill(-1);
    const ring  = [];
    for (let i = 0; i < C; i++) { ring.push([]); }
    let used = 0;

    ring[0].push(0, 0, 0, 0, 0, 0);
    for (let s = 0; ; s++) {
      const cur = ring[s % C];
      st.levels++;
      for (let i = 0; i < cur.length; i += 6) {
        const k = cur[i], idx = k + m;
        if (cur[i + 1] <= reach[idx]) { continue; }
        let x = cur[i + 1], y = x - k;
        if (ident0) {
          while ( (x < n) && (y < m) && (a[x] === b[y]) ) { x++; y++; }
        }
        else {
          while ( (x < n) && (y < m) && (w[a[x] * 256 + b[y]] === 0) ) { x++; y++; }
        }
        reach[idx] = x;
        st.entries++;
        used++;
        if ( (budget > 0) && (used > budget) ) { return [ -2, null ]; }

        if ( (x === n) && (y === m) ) {
          return [ s, [ cur[i], cur[i + 1], cur[i + 2], cur[i + 3], cur[i + 4], cur[i + 5] ] ];
        }

        const succ = [];
        if ( (x < n) && (y < m) ) { succ.push(w[a[x] * 256 + b[y]], OP_M, k, x + 1); }
        if (x < n)                { succ.push(g, OP_D, k + 1, x + 1); }
        if (y < m)                { succ.push(g, OP_I, k - 1, x); }

        for (let t = 0; t < succ.length; t += 4) {
          const cs = succ[t], op = succ[t + 1], nk = succ[t + 2], nx = succ[t + 3];

          // A successor that cannot pass the current reach on its diagonal
          // would be discarded when its level comes up.
          //
          if (nx <= reach[nk + m]) { continue; }
          if ( (T >= 0) && ((s + cs + (g * Math.abs(nk - (n - m)))) > T) ) { continue; }
          const q = ring[(s + cs) % C];
          if ( (h > 0) && (s < h) && ((s + cs) >= h) ) {
            q.push(nk, nx, x, y, s, op);
          }
          else {
            q.push(nk, nx, cur[i + 2], cur[i + 3], cur[i + 4], cur[i + 5]);
          }
        }
      }
      ring[s % C] = [];
    }
  }

  //------------------------------------------------------------------------
  // dense wave engine (see c/ondedit.c for the derivation)
  //
  // Cells are visited in order of f = s + g |k - kend|; each f level is a
  // slot { lo, hi, x, p } in a ring of max(X, 2g) + 1.  Provenance p holds
  // 4 numbers per diagonal (px, py, ps, op).
  //
  //------------------------------------------------------------------------

  function waveDense(a, b, R, h, hx, T, budget, st) {
    const n = a.length, m = b.length, X = R.unitX, g = R.g, kend = n - m;
    const a0 = Math.min(kend, 0), b0 = Math.max(kend, 0), span = b0 - a0;
    const C = Math.max(X, 2 * g) + 1, track = ( (h > 0) || (hx > 0) );
    const lev = [];
    for (let i = 0; i < C; i++) { lev.push({ lo: 1, hi: 0, x: null, p: null }); }
    let wlo = 1, whi = 0, reach = new Float64Array(0), valid = 0;

    function resize(nlo, nhi) {
      const W = nhi - nlo + 1, nr = new Float64Array(W).fill(-1);
      for (let k = Math.max(nlo, wlo); k <= Math.min(nhi, whi); k++) { nr[k - nlo] = reach[k - wlo]; }
      reach = nr;
      for (const L of lev) {
        const x = new Float64Array(W).fill(-1), p = ( track ? new Float64Array(4 * W) : null );
        for (let k = L.lo; k <= L.hi; k++) {
          x[k - nlo] = L.x[k - wlo];
          if (track) { for (let q = 0; q < 4; q++) { p[4 * (k - nlo) + q] = L.p[4 * (k - wlo) + q]; } }
        }
        L.x = x;
        L.p = p;
      }
      wlo = nlo;
      whi = nhi;
    }

    function setp(L, idx, px, py, ps, op) {
      const j = 4 * idx;
      L.p[j] = px; L.p[j + 1] = py; L.p[j + 2] = ps; L.p[j + 3] = op;
    }

    function cell(k, s, Lf, Lx, Ld, Li) {
      const idx = k - wlo;
      let cand = -1, op = 0, sx = 0, sk = 0, sl = 0, src = null, t;
      if ( (s === 0) && (k === 0) ) {
        cand = 0;
      }
      else {
        if ( (s >= X) && (Lx !== null) && (k >= Lx.lo) && (k <= Lx.hi) ) {
          t = Lx.x[idx];
          if ( (t >= 0) && (t < n) && ((t - k) < m) ) { cand = t + 1; op = OP_M; sx = t; sk = k; sl = s - X; src = Lx; }
        }
        if (s >= g) {
          if ( (Ld !== null) && ((k - 1) >= Ld.lo) && ((k - 1) <= Ld.hi) ) {
            t = Ld.x[idx - 1];
            if ( (t >= 0) && (t < n) && ((t + 1) > cand) ) { cand = t + 1; op = OP_D; sx = t; sk = k - 1; sl = s - g; src = Ld; }
          }
          if ( (Li !== null) && ((k + 1) >= Li.lo) && ((k + 1) <= Li.hi) ) {
            t = Li.x[idx + 1];
            if ( (t >= 0) && ((t - k - 1) < m) && (t > cand) ) { cand = t; op = OP_I; sx = t; sk = k + 1; sl = s - g; src = Li; }
          }
        }
      }

      if ( (cand < 0) || (cand <= reach[idx]) ) { Lf.x[idx] = -1; return false; }
      let x = cand, y = x - k;
      while ( (x < n) && (y < m) && (a[x] === b[y]) ) { x++; y++; }
      Lf.x[idx]  = x;
      reach[idx] = x;
      valid++;

      if (track) {
        if (hx > 0) {
          if ( (op !== 0) && (sx < hx) && (cand >= hx) )  { setp(Lf, idx, sx, sx - sk, sl, op); }
          else if ( (cand < hx) && (x >= hx) )            { setp(Lf, idx, hx, hx - k, s, OP_P); }
          else if (op !== 0) {
            const j = 4 * (sk - wlo);
            setp(Lf, idx, src.p[j], src.p[j + 1], src.p[j + 2], src.p[j + 3]);
          }
          else { setp(Lf, idx, 0, 0, 0, 0); }
        }
        else {
          if ( (op !== 0) && (sl < h) && (s >= h) ) { setp(Lf, idx, sx, sx - sk, sl, op); }
          else if (op !== 0) {
            const j = 4 * (sk - wlo);
            setp(Lf, idx, src.p[j], src.p[j + 1], src.p[j + 2], src.p[j + 3]);
          }
          else { setp(Lf, idx, 0, 0, 0, 0); }
        }
      }
      return ( (x === n) && (y === m) );
    }

    let r = ( (T >= 0) ? (Math.floor((Math.floor(T / g) - span) / 2) + 1) : 64 );
    if (r < 1) { r = 1; }
    resize(Math.max(a0 - r, -m), Math.min(b0 + r, n));

    let used = 0;
    try {
      for (let F = 0; ; F++) {
        const Lf = lev[F % C];
        const Lx = ( (F >= X) ? lev[(F - X) % C] : null );
        const L2 = ( (F >= (2 * g)) ? lev[(F - (2 * g)) % C] : null );
        const K  = Math.floor(F / g);
        st.levels++;
        if (K < span) { Lf.lo = 1; Lf.hi = 0; continue; }
        const e  = Math.floor((K - span) / 2);
        const lo = Math.max(a0 - e, -m), hi = Math.min(b0 + e, n);
        if ( (lo < wlo) || (hi > whi) ) {
          while ( (((a0 - r) > -m) && ((a0 - r) > lo)) || (((b0 + r) < n) && ((b0 + r) < hi)) ) { r *= 2; }
          resize(Math.max(a0 - r, -m), Math.min(b0 + r, n));
        }

        // This slot last held level F - C; from here on it is level F.
        // Right of kend go inward from hi, left of kend inward from lo,
        // kend last.
        //
        Lf.lo = lo;
        Lf.hi = hi;
        for (let k = hi; k > kend; k--) { cell(k, F - (g * (k - kend)), Lf, Lx, L2, Lf); }
        for (let k = lo; k < kend; k++) { cell(k, F - (g * (kend - k)), Lf, Lx, Lf, L2); }
        if (cell(kend, F, Lf, Lx, Lf, Lf)) {
          if (track) {
            const j = 4 * (kend - wlo);
            return [ F, [ 0, 0, Lf.p[j], Lf.p[j + 1], Lf.p[j + 2], Lf.p[j + 3] ] ];
          }
          return [ F, [ 0, 0, 0, 0, 0, 0 ] ];
        }

        used += (hi - lo + 1);
        if ( (budget > 0) && (used > budget) ) { return [ -2, null ]; }
      }
    }
    finally {
      st.entries += valid;
    }
  }

  // Emit the alignment of an optimal path of cost T split by fin: a point
  // (op 'P') or a step from (px,py) at cost ps.
  //
  function waveSplit(a, b, R, T, fin, out, st) {
    const px = fin[2], py = fin[3], ps = fin[4], op = fin[5];
    waveAlignRec(a.subarray(0, px), b.subarray(0, py), R, ps, out, st);
    if (op === OP_P) {
      waveAlignRec(a.subarray(px), b.subarray(py), R, T - ps, out, st);
      return;
    }
    out.push(op);
    let c, lx, ly;
    if (op === OP_M)      { c = R.sub[a[px] * 256 + b[py]]; lx = px + 1; ly = py + 1; }
    else if (op === OP_D) { c = R.g; lx = px + 1; ly = py; }
    else                  { c = R.g; lx = px; ly = py + 1; }
    waveAlignRec(a.subarray(lx), b.subarray(ly), R, T - ps - c, out, st);
  }

  function waveAlignRec(a, b, R, T, out, st) {
    const n = a.length, m = b.length;
    if (n === 0) { pushRun(out, OP_I, m); return; }
    if (m === 0) { pushRun(out, OP_D, n); return; }
    if (T === 0) {
      if (n !== m) { throw new OndError("internal error: zero cost with unequal lengths"); }
      pushRun(out, OP_M, n);
      return;
    }
    if (smallCase(n, m)) {
      if (dpTrace(a, b, R.w, out, st) !== T) { throw new OndError("internal error: base case cost"); }
      return;
    }

    const h = Math.floor((T + 1) / 2);
    const [ s, fin ] = ( (R.unitX > 0) ? waveDense(a, b, R, h, 0, T, 0, st) : waveRun(a, b, R, h, T, 0, st) );
    if ( (s !== T) || (fin[5] === 0) ) { throw new OndError("internal error: split"); }
    waveSplit(a, b, R, T, fin, out, st);
  }

  //------------------------------------------------------------------------
  // band engine
  //------------------------------------------------------------------------

  // Banded DP from (0,0) through row `rows` over diagonals [klo,khi].
  // Returns the last row as khi-klo+3 values whose index 1 is the first band
  // cell (index 0 and the last are INF sentinels), or null once every cell
  // of a row exceeds bound.
  //
  function bandRows(a, b, c, klo, khi, rows, bound, st) {
    const m = b.length, W = khi - klo + 1, sub = c.sub, ins = c.ins, del = c.del;
    let cur  = new Float64Array(W + 2).fill(INF);
    let prev = new Float64Array(W + 2);
    let jhi  = Math.min(-klo, m), v = 0;
    for (let j = 0; j <= jhi; j++) {
      if (j > 0) { v += ins[b[j - 1]]; }
      cur[(-j) - klo + 1] = v;
    }

    for (let i = 1; i <= rows; i++) {
      const tmp = prev; prev = cur; cur = tmp;
      cur.fill(INF);
      let jlo = Math.max(i - khi, 0);
      jhi = Math.min(i - klo, m);
      const ai = a[i - 1], so = ai * 256, dc = del[ai];
      let rmin = INF;

      // Column 0 can only be entered by a deletion.
      //
      if (jlo === 0) {
        const p = i - klo + 1;
        v = prev[p - 1] + dc;
        if (v > INF) { v = INF; }
        cur[p] = v;
        rmin   = v;
        jlo    = 1;
      }

      const base = i - klo + 1;
      for (let j = jlo; j <= jhi; j++) {
        const p = base - j, bj = b[j - 1];
        v = prev[p] + sub[so + bj];
        let t = prev[p - 1] + dc;
        if (t < v) { v = t; }
        t = cur[p + 1] + ins[bj];
        if (t < v) { v = t; }
        if (v > INF) { v = INF; }
        cur[p] = v;
        if (v < rmin) { rmin = v; }
      }
      st.cells += (jhi - jlo + 1);
      if (rmin > bound) { return null; }
    }
    return cur;
  }

  function bandLimits(n, m, e) {
    const lo = ( (n < m) ? (n - m) : 0 ) - e;
    const hi = ( (n > m) ? (n - m) : 0 ) + e;
    return [ Math.max(lo, -m), Math.min(hi, n) ];
  }

  function bandDistance(a, b, c, g, st) {
    const n = a.length, m = b.length, dn = Math.abs(n - m);
    let e = Math.max(Math.floor(dn / 2), 16);
    for (;;) {
      if ((8 * e) >= (n + m)) {
        st.bandPasses++;
        return dpDistance(a, b, c, st);
      }
      const [ klo, khi ] = bandLimits(n, m, e);
      const bound = g * (dn + (2 * e) + 2);
      st.bandPasses++;
      const row = bandRows(a, b, c, klo, khi, n, bound, st);
      const res = ( (row !== null) ? row[(n - m) - klo + 1] : INF );
      if (res <= bound) { return res; }
      e *= 2;
    }
  }

  function reversed(s) {
    const r = new Uint8Array(s.length);
    for (let i = 0; i < s.length; i++) { r[i] = s[s.length - 1 - i]; }
    return r;
  }

  function bandAlignRec(a, b, c, g, T, out, st) {
    const n = a.length, m = b.length;
    if (n === 0) { pushRun(out, OP_I, m); return; }
    if (m === 0) { pushRun(out, OP_D, n); return; }
    if (smallCase(n, m)) {
      if (dpTrace(a, b, c, out, st) !== T) { throw new OndError("internal error: base case cost"); }
      return;
    }

    const dn = Math.abs(n - m), Wd = Math.floor(T / g);
    if (Wd < dn) { throw new OndError("internal error: band too narrow"); }
    const e = Math.floor((Wd - dn) / 2);
    const [ klo, khi ] = bandLimits(n, m, e);

    // Forward to the middle row, and backward on the reversed strings (whose
    // band is the same set of diagonals) to the same row.
    //
    const im = Math.floor(n / 2);
    const F  = bandRows(a, b, c, klo, khi, im, INF, st).slice();
    const Bv = bandRows(reversed(a), reversed(b), c, klo, khi, n - im, INF, st);

    let best = INF, bj = -1, bf = 0, bb = 0;
    for (let j = Math.max(im - khi, 0); j <= Math.min(im - klo, m); j++) {
      const k = im - j, kr = (n - m) - k;
      if ( (kr < klo) || (kr > khi) ) { continue; }
      const f = F[k - klo + 1], r = Bv[kr - klo + 1];
      if ( (f >= INF) || (r >= INF) ) { continue; }
      if ((f + r) < best) { best = f + r; bj = j; bf = f; bb = r; }
    }
    if ( (best !== T) || (bj < 0) ) { throw new OndError("internal error: band split"); }

    bandAlignRec(a.subarray(0, im), b.subarray(0, bj), c, g, bf, out, st);
    bandAlignRec(a.subarray(im), b.subarray(bj), c, g, bb, out, st);
  }

  //------------------------------------------------------------------------
  // engine choice and public entry points
  //------------------------------------------------------------------------

  // Band needs pair costs >= 0 and indel costs >= 1 on the characters
  // present.  Returns the smallest indel cost, or null.
  //
  function bandOk(a, b, c) {
    const sa = present(a), sb = present(b);
    let gm = INF;
    for (const x of sa) { if (c.del[x] < 1) { return null; } gm = Math.min(gm, c.del[x]); }
    for (const y of sb) { if (c.ins[y] < 1) { return null; } gm = Math.min(gm, c.ins[y]); }
    for (const x of sa) {
      for (const y of sb) { if (c.sub[x * 256 + y] < 0) { return null; } }
    }
    return gm;
  }

  function choose(a, b, c, engine, R) {
    if (engine === "dp") { return [ "dp", 1 ]; }
    if (R.trivial) { return [ "trivial", 1 ]; }
    const g = bandOk(a, b, c);
    if (engine === "band") {
      if (g === null) { throw new OndError("band engine needs pair costs >= 0 and insert/delete costs >= 1"); }
      return [ "band", g ];
    }
    if (engine === "wave") { return [ "wave", 1 ]; }
    if (R.scaled) { return [ "wave", 1 ]; }
    return ( (g !== null) ? [ "band", g ] : [ "wave", 1 ] );
  }

  // In auto mode the wave engine stops after about n m / 64 entries (n m / 12
  // cells for the dense engine) and a full DP over the reduced costs takes
  // over.
  //
  function autoBudget(R, n, m) {
    if (R.unitX > 0) { return (Math.floor(n / 4) * Math.floor(m / 3)) + 4096; }
    return (Math.floor(n / 8) * Math.floor(m / 8)) + 4096;
  }

  // Distance pass of the wave engine: dense when the table allows it.
  //
  function waveTop(a, b, R, budget, st) {
    if (R.unitX > 0) {
      st.dense = true;
      return waveDense(a, b, R, 0, 0, -1, budget, st);
    }
    return waveRun(a, b, R, 0, -1, budget, st);
  }

  // Text strings are taken as UTF-8.
  //
  function asBytes(s) {
    return ( (typeof s === "string") ? new TextEncoder().encode(s) : s );
  }

  function prepare(a, b, costs, engine) {
    if (!ENGINES.includes(engine)) { throw new OndError("unknown engine '" + engine + "'"); }
    const c = costs || new Costs();
    checkRange(a, b, c);
    const R = reduce(a, b, c);
    const [ eng, g ] = choose(a, b, c, engine, R);
    const st = newStats();
    st.engine = eng;
    return { c, R, eng, g, st, base: baseCost(a, b, c) };
  }

  function distance(a, b, costs, engine = "auto") {
    a = asBytes(a);
    b = asBytes(b);
    const { c, R, eng, g, st, base } = prepare(a, b, costs, engine);
    const n = a.length, m = b.length;

    if (eng === "dp")      { return { cost: dpDistance(a, b, c, st), stats: st }; }
    if (eng === "trivial") { return { cost: base, stats: st }; }
    if (eng === "wave") {
      let [ s ] = waveTop(a, b, R, ( (engine === "auto") ? autoBudget(R, n, m) : 0 ), st);
      if (s === -2) {
        st.fallback = true;
        s = dpDistance(a, b, R.w, st);
      }
      st.reducedCost = s;
      return { cost: unreduce(R, s, base, n, m), stats: st };
    }
    return { cost: bandDistance(a, b, c, g, st), stats: st };
  }

  function align(a, b, costs, engine = "auto") {
    a = asBytes(a);
    b = asBytes(b);
    const { c, R, eng, g, st, base } = prepare(a, b, costs, engine);
    const n = a.length, m = b.length, out = [];
    let cost;

    if (eng === "dp") {
      if (((n + 1) * (m + 1)) > (1 << 24)) {
        throw new OndError("dp engine aligns only up to 2^24 cells; use -d for distance");
      }
      cost = dpTrace(a, b, c, out, st);
    }
    else if (eng === "trivial") {
      pushRun(out, OP_D, n);
      pushRun(out, OP_I, m);
      cost = base;
    }
    else if (eng === "wave") {
      const budget = ( (engine === "auto") ? autoBudget(R, n, m) : 0 );

      // Dense tables skip the separate distance pass: the first pass finds
      // the cost and where the optimal path crosses column n/2.
      //
      const split = ( (R.unitX > 0) && (!smallCase(n, m)) );
      let s, fin;
      if (split) {
        st.dense = true;
        [ s, fin ] = waveDense(a, b, R, 0, Math.floor(n / 2), -1, budget, st);
      }
      else {
        [ s, fin ] = waveTop(a, b, R, budget, st);
      }
      if ( split && (s >= 0) ) {
        st.reducedCost = s;
        cost = unreduce(R, s, base, n, m);
        if (fin[5] === 0) { throw new OndError("internal error: split"); }
        waveSplit(a, b, R, s, fin, out, st);
      }
      else if (s === -2) {
        st.fallback = true;
        s = dpDistance(a, b, R.w, st);
        st.reducedCost = s;
        cost = unreduce(R, s, base, n, m);
        bandAlignRec(a, b, R.w, R.g, s, out, st);
      }
      else {
        st.reducedCost = s;
        cost = unreduce(R, s, base, n, m);
        waveAlignRec(a, b, R, s, out, st);
      }
    }
    else {
      cost = bandDistance(a, b, c, g, st);
      bandAlignRec(a, b, c, g, cost, out, st);
    }

    let ops = "";
    for (let i = 0; i < out.length; i += 8192) {
      ops += String.fromCharCode.apply(null, out.slice(i, i + 8192));
    }

    // The alignment must consume both strings and cost what was reported.
    //
    if (opsCost(a, b, c, ops) !== cost) {
      throw new OndError("internal error: alignment does not reproduce the cost");
    }
    return { cost, ops, stats: st };
  }

  function opsCost(a, b, c, ops) {
    a = asBytes(a);
    b = asBytes(b);
    const n = a.length, m = b.length;
    let x = 0, y = 0, s = 0;
    for (let i = 0; i < ops.length; i++) {
      const op = ops[i];
      if (op === "M") {
        if ( (x >= n) || (y >= m) ) { return null; }
        s += c.sub[a[x] * 256 + b[y]]; x++; y++;
      }
      else if (op === "D") {
        if (x >= n) { return null; }
        s += c.del[a[x]]; x++;
      }
      else if (op === "I") {
        if (y >= m) { return null; }
        s += c.ins[b[y]]; y++;
      }
      else {
        return null;
      }
    }
    if ( (x !== n) || (y !== m) ) { return null; }
    return s;
  }

  function cigar(a, b, ops) {
    a = asBytes(a);
    b = asBytes(b);
    const out = [];
    let x = 0, y = 0, prev = null, run = 0;
    for (let i = 0; i < ops.length; i++) {
      let sym;
      if (ops[i] === "M")      { sym = ( (a[x] === b[y]) ? "=" : "X" ); x++; y++; }
      else if (ops[i] === "D") { sym = "D"; x++; }
      else                     { sym = "I"; y++; }
      if ( (sym !== prev) && (run > 0) ) { out.push(run + prev); run = 0; }
      prev = sym;
      run++;
    }
    if (run > 0) { out.push(run + prev); }
    return out.join("");
  }

  // The alignment as blocks of three rows (A, marks, B), width columns per
  // block: '|' equal pair, '.' unequal pair, '-' a gap.  Bytes outside
  // printable ASCII show as '?'.
  //
  function rows(a, b, ops, width = 60) {
    a = asBytes(a);
    b = asBytes(b);
    const out = [];
    let x = 0, y = 0;
    for (let start = 0; start < ops.length; start += width) {
      let ra = "", rm = "", rb = "";
      for (const op of ops.slice(start, start + width)) {
        let ca = 45, cb = 45, mk = " ";
        if (op === "M")      { ca = a[x++]; cb = b[y++]; mk = ( (ca === cb) ? "|" : "." ); }
        else if (op === "D") { ca = a[x++]; }
        else                 { cb = b[y++]; }
        ra += ( ((ca >= 32) && (ca < 127)) ? String.fromCharCode(ca) : "?" );
        rb += ( ((cb >= 32) && (cb < 127)) ? String.fromCharCode(cb) : "?" );
        rm += mk;
      }
      out.push("A " + ra + "\n  " + rm + "\nB " + rb + "\n\n");
    }
    return out.join("");
  }

  return {
    ENGINES : ENGINES,
    OndError: OndError,
    Costs   : Costs,
    bytes   : bytes,
    distance: distance,
    align   : align,
    opsCost : opsCost,
    cigar   : cigar,
    rows    : rows
  };
  // ---- end body ----
}));
