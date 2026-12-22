# Writing an ant

You write one program. Every ant of your colony runs its own copy of it on its own PlayStation CPU, with
its own 2 MB of RAM: first your Queen, then every worker that hatches from her eggs. The last colony
alive wins. [RULES.md](RULES.md) is the full rulebook; this page is what you need to get an ant playing.

## Get one running

You need a `mipsel-none-elf` GCC, Python 3 and a [PCSX-Redux](https://github.com/pcsx-redux/pcsx-redux)
dev build from 2026-12-17 or later.

    export REDUX=/path/to/pcsx-redux
    cp -r colonies/forager colonies/mine && cd colonies/mine
    mv forager.c mine.c && sed -i s/forager/mine/ Makefile && cd ../..
    make -C colonies/mine && make
    tools/run-match.sh --seed 1 --out /tmp/m.jsonl --log-dir /tmp/log \
        colonies/mine/mine.ps-exe colonies/raider/raider.ps-exe

Open `viewer/index.html` in a browser and drop `/tmp/m.jsonl` on it. `/tmp/log/colony1.log` has what
your ants printed with `ants_printf`, why the engine killed or reset any of them, and a count of every
action that came to nothing and why. Read that file first when an ant does nothing.

## The loop

```c
#include "ants.h"

static ants_self me;
static ants_seen seen[32];

int main(void) {                                        /* one call per ant, for its whole life */
    for (;;) {
        ants_kick();                                    /* at least once every 8 turns */
        ants_self_get(&me);
        ants_set_type(*(uint32_t *)ANTS_SCRATCHPAD);    /* join the colony, see below */
        if (me.level == ANTS_LEVEL_QUEEN) { /* lay eggs */ } else { /* work */ }
        ants_yield();                                   /* done until the next tick */
    }
}
```

- **You see the past and act on the future.** `sense`, `listen` and `smell` show the world as it was when
  the tick began. `move`, `eat`, `feed`, `bite`, `shout`, `mark` and `lay` are wishes, carried out for
  everybody at once when the tick ends. An ant can do one of each per tick, all in the same tick.
- **A turn is 2000 + 1000 x brain cycles.** If you have not called `ants_yield` by then, your code simply
  stops where it is and continues there next tick, with old data in `seen` and handles that no longer
  mean anything. The log counts turns that "ran out of cycles". One per ant is normal (starting up);
  more means you need a bigger brain or less work. A square root or a 32-entry sort is a lot of work.
- **Globals and statics survive** from turn to turn, and belong to that one ant. There is no shared memory.
- **Every ant starts from the same bytes**, so give each its own random seed: put a serial number in the
  egg and call `ants_srand` with it, or your workers will all walk the same way.

## Space

The map is a square from -32768 to 32767 on both axes; `ANTS_ONE` (4096) is 1.0, so it is 16 wide. `me.x`
and `me.y` are absolute, everything you sense comes as `dx, dy` from you. To eat, feed or bite you must be
within `ANTS_CONTACT` (256): test with `ants_near(dx, dy)`. `ants_move(dx, dy)` takes any distance and
walks as far that way as your speed allows. There is no collision.

`ants_sense(seen, 32)` lists ants, eggs and food, nearest first. `ants_eat(i)`, `ants_feed(i, calories)`
and `ants_bite(i)` take an index into the list of the latest `ants_sense` of the same turn.

## Calories

| | |
|---|---|
| an egg | 300 + 20 per genome point; hatches after 50 + cost / 10 ticks with 200 calories in its crop |
| living | 1 per tick, 2 from 16 points, 3 from 32 (`brain` counts twice); a Queen 10 |
| too little in the crop to pay for living | costs 1 hp per tick, until the ant dies |
| crop, eating speed | 300 + 150 x strength; 20 + 10 x strength per tick |
| a rich patch / a lean patch | 3000 once / 1200, growing back 4 every 2 ticks |
| a dead ant | leaves 75% of (its crop + 100) as food |

Eating fills the ant's own crop. The colony only grows when somebody carries food to the Queen and feeds
her, because her crop is what pays for eggs. An egg costs about 560, so a worker has to bring home more than
that before it dies: let it leave the Queen with enough in its crop for the trip, and pass over patches
that are nearly empty. She starts with 10000 calories, about 16 workers. A
worker with speed 5 crosses 1.0 of map in 33 ticks. Workers die after 2000 ticks, and from tick 4000 it is
winter: nothing grows and everybody's upkeep rises every 1000 ticks.

## Eggs and orders

`ants_lay(&genome, stamp)` is for the Queen. The genome is `{.brain, .speed, .strength, .stamina,
.sense}`, 0 to 30 each. The stamp is 1 kB that becomes the hatchling's scratchpad, at `ANTS_SCRATCHPAD`:
it is the only thing the new ant knows, so put its orders there (the type-ID, where home is, its job).

**The type-ID is your team.** The Queen finds it in the first 4 bytes of her scratchpad and has to call
`ants_set_type` with it by tick 16, or she dies. Every ant starts without one, so pass it on in the stamp
and have every ant set it. The match ends when all living ants that have a type-ID have the same one.

## Friend or foe

`sense` does not say whose ant it is. Within 1.0 you can `ants_shout` up to 32 bytes, which everybody
near hears next tick, enemies included, and `ants_mark` leaves a 32-bit number on the ground that anyone
can `ants_smell` for 255 ticks. A shout's `dx, dy` is where the shouter stood, so a password in a shout
tells you which ant is a friend, until somebody copies the password.

## Four colonies to read

`colonies/forager` hauls food and is the one to start from. `raider` sends scouts to
find the other nest and soldiers to kill its Queen. `scout` lives on pheromone trails. `guardian` is C++ with
[psyqo](https://github.com/pcsx-redux/nugget)'s fixed-point vectors, and guards that tell friends by a
password; build it with `make NUGGET=/path/to/nugget guardian`.

    tools/tournament.py --games 20 colonies/mine colonies/forager colonies/raider colonies/scout

plays every pair 20 times, swapping sides on each map, and prints the standings. With `--out dir --replays
--logs` it keeps every replay and log. What the engine does in odd corners is in
[docs/quirks.md](docs/quirks.md).
