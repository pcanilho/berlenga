extends "res://phone_scene.gd"
# A pool on a phone: waves, caustics on its floor and floating wood. The wood must float half under, the waves must
# move the water, and the caustics must light the floor.

const LEVEL := 0.9
const STILL := 0.03 # metres the wood may stand off its waterline


func _ready() -> void:
	if not stage("phone_water"):
		return
	cam.look_at_from_position(Vector3(0, 3.4, 4.6), Vector3(0, 0.3, 0))
	cam.fov = 55
	for w in [[Vector3(6.4, 1.2, 0.2), Vector3(0, 0.6, -2.1)], [Vector3(0.2, 1.2, 4.2), Vector3(3.1, 0.6, 0)], [Vector3(0.2, 1.2, 4.2), Vector3(-3.1, 0.6, 0)]]:
		add_child(solid(w[0], Color(0.55, 0.55, 0.5), w[1]))
	add_child(solid(Vector3(6, 0.02, 4), Color(0.75, 0.72, 0.65), Vector3(0, 0.01, 0)))

	var water := make("PhysXWaterSurface3D") as Node3D
	water.set("domain_size", Vector2(6, 4))
	water.set("grid_resolution", 48)
	water.set("depth", LEVEL)
	water.set("ocean_domain_size", Vector2(6, 6))
	water.set("wind_speed", 0.0)
	water.set("wave_amplitude", 0.0)
	water.set("caustics_enabled", true)
	water.position.y = LEVEL
	add_child(water)

	var wood := RigidBody3D.new()
	var cs := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(0.8, 0.3, 0.5)
	cs.shape = box
	cs.set_meta("buoyancy_density", 500.0)
	wood.add_child(cs)
	wood.add_child(solid(box.size, Color(0.5, 0.3, 0.15)))
	var by := make("PhysXBuoyancy3D") as Node3D
	by.set("volume_mode", 1)
	by.set("mass_from_densities", true)
	wood.add_child(by)
	wood.position = Vector3(-1, LEVEL + 0.4, 0)
	add_child(wood)
	by.set("water_surface_path", by.get_path_to(water))

	await run("float", 90)
	var calm := await shot("floating")
	number("wood_off_waterline_m", wood.position.y - LEVEL)
	check(absf(wood.position.y - LEVEL) < STILL, "wood of half the water's density floats half under (%.3f m off)" % (wood.position.y - LEVEL))

	for i in 3:
		water.call("submit_impulse", Vector3(1.2, LEVEL, -0.6 + i * 0.6), 0.35, 1.0)
	await run("ripple", 12)
	var wavy := await shot("ripples")
	var share := changed(calm, wavy)
	number("ripple_pixels_share", share)
	check(share > 0.01, "ripples move the water (%.2f%% of the picture)" % (share * 100.0))

	water.visible = false
	for k in 2:
		await RenderingServer.frame_post_draw
	share = changed(wavy, await shot("without_water"))
	number("water_pixels_share", share)
	check(share > 0.1, "the water is drawn (%.1f%% of the picture)" % (share * 100.0))
	finish()
