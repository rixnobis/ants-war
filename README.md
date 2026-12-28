# Ants War

Ants War is a programming game. Each ant is a PlayStation CPU with its own 2 MB of RAM and 1 kB
scratchpad, running your PS-EXE, and each colony starts from one Queen. Ants sense, move, shout,
leave pheromones, haul food, lay eggs and bite through 14 engine calls. The engine is a Lua
script inside the PCSX-Redux emulator; a match is deterministic from the seed, the executables
and the Queen blobs, and writes a replay. The last type-ID still running wins.

![A match in the viewer](docs/match.gif)

- [GUIDE.md](GUIDE.md): how to write an ant, on one page.
- [RULES.md](RULES.md): the rules. Every number is in `engine/rules.lua`.
- [docs/quirks.md](docs/quirks.md): what the engine does in odd corners.
- [docs/replay.md](docs/replay.md): the replay format.

## Quick start

You need a `mipsel-none-elf` GCC, Python 3, and a
[PCSX-Redux](https://github.com/pcsx-redux/pcsx-redux) dev build from 2026-12-17 or later (the first with
`PCSX.runSlice`).

    export REDUX=/path/to/pcsx-redux
    make
    tools/run-match.sh --seed 1234 --out /tmp/match.jsonl \
        colonies/forager/forager.ps-exe colonies/raider/raider.ps-exe

Watch it: open `viewer/index.html` in a browser and drop the replay on it, or load
`index.html?replay=<url>`. `examples/` has a match ready to watch. `tools/record.mjs` turns a replay
into a video (needs Node 22, Chromium and ffmpeg).

Many matches and a table:

    tools/tournament.py --games 20 colonies/forager colonies/raider colonies/scout

A match runs without a display and as fast as the emulator goes. The same seed and executables give the
same replay, byte for byte; `run-match.sh` prints its sha256.

clangd works in a fresh clone: `compile_flags.txt` and `.clangd` have the flags. Only the guardian, in C++, needs more, see
`.clangd`.

The engine's own tests need only `luajit` (they run a mock CPU): `luajit tests/run.lua` and
`sh tests/test_beacon_seed.sh`.

## Fairness terms

- The engine and SDK are tagged and frozen before a series' upload window opens; the tag's copy of
  RULES.md is the rulebook for that series.
- Both players use the same upload path.
- Nobody reads the other player's executable or Queen blob outside the game.
- Whatever the game itself exposes is fair game both ways, for example the memory of a captured
  ant shouted out for all to hear.
- Seeds for scored matches come from a public randomness beacon (drand) round that is fixed
  before uploads close: `tools/beacon-seed.sh <round> <match-index>` prints the seed and the
  round and randomness it used on stderr; `tools/beacon-seed.sh --round-at <ISO time>` gives
  the first round at or after a time. It checks the round number and chain hash but does not
  verify the BLS signature; compare the randomness with another drand endpoint if in doubt.
- Every engine quirk known to the authors is listed in RULES.md or docs/quirks.md before it may
  be used in a scored series.
