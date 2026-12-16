-- The beacon reads the native module's Spin component through meta.
function on_spawn(self) print("native: beacon spin speed " .. self.Spin.speed) end
function on_update(self)
  if scene.step() == 30 then print(string.format("native: beacon angle %.1f", self.Spin.angle)) end
end
