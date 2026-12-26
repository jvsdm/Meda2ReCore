return function(mod)
  mod.scenes:replace(205, function(s)
    s:say("three")
    s:say_game(0, 25)
  end)
end
