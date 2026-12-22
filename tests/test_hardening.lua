-- Tests for the review follow-ups: resolution order, slot cycle cost, engine start checks, run-match.sh
-- quoting, address model, handler errors, type-ID stream and forfeits.
local ffi = require("ffi")
local H = require("helpers")
local Slots = require("slots")
local Rules = require("rules")
local Prng = require("prng")
local World = require("world")
local Match = require("match")
local Config = require("config")
local Fake = require("fake_redux")

local BAD = 0xffffffff

local function sq(s) return "'" .. s:gsub("'", "'\\''") .. "'" end
local function slurp(path)
  local f = assert(io.open(path, "rb"))
  local s = f:read("*a")
  f:close()
  return s
end
local function hex(s) return (s:gsub(".", function(c) return string.format("%02x", c:byte()) end)) end

return function(T)
  local function sensed(w, a, m) H.slot(w, a, m, 4, 0x1000, 32) end

  -- 1. Resolution order -----------------------------------------------------------------------

  T.test("order: a violating ant dies first and its intentions are discarded", function()
    local w = H.world(2)
    local bad = H.worker(w, 1, 0, 0, { strength = 5 }, 500)
    local mate = H.worker(w, 1, 50, 0, nil, 500)
    local victim = H.worker(w, 2, 100, 0, nil, 100)
    bad.type_id = 0
    w:begin_tick()
    local m = H.machine()
    sensed(w, bad, m)
    H.slot(w, bad, m, 2, 0x77, 0)          -- set_type
    H.slot(w, bad, m, 12, 1, 0)            -- bite the nearest (mate or victim)
    local m2 = H.machine()
    sensed(w, mate, m2)
    H.slot(w, mate, m2, 11, 0, 100)        -- feed the nearest: the violator
    w:flag_violation(bad, 1, false)
    local hp, crop = victim.hp, mate.crop
    w:resolve()
    T.ok(not bad.alive, "violator dead")
    T.eq(bad.type_id, 0, "its set_type is discarded")
    T.eq(victim.hp, hp, "its bite is discarded")
    T.eq(mate.crop, crop - 1, "feeding a dead ant moves nothing (only upkeep paid)")
  end)

  T.test("order: an ant bitten to 0 hp does not eat, feed, lay or move in that tick", function()
    local w = H.world(2)
    local biter = H.worker(w, 1, 0, 0, { strength = 30 }, 50)
    local victim = H.worker(w, 2, 100, 0, nil, 300)
    local mate = H.worker(w, 2, 150, 0, nil, 0)
    victim.hp = 1
    w:begin_tick()
    local mb, mv = H.machine(), H.machine()
    sensed(w, biter, mb); H.slot(w, biter, mb, 12, 0, 0)
    sensed(w, victim, mv)
    H.slot(w, victim, mv, 11, 1, 100)       -- feed the mate
    H.slot(w, victim, mv, 5, 1000, 0)       -- move
    local mx = victim.x
    w:resolve()
    T.ok(not victim.alive)
    T.eq(mate.crop, 0 - 0, "the dead ant fed nobody"); T.ok(mate.crop <= 0)
    T.eq(victim.x, mx, "did not move")
    T.eq(H.food_at(w, 100, 0).cal, 300, "death food from the full crop: 75% of (300+100)")
  end)

  T.test("order: an ant starved to 0 hp dies in that tick and does not count for the end check", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 700, 700, nil, 0)
    a.hp = 1
    w:begin_tick(); w:resolve()
    T.ok(not a.alive)
    T.ok(H.food_at(w, 700, 700) ~= nil)
  end)

  T.test("order: bites come before the 0-hp death pass, so a bite that kills still costs the biter", function()
    local w = H.world(2)
    local biter = H.worker(w, 1, 0, 0, { strength = 30 }, 50)
    local victim = H.worker(w, 2, 100, 0, nil, 0)
    victim.hp = 5
    w:begin_tick()
    local m = H.machine()
    sensed(w, biter, m); H.slot(w, biter, m, 12, 0, 0)
    w:resolve()
    T.ok(not victim.alive)
    T.ok(biter.crop <= 50 - Rules.cost_bite)
  end)

  -- 2. Slot cycle cost and caching -----------------------------------------------------------

  T.test("cost: a slot call costs 50 cycles, plus 20 per entry written by sense, listen and smell", function()
    local w = H.world(2)
    local q = w.ants[1]
    for i = 1, 3 do w:new_food(q.x + i * 10, q.y, 100, 0, 0, 0) end
    w:begin_tick()
    local m = H.machine()
    m.regs.a0, m.regs.a1 = 0x1000, 32
    T.eq(Slots.exec(4, m, w, q), 50 + 20 * 3, "sense with 3 entries")
    m.regs.a0, m.regs.a1 = 0x1000, 32
    T.eq(Slots.exec(9, m, w, q), 50, "smell with no marks")
    w.pher[1] = { x = q.x, y = q.y, value = 1, strength = 255 }
    q.cache = {}
    m.regs.a0, m.regs.a1 = 0x1000, 32
    T.eq(Slots.exec(9, m, w, q), 70, "smell with one mark")
    w.audible = { { id = 99, x = q.x, y = q.y, len = 1, data = "x" } }
    q.cache = {}
    m.regs.a0, m.regs.a1 = 0x1000, 16
    T.eq(Slots.exec(7, m, w, q), 70, "listen with one shout")
    m.regs.a0, m.regs.a1 = 0x00900000, 32
    T.eq(Slots.exec(4, m, w, q), 50, "a bad pointer still costs the call")
    T.eq(Slots.exec(14, m, w, q), 50, "kick")
    T.eq(Slots.exec(200, m, w, q), 50, "unknown slot")
  end)

  T.test("cost: the mock VM charges it against the turn budget", function()
    local calls = 0
    local colonies = {
      { name = "a", program = function(sys) while true do calls = calls + 1; sys.kick() end end },
      { name = "b", program = function(sys) while true do sys.kick() end end },
    }
    Match.run { seed = "cost", vm = "mock", max_ticks = 1, colonies = colonies }
    -- Queen budget 20000 cycles, 50 per call: 400 calls, then the turn ends.
    T.eq(calls, 20000 / 50)
  end)

  T.test("cost: vm_redux adds it to the guest cycle counter", function()
    local deltas = {}
    local fake = Fake.new { runSlice = function(f, o, P)
      local c0 = f.regs.cycle
      P.execSlots[14]()
      deltas[#deltas + 1] = tonumber(f.regs.cycle - c0)
      P.execSlots[9]()
      deltas[#deltas + 1] = tonumber(f.regs.cycle - c0)
      return { status = "stopped", cycles = 10, violations = 0, pc = 0x80010004 }
    end }
    PCSX = fake.PCSX
    package.loaded["vm_redux"] = nil
    local ok, err = pcall(Match.run, { seed = "c", vm = "redux", max_ticks = 1,
      colonies = { { name = "a", exe = Fake.exe() }, { name = "b", exe = Fake.exe() } } })
    PCSX = nil
    T.ok(ok, tostring(err))
    T.eq(deltas[1], 50); T.eq(deltas[2], 100)
  end)

  T.test("cache: sense, smell and listen are computed once per ant per tick", function()
    local w = H.world(2)
    local q = w.ants[1]
    w:new_food(q.x + 10, q.y, 100, 0, 0, 0)
    w.pher[1] = { x = q.x, y = q.y, value = 1, strength = 255 }
    w.audible = { { id = 99, x = q.x, y = q.y, len = 1, data = "x" } }
    local n = { sense = 0, smell = 0, listen = 0 }
    for _, k in ipairs { "sense", "smell", "listen" } do
      local orig = w[k .. "_full"]
      w[k .. "_full"] = function(...) n[k] = n[k] + 1; return orig(...) end
    end
    w:begin_tick()
    local m = H.machine()
    for _ = 1, 5 do
      T.eq(H.slot(w, q, m, 4, 0x1000, 32), 1)
      T.eq(H.slot(w, q, m, 9, 0x1000, 32), 1)
      T.eq(H.slot(w, q, m, 7, 0x1000, 16), 1)
    end
    T.eq(n.sense, 1); T.eq(n.smell, 1); T.eq(n.listen, 1)
    T.eq(H.slot(w, q, m, 4, 0x1000, 0), 0, "a smaller max still gives a prefix")
    w:resolve()
    w:begin_tick()
    H.slot(w, q, m, 4, 0x1000, 32)
    T.eq(n.sense, 2, "recomputed the next tick")
  end)

  -- 3 and 4. Redux start checks ---------------------------------------------------------------

  local function start(opts)
    local fake = Fake.new(opts)
    PCSX = fake.PCSX
    package.loaded["vm_redux"] = nil
    local ok, res = pcall(function() return require("vm_redux").new({ colonies = {} }, {}) end)
    PCSX = nil
    return fake, ok, res
  end

  T.test("redux start: refuses a dynarec", function()
    local _, ok, err = start { dynarec = true }
    T.ok(not ok and tostring(err):find("interpreter", 1, true), tostring(err))
  end)

  T.test("redux start: refuses the 8 MB RAM setting", function()
    local _, ok, err = start { eightmb = true }
    T.ok(not ok and tostring(err):find("8 MB", 1, true), tostring(err))
  end)

  T.test("redux start: zeroes the BIOS ROM and registers no slot 0", function()
    local fake, ok, err = start {}
    T.ok(ok, tostring(err))
    for i = 0, 0x7ffff do if fake.rom[i] ~= 0 then error("ROM byte " .. i .. " not zero") end end
    T.eq(fake.PCSX.execSlots[0], nil, "slot 0 is not registered")
    T.ok(fake.PCSX.execSlots[1] ~= nil)
  end)

  T.test("redux start: refuses when psxRegisters has no cycle field", function()
    local fake = Fake.new {}
    local real = fake.PCSX.getRegisters
    fake.PCSX.getRegisters = function() return setmetatable({}, { __index = function() error("no member") end }) end
    PCSX = fake.PCSX
    package.loaded["vm_redux"] = nil
    local ok, err = pcall(function() return require("vm_redux").new({ colonies = {} }, {}) end)
    PCSX = nil
    T.ok(not ok and tostring(err):find("cycle", 1, true), tostring(err))
  end)

  -- 7. Address model --------------------------------------------------------------------------

  T.test("address model: pc check accepts RAM in every segment and mirror, nothing else", function()
    local cases = {
      [0x80010000] = false, [0x00010000] = false, [0xa0010000] = false, [0x80210000] = false, [0xa0410000] = false,
      [0x1f800000] = true, [0x9f800000] = true, [0xbfc00000] = true, [0xbf800000] = true,
      [0x80800000] = true, [0x1f801000] = true,
    }
    for pc, bad in pairs(cases) do
      local fake = Fake.new { runSlice = function() return { status = "stopped", cycles = 1, violations = 0, pc = pc } end }
      PCSX = fake.PCSX
      package.loaded["vm_redux"] = nil
      local V = require("vm_redux")
      local w = H.world(2)
      local vm = V.new({ colonies = { { exe = Fake.exe() }, { exe = Fake.exe() } } }, w)
      vm:spawn(w.ants[1], string.rep("\0", 1024))
      local _, badpc = vm:run_turn(w.ants[1])
      PCSX = nil
      T.eq(badpc, bad, string.format("pc %08x", pc))
    end
  end)

  T.test("address model: resolve and the pc check are one function", function()
    local f = slurp(TEST_ROOT .. "/engine/vm_redux.lua")
    T.ok(f:find("Slots.resolve(res.pc", 1, true), "vm_redux checks pc with Slots.resolve")
    local s = slurp(TEST_ROOT .. "/engine/slots.lua")
    T.ok(s:find("MUST match the sandbox of", 1, true))
  end)

  -- 8. Handler errors ------------------------------------------------------------------------

  T.test("handlers: an error in a slot handler aborts the match and is recorded in the replay", function()
    local real = Slots.exec
    local fake = Fake.new { runSlice = function(f, o, P) P.execSlots[2](); return { status = "stopped", cycles = 1, violations = 0, pc = 0x80010004 } end }
    PCSX = fake.PCSX
    package.loaded["vm_redux"] = nil
    Slots.exec = function() error("boom") end
    local out = os.tmpname()
    local ok, err = pcall(Match.run, { seed = "h", vm = "redux", out = out, max_ticks = 5,
      colonies = { { name = "a", exe = Fake.exe() }, { name = "b", exe = Fake.exe() } } })
    Slots.exec = real
    PCSX = nil
    local rep = slurp(out)
    os.remove(out)
    T.ok(not ok and tostring(err):find("boom", 1, true), "match aborted: " .. tostring(err))
    T.ok(rep:find('{"engine_error":"', 1, true) and rep:find("boom", 1, true), "replay has the engine error")
  end)

  T.test("handlers: a slot fired outside a turn is a hard error", function()
    local fake = Fake.new { runSlice = function() return { status = "stopped", cycles = 1, violations = 0, pc = 0x80010004 } end }
    PCSX = fake.PCSX
    package.loaded["vm_redux"] = nil
    local V = require("vm_redux")
    local w = H.world(2)
    local vm = V.new({ colonies = { { exe = Fake.exe() }, { exe = Fake.exe() } } }, w)
    vm:spawn(w.ants[1], string.rep("\0", 1024))
    fake.PCSX.execSlots[5]()
    local ok, err = pcall(vm.run_turn, vm, w.ants[1])
    PCSX = nil
    T.ok(not ok and tostring(err):find("outside a turn", 1, true), tostring(err))
  end)

  -- 6, 9. Type-IDs ---------------------------------------------------------------------------

  T.test("type-ids: a type-ID no colony was issued is a draw", function()
    local w = H.world(2)
    w.ants[1].type_id = 0x12345678
    w.ants[2].alive = false
    local res
    for _ = 1, 16 do w:begin_tick(); res = w:resolve() end
    T.eq(res.outcome, "draw"); T.eq(res.colony, 0); T.eq(res.reason, "foreign type-ID")
  end)

  T.test("type-ids: drawn from their own stream, seeded from the seed and \\0type-id", function()
    for _, seed in ipairs { "a", "beacon-17", "" } do
      local w = H.world(2, seed, nil, true)
      local p = Prng.new(seed .. "\0type-id")
      T.eq(w.type_ids[1], p:next_u32())
      T.eq(w.type_ids[2], p:next_u32())
      local one = H.world(1, seed, nil, true)
      local map = Prng.new(seed)
      local side = 2 * Rules.nest_range + 1
      local ex = map:below(side) - Rules.nest_range
      local ey = map:below(side) - Rules.nest_range
      T.eq(one.ants[1].x, ex); T.eq(one.ants[1].y, ey)  -- the map's own stream lays the first nest
    end
  end)

  -- 10. Forfeits -----------------------------------------------------------------------------

  local function le(v) return Fake.le(v) end
  local function exe_with(over)
    local e = Fake.exe()
    local function put(o, v) e = e:sub(1, o) .. le(v) .. e:sub(o + 5) end
    for o, v in pairs(over) do put(o, v) end
    return e
  end

  local bad_exes = {
    ["bad magic"] = "XS-P EXE" .. Fake.exe():sub(9),
    ["t_size too big"] = exe_with { [0x1c] = 0xffffff00 },
    ["t_size just over RAM"] = exe_with { [0x1c] = 0x200001 },
    ["t_addr outside RAM"] = exe_with { [0x18] = 0x80800000 },
    ["t_addr in the scratchpad"] = exe_with { [0x18] = 0x1f800000 },
    ["load range wraps"] = exe_with { [0x18] = 0xfffffff0 },
    ["truncated payload"] = Fake.exe():sub(1, -2),
    ["truncated header"] = Fake.exe():sub(1, 0x100),
    ["empty"] = "",
  }
  local names = {}
  for k in pairs(bad_exes) do names[#names + 1] = k end
  table.sort(names)

  for _, name in ipairs(names) do
    T.test("forfeit: " .. name .. " loses to the other colony before tick 1", function()
      local out = os.tmpname()
      for bad = 1, 2 do
        local cols = { { name = "a", exe = Fake.exe() }, { name = "b", exe = Fake.exe() } }
        cols[bad].exe = bad_exes[name]
        local res = Match.run { seed = "f", vm = "redux", out = out, colonies = cols }
        T.eq(res.outcome, "win"); T.eq(res.colony, 3 - bad); T.eq(res.tick, 0)
        T.eq(res.type_id, res.type_ids[3 - bad])
        T.eq(res.reason, "forfeit " .. bad)
        local rep = slurp(out)
        T.ok(rep:find('"result":', 1, true) and rep:find('"reason":"forfeit ' .. bad .. '"', 1, true), "recorded")
        T.ok(not rep:find('"t":1,', 1, true), "no tick ran")
      end
      os.remove(out)
    end)
  end

  T.test("forfeit: all colonies forfeiting is a draw", function()
    local res = Match.run { seed = "f", vm = "redux",
      colonies = { { name = "a", exe = "" }, { name = "b", exe = "junk" } } }
    T.eq(res.outcome, "draw"); T.eq(res.colony, 0); T.eq(res.tick, 0); T.eq(res.reason, "forfeit 1,2")
  end)

  -- 5. run-match.sh quoting ------------------------------------------------------------------

  local NASTY = "]==]\n\"'\\ os.exit() --[==[ $(touch pwned) `x` ;"

  T.test("config: values with ]==], quotes, newlines and os.exit() round-trip literally", function()
    local text = "seed=" .. hex(NASTY) .. "\nout=" .. hex(NASTY .. "o") .. "\nengine_dir=" .. hex("/e") .. "\nmax_ticks=" .. hex("123")
      .. "\ncolony=" .. hex(NASTY .. "n") .. ":" .. hex(NASTY .. "p") .. ":" .. hex("ab") .. "\n"
    local c = Config.parse(text)
    T.eq(c.seed, NASTY); T.eq(c.out, NASTY .. "o"); T.eq(c.max_ticks, 123)
    T.eq(c.colonies[1].name, NASTY .. "n"); T.eq(c.colonies[1].exe_path, NASTY .. "p"); T.eq(c.colonies[1].sha256, "ab")
  end)

  T.test("config: the parser is strict", function()
    local ok_line = "seed=00\nout=00\nengine_dir=00\ncolony=00:00:00\n"
    T.ok(pcall(Config.parse, ok_line))
    for what, text in pairs {
      ["unknown key"] = ok_line .. "evil=00\n", ["odd hex"] = "seed=0\nout=00\nengine_dir=00\ncolony=00:00:00\n",
      ["upper hex"] = "seed=0A\nout=00\nengine_dir=00\ncolony=00:00:00\n",
      ["raw value"] = "seed=\"x\"\nout=00\nengine_dir=00\ncolony=00:00:00\n",
      ["duplicate"] = ok_line .. "seed=00\n", ["no colony"] = "seed=00\nout=00\nengine_dir=00\n",
      ["max_ticks not digits"] = ok_line .. "max_ticks=" .. hex("1e9") .. "\n",
      ["colony fields"] = "seed=00\nout=00\nengine_dir=00\ncolony=00:00\n",
      ["lua code"] = ok_line .. "os.exit()\n", ["missing out"] = "seed=00\nengine_dir=00\ncolony=00:00:00\n",
    } do
      T.ok(not pcall(Config.parse, text), what .. " accepted")
    end
  end)

  T.test("run-match.sh: a hostile seed and file names reach the engine only as data", function()
    local dir = io.popen("mktemp -d"):read("*l")
    local exe_name = dir .. "/x" .. NASTY:gsub("/", "_") .. ".ps-exe"
    local f = assert(io.open(exe_name, "wb")); f:write("abc"); f:close()
    local dump = dir .. "/dump"
    -- A stand-in for Redux: loads the first -dofile the way Redux does, then parses ANTS_CONFIG_TEXT.
    local driver = dir .. "/driver.lua"
    local d = assert(io.open(driver, "w"))
    d:write(string.format([[
package.path = %q .. "/engine/?.lua;" .. package.path
local cfg
for i = 1, #arg do if arg[i] == "-dofile" then cfg = arg[i + 1]; break end end
dofile(cfg)
local c = require("config").parse(ANTS_CONFIG_TEXT)
local function hex(s) return (s:gsub(".", function(ch) return string.format("%%02x", ch:byte()) end)) end
local o = assert(io.open(%q, "w"))
o:write(hex(c.seed), "\n", hex(c.out), "\n", hex(c.colonies[1].name), "\n", hex(c.colonies[1].exe_path), "\n",
  hex(c.colonies[1].sha256), "\n", tostring(c.max_ticks), "\n", #c.colonies, "\n")
o:close()
print("result outcome=draw colony=0 type_id=0 tick=0 reason=stub")
]], TEST_ROOT, dump))
    d:close()
    local fake = dir .. "/fake-redux"
    local fh = assert(io.open(fake, "w"))
    fh:write("#!/bin/sh\nexec luajit " .. sq(driver) .. " \"$@\"\n")
    fh:close()
    os.execute("chmod +x " .. sq(fake))
    local cmd = table.concat({ "sh", sq(TEST_ROOT .. "/tools/run-match.sh"), "--redux", sq(fake), "--seed", sq(NASTY),
      "--out", sq(NASTY .. "out"), "--max-ticks", "77", sq(exe_name), sq(exe_name) }, " ")
    local ok = os.execute(cmd .. " >" .. sq(dir .. "/log") .. " 2>&1")
    local log = slurp(dir .. "/log")
    T.ok(ok == 0 or ok == true, "run-match.sh failed: " .. log)
    local lines = {}
    for l in slurp(dump):gmatch("[^\n]+") do lines[#lines + 1] = l end
    T.eq(lines[1], hex(NASTY), "seed")
    T.ok(lines[2]:match("72" .. "65706c61792e6a736f6e6c$"), "engine out is the private replay path")  -- ...replay.jsonl
    local base = exe_name:match("[^/]*$"):gsub("%.ps%-exe$", "")
    T.eq(lines[3], hex(base), "colony name")
    T.eq(lines[4], hex(exe_name), "exe path")
    T.eq(lines[6], "77")
    T.eq(lines[7], "2")
    local p = io.open("pwned") or io.open(dir .. "/pwned"); T.ok(p == nil, "command substitution ran")
    os.execute("rm -rf " .. sq(dir))
  end)
end
