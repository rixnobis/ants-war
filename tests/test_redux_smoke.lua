-- Smoke test of engine/vm_redux.lua against a fake PCSX table. It checks the adapter's own logic
-- (boot, swap, slot dispatch, death rules wiring), not the emulator.
local ffi = require("ffi")

return function(T)
  T.test("vm_redux (fake PCSX): boot state, swap, slots and a short match", function()
    ffi.cdef [[
    typedef union { struct { uint32_t r0, at, v0, v1, a0, a1, a2, a3, t0, t1, t2, t3, t4, t5, t6, t7,
      s0, s1, s2, s3, s4, s5, s6, s7, t8, t9, k0, k1, gp, sp, s8, ra, lo, hi; } n; uint32_t r[34]; } fake_gpr;
    typedef union { uint32_t r[32]; } fake_cp0;
    typedef union { uint32_t r[32]; } fake_cp2;
    typedef struct { fake_gpr GPR; fake_cp0 CP0; fake_cp2 CP2D; fake_cp2 CP2C; uint32_t rawPC; } psxRegisters;
    ]]
    ffi.metatype("psxRegisters", {
      __index = function(r, k) if k == "pc" then return r.rawPC end error("no member " .. tostring(k)) end,
      __newindex = function(r, k, v) if k == "pc" then r.rawPC = v else error("no member " .. tostring(k)) end end,
    })
    local mem = ffi.new("uint8_t[?]", 0x200000)
    local spad = ffi.new("uint8_t[?]", 1024)
    local regs = ffi.new("psxRegisters")
    local slice_calls, stopped = 0, false
    local exe_hdr_pc, exe_gp, exe_sp = 0x80010000, 0x80020000, 0x801fff00
    local function le(v) return string.char(v % 256, math.floor(v / 256) % 256, math.floor(v / 65536) % 256, math.floor(v / 16777216)) end
    local exe = "PS-X EXE" .. string.rep("\0", 8) .. le(exe_hdr_pc) .. le(exe_gp) .. le(0x80010000) .. le(16)
      .. string.rep("\0", 0x30 - 0x20) .. le(0x801fff00) .. le(0)
    exe = exe .. string.rep("\0", 0x800 - #exe) .. "PAYLOAD-0123456!"

    local PCSX_F
    PCSX_F = {
      execSlots = {},
      getMemPtr = function() return mem end,
      getScratchPtr = function() return spad end,
      getRegisters = function() return regs end,
      setGPR = function(i, v) regs.GPR.r[i] = v end,
      invalidateCache = function() end,
      stopSlice = function() stopped = true end,
      callGuest = function(a)
        -- Pretend the BIU stub ran: the store-test stub (at +0x40) writes 0x1234 to 0x80020000.
        if a.pc == 0x80000000 + 0x10000 + 0x40 then mem[0x20000], mem[0x20001] = 0x34, 0x12 end
      end,
      runSlice = function(o)
        slice_calls = slice_calls + 1
        T.eq(regs.CP0.r[12], 0x40000000 , "SR at boot")
        T.eq(regs.GPR.n.gp % 2 ^ 32, exe_gp)
        T.eq(regs.GPR.n.sp % 2 ^ 32, exe_sp)
        T.eq(ffi.string(mem + 0x10000, 16), "PAYLOAD-0123456!", "payload loaded")
        T.ok(o.sandbox and o.cycles > 0)
        T.eq(spad[0] + spad[1] * 256 + spad[2] * 65536 + spad[3] * 16777216 ~= 0, true, "scratchpad holds the stamp")
        regs.GPR.n.a0 = 4242
        PCSX_F.execSlots[2]()
        PCSX_F.execSlots[14]()
        PCSX_F.execSlots[1]()
        T.ok(stopped, "yield slot stops the slice")
        stopped = false
        T.eq(regs.GPR.n.v0, 0, "v0 written")
        return { status = "stopped", cycles = 10, violations = 0, pc = 0x80010004 }
      end,
    }
    PCSX = PCSX_F
    package.loaded["vm_redux"] = nil
    local Match = require("match")
    local res = Match.run {
      seed = "smoke", vm = "redux", max_ticks = 20,
      colonies = { { name = "a", exe = exe }, { name = "b", exe = exe } },
    }
    PCSX = nil
    T.eq(res.outcome, "win"); T.eq(res.tick, 16); T.eq(res.type_id, 4242)
    T.ok(slice_calls >= 32)
    T.eq(PCSX_F.execSlots[3], nil, "slots removed at shutdown")
  end)
end
