# How long a level takes to show an edit: the world systems wired as in world.tscn, one edit at a time, timed from
# the edit until every system has settled, with the longest single frame (the freeze a designer feels).
# godot --headless --path docs/bench/editor --script iterate.gd -- [--size=1024] [--cell=16] [--gset=prop=value;...]
# The mountain ring's scale: --size=56000 --cell=128 (docs/ideas/steep-ranges.md).
extends SceneTree

var args := {}
var world: Node3D
var gen: TerrainGenerator3D
var land: Landscape3D
var dm: TerrainDataMap3D
var veg: VegetationField3D
var grass: GrassField3D
var rocks: RockField3D
var cam: Camera3D
var baked := 0
var generated := 0


func _log(s: String) -> void:
	print("[iterate] ", s)


func _species(mesh: Mesh, spacing: float, footprint: float) -> PlantSpecies:
	var sp := PlantSpecies.new()
	sp.meshes = [mesh]
	sp.spacing = spacing
	sp.footprint = footprint
	sp.density = 0.6
	return sp


func _initialize() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	world = Node3D.new()
	get_root().add_child(world)
	await process_frame
	var size := float(args.get("size", "1024"))
	gen = TerrainGenerator3D.new()
	gen.name = "Generator"
	gen.generate_on_ready = false # timed below
	gen.size = Vector2(size, size)
	gen.cell_size = float(args.get("cell", "16"))
	gen.seed = 7
	for kv in String(args.get("gset", "")).split(";", false):
		var p := kv.split("=", true, 1)
		gen.set(p[0], str_to_var(p[1]))
	world.add_child(gen)
	gen.generated.connect(func(): generated += 1)
	land = Landscape3D.new()
	land.material = TerrainMaterial3D.new()
	land.quick_look = 2 # as in the editor
	if args.has("pool"): # a small pool pages a small world (the quick look's path)
		land.height_pool_mb = float(args["pool"])
	world.add_child(land)
	land.source = land.get_path_to(gen)
	dm = TerrainDataMap3D.new()
	dm.size = minf(size, float(args.get("dm-size", "2048")))
	dm.resolution = 256
	dm.height_source = NodePath("../Generator") # before it enters the tree, as in a saved scene: it then follows the generator
	world.add_child(dm)
	dm.baked.connect(func(): baked += 1)
	var biome := Biome.new()
	biome.species = [_species(BoxMesh.new(), 9.0, 3.0), _species(SphereMesh.new(), 3.0, 0.8)]
	veg = VegetationField3D.new()
	veg.biome = biome
	veg.tile_size = 64.0
	veg.streaming = true # as the editor preview places it: round the view
	if args.get("veg", "1") == "1":
		world.add_child(veg)
	if veg.is_inside_tree(): veg.data_map = veg.get_path_to(dm)
	grass = GrassField3D.new()
	grass.radius = 30.0
	if args.get("grass", "1") == "1":
		world.add_child(grass)
	if grass.is_inside_tree(): grass.data_map = grass.get_path_to(dm)
	rocks = RockField3D.new()
	if args.get("rocks", "1") == "1":
		world.add_child(rocks)
	if rocks.is_inside_tree(): rocks.generator = rocks.get_path_to(gen)
	cam = Camera3D.new()
	world.add_child(cam)

	var c := Vector3.ZERO
	await _timed("open the level (generate, then everything builds)", func():
		gen.generate()
	)
	_log("  ground build %s ms (source %s, measure %s); paged %s" % [land.get_stats().get("build_msec"), land.get_stats().get("source_msec"), land.get_stats().get("measure_msec"), land.get_stats().get("paged")])
	_check_lattice()
	c.y = gen.get_height(c)
	cam.position = c + Vector3(0, 30, 40)
	cam.look_at(c)
	await _timed("camera moved: fields stream round it", func(): pass)

	# B: paint a clearing into the density mask (what the Paint Mask tool does on a stroke).
	var img := Image.create_empty(256, 256, false, Image.FORMAT_RGBA8)
	img.fill(Color(1, 1, 1, 1))
	veg.density_mask = ImageTexture.create_from_image(img)
	veg.density_mask_rect = Rect2(c.x - 128, c.z - 128, 256, 256)
	await _timed("density mask set", func(): pass)
	await _timed("paint stroke (8 m clearing)", func():
		for y in range(124, 133):
			for x in range(110, 146):
				img.set_pixel(x, y, Color(0, 0, 0, 1))
		veg.density_mask.update(img)
		veg.notify_density_mask_changed(Rect2(c.x - 18, c.z - 4, 36, 9))
	)

	# C: a keep-out box.
	var ex := WorldExclusion3D.new()
	await _timed("keep-out box added", func():
		world.add_child(ex)
		ex.global_position = c + Vector3(10, 0, 10)
	)
	await _timed("keep-out box moved 5 m", func():
		ex.global_position += Vector3(5, 0, 0)
	)

	# E: a sculpt stroke (a 3 m bump, 8 m wide), as the Paint Mask tool writes it.
	var layer := TerrainSculptLayer3D.new()
	var hm := Image.create_empty(128, 128, false, Image.FORMAT_RF)
	hm.fill(Color(0, 0, 0))
	layer.height_map_rect = Rect2(c.x - 64, c.z - 64, 128, 128)
	layer.height_map = ImageTexture.create_from_image(hm)
	await _timed("sculpt layer added", func(): gen.add_child(layer))
	await _timed("sculpt stroke (3 m bump, 8 m wide)", func():
		for y in range(60, 68):
			for x in range(60, 68):
				hm.set_pixel(x, y, Color(3.0, 0, 0))
		layer.height_map.update(hm)
		layer.notify_height_map_changed(Rect2(c.x - 4, c.z - 4, 8, 8))
	)
	_log("  touch-up stages (ms): %s; area %s; ground refresh %s ms (waiting %s) over %s chunks; relief maps %s ms; data map bake %s ms" % [gen.get_last_touch_up_stages(), gen.get_last_touch_up_rect(), land.get_stats().get("refresh_msec"), land.get_stats().get("refresh_wait_msec"), land.get_stats().get("refresh_chunks"), land.get_stats().get("relief_msec"), dm.get_bake_time_msec()])
	# The drawn ground follows the stroke: the landscape's height there is the generator's.
	var worst := 0.0
	for k in 25:
		var q := c + Vector3(-6 + (k % 5) * 3, 0, -6 + (k / 5) * 3)
		worst = maxf(worst, absf(land.get_height(q) - gen.get_height(q)))
	_log("  landscape against generator over the stroke: worst %.3f m (%s)" % [worst, "ok" if worst < 0.05 else "FAIL"])
	# The data map read again only over the stroke: the same as a full bake.
	var maps := []
	for ch in TerrainDataMap3D.CHANNEL_MAX:
		maps.append(dm.get_channel_image(ch).get_data())
	var partial_ms := dm.get_bake_time_msec()
	dm.bake()
	var differ := 0
	for ch in TerrainDataMap3D.CHANNEL_MAX:
		differ += 0 if dm.get_channel_image(ch).get_data() == maps[ch] else 1
	_log("  data map after the stroke against a full bake: %d of %d channels differ (%s); %.0f ms against %.0f ms" % [differ, TerrainDataMap3D.CHANNEL_MAX, "ok" if differ == 0 else "FAIL", partial_ms, dm.get_bake_time_msec()])

	# A: a generator setting, then Generate.
	await _timed("generator setting changed, Generate", func():
		gen.uplift = gen.uplift * 1.1
		gen.generate()
	)
	_check_lattice()
	_log("touch-up pass %.0f ms; ground build %s ms (source %s, measure %s); data map bakes %d, generated %d" % [gen.get_last_touch_up_msec(), land.get_stats().get("build_msec"), land.get_stats().get("source_msec"), land.get_stats().get("measure_msec"), baked, generated])
	quit()


