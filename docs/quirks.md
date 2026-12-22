# Known quirks (v0)

Behaviour of the v0 engine that a colony author could trip over or exploit, or that RULES.md
states more loosely than the code does. Each entry names the file it comes from. If the code and
RULES.md or this file disagree, the code is what ran. A scored series may only rely on quirks
listed here or in RULES.md (see the fairness terms in README.md).

## Machine and turns

- **Turns overrun the budget.** A turn ends at the first instruction boundary with no branch delay
  slot and no load delay pending after the budget is spent, so it can run a few cycles over. The
  overrun is not refunded or charged to a later turn. (`engine/vm_redux.lua`: `run_turn`,
  `PCSX.runSlice { cycles = ant.cycles }`.)
- **Slot cost can push a turn over budget.** The 50 cycles (plus 20 per entry written) are added to
  the cycle counter inside the slot handler, so the last call of a turn may end well past the
  budget. A call that fails with a bad pointer still costs 50. (`engine/vm_redux.lua`: slot hooks;
  `engine/slots.lua`: `S.exec`.)
- **Instruction cache invalidated every turn.** Code that ran hot last tick starts cold. (`engine/vm_redux.lua`: `swap_in`.)
- **No interrupts, timers or BIOS.** The BIOS ROM is zero-filled, so an exception with BEV set
  vectors into zeros. Only RAM, the scratchpad and the exec-slot byte are reachable; anything else
  is a violation (read 0, write dropped, death at end of turn). (`engine/vm_redux.lua`: `V.new`.)
- **Pc outside RAM at the end of a turn kills the ant.** This includes the scratchpad, which is
  data-accessible but not executable. (`engine/vm_redux.lua`: `run_turn`; `engine/slots.lua`: `resolve`.)
- **Slot 0 is a violation; slots 16 to 255 return -1** and cost 50 cycles, with no violation.
  Wrong-length `shout` returns -1 without a violation. (`engine/vm_redux.lua`: `V.new`; `engine/slots.lua`: `H[6]`.)
- **Pointer checks cover the whole capacity, not the count.** `sense`, `listen` and `smell` check
  `min(max, cap)` entries even if fewer are written, so the buffer must be sized for the `max` you
  pass (capped at 32, 16, 32). A negative `max` is read as a huge unsigned value and capped.
  (`engine/slots.lua`: `H[4]`, `H[7]`, `H[9]`.)
- **RAM mirrors.** RAM is reachable through KUSEG, KSEG0 and KSEG1 and folded modulo 2 MB; the
  scratchpad only through KUSEG and KSEG0. A pointer range may not straddle a segment or the fold.
  (`engine/slots.lua`: `S.resolve`.)
- **Watchdog reset keeps the type-ID register** and the scratchpad, and charges 50 calories; the
  reset happens after the 8th unkicked turn has already run. (`engine/world.lua`: `resolve` step 7.)
- **PS-EXE checks are only done by the Redux driver.** The mock VM used by some tests skips them.
  A forfeiting colony's Queen is removed without leaving a food patch. (`engine/match.lua`: `M.run`.)

- **A turn cut off by the budget resumes in the middle next tick**, with whatever the ant had read last
  tick still in its RAM. Actions it had already asked for were carried out; an `eat`, `feed` or `bite` it
  asks for after resuming needs a new `sense` first. (`engine/world.lua`: `W:handle`.)

## Sensing and handles

- **sense, smell and listen are computed once per ant per tick** at full capacity and later calls
  take a prefix. Calling again cannot show a different world. (`engine/world.lua`: `W:sense`, `W:smell`, `W:listen`.)
- **A handle indexes the latest `sense` list of the tick.** A second `sense` with a smaller `max`
  shortens that list, so handles from the first call may become invalid. With no `sense` call in
  the tick every handle is invalid. Handles are resolved at resolution time: a target that died
  earlier in the same tick makes the action do nothing. (`engine/world.lua`: `W:handle`, `target_of`.)
- **Tie order.** Entries at identical distance, `dx` and `dy` sort by engine enumeration order:
  ants (by id, so older first), then eggs, then food. Pheromones sort by drop order (oldest
  first), shouts by shouter id. (`engine/world.lua`: `sense_full`, `smell_full`, `listen_full`.)
- **The carrying flag means crop > 0**, not "carrying food home". Eggs are reported at level 1.
  (`engine/world.lua`: `sense_full`.)
- **The self record reports stat points, not stats.** `speed`, `brain` and the others are points.
  The Queen reports speed points 0 although she moves 16 per tick (fixed stats, not 64 + 12 x
  points); her `crop_max` is 0xffffffff. (`engine/rules.lua`: `R.queen.points`; `engine/world.lua`: `self_view`.)
- **`set_type` takes effect at resolution**, after bites and deaths, so `self` shows the new
  value from the next tick. The match end check and the tick-16 Queen check use the value after
  that write. (`engine/world.lua`: `resolve` step 1c.)

## Resolution

