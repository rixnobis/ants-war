local H = require("helpers")
local Slots = require("slots")

return function(T)
  local BAD = 0xffffffff

  -- Addresses that are bad for any access of 4 bytes or more.
  local bad_addrs = {
    ["past the 8 MB window"] = 0x00800000, ["past the 8 MB window kseg0"] = 0x80800000, ["past the 8 MB window kseg1"] = 0xa0800000,
    ["straddles the 8 MB window"] = 0x007ffffe, ["straddles the 2 MB fold"] = 0x003ffffe,
    ["straddles RAM end"] = 0x001ffffe, ["straddles RAM end kseg0"] = 0x801ffffe, ["kseg2"] = 0xc0000000,
    ["BIU register"] = 0xfffe0130, ["hardware io"] = 0x1f801000, ["exec slot byte"] = 0x1f802081,
    ["past scratchpad"] = 0x1f800400, ["straddles scratchpad end"] = 0x1f8003fe, ["before scratchpad"] = 0x1f7ffffe,
    ["scratchpad via kseg1"] = 0xbf800000, ["scratchpad kseg0 end straddle"] = 0x9f8003fe, ["ROM"] = 0xbfc00000,
    ["wraps the address space"] = 0xfffffffe, ["kuseg into kseg0"] = 0x7ffffffe,
  }
  local good_addrs = { ["RAM"] = 0x100, ["RAM kseg0"] = 0x80000100, ["RAM kseg1"] = 0xa0000100, ["scratchpad"] = 0x1f800000,
    ["RAM mirror 2"] = 0x00200100, ["RAM mirror 4 kseg0"] = 0x80600100, ["RAM mirror 3 kseg1"] = 0xa0400100,
    ["scratchpad via kseg0"] = 0x9f800000 }

  local function names(t)
    local n = {}
    for k in pairs(t) do n[#n + 1] = k end
    table.sort(n)
    return n
  end

  -- slot, a0 pointer size, args builder
  local ptr_slots = {
    { n = 3, name = "self", size = 36, call = function(w, a, m, p) return H.slot(w, a, m, 3, p, 0) end },
    { n = 4, name = "sense", size = 16, call = function(w, a, m, p) return H.slot(w, a, m, 4, p, 1) end },
    { n = 6, name = "shout", size = 4, call = function(w, a, m, p) return H.slot(w, a, m, 6, p, 4) end },
    { n = 7, name = "listen", size = 40, call = function(w, a, m, p) return H.slot(w, a, m, 7, p, 1) end },
    { n = 9, name = "smell", size = 12, call = function(w, a, m, p) return H.slot(w, a, m, 9, p, 1) end },
    { n = 13, name = "lay genome", size = 8, call = function(w, a, m, p) return H.slot(w, a, m, 13, p, 0x200) end },
    { n = 13, name = "lay stamp", size = 1024, call = function(w, a, m, p) return H.slot(w, a, m, 13, 0x100, p) end },
  }

  for _, s in ipairs(ptr_slots) do
    T.test("pointers: " .. s.name .. " rejects every bad pointer class and does nothing", function()
      for _, cls in ipairs(names(bad_addrs)) do
        local w = H.world(2)
        local q = w.ants[1]
        w:begin_tick()
        local m = H.machine()
        T.eq(s.call(w, q, m, bad_addrs[cls]), BAD, s.name .. " with " .. cls)
        T.ok(q.int.shout == nil and q.int.lay == nil and q.sensed == nil, "state changed by a bad pointer: " .. cls)
      end
    end)
    T.test("pointers: " .. s.name .. " accepts every valid segment and an exact fit at the end of RAM", function()
      for _, cls in ipairs(names(good_addrs)) do
        local w = H.world(2)
        local q = w.ants[1]
        w:begin_tick()
        T.ok(s.call(w, q, H.machine(), good_addrs[cls]) ~= BAD, s.name .. " with " .. cls)
      end
      local w = H.world(2)
      w:begin_tick()
      T.ok(s.call(w, w.ants[1], H.machine(), 0x200000 - s.size) ~= BAD, "exact fit")
      w = H.world(2)
      w:begin_tick()
      T.eq(s.call(w, w.ants[1], H.machine(), 0x200000 - s.size + 1), BAD, "one byte over")
    end)
  end

  T.test("pointers: shout length outside 1..32 and lay from a worker return -1", function()
    local w = H.world(2)
    local q = w.ants[1]
    local wk = H.worker(w, 1, 0, 0)
    w:begin_tick()
    local m = H.machine()
    T.eq(H.slot(w, q, m, 6, 0x100, 0), BAD)
    T.eq(H.slot(w, q, m, 6, 0x100, 33), BAD)
    T.eq(H.slot(w, q, m, 6, 0x100, 32), 0)
    T.eq(H.slot(w, wk, m, 13, 0x100, 0x200), BAD)
    T.eq(H.slot(w, q, m, 99, 0, 0), BAD)
  end)

  T.test("slots: self writes the 36-byte layout", function()
    local w = H.world(2)
    local q = w.ants[1]
    w:begin_tick()
    local m = H.machine()
    T.eq(H.slot(w, q, m, 3, 0x1000, 0), 0)
    T.eq(m:u32(0x1000), 1, "tick")
    T.eq(m:u32(0x1004), q.type_id, "type")
    T.eq(m:s16(0x1008), q.x, "x")
    T.eq(m:s16(0x100a), q.y, "y")
    T.eq(m:u32(0x1010), q.crop, "crop")
    T.eq(m:peek(0x1018, 1):byte(), 4, "level")
    T.eq(m:u32(0x1020), q.crop, "store")
  end)

  T.test("slots: sense orders by distance, dx, dy, engine order; records handles", function()
    local w = H.world(2)
    local s = H.worker(w, 1, 0, 0)
    local ant_l = H.worker(w, 2, -100, 0, nil, 5)   -- d2 10000, dx -100
    local ant_r = H.worker(w, 2, 100, 0)            -- d2 10000, dx 100
    H.egg(w, 2, 0, -100, 300)                       -- d2 10000, dx 0, dy -100
    w:new_food(0, 100, 77, 0, 0, 0)                 -- d2 10000, dx 0, dy 100
    w:new_food(0, 100, 78, 0, 0, 0)                 -- exact tie: engine order
    w:new_food(5, 5, 9, 0, 0, 0)                    -- nearest
    w:new_food(2000, 0, 9, 0, 0, 0)                 -- outside radius 1024
    w:begin_tick()
    local m = H.machine()
    T.eq(H.slot(w, s, m, 4, 0x2000, 32), 6)
    local got = {}
    for i = 0, 5 do
      local a = 0x2000 + i * 16
      got[#got + 1] = { m:peek(a, 1):byte(), m:s16(a + 4), m:s16(a + 6), m:u32(a + 8), m:peek(a + 2, 1):byte() }
    end
    local want = { { 3, 5, 5, 9, 0 }, { 1, -100, 0, 10, 1 }, { 2, 0, -100, 0, 0 }, { 3, 0, 100, 77, 0 }, { 3, 0, 100, 78, 0 }, { 1, 100, 0, 10, 0 } }
    for i, e in ipairs(want) do
      for k = 1, 5 do T.eq(got[i][k], e[k], "entry " .. i .. " field " .. k) end
    end
    -- handles index the returned list
    T.eq(w:handle(s, 1).ref, ant_l)
    T.eq(w:handle(s, 5).ref, ant_r)
    T.eq(w:handle(s, 6), nil)
    -- a smaller max truncates, and the cap is 32
    w:begin_tick()
    T.eq(H.slot(w, s, m, 4, 0x2000, 3), 3)
    T.eq(#s.sensed.list, 3)
    for i = 1, 40 do w:new_food(i, i, 1, 0, 0, 0) end
    w:begin_tick()
    T.eq(H.slot(w, s, m, 4, 0x2000, 100), 32)
  end)

  T.test("slots: a handle means nothing on the next tick", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 0, 0, nil, 0)
    w:new_food(10, 0, 500, 0, 0, 0)
    w:begin_tick()
    local m = H.machine()
    T.eq(H.slot(w, a, m, 4, 0x2000, 8), 1)
    w:resolve()
    w:begin_tick()
    H.slot(w, a, m, 10, 0, 0)          -- eat with the stale handle, no sense this tick
    w:resolve()
    T.eq(a.crop, 0, "nothing eaten")
  end)

  T.test("slots: a repeated action replaces the first call", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 0, 0)
    w:begin_tick()
    local m = H.machine()
    H.slot(w, a, m, 5, 10, 0)
    H.slot(w, a, m, 5, 0, 7)
    w:resolve()
    T.eq(a.x, 0); T.eq(a.y, 7)
  end)

  T.test("slots: shout is audible next tick only, to ants within 1.0, not the shouter", function()
    local w = H.world(2)
    local s = H.worker(w, 1, 0, 0, nil, 50)
    local near = H.worker(w, 2, 3000, 0)
    local far = H.worker(w, 2, 5000, 0)
    w:begin_tick()
    local m = H.machine()
    m:poke(0x300, "hello")
    T.eq(H.slot(w, s, m, 6, 0x300, 5), 0)
    w:resolve()
    T.eq(s.crop, 50 - 1 - 1, "shout costs 1 + 5/8 = 1, plus upkeep 1")
    w:begin_tick()
    T.eq(H.slot(w, near, m, 7, 0x400, 16), 1)
    T.eq(m:s16(0x400), -3000); T.eq(m:peek(0x404, 1):byte(), 5); T.eq(m:peek(0x408, 5), "hello")
    T.eq(H.slot(w, far, m, 7, 0x400, 16), 0)
    T.eq(H.slot(w, s, m, 7, 0x400, 16), 0, "shouter excluded")
    w:resolve()
    w:begin_tick()
    T.eq(H.slot(w, near, m, 7, 0x400, 16), 0, "gone after one tick")
  end)

  T.test("slots: mark, smell ordering and decay", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 0, 0, nil, 50)
    w:begin_tick()
    local m = H.machine()
    H.slot(w, a, m, 8, 0xabcdef01, 0)
    w:resolve()
    T.eq(a.crop, 50 - 1 - 1)
    w:begin_tick()
    T.eq(H.slot(w, a, m, 9, 0x500, 4), 1)
    T.eq(m:u32(0x504), 0xabcdef01)
    T.eq(m:peek(0x508, 1):byte(), 255, "strength 255 when first smelled")
    w:resolve()
    w:begin_tick()
    H.slot(w, a, m, 9, 0x500, 4)
    T.eq(m:peek(0x508, 1):byte(), 254)
  end)

  T.test("slots: move is clamped to speed in the same direction and to the map", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 0, 0)          -- speed 16
    local b = H.worker(w, 1, 32700, 0)
    w:begin_tick()
    local m = H.machine()
    H.slot(w, a, m, 5, 3000, 4000)
    H.slot(w, b, m, 5, 1000, 0)
    w:resolve()
    T.eq(a.x, 9); T.eq(a.y, 12, "(3,4) scaled to length 15 or 16 stays on direction")
    T.ok(a.x * a.x + a.y * a.y <= 16 * 16)
    T.eq(b.x, 32716)
    w:begin_tick()
    H.slot(w, b, m, 5, 1000, 0)
    H.slot(w, a, m, 5, 0xffffff00, 0)     -- negative
    w:resolve()
    for _ = 1, 4 do w:begin_tick(); H.slot(w, b, m, 5, 1000, 0); w:resolve() end
    T.eq(b.x, 32767, "clamped at the edge")
  end)

  T.test("slots: bite costs 2 and needs contact; out of contact does nothing", function()
    local w = H.world(2)
    local a = H.worker(w, 1, 0, 0, nil, 10)
    local near = H.worker(w, 2, 200, 0, nil, 10)
    local far = H.worker(w, 2, 300, 0, nil, 10)
    w:begin_tick()
    local m = H.machine()
    H.slot(w, a, m, 4, 0x2000, 8)
    H.slot(w, a, m, 12, 0, 0)       -- near
    w:resolve()
    T.eq(near.hp, 10 - 1, "bite damage 1 + 0")
    T.eq(a.crop, 10 - 2 - 1)
    w:begin_tick()
    H.slot(w, a, m, 4, 0x2000, 8)
    H.slot(w, a, m, 12, 1, 0)       -- far
    w:resolve()
    T.eq(far.hp, 10)
    T.eq(a.crop, 10 - 2 - 1 - 1, "no bite cost without contact")
  end)
end
