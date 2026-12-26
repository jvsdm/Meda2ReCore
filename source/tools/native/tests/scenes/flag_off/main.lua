return function(mod)
  mod.scenes:replace(2, function(s)
    s:set_flag(4000, false)
    if s:flag(4000) then
      s:say_game(0, 44)
    else
      s:say_game(0, 51)
    end
  end)
end
