-- Extra Collectibles (Tokyo) for MC3D Remix Android
-- Places 12 spinning native MC3 3D collectibles (collectibles.mesh) in Tokyo.
-- Reward for collecting 12/12: Bikes permanently gain +1 Nitro!

local CITY_TOKYO = 3
local TOTAL_TARGET = 12
local PICKUP_RADIUS_XZ = 4.2
local PICKUP_MAX_DY = 3.5
local HOVER_HEIGHT = 1.15

-- 12 distinct Tokyo district anchors; ground Y is snapped dynamically via mc3.world.snap_ground().
local TOKYO_SPOTS = {
    { id = 1,  name = "Shibuya Crossing",     x = -185.0, z =  120.0 },
    { id = 2,  name = "Ginza Boulevard",      x =  165.0, z =   95.0 },
    { id = 3,  name = "Tokyo Tower Avenue",   x =  -40.0, z = -190.0 },
    { id = 4,  name = "Shinjuku West Loop",   x = -340.0, z =  290.0 },
    { id = 5,  name = "Odaiba Waterfront",    x =  360.0, z = -310.0 },
    { id = 6,  name = "Roppongi Overpass",    x =  -95.0, z =  -45.0 },
    { id = 7,  name = "Akihabara Electric",   x =  220.0, z =  315.0 },
    { id = 8,  name = "Harajuku Promenade",   x = -310.0, z =  -70.0 },
    { id = 9,  name = "Ueno Expressway",      x =   85.0, z =  430.0 },
    { id = 10, name = "Shinagawa Bay",        x =  110.0, z = -420.0 },
    { id = 11, name = "Asakusa Gate",         x =  430.0, z =  180.0 },
    { id = 12, name = "Imperial Plaza",       x =   15.0, z =  170.0 },
}

local SPIRAL_OFFSETS = {
    { 0, 0 }, { 14, 0 }, { -14, 0 }, { 0, 14 }, { 0, -14 },
    { 24, 24 }, { -24, 24 }, { 24, -24 }, { -24, -24 },
    { 40, 0 }, { -40, 0 }, { 0, 40 }, { 0, -40 },
}

local mesh_id = nil
local collected = {}
local spawned = {}      -- [id] = { inst_id = ..., x = ..., y = ..., z = ... }
local reward_active = false
local announced_tokyo = false

local function count_collected()
    local n = 0
    for i = 1, TOTAL_TARGET do
        if collected[i] then n = n + 1 end
    end
    return n
end

local function load_progress()
    collected = {}
    local raw = mc3.mod.load_data()
    if type(raw) == "string" and #raw > 0 then
        for num in string.gmatch(raw, "%d+") do
            local idx = tonumber(num)
            if idx and idx >= 1 and idx <= TOTAL_TARGET then
                collected[idx] = true
            end
        end
    end
end

