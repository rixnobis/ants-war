-- Run with: luajit tests/run.lua   (from the repo root)
local root = (arg and arg[0] or ""):match("^(.*)/tests/[^/]*$") or "."
package.path = root .. "/engine/?.lua;" .. root .. "/tests/?.lua;" .. package.path
TEST_ROOT = root

local T = { tests = {} }
function T.test(name, fn) T.tests[#T.tests + 1] = { name = name, fn = fn } end
function T.eq(a, b, msg)
  if a ~= b then error(string.format("%s: expected %s, got %s", msg or "values differ", tostring(b), tostring(a)), 2) end
end
function T.ok(c, msg) if not c then error(msg or "assertion failed", 2) end end

for _, f in ipairs { "test_prng", "test_slots", "test_world", "test_match", "test_redux_smoke", "test_hardening", "test_hygiene" } do
  require(f)(T)
end

local failed = 0
for _, t in ipairs(T.tests) do
  local ok, err = pcall(t.fn)
  if ok then
    print("ok   " .. t.name)
  else
    failed = failed + 1
    print("FAIL " .. t.name .. "\n     " .. tostring(err))
  end
end
print(string.format("%d tests, %d failed", #T.tests, failed))
os.exit(failed == 0 and 0 or 1)
