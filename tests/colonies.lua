-- Scripted mock colonies: a queen that lays and eats, workers that forage, haul, feed the queen and bite.
local C = {}

local SPAD = 0x1f800000

local function d2(dx, dy) return dx * dx + dy * dy end

local function nearest(list, pred)
  for _, e in ipairs(list) do
    if pred(e) then return e end
  end
end

-- Make a colony script. opts.genome: worker points, opts.aggro: bite enemy queens/ants in contact.
function C.make(opts)
  local genome = opts.genome or { 2, 2, 2, 2, 2 }
  local lay_store = opts.lay_store or 8000

  local function queen(sys)
    local blob = sys.peek(SPAD, 8)
    local nlays = 0
    while true do
      sys.kick()
      local me = sys.self()
      if me.type_id == 0 then sys.set_type(sys.u32(SPAD)) end
      local seen = sys.sense(32)
      local food = nearest(seen, function(e) return e.kind == 3 and d2(e.dx, e.dy) <= 256 * 256 end)
      if food then sys.eat(food.handle) end
      if me.store >= lay_store and me.tick % 20 == 2 then
        local stamp = blob:sub(1, 4) .. string.char(me.x % 256, math.floor(me.x / 256) % 256,
          me.y % 256, math.floor(me.y / 256) % 256) .. string.char(nlays % 8) .. string.rep("\0", 1015)
        sys.lay(genome, stamp)
        nlays = nlays + 1
      end
      if me.tick % 7 == 0 then sys.shout("q" .. me.tick) end
      sys.yield()
    end
  end

  local function worker(sys)
    local hx = sys.s16(SPAD + 4)
    local hy = sys.s16(SPAD + 6)
    local wander = sys.u8(SPAD + 8)
    local hauling = false
    local armed = false
    while true do
      sys.kick()
      local me = sys.self()
      if me.type_id == 0 then sys.set_type(sys.u32(SPAD)) end
      local seen = sys.sense(32)
      local raider = opts.raid and wander % 3 == 0
      if raider and me.crop >= 300 then armed = true end
      if armed then
        local foe = nearest(seen, function(e) return (e.kind == 1 and e.level == 4) or e.kind == 2 end)
        if foe and d2(foe.dx, foe.dy) <= 256 * 256 then sys.bite(foe.handle) end
        sys.move(-hx - me.x, -hy - me.y)
        sys.yield()
        goto continue
      end
      local rx, ry = hx - me.x, hy - me.y
      local home_d2 = d2(rx, ry)
      if me.crop >= 250 or (me.crop >= 100 and #seen == 0) then hauling = true end
      if me.crop < 30 then hauling = false end
      if raider then hauling = false end
      if hauling then
        -- haul home and feed the queen
        local q = nearest(seen, function(e) return e.kind == 1 and e.level == 4 and d2(e.dx, e.dy) <= 256 * 256 end)
        if q and home_d2 < 1024 * 1024 then
          sys.feed(q.handle, me.crop - 20)
        else
          sys.move(rx, ry)
        end
      else
        local food = nearest(seen, function(e) return e.kind == 3 end)
        if food then
          if d2(food.dx, food.dy) <= 256 * 256 then sys.eat(food.handle) else sys.move(food.dx, food.dy) end
        else
          local dirs = { { 1, 0 }, { 1, 1 }, { 0, 1 }, { -1, 1 }, { -1, 0 }, { -1, -1 }, { 0, -1 }, { 1, -1 } }
          local d = dirs[wander % 8 + 1]
          local tx, ty = math.floor(-hx / 2) + d[1] * 9000, math.floor(-hy / 2) + d[2] * 9000
          if d2(tx - me.x, ty - me.y) < 600 * 600 then wander = wander + 3 end
          sys.move(tx - me.x, ty - me.y)
        end
      end
      if opts.aggro and home_d2 > 3000 * 3000 then
        local foe = nearest(seen, function(e) return e.kind == 1 and e.level == 4 and d2(e.dx, e.dy) <= 256 * 256 end)
        if foe then sys.bite(foe.handle) end
        local egg = nearest(seen, function(e) return e.kind == 2 and d2(e.dx, e.dy) <= 256 * 256 end)
        if egg then sys.bite(egg.handle) end
      end
      if me.tick % 11 == 0 and me.crop > 10 then sys.mark(me.tick) end
      if me.tick % 13 == 0 then sys.listen(4) sys.smell(4) end
      sys.yield()
      ::continue::
    end
  end

  -- The first program a colony ant runs: queens at level 4 behave as queens.
  return function(sys)
    local me = sys.self()
    if me.level == 4 then queen(sys) else worker(sys) end
  end
end

return C
