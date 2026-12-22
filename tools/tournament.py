#!/usr/bin/env python3
"""Play many matches between colonies and print a table.

  tools/tournament.py --redux <pcsx-redux> [options] <colony> <colony> [...]

A colony is a .ps-exe, or a directory holding one (built first with make). Every pair plays --games
matches on the seeds "<seed>/0", "<seed>/1" and so on, each map once from either side; every pair gets the
same maps. With --all, each match has every colony on the map at once.

A win is worth 3 points and a draw 1. Matches run in parallel (-j). With --out, the directory gets
results.jsonl (one line per match) and, with --replays, a gzipped replay per match for the viewer.
"""
import argparse
import concurrent.futures as cf
import itertools
import json
import os
import re
import signal
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def colony(path):
    p = Path(path)
    if p.is_dir():
        if (p / "Makefile").exists():
            r = subprocess.run(["make", "-s", "-C", str(p)], capture_output=True, text=True)
            if r.returncode:
                sys.exit(f"{p} does not build:\n{r.stdout}{r.stderr}")
        exes = sorted(p.glob("*.ps-exe"))
        if len(exes) != 1:
            sys.exit(f"{p}: expected one .ps-exe, found {len(exes)}")
        p = exes[0]
    if not p.is_file():
        sys.exit(f"{p}: no such file")
    return p.name.removesuffix(".ps-exe"), p


def play(args, seats, seed, tag):
    cmd = [str(ROOT / "tools/run-match.sh"), "--redux", args.redux, "--seed", seed]
    if args.max_ticks is not None:
        cmd += ["--max-ticks", str(args.max_ticks)]
    if args.out and args.replays:
        cmd += ["--out", str(Path(args.out) / "replays" / f"{tag}.jsonl.gz")]
    if args.out and args.logs:
        cmd += ["--log-dir", str(Path(args.out) / "logs" / tag)]
    cmd += ["--"] + [str(p) for _, p in seats]
    start = time.monotonic()
    try:
        # A group of its own, so that a timeout takes the emulator down with the shell script.
        p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
        text = p.communicate(timeout=args.timeout)[0]
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGTERM)
        p.communicate()
        text = f"no result after {args.timeout} s"
    m = re.search(r"^result outcome=(\w+) colony=(\d+) type_id=(\d+) tick=(\d+) reason=(.*?)\s*$", text, re.M)
    if not m:
        return {"tag": tag, "seed": seed, "seats": [n for n, _ in seats], "error": text.strip()[-2000:] or f"run-match.sh stopped with status {p.returncode} and no output"}
    score = re.search(r"^score (.*)$", text, re.M)
    sha = re.search(r"^replay sha256=(\w+)", text, re.M)
    seat = int(m[2])
    return {
        "tag": tag, "seed": seed, "seats": [n for n, _ in seats],
        "winner": seats[seat - 1][0] if m[1] == "win" else None,
        "reason": m[5], "tick": int(m[4]), "score": json.loads(score[1]) if score else [],
        "replay": sha[1] if sha else "", "seconds": round(time.monotonic() - start, 1),
    }


def table(rows, head):
    rows = [head] + [[str(c) for c in r] for r in rows]
    width = [max(len(r[i]) for r in rows) for i in range(len(head))]
    for n, r in enumerate(rows):
        print("  ".join(c.ljust(w) if i == 1 else c.rjust(w) for i, (c, w) in enumerate(zip(r, width))).rstrip())
        if n == 0:
            print("  ".join("-" * w for w in width))


