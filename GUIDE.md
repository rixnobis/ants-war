# Writing an ant

A colony is one freestanding C or C++ program. Every ant in your colony, the Queen and every worker,
runs a fresh copy of it, with its own 2 MB of RAM and 1 kB scratchpad. You tell the Queen from a worker
at run time. This is the whole job: there is no per-ant-type code, only one program that behaves
differently depending on who is running it.

The authoritative rules are in [RULES.md](RULES.md); the exact numbers are in `engine/rules.lua`; the
behaviour you can lean on but might trip over is in [docs/quirks.md](docs/quirks.md). This page is the
short version: enough to write an ant that plays.

## The shape of a colony

```c
#include "ants.h"

static ants_self me;
static ants_seen seen[32];

int main(void) {
    for (;;) {                       // runs forever; the engine ends your turn for you
        ants_kick();                 // feed the watchdog (once every 8 turns at least, or you reset)
        ants_self_get(&me);          // who am I this tick?
        ants_set_type(*(uint32_t *)ANTS_SCRATCHPAD);   // claim the colony type-ID (see "Winning")
        if (me.level == ANTS_LEVEL_QUEEN) {
            /* lay eggs, eat */
        } else {
            int n = ants_sense(seen, 32);
            /* move, eat, haul, fight */
        }
        ants_yield();                // give up the rest of the turn
    }
}
```

Build it by copying `colonies/forager/` (its `Makefile` is two lines) and adding the name to the top
`Makefile`. A C++ colony that wants psyqo's maths copies `colonies/guardian/` instead and builds with
`NUGGET=/path/to/nugget make guardian` (a checkout of https://github.com/pcsx-redux/nugget).

## Turns, cycles and the watchdog

Each tick, every living ant runs once, in ant-id order, for a budget of CPU cycles set by its `brain`
stat (`2000 + 1000 x brain`). Your turn ends when the budget runs out or you call `ants_yield()`; RAM
and the scratchpad survive between turns, so keep state in globals. Spend less than the budget by
yielding early; there is no reward for burning it. Every engine call costs 50 cycles, and
`sense`/`listen`/`smell` cost 20 more per entry they return, so sensing the whole map every tick is not
free. Call `ants_kick()` at least once every 8 turns: an ant that does not is reset (RAM reloaded from
the executable, 50 calories gone), which is the engine's way of killing an infinite loop.

## Seeing and acting

Everything you read with `sense`, `listen` and `smell` is the world as it was at the **start** of the
tick. Everything you do (`move`, `eat`, `feed`, `bite`, `shout`, `mark`, `lay`) is an **intention** that
the engine applies when the tick resolves, with every ant's intentions together. So two ants that both
move toward the same food both see it; the order they act in is decided by the rules, not by who ran
first.

- `ants_sense(seen, max)` fills `seen[]` with the nearest ants, eggs and food within your sense radius,
  nearest first. Each entry is a **kind** (`ANTS_SEEN_ANT`, `_EGG`, `_FOOD`), a level, flags, a relative
  `dx, dy`, and an `amount` (food calories, or an ant's hp). It never tells you an ant's id or type-ID.
- A **handle** for `eat`, `feed` and `bite` is the index into the `seen[]` list from your most recent
  `sense` **this tick**. Sense first, then act on an index into what you got back.
- `ants_move(dx, dy)` steps toward `(dx, dy)`, clamped to your speed. Distances are 1.3.12 fixed point:
  `ANTS_ONE` (4096) is 1.0, the map is `[-8, +8)`, and `ANTS_CONTACT` (256) is how close you must be to
  eat, feed or bite.
- `ants_shout(buf, len)` is heard next tick by every ant within 1.0, friend or foe. `ants_mark(value)`
  drops a pheromone you and others read back with `ants_smell`. Both are how colonies coordinate; both
  are also how an enemy learns your signals.

## Food, crops and the Queen

A worker carries food in a crop whose size comes from its `strength`. `ants_eat(handle)` pulls food from
a patch in contact into the crop; `ants_feed(handle, calories)` passes crop to another ant, losing 10%
unless the target is a Queen (that is how food gets home with no loss). The Queen's crop is the nest
store; she spends it on eggs. Every ant pays a small **upkeep** from its crop each tick, and an ant with
an empty crop loses 1 hp a tick, so a colony that stops eating starves.

The Queen lays with `ants_lay(&genome, stamp)`: `genome` is five stat points (`brain, speed, strength,
stamina, sense`) that set what the hatchling is, and `stamp` is a 1 kB buffer that becomes the
hatchling's scratchpad, the only way to hand data to a new ant. A bigger genome costs more and hatches
slower. The sample colonies put the Queen's position in the stamp so a worker knows where home is.

## Winning

Each colony is given a random nonzero type-ID per match. Every ant has a private type-ID register, 0 at
birth, that only its own code can set (`ants_set_type`). **The match ends when every living ant carries
at most one type-ID, and that colony wins.** So the very first thing your ants should do is claim the
type-ID (the sample colonies read it from the Queen's stamp). An ant left at 0 belongs to nobody and a
Queen still at 0 at tick 16 dies.

Because an ant's whole program lives in its own RAM, a far-off rule (seizing and reboot, in a later
version) lets a colony run its code on a captured enemy ant, which would flip that ant's type-ID. That
is why winning is "whose type-ID is still running", not "whose ants are left".

## Debugging

Run one match and watch it:

```
make
tools/run-match.sh --redux /path/to/pcsx-redux --seed 1 --out /tmp/m.jsonl --log-dir /tmp/log \
    colonies/forager/forager.ps-exe colonies/raider/raider.ps-exe
```

Open `viewer/index.html` and load `/tmp/m.jsonl` to watch the match, step through ticks, read every
shout, and click an ant to see its state. `--log-dir` writes one text file per colony: use
`ants_log(str, len)` or `ants_printf("x=%d", me.x)` from your code to trace it there (it costs 50 cycles
and nobody else in the match can see it), and the engine adds a line whenever it resets or kills one of
your ants and why, plus a tally at the end of what your ants tried. A CPU exception (an unaligned read,
a divide by zero) is logged too, by the SDK's default handler; define `ants_on_exception` to handle it
yourself.

Play a whole field against the other samples and read the table:

```
tools/tournament.py --redux /path/to/pcsx-redux --games 20 colonies/forager colonies/raider colonies/scout
```
