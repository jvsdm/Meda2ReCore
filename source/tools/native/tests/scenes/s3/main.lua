-- the game's script 3 (Switch_Event_Counter): the counter decides in Lua
return function(mod)
  mod.scenes:replace(3, function(s)
    if s:counter() == 0 then
      s:say_game(0, 44)
    else
      s:say_game(15, 199)
    end
    s:move_player("south", 1)
  end)
end
