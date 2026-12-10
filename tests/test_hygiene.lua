-- Determinism hygiene: nothing in engine/ may read a clock or a host random source.
return function(T)
  T.test("hygiene: no clock, date or host randomness in engine/", function()
    local p = io.popen("ls " .. TEST_ROOT .. "/engine/*.lua")
    for path in p:lines() do
      local f = io.open(path)
      local s = f:read("*a")
      f:close()
      for _, bad in ipairs { "os.time", "os.clock", "os.date", "math.random", "math.randomseed", "os.getenv" } do
        T.ok(not s:find(bad, 1, true), path .. " uses " .. bad)
      end
    end
    p:close()
  end)

  T.test("hygiene: pairs() appears only where order cannot matter", function()
    local allowed = { ["match.lua"] = 2, ["world.lua"] = 1, ["rules.lua"] = 0 }
    local p = io.popen("ls " .. TEST_ROOT .. "/engine/*.lua")
    for path in p:lines() do
      local f = io.open(path)
      local s = f:read("*a")
      f:close()
      local n = 0
      for line in s:gmatch("[^\n]*") do
        if line:find("[^i]pairs%(") and not line:find("ipairs", 1, true) then n = n + 1 end
      end
      local name = path:match("[^/]*$")
      T.ok(n <= (allowed[name] or 0), path .. " has " .. n .. " pairs() uses")
    end
    p:close()
  end)
end
