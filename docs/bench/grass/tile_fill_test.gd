extends SceneTree
# GrassField3D's tiles filled on workers (docs/ideas/grass.md) against the same tiles filled at once, as the camera walks.
# Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/grass --rendering-driver vulkan -s tile_fill_test.gd
# 1. At each stop the near and far tiles are the same, blade for blade (the MultiMesh records the GPU wrote).
# 2. A tile's old blades stay until its new ones are there: one shown at both ends of a move is shown all the way.
# 3. Every stop settles within SETTLE_MOST updates: tiles the workers have not finished when due come when ready, the old
#    ones shown until then, so two walks need not take the same number.
# 4. What changes in play while tiles are on their way (a burn, a keep-out area, stones, a worn path) leaves the same blades
#    as in a field that never has any on their way.
# 5. A map baked again on the way leaves the same blades; a field, its map or its canopy freed with tiles on their way does no harm.
# 6. Under an undergrowth's shade a tile keeps what it knows of the ground: filled again, it has the blades a new field
#    gives it, also after the undergrowth's rules, its density or the ground have changed. Its shade comes from the workers:
#    the same blades as filled at once, and no harm when the undergrowth is freed on the way.
# Prints PASS/FAIL lines and quits.

const SETTLE_MOST := 120
const STOPS: Array[Vector3] = [Vector3(0, 30, 0), Vector3(21, 30, 4), Vector3(50, 30, 30), Vector3(50, 30, 90), Vector3(-40, 30, 40)]

class Hills extends Node3D:
	var height := 6.0
	func get_height(at: Vector3) -> float:
		return height * sin(at.x * 0.03) * cos(at.z * 0.041) + 0.05 * at.x

var fails := 0
var cam: Camera3D
var map: TerrainDataMap3D


func check(label: String, ok: bool, value) -> void:
	print("%s %s = %s" % ["PASS" if ok else "FAIL", label, value])
	if not ok:
		fails += 1


func _initialize() -> void:
	RenderingServer.render_loop_enabled = false # nothing here is judged by the drawn frame
	cam = Camera3D.new()
	cam.position = STOPS[0]
	root.add_child(cam)
	run()


func make_map() -> void:
	var hills := Hills.new()
	hills.name = "Hills"
	root.add_child(hills)
	map = TerrainDataMap3D.new()
	map.name = "Map"
	map.size = 512.0
	map.resolution = 256
	map.bake_on_ready = false
	root.add_child(map)
	map.height_source = map.get_path_to(hills)
	map.bake()


func make_field(at_once: bool) -> GrassField3D:
	var g := GrassField3D.new()
	g.name = "Grass"
	g.density = 60.0
	g.radius = 32.0
	g.far_ring_range = 160.0
	if at_once:
		g.still_shot = true # every tile at once
	var r := PlantSpecies.new()
	r.set_rule_range(PlantSpecies.RULE_SLOPE, Vector2(0.0, 9.0))
	r.set_rule_fade(PlantSpecies.RULE_SLOPE, 4.0)
	g.rules = r
	var rocks := PackedVector4Array()
	for i in 400:
		rocks.append(Vector4(fmod(i * 37.7, 300.0) - 150.0, 0.0, fmod(i * 91.3, 300.0) - 150.0, 0.3 + fmod(i * 0.37, 2.0)))
	g.obstacles = rocks
	root.add_child(g)
	g.data_map = g.get_path_to(map)
	return g


# Name -> [blades, records, box] of every tile of blades.
func tiles(g: GrassField3D) -> Dictionary:
	var out := {}
	for c in g.get_children(true):
		if c is MultiMeshInstance3D and c.name.begins_with("Grass") and c.layers != 0:
			var mm: MultiMesh = c.multimesh
			out[str(c.name)] = [mm.instance_count, RenderingServer.multimesh_get_buffer(mm.get_rid()), mm.custom_aabb]
	return out


func names(g: GrassField3D) -> Dictionary:
	var out := {}
	for c in g.get_children(true):
		if c is MultiMeshInstance3D and c.name.begins_with("Grass") and c.layers != 0:
			out[str(c.name)] = true
	return out


# Walks the stops; at each the tiles once settled, the updates they took and those of the last stop that went missing on the way.
# bakes: the map is baked again every third update of the first 30 at each stop, with tiles on their way.
func walk(g: GrassField3D, bakes := false) -> Array:
	var got := []
	for at in STOPS:
		cam.position = at
		var updates := 0
		var quiet := 0
		var had := names(g)
		var gone := {}
		var builds := g.get_tile_builds()
		while quiet < 40:
			if bakes and updates < 30 and updates % 3 == 1:
				map.queue_bake()
			await process_frame
			updates += 1
			quiet += 1
			var now := names(g)
			for k in had:
				if not now.has(k):
					gone[k] = true
			if g.get_tile_builds() != builds:
				builds = g.get_tile_builds()
				quiet = 0
		RenderingServer.force_draw(false)
		got.append({"tiles": tiles(g), "updates": updates - quiet, "gone": gone, "had": had})
	return got