- **Shouts and marks use the position after movement.** Slots read start-of-tick state, but a
  shout or mark made on a tick where the ant also moved is placed where it ended up. Marks made
  this tick do not decay until the next one. (`engine/world.lua`: `resolve` step 6.)
- **Costs are charged at resolution and failures are silent.** A bite, shout, mark or lay the ant
  cannot pay for does nothing and the slot call still returned 0. Resolution order within a tick
  (bites, then eat/feed/lay, then upkeep) decides which cost is paid first. (`engine/world.lua`: `resolve`.)
- **Eat, feed and lay order** is strength, highest first, then a seeded draw taken for every
  acting ant each tick, so the draw sequence depends on how many ants act. (`engine/world.lua`: `resolve` step 2.)
- **Upkeep with a small crop.** An ant whose crop is positive but below its upkeep pays what it
  has and loses no hp that tick; hp loss starts only when the crop is already 0. (`engine/world.lua`: `resolve` step 4.)
- **Feeding is not restricted to your own colony.** Any ant in contact can be fed, so calories can
  be pushed into an enemy Queen (with no loss) or worker. (`engine/world.lua`: `resolve`, feed.)
- **Hatchlings skip upkeep on their hatch tick** (upkeep runs before hatching) and the watchdog
  does not count that tick. They have type-ID 0 until they call `set_type`. (`engine/world.lua`: `resolve` steps 4, 5, 7.)
- **Movement is applied in ant-id order with no collisions**, truncating toward zero. A vector
  longer than the speed is scaled to `floor(component * speed / ceil(length))`, so the real step can be a unit or two short of the
  speed, and the direction can shift slightly. Absurdly large vectors are pre-shrunk by 2048.
  (`engine/world.lua`: `resolve` step 3.)
- **Dead ants' and destroyed eggs' food appears the same tick** and can be sensed on the next one;
  an emptied non-regrowing patch is removed at the end of the tick. (`engine/world.lua`: `kill`, `resolve` step 6.)
- **Pheromone cap.** When over 4096 marks, the oldest are dropped after the tick's new marks are
  added. (`engine/world.lua`: `resolve` step 6.)
- **Lay always returns 0 for a Queen**, even when she cannot afford the egg or already laid this
  tick; the later call replaces the earlier one. (`engine/slots.lua`: `H[13]`; `engine/world.lua`: `resolve`.)
- **Genome points above 30 are clamped** to 30 per stat; the three padding bytes are ignored.
  (`engine/slots.lua`: `H[13]`.)

## Map

- **The map edges are asymmetric by one unit.** The range is -32768 to 32767, so clamping at the
  edges is not mirror-symmetric. (`engine/rules.lua`: `map_min`, `map_max`.)
- **Nests are placed by rejection sampling** from the map's own PRNG: a random spot, kept if it is far
  enough from the ones already placed, with the required distance shrinking every 64 tries so a crowded
  map still fills. So nests are not mirror images and the colony count is not limited to divisors of 360,
  up to 16. (`engine/world.lua`: `W.new`.)
- **Home food distances are shared, angles are not.** Every colony's home patches sit at the same radii
  (the k-th home patch of every nest is at the same radius, one random radius drawn per patch index) but each nest turns the whole set by its own random angle, so
  the supply is equal and the layout differs. Wild patches are independent. (`engine/world.lua`: `W.new`.)
- **A Queen is armoured against workers only.** A worker's bite is divided by `queen_armour` (4, rounded up)
  against a Queen; a Queen biting a Queen is not reduced. (`engine/world.lua`: `resolve` step 1.)
- **Orphan upkeep.** A living ant with a NONZERO type-ID that no living Queen carries pays `orphan_upkeep` (4)
  times its upkeep. A type-ID 0 ant (a hatchling, or one that called `set_type(0)`) is never charged it,
  though no Queen carries 0. A Queen counts for the type-ID she currently holds, so a fed orphan (feeding
  is not colony-bound) is spared only once its type-ID matches a live Queen. (`engine/world.lua`: step 4.)

## End of match

- **The tick limit check runs after the end check**, so a decisive result on tick 20000 is a win,
  not a draw. (`engine/world.lua`: `resolve` step 9.)

- **A fed Queen never starves (the one-calorie fast).** Feed, eat and lay resolve (step 3) before upkeep
  (step 4), and an ant whose crop is positive but below its upkeep pays what it has and loses no hp; only an
  *empty* crop costs hp. So an attendant that feeds the Queen even 1 calorie each tick, before upkeep runs,
  keeps her crop positive and her hp full for ever, however high her upkeep (10, or 40 in deep winter). A
  colony that hides a Queen behind one feeder and never fights outlasts anyone whose own Queen runs her store
  dry. Repro: `tests/idle` dies at tick ~1400 with no feeder; `colonies/flint` keeps its Queen at hp 400 and
  crop 1 for thousands of ticks. Whether this is a feature (outlasting is a real strategy) or a bug (upkeep
  stops mattering) is a v0 balance question, not yet decided. (`engine/world.lua`: `resolve` steps 3 and 4.)