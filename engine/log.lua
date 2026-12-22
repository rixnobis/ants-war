-- One text file per colony with what its ants wrote through the log slot, and why the engine reset or
-- killed any of them. Only the person running the match sees these files.
local R = require("rules")

local L = {}
L.__index = L

function L.open(dir, colonies)
  local self = setmetatable({ files = {}, count = {} }, L)
  for i in ipairs(colonies) do
    self.files[i] = assert(io.open(dir .. "/colony" .. i .. ".log", "wb"))
    self.count[i] = 0
  end
  return self
end

function L:tick(world)
  for _, l in ipairs(world.log_lines) do
    local c = l.a.colony
    local n = self.count[c] + 1
    self.count[c] = n
    if n <= R.log_lines_max then
      local text = l.text:gsub("%z.*", ""):gsub("[\r\n]+$", ""):gsub("[^\32-\126]", ".")
      self.files[c]:write(string.format("%d %s%d: %s\n", world.tick, l.a.is_queen and "queen" or "ant", l.a.id, text))
    elseif n == R.log_lines_max + 1 then
      self.files[c]:write("(log full, later lines dropped)\n")
    end
  end
end

function L:close(world)
  for i, f in ipairs(self.files) do
    local notes = world and world.notes[i] or {}
    if #notes > 0 then f:write("--- what the ants did, counted over the whole match\n") end
    table.sort(notes)
    for _, what in ipairs(notes) do f:write(string.format("%8d  %s\n", notes[what], what)) end
    f:close()
  end
end

return L
