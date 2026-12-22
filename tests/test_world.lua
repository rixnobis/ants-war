local H = require("helpers")
local Rules = require("rules")

return function(T)
  -- Put a worker next to a target and make it sense (handle 0 is the nearest thing).
  local function sensed(w, a, m)
    H.slot(w, a, m, 4, 0x2000, 8)
  end

  T.test("feed: 10% is lost into a worker (rounded down)", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 0, 0, nil, 100)
    local b = H.worker(w, 1, 10, 0, nil, 0)
    w:begin_tick()
    local m = H.machine()
    sensed(w, a, m)
    H.slot(w, a, m, 11, 0, 100)
    w:resolve()
    local ev = H.find_event(w, "feed")
    T.eq(ev[4], 100, "sent"); T.eq(ev[5], 90, "received")
    T.eq(b.crop, 90 - 1, "received minus upkeep")
    T.eq(a.crop, 0)
    -- 15 sent: floor(1.5) = 1 lost
    local c = H.worker(w, 1, 0, 5000, nil, 15)
    local d = H.worker(w, 1, 0, 5010, nil, 0)
    w:begin_tick()
    sensed(w, c, m)
    H.slot(w, c, m, 11, 0, 15)
    w:resolve()
    T.eq(H.find_event(w, "feed")[5], 14)
  end)

  T.test("feed: nothing is lost into a Queen", function()
    local w = H.world(2)
    local q = w.ants[1]
    local a = H.worker(w, 1, q.x + 10, q.y, nil, 100)
    local before = q.crop
    w:begin_tick()
    local m = H.machine()
    sensed(w, a, m)
    H.slot(w, a, m, 11, 0, 100)
    w:resolve()
    local ev = H.find_event(w, "feed")
    T.eq(ev[5], 100, "received")
    T.eq(q.crop, before + 100 - 10, "queen pays upkeep 10 only")
  end)

  T.test("feed: needs contact, and the target's crop space limits it", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 0, 0, nil, 100)
    local b = H.worker(w, 1, 500, 0, nil, 0)
    w:begin_tick()
    local m = H.machine()
    sensed(w, a, m)
    H.slot(w, a, m, 11, 0, 100)
    w:resolve()
    T.eq(H.find_event(w, "feed"), nil, "no contact")
    b.x = 10
    b.crop = b.crop_max - 5            -- 5 free
    w:begin_tick()
    sensed(w, a, m)
    H.slot(w, a, m, 11, 0, 100)
    w:resolve()
    local ev = H.find_event(w, "feed")
    T.ok(ev[5] <= 5, "received no more than the free space: " .. tostring(ev[5]))
  end)

  T.test("eat: moves food into the crop up to the eat rate and free space", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 0, 0, { strength = 1 }, 0)   -- eat 30, crop max 300
    local p = w:new_food(10, 0, 1000, 0, 0, 0)
    w:begin_tick()
    local m = H.machine()
    sensed(w, a, m)
    H.slot(w, a, m, 10, 0, 0)
    w:resolve()
    T.eq(p.cal, 970)
    T.eq(a.crop, 30 - 1 - 0)   -- upkeep 1 + (0+0+1+0+0)/16 = 1
    a.crop = a.crop_max - 10
    w:begin_tick()
    sensed(w, a, m)
    H.slot(w, a, m, 10, 0, 0)
    w:resolve()
    T.eq(p.cal, 960, "limited by free space")
  end)

  T.test("eggs: cost 300 + 20 per point from the store, hatch after 50 + cost/10 ticks", function()
    local w = H.world(2)
    local q = w.ants[1]
    q.crop = 100000
    w:begin_tick()
    local m = H.machine()
    m:poke(0x100, string.char(1, 2, 3, 4, 5, 0, 0, 0))
    m:poke(0x200, "stamp-marker")
    T.eq(H.slot(w, q, m, 13, 0x100, 0x200), 0)
    w:resolve()
    T.eq(q.crop, 100000 - 600 - 10)
    T.eq(#w.eggs, 1)
    local e = w.eggs[1]
    T.eq(e.cost, 600)
    T.eq(e.hatch, 1 + 50 + 60, "laid on tick 1 hatches on tick 111")
    T.eq(e.x, q.x); T.eq(e.y, q.y)
    for t = 2, 110 do
      w:begin_tick(); w:resolve()
      T.eq(#w.spawned, 0, "no hatch at tick " .. t)
    end
    w:begin_tick(); w:resolve()
    T.eq(#w.spawned, 1, "hatches on tick 111")
    local a = w.spawned[1]
    T.eq(a.level, 1)
    T.eq(a.cycles, 2000 + 1000 * 1); T.eq(a.speed, 64 + 12 * 2); T.eq(a.hp, 10 + 5 * 4)
    T.eq(a.stamp:sub(1, 12), "stamp-marker")
    T.eq(a.type_id, 0, "a hatchling starts with type-ID 0")
  end)

  T.test("eggs: one per tick, the last lay call wins, an unaffordable lay does nothing", function()
    local w = H.world(2)
    local q = w.ants[1]
    q.crop = 100000
    w:begin_tick()
    local m = H.machine()
    m:poke(0x100, string.char(1, 0, 0, 0, 0, 0, 0, 0))
    H.slot(w, q, m, 13, 0x100, 0x200)
    m:poke(0x100, string.char(0, 0, 0, 0, 3, 0, 0, 0))
    H.slot(w, q, m, 13, 0x100, 0x200)
    w:resolve()
    T.eq(#w.eggs, 1); T.eq(w.eggs[1].cost, 360)
    q.crop = 350
    w:begin_tick()
    H.slot(w, q, m, 13, 0x100, 0x200)
    w:resolve()
    T.eq(#w.eggs, 1, "cannot pay")
    T.eq(q.crop, 350 - 10)
  end)

  T.test("starvation: an empty crop loses 1 hp per tick", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 0, 0, nil, 0)
    T.eq(a.hp, 10)
    for i = 1, 3 do
      w:begin_tick(); w:resolve()
      T.eq(a.hp, 10 - i)
    end
    local b = H.worker(w, 1, 5000, 5000, nil, 5)
    w:begin_tick(); w:resolve()
    T.eq(b.crop, 4); T.eq(b.hp, 10, "upkeep paid, no hp lost")
  end)

  T.test("starvation: a Queen fed one calorie a tick starves like an empty one", function()
    local w = H.world(2)
    local q = w.ants[1]
    for i = 1, 3 do
      q.crop = 1
      w:begin_tick(); w:resolve()
      T.eq(q.crop, 0); T.eq(q.hp, 400 - i)
    end
    q.crop = 10
    w:begin_tick(); w:resolve()
    T.eq(q.crop, 0); T.eq(q.hp, 397, "an exact payment costs no hp")
  end)

  T.test("starvation: a worker at 0 hp dies and leaves food", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 700, 700, nil, 0)
    a.hp = 1
    w:begin_tick(); w:resolve()          -- hp 0 after upkeep: dies at once
    T.ok(not a.alive, "starved to 0 hp dies in the same tick")
    T.eq(H.food_at(w, 700, 700).cal, 75)
  end)

  T.test("death: leaves 75% of (crop + 100) as non-regrowing food", function()
    local w = H.world(2)
    local biter = H.worker(w, 1, 0, 0, { strength = 30 }, 50)
    local victim = H.worker(w, 2, 100, 0, nil, 200)
    w:begin_tick()
    local m = H.machine()
    sensed(w, biter, m)
    H.slot(w, biter, m, 12, 0, 0)
    w:resolve()
    T.ok(not victim.alive)
    local p = H.food_at(w, 100, 0)
    T.eq(p.cal, 225, "(200 + 100) * 75 / 100")
    T.eq(p.period, 0, "never regrows")
    T.eq(H.find_event(w, "death")[2], victim.id)
  end)

  T.test("death: a destroyed egg leaves 85% of its cost", function()
    local w = H.world(2)
    local biter = H.worker(w, 1, 0, 0, nil, 10)
    local e = H.egg(w, 2, 50, 0, 400)
    w:begin_tick()
    local m = H.machine()
    sensed(w, biter, m)
    H.slot(w, biter, m, 12, 0, 0)
    w:resolve()
    T.ok(not e.alive)
    T.eq(H.food_at(w, 50, 0).cal, 340)
  end)

  T.test("bites are simultaneous: two ants killing each other both die", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 0, 0, { strength = 30 }, 10)
    local b = H.worker(w, 2, 50, 0, { strength = 30 }, 10)
    w:begin_tick()
    local m = H.machine()
    sensed(w, a, m); H.slot(w, a, m, 12, 0, 0)
    sensed(w, b, m); H.slot(w, b, m, 12, 0, 0)
    w:resolve()
    T.ok(not a.alive and not b.alive)
  end)

  T.test("type-ID: a Queen still at 0 at the end of tick 16 dies, not before", function()
    local w = H.world(2)
    local q1, q2 = w.ants[1], w.ants[2]
    q1.type_id = 0
    for t = 1, 15 do
      w:begin_tick(); w:resolve()
      T.ok(q1.alive, "alive after tick " .. t)
    end
    w:begin_tick()
    local res = w:resolve()
    T.eq(w.tick, 16)
    T.ok(not q1.alive, "dead after tick 16")
    T.ok(q2.alive)
    T.eq(res.outcome, "win"); T.eq(res.colony, 2); T.eq(res.tick, 16)
  end)

  T.test("type-ID: set_type on tick 16 saves the Queen (applied before the check)", function()
    local w = H.world(2)
    local q1 = w.ants[1]
    q1.type_id = 0
    H.ticks(w, 15)
    w:begin_tick()
    local m = H.machine()
    H.slot(w, q1, m, 2, 1234, 0)
    T.eq(q1.type_id, 0, "intent only: self still reads the tick-start value")
    local res = w:resolve()
    T.ok(q1.alive)
    T.eq(q1.type_id, 1234)
    T.eq(res, nil, "two distinct type-IDs remain")
  end)

  T.test("end: one nonzero type-ID left wins, only from tick 16", function()
    local w = H.world(2)
    w.ants[2].hp = 0
    for t = 1, 15 do
      w:begin_tick()
      T.eq(w:resolve(), nil, "no result at tick " .. t)
    end
    w:begin_tick()
    local res = w:resolve()
    T.eq(res.outcome, "win"); T.eq(res.colony, 1); T.eq(res.type_id, w.type_ids[1])
  end)

  T.test("end: no type-ID left is a draw", function()
    local w = H.world(2)
    w.ants[1].type_id, w.ants[2].type_id = 0, 0
    local res = H.ticks(w, 16)
    T.eq(res.outcome, "draw"); T.eq(res.reason, "extinct"); T.eq(res.tick, 16)
  end)

  T.test("end: two distinct type-IDs keep playing; the tick limit draws", function()
    local w = H.world(2, "lim", H.copy_rules { tick_limit = 30 })
    for t = 1, 29 do
      w:begin_tick()
      T.eq(w:resolve(), nil, "tick " .. t)
    end
    w:begin_tick()
    local res = w:resolve()
    T.eq(res.outcome, "draw"); T.eq(res.reason, "tick_limit"); T.eq(res.tick, 30)
  end)

  T.test("watchdog: reset after 8 turns without kick, not before", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 5000, 5000, nil, 1000)
    for t = 1, 7 do
      w:begin_tick(); a.turned = w.tick
      w:resolve()
      T.eq(#w.resets, 0, "no reset after turn " .. t)
    end
    w:begin_tick(); a.turned = w.tick
    local before = a.crop
    w:resolve()
    T.eq(#w.resets, 1, "reset after the 8th turn")
    T.eq(w.resets[1], a)
    T.eq(a.crop, before - 50 - 1, "50 calories out, plus upkeep")
    for t = 1, 7 do
      w:begin_tick(); a.turned = w.tick
      w:resolve()
      T.eq(#w.resets, 0)
    end
  end)

  T.test("watchdog: a kick every turn never resets", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 5000, 5000, nil, 1000)
    local m = H.machine()
    for _ = 1, 30 do
      w:begin_tick(); a.turned = w.tick
      H.slot(w, a, m, 14)
      w:resolve()
      T.eq(#w.resets, 0)
    end
  end)

  T.test("watchdog: an ant that cannot pay the 50 calories dies instead", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 5000, 5000, nil, 40)
    for _ = 1, 8 do
      w:begin_tick(); a.turned = w.tick
      w:resolve()
    end
    T.ok(not a.alive)
    T.eq(#w.resets, 0)
  end)

  T.test("sandbox: a violation kills the ant at the end of its turn", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 5000, 5000, nil, 10)
    w:begin_tick()
    w:flag_violation(a, 3, false)
    w:resolve()
    T.ok(not a.alive)
    T.eq(H.find_event(w, "violation")[3], 3)
  end)

  T.test("map: every nest has the same home patches at the same distances, turned its own way", function()
    local f = Rules.food
    for _, n in ipairs { 2, 3, 7 } do
      for _, seed in ipairs { "a", "b", "c" } do
        local w = H.world(n, seed, nil, true)
        T.eq(#w.food, n * (f.home_rich + f.home_lean + f.wild_rich + f.wild_lean))
        for k = 0, f.home_rich + f.home_lean - 1 do
          local ref
          for c = 1, n do
            local q, p = w.ants[c], w.food[k * n + c]
            local r = math.sqrt((p.x - q.x) ^ 2 + (p.y - q.y) ^ 2)
            T.ok(r >= f.home_min - 2 and r <= f.home_max + 2, "home patch at " .. r)
            T.ok(math.abs(r - (ref or r)) <= 3, string.format("n=%d seed=%s colony %d patch %d: %.1f vs %.1f", n, seed, c, k, r, ref or r))
            T.eq(p.cal, w.food[k * n + 1].cal)
            ref = ref or r
          end
        end
      end
    end
  end)

  T.test("map: nests are apart, inside the middle, and two of them are not mirror images", function()
    local mirrored = 0
    for s = 1, 40 do
      local w = H.world(2, "nest" .. s, nil, true)
      local a, b = w.ants[1], w.ants[2]
      T.ok((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2 >= Rules.nest_apart ^ 2 * (15 / 16) ^ 4, "too close")
      for _, q in ipairs { a, b } do T.ok(math.abs(q.x) <= Rules.nest_range and math.abs(q.y) <= Rules.nest_range) end
      if math.abs(a.x + b.x) < 1024 and math.abs(a.y + b.y) < 1024 then mirrored = mirrored + 1 end
      for _, p in ipairs(w.food) do T.ok(p.x >= Rules.map_min and p.x <= Rules.map_max and p.y >= Rules.map_min and p.y <= Rules.map_max) end
    end
    T.ok(mirrored <= 4, mirrored .. " of 40 maps are mirrored")
  end)

  T.test("bite: a Queen's armour divides a worker's bite, not another Queen's", function()
    local w = H.world(2)
    local q, m = w.ants[1], H.machine()
    local a = H.worker(w, 2, q.x + 10, q.y, { strength = 8 }, 100)      -- bite 9
    w:begin_tick(); sensed(w, a, m); H.slot(w, a, m, 12, 0); w:resolve()
    T.eq(q.hp, Rules.queen.hp - 3, "9 / 4 rounded up")
    w.ants[2].x, w.ants[2].y = q.x, q.y + 10
    a.alive = false
    w:begin_tick(); sensed(w, w.ants[2], m); H.slot(w, w.ants[2], m, 12, 0); w:resolve()
    T.eq(q.hp, Rules.queen.hp - 3 - Rules.queen.bite)
  end)

  T.test("orphans: workers whose type-ID has no living Queen pay four times over", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 5000, 5000, nil, 300)
    local b = H.worker(w, 2, -5000, 5000, nil, 300)
    w.ants[1].hp, w.ants[1].crop = 1, 0
    w:begin_tick(); w:resolve()      -- the Queen starves here, after upkeep was settled for this tick
    T.eq(a.crop, 299)
    w:begin_tick(); w:resolve()
    T.eq(a.crop, 299 - 4); T.eq(b.crop, 298)
    a.type_id = w.type_ids[2]
    w:begin_tick(); w:resolve()
    T.eq(a.crop, 295 - 1, "adopted by a colony with a Queen")
  end)

  T.test("food: the seed changes the layout, the same seed repeats it", function()
    local function layout(seed)
      local w = H.world(2, seed, nil, true)
      local t = {}
      for _, p in ipairs(w.food) do t[#t + 1] = p.x .. "," .. p.y end
      return table.concat(t, ";") .. "|" .. w.ants[1].x .. "," .. w.ants[1].y .. "|" .. w.type_ids[1]
    end
    T.eq(layout("x"), layout("x"))
    T.ok(layout("x") ~= layout("y"))
  end)

  T.test("food: lean patches regrow to their cap, rich patches never do", function()
    local w = H.world(2)
    local lean = w:new_food(9000, 9000, 10, 300, 5, 1)
    local rich = w:new_food(9100, 9000, 10, 0, 0, 0)
    for _ = 1, 50 do w:begin_tick(); w:resolve() end
    T.eq(lean.cal, 20)
    T.eq(rich.cal, 10)
  end)

  T.test("eggs: laying an egg and recycling the ant never makes calories", function()
    local corpse = math.floor((0 + Rules.death_add) * Rules.death_num / Rules.death_den)
    T.ok(Rules.hatch_crop + corpse < Rules.egg_base, "a free ant that feeds its crop back and dies returns " .. Rules.hatch_crop + corpse)
    T.ok(Rules.egg_destroy_num < Rules.egg_destroy_den)
  end)

  T.test("age: a worker dies at the lifespan and leaves its crop, a Queen does not", function()
    local w = H.world(2, nil, H.copy_rules { lifespan = 30 })
    for i = 1, 2 do w.ants[i].crop = 100000 end
    local a = H.worker(w, 1, 5000, 5000, nil, 300)
    for _ = 1, 29 do w:begin_tick(); w:resolve() end
    T.ok(a.alive, "alive at 29")
    w:begin_tick(); w:resolve()
    T.ok(not a.alive, "dead at 30")
    T.eq(H.find_event(w, "death")[5], "age")
    T.eq(H.food_at(w, 5000, 5000).cal, math.floor((300 - 30 + 100) * 0.75), "upkeep is paid before old age")
    T.ok(w.ants[1].alive and w.ants[2].alive, "Queens do not age")
    T.eq(w.score[1].aged, 1)
  end)

  T.test("winter: upkeep doubles, then grows every step, and nothing regrows", function()
    local w = H.world(2, nil, H.copy_rules { winter = 10, winter_step = 5 })
    for i = 1, 2 do w.ants[i].crop = 100000 end
    local a = H.worker(w, 1, 5000, 5000, nil, 300)      -- upkeep 1
    local p = w:new_food(0, 0, 100, 600, 1, 1)
    local spent, cal = {}, {}
    for t = 1, 20 do
      local before = a.crop
      w:begin_tick(); w:resolve()
      spent[t], cal[t] = before - a.crop, p.cal
    end
    T.eq(spent[9], 1); T.eq(spent[10], 2); T.eq(spent[14], 2); T.eq(spent[15], 3); T.eq(spent[20], 4)
    T.eq(cal[9], 109, "regrew until winter"); T.eq(cal[20], 109, "nothing regrows in winter")
  end)
end
