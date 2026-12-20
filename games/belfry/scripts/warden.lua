function on_update(self)
    if stats.current(self, "hp") == 0 then
        local player = find("player")
        if player and stats.current(player, "hp") > 0 then
            world.set_flag("game.credits", true)
        end
    elseif self.Brain.def == "storm" then
        self.Sprite.tint = "#ffb377"
    end
end
