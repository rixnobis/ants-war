-- The 14 exec-slot handlers. They talk to guest memory and registers only through a machine:
--   m:read_bytes(region, offset, length) -> string      region is "ram" or "spad"
--   m:write_bytes(region, offset, string)
--   m:get_reg(name) -> unsigned 32-bit value             name is "a0".."a3"
--   m:set_reg(name, value)                               name is "v0"
--   m:end_turn()                                         request the end of the turn (yield)
-- Handlers read the tick-start world state and only record intentions.
local S = {}

local R = require("rules")
local char, byte = string.char, string.byte

local BAD = R.bad_ptr

-- Map a whole guest range to a region and offset, or nil when any part falls outside.
function S.resolve(addr, len)
  if addr < 0 or addr > 0xffffffff or len < 0 then return nil end
  if addr + len > 0x100000000 then return nil end
  local last = addr + (len > 0 and len - 1 or 0)
  local phys, plast
  if addr < 0x80000000 then phys, plast = addr, last
  elseif addr < 0xa0000000 then
    if last >= 0xa0000000 then return nil end
    phys, plast = addr - 0x80000000, last - 0x80000000
  elseif addr < 0xc0000000 then
    if last >= 0xc0000000 then return nil end
    phys, plast = addr - 0xa0000000, last - 0xa0000000
  else
    return nil
  end
  if addr < 0x80000000 and last >= 0x80000000 then return nil end
  if plast < R.ram_size and phys < R.ram_size then return "ram", phys end
  -- The scratchpad is only reachable through its KUSEG address.
  if addr >= R.spad_base and addr < R.spad_base + R.spad_size and last < R.spad_base + R.spad_size then
    return "spad", addr - R.spad_base
  end
  return nil
end

local function s32(v) if v >= 0x80000000 then return v - 0x100000000 end return v end

local floor = math.floor
local function u16(v) v = v % 65536; return char(v % 256, floor(v / 256)) end
local function u32(v)
  v = v % 4294967296
  return char(v % 256, floor(v / 256) % 256, floor(v / 65536) % 256, floor(v / 16777216))
end
S.u16, S.u32 = u16, u32

local function get_u32(str, o) local a, b, c, d = byte(str, o + 1, o + 4); return a + b * 256 + c * 65536 + d * 16777216 end
S.get_u32 = get_u32

local H = {}

H[1] = function(m) m:end_turn(); return 0 end

H[2] = function(m, w, a)
  w:intend_set_type(a, m:get_reg("a0"))
  return 0
end

H[3] = function(m, w, a)
  local region, off = S.resolve(m:get_reg("a0"), R.self_size)
  if not region then return BAD end
  local v = w:self_view(a)
  local s = u32(v.tick) .. u32(v.type_id) .. u16(v.x) .. u16(v.y) .. u16(v.hp) .. u16(v.hp_max)
    .. u32(v.crop) .. u32(v.crop_max)
    .. char(v.level, v.brain, v.speed, v.strength, v.stamina, v.sense) .. u16(v.age) .. u32(v.store)
  m:write_bytes(region, off, s)
  return 0
end

H[4] = function(m, w, a)
  local max = math.min(m:get_reg("a1"), R.sense_cap)
  local region, off = S.resolve(m:get_reg("a0"), max * R.sense_item)
  if not region then return BAD end
  local list = w:sense(a, max)
  local parts = {}
  for i = 1, #list do
    local e = list[i]
    parts[i] = char(e.kind, e.level) .. u16(e.flags) .. u16(e.dx) .. u16(e.dy) .. u32(e.amount) .. u32(0)
  end
  if #list > 0 then m:write_bytes(region, off, table.concat(parts)) end
  return #list
end

H[5] = function(m, w, a)
  w:intend_move(a, s32(m:get_reg("a0")), s32(m:get_reg("a1")))
  return 0
end

H[6] = function(m, w, a)
  local len = m:get_reg("a1")
  if len < R.shout_min or len > R.shout_max then return BAD end
  local region, off = S.resolve(m:get_reg("a0"), len)
  if not region then return BAD end
  w:intend_shout(a, m:read_bytes(region, off, len))
  return 0
end

H[7] = function(m, w, a)
  local max = math.min(m:get_reg("a1"), R.listen_cap)
  local region, off = S.resolve(m:get_reg("a0"), max * R.heard_item)
  if not region then return BAD end
  local list = w:listen(a, max)
  local parts = {}
  for i = 1, #list do
    local e = list[i]
    parts[i] = u16(e.dx) .. u16(e.dy) .. char(e.len, 0) .. u16(0) .. e.data .. string.rep("\0", 32 - #e.data)
  end
  if #list > 0 then m:write_bytes(region, off, table.concat(parts)) end
  return #list
end

H[8] = function(m, w, a)
  w:intend_mark(a, m:get_reg("a0"))
  return 0
end

H[9] = function(m, w, a)
  local max = math.min(m:get_reg("a1"), R.smell_cap)
  local region, off = S.resolve(m:get_reg("a0"), max * R.scent_item)
  if not region then return BAD end
  local list = w:smell(a, max)
  local parts = {}
  for i = 1, #list do
    local e = list[i]
    parts[i] = u16(e.dx) .. u16(e.dy) .. u32(e.value) .. u16(e.strength) .. u16(0)
  end
  if #list > 0 then m:write_bytes(region, off, table.concat(parts)) end
  return #list
end

H[10] = function(m, w, a) w:intend_eat(a, m:get_reg("a0")); return 0 end
H[11] = function(m, w, a) w:intend_feed(a, m:get_reg("a0"), m:get_reg("a1")); return 0 end
H[12] = function(m, w, a) w:intend_bite(a, m:get_reg("a0")); return 0 end

H[13] = function(m, w, a)
  if not a.is_queen then return BAD end
  local gr, goff = S.resolve(m:get_reg("a0"), R.genome_size)
  if not gr then return BAD end
  local sr, soff = S.resolve(m:get_reg("a1"), R.stamp_size)
  if not sr then return BAD end
  local g = m:read_bytes(gr, goff, R.genome_size)
  local function pt(i) return math.min(byte(g, i), R.points_max) end
  w:intend_lay(a, { brain = pt(1), speed = pt(2), strength = pt(3), stamina = pt(4), sense = pt(5) },
    m:read_bytes(sr, soff, R.stamp_size))
  return 0
end

H[14] = function(m, w, a) w:kick(a); return 0 end

-- Run slot n for ant a. Unknown slots return -1.
function S.exec(n, m, w, a)
  local h = H[n]
  local v = h and h(m, w, a) or BAD
  m:set_reg("v0", v)
end

return S
