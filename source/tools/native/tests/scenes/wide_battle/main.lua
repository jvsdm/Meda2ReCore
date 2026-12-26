return function(mod)
  mod.scenes:replace(2, function(s)
    s:battle(300)
  end)
end
