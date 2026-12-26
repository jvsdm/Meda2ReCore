return function(mod)
  mod.scenes:replace(2, function(s)
    s:say_game(0, 44)
  end)
end
