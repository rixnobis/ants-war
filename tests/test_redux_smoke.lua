-- Smoke test of engine/vm_redux.lua against a fake PCSX table. It checks the adapter's own logic
-- (boot, swap, slot dispatch, death rules wiring), not the emulator.
local ffi = require("ffi")
local Fake = require("fake_redux")

return function(T)
  -- Real Redux declares rawPC const and hands out a pointer; the first real match died on this in the
  -- register swap, which the old fake (non-const rawPC, struct value) let through.
  T.test("fake PCSX: psxRegisters* is not an ffi.copy destination, like Redux", function()
    local fake = Fake.new {}
    local regs = fake.PCSX.getRegisters()
    local buf = ffi.new("uint8_t[16]")
    T.ok(not pcall(ffi.copy, regs, buf, 16), "copy into psxRegisters* must fail")
    T.ok(pcall(ffi.copy, ffi.cast("uint8_t*", regs), buf, 16), "copy through a byte view works")
    regs.pc = 0x80010000
    T.eq(regs.pc, 0x80010000, "pc written through the setPC path")
  end)

  T.test("vm_redux (fake PCSX): boot state, swap, slots and a short match", function()
    local exe_gp, exe_sp = 0x80020000, 0x801fff00
    local exe = Fake.exe()
    local fake = Fake.new { runSlice = function(f, o, P)
      local regs, mem, spad = f.regs, f.mem, f.spad
      T.eq(regs.CP0.r[12], 0x40000000, "SR at boot")
      T.eq(regs.GPR.n.gp % 2 ^ 32, exe_gp)
      T.eq(regs.GPR.n.sp % 2 ^ 32, exe_sp)
      T.eq(ffi.string(mem + 0x10000, 16), "PAYLOAD-0123456!", "payload loaded")
      T.ok(o.sandbox and o.cycles > 0)
      T.eq(spad[0] + spad[1] * 256 + spad[2] * 65536 + spad[3] * 16777216 ~= 0, true, "scratchpad holds the stamp")
      regs.GPR.n.a0 = 4242
      P.execSlots[2]()
      P.execSlots[14]()
      P.execSlots[1]()
      T.ok(f.stopped, "yield slot stops the slice")
      f.stopped = false
      T.eq(regs.GPR.n.v0, 0, "v0 written")
      return { status = "stopped", cycles = 10, violations = 0, pc = 0x80010004 }
    end }
    PCSX = fake.PCSX
    package.loaded["vm_redux"] = nil
    local Match = require("match")
    local res = Match.run {
      seed = "smoke", vm = "redux", max_ticks = 20,
      colonies = { { name = "a", exe = exe }, { name = "b", exe = exe } },
    }
    PCSX = nil
    T.eq(res.outcome, "draw", "a type-ID nobody was issued wins nothing"); T.eq(res.tick, 16); T.eq(res.type_id, 4242)
    T.ok(fake.slices >= 32)
    T.eq(fake.PCSX.execSlots[3], nil, "slots removed at shutdown")
  end)
end
