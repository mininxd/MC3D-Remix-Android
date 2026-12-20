-- Hello World Example Mod for MC3D Remix Android
-- Uses the embedded Lua 5.4 Modding SDK (mc3) to register a real Main Menu button.

local clicks = 0

mc3.log("Loaded " .. mc3.mod.name() .. " v" .. mc3.mod.version() .. " from " .. mc3.mod.dir())

mc3.on("init", function()
    mc3.log("SDK v" .. mc3.version .. " initialized for " .. mc3.mod.folder())
end)

mc3.on("main_menu", function()
    mc3.log("Entered Main Menu")
end)

mc3.menu.add_button("Hello World", function()
    clicks = clicks + 1
    local msg = "Hello from main.lua!\n\n"
        .. "Mod: " .. mc3.mod.name() .. " v" .. mc3.mod.version() .. "\n"
        .. "Author: " .. mc3.mod.author() .. "\n"
        .. "Button pressed: " .. tostring(clicks) .. " time(s)"
    mc3.log("Hello World clicked (" .. tostring(clicks) .. ")")
    mc3.ui.dialog("Hello World", msg)
end)
