-- Where the ants' 2 MB RAM images live, and how the running ant's image gets under the emulator.
--
-- "map" (Linux): every image is a range of one memfd, and swapping an ant in maps its range over the
-- emulator's RAM. A swap is one system call plus the page faults of what the ant touches, and an image
-- only occupies the pages its ant has written.
-- "copy" (everywhere else): the image is copied in before a turn and back out after it, 2 MB each way.
-- Both give the same match, byte for byte.
local ffi = require("ffi")
local R = require("rules")

local M = {}
local SIZE = R.ram_size

-- Copy ----------------------------------------------------------------------------------------

local Copy = {}
Copy.__index = Copy

function Copy:alloc() return { ram = ffi.new("uint8_t[?]", SIZE) } end
function Copy:clear(img) ffi.fill(img.ram, SIZE) end
function Copy:free() end
function Copy:swap_in(img) ffi.copy(self.mem, img.ram, SIZE) end
function Copy:swap_out(img) ffi.copy(img.ram, self.mem, SIZE) end
function Copy:close() end

-- Map -----------------------------------------------------------------------------------------

local Map = {}
Map.__index = Map

local PROT_RW, MAP_SHARED, MAP_PRIVATE_ANON, MAP_FIXED = 3, 1, 0x22, 0x10
local PUNCH_HOLE_KEEP_SIZE = 3
local PAGE = 4096

local function new_map(mem)
  if ffi.os ~= "Linux" then return nil, "not Linux" end
  if tonumber(ffi.cast("uintptr_t", mem) % PAGE) ~= 0 then return nil, "RAM is not page-aligned" end
  local ok, err = pcall(ffi.cdef, [[
    void* mmap(void* addr, size_t length, int prot, int flags, int fd, int64_t offset);
    int munmap(void* addr, size_t length);
    int memfd_create(const char* name, unsigned int flags);
    int ftruncate(int fd, int64_t length);
    int fallocate(int fd, int mode, int64_t offset, int64_t len);
    int close(int fd);
  ]])
  if not ok then return nil, err end
  local okf, fd = pcall(function() return ffi.C.memfd_create("ants", 0) end)
  if not okf or fd < 0 then return nil, "no memfd_create" end
  return setmetatable({ mem = mem, fd = fd, slots = 0, spare = {} }, Map)
end

local function mapped(p) return ffi.cast("intptr_t", p) ~= -1 end

function Map:alloc()
  local slot = table.remove(self.spare)
  if not slot then
    slot = self.slots
    self.slots = slot + 1
    if ffi.C.ftruncate(self.fd, self.slots * SIZE) ~= 0 then error("ant memory: ftruncate failed", 0) end
  end
  local p = ffi.C.mmap(nil, SIZE, PROT_RW, MAP_SHARED, self.fd, slot * SIZE)
  if not mapped(p) then error("ant memory: mmap failed", 0) end
  return { slot = slot, ram = ffi.cast("uint8_t*", p) }
end

-- Punching the range out gives the pages back; they read as zero until written again.
function Map:clear(img)
  if ffi.C.fallocate(self.fd, PUNCH_HOLE_KEEP_SIZE, img.slot * SIZE, SIZE) ~= 0 then ffi.fill(img.ram, SIZE) end
end

function Map:free(img)
  self:clear(img)
  ffi.C.munmap(img.ram, SIZE)
  img.ram = nil
  self.spare[#self.spare + 1] = img.slot
end

function Map:swap_in(img)
  local p = ffi.C.mmap(self.mem, SIZE, PROT_RW, MAP_SHARED + MAP_FIXED, self.fd, img.slot * SIZE)
  if not mapped(p) then error("ant memory: mapping an ant over RAM failed", 0) end
end

function Map:swap_out() end   -- the ant ran in its own image

-- Give the emulator plain memory again.
function Map:close()
  ffi.C.mmap(self.mem, SIZE, PROT_RW, MAP_PRIVATE_ANON + MAP_FIXED, -1, 0)
  ffi.C.close(self.fd)
end

-- mode: "map", "copy", or nil for the best one available.
function M.new(mem, mode)
  if mode ~= "copy" then
    local m, why = new_map(mem)
    if m then return m, "map" end
    if mode == "map" then error("ant memory: map mode is not available: " .. tostring(why), 0) end
  end
  return setmetatable({ mem = mem }, Copy), "copy"
end

return M
