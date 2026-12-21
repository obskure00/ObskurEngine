-- The cloister is the last leg of the return. Passing through early is safe.
function on_update(self)
    if world.flag("chapel.free") and not world.flag("chapel.returned") then
        world.set_flag("chapel.returned", true)
        audio.play("combat/ring.wav")
    end
end
