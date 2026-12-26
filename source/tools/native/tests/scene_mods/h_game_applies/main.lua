return function(mod)
  mod.scenes:replace(3, function(s)
    s:say_game(0, 51)
  end)
end
