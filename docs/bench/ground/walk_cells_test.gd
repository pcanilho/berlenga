# The ground patch under a walking player (GroundSurface3D): a tile walked works out only the soil the patch comes onto
# (_shift_cells), and its heights and ripples are worked out ahead (_look_ahead). All must be what working them out whole
# at the same place gives.
# godot --headless --path docs/bench/ground --script walk_cells_test.gd [-- --map]
# --map: the heights come from a TerrainDataMap3D, which a worker may read ahead (a script's are read on the main thread).
extends SceneTree

const N := 129 # lattice points a side compared, at the default 0.25 m spacing

var fails := 0
var ground: GroundSurface3D
var walker: Node3D
var height: Node3D
var map: TerrainDataMap3D # --map: baked from height


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


# Every cell's soil and mud over the patch.
func soil() -> Array:
	var r := ground.get_deform_rect()
	var out := []
	for z in N:
		for x in N:
			var p := Vector3(r.position.x + x * 0.25, 0.0, r.position.y + z * 0.25)
			out.append([ground.get_material_at(p), ground.get_mud_depth_at(p)])
	return out


# What the walk left against every cell worked out again (setting the ground type does that).
func compare(what: String) -> void:
	var walked := soil()
	ground.ground_type = ground.ground_type
	var whole := soil()
	var other := 0
	for i in walked.size():
		other += 0 if walked[i] == whole[i] else 1
	check(other == 0, "%s: %d of %d cells differ" % [what, other, walked.size()])


func source_height(p: Vector3) -> float:
	return map.get_height_at(p) if map else height.get_height(p)


# Heights against the source's own, over the patch.
func compare_heights(what: String) -> void:
	var r := ground.get_deform_rect()
	var other := 0
	for z in N:
		for x in N:
			var p := Vector3(r.position.x + x * 0.25, 0.0, r.position.y + z * 0.25)
			other += 0 if absf(ground.get_ground_height_at(p) - source_height(p)) < 1e-4 else 1
	check(other == 0, "%s: %d of %d heights differ from the source's" % [what, other, N * N])


# The ripple window's heights round the walker.
func ripple_heights() -> PackedFloat32Array:
	var c := ground.get_deform_rect().get_center()
	var out := PackedFloat32Array()
	for z in range(-90, 90):
		for x in range(-90, 90):
			out.append(ground.get_ripple_at(Vector3(c.x + x * 0.02, 0.0, c.y + z * 0.02)))
	return out


# Physics steps until the patch has followed; the longest one's time.
func step(to: Vector3) -> float:
	walker.position = to
	var longest := 0.0
	for i in 3:
		await physics_frame
		await process_frame
		longest = maxf(longest, ground.get_step_time_msec())
	return longest


