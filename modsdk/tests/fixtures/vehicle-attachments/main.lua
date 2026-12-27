local ok, reason, vehicle_id = mc3.car.register_vehicle({
    id = "sdk-attachment-fixture",
    name = "SDK Attachment Fixture",
    class = "SportBike",
    obj = "models/vehicle.obj",
    units = 1,
    axes = "x y z",
    rider = {groups = "rider", x = 0, y = 0.8, z = 0,
             animation = {lean = 0.28, turn = 0.12, tuck = 0.10, brake = 0.15}},
    details = {
        {id = "exhaust", groups = "exhaust", state = "always", x = 0, y = 0.1, z = 0.8},
        {id = "headlamp", groups = "headlamp lamp", state = "headlights", emission = 1.5},
        {id = "brake", groups = "brake_lamp", state = "brake_lights", emission = 1},
        {id = "marker", groups = "marker", state = "manual"},
    },
})

assert(ok, reason)
assert(mc3.car.set_exhaust_position("sdk-attachment-fixture", 0, 0.2, 1.1))
assert(mc3.car.set_detail("sdk-attachment-fixture", "marker", true))
mc3.log("registered attachment fixture", vehicle_id)
