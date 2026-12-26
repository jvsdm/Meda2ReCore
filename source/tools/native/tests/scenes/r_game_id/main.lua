return function(mod)
  mod.scenes:replace(2, function(s)
    s:say_game(0, 51)
    s:say_game(0, 60000)
  end)
end