func _initialize() -> void:
	var world := Node3D.new()
	get_root().add_child(world)
	await process_frame
	height = load("res://height.gd").new()
	height.name = "Height"
	height.kind = "meadow"
	world.add_child(height)
	walker = Node3D.new()
	world.add_child(walker)
	# Sand, soil and rock in patches of a few metres, and mud of any depth between them.
	var types := Image.create_empty(256, 256, false, Image.FORMAT_RGF)
	var mud := Image.create_empty(256, 256, false, Image.FORMAT_RF)
	var noise := FastNoiseLite.new()
	noise.frequency = 0.08
	for y in 256:
		for x in 256:
			types.set_pixel(x, y, Color(1.0 if noise.get_noise_2d(x, y) > 0.1 else 0.0, 1.0 if noise.get_noise_2d(x + 999, y) > 0.35 else 0.0, 0))
			mud.set_pixel(x, y, Color(maxf(noise.get_noise_2d(x, y + 999), 0.0), 0, 0))
	ground = GroundSurface3D.new()
	ground.height_source = NodePath("../Height")
	if "--map" in OS.get_cmdline_user_args():
		map = TerrainDataMap3D.new()
		map.name = "Map"
		map.size = 1024.0
		map.resolution = 1024
		map.bake_on_ready = false
		world.add_child(map)
		map.height_source = map.get_path_to(height)
		map.bake()
		ground.height_source = NodePath("../Map")
	ground.moisture = 0.6
	ground.mud_layer = true
	ground.type_map = types
	ground.type_map_rect = Rect2(-128, -128, 256, 256)
	ground.mud_map = mud
	ground.mud_map_rect = Rect2(-128, -128, 256, 256)
	world.add_child(ground)
	ground.follow_target = ground.get_path_to(walker)
	await step(Vector3.ZERO)
	var kinds := {}
	for c in soil():
		kinds[[c[0]["sand"], c[0]["deformable"], c[1] > 0.0]] = true
	check(kinds.size() >= 4, "the ground has %d kinds of soil" % kinds.size())
	var whole_ms := INF
	for i in 5:
		var t := Time.get_ticks_usec()
		ground.ground_type = ground.ground_type
		whole_ms = minf(whole_ms, (Time.get_ticks_usec() - t) / 1000.0)

	var at := Vector3.ZERO
	for by: Vector3 in [Vector3(4, 0, 0), Vector3(0, 0, 4), Vector3(-4, 0, 0), Vector3(0, 0, -4), Vector3(8, 0, 12), Vector3(-20, 0, -8), Vector3(60, 0, 0)]:
		at += by
		await step(at)
		compare("step %s" % by)
	var tiles: Array[float] = []
	for i in 12:
		at += Vector3(-4, 0, 4 if i % 3 else -4)
		tiles.append(await step(at))
	compare("twelve tiles on")
	tiles.sort()
	# A step while a sweep of the rows is under way: 2 s of steps start one.
	for i in 125:
		await physics_frame
	at += Vector3(4, 0, 4)
	await step(at)
	compare("a tile in the middle of the sweep")

	# Walked at 4 m/s, so that the next tile is foretold; then the same place reached by a jump, which foretells nothing.
	ground.wind_ripples = true
	for i in 240: # the ripple template grows on a worker
		await physics_frame
	var walk: Array[float] = []
	var way := Vector3(0.8, 0.0, 0.6) * 4.0 / 60.0
	var ready: Vector2i = ground._get_look_ready()
	var tiles_walked := 0
	var corner := ground.get_deform_rect().position
	for i in 600:
		at += way
		walker.position = at
		await physics_frame
		await process_frame
		walk.append(ground.get_step_time_msec())
		tiles_walked += 1 if ground.get_deform_rect().position != corner else 0
		corner = ground.get_deform_rect().position
	ready = ground._get_look_ready() - ready
	# The first tile may be too near when the walk starts, and a worker may be late once.
	check(tiles_walked > 8 and ready.x >= tiles_walked - 1 and ready.y >= tiles_walked - 2, "of %d tiles walked onto, %d had their heights ready and %d their ripples" % [tiles_walked, ready.x, ready.y])
	compare("ten seconds of walking")
	compare_heights("ten seconds of walking")
	var walked := ripple_heights()
	walker.position = at + Vector3(200, 0, 200)
	await step(at + Vector3(200, 0, 200))
	await step(at)
	compare_heights("a jump")
	var jumped := ripple_heights()
	var ripples := 0
	var other := 0
	for i in walked.size():
		ripples += 1 if absf(jumped[i]) > 1e-4 else 0
		other += 0 if absf(walked[i] - jumped[i]) < 1e-6 else 1
	check(ripples > 1000, "ripples under the walker: %d of %d points" % [ripples, walked.size()])
	check(other == 0, "ripples walked onto: %d of %d points differ from a jump's" % [other, walked.size()])

	# Over the tiles' corners at 10 frames a second: a frame crosses both edges at once, or one just before the other.
	for i in 2:
		at = Vector3(snappedf(at.x, 4.0) + 2.0, 0.0, snappedf(at.z, 4.0) + 2.0 + i * 0.3)
		await step(at)
		ready = ground._get_look_ready()
		tiles_walked = 0
		corner = ground.get_deform_rect().position
		for k in 100:
			at += Vector3(1, 0, 1).normalized() * 0.4
			walker.position = at
			for l in 6:
				await physics_frame
			await process_frame
			tiles_walked += 1 if ground.get_deform_rect().position != corner else 0
			corner = ground.get_deform_rect().position
		ready = ground._get_look_ready() - ready
		check(tiles_walked >= 7 and ready.x >= tiles_walked - 1 and ready.y >= tiles_walked - 2, "over corners, %d moves of the patch, %d had their heights ready and %d their ripples" % [tiles_walked, ready.x, ready.y])
		compare("a walk over corners")
		compare_heights("a walk over corners")

	# Heights that arrive at their full resolution while a walk has the coarse ones foretold: what the patch comes onto
	# must be the new ones.
	for i in 20:
		at += way
		walker.position = at
		await physics_frame
	var before := ground.get_deform_rect()
	ready = ground._get_look_ready()
	height.noise.seed = 12
	if map:
		map.bake()
	WorldContracts.get_ground().notify_relief_changed(before.grow(30.0))
	while ground.get_deform_rect() == before:
		at += way
		walker.position = at
		await physics_frame
		await process_frame
	var after := ground.get_deform_rect()
	var fresh := 0
	var old := 0
	for z in N - 1:
		for x in N - 1:
			var p := Vector3(after.position.x + x * 0.25, 0.0, after.position.y + z * 0.25)
			if not before.grow(0.5).has_point(Vector2(p.x, p.z)):
				fresh += 1
				old += 0 if absf(ground.get_ground_height_at(p) - source_height(p)) < 1e-4 else 1
	check(fresh > 1000 and old == 0, "heights that changed on the way: %d of %d walked onto are the old ones" % [old, fresh])
	var counts: Dictionary = RenderingServer.get_perf_feature_counters()
	var ahead: int = counts.get("ground_heights_ahead", 0)
	var on_workers: int = counts.get("ground_heights_on_workers", 0)
	check(ahead > 10000 and (on_workers > 0) == (map != null), "heights read ahead: %d, on a worker %d" % [ahead, on_workers])
	walk.sort()
	print("WALK_CELLS walking: a step's median %.2f ms, longest %.2f ms" % [walk[walk.size() / 2], walk[-1]])
	print("WALK_CELLS all cells %.2f ms, the median step onto a tile %.2f ms" % [whole_ms, tiles[tiles.size() / 2]])
	print("WALK_CELLS_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(1 if fails else 0)
