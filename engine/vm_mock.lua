-- Mock CPU: each ant's program is a Lua function run as a coroutine. Programs reach the engine
-- through the same slot handlers and the same machine interface as the Redux adapter, over a
-- sparse mock memory. Lets the engine run under plain luajit.
local Slots = require("slots")
local R = require("rules")

local V = {}
V.__index = V

local char, byte = string.char, string.byte

function V.new(config, world)
  local self = setmetatable({}, V)
  self.config = config
  self.world = world
  self.ctx = {}    -- ant id -> context
  return self
end

local function new_mem(ctx, spad_string)
  ctx.ram = {}
  if spad_string and not ctx.spad then
    ctx.spad = {}
    for i = 1, R.spad_size do ctx.spad[i - 1] = byte(spad_string, i) or 0 end
  elseif not ctx.spad then
    ctx.spad = {}
    for i = 0, R.spad_size - 1 do ctx.spad[i] = 0 end
  end
end

local Machine = {}
Machine.__index = Machine
function Machine:read_bytes(region, off, len)
  local t = region == "ram" and self.ctx.ram or self.ctx.spad
  local out = {}
  for i = 1, len do out[i] = char(t[off + i - 1] or 0) end
  return table.concat(out)
end
function Machine:write_bytes(region, off, s)
  local t = region == "ram" and self.ctx.ram or self.ctx.spad
  for i = 1, #s do t[off + i - 1] = byte(s, i) end
end
function Machine:get_reg(name) return self.regs[name] or 0 end
function Machine:set_reg(name, v) self.regs[name] = v % 4294967296 end
function Machine:end_turn() self.ended = true end

