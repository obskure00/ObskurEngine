-- Expand only the symmetrical horse. The equipped rider has eight unique views.
local source = Image { fromFile = "rider.png" }
assert(source and source.width == 210 and source.height == 296, "Unexpected mare grid")
local grid = Image(336, 296, ColorMode.RGB)
grid:drawImage(source)
for west, east in ipairs({0, 1, 4}) do
    for y = 0, 295 do
        for x = 0, 41 do
            grid:drawPixel((west + 4) * 42 + x, y, source:getPixel(east * 42 + 41 - x, y))
        end
    end
end
grid:saveAs("mare.png")
