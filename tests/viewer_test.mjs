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
      check(R.series.acquired[c][R.ticks.length - 1] === score[c - 1].eaten, `${path}: colony ${c} eaten`);
      check(R.series.spawned[c][R.ticks.length - 1] === score[c - 1].hatched, `${path}: colony ${c} hatched`);
      check(held[c] === score[c - 1].held, `${path}: colony ${c} final held: viewer ${held[c]} vs score ${score[c - 1].held}`);
    }
    console.log(`${path}: ${R.ticks.length} ticks, result ${R.result.outcome}, final alive [${alive.slice(1)}] matches score`);
  } else {
    console.log(`${path}: ${R.ticks.length} ticks, result ${R.result && R.result.outcome}, no score`);
  }
}

// A lean patch eaten bare comes back; a rich one does not; names and seeds are kept as they are,
// and markup in any field that should be a number or a word is gone.
{
  const odd = "O'Brien & <b>a</b>";
  const R = parseReplay([
    { format: 2, rules: "v0", seed: odd, colonies: [{ name: odd, sha256: "", type_id: 7 }] },
    { t: 1, food: [[1, 50, 0, 0, 1], [2, 50, 9, 9, 2]] },
    { t: 2, food: [[1, 0], [2, 0]] },
    { t: 3, food: [[2, 1]], ev: [["eat", odd, odd, odd], [odd, 1]] },
    { colonies: [], result: { outcome: odd, reason: odd, colony: 1, type_id: odd, tick: odd, score: [{ alive: odd }] } },
  ].map((o) => JSON.stringify(o)).join("\n"));
  check(R.ticks[1].food.length === 0, "both patches are empty at tick 2");
  check(JSON.stringify(R.ticks[2].food.map((f) => f[0])) === "[2]", "the lean patch is back at tick 3");
  check(R.header.seed === odd && R.header.colonies[0].name === odd, "seed and name preserved verbatim");
  check(!/[<>]/.test(JSON.stringify([R.ticks, R.result])), "markup got past the parser");
}
// A mark lands where the ant stood, also when the ant dies later in the same tick and so has no row.
{
  const ant = (id) => [id, 1, 1, 10, 10, 5, 5, 9, 9, 1, 7, 1, 1, 1, 1, 1];
  const R = parseReplay([
    { format: 2, rules: "v0", seed: "s", colonies: [{ name: "a", sha256: "", type_id: 7 }] },
    { t: 1, born: [ant(1), ant(2)] },
    { t: 2, ants: [[2, 30, 31, 5, 7, 7]], ev: [["mark", 1, 3], ["mark", 2, 4], ["death", 1, 20, 21, "watchdog"]] },
  ].map((o) => JSON.stringify(o)).join("\n"));
  check(JSON.stringify(R.marks.map((m) => [m.x, m.y])) === "[[20,21],[30,31]]", "marks at the final positions");
}
process.exit(failures ? 1 : 0);