-- The object handed to a program: raw access plus typed wrappers over the slots.
local function make_sys(ctx, vm)
  local m = ctx.machine
  local sys = {}
  local function violation() ctx.violations = ctx.violations + 1 end

  function sys.peek(addr, len)
    local region, off = Slots.resolve(addr, len)
    if not region then violation(); return string.rep("\0", len) end
    return m:read_bytes(region, off, len)
  end
  function sys.poke(addr, s)
    local region, off = Slots.resolve(addr, #s)
    if not region then violation(); return end
    m:write_bytes(region, off, s)
  end
  function sys.u32(addr) return Slots.get_u32(sys.peek(addr, 4), 0) end
  function sys.s16(addr)
    local s = sys.peek(addr, 2)
    local v = byte(s, 1) + byte(s, 2) * 256
    return v >= 32768 and v - 65536 or v
  end
  function sys.u16(addr) local s = sys.peek(addr, 2); return byte(s, 1) + byte(s, 2) * 256 end
  function sys.u8(addr) return byte(sys.peek(addr, 1), 1) end

  -- Raw slot call: charges cycles, ends the turn when asked or when the budget is spent.
  function sys.slot(n, a0, a1, a2, a3)
    m.regs.a0, m.regs.a1, m.regs.a2, m.regs.a3 = (a0 or 0) % 4294967296, (a1 or 0) % 4294967296, 0, 0
    Slots.exec(n, m, vm.world, ctx.ant)
    ctx.spent = ctx.spent + R.mock_slot_cycles
    local v = m.regs.v0
    if m.ended or ctx.spent >= ctx.budget then coroutine.yield() end
    return v
  end

  local BUF = 0x80100000
  sys.BUF = BUF
  function sys.yield() return sys.slot(1) end
  function sys.kick() return sys.slot(14) end
  function sys.set_type(t) return sys.slot(2, t) end
  function sys.move(dx, dy) return sys.slot(5, dx, dy) end
  function sys.mark(v) return sys.slot(8, v) end
  function sys.eat(h) return sys.slot(10, h) end
  function sys.feed(h, cal) return sys.slot(11, h, cal) end
  function sys.bite(h) return sys.slot(12, h) end
  function sys.shout(s)
    sys.poke(BUF, s)
    return sys.slot(6, BUF, #s)
  end
  function sys.lay(genome, stamp)
    sys.poke(BUF, char(genome[1], genome[2], genome[3], genome[4], genome[5], 0, 0, 0))
    sys.poke(BUF + 0x100, stamp or string.rep("\0", 1024))
    return sys.slot(13, BUF, BUF + 0x100)
  end
  function sys.self()
    sys.slot(3, BUF)
    return {
      tick = sys.u32(BUF), type_id = sys.u32(BUF + 4), x = sys.s16(BUF + 8), y = sys.s16(BUF + 10),
      hp = sys.u16(BUF + 12), hp_max = sys.u16(BUF + 14), crop = sys.u32(BUF + 16), crop_max = sys.u32(BUF + 20),
      level = sys.u8(BUF + 24), brain = sys.u8(BUF + 25), speed = sys.u8(BUF + 26), strength = sys.u8(BUF + 27),
      stamina = sys.u8(BUF + 28), sense = sys.u8(BUF + 29), age = sys.u16(BUF + 30), store = sys.u32(BUF + 32),
    }
  end
  function sys.sense(max)
    local n = sys.slot(4, BUF, max or 32)
    local out = {}
    if n == 0xffffffff then return out end
    for i = 0, n - 1 do
      local a = BUF + i * 16
      out[i + 1] = { handle = i, kind = sys.u8(a), level = sys.u8(a + 1), flags = sys.u16(a + 2),
        dx = sys.s16(a + 4), dy = sys.s16(a + 6), amount = sys.u32(a + 8) }
    end
    return out
  end
  function sys.listen(max)
    local n = sys.slot(7, BUF, max or 16)
    local out = {}
    if n == 0xffffffff then return out end
    for i = 0, n - 1 do
      local a = BUF + i * 40
      local len = sys.u8(a + 4)
      out[i + 1] = { dx = sys.s16(a), dy = sys.s16(a + 2), len = len, data = sys.peek(a + 8, len) }
    end
    return out
  end
  function sys.smell(max)
    local n = sys.slot(9, BUF, max or 32)
    local out = {}
    if n == 0xffffffff then return out end
    for i = 0, n - 1 do
      local a = BUF + i * 12
      out[i + 1] = { dx = sys.s16(a), dy = sys.s16(a + 2), value = sys.u32(a + 4), strength = sys.u16(a + 8) }
    end
    return out
  end
  return sys
end

local function boot(vm, ctx)
  ctx.ram = {}
  ctx.violations = 0
  ctx.halted = false
  ctx.ended = false
  ctx.machine.ended = false
  local sys = make_sys(ctx, vm)
  ctx.sys = sys
  local prog = vm.config.colonies[ctx.ant.colony].program
  assert(type(prog) == "function", "mock colony needs a program function")
  ctx.co = coroutine.create(function() prog(sys) end)
end

function V:spawn(ant, scratch)
  local ctx = { ant = ant, spent = 0, budget = 0 }
  ctx.machine = setmetatable({ ctx = ctx, regs = {} }, Machine)
  new_mem(ctx, scratch)
  self.ctx[ant.id] = ctx
  boot(self, ctx)
end

-- Watchdog reset: RAM reloaded, registers as at boot, scratchpad kept.
function V:reset(ant)
  boot(self, self.ctx[ant.id])
end

function V:destroy(ant) self.ctx[ant.id] = nil end

-- Run one turn. Returns violation count and whether the pc is bad (never, for programs).
function V:run_turn(ant)
  local ctx = self.ctx[ant.id]
  ctx.spent, ctx.budget, ctx.violations = 0, ant.cycles, 0
  ctx.machine.ended = false
  if not ctx.halted then
    local ok, err = coroutine.resume(ctx.co)
    if not ok then error("mock ant " .. ant.id .. " program error: " .. tostring(err)) end
    if coroutine.status(ctx.co) == "dead" then ctx.halted = true end
  end
  return ctx.violations, false
end

return V
