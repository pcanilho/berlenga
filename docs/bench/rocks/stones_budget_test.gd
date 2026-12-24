# RockField3D keeps at most 16 MB of the stones that get_obstacles() and request_obstacles() placed: the 512 m zones
# asked for longest ago go, and come back from the world cache. The stones must be the same before and after, by both
# ways in, whatever is dropped while a request is under way.
# godot --headless --path docs/bench/rocks --script stones_budget_test.gd
extends SceneTree

const BUDGET := 16 * 1024 * 1024
const SIZE := 1792.0
const SQUARE := 256.0

var fails := 0
var world: Node3D
var gen: TerrainGenerator3D
var most := 0


func check(ok: bool, what: String) -> void:
	print("%s: %s (%.1f s)" % ["PASS" if ok else "FAIL", what, Time.get_ticks_msec() / 1000.0])
	if not ok:
		fails += 1


func field() -> RockField3D:
	var rocks := RockField3D.new()
	world.add_child(rocks)
	rocks.generator = rocks.get_path_to(gen)
	return rocks


func square(k: int) -> Rect2:
	var across := int(SIZE / SQUARE)
	return Rect2(-SIZE / 2 + SQUARE * (k % across), -SIZE / 2 + SQUARE * (k / across), SQUARE, SQUARE)


func read(rocks: RockField3D, k: int) -> int:
	var got := rocks.get_obstacles(square(k), 0.25)
	most = maxi(most, rocks.get_obstacle_memory())
	return hash(got)


# The squares in turn, each asked for ahead until it is there, p_ahead of them at a time.
func walk(rocks: RockField3D, order: Array, ahead: int) -> Dictionary:
	var out := {}
	var at := 0
	var frames := 0
	var open := []
	while (at < order.size() or not open.is_empty()) and frames < 20000:
		while open.size() < ahead and at < order.size():
			open.append(order[at])
			at += 1
		for k: int in open.duplicate():
			if rocks.request_obstacles(square(k)):
				out[k] = read(rocks, k)
				open.erase(k)
		await process_frame
		frames += 1
	return out


func _initialize() -> void:
	ProjectSettings.set_setting("world/cache/path", OS.get_user_data_dir().path_join("stones_budget_test_%d" % Time.get_ticks_usec()))
	world = Node3D.new()
	get_root().add_child(world)
	await process_frame
	gen = TerrainGenerator3D.new()
	gen.generate_on_ready = false
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.dunes_enabled = false
	gen.size = Vector2(SIZE, SIZE)
	gen.cell_size = 16.0
	gen.seed = 3
	gen.uplift = 6.0
	world.add_child(gen)
	gen.generate()
	var order := range(int(SIZE / SQUARE) * int(SIZE / SQUARE))

	# What the ground holds, each row of squares by a field of its own (so nothing is dropped).
	var t := Time.get_ticks_msec()
	var direct := {}
	var kept := 0
	var across := int(SIZE / SQUARE)
	for row in across:
		var alone := field()
		for k in range(row * across, (row + 1) * across):
			direct[k] = hash(alone.get_obstacles(square(k), 0.25))
		check(alone.get_obstacle_memory() < BUDGET, "row %d holds %.1f MB" % [row, alone.get_obstacle_memory() / 1048576.0])
		kept += alone.get_obstacle_memory()
		alone.free()
	print("%d squares hold %.1f MB, placed in %d ms" % [order.size(), kept / 1048576.0, Time.get_ticks_msec() - t])
	check(kept > 2 * BUDGET, "more stones than the budget holds")

	var rocks := field()
	for turn in 2:
		var same := 0
		for k: int in order:
			same += int(read(rocks, k) == direct[k])
		check(same == order.size(), "%d of %d squares the same, read at once, round %d" % [same, order.size(), turn + 1])
	check(most <= BUDGET, "at most %.1f MB kept" % (most / 1048576.0))
	rocks.free()

	rocks = field()
	most = 0
	var back := order.duplicate()
	back.reverse()
	for turn: Array in [[order, 1], [back, 6], [order, 6]]:
		var got: Dictionary = await walk(rocks, turn[0], turn[1])
		check(same_of(got, direct), "%d squares the same, asked for ahead, %d at a time" % [got.size(), turn[1]])
	check(most <= BUDGET + 8 * 1024 * 1024, "at most %.1f MB kept with those placed ahead" % (most / 1048576.0))

	# Read at once while requests for the same zones are under way.
	var same := 0
	for i in order.size():
		var k: int = order[(i * 37) % order.size()]
		rocks.request_obstacles(square(k))
		rocks.request_obstacles(square((k + 1) % order.size()))
		same += int(read(rocks, k) == direct[k])
		if i % 3 == 0:
			await process_frame
	check(same == order.size(), "%d of %d squares the same, read at once with requests under way" % [same, order.size()])
	rocks.request_obstacles(square(0))
	rocks.free()

	print("STONES_BUDGET_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(0 if fails == 0 else 1)


func same_of(a: Dictionary, b: Dictionary) -> bool:
	for k: int in b:
		if a.get(k) != b[k]:
			return false
	return true
