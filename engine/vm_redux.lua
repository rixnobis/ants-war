-- Redux adapter, written against the PCSX.runSlice / stopSlice / execSlots API.
-- Each ant owns a 2 MB RAM image, a 1 kB scratchpad and a copy of the register struct. A turn swaps
-- the ant into the emulator's single CPU, runs a slice, and swaps it back out.
local ffi = require("ffi")
local Slots = require("slots")
local R = require("rules")
local AntMem = require("antmem")

local V = {}
V.__index = V

local REG_BYTES = ffi.offsetof("psxRegisters", "rawPC")  -- GPR, CP0, CP2 data and control
local BIU_ADDR = 0xfffe0130
local BIU_VALUE = 0x0001e988
local ROM_SIZE = 0x80000                                  -- BIOS ROM, 512 kB
local STUB_OFFSET = 0x10000                               -- physical RAM offset of the setup stubs

local Psexe = require("psexe")

-- Parse a PS-EXE once per colony. The match driver has already checked every executable.
local function parse_exe(exe)
  local h, err = Psexe.parse(exe)
  if not h then error(err, 0) end
  return h
end

-- Machine over the live emulator memory (the running ant is the one swapped in).
local Machine = {}
Machine.__index = Machine
function Machine:read_bytes(region, off, len)
  return ffi.string((region == "ram" and self.mem or self.spad) + off, len)
