# Replay format 2

A replay is JSON Lines: one object per line, integers and strings only. The same seed, executables and
rules always give the same bytes.

**First line.** `{"format":2,"rules":...,"seed":...,"colonies":[{"name","sha256","type_id"},...]}`.
Colonies are numbered from 1 in that order.

**One line per tick**, holding only what changed. Absent keys mean nothing happened.

| key | rows |
|---|---|
| `t` | the tick |
| `upkeep` | in winter: how many times over every ant paid its upkeep this tick |
| `born` | `[id, colony, level, x, y, hp, hp_max, crop, crop_max, upkeep, type_id, brain, speed, strength, stamina, sense]`, the state at the end of the tick (`crop_max` 0 means no limit) |
| `ants` | `[id, x, y, hp, crop, type_id]` of the ants that changed, at the end of the tick |
| `food` | `[id, calories, x, y, kind]` for a new patch, `[id, calories]` for a changed one; kind 1 rich, 2 lean, 3 left by a death; 0 calories in a patch of kind 1 or 3 means it is gone |
| `ev` | events, below |

An ant without a row stayed where it was, with the same hp and type-ID, and its crop fell by its upkeep
(times `upkeep`), or to 0.

**Events**, in the order they were resolved. `ant` and `egg` are ids.

| event | fields |
|---|---|
| `violation` | ant, count, 1 if its pc had left RAM |
| `bite` | ant, bitten ant, damage |
| `bite_egg` | ant, egg |
| `egg_destroyed` | egg |
| `eat` | ant, food, calories |
| `feed` | ant, fed ant, sent, received |
| `lay` | ant, egg, cost, x, y, the tick it hatches |
| `hatch` | egg, ant |
| `shout` | ant, length, bytes in hex |
| `mark` | ant, value |
| `watchdog`, `watchdog_death` | ant |
| `death` | ant, x, y, cause: `bite`, `starve`, `age`, `violation`, `watchdog`, `no_type` |

**Last line.** `{"result":{"outcome","reason","colony","type_id","tick","score":[...]}}`, with a score
object per colony: ants alive and calories held at the end, and totals of calories eaten, eggs laid and
hatched, ants and eggs killed, and own ants lost to bites, hunger, age and faults. If the engine itself
failed, the last line is `{"engine_error":...}` instead.
