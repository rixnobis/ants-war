-- Pure game state and end-of-tick resolution. No emulator dependency.
-- Entities live in arrays in id order. Nothing order-sensitive iterates with the pairs iterator.
-- All arithmetic is on integers (held in Lua numbers below 2^53).
local Prng = require("prng")

local floor = math.floor
local W = {}
W.__index = W

-- Integer helpers --------------------------------------------------------------------------

local function idiv(a, b) return floor(a / b) end                 -- a >= 0, b > 0
local function div_trunc(a, b)                                    -- toward zero, b > 0
  if a < 0 then return -floor(-a / b) end
  return floor(a / b)
end
local function isqrt_ceil(n)
  local r = floor(math.sqrt(n))
  while r * r < n do r = r + 1 end
  while r > 0 and (r - 1) * (r - 1) >= n do r = r - 1 end
  return r
end
local function clamp(v, lo, hi)
  if v < lo then return lo elseif v > hi then return hi end
  return v
end
W.isqrt_ceil = isqrt_ceil

-- Whole-degree sine, quarter table in 1.15.16 (finer than 1.3.12 so rotated copies agree to a unit).
local SIN90 = { [0] = 0, 1144, 2287, 3430, 4572, 5712, 6850, 7987, 9121, 10252, 11380, 12505, 13626, 14742, 15855, 16962, 
  18064, 19161, 20252, 21336, 22415, 23486, 24550, 25607, 26656, 27697, 28729, 29753, 30767, 31772, 
  32768, 33754, 34729, 35693, 36647, 37590, 38521, 39441, 40348, 41243, 42126, 42995, 43852, 44695, 
  45525, 46341, 47143, 47930, 48703, 49461, 50203, 50931, 51643, 52339, 53020, 53684, 54332, 54963, 
  55578, 56175, 56756, 57319, 57865, 58393, 58903, 59396, 59870, 60326, 60764, 61183, 61584, 61966, 
  62328, 62672, 62997, 63303, 63589, 63856, 64104, 64332, 64540, 64729, 64898, 65048, 65177, 65287, 
  65376, 65446, 65496, 65526, 65536 }
local function sin_deg(d)
  d = d % 360
  if d <= 90 then return SIN90[d]
  elseif d <= 180 then return SIN90[180 - d]
  elseif d <= 270 then return -SIN90[d - 180]
  else return -SIN90[360 - d] end
end
local function polar(r, deg)
  local s, c = sin_deg(deg), sin_deg(deg + 90)
  local function rnd(v)
    local a = idiv(math.abs(v * r) + 32768, 65536)
    return v < 0 and -a or a
  end
  return rnd(c), rnd(s)
end
W.polar = polar

-- Construction -----------------------------------------------------------------------------

