# The relief and cliff maps round a walking camera (Landscape3D::_update_relief_map): a step draws only the rows and
# columns the maps come onto, and must leave what drawing them whole at the same place leaves, to the bit.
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
	await settle()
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
	var ridges := Image.create_empty(480, 480, false, Image.FORMAT_RF)
	for y in 480:
		for x in 480:
			ridges.set_pixel(x, y, Color(30.0 * absf(fposmod(x * 0.9 + y * 0.35, 48.0) / 24.0 - 1.0) + 6.0 * sin(y * 0.11), 0, 0))
	land.edit_heights(Rect2(-480, -480, 960, 960), ridges)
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
	land.add_crater(Vector3(at.x + 20.0, 0.0, at.y - 10.0), 6.0) # an edit and a step before the maps are drawn again
	land.flush_edits()
	at += Vector2(16, 0)
	cam.position = Vector3(at.x, 100, at.y)
	await compare("a step and a crater")
	print("RELIEF_WALK_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(1 if fails else 0)