# The ground changes one and three updates after the camera has come to it, with its tiles on their way; the
# tiles once settled, and the same once the change is gone.
func change(at_once: bool, make: Callable) -> Array:
	var got := []
	for late in [1, 3]:
		cam.position = STOPS[0]
		var g := make_field(at_once)
		await settle(g)
		cam.position = STOPS[2]
		for i in late:
			await process_frame
		var undo: Callable = make.call(g)
		await settle(g)
		got.append(tiles(g))
		cam.position = STOPS[1]
		for i in late:
			await process_frame
		undo.call()
		await settle(g)
		got.append(tiles(g))
		g.free()
	return got


# Until nothing has been built for a second: a burn is looked for a few times a second.
func settle(g: GrassField3D) -> void:
	var builds := g.get_tile_builds()
	var since := Time.get_ticks_msec()
	var quiet := 0
	while quiet < 40 or Time.get_ticks_msec() - since < 1000:
		await process_frame
		quiet += 1
		if g.get_tile_builds() != builds:
			builds = g.get_tile_builds()
			since = Time.get_ticks_msec()
			quiet = 0
	RenderingServer.force_draw(false)


func scar(_g: GrassField3D) -> Callable:
	var s := WorldBurnScar3D.new()
	s.age_years = 0.04
	s.size = Vector2(50, 50)
	s.position = Vector3(STOPS[2].x, 0.0, STOPS[2].z)
	root.add_child(s)
	return func() -> void: s.free()


func keep_out(_g: GrassField3D) -> Callable:
	var s := WorldExclusion3D.new()
	s.kinds = WorldExclusion3D.KIND_GRASS
	s.size = Vector2(50, 50)
	s.position = Vector3(STOPS[2].x, 0.0, STOPS[2].z)
	root.add_child(s)
	return func() -> void: s.free()


func stones(g: GrassField3D) -> Callable:
	var was := g.obstacles
	var more := was.duplicate()
	for i in 200:
		more.append(Vector4(STOPS[2].x + fmod(i * 7.7, 50.0) - 25.0, 0.0, STOPS[2].z + fmod(i * 11.3, 50.0) - 25.0, 1.0))
	g.obstacles = more
	return func() -> void: g.obstacles = was


func path(g: GrassField3D) -> Callable:
	g.paths = [{"points": PackedVector3Array([STOPS[2] - Vector3(30, 0, 0), STOPS[2] + Vector3(30, 0, 0)]), "width": 3.0, "passes": 3000.0}]
	return func() -> void: g.paths = []


func shade_grids() -> Vector2i:
	var c: Dictionary = RenderingServer.get_perf_feature_counters()
	return Vector2i(c["grass_shade_grids"], c["grass_shade_grids_kept"])


func undergrowth() -> void:
	cam.position = STOPS[0]
	var hills: Hills = root.get_node("Hills")
	var bracken := PlantSpecies.new()
	bracken.sward_shade = 0.9
	bracken.patch_scale = 9.0
	bracken.set_rule_range(PlantSpecies.RULE_SLOPE, Vector2(2.0, 90.0))
	bracken.set_rule_fade(PlantSpecies.RULE_SLOPE, 2.0)
	var biome := Biome.new()
	biome.species = [bracken]
	var under := VegetationField3D.new()
	under.name = "Bracken"
	under.populate_on_ready = false
	under.biome = biome
	root.add_child(under)
	under.data_map = under.get_path_to(map)
	var g := make_field(true)
	g.undergrowth_field = g.get_path_to(under)
	await settle(g)
	var last := tiles(g)
	var steps := {
		"nothing": func() -> void: pass,
		"its patches": func() -> void: bracken.patch_seed = 5,
		"its slopes": func() -> void: bracken.set_rule_range(PlantSpecies.RULE_SLOPE, Vector2(7.0, 90.0)),
		"its density": func() -> void: bracken.density = 0.6,
		"the ground": func() -> void:
			hills.height = 9.0
			map.bake(),
	}
	for what in steps:
		steps[what].call()
		var before := shade_grids()
		g.rebuild()
		await settle(g)
		var n := shade_grids() - before
		var again := tiles(g)
		var fresh := make_field(true)
		fresh.undergrowth_field = fresh.get_path_to(under)
		await settle(fresh)
		var new := tiles(fresh)
		fresh.free()
		var wrong := 0
		for k in new:
			wrong += int(not again.has(k) or again[k] != new[k])
		check("undergrowth, %s changed: the blades of a new field" % what, wrong == 0 and new.size() > 40, [new.size(), wrong])
		check("undergrowth, %s changed: other blades than before" % what, (again == last) == (what == "nothing"), again == last)
		var keeps: bool = what in ["nothing", "its density"]
		check("undergrowth, %s changed: tiles that knew their ground" % what, n.x > 40 and n.y == (n.x if keeps else 0), n)
		last = again
	g.free()

	# The shade worked out on the workers, as the camera walks, and the undergrowth freed with tiles on their way.
	cam.position = STOPS[0]
	var a := make_field(true)
	a.undergrowth_field = a.get_path_to(under)
	var at_once: Array = await walk(a)
	a.free()
	cam.position = STOPS[0]
	var b := make_field(false)
	b.undergrowth_field = b.get_path_to(under)
	var grids: int = RenderingServer.get_perf_feature_counters()["grass_shade_grids_worker"]
	var workers: Array = await walk(b)
	grids = RenderingServer.get_perf_feature_counters()["grass_shade_grids_worker"] - grids
	var wrong := 0
	var seen := 0
	for i in STOPS.size():
		seen += at_once[i].tiles.size()
		for k in at_once[i].tiles:
			wrong += int(not workers[i].tiles.has(k) or workers[i].tiles[k] != at_once[i].tiles[k])
	check("undergrowth, its shade from the workers: the blades of a field filled at once", wrong == 0 and seen > 200, [seen, wrong])
	check("undergrowth, its shade from the workers: grids off the main thread", grids > 200, grids)
	cam.position = Vector3(-90, 30, -60)
	await process_frame
	await process_frame
	under.free()
	await process_frame
	check("undergrowth freed with tiles on their way", true, "")
	b.free()
	hills.height = 6.0
	map.bake()


