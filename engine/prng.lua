-- xoshiro128** on unsigned 32-bit values. State seeded from a string through
-- FNV-1a 32 and splitmix32. No floats leak out: every result is an integer in [0, 2^32).
local bit = require("bit")
local bxor, band, lshift, rshift, rol = bit.bxor, bit.band, bit.lshift, bit.rshift, bit.rol

local M = {}
local TWO32 = 4294967296

local function u(x)
  x = x % TWO32
  return x
end

-- Exact 32x32 multiply modulo 2^32 (the 16-bit split keeps every partial below 2^53).
local function mul32(a, b)
  local hi = (rshift(a, 16) * b) % 65536
  return (hi * 65536 + band(a, 0xffff) * b) % TWO32
end
M.mul32 = mul32

function M.fnv1a32(s)
  local h = 2166136261
  for i = 1, #s do
    h = mul32(bxor(h, s:byte(i)) % TWO32, 16777619)
  end
  return h
end

-- Returns the next splitmix32 state and output.
local function splitmix32(x)
  x = (x + 0x9e3779b9) % TWO32
  local z = mul32(u(bxor(x, rshift(x, 16))), 0x85ebca6b)
  z = mul32(u(bxor(z, rshift(z, 13))), 0xc2b2ae35)
  return x, u(bxor(z, rshift(z, 16)))
end

local Prng = {}
Prng.__index = Prng

function M.from_state(s0, s1, s2, s3)
  return setmetatable({ s0, s1, s2, s3 }, Prng)
end

function M.new(seed)
  local x = M.fnv1a32(seed)
  local st = {}
  for i = 1, 4 do
    local v
    x, v = splitmix32(x)
    st[i] = v
  end
  if st[1] == 0 and st[2] == 0 and st[3] == 0 and st[4] == 0 then st[1] = 1 end
  return setmetatable(st, Prng)
end

function Prng:next_u32()
  local s0, s1, s2, s3 = self[1], self[2], self[3], self[4]
  local r = u(rol((s1 * 5) % TWO32, 7)) * 9 % TWO32
  local t = u(lshift(s1, 9))
  s2 = u(bxor(s2, s0))
  s3 = u(bxor(s3, s1))
  s1 = u(bxor(s1, s2))
  s0 = u(bxor(s0, s3))
  s2 = u(bxor(s2, t))
  s3 = u(rol(s3, 11))
  self[1], self[2], self[3], self[4] = s0, s1, s2, s3
  return r
end

-- Unbiased integer in [0, n) by rejection of the short bucket (1 <= n <= 2^32).
function Prng:below(n)
  assert(n >= 1 and n <= TWO32 and n % 1 == 0, "below: bad bound")
  local threshold = TWO32 % n
  while true do
    local r = self:next_u32()
    if r >= threshold then return r % n end
  end
end

return M
