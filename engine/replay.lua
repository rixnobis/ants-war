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
    { "format", 2 }, { "rules", rules.version }, { "seed", seed }, { "colonies", raw("[" .. table.concat(cols, ",") .. "]") },
  }))
end

-- One line for the tick just resolved, holding only what changed. docs/replay.md describes the rows.
-- An ant's row is left out when it neither moved nor lost hp nor changed type, and its crop fell by
-- exactly its upkeep (or was already empty). A food row is left out when its calories did not change.
function P:tick(world)
  local born, ants, food, ev = {}, {}, {}, {}
  local times = world:upkeep_times()
  for _, a in ipairs(world.ants) do
    if not a.rx then
      local p = a.pts
      born[#born + 1] = enc({ a.id, a.colony, a.level, a.x, a.y, a.hp, a.hp_max, a.crop,
        a.is_queen and 0 or a.crop_max, a.upkeep, a.type_id, p.brain, p.speed, p.strength, p.stamina, p.sense })
    elseif a.type_id ~= a.rtype or a.alive and (a.x ~= a.rx or a.y ~= a.ry or a.hp ~= a.rhp or a.type_id ~= a.rtype
        or a.crop ~= math.max(0, a.rcrop - a.upkeep * times)) then
      ants[#ants + 1] = enc({ a.id, a.x, a.y, a.hp, a.crop, a.type_id })
    end
    a.rx, a.ry, a.rhp, a.rtype, a.rcrop = a.x, a.y, a.hp, a.type_id, a.crop
  end
  for _, p in ipairs(world.food) do
    if p.cal ~= p.rcal then
      if p.rcal then food[#food + 1] = enc({ p.id, p.cal }) else food[#food + 1] = enc({ p.id, p.cal, p.x, p.y, p.kind }) end
      p.rcal = p.cal
    end
  end
  for i, e in ipairs(world.events) do ev[i] = enc(e) end
  local line = { { "t", world.tick } }
  if times > 1 then line[2] = { "upkeep", times } end   -- winter: everyone pays this many times over
  local function add(key, rows)
    if #rows > 0 then line[#line + 1] = { key, raw("[" .. table.concat(rows, ",") .. "]") } end
  end
  add("born", born); add("ants", ants); add("food", food); add("ev", ev)
  self:line(obj(line))
end

local SCORE_KEYS = { "alive", "held", "eaten", "laid", "hatched", "kills", "eggs_killed", "bitten", "starved", "aged", "faults" }
function P.score_json(score)
  local cols = {}
  for i, s in ipairs(score) do
    local kv = {}
    for k, key in ipairs(SCORE_KEYS) do kv[k] = { key, s[key] } end
    cols[i] = obj(kv)
  end
  return "[" .. table.concat(cols, ",") .. "]"
end

function P:result(res)
  self:line(obj({ { "result", raw(obj({
    { "outcome", res.outcome }, { "reason", res.reason or "" }, { "colony", res.colony },
    { "type_id", res.type_id }, { "tick", res.tick },
    { "score", raw(res.score and P.score_json(res.score) or "[]") },
  })) } }))
end

-- An engine error aborts the match; it is recorded as the last line.
function P:engine_error(msg)
  self:line(obj({ { "engine_error", tostring(msg) } }))
end

function P:close() self.f:close() end

return P
