-- The player's script: says where it starts.
function on_spawn(self)
  local x, y = self:position()
  print(string.format("native: player ready at %.0f %.0f", x, y))
end
