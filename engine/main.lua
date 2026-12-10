-- Entry point for Redux (-dofile). Reads the global ANTS_CONFIG table:
--   { seed = "...", out = "replay.jsonl", max_ticks = <optional>, engine_dir = "<path to engine/>",
--     colonies = { { name = "...", exe_path = "...", sha256 = "...", blob_path = "<optional>" }, ... } }
local cfg = assert(ANTS_CONFIG, "ANTS_CONFIG is not set")

local dir = cfg.engine_dir
if not dir then
  local src = debug.getinfo(1, "S").source
  dir = src:match("^@(.*)/[^/]*$") or "."
end
package.path = dir .. "/?.lua;" .. package.path

local function slurp(path)
  local f = assert(io.open(path, "rb"))
  local s = f:read("*a")
  f:close()
  return s
end

local function go()
  local Match = require("match")
  local colonies = {}
  for i, c in ipairs(cfg.colonies) do
    colonies[i] = {
      name = c.name, sha256 = c.sha256, exe = slurp(c.exe_path),
      blob = c.blob_path and slurp(c.blob_path) or nil,
    }
  end
  return Match.run {
    seed = cfg.seed, colonies = colonies, vm = "redux", out = cfg.out, max_ticks = cfg.max_ticks,
  }
end

local ok, res = pcall(go)
if not ok then
  io.stderr:write("ants engine error: ", tostring(res), "\n")
  print("ants engine error: " .. tostring(res))
  PCSX.quit(1)
else
  print(string.format("result outcome=%s colony=%d type_id=%d tick=%d reason=%s", res.outcome, res.colony,
    res.type_id, res.tick, res.reason or ""))
  PCSX.quit(0)
end
