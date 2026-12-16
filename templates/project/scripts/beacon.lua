-- The beacon pulses its light (prefabs/Beacon.json; the map's "beacon" object has its class).
t = 0
function on_update(self, dt)
  t = t + dt
  self.Light.intensity = 1.0 + 0.4 * math.sin(t * 3)
end
