-- The start script (game.json "startScript"): runs once the start map is up. A cutscene, the
-- opening line, setting the first flags. The line's text is the key intro.hello of
-- strings/game.csv, in the player's language.
say("@intro.hello", 1.0)
world.set_flag("intro.seen", true)
print("game: intro done")
