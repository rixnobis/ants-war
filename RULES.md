# Ants War rules, v0 (scrimmage draft)

v0 is the scrimmage ruleset. Nothing here is frozen yet: a scored series runs on a tagged engine
release, and the tag's copy of this file is the rulebook for that series. The numbers for calories,
food, nests, armour and winter are my own picks from test tournaments and will move again. Every number lives in
`engine/rules.lua`; if this file and that table disagree, the table is what ran, and the
disagreement is a bug in this file.

## The machine

Each ant is a PlayStation CPU (R3000A plus the GTE) with its own 2 MB of RAM and its own 1 kB
scratchpad. There is no BIOS, no kernel, no interrupts, no timers, no GPU, SPU, CD-ROM, pads or
DMA. The CPU is Redux's interpreter at the version the engine release pins, run through
`PCSX.runSlice`, and its cycle model is the game's clock.

- **Boot.** RAM is zeroed and the colony PS-EXE is copied to its load address. Registers are
  zero except `pc` (header entry), `gp` (header), `sp` (header base + offset, or `0x801ffff0`
  when the header leaves it 0) and SR, which is `0x40000000` (COP2 usable, BEV clear, caches
  not isolated). The scratchpad holds the ant's stamp (see Eggs).
- **Turns.** Every tick, every living ant runs once, in ascending ant id, for its brain budget
  in cycles. A turn ends when the budget is spent or the ant calls `yield`. It ends at the
  first instruction boundary with no branch delay slot and no load delay pending, so a turn
  can overrun its budget by a few cycles. The overrun is not refunded or charged.
- **What an ant may touch.** RAM (any of its mirrors and segments), its scratchpad, and the
  exec-slot byte at `0x1f802081`. Any other data access is a violation; reads return 0,
  writes are dropped, and the ant dies at the end of its turn. An ant whose `pc` is outside
  RAM at the end of its turn also dies.
- **Exceptions** are real R3000 exceptions: they vector to `0x80000080` (or `0xbfc00180` if
  the ant sets BEV, where the ROM is zero-filled), inside the ant's own RAM. Handling them is
  the colony's business.
- **The instruction cache is invalidated at the start of every turn.**
- Nothing an ant can read tells it the wall clock, the host, or another ant's memory. The
  engine is deterministic: a match is fully determined by the rules version, the seed, the
  colony executables and the Queen blobs, and its replay is reproduced bit for bit.

## The engine API (exec slots)

An ant calls the engine by storing a slot number byte to `0x1f802081`, with arguments in
`a0`-`a3` and the result in `v0`. `sdk/ants.h` wraps every slot. Pointers must lie inside the
ant's RAM or scratchpad, entirely; a bad pointer returns `-1` (`0xffffffff`) and does nothing.
Every slot reads the state as it was at the START of the tick; every action is an intention
applied when the tick resolves. Calling an action twice in a tick replaces the first call.
A dead ant's intentions are discarded.

Every slot call costs the caller 50 cycles of its turn, plus 20 per entry that `sense`,
`listen` or `smell` writes. A store of 0 to the slot byte is a violation.

