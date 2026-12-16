-- The stock door (prefabs/Door.json, roadmap M12.3). Using it takes the actor to Door.spawn:
-- in another map when Door.map is set, otherwise in this one without reloading it.
function on_interact(self, actor)
  local map, spawn = self.Door.map, self.Door.spawn
  if map ~= "" then
    scene.change(map, spawn)
    return
  end
  local x, y, z = scene.spawn_point(spawn)
  if x == nil then
    print("door: no spawn point " .. spawn)
    return
  end
  actor:teleport(x, y, z)
end
