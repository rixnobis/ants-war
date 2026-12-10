-- Match driver: builds the world, boots the queens, runs ticks until the end check fires.
local Rules = require("rules")
local World = require("world")
local Replay = require("replay")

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
  local vm = require(config.vm == "redux" and "vm_redux" or "vm_mock").new(config, world)
  local replay = config.out and Replay.open(config.out) or nil
  if replay then replay:header(rules, config.seed, config.colonies, world.type_ids) end

  for i, c in ipairs(config.colonies) do
    local blob = c.blob or default_blob(world.type_ids[i])
    assert(#blob == rules.stamp_size, "queen blob must be 1024 bytes")
    vm:spawn(world.ants[i], blob)
  end

  local result
  repeat
    world:begin_tick()
    local tick = world.tick
    local ants = world.ants
    for i = 1, #ants do
      local a = ants[i]
      a.turned = tick
      local violations, badpc = vm:run_turn(a)
      if violations > 0 or badpc then world:flag_violation(a, violations, badpc) end
    end
    result = world:resolve()
    for _, a in ipairs(world.died) do vm:destroy(a) end
    for _, a in ipairs(world.resets) do if a.alive then vm:reset(a) end end
    for _, a in ipairs(world.spawned) do vm:spawn(a, a.stamp) end
    if replay then replay:tick(world) end
  until result

  if replay then replay:result(result); replay:close() end
  if vm.shutdown then vm:shutdown() end
  result.type_ids = world.type_ids
  return result
end

return M