local function save_progress()
    local parts = {}
    for i = 1, TOTAL_TARGET do
        if collected[i] then
            parts[#parts + 1] = tostring(i)
        end
    end
    mc3.mod.save_data(table.concat(parts, ","))
end

local function sync_reward(notify_unlock)
    local cnt = count_collected()
    if cnt >= TOTAL_TARGET then
        if not reward_active then
            reward_active = true
            mc3.car.set_bike_nos_bonus(1)
            if mc3.car.is_bike() then
                mc3.car.refill_nos()
            end
            mc3.log("All 12 Tokyo collectibles found! Reward enabled: Bike has +1 Nitro.")
            if notify_unlock then
                mc3.ui.dialog(
                    "Extra Collectibles (12/12)",
                    "You collected all 12 collectibles in Tokyo!\n\nReward Unlocked:\nBike has +1 Nitro!"
                )
            end
        end
    else
        if reward_active then
            reward_active = false
            mc3.car.set_bike_nos_bonus(0)
        end
    end
end

local function try_snap_spot(base_x, base_z)
    for _, off in ipairs(SPIRAL_OFFSETS) do
        local tx = base_x + off[1]
        local tz = base_z + off[2]
        local gy = mc3.world.snap_ground(tx, tz, 24.0, -20.0)
        if gy ~= nil then
            return tx, gy + HOVER_HEIGHT, tz
        end
    end
    return nil
end

local function ensure_mesh_loaded()
    if mesh_id ~= nil then return true end
    mesh_id = mc3.world.load_mesh("collectibles.mesh")
    if mesh_id == nil then
        mesh_id = mc3.world.load_mesh("collectibles.obj")
    end
    if mesh_id == nil then
        mc3.warn("Could not load collectibles.mesh")
        return false
    end
    return true
end

local function clear_spawned()
    for id, entry in pairs(spawned) do
        if entry.inst_id then
            mc3.world.remove_mesh(entry.inst_id)
        end
        spawned[id] = nil
    end
end

local function ensure_tokyo_collectibles()
    if not ensure_mesh_loaded() then return end

    local flares = nil
    for _, spot in ipairs(TOKYO_SPOTS) do
        local id = spot.id
        if not collected[id] and spawned[id] == nil then
            local sx, sy, sz = try_snap_spot(spot.x, spot.z)
            if sx == nil then
                if flares == nil then
                    flares = mc3.world.get_flare_positions()
                end
                if flares and #flares > 0 then
                    local f = flares[((id - 1) % #flares) + 1]
                    local fx = f.x + (((id % 3) - 1) * 8.0)
                    local fz = f.z + ((((id + 1) % 3) - 1) * 8.0)
                    local gy = mc3.world.snap_ground(fx, fz, f.y + 8.0, f.y - 12.0)
                    sx = fx
                    sy = (gy ~= nil and gy or f.y) + HOVER_HEIGHT
                    sz = fz
                else
                    sx = spot.x
                    sy = 2.0 + HOVER_HEIGHT
                    sz = spot.z
                end
            end

            local inst = mc3.world.spawn_mesh(mesh_id, sx, sy, sz, 1.15, 2.0, 0.14, CITY_TOKYO)
            if inst ~= nil then
                spawned[id] = { inst_id = inst, x = sx, y = sy, z = sz, name = spot.name }
            end
        end
    end
end

mc3.on("init", function()
    load_progress()
    sync_reward(false)
    mc3.log("Initialized Extra Collectibles (" .. tostring(count_collected()) .. "/" .. tostring(TOTAL_TARGET) .. " in Tokyo)")
end)

mc3.on("tick", function()
    if not mc3.world.in_gameplay() then
        return
    end

    local cid = mc3.world.city_id()
    if cid ~= CITY_TOKYO then
        announced_tokyo = false
        if next(spawned) ~= nil then
            clear_spawned()
        end
        return
    end

    if reward_active then
        mc3.car.set_bike_nos_bonus(1)
    end

    local cnt = count_collected()
    if not announced_tokyo then
        announced_tokyo = true
        if cnt < TOTAL_TARGET then
            mc3.ui.toast("Tokyo Collectibles: " .. tostring(cnt) .. "/" .. tostring(TOTAL_TARGET) .. " found")
        else
            mc3.ui.toast("Tokyo Collectibles 12/12: Bike +1 Nitro active!")
        end
    end

    if cnt >= TOTAL_TARGET then
        return
    end

    ensure_tokyo_collectibles()

    local pos = mc3.car.get_player_pos()
    if not pos then return end

    for id, entry in pairs(spawned) do
        local dx = pos.x - entry.x
        local dz = pos.z - entry.z
        local dy = math.abs(pos.y - (entry.y - HOVER_HEIGHT))
        if (dx * dx + dz * dz) <= (PICKUP_RADIUS_XZ * PICKUP_RADIUS_XZ) and dy <= PICKUP_MAX_DY then
            collected[id] = true
            mc3.world.remove_mesh(entry.inst_id)
            spawned[id] = nil
            save_progress()

            local now_cnt = count_collected()
            mc3.log("Collected #" .. tostring(id) .. " (" .. entry.name .. ") -> " .. tostring(now_cnt) .. "/" .. tostring(TOTAL_TARGET))
            if now_cnt < TOTAL_TARGET then
                mc3.ui.toast("Collectible " .. tostring(now_cnt) .. "/12: " .. entry.name)
            else
                sync_reward(true)
            end
        end
    end
end)

mc3.menu.add_button("Extra Collectibles", function()
    local cnt = count_collected()
    local status = reward_active and "UNLOCKED (Bike has +1 Nitro)" or ("In Progress (" .. tostring(TOTAL_TARGET - cnt) .. " left in Tokyo)")
    local lines = {
        "Tokyo Collectibles: " .. tostring(cnt) .. " / " .. tostring(TOTAL_TARGET),
        "Reward: " .. status,
        "",
        "Tokyo Districts:",
    }
    for _, spot in ipairs(TOKYO_SPOTS) do
        local mark = collected[spot.id] and "[Collected] " or "[Missing] "
        lines[#lines + 1] = string.format("%s#%d %s", mark, spot.id, spot.name)
    end
    mc3.ui.dialog("Extra Collectibles", table.concat(lines, "\n"))
end)
