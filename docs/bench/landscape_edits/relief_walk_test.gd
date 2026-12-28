# The relief and cliff maps round a walking camera (Landscape3D::_update_relief_map): a step draws only the rows and
# columns the maps come onto, over many frames where the camera walks, and must leave what drawing them whole at the same
# place leaves, to the bit.
# godot --headless --path docs/bench/landscape_edits --script relief_walk_test.gd
extends SceneTree

var fails := 0
var land: Landscape3D
var cam: Camera3D


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


func settle() -> void:
	for i in 3:
		await process_frame


# The maps as kept so far against the same maps drawn whole (another relief height and back redraws them).
func compare(what: String) -> void:
	for i in 80: # a step the camera is only just into is drawn over up to 64 frames
		await process_frame
	var kept: Array = land._get_relief_maps()
	var relief := land.cliff_relief
	land.cliff_relief = relief * 0.5
	await settle()
	land.cliff_relief = relief
	await settle()
	var whole: Array = land._get_relief_maps()
	check(kept[0] == whole[0] and kept[2] == whole[2], "%s: same place (%s)" % [what, whole[0]])
	check(kept[1] == whole[1], "%s: relief map" % what)
	check(kept[3] == whole[3] and kept[4] == whole[4], "%s: cliff map and feet" % what)


# A walk by small steps, p_by a frame: the relief map moves some frames after the camera has come a step on, in one frame,
# and never lies more than 24 m off.
func walk(from: Vector2, by: Vector2, frames: int) -> Vector2:
	var moves := 0
	var changes := 0
	var late := 0
	var off := 0.0
	var origin: Vector2 = land._get_relief_maps()[0]
	var texels: PackedByteArray = land._get_relief_maps()[1]
	for i in frames:
		from += by
		cam.position = Vector3(from.x, 100, from.y)
		await process_frame
		await process_frame
		var maps: Array = land._get_relief_maps()
		if maps[0] != origin:
			moves += 1
		elif maps[1] != texels:
			changes += 1 # half drawn
		var due := (from / 16.0).round() * 16.0
		late += 1 if maps[0] + Vector2(64, 64) != due else 0
		var d: Vector2 = (maps[0] + Vector2(64, 64) - from).abs()
		off = maxf(off, maxf(d.x, d.y))
		origin = maps[0]
		texels = maps[1]
	print("walk %s: %d moves of the map, %d frames before a move, at most %.1f m off" % [by, moves, late, off])
	check(moves > 1 and late >= moves * 4, "a walk %s: the next rows take several frames" % by)
	check(changes == 0, "a walk %s: the map in use is never half drawn" % by)
	check(off <= 24.0, "a walk %s: the map follows" % by)
	return from


# Ridges about 60 degrees steep, p_period samples apart.
func ridge_image(size: int, period: float) -> Image:
	var ridges := Image.create_empty(size, size, false, Image.FORMAT_RF)
	for y in size:
		for x in size:
			ridges.set_pixel(x, y, Color(30.0 * absf(fposmod(x * 0.9 + y * 0.35, period) / (period * 0.5) - 1.0) + 6.0 * sin(y * 0.11), 0, 0))
	return ridges


func _initialize() -> void:
	var world := Node3D.new()
	get_root().add_child(world)
	await process_frame
	var gen := TerrainGenerator3D.new()
	gen.generate_on_ready = false
	for flag in ["glacial_enabled", "glacial_converged", "tile_erosion_enabled", "strata_enabled", "dunes_enabled"]:
		gen.set(flag, false)
	gen.size = Vector2(1024, 1024)
	gen.cell_size = 8.0
	gen.seed = 3
	gen.uplift = 1.0
	world.add_child(gen)
	gen.generate()
	land = Landscape3D.new()
	land.spacing = 2.0
	land.chunk_quads = 16
	land.cliff_relief = 1.0
	land.bank_relief = 0.4
	land.material = StandardMaterial3D.new()
	world.add_child(land)
	land.source = land.get_path_to(gen)
	land.rebuild()
	land.load_all_heights()
	# Walls to hold relief: ridges about 60 degrees steep across the whole ground.
	land.edit_heights(Rect2(-480, -480, 960, 960), ridge_image(480, 48.0))
	land.flush_edits()
	cam = Camera3D.new()
	world.add_child(cam)
	cam.position = Vector3(0, 100, 0)
	cam.make_current()
	await compare("start")
	var maps: Array = land._get_relief_maps()
	var share := 0
	for b: int in maps[3]:
		share += 1 if b > 0 else 0
	print("cliff texels %d of %d" % [share, maps[3].size()])
	check(share > 500, "the ground has walls to map")

	var at := Vector2.ZERO
	for step in [Vector2(16, 0), Vector2(0, 16), Vector2(-16, 0), Vector2(0, -16), Vector2(16, 16), Vector2(-32, 48), Vector2(-48, -80), Vector2(300, 0)]:
		at += step
		cam.position = Vector3(at.x, 100, at.y)
		await compare("step %s" % step)
	for i in 20: # many steps between two whole maps
		at += Vector2(-16, 16 if i % 3 else -16)
		cam.position = Vector3(at.x, 100, at.y)
		await settle()
	await compare("twenty steps")
	for by: Vector2 in [Vector2(0.4, 0.0), Vector2(-0.3, 0.27)]:
		at = await walk(at, by, 160)
		await compare("a walk %s" % by)
	for i in 23:
		at.y += 0.4
		cam.position.z = at.y
		await process_frame
	cam.position.z += 200.0 # a jump with a step half drawn
	at.y += 200.0
	await compare("a jump off a walk")
	cam.position.x += 8.5 # a step begun, then the ground changes under it
	await process_frame
	await process_frame
	land.add_crater(Vector3(at.x - 20.0, 0.0, at.y - 10.0), 6.0)
	land.flush_edits()
	at.x += 8.5
	await compare("a crater in a half drawn step")
	land.add_crater(Vector3(at.x + 20.0, 0.0, at.y - 10.0), 6.0) # an edit and a step before the maps are drawn again
	land.flush_edits()
	at += Vector2(16, 0)
	cam.position = Vector3(at.x, 100, at.y)
	await compare("a step and a crater")
	land.queue_free()
	await settle()

	# Another ground on the same grid: nothing of the first one's maps may be left after a rebuild and a step.
	land = Landscape3D.new()
	land.spacing = 2.0
	land.chunk_quads = 16
	land.cliff_relief = 1.0
	land.bank_relief = 0.4
	land.material = StandardMaterial3D.new()
	land.height_image = ridge_image(513, 48.0)
	world.add_child(land)
	cam.position = Vector3(0, 100, 0)
	for period: float in [48.0, 31.0]:
		land.height_image = ridge_image(513, period)
		land.rebuild()
		land.load_all_heights()
		cam.position.x += 16
		await settle()
		if period != 48.0:
			await compare("another ground, and a step")
	print("RELIEF_WALK_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(1 if fails else 0)
