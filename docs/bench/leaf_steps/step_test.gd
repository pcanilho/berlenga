extends SceneTree
# Falling leaves (LeafFall3D) in a gale over hills and a lake: the same leaves whichever build steps them.
#
# godot --headless --fixed-fps 60 --path docs/bench/leaf_steps --script res://step_test.gd -- [--steps=600] [--leaves=12000]
# Prints LEAVES_RESULT PASS or FAIL, and LEAF_STEPS with the time a step takes and a checksum of every leaf (place, speed,
# way up) and of the buffers drawn: compare it between two builds. Fails when no leaf floats or none flies, since then half the step went
# untested, when single leaves no longer fall as the plate model did (_plates_fall), and when leaves stepped once over
# several physics steps land beside the ground (_lands).

class Lake extends Node3D:
	func get_water_level() -> float:
		return 0.0


func _initialize() -> void:
	_run()


func _run() -> void:
	var steps := 600
	var most := 12000
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--steps="): steps = int(a.substr(8))
		elif a.begins_with("--leaves="): most = int(a.substr(9))
	const SIZE := 256
	var heights := PackedFloat32Array()
	for z in SIZE + 1:
		for x in SIZE + 1:
			heights.push_back(3.0 * sin(x * 0.07) * cos(z * 0.05) + 0.5)
	var shape := HeightMapShape3D.new()
	shape.map_width = SIZE + 1
	shape.map_depth = SIZE + 1
	shape.map_data = heights
	var body := StaticBody3D.new()
	var collider := CollisionShape3D.new()
	collider.shape = shape
	body.add_child(collider)
	root.add_child(body)
	var lake := Lake.new()
	lake.name = "Lake"
	root.add_child(lake)
	var map := TerrainDataMap3D.new()
	map.name = "Map"
	map.size = SIZE
	map.resolution = 128
	map.bake_on_ready = false
	map.water_sources = [NodePath("../Lake")]
	root.add_child(map)
	var weather := WeatherMap3D.new()
	weather.extent = 1024.0
	weather.resolution = 64
	weather.transition_time = 0.0
	weather.wind_direction = Vector2(1, 0)
	weather.wind_speed = 7.0
	weather.terrain_source = NodePath("../Map")
	root.add_child(weather)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 6, 0)
	root.add_child(cam)
	cam.make_current()
	for i in 4:
		await physics_frame
	map.bake()
	while not map.is_baked():
		await physics_frame
	for i in 120: # the wind and its ground settle
		await physics_frame
	var fall := LeafFall3D.new()
	fall.auto_crowns = false
	fall.field_litter = 0.0
	fall.max_leaves = most
	fall.shed_rate = 400.0
	root.add_child(fall)
	fall.add_plant_kinds(PlantGenerator.PRESET_BAMBOO, {}, 6)
	for i in 24:
		fall.add_crown(Vector3(sin(i * 2.4) * (8.0 + i), 5.0, cos(i * 2.4) * (8.0 + i)), Vector3(3, 2, 3), i % 6, 60000.0)
	var hash_all := 0
	var times := PackedFloat64Array()
	var floating := 0
	var flying := 0
	for i in steps:
		await physics_frame
		times.push_back(fall.get_step_time())
		if i % 60 == 59:
			hash_all = hash([hash_all, hash(fall.get_leaf_states()), hash(fall.get_leaf_velocities()), hash(fall.get_leaf_normals())])
			await process_frame
			for mi in fall.get_children(true):
				if mi is MultiMeshInstance3D and mi.multimesh:
					hash_all = hash([hash_all, hash(mi.multimesh.buffer), mi.multimesh.visible_instance_count])
			floating = maxi(floating, fall.get_floating_count())
			for v in fall.get_leaf_velocities():
				flying += 1 if v.length_squared() > 1.0 else 0
	var late := times.slice(times.size() / 2)
	late.sort()
	print("LEAF_STEPS steps=%d leaves=%d floating=%d flying=%d step_ms=%.3f checksum=%08x" % [steps, fall.get_leaf_count(), floating, flying, late[late.size() / 2], hash_all])
	if floating == 0 or flying == 0:
		printerr("LEAF_STEPS: no leaf %s" % ("floats" if floating == 0 else "flies"))
	var fell := _plates_fall()
	var landed: bool = await _lands(fall, weather)
	var good := floating > 0 and flying > 0 and fell and landed
	print("LEAVES_RESULT %s" % ("PASS" if good else "FAIL"))
	quit(0 if good else 1)


# Sixty leaves of all sizes and weights let go at all tilts: how fast they fall, how far they lean and how far they
# glide, on average, against what the plate model gave when it was checked (one leaf at a time, before the lanes).
func _plates_fall() -> bool:
	const FALL := 0.7797 # m/s
	const LEAN := 15.771 # degrees
	const GLIDE := 23.626 # m in 8 s
	var fall := 0.0
	var lean := 0.0
	var glide := 0.0
	for k in 60:
		var l := 0.02 + 0.06 * fmod(k * 0.618, 1.0)
		var mass := l * l * 0.6 * (0.05 + 0.1 * fmod(k * 0.377, 1.0))
		var way := LeafFall3D.simulate_plate(l, l * l * 0.6, mass, 1.0, Vector3(fmod(k * 0.271, 1.0) * 6.0, 0, 0), 1.0 + fmod(k * 0.13, 1.0) * 80.0, 8.0)
		var last := way[way.size() - 1]
		fall += (way[40].y - last.y) / (0.025 * (way.size() - 41)) / 60.0
		glide += Vector2(last.x, last.z).length() / 60.0
		for at in way:
			lean += at.w / way.size() / 60.0
	print("LEAF_PLATES fall=%.4f lean=%.3f glide=%.3f" % [fall, lean, glide])
	return absf(fall - FALL) < 0.01 * FALL and absf(lean - LEAN) < 0.02 * LEAN and absf(glide - GLIDE) < 0.01 * GLIDE


# The leaves are stepped once a frame over all its physics steps. With three of them (20 frames a second) a leaf in this
# wind goes a third of a metre in a frame: it must come to rest on the ground there, not at the height where it was.
func _lands(fall: LeafFall3D, weather: WeatherMap3D) -> bool:
	Engine.max_fps = 20
	var frames := Engine.get_process_frames()
	var steps := Engine.get_physics_frames()
	var lying := 0
	var astray := 0
	var worst := 0.0
	for i in 80:
		await process_frame
		for l in fall.get_leaf_states():
			if l.w > 0.5 and l.y > 0.05: # at rest, and not on the lake
				var off := absf(l.y - 0.005 - weather.get_terrain_ground_at(Vector3(l.x, l.y, l.z)))
				lying += 1
				astray += 1 if off > 0.01 else 0
				worst = maxf(worst, off)
	Engine.max_fps = 0
	var a_frame := float(Engine.get_physics_frames() - steps) / (Engine.get_process_frames() - frames)
	print("LEAF_LANDS steps_a_frame=%.1f lying=%d astray=%d worst=%.3f m" % [a_frame, lying, astray, worst])
	return a_frame > 2.0 and lying > 100 and astray < lying / 10
