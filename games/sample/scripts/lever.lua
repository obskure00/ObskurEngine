function on_interact(self, actor)
    if not inventory.has(actor, "key") then say("The chest holds the key.", 1); return end
    world.set_flag("crypt.lever", true)
    self.Sprite.tint = "#ffe477"
    say("The seal is broken.", 1)
end
