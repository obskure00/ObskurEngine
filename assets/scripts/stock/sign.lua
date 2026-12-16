-- The stock sign (prefabs/Sign.json, roadmap M12.3): reading it says Sign.text (a string key
-- such as "@sign.welcome", or text) for a few seconds.
function on_interact(self, actor)
  say(self.Sign.text, 3.0)
end
