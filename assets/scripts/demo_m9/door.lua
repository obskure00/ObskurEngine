-- The chapel door of demo_m9 (roadmap M10.6). The doorway glows when the hero steps into it and
-- the door greets them. Edit this file while the demo runs (a development build): saving it
-- reloads the script in place, so a new greeting or colour shows the next time the hero walks in.

greeting = "The chapel door creaks open."
glow = 1.6 -- the doorway light's intensity while someone stands in it
visits = visits or 0 -- kept across reloads

function on_spawn(self)
  self.Light.intensity = 0.2
end

function on_trigger_enter(self, other)
  if other:name() ~= "hero" then return end
  visits = visits + 1
  self.Light.intensity = glow
  say(greeting, 1.5)
end

function on_trigger_exit(self, other)
  if other:name() ~= "hero" then return end
  self.Light.intensity = 0.2
end
