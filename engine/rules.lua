-- Every number of the Ants War ruleset lives here. Fixed point is 1.3.12 (4096 = 1.0).
-- Values marked "chosen" are not given by RULES.md and are picked by the engine.
local R = {}

R.version = "v0"
R.tick_limit = 20000
R.tick_first = 1            -- ticks are numbered from 1
R.type_check_tick = 16      -- queens at type-ID 0 die at the end of this tick; the end check starts here

-- Map and geometry
R.one = 4096
R.map_min = -32768          -- [-8.0, +8.0)
R.map_max = 32767
R.contact = 256             -- 0.0625
R.shout_radius = 4096       -- 1.0
R.nest_range = 18432        -- nests lie within 4.5 of the centre on both axes
R.nest_apart = 28672        -- and at least 7.0 from each other, or less when they do not fit
R.max_colonies = 16

-- Guest address space
R.ram_size = 0x200000
R.spad_base = 0x1f800000
R.spad_size = 0x400
R.default_sp = 0x801ffff0
R.boot_sr = 0x40000000
R.exe_header = 0x800
R.bad_ptr = 0xffffffff
R.exec_slot_addr = 0x1f802081

-- Worker stat points
R.points_max = 30
R.worker_level = 1
R.queen_level = 4
R.brain_base, R.brain_per = 2000, 1000
R.speed_base, R.speed_per = 64, 12
R.bite_base, R.bite_per = 1, 1
R.queen_armour = 4            -- a worker's bite does this many times less damage to a Queen, rounded up
R.crop_base, R.crop_per = 300, 150
R.eat_base, R.eat_per = 20, 10
R.hp_base, R.hp_per = 10, 5
R.sense_base, R.sense_per = 1024, 256
R.upkeep_base = 1
R.upkeep_div = 16
R.orphan_upkeep = 4           -- workers pay this many times over while no living Queen carries their type-ID
R.lifespan = 2000             -- a worker this many ticks old dies; Queens do not age

-- Winter: from this tick nothing regrows, and every upkeep is multiplied by 2, then by 3 after another
-- winter_step ticks, and so on, so two colonies that leave each other alone cannot stall a match.
R.winter = 4000
R.winter_step = 1000

-- Queen (fixed stats). Self reports points: speed 8 is not 16 + 8k, so it reports 0.
R.queen = {
  cycles = 20000, speed = 16, strength = 5, bite = 16, hp = 400, sense = 2048, upkeep = 10,
  crop_max = 0xffffffff,
  points = { brain = 18, speed = 0, strength = 5, stamina = 30, sense = 4 },
  start_store = 10000,       -- chosen
}

-- Costs
R.cost_bite = 2
R.cost_shout_base, R.cost_shout_div = 1, 8
R.cost_mark = 1
R.shout_min, R.shout_max = 1, 32
R.feed_loss_num, R.feed_loss_den = 1, 10
R.death_num, R.death_den, R.death_add = 75, 100, 100
R.egg_destroy_num, R.egg_destroy_den = 85, 100

-- Eggs
R.hatch_crop = 200            -- a hatchling starts with this many calories in its crop, out of the egg body cost
R.egg_base, R.egg_per_point = 300, 20   -- the base covers the body (death_add) and hatch_crop, so an egg never pays for itself
R.hatch_base, R.hatch_div = 50, 10

-- List limits
R.sense_cap, R.listen_cap, R.smell_cap = 32, 16, 32
R.sense_item, R.heard_item, R.scent_item, R.self_size, R.genome_size = 16, 40, 12, 36, 8
R.stamp_size = 1024

-- Pheromones
R.pher_start, R.pher_decay, R.pher_cap = 255, 1, 4096

-- Watchdog
R.watchdog_turns = 8
R.watchdog_cost = 50

-- Food placement (chosen). "home" patches lie around every nest at the same distances, turned by an angle
-- of the colony's own; "wild" ones lie anywhere. All counts are per colony.
R.food = {
  rich_calories = 3000,
  lean_cap = 1200, lean_regrow_period = 2, lean_regrow_amount = 4,
  home_rich = 5, home_lean = 7, home_min = 3072, home_max = 12288,
  wild_rich = 3, wild_lean = 5, wild_range = 30720,
}

-- Slot cycle cost: per call, and per entry written by sense, listen or smell.
R.slot_cycles = 50
R.slot_entry_cycles = 20

R.log_max = 128             -- longest line the log slot takes
R.log_lines_max = 20000     -- lines kept per colony per match; later ones are dropped

return R
