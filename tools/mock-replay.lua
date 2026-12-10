-- Writes out/mock.jsonl: the two scripted mock colonies for 3000 ticks.
-- Run from the repo root: luajit tools/mock-replay.lua [seed] [out-path]
local root = (arg and arg[0] or ""):match("^(.*)/tools/[^/]*$") or "."
package.path = root .. "/engine/?.lua;" .. root .. "/tests/?.lua;" .. package.path

local C = require("colonies")
local Match = require("match")

local seed = arg and arg[1] or "mock-seed"
local out = arg and arg[2] or (root .. "/out/mock.jsonl")
os.execute("mkdir -p '" .. out:match("^(.*)/[^/]*$") .. "'")

local r = Match.run {
  seed = seed, vm = "mock", out = out, max_ticks = 3000, rules = { hatch_crop = 800 },
  colonies = {
    { name = "forager", sha256 = string.rep("a", 64), program = C.make { genome = { 1, 20, 10, 12, 12 } } },
    { name = "raider", sha256 = string.rep("b", 64), program = C.make { raid = true, genome = { 1, 18, 12, 10, 12 } } },
  },
}
print(string.format("wrote %s: %s after %d ticks", out, r.outcome, r.tick))
