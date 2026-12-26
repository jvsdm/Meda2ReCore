return function(mod)
  mod.scenes:replace(2, function(s)
    s:warp(24, 5, 4, "south")
  end)
end
