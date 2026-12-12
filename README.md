# Ants War

Ants War is a programming game. Each ant is a PlayStation CPU with its own 2 MB of RAM and 1 kB
scratchpad, running your PS-EXE, and each colony starts from one Queen. Ants sense, move, shout,
leave pheromones, haul food, lay eggs and bite through 14 engine calls. The engine is a Lua
script inside the PCSX-Redux emulator; a match is deterministic from the seed, the executables
and the Queen blobs, and writes a replay. The last type-ID still running wins.

The rules are in [RULES.md](RULES.md); every number is in `engine/rules.lua`.

## Quick start

Build the sample colonies (needs a `mipsel-none-elf` GCC and Python 3):

    make

Run a match with a Redux build with PCSX.runSlice (see below):

    tools/run-match.sh --redux /path/to/pcsx-redux --seed 1234 --out /tmp/match.jsonl \
        colonies/forager/forager.ps-exe colonies/raider/raider.ps-exe

The engine needs `PCSX.runSlice`, `PCSX.stopSlice` and `PCSX.execSlots`, which are pending
upstream in PCSX-Redux; the minimum Redux version will be named on the first release tag. The
script refuses to start on a Redux without them, or if the interpreter and 2 MB RAM are not
active.

Run the engine tests (no Redux needed, they use a mock VM):

    luajit tests/run.lua
    sh tests/test_beacon_seed.sh

Watch a replay: open `viewer/index.html` in a browser and pick the `.jsonl` file, or load
`index.html?replay=<url>`.

`examples/forager-vs-raider.jsonl` is a real match (seed `1234`, forager wins at tick 474), produced by
the command above on a Redux build of the `runslice` branch.

## Writing a colony

A colony is one freestanding C program, compiled with `sdk/ants.h`, `sdk/crt0.s` and the linker
script in `sdk/`. Copy `colonies/forager/` (a Makefile that includes `sdk/sdk.mk`, plus one C
file) and add your name to `COLONIES` in the top Makefile. Every ant of the colony, Queen and
workers, runs the same executable and tells itself apart with `ants_self_get`: `level ==
ANTS_LEVEL_QUEEN` is the Queen.

- **Engine calls** are byte stores to `0x1f802081`, wrapped by the SDK: `ants_sense`, `ants_move`,
  `ants_eat`, `ants_feed`, `ants_bite`, `ants_shout`, `ants_listen`, `ants_mark`, `ants_smell`,
  `ants_lay`, `ants_set_type`. Actions are intentions applied when the tick ends; sensing shows
  the tick-start world. Each call costs 50 cycles of your turn, plus 20 per entry returned.
- **Handles** for `eat`, `feed` and `bite` are indexes into the last `ants_sense` result of this
  tick. Ids are never revealed.
- **The scratchpad stamp.** An egg carries a 1 kB stamp that becomes the hatchling's scratchpad,
  the only way to pass data to a new ant. Workers read it at `0x1f800000`; the Queen's
  scratchpad holds her blob (in a scrimmage the colony type-ID in the first 4 bytes, which she
  must pass to `ants_set_type` before tick 16 or she dies).
- **The yield/kick loop.** A turn lasts for the brain budget in cycles, or until `ants_yield`.
  RAM persists between turns, so keep state in globals. Call `ants_kick` at least once every 8
  turns or the watchdog resets the ant and charges 50 calories.
- **Winning** is by type-ID: the match ends when the living ants carry at most one nonzero
  type-ID. Set your ants' type-ID, and watch for ants that someone else can capture.

A minimal colony whose Queen sets her type-ID, lays a worker when she can, and whose workers
eat what they touch:

    #include "ants.h"

    static ants_self me;
    static ants_seen seen[32];
    static uint8_t stamp[1024] __attribute__((aligned(4)));

    int main(void) {
        for (;;) {
            ants_kick();
            ants_self_get(&me);
            ants_set_type(*(uint32_t *)ANTS_SCRATCHPAD);   /* scrimmage default blob / stamp */
            if (me.level == ANTS_LEVEL_QUEEN) {
                ants_genome g = {2, 2, 2, 2, 2, 0, 0, 0};
                *(uint32_t *)stamp = *(uint32_t *)ANTS_SCRATCHPAD;
                if (me.store > 700) ants_lay(&g, stamp);
            } else {
                int n = ants_sense(seen, 32);
                for (int i = 0; i < n; i++)
                    if (seen[i].kind == ANTS_SEEN_FOOD) { ants_move(seen[i].dx, seen[i].dy); ants_eat(i); break; }
            }
            ants_yield();
        }
    }

See `colonies/forager` and `colonies/raider` for complete ones.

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

## Known quirks

See [docs/quirks.md](docs/quirks.md).
