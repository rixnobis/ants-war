-- Match driver: builds the world, boots the queens, runs ticks until the end check fires.
local Rules = require("rules")
local World = require("world")
local Replay = require("replay")
local Psexe = require("psexe")
local Log = require("log")

local M = {}

local function copy(t)
  local o = {}
  for k, v in pairs(t) do o[k] = v end
  return o
end

-- Default Queen scratchpad: the colony type-ID in the first 4 bytes.
local function default_blob(type_id)
  local Slots = require("slots")
  return Slots.u32(type_id) .. string.rep("\0", Rules.stamp_size - 4)
end

function M.run(config)
  local rules = Rules
  if config.max_ticks or config.rules then
    rules = copy(Rules)
    if config.max_ticks then rules.tick_limit = config.max_ticks end
    -- Optional overrides, for tests and experiments. A scored match never sets these.
    for k, v in pairs(config.rules or {}) do rules[k] = v end
  end
  local world = World.new(rules, config.seed, config.colonies)

  -- A colony whose executable is not a valid PS-EXE that fits in RAM forfeits before tick 1.
  local forfeits, valid = {}, {}
  for i, c in ipairs(config.colonies) do
    if config.vm == "redux" then
      local h, err = Psexe.parse(c.exe)
      if not h then forfeits[#forfeits + 1] = { colony = i, reason = err } end
    end
    if not forfeits[#forfeits] or forfeits[#forfeits].colony ~= i then valid[#valid + 1] = i end
  end
  if #forfeits > 0 and #valid <= 1 then
    local res
    local names = {}
    for i, f in ipairs(forfeits) do names[i] = tostring(f.colony) end
    local why = "forfeit " .. table.concat(names, ",")
    if #valid == 1 then
      res = { outcome = "win", reason = why, colony = valid[1], type_id = world.type_ids[valid[1]], tick = 0 }
    else
      res = { outcome = "draw", reason = why, colony = 0, type_id = 0, tick = 0 }
    end
    res.forfeits, res.type_ids = forfeits, world.type_ids
    if config.out then
      local replay = Replay.open(config.out)
      replay:header(rules, config.seed, config.colonies, world.type_ids)
      replay:result(res)
      replay:close()
    end
    return res
  end
  -- Several colonies remain: the forfeiting ones are out, their queens never live.
  for _, f in ipairs(forfeits) do world.ants[f.colony].alive = false end

  local vm = require(config.vm == "redux" and "vm_redux" or "vm_mock").new(config, world)
  local replay = config.out and Replay.open(config.out) or nil
  if replay then replay:header(rules, config.seed, config.colonies, world.type_ids) end

  -- Any error from here on aborts the match and is recorded in the replay before it propagates.
  local ok, res = pcall(M.play, config, rules, world, vm, replay)
  if not ok then
    if replay then replay:engine_error(res); replay:close() end
    if vm.shutdown then pcall(vm.shutdown, vm) end
    error(res, 0)
  end
  res.forfeits = forfeits
  return res
end

function M.play(config, rules, world, vm, replay)
  for i, c in ipairs(config.colonies) do
    if world.ants[i].alive then
      local blob = c.blob or default_blob(world.type_ids[i])
      assert(#blob == rules.stamp_size, "queen blob must be 1024 bytes")
      vm:spawn(world.ants[i], blob)
    end
  end

  local logs = config.log_dir and Log.open(config.log_dir, config.colonies) or nil
  local result
  repeat
    world:begin_tick()
    local tick = world.tick
    local ants = world.ants
    for i = 1, #ants do
      local a = ants[i]
      a.turned = tick
      local violations, badpc = vm:run_turn(a)
      if violations > 0 or badpc then world:flag_violation(a, violations, badpc, a.where) end
    end
    result = world:resolve()
    for _, a in ipairs(world.died) do vm:destroy(a) end
    for _, a in ipairs(world.resets) do if a.alive then vm:reset(a) end end
    for _, a in ipairs(world.spawned) do vm:spawn(a, a.stamp) end
    if replay then replay:tick(world) end
    if logs then logs:tick(world) end
  until result

  result.score = world:final_score()
  if replay then replay:result(result); replay:close() end
  if logs then logs:close(world) end
  if vm.shutdown then vm:shutdown() end
  result.type_ids = world.type_ids
  return result
end

return M
