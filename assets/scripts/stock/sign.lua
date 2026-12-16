-- The stock sign (prefabs/Sign.json, roadmap M12.3): reading it says Sign.text (a string key
-- written with a leading at sign, or plain text) for a few seconds.
function on_interact(self, actor)
  say(self.Sign.text, 3.0)
end
