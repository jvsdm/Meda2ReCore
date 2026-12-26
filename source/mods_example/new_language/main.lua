-- Example: a mod that brings its own lines, in more than one language.
--
-- The lines live in lang/<code>/messages.txt, one folder per language
-- (en-US, es, pt-BR, fr, ...). The game shows the language picked in
-- OPTIONS; a line missing there falls back to en-US, then to the first
-- folder the mod has.
--
-- Scene 205 is the first talk with Dr. Aki. This keeps the game's own
-- lines and commands as they were and adds the mod's lines at the end.
return function(mod)
  mod.scenes:replace(205, function(s)
    s:cmd(0x1B)                    -- NPC_Reset_Animation
    if s:counter() == 0 then       -- first time here
      s:say_game(0, 23)            -- the game's lines, as they were
      s:cmd(0x71)                  -- Run_Scene_Command_00
      s:say_game(0, 24)
      s:say_game(0, 25)
      s:say("lesson")              -- the mod's lines
      s:say("french")
      s:cmd(0x17, 0, 200, 1)       -- Set_Event_Variable event 200 = 1
      s:cmd(0x17, 0, 205, 1)       -- Set_Event_Variable event 205 = 1
    else
      s:say_game(0, 26)
    end
    s:cmd(0x1C, 0)                 -- Rotate_Event_NPC north
  end)
end