end
function Machine:write_bytes(region, off, s)
  ffi.copy((region == "ram" and self.mem or self.spad) + off, s, #s)
end
function Machine:get_reg(name) return tonumber(self.regs.GPR.n[name]) end
function Machine:set_reg(name, v)
  -- v0 is register 2; setGPR also drops a load still pending for it.
  assert(name == "v0")
  PCSX.setGPR(2, v)
end
function Machine:end_turn() PCSX.stopSlice() end

-- Place the BIU stub and a store test in RAM, run them, and check that RAM writes land.
local function init_biu(mem)
  local function put(off, words)
    for i, w in ipairs(words) do
      local p = off + (i - 1) * 4
      mem[p], mem[p + 1], mem[p + 2], mem[p + 3] = w % 256, math.floor(w / 256) % 256, math.floor(w / 65536) % 256,
        math.floor(w / 16777216)
    end
  end
  local base = 0x80000000 + STUB_OFFSET
  -- lui t0,0xfffe ; lui t1,0x0001 ; ori t1,t1,0xe988 ; sw t1,0x130(t0) ; jr ra ; nop
  put(STUB_OFFSET, { 0x3c08fffe, 0x3c090001, 0x3529e988, 0xad090130, 0x03e00008, 0x00000000 })
  -- lui t0,0x8002 ; ori t1,zero,0x1234 ; sw t1,0(t0) ; jr ra ; nop    (stores to 0x80020000)
  put(STUB_OFFSET + 0x40, { 0x3c088002, 0x24091234, 0xad090000, 0x03e00008, 0x00000000 })
  mem[0x20000], mem[0x20001] = 0, 0
  PCSX.invalidateCache()
  PCSX.callGuest { pc = base }
  PCSX.callGuest { pc = base + 0x40 }
  assert(mem[0x20000] == 0x34 and mem[0x20001] == 0x12, "guest RAM writes do not land: BIU not configured")
  ffi.fill(mem, R.ram_size)
  assert(BIU_ADDR and BIU_VALUE)
end

function V.new(config, world)
  assert(PCSX and PCSX.runSlice and PCSX.stopSlice and PCSX.execSlots, "this Redux has no runSlice API")
  -- The engine only runs on the interpreter with the 2 MB RAM layout. Anything else shares state between
  -- ants (8 MB RAM) or bypasses the sandbox (dynarec), so refuse to start.
  local emu = PCSX.settings and PCSX.settings.emulator
  if type(emu) ~= "table" then error("engine error: PCSX.settings.emulator is not available", 0) end
  if emu.Dynarec ~= false then error("engine error: the interpreter must be active (run with -interpreter)", 0) end
  if emu["8Megs"] ~= false then error("engine error: the 8 MB RAM setting must be off", 0) end
  local self = setmetatable({}, V)
  self.config = config
  self.world = world
  self.mem = PCSX.getMemPtr()
  self.spad = PCSX.getScratchPtr()
  self.regs = PCSX.getRegisters()
  -- Slot calls are charged to the guest cycle counter, so the register struct must expose it.
  if not pcall(function() return self.regs.cycle end) then
    error("engine error: psxRegisters.cycle is not exposed by this Redux", 0)
  end
  -- psxRegisters has a const member (rawPC), so LuaJIT refuses the struct pointer as an ffi.copy
  -- destination; the register swap goes through a byte view of the same memory.
  self.regs_bytes = ffi.cast("uint8_t*", self.regs)
  -- BEV vectors land in the ROM, which must be zero-filled (no BIOS code may run).
  ffi.fill(PCSX.getRomPtr(), ROM_SIZE)
  self.ctx = {}
  self.exes = {}
  self.loaded = nil
  self.cur = nil
  init_biu(self.mem)
  self.images = AntMem.new(self.mem, config.swap)

  self.machine = setmetatable({ mem = self.mem, spad = self.spad, regs = self.regs }, Machine)
  -- Slot 0 is not registered: a store of 0 is a violation in the sandbox and never reaches the engine.
  -- Redux swallows errors raised by a handler, so every handler runs under the engine's own pcall; an
  -- error is kept in self.fatal and aborts the match at the end of the turn.
  for n = 1, 255 do
    PCSX.execSlots[n] = function()
      if self.fatal then return end
      if not self.cur then self.fatal = "slot " .. n .. " fired outside a turn"; return end
      local ok, cost = pcall(Slots.exec, n, self.machine, self.world, self.cur)
      if not ok then self.fatal = "slot " .. n .. " handler failed: " .. tostring(cost); PCSX.stopSlice(); return end
      -- The call costs cycles of the caller's budget (the running slice sees its budget consumed).
      self.regs.cycle = self.regs.cycle + cost
    end
  end
  return self
end

function V:exe_for(colony)
  local e = self.exes[colony]
  if not e then
    e = parse_exe(self.config.colonies[colony].exe)
    self.exes[colony] = e
  end
  return e
end

-- Boot state: RAM zeroed, executable copied, registers zero except pc, gp, sp and SR.
local function boot(self, ctx)
  local h = self:exe_for(ctx.ant.colony)
  self.images:clear(ctx.img)
  ffi.copy(ctx.img.ram + h.phys, h.payload, h.size)
  ffi.fill(ctx.regs, ffi.sizeof("psxRegisters") + 8)
  local r = ffi.cast("psxRegisters*", ctx.regs)
  r.GPR.n.gp = h.gp
  r.GPR.n.sp = h.sp
  r.CP0.r[12] = R.boot_sr
  ctx.pc = h.pc
end

function V:spawn(ant, scratch)
  local ctx = {
    ant = ant,
    img = self.images:alloc(),
    spad = ffi.new("uint8_t[?]", R.spad_size),
    regs = ffi.new("uint8_t[?]", ffi.sizeof("psxRegisters") + 8),
    pc = 0,
  }
  ffi.copy(ctx.spad, scratch, R.spad_size)
  self.ctx[ant.id] = ctx
  boot(self, ctx)
end

-- Watchdog reset: reload RAM from the executable, reset registers, keep the scratchpad.
function V:reset(ant)
  local ctx = self.ctx[ant.id]
  if self.loaded == ctx then self.loaded = nil end  -- the stored image is stale; do not save it back
  boot(self, ctx)
end

function V:destroy(ant)
  local ctx = self.ctx[ant.id]
  if self.loaded == ctx then self.loaded = nil end
  self.images:free(ctx.img)
  self.ctx[ant.id] = nil
end

local function swap_out(self)
  local c = self.loaded
  if not c then return end
  self.images:swap_out(c.img)
  ffi.copy(c.spad, self.spad, R.spad_size)
  ffi.copy(c.regs, self.regs, REG_BYTES)
  c.pc = tonumber(self.regs.rawPC)
  self.loaded = nil
end

local function swap_in(self, c)
  self.images:swap_in(c.img)
  ffi.copy(self.spad, c.spad, R.spad_size)
  ffi.copy(self.regs_bytes, c.regs, REG_BYTES)
  self.regs.pc = c.pc          -- goes through setPC, which drops any pending branch
  PCSX.invalidateCache()       -- the instruction cache starts empty every turn
  self.loaded = c
end

-- Run one turn. Returns the violation count and whether the pc ended outside RAM.
function V:run_turn(ant)
  local c = self.ctx[ant.id]
  swap_out(self)
  swap_in(self, c)
  self.cur = ant
  local res = PCSX.runSlice { cycles = ant.cycles, sandbox = true }
  self.cur = nil
  if self.fatal then error("engine error: " .. self.fatal, 0) end
  self.world:note(ant, res.status == "stopped" and "turn: ended by yield" or "turn: ran out of cycles")
  local region = Slots.resolve(res.pc, 1)
  -- For the colony's log, if this turn turns out to be its last or the watchdog fires.
  local cp0 = self.regs.CP0.r
  ant.where = string.format("pc=%08x", tonumber(res.pc) % 4294967296)
  if cp0[14] ~= 0 then
    ant.where = string.format("%s, last exception: epc=%08x cause=%d badvaddr=%08x", ant.where,
      tonumber(cp0[14]) % 4294967296, math.floor(tonumber(cp0[13]) % 128 / 4), tonumber(cp0[8]) % 4294967296)
  end
  return res.violations or 0, region ~= "ram"
end

function V:shutdown()
  swap_out(self)
  self.images:close()
  for n = 0, 255 do PCSX.execSlots[n] = nil end
end

return V
