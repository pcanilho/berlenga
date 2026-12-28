# RockField3D.request_obstacles(): the stones the plants keep out of are placed on workers while frames go on. They must
# be those get_obstacles() places at once, read from the world cache or not, also when the ground changes meanwhile.
# godot --headless --path docs/bench/rocks --script stones_ahead_test.gd
extends SceneTree

const SQUARES := 6

var fails := 0
var world: Node3D
var gen: TerrainGenerator3D


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


func field() -> RockField3D:
	var rocks := RockField3D.new()
	world.add_child(rocks)
	rocks.generator = rocks.get_path_to(gen)
	return rocks


func square(k: int) -> Rect2:
	return Rect2(-300.0 + 100.0 * k, -50.0, 100.0, 100.0)


func stones(rocks: RockField3D) -> PackedVector4Array:
	var all := PackedVector4Array()
	for k in SQUARES:
		all.append_array(rocks.get_obstacles(square(k), 0.25))
	return all


# Asks for every square each frame until all are there. x: frames, y: the longest call, ms.
func ask(rocks: RockField3D) -> Vector2:
	var frames := 0
	var longest := 0.0
	var ready := false
	while not ready and frames < 20000:
		ready = true
		for k in SQUARES:
			var t := Time.get_ticks_usec()
			ready = rocks.request_obstacles(square(k)) and ready
			longest = maxf(longest, (Time.get_ticks_usec() - t) / 1000.0)
		await process_frame
		frames += 1
	check(ready, "every square's stones came (%d frames, longest call %.1f ms)" % [frames, longest])
	return Vector2(frames, longest)


func on_workers() -> int:
	return int(RenderingServer.get_perf_feature_counters().get("obstacle_cells_worker", 0))


func on_main() -> int:
	return int(RenderingServer.get_perf_feature_counters().get("obstacle_cells_main", 0))


func _initialize() -> void:
	ProjectSettings.set_setting("world/cache/path", OS.get_user_data_dir().path_join("stones_ahead_test_%d" % Time.get_ticks_usec()))
	world = Node3D.new()
	get_root().add_child(world)
	await process_frame
	gen = TerrainGenerator3D.new()
	gen.generate_on_ready = false
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.dunes_enabled = false
	gen.size = Vector2(1024.0, 1024.0)
	gen.cell_size = 8.0
	gen.seed = 3
	gen.uplift = 6.0
	world.add_child(gen)
	gen.generate()

	# Placed on workers, shape libraries and all.
	var rocks := field()
	await ask(rocks)
	var main_was := on_main()
	var worker_was := on_workers()
	var ahead := stones(rocks)
	check(on_main() == main_was and worker_was > 0, "%d cells placed on workers, none by the frame" % worker_was)
	rocks.free()

	# Placed at once, under other names in the cache (another set of cells a query): nothing read from the first.
	var at_once := field()
	var all_at_once: PackedVector4Array = at_once.get_obstacles(Rect2(-512.0, -512.0, 1024.0, 1024.0), 0.25)
	var direct := stones(at_once)
	check(all_at_once.size() > direct.size() and direct.size() > 0 and ahead == direct, "%d stones, the same as placed at once" % ahead.size())
	at_once.free()

	# The same squares again: read from the cache on workers.
	rocks = field()
	await ask(rocks)
	check(stones(rocks) == direct, "the same from the world cache")
	rocks.free()

	# The ground changes while they are on their way.
	rocks = field()
	for k in SQUARES:
		rocks.request_obstacles(square(k))
	var brush := TerrainBrush3D.new()
	brush.mode = TerrainBrush3D.MODE_LOWER
	brush.size = Vector2(300.0, 300.0)
	brush.depth = 20.0
	gen.add_child(brush)
	gen.apply_touch_ups()
	await ask(rocks)
	at_once = field()
	at_once.get_obstacles(Rect2(-512.0, -512.0, 1024.0, 1024.0), 0.25)
	direct = stones(at_once)
	check(direct.size() > 0 and stones(rocks) == direct and direct != ahead, "%d stones after a change of the ground under way" % direct.size())
	at_once.free()
	rocks.request_obstacles(Rect2(-512.0, 200.0, 1024.0, 300.0))
	rocks.free() # with a request under way

	# The ground alone goes, with a request under way.
	rocks = field()
	rocks.request_obstacles(Rect2(-512.0, -512.0, 1024.0, 300.0))
	gen.free()
	for i in 10:
		await process_frame
	check(is_instance_valid(rocks) and not is_instance_valid(gen), "the ground freed with a request under way")
	rocks.free()

	print("STONES_AHEAD_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(0 if fails == 0 else 1)
