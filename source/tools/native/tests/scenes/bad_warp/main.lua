return function(mod)
  mod.scenes:replace(2, function(s)
    s:say_game(0, 51)
    s:warp(70000, 0, 0, "south")
  end)
end
