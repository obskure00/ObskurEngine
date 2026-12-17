function on_update(self)
    local boss = self.Enemy.def == "guardian"
    if stats.current(self, "hp") == 0 then
        -- Wait for combat to process death before retiring the sprite.
        if not self.Hurtbox.enabled then
            if not boss then world.add("crypt.slimes", 1) end
            self:destroy()
        end
        return
    end
    if not boss then return end
    if self.Brain.def == "rage" then self.Sprite.tint = "#ffcc66" end
    if self.Brain.def ~= "sealed" then return end
    if not world.flag("crypt.lever") or (world.get("crypt.slimes") or 0) < 2 then return end
    local hero = find("player")
    if not hero then return end
    local x,y = self:position()
    local a,b = hero:position()
    if (x-a)^2 + (y-b)^2 > 22^2 then return end
    if not world.flag("guardian.awake") then
        local played = cutscene.play(function()
            cutscene.camera_follow(self)
            cutscene.say(self, "The bell tolls twice.", 1)
            cutscene.camera_follow(hero)
        end)
        if not played then return end
        world.set_flag("guardian.awake", true)
    end
    self.Brain.def = "watch"
    self.Hurtbox.enabled = true
end
