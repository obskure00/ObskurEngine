-- The player's script (prefabs/Player.json). on_spawn runs when the player appears.
function on_spawn(self)
  local x, y = self:position()
  print(string.format("game: player ready at %.0f %.0f", x, y))
end
