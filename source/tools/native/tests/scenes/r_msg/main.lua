return function(mod)
  mod.scenes:replace(2, function(s)
    s:say_game(0, 51)
    s:cmd(0x01, 0xF5, 0, 0)
  end)
end
