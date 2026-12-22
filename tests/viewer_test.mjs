// Checks viewer/index.html's replay parser against the engine's own numbers. The viewer rebuilds full
// per-tick state from the compact (delta) replay; this confirms the rebuild matches what the engine
// recorded, by comparing the final tick's live ants and held calories to the result's score.
import { readFileSync } from "node:fs";
import vm from "node:vm";

const html = readFileSync(new URL("../viewer/index.html", import.meta.url), "utf8");
const src = html.slice(html.indexOf("<script>") + 8, html.lastIndexOf("</script>"));
const sandbox = {
  module: { exports: {} },
  performance: { now: () => 0 },
  // The IIFE bails out early when there is no #stage, so a document with no elements is enough.
  document: { getElementById: () => null, addEventListener: () => {} },
  window: { addEventListener: () => {} }, requestAnimationFrame: () => {},
  URLSearchParams: class { get() { return null; } }, location: { search: "", protocol: "file:" },
};
vm.runInNewContext(src, sandbox);
const { parseReplay } = sandbox.module.exports;

let failures = 0;
function check(cond, msg) { if (!cond) { console.error("FAIL " + msg); failures++; } }

for (const path of process.argv.slice(2)) {
  const R = parseReplay(readFileSync(path, "utf8"));
  check(R.errors.length === 0, `${path}: ${R.errors.length} parse errors (${R.errors[0] || ""})`);
  check(R.ticks.length > 0, `${path}: no ticks`);
  check(!!R.result, `${path}: no result line`);
  const last = R.ticks[R.ticks.length - 1];
  const score = R.result && R.result.score;
  if (score && score.length) {
    const alive = new Array(R.ncol + 1).fill(0), held = new Array(R.ncol + 1).fill(0);
    for (const a of last.ants) if (a[8]) { const ci = R.tidToCol[a[2]]; if (ci) { alive[ci]++; held[ci] += a[6]; } }
    for (let c = 1; c <= R.ncol; c++) {
      check(alive[c] === score[c - 1].alive, `${path}: colony ${c} final alive: viewer ${alive[c]} vs score ${score[c - 1].alive}`);
      check(held[c] === score[c - 1].held, `${path}: colony ${c} final held: viewer ${held[c]} vs score ${score[c - 1].held}`);
    }
    console.log(`${path}: ${R.ticks.length} ticks, result ${R.result.outcome}, final alive [${alive.slice(1)}] matches score`);
  } else {
    console.log(`${path}: ${R.ticks.length} ticks, result ${R.result && R.result.outcome}, no score`);
  }
}
process.exit(failures ? 1 : 0);
