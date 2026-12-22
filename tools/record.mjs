// Record a replay (.jsonl) to an MP4 by driving the real viewer in headless Chromium, then ffmpeg.
//
//   node tools/record.mjs --replay match.jsonl --out match.mp4 [--from tick] [--to tick] [--step 1]
//       [--width 960] [--height 800] [--fps 30] [--gif 15] [--gifwidth 800] [--chromium path]
//
// --step is in ticks per frame and may be a fraction (0.25 is slow motion). --gif also writes a GIF at that
// many frames per second. --bare records the map without the panels.
// --still <tick> writes one PNG to --out instead. $CHROMIUM works for --chromium.
import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import { existsSync } from "node:fs";
import { spawn } from "node:child_process";
import { mkdtemp, writeFile, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join, extname } from "node:path";
import { fileURLToPath } from "node:url";

const A = Object.fromEntries(process.argv.slice(2).reduce((a, v, i, arr) => {
  if (v.startsWith("--")) a.push([v.slice(2), arr[i + 1] && !arr[i + 1].startsWith("--") ? arr[i + 1] : true]);
  return a;
}, []));
const replay = A.replay, out = A.out || "/tmp/match.mp4";
const W = +A.width || 960, H = +A.height || 800, FPS = +A.fps || 30, STEP = +A.step || 1;
const chromium = A.chromium || process.env.CHROMIUM || "/usr/bin/chromium";
if (!replay) { console.error("need --replay"); process.exit(2); }
if (!(STEP > 0 && Number.isFinite(STEP))) { console.error("--step must be a positive number"); process.exit(2); }

const ROOT = fileURLToPath(new URL("..", import.meta.url));
const MIME = { ".html": "text/html", ".js": "text/javascript", ".jsonl": "text/plain", ".json": "application/json", ".gz": "application/gzip" };