# Everything drawn, the far ground perhaps still rough (Landscape3D reads its 4 m grid in full on workers).
func _looks_ready() -> bool:
	return (not veg.is_inside_tree() or veg.is_stream_idle()) and dm.is_baked() and not dm.is_bake_pending() and int(land.get_stats().get("chunks", 0)) > 0 and int(land.get_stats().get("rereads", 0)) == 0


# The drawn ground on its 4 m points is the generator's, everywhere (no block left rough): 400 points at random.
func _check_lattice() -> void:
	var r: Rect2 = gen.get_world_rect()
	var step := 4.0 * land.spacing
	var nxp := int(r.size.x / step)
	var nzp := int(r.size.y / step)
	var rng := RandomNumberGenerator.new()
	rng.seed = 3
	var worst := 0.0
	for k in 400:
		var p := Vector3(r.position.x + rng.randi_range(0, nxp) * step, 0, r.position.y + rng.randi_range(0, nzp) * step)
		worst = maxf(worst, absf(land.get_height(p) - gen.get_height(p)))
	_log("  landscape against generator on the 4 m points: worst %.3f m (%s)" % [worst, "ok" if worst < 0.01 else "FAIL"])
	# The tile gaps measured on workers: the same levels as measured all at once (the tree built again in full).
	var eye := Transform3D(Basis.looking_at(Vector3(1, -0.15, 0.4).normalized()), Vector3(r.position.x + r.size.x * 0.3, 2500.0, r.position.y + r.size.y * 0.4))
	var proj := Projection.create_perspective(70.0, 16.0 / 9.0, 1.0, 100000.0)
	land.update_lods(eye, proj, 1080.0)
	var a := land.get_drawn_triangles()
	land.lod_tree = false
	land.lod_tree = true
	land.update_lods(eye, proj, 1080.0)
	var b := land.get_drawn_triangles()
	_log("  tiles drawn against a tree measured in full: %d triangles, %s" % [a.size() / 3, "ok" if a == b else "FAIL"])