func run() -> void:
	make_map()
	await undergrowth()
	if "--undergrowth" in OS.get_cmdline_user_args(): # this case alone
		print("RESULT %s" % ("PASS" if fails == 0 else "FAIL %d" % fails))
		quit(1 if fails > 0 else 0)
		return
	var a := make_field(true)
	var at_once: Array = await walk(a)
	a.free()
	cam.position = STOPS[0]
	var b := make_field(false)
	var workers: Array = await walk(b)
	b.free()
	cam.position = STOPS[0]
	var c := make_field(false)
	var again: Array = await walk(c)

	var blades := 0
	for i in STOPS.size():
		var x: Dictionary = at_once[i].tiles
		var y: Dictionary = workers[i].tiles
		var names_x := x.keys()
		var names_y := y.keys()
		names_x.sort()
		names_y.sort()
		check("stop %d: the same tiles" % i, names_x == names_y and names_x.size() > 40, [names_x.size(), names_y.size()])
		var differ := PackedStringArray()
		for k in names_x:
			if y.has(k) and x[k] != y[k]:
				differ.append(k)
			blades += x[k][0]
		check("stop %d: the same blades in each" % i, differ.is_empty(), [differ.size(), differ.slice(0, 4)])
	check("blades compared", blades > 100000, blades)
	var filled := 0
	for k in at_once[0].tiles:
		for v in at_once[0].tiles[k][1]:
			if v != 0.0:
				filled += 1
				break
	check("their records were written", filled > 40, filled)
	for i in range(1, STOPS.size()):
		var w: Dictionary = workers[i]
		var both := 0
		var lost := 0
		for k in w.had:
			if w.tiles.has(k):
				both += 1
				lost += int(w.gone.has(k))
		check("stop %d: tiles of both ends shown all the way" % i, lost == 0, [w.had.size(), both, lost])
	var most := 0
	for i in STOPS.size():
		most = maxi(most, maxi(workers[i].updates, again[i].updates))
	check("every stop settles within %d updates" % SETTLE_MOST, most <= SETTLE_MOST, most)

	c.free()
	for kind in ["scar", "keep_out", "stones", "path"]:
		var make := Callable(self, kind)
		var x: Array = await change(true, make)
		var y: Array = await change(false, make)
		var old := 0
		var where := PackedStringArray()
		for i in x.size():
			for k in x[i]:
				if not y[i].has(k) or y[i][k] != x[i][k]:
					old += 1
					if where.size() < 6:
						where.append("%d:%s" % [i, k])
		check("%s: it changes the blades" % kind, x[0] != x[1] and x[0].size() > 40, x[0].size())
		check("%s that comes and goes with tiles on their way: tiles with other blades" % kind, old == 0, [old, where])

	# The map baked again and again while tiles are on their way: a bake replaces the arrays the workers read.
	var bakes := [0]
	map.baked.connect(func() -> void: bakes[0] += 1)
	cam.position = STOPS[0]
	c = make_field(false) # as the first two: what a field keeps of its last stops is part of its state
	var rebaked: Array = await walk(c, true)
	var wrong := 0
	for i in STOPS.size():
		for k in at_once[i].tiles:
			wrong += int(not rebaked[i].tiles.has(k) or rebaked[i].tiles[k] != at_once[i].tiles[k])
	check("the same blades with the map baked on the way", wrong == 0 and bakes[0] >= 10, [bakes[0], wrong])

	# Freed while tiles are on their way.
	cam.position = Vector3(-90, 30, -60)
	await process_frame
	await process_frame
	map.free()
	await process_frame
	check("the map freed with tiles on their way", true, "")
	make_map()
	c.data_map = c.get_path_to(map)
	await process_frame
	cam.position = Vector3(20, 30, -60)
	await process_frame
	await process_frame
	c.free()
	await process_frame
	check("the field freed with tiles on their way", true, "")
	print("RESULT %s" % ("PASS" if fails == 0 else "FAIL %d" % fails))
	quit(1 if fails > 0 else 0)