-- colonies: array of { name = ... }. Returns a world at tick 0 (the first tick is rules.tick_first).
function W.new(rules, seed, colonies)
  local n = #colonies
  assert(n >= 1 and n <= rules.max_colonies, "too many colonies")
  local self = setmetatable({}, W)
  self.rules = rules
  self.prng = Prng.new(seed)
  self.tick = rules.tick_first - 1
  self.ncol = n
  self.ants, self.eggs, self.food, self.pher = {}, {}, {}, {}
  self.ant_by_id, self.egg_by_id, self.food_by_id = {}, {}, {}
  self.next_ant, self.next_egg, self.next_food = 1, 1, 1
  self.audible = {}
  self.events, self.spawned, self.resets, self.died = {}, {}, {}, {}
  self.log_lines = {}  -- what the ants wrote with the log slot this tick, plus the engine's own notes
  self.result = nil

  -- Type-IDs: random, nonzero, distinct, from a stream of their own so the map reveals nothing about them.
  self.type_ids = {}
  local tprng = Prng.new(seed .. "\0type-id")
  for i = 1, n do
    local t
    repeat
      t = tprng:next_u32()
      local dup = false
      for j = 1, i - 1 do if self.type_ids[j] == t then dup = true end end
    until t ~= 0 and not dup
    self.type_ids[i] = t
  end

  -- Totals per colony, credited to the colony whose type-ID the ant carries when it happens.
  self.score, self.col_of_type, self.notes = {}, {}, {}
  for i = 1, n do
    self.score[i] = { eaten = 0, laid = 0, hatched = 0, kills = 0, eggs_killed = 0, bitten = 0, starved = 0, aged = 0, faults = 0 }
    self.col_of_type[self.type_ids[i]] = i
    self.notes[i] = {}
  end

  -- Nests: anywhere in the middle of the map, but well apart. The distance asked for shrinks slowly, so
  -- any number of colonies finds a place in the end.
  local nests, apart, tries = {}, rules.nest_apart, 0
  while #nests < n do
    local side = 2 * rules.nest_range + 1
    local x, y = self.prng:below(side) - rules.nest_range, self.prng:below(side) - rules.nest_range
    local ok = true
    for i = 1, #nests do
      local dx, dy = nests[i][1] - x, nests[i][2] - y
      if dx * dx + dy * dy < apart * apart then ok = false; break end
    end
    if ok then nests[#nests + 1] = { x, y } end
    tries = tries + 1
    if tries % 64 == 0 then
      -- Start over: the ones already placed may be what leaves no room.
      if #nests < n then nests, apart = {}, idiv(apart * 15, 16) end
    end
  end
  for i = 1, n do self:new_ant(i, nests[i][1], nests[i][2], true) end

  local f = rules.food
  local function patch(rich, x, y)
    x, y = clamp(x, rules.map_min, rules.map_max), clamp(y, rules.map_min, rules.map_max)
    if rich then
      self:new_food(x, y, f.rich_calories, 0, 0, 0)
    else
      self:new_food(x, y, f.lean_cap, f.lean_cap, f.lean_regrow_period, f.lean_regrow_amount)
    end
  end
  local turn = {}
  for i = 1, n do turn[i] = self.prng:below(360) end
  for k = 1, f.home_rich + f.home_lean do
    local r = f.home_min + self.prng:below(f.home_max - f.home_min + 1)
    local deg = self.prng:below(360)
    for i = 1, n do
      local x, y = polar(r, deg + turn[i])
      patch(k <= f.home_rich, nests[i][1] + x, nests[i][2] + y)
    end
  end
  for k = 1, n * (f.wild_rich + f.wild_lean) do
    local side = 2 * f.wild_range + 1
    local x, y = self.prng:below(side) - f.wild_range, self.prng:below(side) - f.wild_range
    patch(k <= n * f.wild_rich, x, y)
  end
  return self
end

function W:new_food(x, y, cal, cap, period, amount)
  local p = {
    id = self.next_food, x = x, y = y, cal = cal, cap = cap, period = period, amount = amount, alive = true,
    kind = self.tick < self.rules.tick_first and (cap > 0 and 2 or 1) or 3,   -- rich, lean, or left by a death
  }
  self.next_food = self.next_food + 1
  self.food[#self.food + 1] = p
  self.food_by_id[p.id] = p
  return p
end

-- Fill derived worker stats from points {brain, speed, strength, stamina, sense}.
function W.worker_stats(rules, pts)
  local r = rules
  local sum = 2 * pts.brain + pts.speed + pts.strength + pts.stamina + pts.sense
  return {
    cycles = r.brain_base + r.brain_per * pts.brain,
    speed = r.speed_base + r.speed_per * pts.speed,
    bite = r.bite_base + r.bite_per * pts.strength,
    crop_max = r.crop_base + r.crop_per * pts.strength,
    eat = r.eat_base + r.eat_per * pts.strength,
    hp = r.hp_base + r.hp_per * pts.stamina,
    sense = r.sense_base + r.sense_per * pts.sense,
    upkeep = r.upkeep_base + idiv(sum, r.upkeep_div),
  }
end

function W:new_ant(colony, x, y, queen, pts)
  local r = self.rules
  local a = {
    id = self.next_ant, colony = colony, type_id = 0, x = x, y = y, alive = true,
    is_queen = queen and true or false, age = 0, born = self.tick, since_kick = 0, int = {}, turned = 0,
  }
  if queen then
    local q = r.queen
    a.level, a.pts = r.queen_level, q.points
    a.cycles, a.speed, a.strength, a.bite, a.eat = q.cycles, q.speed, q.points.strength, q.bite, r.eat_base + r.eat_per * q.strength
    a.hp, a.hp_max, a.sense, a.upkeep = q.hp, q.hp, q.sense, q.upkeep
    a.crop, a.crop_max = q.start_store, q.crop_max
  else
    local s = W.worker_stats(r, pts)
    a.level, a.pts = r.worker_level, pts
    a.cycles, a.speed, a.strength, a.bite, a.eat = s.cycles, s.speed, pts.strength, s.bite, s.eat
    a.hp, a.hp_max, a.sense, a.upkeep = s.hp, s.hp, s.sense, s.upkeep
    a.crop, a.crop_max = r.hatch_crop, s.crop_max
  end
  self.next_ant = self.next_ant + 1
  self.ants[#self.ants + 1] = a
  self.ant_by_id[a.id] = a
  return a
end

-- Per-tick bookkeeping ---------------------------------------------------------------------

local function compact(list, by_id)
  local n = 0
  for i = 1, #list do
    local e = list[i]
    if e.alive then n = n + 1; list[n] = e else by_id[e.id] = nil end
  end
  for i = #list, n + 1, -1 do list[i] = nil end
end

function W:begin_tick()
  compact(self.ants, self.ant_by_id)
  compact(self.eggs, self.egg_by_id)
  compact(self.food, self.food_by_id)
  self.tick = self.tick + 1
  self.events, self.spawned, self.resets, self.died = {}, {}, {}, {}
  self.log_lines = {}
  for i = 1, #self.ants do self.ants[i].int = {}; self.ants[i].cache = {} end
end

function W:event(...) self.events[#self.events + 1] = { ... } end

function W:tally(type_id, what, n)
  local c = self.col_of_type[type_id]
  if c then self.score[c][what] = self.score[c][what] + (n or 1) end
end

-- Counts of what the ants tried and how it went, for the summary at the end of the colony's log.
function W:note(a, what)
  local c = self.notes[a.colony]
  if not c[what] then c[what] = 0; c[#c + 1] = what end
  c[what] = c[what] + 1
end

-- One line for the colony's log file. Nothing in a match can read it.
function W:log(a, text) self.log_lines[#self.log_lines + 1] = { a = a, text = text } end

-- Queries (read the tick-start state; nothing mutates until resolve) ---------------------------

local function sorted(list)
  table.sort(list, function(a, b)
    if a.d2 ~= b.d2 then return a.d2 < b.d2 end
    if a.dx ~= b.dx then return a.dx < b.dx end
    if a.dy ~= b.dy then return a.dy < b.dy end
    return a.ord < b.ord
  end)
  return list
end

function W:self_view(a)
  local r = self.rules
  return {
    tick = self.tick, type_id = a.type_id, x = a.x, y = a.y, hp = a.hp, hp_max = a.hp_max,
    crop = a.crop, crop_max = a.crop_max, level = a.level, brain = a.pts.brain, speed = a.pts.speed,
    strength = a.pts.strength, stamina = a.pts.stamina, sense = a.pts.sense,
    age = math.min(self.tick - a.born, 65535), store = a.is_queen and a.crop or 0,
  }
end

-- Returns up to rules.sense_cap entries nearest first, and records the handle list.
-- Results of sense, smell and listen cannot change within a tick, so each is computed once per ant per
-- tick (at the full cap) and later calls take a prefix of it. begin_tick clears the caches.
function W:sense(a, max)
  local r = self.rules
  local c = a.cache
  if not c then c = {}; a.cache = c end
  local full = c.sense
  if not full then full = self:sense_full(a); c.sense = full end
  local n = math.min(#full, max, r.sense_cap)
  local out = {}
  for i = 1, n do out[i] = full[i] end
  a.sensed = { tick = self.tick, list = out }
  return out
end

function W:sense_full(a)
  local r = self.rules
  local rad2 = a.sense * a.sense
  local out, ord = {}, 0
  local function add(kind, level, flags, e, amount, ref)
    local dx, dy = e.x - a.x, e.y - a.y
    local d2 = dx * dx + dy * dy
    ord = ord + 1
    if d2 <= rad2 then
      out[#out + 1] = { kind = kind, level = level, flags = flags, dx = dx, dy = dy, amount = amount, d2 = d2, ord = ord, ref = ref }
    end
  end
  for i = 1, #self.ants do
    local o = self.ants[i]
    if o ~= a and o.alive then add(1, o.level, o.crop > 0 and 1 or 0, o, o.hp, o) end
    if o == a then ord = ord + 1 end
  end
  for i = 1, #self.eggs do
    local e = self.eggs[i]
    if e.alive then add(2, 1, 0, e, 0, e) end
  end
  for i = 1, #self.food do
    local p = self.food[i]
    if p.alive and p.cal > 0 then add(3, 0, 0, p, p.cal, p) end
  end
  sorted(out)
  for i = #out, r.sense_cap + 1, -1 do out[i] = nil end
  return out
end

function W:smell(a, max)
  local c = a.cache
  if not c then c = {}; a.cache = c end
  local full = c.smell
  if not full then full = self:smell_full(a); c.smell = full end
  local n = math.min(#full, max, self.rules.smell_cap)
  local out = {}
  for i = 1, n do out[i] = full[i] end
  return out
end

function W:smell_full(a)
  local rad2 = a.sense * a.sense
  local out = {}
  for i = 1, #self.pher do
    local p = self.pher[i]
    local dx, dy = p.x - a.x, p.y - a.y
    local d2 = dx * dx + dy * dy
    if d2 <= rad2 then out[#out + 1] = { dx = dx, dy = dy, d2 = d2, ord = i, value = p.value, strength = p.strength } end
  end
  sorted(out)
  for i = #out, self.rules.smell_cap + 1, -1 do out[i] = nil end
  return out
end

function W:listen(a, max)
  local c = a.cache
  if not c then c = {}; a.cache = c end
  local full = c.listen
  if not full then full = self:listen_full(a); c.listen = full end
  local n = math.min(#full, max, self.rules.listen_cap)
  local out = {}
  for i = 1, n do out[i] = full[i] end
  return out
end

function W:listen_full(a)
  local rad2 = self.rules.shout_radius * self.rules.shout_radius
  local out = {}
  for i = 1, #self.audible do
    local s = self.audible[i]
    if s.id ~= a.id then
      local dx, dy = s.x - a.x, s.y - a.y
      local d2 = dx * dx + dy * dy
      if d2 <= rad2 then out[#out + 1] = { dx = dx, dy = dy, d2 = d2, ord = i, len = s.len, data = s.data } end
    end
  end
  sorted(out)
  for i = #out, self.rules.listen_cap + 1, -1 do out[i] = nil end
  return out
end

-- Intentions. Each replaces an earlier call of the same kind this tick. -------------------------

function W:handle(a, h)
  local s = a.sensed
  if not s or s.tick ~= self.tick then return nil end
  return s.list[h + 1]
end

function W:intend_set_type(a, v) a.int.set_type = v end
function W:intend_move(a, dx, dy) a.int.move = { dx, dy } end
function W:intend_shout(a, data) a.int.shout = data end
function W:intend_mark(a, v) a.int.mark = v end
function W:intend_eat(a, h) a.int.eat = h end
function W:intend_feed(a, h, cal) a.int.feed = { h, cal } end
function W:intend_bite(a, h) a.int.bite = h end
function W:intend_lay(a, genome, stamp) a.int.lay = { genome = genome, stamp = stamp } end
function W:kick(a) a.int.kicked = true end

function W:flag_violation(a, count, badpc, where)
  a.doomed = true
  self:log(a, "engine: killed for " .. (count > 0 and count .. " access(es) outside its memory" or "leaving RAM") .. (where and ", " .. where or ""))
  self:event("violation", a.id, count, badpc and 1 or 0)
end

-- Resolution -------------------------------------------------------------------------------

local function death_food(rules, crop) return idiv((crop + rules.death_add) * rules.death_num, rules.death_den) end

-- cause: "bite", "starve", "age", "violation", "watchdog" or "no_type".
local CAUSE = { bite = "bitten", starve = "starved", age = "aged" }
function W:kill(a, cause)
  if not a.alive then return end
  a.alive = false
  a.hp = 0
  self.died[#self.died + 1] = a
  local cal = death_food(self.rules, a.crop)
  self:new_food(a.x, a.y, cal, 0, 0, 0)
  self:tally(a.type_id, CAUSE[cause] or "faults")
  self:event("death", a.id, a.x, a.y, cause)
  if a.is_queen then self:log(a, "engine: the Queen died (" .. cause .. ")") end
end

-- What an action's handle points at, or nil when the action comes to nothing (noted for the log).
local KIND = { "an ant", "an egg", "food" }
local function target_of(self, a, h, what, want1, want2)
  local e = self:handle(a, h)
  if not e then self:note(a, what .. ": the handle is not from this tick's sense"); return nil end
  local t = e.ref
  if not t.alive then self:note(a, what .. ": the target was gone"); return nil end
  if e.kind ~= want1 and e.kind ~= want2 then self:note(a, what .. ": not possible on " .. KIND[e.kind]); return nil end
  local dx, dy, c = t.x - a.x, t.y - a.y, self.rules.contact
  if dx * dx + dy * dy > c * c then self:note(a, what .. ": the target was out of contact"); return nil end
  return e.kind, t
end

local function feed_received(sent, lossnum, lossden)
  return sent - idiv(sent * lossnum, lossden)
end

-- How many times its normal upkeep every ant pays this tick.
function W:upkeep_times()
  local r = self.rules
  if self.tick < r.winter then return 1 end
  return 2 + idiv(self.tick - r.winter, r.winter_step)
end

function W:resolve()
  local r = self.rules
  local ants = self.ants
  local tick = self.tick

  -- 0. Ants whose turn broke a machine rule die first. A dead ant's intentions are discarded.
  for i = 1, #ants do
    local a = ants[i]
    if a.alive and a.doomed then self:kill(a, "violation") end
  end

  -- 1. Bites, simultaneous (living ants only).
  local dmg = {}
  local biter = {}   -- the lowest-id ant that bit each target gets the credit
  local egg_hit = {}
  for i = 1, #ants do
    local a = ants[i]
    local h = a.alive and a.int.bite
    if h then
      local kind, t = target_of(self, a, h, "bite", 1, 2)
      if kind and a.crop < r.cost_bite then
        self:note(a, "bite: could not pay")
      elseif kind then
        self:note(a, "bite: done")
        a.crop = a.crop - r.cost_bite
        if kind == 1 then
          local hurt = a.bite
          if t.is_queen and not a.is_queen then hurt = idiv(hurt + r.queen_armour - 1, r.queen_armour) end
          dmg[t.id] = (dmg[t.id] or 0) + hurt
          biter[t.id] = biter[t.id] or a
          self:event("bite", a.id, t.id, hurt)
        else
          egg_hit[t.id] = egg_hit[t.id] or a
          self:event("bite_egg", a.id, t.id)
        end
      end
    end
  end
  for i = 1, #ants do
    local a = ants[i]
    if dmg[a.id] then a.hp = math.max(0, a.hp - dmg[a.id]) end
  end
  for i = 1, #self.eggs do
    local e = self.eggs[i]
    if egg_hit[e.id] and e.alive then
      e.alive = false
      self:new_food(e.x, e.y, idiv(e.cost * r.egg_destroy_num, r.egg_destroy_den), 0, 0, 0)
      self:tally(egg_hit[e.id].type_id, "eggs_killed")
      self:event("egg_destroyed", e.id)
    end
  end

  -- 1b. Ants at 0 hp die.
  for i = 1, #ants do
    local a = ants[i]
    if a.alive and a.hp <= 0 then
      local b = biter[a.id]
      if b and b.type_id ~= a.type_id then self:tally(b.type_id, "kills") end
      self:kill(a, "bite")
    end
  end

  -- 1c. Type-ID writes of the ants still alive.
  for i = 1, #ants do
    local a = ants[i]
    if a.alive and a.int.set_type ~= nil then a.type_id = a.int.set_type end
  end

  -- 2. Eat, feed and lay: by strength (highest first), then a seeded draw.
  local actors = {}
  for i = 1, #ants do
    local a = ants[i]
    if a.alive and (a.int.eat or a.int.feed or a.int.lay) then
      actors[#actors + 1] = { a = a, key = self.prng:next_u32() }
    end
  end
  table.sort(actors, function(p, q)
    if p.a.strength ~= q.a.strength then return p.a.strength > q.a.strength end
    if p.key ~= q.key then return p.key < q.key end
    return p.a.id < q.a.id
  end)
  for _, act in ipairs(actors) do
    local a = act.a
    local it = a.int
    if it.eat then
      local kind, p = target_of(self, a, it.eat, "eat", 3)
      if kind then
        local n = math.min(a.eat, p.cal, a.crop_max - a.crop)
        self:note(a, n > 0 and "eat: done" or a.crop >= a.crop_max and "eat: the crop was full" or "eat: the patch was empty")
        if n > 0 then
          p.cal = p.cal - n
          a.crop = a.crop + n
          self:tally(a.type_id, "eaten", n)
          self:event("eat", a.id, p.id, n)
        end
      end
    end
    if it.feed then
      local kind, t = target_of(self, a, it.feed[1], "feed", 1)
      if kind then
        local sent = math.min(it.feed[2], a.crop)
        local lossy = not t.is_queen
        local space = t.crop_max - t.crop
        local function recv(s) return lossy and feed_received(s, r.feed_loss_num, r.feed_loss_den) or s end
        if lossy then
          sent = math.min(sent, idiv(space * r.feed_loss_den, r.feed_loss_den - r.feed_loss_num) + 1)
        else
          sent = math.min(sent, space)
        end
        while sent > 0 and recv(sent) > space do sent = sent - 1 end
        self:note(a, sent > 0 and "feed: done" or space <= 0 and "feed: the target was full" or "feed: nothing to give")
        if sent > 0 then
          a.crop = a.crop - sent
          t.crop = t.crop + recv(sent)
          self:event("feed", a.id, t.id, sent, recv(sent))
        end
      end
    end
    if it.lay and a.is_queen then
      local g = it.lay.genome
      local cost = r.egg_base + r.egg_per_point * (g.brain + g.speed + g.strength + g.stamina + g.sense)
      self:note(a, a.crop >= cost and "lay: done" or "lay: could not pay")
      if a.crop >= cost then
        a.crop = a.crop - cost
        local e = {
          id = self.next_egg, colony = a.colony, x = a.x, y = a.y, cost = cost, genome = g, stamp = it.lay.stamp,
          hatch = tick + r.hatch_base + idiv(cost, r.hatch_div), alive = true, mother_type = a.type_id,
        }
        self.next_egg = self.next_egg + 1
        self.eggs[#self.eggs + 1] = e
        self.egg_by_id[e.id] = e
        self:tally(a.type_id, "laid")
        self:event("lay", a.id, e.id, cost, e.x, e.y, e.hatch)
      end
    end
  end

  -- 3. Movement, clamped to the ant's speed in the same direction and to the map.
  for i = 1, #ants do
    local a = ants[i]
    local m = a.alive and a.int.move
    if m then
      local dx, dy = m[1], m[2]
      while math.abs(dx) > 1048576 or math.abs(dy) > 1048576 do dx, dy = div_trunc(dx, 2048), div_trunc(dy, 2048) end
      local len2 = dx * dx + dy * dy
      if len2 > a.speed * a.speed then
        local len = isqrt_ceil(len2)
        dx, dy = div_trunc(dx * a.speed, len), div_trunc(dy * a.speed, len)
      end
      a.x = clamp(a.x + dx, r.map_min, r.map_max)
      a.y = clamp(a.y + dy, r.map_min, r.map_max)
    end
  end

  -- 4. Upkeep and starvation. An ant starved to 0 hp dies at once, and so does a worker of old age.
  local times = self:upkeep_times()
  local has_queen = {}
  for i = 1, #ants do
    if ants[i].alive and ants[i].is_queen then has_queen[ants[i].type_id] = true end
  end
  for i = 1, #ants do
    local a = ants[i]
    if a.alive then
      local upkeep = a.upkeep * times
      if a.type_id ~= 0 and not has_queen[a.type_id] then upkeep = upkeep * r.orphan_upkeep end
      if a.crop >= upkeep and a.crop > 0 then
        a.crop = a.crop - upkeep
      elseif a.crop > 0 then
        a.crop = 0
      else
        a.hp = a.hp - 1
        if a.hp <= 0 then self:kill(a, "starve") end
      end
    end
    if a.alive and not a.is_queen and tick - a.born >= r.lifespan then self:kill(a, "age") end
  end

  -- 5. Hatching.
  for i = 1, #self.eggs do
    local e = self.eggs[i]
    if e.alive and e.hatch <= tick then
      e.alive = false
      local g = e.genome
      local a = self:new_ant(e.colony, e.x, e.y, false, { brain = g.brain, speed = g.speed, strength = g.strength, stamina = g.stamina, sense = g.sense })
      a.stamp = e.stamp
      self.spawned[#self.spawned + 1] = a
      self:tally(e.mother_type, "hatched")
      self:event("hatch", e.id, a.id)
    end
  end

  -- 6. Shouts become audible, pheromones decay and new marks land, lean patches regrow.
  self.audible = {}
  for i = 1, #ants do
    local a = ants[i]
    local s = a.int.shout
    if s and a.alive then
      local cost = r.cost_shout_base + idiv(#s, r.cost_shout_div)
      if a.crop >= cost then
        a.crop = a.crop - cost
        self.audible[#self.audible + 1] = { id = a.id, x = a.x, y = a.y, len = #s, data = s }
        local hex = {}
        for k = 1, #s do hex[k] = string.format("%02x", s:byte(k)) end
        self:event("shout", a.id, #s, table.concat(hex))
      end
    end
  end
  local n = 0
  for i = 1, #self.pher do
    local p = self.pher[i]
    p.strength = p.strength - r.pher_decay
    if p.strength > 0 then n = n + 1; self.pher[n] = p end
  end
  for i = #self.pher, n + 1, -1 do self.pher[i] = nil end
  for i = 1, #ants do
    local a = ants[i]
    local v = a.int.mark
    if v ~= nil and a.alive and a.crop >= r.cost_mark then
      a.crop = a.crop - r.cost_mark
      self.pher[#self.pher + 1] = { x = a.x, y = a.y, value = v, strength = r.pher_start }
      self:event("mark", a.id, v)
    end
  end
  local over = #self.pher - r.pher_cap
  if over > 0 then
    for i = 1, #self.pher - over do self.pher[i] = self.pher[i + over] end
    for i = #self.pher, #self.pher - over + 1, -1 do self.pher[i] = nil end
  end
  for i = 1, #self.food do
    local p = self.food[i]
    if p.alive then
      if p.period > 0 and tick < r.winter and tick % p.period == 0 and p.cal < p.cap then p.cal = math.min(p.cap, p.cal + p.amount) end
      if p.cal == 0 and p.period == 0 then p.alive = false end
    end
  end

  -- 7. Watchdog.
  for i = 1, #ants do
    local a = ants[i]
    if a.alive and a.turned == tick then
      if a.int.kicked then
        a.since_kick = 0
      else
        a.since_kick = a.since_kick + 1
        if a.since_kick >= r.watchdog_turns then
          if a.crop >= r.watchdog_cost then
            a.crop = a.crop - r.watchdog_cost
            a.since_kick = 0
            self.resets[#self.resets + 1] = a
            self:event("watchdog", a.id)
            self:log(a, "engine: watchdog reset, no kick for " .. r.watchdog_turns .. " turns" .. (a.where and ", " .. a.where or ""))
          else
            self:event("watchdog_death", a.id)
            self:log(a, "engine: watchdog fired and the ant could not pay for the reset" .. (a.where and ", " .. a.where or ""))
            self:kill(a, "watchdog")
          end
        end
      end
    end
  end

  -- 8. Queens still at type-ID 0 die at the end of the type check tick.
  if tick == r.type_check_tick then
    for i = 1, #ants do
      local a = ants[i]
      if a.alive and a.is_queen and a.type_id == 0 then
        self:log(a, "engine: a Queen must have called set_type by now")
        self:kill(a, "no_type")
      end
    end
  end

  -- 9. End check.
  if tick >= r.type_check_tick then
    local first, multiple = nil, false
    for i = 1, #ants do
      local a = ants[i]
      if a.alive and a.type_id ~= 0 then
        if first == nil then first = a.type_id elseif first ~= a.type_id then multiple = true; break end
      end
    end
    if not multiple then
      if first then
        local col = 0
        for c = 1, self.ncol do if self.type_ids[c] == first then col = c end end
        if col == 0 then
          -- A type-ID no colony was issued wins nothing.
          self.result = { outcome = "draw", reason = "foreign type-ID", colony = 0, type_id = first, tick = tick }
        else
          self.result = { outcome = "win", colony = col, type_id = first, tick = tick }
        end
      else
        self.result = { outcome = "draw", reason = "extinct", colony = 0, type_id = 0, tick = tick }
      end
    end
  end
  if not self.result and tick >= r.tick_limit then
    self.result = { outcome = "draw", reason = "tick_limit", colony = 0, type_id = 0, tick = tick }
  end
  return self.result
end

-- Per-colony totals for the result: the running score plus what is alive now.
function W:final_score()
  local out = {}
  for i = 1, self.ncol do
    local s, o = self.score[i], { alive = 0, held = 0 }
    for _, k in ipairs { "eaten", "laid", "hatched", "kills", "eggs_killed", "bitten", "starved", "aged", "faults" } do o[k] = s[k] end
    out[i] = o
  end
  for i = 1, #self.ants do
    local a = self.ants[i]
    local c = a.alive and self.col_of_type[a.type_id]
    if c then out[c].alive = out[c].alive + 1; out[c].held = out[c].held + a.crop end
  end
  return out
end

return W
