// Tiled 1.12. Display each exit and check the matching Spawn in its destination.
const validateWarps = tiled.registerAction("ObskurWarps", function () {
    const map = tiled.activeAsset;
    if (!map || !map.isTileMap) return;
    function objects(m, type) {
        const result = [];
        for (let i = 0; i < m.layerCount; ++i) {
            const layer = m.layerAt(i);
            if (layer.isObjectLayer)
                for (const o of layer.objects) if (o.className === type) result.push(o);
        }
        return result;
    }
    for (const warp of objects(map, "Warp")) {
        const path = FileInfo.joinPaths(FileInfo.path(map.fileName), warp.property("targetMap") || "");
        const spawn = warp.property("targetSpawn");
        const label = warp.name + " → " + path + " / " + spawn;
        try {
            const target = tiled.mapFormat("json").read(path);
            const valid = target && objects(target, "Spawn").some(o => !spawn || o.name === spawn);
            if (valid) tiled.log(label);
            else tiled.error("Missing map or spawn: " + label);
        } catch (e) { tiled.error(label + " " + e); }
    }
});
validateWarps.text = "Obskur: Check warp targets";
tiled.extendMenu("Map", [{action: "ObskurWarps"}]);