func _settled() -> bool:
	return _looks_ready() and int(land.get_stats().get("blocks_rough", 0)) == 0 and not land.get_stats().get("detail_estimate_pending", false) and int(land.get_stats().get("tiles_pending", 0)) == 0


# Runs the edit, then frames until every system settled for half a second (or 600 s).
func _timed(what: String, edit: Callable) -> void:
	var b0 := baked
	var g0 := generated
	var t0 := Time.get_ticks_usec()
	edit.call()
	var edit_ms := (Time.get_ticks_usec() - t0) / 1000.0
	var worst := edit_ms
	var calm := 0.0
	var last := Time.get_ticks_usec()
	var frames := 0
	var first := -1.0
	while calm < 0.5 and (Time.get_ticks_usec() - t0) < float(args.get("limit", "600")) * 1e6:
		await process_frame
		frames += 1
		var now := Time.get_ticks_usec()
		var dt := (now - last) / 1000.0
		last = now
		worst = maxf(worst, dt)
		if first < 0.0 and _looks_ready() and dt < 50.0:
			first = (now - t0) / 1000.0
		calm = calm + dt / 1000.0 if (_settled() and dt < 50.0) else 0.0
	var total := (Time.get_ticks_usec() - t0) / 1000.0 - 500.0
	if calm < 0.5:
		_log("  not settled: veg idle %s (busy %s), data map baked %s, chunks %s, rough blocks %s" % [veg.is_stream_idle(), veg.get_stream_stats().get("busy"), dm.is_baked(), land.get_stats().get("chunks", 0), land.get_stats().get("blocks_rough", 0)])
	_log("%-44s settled in %8.0f ms (first look %7.0f ms, in the call %7.0f ms, worst frame %7.0f ms, %d frames; bakes %d, generated %d)" % [what, total, first, edit_ms, worst, frames, baked - b0, generated - g0])
