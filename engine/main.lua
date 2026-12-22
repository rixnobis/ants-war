-- Entry point for Redux (-dofile). Reads the global ANTS_CONFIG_TEXT: the hex-encoded key=value
-- configuration written by tools/run-match.sh (see config.lua). Nothing in it is ever run as Lua.
local here = debug.getinfo(1, "S").source:match("^@(.*)/[^/]*$") or "."
package.path = here .. "/?.lua;" .. package.path
local okc, cfg = pcall(function() return require("config").parse(ANTS_CONFIG_TEXT) end)
if not okc then
  io.stderr:write("ants engine error: ", tostring(cfg), "\n")
  print("ants engine error: " .. tostring(cfg))
  PCSX.quit(1)
  return
end
package.path = cfg.engine_dir .. "/?.lua;" .. package.path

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
    log_dir = cfg.log_dir, swap = cfg.swap,
  }
end

local ok, res = pcall(go)
if not ok then
  io.stderr:write("ants engine error: ", tostring(res), "\n")
  print("ants engine error: " .. tostring(res))
  PCSX.quit(1)
else
  print(string.format("result outcome=%s colony=%d type_id=%d tick=%d reason=%s", res.outcome, res.colony,
    res.type_id, res.tick, res.reason or "last_standing"))
  if res.score then print("score " .. require("replay").score_json(res.score)) end
  PCSX.quit(0)
end
