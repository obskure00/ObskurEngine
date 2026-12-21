function on_update(self)
    if world.flag("chapel.mercy") and world.flag("chapel.free") then
        -- Preserve the living Warden on the peaceful route, including revisits.
        local x, y, z = self:position()
        if x ~= 154 or y ~= 118 then self:teleport(154, 118, z) end
        self.Sprite.tint = "#99ffed"
        return
    end
    if not world.flag("chapel.challenge") then return end
    if stats.current(self, "hp") == 0 then
        if not self.Hurtbox.enabled then
            world.set_flag("chapel.free", true)
            self:destroy()
        end
        return
    end
    if self.Brain.def == "sealed" then
        self.Brain.def = "watch"
        self.Hurtbox.enabled = true
    elseif self.Brain.def == "storm" then
        self.Sprite.tint = "#ffb377"
    end
end
