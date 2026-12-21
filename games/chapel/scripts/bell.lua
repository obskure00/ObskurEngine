function on_interact(self, actor)
    if world.flag("chapel.free") then
        say("East through the cloister to Rill.", 2)
    elseif world.flag("chapel.mercy") then
        world.set_flag("chapel.free", true)
        audio.play("combat/ring.wav")
        say("A name for every voice. Return east through the cloister.", 3)
    elseif not world.flag("chapel.chosen") then
        say("The Scribe waits in the nave to the west.", 2)
    end
end
