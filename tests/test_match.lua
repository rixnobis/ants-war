local C = require("colonies")
local Match = require("match")

return function(T)
  local function read(path)
    local f = assert(io.open(path, "rb"))
    local s = f:read("*a")
    f:close()
    return s
  end

  local function run(seed, out)
    return Match.run {
      seed = seed, vm = "mock", out = out, max_ticks = 2000, rules = { hatch_crop = 800 },
      colonies = {
        { name = "forager", sha256 = string.rep("a", 64), program = C.make { genome = { 1, 20, 10, 12, 12 } } },
        { name = "raider", sha256 = string.rep("b", 64), program = C.make { raid = true, genome = { 1, 18, 12, 10, 12 } } },
      },
    }
  end

  local function count(s, ev) local n = 0; for _ in s:gmatch('%["' .. ev .. '"') do n = n + 1 end; return n end

  T.test("match: two scripted colonies, 2000 ticks, byte-identical replays for the same seed", function()
    local tmp = os.tmpname()
    local a, b, c = tmp .. ".a", tmp .. ".b", tmp .. ".c"
    local r1 = run("seed-one", a)
    local r2 = run("seed-one", b)
    local r3 = run("seed-two", c)
    T.eq(r1.tick, 2000, "ran the full 2000 ticks")
    T.eq(r1.outcome, "draw")
    local ra, rb, rc = read(a), read(b), read(c)
    T.eq(#ra > 100000, true, "replay is not empty")
    T.ok(ra == rb, "same seed: replays differ")
    T.ok(ra ~= rc, "different seed: replays are identical")
    T.eq(r1.tick, r2.tick)
    for _, ev in ipairs { "lay", "hatch", "eat", "feed", "bite", "shout", "mark" } do
      T.ok(count(ra, ev) > 0, "no " .. ev .. " events in the replay")
    end
    local first = ra:match("^[^\n]*")
    T.ok(first:find('"rules":"v0"', 1, true) and first:find('"seed":"seed-one"', 1, true), "header")
    T.ok(first:find(string.rep("a", 64), 1, true) and first:find('"name":"raider"', 1, true), "header colonies")
    T.ok(ra:find('"result":', 1, true) ~= nil)
    T.ok(not ra:find("%d%.%d"), "no floats in the replay")
    local lines = 0
    for _ in ra:gmatch("\n") do lines = lines + 1 end
    T.eq(lines, 2000 + 2, "header + 2000 ticks + result")
    os.remove(a); os.remove(b); os.remove(c)
  end)
end
