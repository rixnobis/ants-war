-- Known answers from tests/prng_ref.c (gcc), seed "ants".
return function(T)
  local Prng = require("prng")
  T.test("prng: fnv1a32 and seeded state match the C reference", function()
    T.eq(Prng.fnv1a32("ants"), 3018114239)
    local p = Prng.new("ants")
    T.eq(p[1], 2467847049); T.eq(p[2], 1939665494); T.eq(p[3], 3464879502); T.eq(p[4], 37456540)
  end)
  T.test("prng: xoshiro128** outputs match the C reference", function()
    local p = Prng.new("ants")
    local want = { 1263308841, 549003915, 2289981901, 1359420484, 2552188841, 1033996952, 3251635556, 3645471387 }
    for i, v in ipairs(want) do T.eq(p:next_u32(), v, "output " .. i) end
  end)
  T.test("prng: below(n) matches the C reference rejection sampler", function()
    local p = Prng.new("ants")
    for _ = 1, 8 do p:next_u32() end
    local want = { { 1, 0 }, { 2, 0 }, { 3, 2 }, { 10, 1 }, { 1000, 128 }, { 3000000000, 2220900518 } }
    for _, c in ipairs(want) do T.eq(p:below(c[1]), c[2], "below " .. c[1]) end
  end)
  T.test("prng: mul32 is exact", function()
    T.eq(Prng.mul32(0xffffffff, 0xffffffff), 1)
    T.eq(Prng.mul32(0x85ebca6b, 0xc2b2ae35), 3519783463)
    T.eq(Prng.mul32(65537, 65537), 131073)
  end)
  T.test("prng: below stays in range and hits every value", function()
    local p, seen = Prng.new("range"), {}
    for _ = 1, 2000 do
      local v = p:below(7)
      assert(v >= 0 and v < 7)
      seen[v] = true
    end
    for v = 0, 6 do assert(seen[v], "missing " .. v) end
  end)
end
