-- The stock lever (prefabs/Lever.json, roadmap M12.3). Pulling it flips Lever.on, mirrors the
-- sprite, sets the world flag Lever.flag (when it names one) and emits the event "lever" with
-- the lever's name. A lever with a flag starts in the flag's state, so it survives map reloads.
local function show(self)
  self.Sprite.flip = self.Lever.on and 1 or 0
end

function on_spawn(self)
  if world and self.Lever.flag ~= "" then
    self.Lever.on = world.flag(self.Lever.flag)
  end
  show(self)
end

function on_interact(self, actor)
  self.Lever.on = not self.Lever.on
  if world and self.Lever.flag ~= "" then
    world.set_flag(self.Lever.flag, self.Lever.on)
  end
  show(self)
  events.emit("lever", self:name() or "")
end
