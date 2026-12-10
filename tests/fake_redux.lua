-- A fake PCSX table for exercising engine/vm_redux.lua without the emulator.
local ffi = require("ffi")

local F = {}

local defined = false
local function cdef()
  if defined then return end
  defined = true
  ffi.cdef [[
  typedef union { struct { uint32_t r0, at, v0, v1, a0, a1, a2, a3, t0, t1, t2, t3, t4, t5, t6, t7,
    s0, s1, s2, s3, s4, s5, s6, s7, t8, t9, k0, k1, gp, sp, s8, ra, lo, hi; } n; uint32_t r[34]; } fake_gpr;
  typedef union { uint32_t r[32]; } fake_cp0;
  typedef union { uint32_t r[32]; } fake_cp2;
  typedef struct { fake_gpr GPR; fake_cp0 CP0; fake_cp2 CP2D; fake_cp2 CP2C; uint32_t rawPC; uint64_t cycle; } psxRegisters;
  ]]
  ffi.metatype("psxRegisters", {
    __index = function(r, k) if k == "pc" then return r.rawPC end error("no member " .. tostring(k)) end,
    __newindex = function(r, k, v) if k == "pc" then r.rawPC = v else error("no member " .. tostring(k)) end end,
  })
end

local function le(v) return string.char(v % 256, math.floor(v / 256) % 256, math.floor(v / 65536) % 256, math.floor(v / 16777216)) end
F.le = le

-- A PS-EXE with a 16 byte payload at 0x80010000.
function F.exe()
  local e = "PS-X EXE" .. string.rep("\0", 8) .. le(0x80010000) .. le(0x80020000) .. le(0x80010000) .. le(16)
    .. string.rep("\0", 0x30 - 0x20) .. le(0x801fff00) .. le(0)
  return e .. string.rep("\0", 0x800 - #e) .. "PAYLOAD-0123456!"
end

-- opts.dynarec, opts.eightmb: settings (default false); opts.runSlice(fake, o): the slice body.
function F.new(opts)
  cdef()
  opts = opts or {}
  local f = {
    mem = ffi.new("uint8_t[?]", 0x200000), spad = ffi.new("uint8_t[?]", 1024),
    rom = ffi.new("uint8_t[?]", 0x80000), regs = ffi.new("psxRegisters"), stopped = false, slices = 0,
  }
  ffi.fill(f.rom, 0x80000, 0xaa)
  local P
  P = {
    settings = { emulator = { Dynarec = opts.dynarec or false, ["8Megs"] = opts.eightmb or false } },
    -- Like Redux, errors raised by a handler are swallowed.
    execSlots = setmetatable({}, { __newindex = function(t, k, fn)
      rawset(t, k, fn and function() pcall(fn) end or nil)
    end }),
    getMemPtr = function() return f.mem end,
    getScratchPtr = function() return f.spad end,
    getRomPtr = function() return f.rom end,
    getRegisters = function() return f.regs end,
    setGPR = function(i, v) f.regs.GPR.r[i] = v end,
    invalidateCache = function() end,
    stopSlice = function() f.stopped = true end,
    callGuest = function(a)
      if a.pc == 0x80000000 + 0x10000 + 0x40 then f.mem[0x20000], f.mem[0x20001] = 0x34, 0x12 end
    end,
    runSlice = function(o)
      f.slices = f.slices + 1
      return opts.runSlice(f, o, P)
    end,
  }
  f.PCSX = P
  return f
end

return F
