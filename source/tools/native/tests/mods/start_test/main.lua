return function(mod)
  mod.scenes:replace(205, function(s)
    s:say("hello")
  end)
end
