-- Strict parser for the match configuration file written by tools/run-match.sh. No value from the
-- command line or from a file name is ever pasted into Lua source: every value travels hex-encoded,
-- one `key=value` per line, and is decoded here.
--   seed=<hex>  out=<hex>  engine_dir=<hex>  max_ticks=<hex of decimal digits>   (max_ticks optional)
--   log_dir=<hex>  swap=<hex of map or copy>                                       (both optional)
--   colony=<hex name>:<hex exe path>:<hex sha256>[:<hex blob path>]                (one or more)
local M = {}

local function unhex(s, what)
  if #s % 2 ~= 0 or s:find("[^0-9a-f]") then error("config: bad hex in " .. what, 0) end
  return (s:gsub("%x%x", function(h) return string.char(tonumber(h, 16)) end))
end

local SINGLE = { seed = true, out = true, engine_dir = true, max_ticks = true, log_dir = true, swap = true }

function M.parse(text)
  if type(text) ~= "string" then error("config: no text", 0) end
  local cfg = { colonies = {} }
  local seen = {}
  local n = 0
  for line in text:gmatch("[^\n]+") do
    n = n + 1
    local key, val = line:match("^([a-z_]+)=([0-9a-f:]*)$")
    if not key then error("config: malformed line " .. n, 0) end
    if SINGLE[key] then
      if seen[key] then error("config: duplicate " .. key, 0) end
      seen[key] = true
      if val:find(":", 1, true) then error("config: bad value for " .. key, 0) end
      local v = unhex(val, key)
      if key == "max_ticks" then
        if not v:match("^%d+$") or #v > 9 then error("config: bad max_ticks", 0) end
        v = tonumber(v)
      end
      cfg[key] = v
    elseif key == "colony" then
      local f = {}
      for part in (val .. ":"):gmatch("([^:]*):") do f[#f + 1] = part end
      if #f ~= 3 and #f ~= 4 then error("config: bad colony line " .. n, 0) end
      local c = { name = unhex(f[1], "colony name"), exe_path = unhex(f[2], "colony exe"), sha256 = unhex(f[3], "colony sha256") }
      if f[4] then c.blob_path = unhex(f[4], "colony blob") end
      cfg.colonies[#cfg.colonies + 1] = c
    else
      error("config: unknown key " .. key, 0)
    end
  end
  for _, k in ipairs { "seed", "out", "engine_dir" } do
    if not seen[k] then error("config: missing " .. k, 0) end
  end
  if #cfg.colonies < 1 then error("config: no colonies", 0) end
  return cfg
end

return M
