function on_update(self)
    if world.flag("chapel.done") then world.set_flag("game.credits", true) end
end