const server = createServer(async (req, res) => {
  try {
    const path = decodeURIComponent(req.url.split("?")[0]);
    // The page needs these two files and nothing else.
    const file = { "/_replay": replay, "/viewer/index.html": join(ROOT, "viewer/index.html") }[path];
    if (!file) throw new Error("not served");
    const body = await readFile(file);
    res.writeHead(200, { "content-type": MIME[extname(file)] || "application/octet-stream" });
    res.end(body);
  } catch (e) { res.writeHead(404); res.end(String(e)); }
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const port = server.address().port;
const base = `http://127.0.0.1:${port}`;

// The profile goes in memory where there is any: a browser waits on its databases before its first request.
const profile = await mkdtemp(join(existsSync("/dev/shm") ? "/dev/shm" : tmpdir(), "ants-rec-"));
let ws = null;
const proc = spawn(chromium, [
  "--headless=new", "--no-sandbox", "--disable-gpu", "--hide-scrollbars",
  `--window-size=${W},${H}`, "--force-device-scale-factor=1", "--remote-debugging-port=0", `--user-data-dir=${profile}`, "about:blank",
], { stdio: ["ignore", "ignore", "pipe"] });

async function closeBrowser() {
  if (ws) ws.close();
  if (proc.pid && proc.exitCode === null && proc.signalCode === null) {
    const ended = new Promise((r) => proc.on("exit", r));
    proc.kill();
    await ended;
  }
  server.close();
  // The browser's helpers outlive it by a moment and can put the directory back.
  for (let i = 0; i < 20 && existsSync(profile); i++) {
    await rm(profile, { recursive: true, force: true, maxRetries: 5 });
    await new Promise((r) => setTimeout(r, 100));
  }
}
// Whatever fails before the first frame, the browser and its profile go away.
async function starting(step) {
  try { return await step; } catch (e) { await closeBrowser(); console.error(e.message); process.exit(1); }
}

// Chromium prints "DevTools listening on ws://..." to stderr; wait for it.
const wsUrl = await starting(new Promise((res, rej) => {
  let buf = "";
  const t = setTimeout(() => rej(new Error("chromium did not start")), 90000);
  proc.on("error", (e) => { clearTimeout(t); rej(e); });
  proc.on("exit", () => { clearTimeout(t); rej(new Error("chromium exited before it was ready")); });
  proc.stderr.on("data", (d) => {
    buf += d;
    const m = buf.match(/ws:\/\/\S+/);
    if (m) { clearTimeout(t); res(m[0]); }
  });
}));

// That address is the browser's; the page has its own.
const devtools = new URL(wsUrl).host;
const page = await starting(fetch(`http://${devtools}/json`).then((r) => r.json()).then((l) => l.find((t) => t.type === "page")));

let msgId = 0;
const pending = new Map();
await starting(new Promise((res, rej) => {
  ws = new WebSocket(page.webSocketDebuggerUrl);
  const t = setTimeout(() => rej(new Error("no connection to the page")), 30000);
  ws.onopen = () => { clearTimeout(t); res(); };
  ws.onerror = ws.onclose = () => { clearTimeout(t); rej(new Error("the browser went away")); };
}));
ws.onmessage = (ev) => {
  const m = JSON.parse(ev.data);
  if (m.id && pending.has(m.id)) { pending.get(m.id).res(m); pending.delete(m.id); }
};
let gone = false;
ws.onclose = () => {
  gone = true;
  for (const p of pending.values()) p.rej(new Error("the browser went away"));
  pending.clear();
};
function cmd(method, params) {
  const id = ++msgId;
  return new Promise((res, rej) => {
    if (gone) return rej(new Error("the browser went away"));
    pending.set(id, { res, rej });
    ws.send(JSON.stringify({ id, method, params }));
  });
}
async function evalJs(expression) {
  const r = await cmd("Runtime.evaluate", { expression, returnByValue: true, awaitPromise: true });
  if (r.error || r.result.exceptionDetails) throw new Error("page script failed: " + JSON.stringify(r.error || r.result.exceptionDetails));
  return r.result.result.value;
}

const url = `${base}/viewer/index.html?replay=${base}/_replay${A.bare ? "&bare" : ""}`;
// Wait for the replay to parse (the viewer exposes window.__viewer).
async function openReplay() {
  await cmd("Page.enable");
  await cmd("Runtime.enable");
  await cmd("Page.navigate", { url });
  for (let i = 0; i < 100; i++) {
    const n = await evalJs("window.__viewer && window.__viewer.replay ? window.__viewer.replay.ticks.length : 0");
    if (n) return n;
    await new Promise((r) => setTimeout(r, 100));
  }
  throw new Error("viewer did not load the replay");
}
const ticks = await starting(openReplay());
console.error(`loaded ${ticks} ticks`);

// Two animation frames: the viewer draws in the first, the browser has painted it by the second.
async function shoot(tick, part, file) {
  await evalJs(`window.__viewer.setTick(${tick}, ${part}); new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(() => r(1))))`);
  const shot = await cmd("Page.captureScreenshot", { format: "png" });
  await writeFile(file, Buffer.from(shot.result.data, "base64"));
}
if (A.still) {
  try { await shoot(Math.min(ticks, +A.still) - 1, 0, out); } finally { await closeBrowser(); }
  process.exit(0);
}

const from = (+A.from || 1) - 1, to = Math.min(ticks, +A.to || ticks) - 1;
const frameDir = await starting(mkdtemp(join(tmpdir(), "ants-frames-")));
let f = 0;
const next = () => join(frameDir, `f${String(f++).padStart(5, "0")}.png`);
try {
try {
  for (let at = from; at < to; at += STEP) await shoot(Math.floor(at), at - Math.floor(at), next());
  await shoot(to, 0, next());
} finally {
  await closeBrowser();
}
console.error(`${f} frames`);

function run(cmd, args) {
  return new Promise((res, rej) => {
    const p = spawn(cmd, ["-loglevel", "error", "-y", ...args], { stdio: ["ignore", "ignore", "inherit"] });
    p.on("error", rej);
    p.on("exit", (c) => (c === 0 ? res() : rej(new Error(cmd + " exited " + c))));
  });
}
// The last frame stays up for two seconds.
await run("ffmpeg", ["-framerate", String(FPS), "-i", join(frameDir, "f%05d.png"),
  "-vf", "tpad=stop_mode=clone:stop_duration=2,pad=ceil(iw/2)*2:ceil(ih/2)*2", "-pix_fmt", "yuv420p", "-movflags", "+faststart", out]);
if (A.gif) {
  const gif = out.replace(/\.[^.]+$/, "") + ".gif";
  const size = `fps=${+A.gif || 15},scale=${+A.gifwidth || 800}:-1:flags=lanczos`;
  await run("ffmpeg", ["-i", out, "-filter_complex",
    `${size},split[a][b];[a]palettegen=max_colors=64:stats_mode=diff[p];[b][p]paletteuse=dither=none:diff_mode=rectangle`, gif]);
}
} finally {
  await rm(frameDir, { recursive: true, force: true });
}
