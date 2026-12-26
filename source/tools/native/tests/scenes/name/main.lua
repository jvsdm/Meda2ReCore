return function(mod)
  mod.scenes:replace(2, function(s)
    s:name_entry()
  end)
end
