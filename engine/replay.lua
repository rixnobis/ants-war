-- JSON Lines replay writer. Output is deterministic: integers only, fixed key order, no floats.
local P = {}
P.__index = P

local function enc(v)
  local t = type(v)
  if t == "number" then
    assert(v % 1 == 0, "replay: non-integer number")
    return string.format("%d", v)
  elseif t == "string" then
    return '"' .. v:gsub('[%c"\\]', function(c)
      if c == '"' then return '\\"' elseif c == "\\" then return "\\\\" end
      return string.format("\\u%04x", c:byte())
    end) .. '"'
  elseif t == "table" then
    local out = {}
    for i = 1, #v do out[i] = enc(v[i]) end
    return "[" .. table.concat(out, ",") .. "]"
  end
  error("replay: cannot encode " .. t)
end
P.enc = enc

-- Object from an ordered list of { key, value } pairs; a value that is a function is called for raw JSON.
local function obj(pairs_list)
  local out = {}
  for i = 1, #pairs_list do
    local kv = pairs_list[i]
    local val = kv[2]
    out[i] = enc(kv[1]) .. ":" .. (type(val) == "table" and val.raw or enc(val))
  end
  return "{" .. table.concat(out, ",") .. "}"
end
local function raw(s) return { raw = s } end

function P.open(path)
  local f = assert(io.open(path, "wb"))
  return setmetatable({ f = f }, P)
end

function P:line(s) self.f:write(s, "\n") end

function P:header(rules, seed, colonies, type_ids)
  local cols = {}
  for i, c in ipairs(colonies) do
    cols[i] = obj({ { "name", c.name }, { "sha256", c.sha256 or "" }, { "type_id", type_ids[i] } })
  end
  self:line(obj({
    { "rules", rules.version }, { "seed", seed }, { "colonies", raw("[" .. table.concat(cols, ",") .. "]") },
  }))
end

-- One line for the tick just resolved.
function P:tick(world)
  local ants, eggs, food = {}, {}, {}
  for i, a in ipairs(world.ants) do
    ants[i] = enc({ a.id, a.colony, a.type_id, a.x, a.y, a.hp, a.crop, a.level, a.alive and 1 or 0 })
  end
  for _, e in ipairs(world.eggs) do
    if e.alive then eggs[#eggs + 1] = enc({ e.id, e.colony, e.x, e.y, e.hatch, e.cost }) end
  end
  for _, p in ipairs(world.food) do
    if p.alive then food[#food + 1] = enc({ p.id, p.x, p.y, p.cal }) end
  end
  local ev, stats = {}, {}
  for i, e in ipairs(world.events) do ev[i] = enc(e) end
  for i, s in ipairs(world:stats()) do stats[i] = enc(s) end
  self:line(obj({
    { "t", world.tick },
    { "ants", raw("[" .. table.concat(ants, ",") .. "]") },
    { "eggs", raw("[" .. table.concat(eggs, ",") .. "]") },
    { "food", raw("[" .. table.concat(food, ",") .. "]") },
    { "ev", raw("[" .. table.concat(ev, ",") .. "]") },
    { "stats", raw("[" .. table.concat(stats, ",") .. "]") },
  }))
end

function P:result(res)
  self:line(obj({ { "result", raw(obj({
    { "outcome", res.outcome }, { "reason", res.reason or "" }, { "colony", res.colony },
    { "type_id", res.type_id }, { "tick", res.tick },
  })) } }))
end

-- An engine error aborts the match; it is recorded as the last line.
function P:engine_error(msg)
  self:line(obj({ { "engine_error", tostring(msg) } }))
end

function P:close() self.f:close() end

return P
