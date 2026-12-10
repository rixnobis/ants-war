-- Shared test helpers: small worlds, a table-backed machine, slot calls.
local Rules = require("rules")
local World = require("world")
local Slots = require("slots")

local H = {}

function H.copy_rules(over)
  local r = {}
  for k, v in pairs(Rules) do r[k] = v end
  for k, v in pairs(over or {}) do r[k] = v end
  return r
end

-- A world with the food removed, so tests place their own.
function H.world(n, seed, rules, keep_food)
  local w = World.new(rules or Rules, seed or "t", (function()
    local c = {}
    for i = 1, n or 2 do c[i] = { name = "c" .. i } end
    return c
  end)())
  if not keep_food then
    w.food, w.food_by_id = {}, {}
  end
  -- Queens get a type-ID so the type check does not remove them unless a test wants that.
  for i = 1, w.ncol do w.ants[i].type_id = w.type_ids[i] end
  return w
end

local ZERO = { brain = 0, speed = 0, strength = 0, stamina = 0, sense = 0 }
function H.pts(over)
  local p = {}
  for k, v in pairs(ZERO) do p[k] = v end
  for k, v in pairs(over or {}) do p[k] = v end
  return p
end

function H.worker(w, colony, x, y, pts, crop)
  local a = w:new_ant(colony, x, y, false, H.pts(pts))
  a.crop = crop or 0
  a.type_id = w.type_ids[colony]
  return a
end

function H.egg(w, colony, x, y, cost, hatch)
  local e = { id = w.next_egg, colony = colony, x = x, y = y, cost = cost, genome = H.pts(), stamp = string.rep("\0", 1024),
    hatch = hatch or 9999, alive = true, mother_type = 0 }
  w.next_egg = w.next_egg + 1
  w.eggs[#w.eggs + 1] = e
  w.egg_by_id[e.id] = e
  return e
end

function H.machine()
  local m = { ram = {}, spad = {}, regs = {} }
  function m:read_bytes(region, off, len)
    local t = region == "ram" and self.ram or self.spad
    local o = {}
    for i = 1, len do o[i] = string.char(t[off + i - 1] or 0) end
    return table.concat(o)
  end
  function m:write_bytes(region, off, s)
    local t = region == "ram" and self.ram or self.spad
    for i = 1, #s do t[off + i - 1] = s:byte(i) end
  end
  function m:get_reg(n) return self.regs[n] or 0 end
  function m:set_reg(n, v) self.regs[n] = v end
  function m:end_turn() self.ended = true end
  function m:poke(addr, s) local r, o = Slots.resolve(addr, #s); self:write_bytes(r, o, s) end
  function m:peek(addr, len) local r, o = Slots.resolve(addr, len); return self:read_bytes(r, o, len) end
  function m:u32(addr) return Slots.get_u32(self:peek(addr, 4), 0) end
  function m:s16(addr)
    local s = self:peek(addr, 2)
    local v = s:byte(1) + s:byte(2) * 256
    return v >= 32768 and v - 65536 or v
  end
  return m
end

-- Call slot n as ant a with arguments; returns v0.
function H.slot(w, a, m, n, a0, a1)
  m.regs.a0, m.regs.a1 = (a0 or 0) % 4294967296, (a1 or 0) % 4294967296
  Slots.exec(n, m, w, a)
  return m.regs.v0
end

-- Run n empty ticks (no turns), returns the result of the last.
function H.ticks(w, n)
  local res
  for _ = 1, n do
    w:begin_tick()
    res = w:resolve()
  end
  return res
end

function H.find_event(w, name)
  for _, e in ipairs(w.events) do if e[1] == name then return e end end
end

function H.food_at(w, x, y)
  for _, p in ipairs(w.food) do if p.alive and p.x == x and p.y == y then return p end end
end

return H
