function on_update(self)
    if input.pressed("dodge") and inventory.has(self, "potion") then
        inventory.remove(self, "potion")
        stats.heal(self, "hp", 20)
    end
    if stats.current(self, "hp") == 0 then world.set_flag("game.over", true) end
    if world.flag("crypt.done") then world.set_flag("game.credits", true) end
end
