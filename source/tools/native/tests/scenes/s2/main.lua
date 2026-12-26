-- the game's script 2, rewritten as a scene
return function(mod)
  mod.scenes:replace(2, function(s)
    s:say_game(0, 51)
    s:move_player("south", 1)
  end)
end
