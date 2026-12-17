local elapsed = 0
function on_update(self, dt)
    local id = self:name()
    local boss = id == "guardian"
    local key = "crypt." .. id
    if world.flag(key) then self:destroy(); return end
    local hero = find("player")
    if not hero then return end
    local x,y = self:position()
    local a,b = hero:position()
    if (x-a)^2 + (y-b)^2 > 22^2 then return end
    if boss and not (world.flag("crypt.lever") and world.flag("crypt.green") and world.flag("crypt.blue")) then return end
    if boss and not world.flag("guardian.awake") then
        world.set_flag("guardian.awake",true)
        cutscene.play(function()
            cutscene.camera_follow(self)
            cutscene.say(self,"The bell tolls twice.",1)
            cutscene.camera_follow(hero)
        end)
    end
    local hits = world.get(key .. ".hits") or 0
    elapsed = elapsed + dt
    if elapsed > (hits >= 2 and 0.45 or 1) then
        elapsed = 0
        if not world.flag("debug.god") then stats.damage(hero,"hp",5) end
    end
    if not input.pressed("attack") then return end
    hits = world.add(key .. ".hits",1)
    if boss and hits == 2 then self.Sprite.tint = "#ffcc66" end
    if hits >= (boss and 4 or 2) then
        world.set_flag(key,true)
        self:remove_for_good()
    end
end
