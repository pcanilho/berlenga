extends SceneTree
# RoadRelief3D.background_build: the same road as a build on the spot, made while the frames go on. Headless:
#   godot --headless --path docs/bench/street_water -s road_build.gd
# Builds one street both ways (its procedural relief, then a height map over it), compares meshes, ponding and inlets,
# and checks a setting changed or the road removed while it builds. Prints PASS/FAIL lines and quits with the failures.

var fails := 0


func check(label: String, ok: bool, value = "") -> void:
	print(("PASS " if ok else "FAIL ") + label + " " + str(value))
	if not ok:
		fails += 1


func make_road(background: bool) -> MeshInstance3D:
	var road: MeshInstance3D = ClassDB.instantiate("RoadRelief3D")
	road.length = 120.0
	road.width = 6.8
	road.cell = 0.1
	road.background_build = background
	return road


func settle(road: MeshInstance3D) -> int:
	var frames := 0
	while road.is_building() and frames < 10000:
		await process_frame
		frames += 1
	return frames


func same(a: MeshInstance3D, b: MeshInstance3D) -> bool:
	if a.mesh == null or b.mesh == null or a.mesh.surface_get_arrays(0) != b.mesh.surface_get_arrays(0):
		return false
	for i in range(200):
		var p := Vector3(0.6 * i, 0.0, -3.3 + 0.033 * i)
		if a.get_pond_depth_at(p) != b.get_pond_depth_at(p) or a.get_surface_height_at(p) != b.get_surface_height_at(p) \
				or a.is_inlet_at(p) != b.is_inlet_at(p):
			return false
	return a.get_built_inlets() == b.get_built_inlets()


func _initialize() -> void:
	_run()


func _run() -> void:
	await process_frame
	var now := make_road(false)
	var t0 := Time.get_ticks_usec()
	root.add_child(now)
	var t1 := Time.get_ticks_usec()
	var later := make_road(true)
	var built := [0]
	later.connect("built", func() -> void: built[0] += 1)
	root.add_child(later)
	var t2 := Time.get_ticks_usec()
	check("built on the spot", now.mesh != null and not now.is_building(), "%.1f ms" % ((t1 - t0) / 1000.0))
	check("adding a road that builds in the background", later.is_building(), "%.1f ms" % ((t2 - t1) / 1000.0))
	await settle(later)
	check("same road", same(now, later) and built[0] == 1)

	var img := Image.create(64, 16, false, Image.FORMAT_RF)
	for y in range(16):
		for x in range(64):
			img.set_pixel(x, y, Color(0.02 * sin(x * 0.7) * cos(y * 0.9), 0.0, 0.0))
	for road in [now, later]:
		road.height_map = img
		road.inlets = PackedVector2Array([Vector2(20.0, 1.0), Vector2(80.0, -1.0)])
	var old: Mesh = later.mesh
	await process_frame
	check("the old surface stays while the new one is made", later.mesh == old or not later.is_building())
	await settle(now)
	await settle(later)
	check("same road with a height map", same(now, later) and later.mesh != old)

	# a setting changed while it builds: both changes hold
	later.seed = 7
	await process_frame
	later.traffic = 1.0
	now.seed = 7
	now.traffic = 1.0
	await settle(now)
	await settle(later)
	check("changed while building", same(now, later))

	# removed while it builds, and brought back
	later.seed = 8
	await process_frame
	root.remove_child(later)
	now.seed = 8
	root.add_child(later)
	await settle(now)
	await settle(later)
	check("removed while building and brought back", same(now, later))
	later.seed = 9
	await process_frame
	later.free()
	check("freed while building", true)
	print("road_build: %d failures" % fails)
	quit(1 if fails else 0)
