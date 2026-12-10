-- PS-EXE parsing. Pure: no emulator needed. A malformed executable returns nil and a reason, it never
-- raises, so the match driver can make that colony forfeit.
local Slots = require("slots")
local R = require("rules")

local M = {}

local function u32le(s, o)
  local a, b, c, d = s:byte(o + 1, o + 4)
  return a + b * 256 + c * 65536 + d * 16777216
end

-- Returns { pc, gp, addr, size, phys, sp, payload } or nil, reason.
function M.parse(exe)
  if type(exe) ~= "string" then return nil, "no executable" end
  if #exe < R.exe_header then return nil, "ps-exe too short" end
  if exe:sub(1, 8) ~= "PS-X EXE" then return nil, "bad ps-exe magic" end
  local h = {
    pc = u32le(exe, 0x10), gp = u32le(exe, 0x14), addr = u32le(exe, 0x18), size = u32le(exe, 0x1c),
    sp_base = u32le(exe, 0x30), sp_off = u32le(exe, 0x34),
  }
  if h.size > R.ram_size then return nil, "ps-exe size too big" end
  local region, off = Slots.resolve(h.addr, math.max(h.size, 1))
  if region ~= "ram" then return nil, "ps-exe load address outside RAM" end
  if #exe < R.exe_header + h.size then return nil, "ps-exe payload truncated" end
  h.phys = off
  h.sp = h.sp_base ~= 0 and (h.sp_base + h.sp_off) % 4294967296 or R.default_sp
  h.payload = exe:sub(R.exe_header + 1, R.exe_header + h.size)
  return h
end

return M
