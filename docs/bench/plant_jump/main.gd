extends Node3D
# Plants after a camera jump: how long until the first tile, the nine nearest and the whole field stand.
#   godot --headless --path docs/bench/plant_jump -- [--test] [--save=FILE] [--same=FILE] [--limit=S]
# --test (tools/precheck.sh): a 192 m map, whose every streamed tile must hold the plants populate() places there in one go,
# the ground shared between the jobs (get_stream_ground_stats()).
# --save writes a hash of every tile's plants at each stop, --same compares with such a file: placing in another
# order must give the same plants. Exit code 1 when a hash differs or a stop is not reached within --limit seconds (300).
# threading/worker_pool/max_threads in override.cfg shows a machine with more threads.

const TILE := 8.0
const REACH := 80.0
# Each stop: where the camera stands, and how long it stays before the next jump (0: until the field is whole).
const STOPS := [[Vector2(-60, -60), 0.0], [Vector2(60, 60), 0.0], [Vector2(-150, 120), 1.0], [Vector2(120, -150), 0.0]]
const TEST_STOPS := [[Vector2(-70, -60), 0.0], [Vector2(60, 70), 0.3], [Vector2(70, -50), 0.0]]

var size := 512.0
var stops := STOPS
var field: VegetationField3D
var dm: TerrainDataMap3D
var cam: Camera3D
var args := {}
var steps := 0


func height(x: float, z: float) -> float:
	return 6.0 * sin(x * 0.021) * cos(z * 0.017) + 1.5 * sin(x * 0.09 + z * 0.07)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=")
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	if args.has("test"):
		size = 192.0
		stops = TEST_STOPS
	var shape := HeightMapShape3D.new()
	var n := int(size) + 1
	shape.map_width = n
	shape.map_depth = n
	var h := PackedFloat32Array()
	h.resize(n * n)
	for z in n:
		for x in n:
			h[z * n + x] = height(x - size / 2, z - size / 2)
	shape.map_data = h
	var body := StaticBody3D.new()
	var cs := CollisionShape3D.new()
	cs.shape = shape
	body.add_child(cs)
	add_child(body)
	dm = TerrainDataMap3D.new()
	dm.size = size
	dm.resolution = 256
	dm.bake_on_ready = false
	add_child(dm)
	cam = Camera3D.new()
	add_child(cam)
	cam.make_current()
	var b := Biome.new()
	var list: Array = []
	list.append_array(PlantGenerator.make_floor(PlantGenerator.FLOOR_OAK_MIXED, 2, false))
	list.append_array(PlantGenerator.make_flowering_grasses(2, false))
	list.append_array(PlantGenerator.make_heath(0, 2, false))
	b.species = list
	field = VegetationField3D.new()
	field.populate_on_ready = false
	field.tile_size = TILE
	field.stream_radius = REACH
	field.biome = b
	add_child(field)
	field.data_map = field.get_path_to(dm)
	field.stream_target = field.get_path_to(cam)


func _physics_process(_d: float) -> void:
	steps += 1
	if steps == 3:
		dm.bake()
		_run()


# One hash a placed tile, over every species' plants in it.
func _hashes() -> Dictionary:
	var by := {}
	for t in field.get_stream_tiles():
		by[t] = []
	for s in field.biome.species.size():
		for v in field.get_placements(s):
			var t := Vector2i(floori(v.x / TILE), floori(v.z / TILE))
			if by.has(t):
				by[t].append([s, v])
	var out := {}
	for t in by:
		by[t].sort()
		out["%d,%d" % [t.x, t.y]] = "%d:%d" % [by[t].size(), hash(by[t])]
	return out


func _run() -> void:
	var limit := float(args.get("limit", "300"))
	var hashes := []
	var ok := true
	for i in stops.size():
		var at: Vector2 = stops[i][0]
		var stay: float = stops[i][1]
		cam.position = Vector3(at.x, height(at.x, at.y) + 1.7, at.y)
		var t0 := Time.get_ticks_usec()
		if i == 0:
			field.streaming = true
		await get_tree().process_frame
		var home := Vector2i((at / TILE).floor())
		var first := -1.0
		var nine := -1.0
		var near := -1.0
		var whole := -1.0
		while true:
			await get_tree().process_frame
			var s := (Time.get_ticks_usec() - t0) / 1e6
			var have := {}
			for t in field.get_stream_tiles():
				have[t] = true
			if first < 0.0 and have.has(home):
				first = s
			if nine < 0.0 and _all(have, home, 1):
				nine = s
			if near < 0.0 and _all(have, home, 3):
				near = s
			if field.is_stream_idle():
				whole = s
				break
			if s > (stay if stay > 0.0 else limit):
				break
		print("PLANT_JUMP stop=%d own_tile=%.2f nine=%.2f within_24m=%.2f whole=%.2f tiles=%d jobs=%d" % [i, first, nine, near, whole, field.get_stream_tile_count(), field.get_stream_stats().jobs])
		if stay == 0.0:
			ok = ok and whole >= 0.0
			hashes.append(_hashes())
	if args.has("test"):
		var ground := field.get_stream_ground_stats()
		print("PLANT_JUMP ground placed=%d shared=%d alone=%d" % [ground.placed, ground.shared, ground.alone])
		ok = ok and ground.shared > ground.placed
		ok = _same_as_whole(hashes) and ok
	if args.has("save"):
		FileAccess.open(args["save"], FileAccess.WRITE).store_string(JSON.stringify(hashes))
	if args.has("same"):
		var was: Array = JSON.parse_string(FileAccess.get_file_as_string(args["same"]))
		var bad := 0
		var both := 0 # Tiles just past the reach are kept or not by what came before.
		for i in hashes.size():
			for t in hashes[i]:
				if was[i].has(t):
					both += 1
					bad += 0 if was[i][t] == hashes[i][t] else 1
		print("PLANT_JUMP tiles that differ: %d of %d" % [bad, both])
		ok = ok and bad == 0 and both > 0
	print("PLANT_JUMP_RESULT %s" % ("PASS" if ok else "FAIL"))
	get_tree().quit(0 if ok else 1)


# The field placed again in one go: what stands on each tile there.
func _same_as_whole(p_hashes: Array) -> bool:
	field.streaming = false
	field.populate()
	var by := {}
	for s in field.biome.species.size():
		for v in field.get_placements(s):
			var t := Vector2i(floori(v.x / TILE), floori(v.z / TILE))
			if not by.has(t):
				by[t] = []
			by[t].append([s, v])
	var bad := 0
	var all := 0
	for hashes in p_hashes:
		for key in hashes:
			var xz: PackedStringArray = key.split(",")
			var plants: Array = by.get(Vector2i(int(xz[0]), int(xz[1])), [])
			plants.sort()
			all += 1
			bad += 0 if hashes[key] == "%d:%d" % [plants.size(), hash(plants)] else 1
	print("PLANT_JUMP tiles unlike one placement: %d of %d, %d plants" % [bad, all, field.get_plant_count()])
	return bad == 0 and all > 0


func _all(p_have: Dictionary, p_home: Vector2i, p_round: int) -> bool:
	for z in range(-p_round, p_round + 1):
		for x in range(-p_round, p_round + 1):
			if not p_have.has(p_home + Vector2i(x, z)):
				return false
	return true