def report(names, results):
    good = [r for r in results if "error" not in r]
    st = {n: dict(p=0, w=0, d=0, l=0, ticks=0, wt=0, eaten=0, kills=0, faults=0) for n in names}
    for r in good:
        for i, n in enumerate(r["seats"]):
            s = st[n]
            s["p"] += 1
            if r["winner"] == n:
                s["w"] += 1
                s["wt"] += r["tick"]
            elif r["winner"] is None:
                s["d"] += 1
            else:
                s["l"] += 1
            if r["score"]:
                for k in ("eaten", "kills", "faults"):
                    s[k] += r["score"][i][k]
    order = sorted(names, key=lambda n: (-(3 * st[n]["w"] + st[n]["d"]) / max(1, st[n]["p"]), n))
    rows = []
    for k, n in enumerate(order, 1):
        s, p = st[n], max(1, st[n]["p"])
        rows.append([k, n, s["p"], s["w"], s["d"], s["l"], 3 * s["w"] + s["d"], f"{100 * s['w'] / p:.0f}%",
                     s["wt"] // s["w"] if s["w"] else "-", s["eaten"] // p, f"{s['kills'] / p:.1f}", s["faults"]])
    print()
    table(rows, ["#", "colony", "games", "won", "drawn", "lost", "points", "won%", "ticks to win", "eaten", "kills", "faults"])
    if all(len(r["seats"]) == 2 for r in good) and len(names) > 2:
        print("\nwins of the row against the column")
        rows = []
        for i, a in enumerate(order, 1):
            row = [i, a]
            for b in order:
                games = [r for r in good if set(r["seats"]) == {a, b}]
                row.append("." if a == b else sum(r["winner"] == a for r in games))
            rows.append(row)
        table(rows, ["#", "colony"] + [str(i) for i in range(1, len(order) + 1)])
    ticks = sorted(r["tick"] for r in good)
    draws = sum(r["winner"] is None for r in good)
    if ticks:
        print(f"\n{len(good)} matches, {draws} drawn; length: median {ticks[len(ticks) // 2]}, longest {ticks[-1]} ticks")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("colony", nargs="+")
    ap.add_argument("--redux", default=os.environ.get("REDUX"), help="the pcsx-redux binary; default $REDUX")
    ap.add_argument("--games", type=int, default=10, help="matches per pair, or in total with --all (default 10)")
    ap.add_argument("--seed", default="tournament", help="prefix of the match seeds")
    ap.add_argument("--all", action="store_true", help="every colony on one map instead of pairs")
    ap.add_argument("--against", action="store_true", help="only the first colony against each of the others")
    ap.add_argument("--max-ticks", type=int)
    ap.add_argument("-j", type=int, default=max(1, (os.cpu_count() or 2) // 2), help="matches at a time")
    ap.add_argument("--timeout", type=float, default=1800, help="seconds before a match is given up as an error")
    ap.add_argument("--out", help="directory for results.jsonl, replays and logs")
    ap.add_argument("--replays", action="store_true", help="keep a replay of every match in <out>/replays")
    ap.add_argument("--logs", action="store_true", help="keep the colonies' logs in <out>/logs")
    args = ap.parse_args()
    if not args.redux:
        ap.error("give --redux or set REDUX")
    if (args.replays or args.logs) and not args.out:
        ap.error("--replays and --logs need --out")

    colonies = [colony(c) for c in args.colony]
    names = [n for n, _ in colonies]
    if len(set(names)) != len(names) or len(names) < 2:
        sys.exit("give at least two colonies with different file names")
    jobs = []
    groups = [colonies] if args.all else list(itertools.combinations(colonies, 2))
    if args.against and not args.all:
        groups = [g for g in groups if g[0] == colonies[0]]
    for k, g in enumerate(groups, 1):
        for n in range(args.games):
            shift = n % len(g)
            seats = list(g[shift:] + g[:shift])
            tag = f"{k:02d}-{'all' if args.all else '-vs-'.join(x for x, _ in g)}-{n}"
            jobs.append((seats, f"{args.seed}/{n // len(g)}", tag))
    if args.out:
        Path(args.out, "replays").mkdir(parents=True, exist_ok=True)

    results = []
    with cf.ThreadPoolExecutor(args.j) as pool:
        futures = [pool.submit(play, args, *j) for j in jobs]
        for done, f in enumerate(cf.as_completed(futures), 1):
            r = f.result()
            results.append(r)
            what = r.get("error", "").splitlines()[-1:] or [f"{r.get('winner') or 'draw'} at tick {r.get('tick')}"]
            print(f"[{done}/{len(jobs)}] {r['tag']}: {what[0]}", file=sys.stderr)
    results.sort(key=lambda r: r["tag"])
    if args.out:
        with open(Path(args.out, "results.jsonl"), "w") as f:
            for r in results:
                f.write(json.dumps(r) + "\n")
    report(names, results)
    failed = [r for r in results if "error" in r]
    for r in failed:
        print(f"\nno result for {r['tag']} (seed {r['seed']}):\n{r['error']}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
