return function(mod)
  mod.scenes:replace(2, function(s)
    s:say_game(0, 150)
    if s:ask() then s:say_game(0, 44) else s:say_game(0, 51) end
  end)
end
