# The snow cover's copy of the cliff kit's recess (SnowCover3D reads a cell once, then waits for recess_changed): it
# must be what the rocks answer, also after they change, after the snow was out of the tree meanwhile, and after the
# terrain is swapped or freed.
# godot --headless --path docs/bench/snow --script recess_test.gd
extends SceneTree

const N := 64

var fails := 0
var world: Node3D
var snow: SnowCover3D


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


func terrain(p_seed: int, p_size: float) -> TerrainGenerator3D:
	var gen := TerrainGenerator3D.new()
	gen.generate_on_ready = false
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.dunes_enabled = false
	gen.size = Vector2(p_size, p_size)
	gen.cell_size = 8.0
	gen.seed = p_seed
	gen.uplift = 6.0
	world.add_child(gen)
	gen.generate()
	return gen


# More than sixteen updates: a whole sweep of the cells.
func sweep() -> void:
	var from := snow.get_update_count()
	for i in 600:
		await physics_frame
		await process_frame
		if snow.get_update_count() >= from + 20:
			break
	snow.sync_update()


# The snow's cells against the rocks' answer now. some: whether any must be recessed, or none.
func compare(what: String, some := true) -> void:
	var held: PackedFloat32Array = snow._get_cell_recess()
	var r := snow.get_map_rect()
	var cs := r.size.x / N
	var other := 0
	var recessed := 0
	for z in N:
		for x in N:
			var at := Vector3(r.position.x + (x + 0.5) * cs, 0.0, r.position.y + (z + 0.5) * cs)
			at.y = snow.get_ground_height_at(at)
			var now: Vector2 = WorldContracts.get_ground().recess_at(at)
			other += 0 if absf(held[z * N + x] - (now.y if now.x > 0.0 else 0.0)) < 1e-4 else 1
			recessed += 1 if held[z * N + x] > 0.0 else 0
	check(other == 0 and (recessed > 0) == some, "%s: %d of %d cells differ, %d recessed" % [what, other, N * N, recessed])


func _initialize() -> void:
	world = Node3D.new()
	get_root().add_child(world)
	await process_frame
	var gen := terrain(3, 1024.0)
	var rocks := RockField3D.new()
	world.add_child(rocks)
	rocks.generator = rocks.get_path_to(gen)
	# The snow keeps its heights from a copy of the ground, so that only the rocks' answer changes below.
	snow = SnowCover3D.new()
	snow.extent = 512.0
	snow.resolution = N
	snow.update_rate = 60.0
	snow.world_update_every = 1000
	world.add_child(snow)
	snow.height_source = snow.get_path_to(gen)
	await sweep()
	compare("at the start")

	rocks.cliff_recess = false
	await sweep()
	compare("the recess turned off", false)
	rocks.cliff_recess = true
	await sweep()
	compare("and on again")

	world.remove_child(snow)
	rocks.cliff_recess = false
	world.add_child(snow)
	await sweep()
	compare("turned off while the snow was out of the tree", false)
	rocks.cliff_recess = true
	await sweep()
	compare("on again after that")

	# A smaller terrain for the rocks alone: the cells past its edge had the old one's pillars.
	var small := terrain(5, 128.0)
	rocks.generator = rocks.get_path_to(small)
	await sweep()
	compare("the rocks on a smaller terrain", small_has_kit())
	rocks.generator = rocks.get_path_to(gen)
	await sweep()
	compare("back on the first")

	# Freed with the rocks still there: heights from a third terrain, so the snow keeps a ground.
	var other := terrain(3, 1024.0)
	snow.height_source = snow.get_path_to(other)
	await sweep()
	gen.free()
	await sweep()
	compare("the rocks' terrain freed", false)
	print("SNOW_RECESS_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(1 if fails else 0)


func small_has_kit() -> bool:
	var r := snow.get_map_rect()
	var cs := r.size.x / N
	for z in N:
		for x in N:
			var at := Vector3(r.position.x + (x + 0.5) * cs, 0.0, r.position.y + (z + 0.5) * cs)
			at.y = snow.get_ground_height_at(at)
			if WorldContracts.get_ground().recess_at(at).x > 0.0:
				return true
	return false