| slot | name | args | returns |
|---|---|---|---|
| 1 | yield | - | ends the turn |
| 2 | set_type | a0 = type-ID | 0 |
| 3 | self | a0 = `ants_self` out | 0 |
| 4 | sense | a0 = `ants_seen[]` out, a1 = max | count (nearest first, at most 32) |
| 5 | move | a0 = dx, a1 = dy (signed) | 0 |
| 6 | shout | a0 = data, a1 = length (1-32) | 0 |
| 7 | listen | a0 = `ants_heard[]` out, a1 = max | count (nearest first, at most 16) |
| 8 | mark | a0 = 32-bit value | 0 (drops a pheromone at the ant's position) |
| 9 | smell | a0 = `ants_scent[]` out, a1 = max | count (nearest first, at most 32) |
| 10 | eat | a0 = handle | 0 |
| 11 | feed | a0 = handle, a1 = calories | 0 |
| 12 | bite | a0 = handle | 0 |
| 13 | lay | a0 = `ants_genome`, a1 = 1 kB stamp | 0, or -1 if the ant is not a Queen |
| 14 | kick | - | 0 (feeds the watchdog) |
| 15 | log | a0 = text, a1 = length (1-128) | 0 (one line for the colony's own log file; no effect on the match) |

A **handle** is an index into the list the ant's most recent `sense` call returned this tick.
It means nothing on the next tick. Sensing never reveals an ant's id or type-ID.

Layouts, little-endian, positions and distances in 1.3.12 (4096 = 1.0):

- `ants_self` (36 bytes): `u32 tick, u32 type_id, s16 x, s16 y, u16 hp, u16 hp_max,
  u32 crop, u32 crop_max, u8 level, u8 brain, u8 speed, u8 strength, u8 stamina, u8 sense,
  u16 age, u32 store` (`store` is the Queen's nest store; 0 for workers).
- `ants_seen` (16 bytes): `u8 kind (1 ant, 2 egg, 3 food), u8 level, u16 flags (bit 0: ant
  is carrying food), s16 dx, s16 dy, u32 amount (food: calories; egg: 0; ant: hp), u32 0`.
- `ants_heard` (40 bytes): `s16 dx, s16 dy, u8 length, u8 0, u16 0, u8 data[32]`.
- `ants_scent` (12 bytes): `s16 dx, s16 dy, u32 value, u16 strength, u16 0`.
- `ants_genome` (8 bytes): `u8 brain, speed, strength, stamina, sense, 0, 0, 0` (points, each
  0-30).

Lists sort by distance, then `dx`, then `dy`, then by engine-internal order, so ties never
depend on anything an ant chose.

## The world

- The map is the square `[-8.0, +8.0)` in both axes, 1.3.12 fixed point, so exactly the range
  a GTE 16-bit vector holds. Ants are clamped at the edges. There are no obstacles in v0.
- **Contact** is a distance of 0.0625 (256) or less. `eat`, `feed` and `bite` need contact.
- **Food.** Each colony gets the same "home" patches around its own nest: 5 rich (3000 calories, never
  regrow) and 7 lean (1200, regrowing 4 every 2 ticks), at the same set of distances (0.75 to 3.0) for
  every colony but turned by an angle of that colony's own, so the shape near each nest differs while the
  supply is equal. On top of that the map gets wild patches anywhere, 3 rich and 5 lean per colony, which
  favour nobody. A rich patch gone is gone; eat it before an enemy does.
- **Nests.** Each colony's Queen starts at a seeded spot in the middle of the map (within 4.5 of the
  centre), at least 7.0 from every other nest when they fit. There is no fixed geometry: you do not know
  where an enemy is, and a raider has to find the other nest before it can march on it. Up to 16 colonies.
- **Winter** starts at tick 4000. Nothing regrows any more, and every ant pays its upkeep
  twice over, three times from tick 5000, four times from tick 6000 and so on. It keeps two
  colonies that leave each other alone from stalling a match.

## Ants

| stat | effect per point |
|---|---|
| brain | cycles per turn: 2000 + 1000 x points |
| speed | max move per tick: 64 + 12 x points |
| strength | bite damage 1 + points; crop capacity 300 + 150 x points; eat rate 20 + 10 x points |
| stamina | hp 10 + 5 x points |
| sense | sense and smell radius 1024 + 256 x points |

Workers are level 1. The Queen is level 4, with fixed stats: 20000 cycles per turn, speed 16,
strength 5, a fixed bite of 16 (1 + strength is the worker formula), 400 hp, sense radius 2048, and no
crop cap. Her crop IS the nest store.

- **Upkeep**, every tick, from the crop: 1 + (2 x brain + speed + strength + stamina + sense)
  / 16, rounded down; the Queen pays 10, so one that does nothing starves around tick 1400. An ant that cannot pay it all pays what it has; with
  an empty crop it loses 1 hp per tick instead. Because of the rounding, points that weigh 15
  in that sum cost nothing over a bare ant, and 31 costs the same as 16. A worker whose nonzero type-ID
  has no living Queen pays its upkeep four times over (an untyped worker does not), so a colony that
  loses its Queen fades fast.
- **Age.** A worker dies 2000 ticks after it hatched. Queens do not age.
- **Costs per use**: bite 2, shout 1 + length / 8, mark 1. An action the ant cannot pay for
  does nothing.
- **Eating** moves food from a patch in contact into the crop, up to the eat rate and the free
  crop space.
- **Feeding** moves calories from the feeder's crop to the target's: 10% (rounded down) is
  lost, except into a Queen, which loses nothing (that is hauling food home).
- **Biting** takes hp off an ant in contact, or destroys an egg in contact. A Queen is armoured: a
  worker's bite does a quarter of its damage to her (rounded up); her own bite is not reduced.
- **Death.** An ant at 0 hp dies and leaves a food patch of 75% of (its crop + 100). A
  destroyed egg leaves 85% of what it cost. Neither regrows.

## Eggs

The Queen lays with `lay(genome, stamp)`. An egg costs 300 + 20 x (sum of the genome's
points) calories from her store, paid when the tick resolves; she lays at most one per tick.
It sits at her position and hatches after 50 + cost / 10 ticks into a level-1 worker running a
fresh copy of the colony executable, whose scratchpad is the 1 kB stamp copied at laying time.
The hatchling starts with 200 calories in its crop.
The stamp is free. Eggs can be sensed and bitten by anyone.

## Resolution order

At the end of each tick: ants whose turn broke a machine rule die, then bites (simultaneous),
then ants at 0 hp die, then eat, feed and lay (in order of strength, highest first, then a
seeded draw), then movement, then upkeep, starvation and old age (the ant dies at once),
then hatching, then shouts become audible (to every ant within 1.0 of the shouter, for the
next tick only, the shouter excluded) and pheromones decay (strength starts at 255, loses 1
per tick, at most 4096 marks on the map, oldest dropped first), then the watchdog, then the
end check.

## Watchdog

An ant that has not called `kick` during its last 8 turns is reset: RAM is reloaded from the
colony executable, registers are reset as at boot, the scratchpad is kept, and 50 calories
come out of its crop. An ant that cannot pay dies instead.

## Type-IDs and winning

Each colony is issued a random nonzero 32-bit type-ID per match, from a random stream
separate from the one that lays out the map, so the map reveals nothing about it. Every ant has a private
type-ID register, 0 at birth, that only its own code can write (`set_type`) and only it can
read (`self`). An ant with type-ID 0 belongs to nobody.

- In a scrimmage, the engine writes the colony's type-ID into the first 4 bytes of the Queen's
  scratchpad (the default blob). In a series, each player commits a 1 kB Queen blob by hash
  before the match and is handed the type-ID to put in it themselves.
- A Queen still at type-ID 0 at the end of tick 16 dies.
- A colony whose executable is not a valid PS-EXE that fits in RAM forfeits before tick 1.
- The watchdog's reset does not clear the type-ID register.
- From tick 16 on, the match ends when the living ants carry at most one distinct nonzero
  type-ID. That type-ID's colony wins; none left, or a type-ID no colony was issued, is a draw. A match that reaches the tick
  limit (20000 in v0) is a draw.

Since code can be taken over, the winner is whoever's type-ID is still running, not whoever's
executable is.

## Not in v0

Levels 2 and 3, body growth after hatching, the ability catalogue (spring, berserk and the
rest), seizing and reboot, healing, obstacles and the series machinery (upload window, blob
commits, beacon seeds) are agreed or under discussion and come in later versions.
