local co = coroutine.create(function(a) local b = coroutine.yield(a + 1) return b * 2 end)
local _, x = coroutine.resume(co, 1)
local _, y = coroutine.resume(co, 5)
return x .. "," .. y .. "," .. string.format("%d", math.max(3, 7)) .. "," .. table.concat({"a", "b"})
