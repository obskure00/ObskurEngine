-- The beacon pulses its light.
t = 0
function on_spawn(self) print("minimal: beacon lit") end
function on_update(self, dt)
  t = t + dt
  self.Light.intensity = 1.0 + 0.4 * math.sin(t * 3)
end
