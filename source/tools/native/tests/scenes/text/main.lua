return function(mod)
  mod.scenes:replace(2, function(s)
    s:say("hello")
  end)
end
