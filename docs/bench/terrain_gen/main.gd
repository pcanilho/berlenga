# TerrainGenerator3D bench and checks: a 4 km world with one mountain range along a curve, noise breaking it up,
# outlets on every edge.
#   godot --headless --path docs/bench/terrain_gen -- --test             checks (HeightMapShape3D ground)
#   godot --headless --path docs/bench/terrain_gen -- --test --terrain3d same on Terrain3D (addon installed)
#   godot --headless --path docs/bench/terrain_gen -- --time             generation time at 256, 512, 1024 cells
#   godot --path docs/bench/terrain_gen --rendering-driver vulkan -- --out=view.png [--raster] [--spp=16] [--close]
#       [--cell=8 --res=513] [--view-res=1024] [--no-detail] [--crest=1] [--tiles[=2]] [--mdetail=4]
#       [--coast [--focus=lake|coast] [--dist=520]]   an island with lakes, its sea, lakes and rivers built
#   godot --headless --path docs/bench/terrain_gen -- --coast --geology=map.png  island map, lakes and rivers listed
#   godot --headless --path docs/bench/terrain_gen -- --map=map.png      shaded relief with rivers
#   godot --headless --path docs/bench/terrain_gen -- --soil [--uplift=6]  soil and rock by slope above the valley floors
#   godot --headless --path docs/bench/terrain_gen -- [--coast] --runoff[=out.csv] [--jan=-4 --jul=15 --precip=1100
#       --season=0 --peak=0]  rivers fed by rain and snowmelt: monthly discharge, snow by height, cost
#   godot --headless --path docs/bench/terrain_gen -- --strata --geology=map.png [--profiles=rivers.csv]  layered rock:
#       waterfalls listed, river long profiles (x, z, height, hardness, log area); view: --strata --focus=fall --close
#   godot --headless --path docs/bench/terrain_gen -- --compare=prefix [--cell=8] [--refine=40]  coarse-to-fine
#       against single-level: time, height percentiles, slopes, drainage density; relief maps prefix_{one,multi}.png
#   godot --headless --path docs/bench/terrain_gen -- --landscape-test [--spacing=16 --quads=16]  Landscape3D checks only
#       (watertight edges at every level, neighbours one level apart, no rebuilds while turning); view: --landscape[=1]
#       draws the ground as a Landscape3D at that spacing instead of one 4 m (2 m close) mesh; --focus=ground
#       [--x --z --eye=3] stands on a flank
#   godot --headless --path docs/bench/terrain_gen -- [--coast] --climate=map.png  climate maps (temperature,
#       precipitation, winter sun, snow share) of the generated world [--wind=270] [--view: taller range]
extends Node3D

const WORLD := 4096.0
var args := {}
var checks := 0
var failures := 0
var gen: TerrainGenerator3D
var ground_shape: CollisionShape3D
var ground_mesh: MeshInstance3D
var terrain: Node3D
var deformer: TerrainDeformer3D
var landscape: Landscape3D


func check(ok: bool, what: String) -> void:
	checks += 1
	if not ok:
		failures += 1
	print(("ok   " if ok else "FAIL ") + what)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	if args.has("time"):
		_time()
		get_tree().quit()
		return
	if args.has("measured"):
		# --measured: the generator's and the landscape's physical defaults against measured ranges (the sources are in
		# docs/ideas/terrain-parameters.md). A value with no measured source is listed there, not checked here.
		_measured_checks()
		print("%d checks, %d failed" % [checks, failures])
		print("PASS" if failures == 0 else "FAIL")
		get_tree().quit(1 if failures else 0)
		return
	if args.has("cache-budget"):
		# --cache-budget: the world cache within its cap (BERLENGA_WORLD_CACHE_MB, here 4) in a scratch folder: every
		# folder of pieces at most its 1/256 share, or down to the one piece just stored, and pieces evicted.
		var dir := OS.get_cache_dir().path_join("berlenga_cache_budget_bench")
		_rm_tree(dir)
		ProjectSettings.set_setting("world/cache/enabled", true)
		ProjectSettings.set_setting("world/cache/path", dir)
		OS.set_environment("BERLENGA_WORLD_CACHE_MB", "4")
		_build_generator(float(args.get("cell", "16")))
		gen.tile_erosion_enabled = true
		gen.cache_stages = true
		for i in 3:
			gen.seed = 50 + i
			gen.generate()
		var st: Dictionary = TerrainGenerator3D.get_world_cache_stats()
		print("world cache: %s" % str(st))
		check(int(st["budget_mb"]) == 4, "cache cap read from BERLENGA_WORLD_CACHE_MB")
		check(int(st["evicted"]) > 0, "pieces evicted over the cap (%d of %d stored)" % [st["evicted"], st["stored"]])
		var share := 4 * 1024 * 1024 / 256
		var over := 0
		var total := 0
		var largest := 0
		var folders := 0
		for sd in DirAccess.get_directories_at(dir):
			var bytes := 0
			var n := 0
			for f in DirAccess.get_files_at(dir.path_join(sd)):
				var fa := FileAccess.open(dir.path_join(sd).path_join(f), FileAccess.READ)
				if fa:
					bytes += fa.get_length()
					largest = maxi(largest, fa.get_length())
					n += 1
			total += bytes
			folders += 1 if n > 0 else 0
			if bytes > share and n > 1:
				over += 1
		check(over == 0, "every folder within its share or one piece (%d over, %.1f MB in all)" % [over, total / 1048576.0])
		# So the whole cache is held to its cap plus at most one piece a folder (a cap under 256 pieces' worth is not
		# held exactly; the default 4096 MB is 16 MB a folder).
		check(total <= share * 256 + folders * largest, "cache within its cap plus one piece a folder")
		_rm_tree(dir)
		print("%d checks, %d failed" % [checks, failures])
		print("PASS" if failures == 0 else "FAIL")
		get_tree().quit(1 if failures else 0)
		return
	if args.has("spectrum"):
		_build_generator(float(args.get("cell", "16")))
		await _spectrum()
		get_tree().quit(1 if failures else 0)
		return
	if args.has("terrain3d") and not ClassDB.class_exists("Terrain3D"):
		print("SKIP: Terrain3D is not installed in this project (addons/terrain_3d).")
		get_tree().quit(0)
		return
	_build_generator(float(args.get("cell", "16")))
	if args.has("coast"):
		_coast_setup()
	if args.has("terrain3d"):
		_build_terrain3d()
	else:
		_build_height_map(int(args.get("res", "257")))
	if args.has("test"):
		await _run_checks()
		print("%d checks, %d failed" % [checks, failures])
		print("PASS" if failures == 0 else "FAIL")
		get_tree().quit(1 if failures else 0)
	elif args.has("lips"):
		# --lips: TerrainGenerator3D.get_ledge_lips over the world (cliff ledges at --ledges m, 16; --max-height, 1500 m): count, time, and
		# the bench above each lip flatter than the riser under it.
		gen.cliff_ledge_spacing = float(args.get("ledges", "16"))
		gen.max_height = float(args.get("max-height", "1500")) # steep faces to hold ledges
		gen.cliff_ledge_armour = float(args.get("armour", str(gen.cliff_ledge_armour))) # --armour=k: caprock armour (0: gullies kept)
		gen.generate()
		var r: Rect2 = gen.get_world_rect()
		var t := Time.get_ticks_usec()
		var lips: Array = gen.get_ledge_lips(r, 2.0)
		print("lips: %d in %.0f ms" % [lips.size(), (Time.get_ticks_usec() - t) / 1000.0])
		var flatter := 0
		var buckets := [0, 0, 0, 0, 0, 0, 0, 0] # by hardness x weight quarter: lips, flatter
		for l in lips:
			var p: Vector3 = l["position"]
			var o: Vector3 = l["out"]
			var bench: float = (gen.get_height(p - o * 0.75) - p.y) / 0.75 # rise going in, over the bench
			var riser: float = (p.y - gen.get_height(p + o * 0.75)) / 0.75 # drop going out, down the riser
			var sb := int(clampf(float(l["hardness"]) * float(l["weight"]) * 4.0, 0.0, 3.0))
			buckets[sb * 2] += 1
			if bench < riser:
				flatter += 1
				buckets[sb * 2 + 1] += 1
		print("by strength quarter (lips, bench flatter): ", buckets)
		# Level along the lip: the ground's fall over a metre along the lip (out turned a quarter), and runs: lips
		# chained to a neighbour within 3 m at the same height (0.5 m), as the rock slabs seat them.
		var steep_along := 0
		var cells := {}
		for k in lips.size():
			var p: Vector3 = lips[k]["position"]
			var o: Vector3 = lips[k]["out"]
			var tg := Vector3(-o.z, 0.0, o.x)
			if absf(gen.get_height(p + tg) - gen.get_height(p - tg)) * 0.5 > 1.0:
				steep_along += 1
			var key := Vector2i(floori(p.x / 3.0), floori(p.z / 3.0))
			if not cells.has(key):
				cells[key] = []
			cells[key].append(k)
		var seen := PackedByteArray()
		seen.resize(lips.size())
		var runs: Array[int] = []
		for k in lips.size():
			if seen[k]:
				continue
			seen[k] = 1
			var stack := [k]
			var n := 0
			while not stack.is_empty():
				var a: int = stack.pop_back()
				n += 1
				var pa: Vector3 = lips[a]["position"]
				var ka := Vector2i(floori(pa.x / 3.0), floori(pa.z / 3.0))
				for dz in range(-1, 2):
					for dx in range(-1, 2):
						for b in cells.get(ka + Vector2i(dx, dz), []):
							if seen[b]:
								continue
							var pb: Vector3 = lips[b]["position"]
							if Vector2(pb.x - pa.x, pb.z - pa.z).length() < 3.0 and absf(pb.y - pa.y) < 0.5:
								seen[b] = 1
								stack.append(b)
			runs.append(n)
		runs.sort()
		var long_runs := 0
		var in_long := 0
		for n in runs:
			if n >= 8:
				long_runs += 1
				in_long += n
		print("along the lip: %d of %d fall over 1 m per m; runs %d, median %d, max %d, %d runs of 8+ holding %d lips" % [steep_along, lips.size(), runs.size(), runs[runs.size() / 2] if runs.size() > 0 else 0, runs.back() if runs.size() > 0 else 0, long_runs, in_long])
		check(lips.size() > 0, "lips found")
		check(lips.is_empty() or flatter > lips.size() * 0.95, "bench flatter than riser at %d of %d lips" % [flatter, lips.size()])
		for i in range(0, lips.size(), maxi(1, lips.size() / 6)):
			print("  ", lips[i])
		get_tree().quit()
	elif args.has("sample-prof"):
		gen.generate()
		var r: Rect2 = gen.get_world_rect()
		for k in ["all", "oct1", "oct2", "no_tile", "no_crest", "no_detail"]:
			if k == "oct1":
				gen.detail_octaves = 1
			if k == "oct2":
				gen.detail_octaves = 2
			if k == "no_tile":
				gen.tile_erosion_enabled = false
			if k == "no_crest":
				gen.detail_crest = 0.0
			if k == "no_detail":
				gen.detail_enabled = false
			var t := Time.get_ticks_usec()
			gen.sample_heights(r.position, 1.0, Vector2i(2048, 1024))
			print("%s: %.0f ns/point" % [k, (Time.get_ticks_usec() - t) * 1000.0 / (2048 * 1024)])
		get_tree().quit()
	elif args.has("deposition-time"):
		# Deposition cost: generate time and Gauss-Seidel passes, rising world and still ground. --save=prefix writes
		# the heights (EXR) to compare runs.
		for still in [false, true]:
			gen.base_uplift = 0.0 if still else 0.1
			for g in [0.0, 0.5, 1.0]:
				gen.deposition = g
				gen.generate()
				var r := _valley_report()
				print("     %s G %.1f: %.0f ms, %d deposition passes" % ["still" if still else "rising", g, r["msec"], gen.get_last_deposition_passes()])
				if args.has("save"):
					gen.get_height_image().save_exr("%s_%s_%.1f.exr" % [args["save"], "still" if still else "rising", g])
		get_tree().quit()
	elif args.has("landscape-time"):
		await _landscape_time()
		get_tree().quit()
	elif args.has("walk-gap"):
		gen.generate()
		await _walk_gap()
		get_tree().quit()
	elif args.has("landscape-test"):
		gen.generate()
		_landscape_checks()
		await _landscape_collision_checks()
		print("%d checks, %d failed" % [checks, failures])
		print("PASS" if failures == 0 else "FAIL")
		get_tree().quit(1 if failures else 0)
	elif args.has("valleys"):
		if args.has("view"):
			gen.uplift = 6.0
			gen.range_width = 1300.0
		gen.generate()
		_valley_report()
		if args["valleys"] != "1":
			_save_map(args["valleys"])
		get_tree().quit()
	elif args.has("runoff"):
		_runoff_report()
		get_tree().quit()
	elif args.has("geology"):
		if args.has("view"):
			gen.uplift = 6.0
			gen.range_width = 1300.0
		gen.generate()
		_save_geology(args["geology"])
		_print_water()
		if gen.strata_enabled or args.has("profiles"):
			_print_waterfalls()
		if args.has("dump"):
			var fd := FileAccess.open(args["dump"], FileAccess.WRITE)
			fd.store_buffer(gen.get_height_image().get_data())
			fd.close()
		get_tree().quit()
	elif args.has("soil"):
		if args.has("uplift"):
			gen.uplift = float(args["uplift"])
		gen.generate()
		_soil_histogram()
		get_tree().quit()
	elif args.has("compare"):
		await _compare(args["compare"])
		get_tree().quit()
	elif args.has("climate"):
		if args.has("view"):
			gen.uplift = 6.0
			gen.range_width = 1300.0
		gen.generate()
		await _save_climate(args["climate"])
		get_tree().quit()
	elif args.has("map"):
		gen.generate()
		_save_map(args["map"])
		get_tree().quit()
	elif args.has("out"):
		# A wider, faster-rising range than the checks use, for a mountain view (the island keeps the checks' gentler
		# land, where valleys hold larger lakes).
		if not args.has("coast"):
			gen.uplift = 6.0
			gen.range_width = 1300.0
		gen.detail_enabled = not args.has("no-detail")
		if args.has("crest"):
			gen.detail_crest = float(args["crest"])
		if args.has("tiles"):
			gen.tile_erosion_enabled = true
			gen.tile_erosion_spacing = float(args["tiles"]) if args["tiles"] != "1" else 2.0
		gen.bake()
		_build_view()
		if landscape:
			# Exact for the capture: what the view needs read in full and its meshes built before the frames.
			await get_tree().process_frame
			landscape.update_lods_from_camera()
		var raster := args.has("raster")
		for i in (6 if raster else 12):
			await RenderingServer.frame_post_draw
		if landscape:
			print("landscape ", landscape.get_stats())
		get_viewport().get_texture().get_image().save_png(args["out"])
		print("saved ", args["out"])
		get_tree().quit()


func _build_generator(cell: float) -> void:
	# A range curving across the world, a lower spur, and noise that breaks the uplift into massifs.
	var path := Path3D.new()
	path.name = "Range"
	var curve := Curve3D.new()
	curve.add_point(Vector3(-1900, 0, 700), Vector3.ZERO, Vector3(600, 0, -200))
	curve.add_point(Vector3(-300, 0, 100), Vector3(-500, 0, 100), Vector3(500, 0, -100))
	curve.add_point(Vector3(1900, 0, -600), Vector3(-600, 0, 0))
	path.curve = curve
	add_child(path)
	var spur := Path3D.new()
	spur.name = "Spur"
	var c2 := Curve3D.new()
	c2.add_point(Vector3(-200, 0, 150))
	c2.add_point(Vector3(300, 0, 1500))
	spur.curve = c2
	spur.set_meta("width", 500.0)
	spur.set_meta("uplift", 0.6)
	add_child(spur)
	var noise := FastNoiseLite.new()
	noise.seed = 7
	noise.frequency = 1.0 / 1500.0
	noise.fractal_octaves = 3
	gen = TerrainGenerator3D.new()
	gen.generate_on_ready = false # this bench generates itself, with its own settings
	gen.cache_stages = false # timed: every run in full (_stage_cache_checks turns it on)
	gen.name = "Generator"
	# Heavy generator options are on by default; this bench keeps its own fast choices.
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.strata_enabled = false
	gen.guide_preview = false
	gen.dunes_enabled = false
	gen.deposition = 0.0
	gen.moraine_age = 0.0
	gen.scree_age = 0.0
	gen.meander_age = 0.0
	gen.outwash_age = 0.0
	gen.size = Vector2(WORLD, WORLD)
	gen.cell_size = cell
	gen.seed = int(args.get("seed", "1"))
	gen.uplift_noise = noise
	if args.has("levels"):
		gen.coarse_levels = int(args["levels"])
	if args.has("refine"):
		gen.refine_steps = int(args["refine"])
	if args.has("climate-rivers"):
		gen.climate_recipe = _runoff_recipe()
		gen.river_month = int(args.get("month", "-1"))
	if args.has("strata"):
		gen.strata_enabled = true
	if args.has("deposition"):
		gen.deposition = float(args["deposition"])
	for a in args:
		if a.begins_with("strata_"):
			gen.set(a, str_to_var(args[a]))
	add_child(gen)
	gen.ranges = [gen.get_path_to(path), gen.get_path_to(spur)]


func _coast_setup() -> void:
	# An island: sea on every edge, the land draining only to it, and three lakes behind natural dams.
	gen.ocean_edges = 15
	gen.outlet_edges = 0
	gen.lake_count = int(args.get("lakes", "3"))
	gen.lake_depth = 25.0
	for a in args:
		if a.begins_with("gen."):
			gen.set(a.substr(4), str_to_var(args[a]))


func _print_water() -> void:
	print("generate %.0f ms (coast, lakes and routing %.1f ms), sea %s, %d lakes" % [gen.get_last_generate_msec(), gen.get_last_water_msec(), gen.has_sea_result(), gen.get_lake_result_count()])
	for l in gen.get_lake_results():
		print("  lake level %.1f depth %.1f area %.0f m2 catchment %.2f km2 %s" % [l["level"], l["depth"], l["area"], l["catchment"] / 1.0e6, "endorheic" if l["endorheic"] else "outflow"])
	var ends := {}
	for r in gen.get_rivers(5.0e5):
		ends[r["ends_in"]] = ends.get(r["ends_in"], 0) + 1
		if r["from_lake"] >= 0 or r["lake"] >= 0:
			print("  river from lake %d to %s %d, %.2f m3/s, %d points" % [r["from_lake"], r["ends_in"], r["lake"], r["discharge"], r["points"].size()])
	print("  rivers end in: ", ends)
	if args.has("probe-x"):
		var z := float(args["probe-z"])
		for k in 60:
			var x := float(args["probe-x"]) + k * 8.0
			var q := Vector3(x, 0, z)
			print("  x %.0f base %.2f ground %.2f water %s" % [x, gen.get_base_height(q), gen.get_height(q), str(gen.get_water_level(q))])


func _build_height_map(res: int) -> void:
	var shape := HeightMapShape3D.new()
	shape.map_width = res
	shape.map_depth = res
	var body := StaticBody3D.new()
	add_child(body)
	ground_shape = CollisionShape3D.new()
	ground_shape.shape = shape
	var spacing := WORLD / (res - 1)
	ground_shape.scale = Vector3(spacing, 1.0, spacing)
	body.add_child(ground_shape)
	ground_mesh = MeshInstance3D.new()
	ground_mesh.mesh = ArrayMesh.new()
	add_child(ground_mesh)
	deformer = TerrainDeformer3D.new()
	deformer.auto_apply = false
	add_child(deformer)
	deformer.terrain = deformer.get_path_to(ground_shape)
	deformer.ground_mesh = deformer.get_path_to(ground_mesh)
	gen.deformer = gen.get_path_to(deformer)


func _build_terrain3d() -> void:
	terrain = ClassDB.instantiate("Terrain3D")
	terrain.set("region_size", 1024)
	terrain.set("vertex_spacing", 4.0)
	add_child(terrain)
	deformer = TerrainDeformer3D.new()
	deformer.auto_apply = false
	add_child(deformer)
	deformer.terrain = deformer.get_path_to(terrain)
	gen.deformer = gen.get_path_to(deformer)


func _hash(img: Image) -> int:
	return hash(img.get_data())


# The erosion run and the falls from the world cache: Generate with them cached (with strata, so the rock's state goes
# through the cache too) gives the same ground, falls and spray as a full run, and in less time.
func _stage_cache_checks() -> void:
	if not ProjectSettings.get_setting("world/cache/enabled", true):
		return
	var levels0: int = gen.coarse_levels
	var strata0: bool = gen.strata_enabled
	gen.coarse_levels = 2 # a V-cycle (the run cached is the fine level's)
	gen.strata_enabled = true
	gen.seed += 1000
	gen.generate()
	var full := [_hash(gen.get_height_image()), hash(var_to_str(gen.get_waterfalls())), _hash(gen.get_spray_image())]
	var t_full: float = gen.get_last_generate_msec()
	gen.cache_stages = true
	gen.generate() # stored (or already there from an earlier run of this bench)
	gen.generate()
	var cached := [_hash(gen.get_height_image()), hash(var_to_str(gen.get_waterfalls())), _hash(gen.get_spray_image())]
	check(full == cached, "stage cache: the same ground, falls and spray as a full run")
	check(gen.get_last_generate_msec() < t_full, "stage cache: in less time (%.0f against %.0f ms)" % [gen.get_last_generate_msec(), t_full])
	gen.seed -= 1000
	gen.cache_stages = false
	gen.coarse_levels = levels0
	gen.strata_enabled = strata0
	gen.generate()



func _plain_checks() -> void:
	# A coastal plain (TerrainGuide3D.plain_width): low land at plain_height over the sea behind the beach, where the
	# same run without it has hills. Measured strandplains lie 0.5 to 3.5 m above sea level (Nooren et al. 2017).
	var mk := func(plain: float) -> TerrainGenerator3D:
		var g := TerrainGenerator3D.new()
		g.size = Vector2(1024, 1024)
		g.cell_size = 16.0
		g.generate_on_ready = false
		g.water_on_ready = false
		g.outlet_edges = 0
		g.ocean_edges = 0 # the guide's sea only: its shore stays by its line
		g.dunes_enabled = false # the plain itself (a foredune grows on it)
		g.base_uplift = 0.6
		g.tile_erosion_enabled = false
		var c := TerrainGuide3D.new()
		c.mode = TerrainGuide3D.MODE_COAST
		c.beach_width = 60.0
		c.plain_width = plain
		var cc := Curve3D.new()
		cc.add_point(Vector3(600, 0, 300))
		cc.add_point(Vector3(-600, 0, 300))
		c.curve = cc
		g.add_child(c)
		add_child(g)
		g.generate()
		return g
	var bare: TerrainGenerator3D = mk.call(0.0)
	var flat: TerrainGenerator3D = mk.call(250.0)
	var worst := 0.0
	var hills := 0.0
	var n := 0
	for x in range(-400, 401, 40):
		# The shore: the first dry point coming in from the sea.
		var shore := 500.0
		while shore > -500.0 and flat.get_water_depth(Vector3(x, 0, shore)) > 0.0:
			shore -= 4.0
		for d in range(70, 240, 20): # inside the plain (beach 60 m, plain 250 m), clear of a cove's bluff
			var q := Vector3(x, 0, shore - d)
			worst = maxf(worst, flat.get_height(q) - flat.get_sea_level())
			hills += bare.get_height(q) - bare.get_sea_level()
			n += 1
	check(worst < 2.0 + 0.002 * 300.0 + 1.5 and hills / n > 10.0, "a coastal plain lies low behind the beach (highest %.1f m over the sea; %.0f m mean without it)" % [worst, hills / n])
	bare.queue_free()
	flat.queue_free()


func _slack_checks() -> void:
	# Dune slacks (dune_slacks): the rain-fed water table under the belt (Dupuit mound, Kenfig sand K 9.16 m/day) stops
	# deflation. Behind a 250 m plain 2 m over the sea the mound would rise some 3 m, so the table meets the plain's
	# ground and the bare plain is a slack: summer table 0.35 m down (Kenfig: +25 cm winter to -45 cm summer), within
	# the slack plants' 0.1 to 0.6 m. Off, there is no table.
	var mk := func(slacks: bool) -> TerrainGenerator3D:
		var g := TerrainGenerator3D.new()
		g.size = Vector2(1024, 1024)
		g.cell_size = 16.0
		g.generate_on_ready = false
		g.water_on_ready = false
		g.outlet_edges = 0
		g.ocean_edges = 0
		g.dune_steps = 300
		g.dune_slacks = slacks
		g.base_uplift = 0.6
		g.tile_erosion_enabled = false
		var c := TerrainGuide3D.new()
		c.mode = TerrainGuide3D.MODE_COAST
		c.beach_width = 60.0
		c.plain_width = 250.0
		var cc := Curve3D.new()
		cc.add_point(Vector3(600, 0, 300))
		cc.add_point(Vector3(-600, 0, 300))
		c.curve = cc
		g.add_child(c)
		add_child(g)
		g.generate()
		return g
	var wet: TerrainGenerator3D = mk.call(true)
	var slack := 0
	var bare := 0
	var above := 0
	for x in range(-400, 401, 40):
		var shore := 500.0
		while shore > -500.0 and wet.get_water_depth(Vector3(x, 0, shore)) > 0.0:
			shore -= 4.0
		for d in range(70, 240, 20):
			var q := Vector3(x, 0, shore - d)
			var depth := wet.get_water_table_depth_at(q)
			if is_nan(depth) or wet.get_dune_height(q) > 0.05:
				continue
			bare += 1
			if depth >= 0.1 and depth <= 0.6:
				slack += 1
			if depth < 0.3:
				above += 1
	check(bare > 20 and slack > bare * 0.8 and above < bare * 0.1, "a water table under a low plain makes dune slacks: %d of %d bare plain points 0.1 to 0.6 m over the summer table, %d nearer" % [slack, bare, above])
	wet.queue_free()
	var dry: TerrainGenerator3D = mk.call(false)
	check(is_nan(dry.get_water_table_depth_at(Vector3(0, 0, 150))), "no water table with dune_slacks off")
	dry.queue_free()


func _import_checks() -> void:
	# An imported relief (base_height_map): a small eroded run's grid saved as EXR (metres) and as a 16-bit PNG, read
	# back as the relief. With the history-dependent passes off (strata lie by uplift history; scree, meanders and
	# outwash would run twice), the EXR comes back exactly and its ground, drainage, soil and rivers match the run's.
	var mk := func(path: String, rng: Vector2) -> TerrainGenerator3D:
		var g := TerrainGenerator3D.new()
		g.size = Vector2(1024, 1024)
		g.cell_size = 16.0
		g.generate_on_ready = false
		g.water_on_ready = false
		g.outlet_edges = 8
		g.ocean_edges = 0
		g.base_uplift = 0.6
		g.strata_enabled = false
		g.tile_erosion_enabled = false
		g.scree_age = 0.0
		g.meander_age = 0.0
		g.outwash_age = 0.0
		g.moraine_age = 0.0
		g.glacial_enabled = false
		if path != "":
			g.base_height_map = path
			g.base_height_range = rng
		add_child(g)
		g.generate()
		return g
	var ref: TerrainGenerator3D = mk.call("", Vector2())
	var img: Image = ref.get_height_image()
	var exr := OS.get_user_data_dir().path_join("import_check.exr")
	img.save_exr(exr, true)
	# The 16-bit PNG, written by hand (Godot writes 8-bit only).
	var lo := 1e9
	var hi := -1e9
	for y in img.get_height():
		for x in img.get_width():
			lo = minf(lo, img.get_pixel(x, y).r)
			hi = maxf(hi, img.get_pixel(x, y).r)
	var w := img.get_width()
	var raw := PackedByteArray()
	for y in img.get_height():
		raw.append(0)
		for x in w:
			var q := int(round((img.get_pixel(x, y).r - lo) / (hi - lo) * 65535.0))
			raw.append(q >> 8)
			raw.append(q & 255)
	var png := OS.get_user_data_dir().path_join("import_check.png")
	var f := FileAccess.open(png, FileAccess.WRITE)
	f.store_buffer(PackedByteArray([137, 80, 78, 71, 13, 10, 26, 10]))
	var chunk := func(t: String, body: PackedByteArray) -> void:
		var tb := t.to_ascii_buffer() + body
		f.big_endian = true
		f.store_32(body.size())
		f.store_buffer(tb)
		f.store_32(_crc32(tb))
	var be := func(v: int) -> PackedByteArray: return PackedByteArray([(v >> 24) & 255, (v >> 16) & 255, (v >> 8) & 255, v & 255])
	var ihdr: PackedByteArray = be.call(w) + be.call(img.get_height()) + PackedByteArray([16, 0, 0, 0, 0]) # 16-bit grey
	chunk.call("IHDR", ihdr)
	chunk.call("IDAT", raw.compress(FileAccess.COMPRESSION_DEFLATE))
	chunk.call("IEND", PackedByteArray())
	f.close()
	var worst := [0.0, 0.0]
	var fine := [0.0, 0.0]
	var dworst := 0.0
	var soil := 0.0
	var rivers := []
	var holder := Node3D.new()
	add_child(holder)
	for k in 2:
		var g: TerrainGenerator3D = mk.call(exr if k == 0 else png, Vector2(0, 1) if k == 0 else Vector2(lo, hi))
		for z in range(-480, 481, 40):
			for x in range(-480, 481, 40):
				var q := Vector3(x, 0, z)
				# The grid: the ground's erosion detail differs by design (an imported map takes only the octaves
				# finer than it holds, while the run's own ground took all of them).
				worst[k] = maxf(worst[k], absf(g.get_base_height(q) - ref.get_base_height(q)))
				if k == 0:
					fine[0] += pow(g.get_height(q) - g.get_base_height(q), 2.0)
					fine[1] += pow(ref.get_height(q) - ref.get_base_height(q), 2.0)
				if k == 0:
					var da: float = ref.get_drainage_area(q)
					if da > 1e5:
						dworst = maxf(dworst, absf(g.get_drainage_area(q) - da) / da)
					soil = maxf(soil, absf(g.get_soil_depth(q) - ref.get_soil_depth(q)))
		if k == 0:
			rivers = [g.build_river_paths(holder, 1e5).size(), ref.build_river_paths(holder, 1e5).size()]
		g.queue_free()
	holder.queue_free()
	var step := (hi - lo) / 65535.0
	check(worst[0] < 0.01 and dworst < 0.01 and soil < 0.01 and rivers[0] == rivers[1] and rivers[0] > 0, "an imported EXR relief reads as the run it came from (grid %.3f m, drainage %.1f%%, soil %.3f m, rivers %d of %d)" % [worst[0], 100.0 * dworst, soil, rivers[0], rivers[1]])
	check(worst[1] < 0.5, "a 16-bit PNG relief keeps full precision (grid within %.3f m; one level is %.4f m)" % [worst[1], step])
	# The map holds every wavelength down to two cells: the detail adds only the finer octaves, so it is a fraction of
	# the run's own (a second set of gullies on measured slopes drew a comb of ribs).
	check(fine[0] < 0.5 * fine[1] and fine[1] > 0.0, "an imported relief's detail adds only what the map cannot hold (rms %.2f m against the run's %.2f m)" % [sqrt(fine[0] / 625.0), sqrt(fine[1] / 625.0)])
	var bad := TerrainGenerator3D.new()
	bad.generate_on_ready = false
	bad.water_on_ready = false
	bad.base_height_map = "res://no_such_map.png"
	add_child(bad)
	var ok := bad.generate()
	check(not ok and bad.get_base_height_error() != "", "a missing base_height_map fails with its reason (%s)" % bad.get_base_height_error())
	bad.queue_free()
	ref.queue_free()


func _crc32(b: PackedByteArray) -> int:
	var c := 0xffffffff
	for v in b:
		c ^= v
		for k in 8:
			c = (c >> 1) ^ (0xedb88320 if (c & 1) else 0)
	return c ^ 0xffffffff

func _nest_checks() -> void:
	# Nest (nest_parent): a finer run over part of the world, the world's heights read it there and meet it at its
	# edges; outside it nothing changes.
	var c := gen.cell_size
	var side := c * 32.0
	var centre := Vector3(-300, 0, 100)
	var r := Rect2(centre.x - side * 0.5, centre.z - side * 0.5, side, side)
	var outside := PackedVector3Array()
	var before := PackedFloat32Array()
	for i in 200:
		var q := Vector3(-1990.0 + fmod(i * 137.31, 3980.0), 0, -1990.0 + fmod(i * 291.73, 3980.0))
		if not r.grow(1.0).has_point(Vector2(q.x, q.z)):
			outside.append(q)
			before.append(gen.get_height(q))
	var nest: TerrainGenerator3D = gen.duplicate()
	nest.name = "Nest"
	nest.size = Vector2(side, side)
	nest.position = centre
	nest.cell_size = c * 0.25
	add_child(nest)
	nest.nest_parent = nest.get_path_to(gen)
	var t := Time.get_ticks_msec()
	check(nest.generate() and nest.is_nested() and gen.get_nest_count() == 1, "a nest generates in the world (%d ms, %d steps on %s)" % [Time.get_ticks_msec() - t, nest.get_last_steps(), str(nest.get_grid_size())])
	var same_out := true
	for i in outside.size():
		same_out = same_out and gen.get_height(outside[i]) == before[i]
	var inside_same := true
	var inside_diff := 0.0
	for k in 50:
		var q := Vector3(centre.x - side * 0.25 + fmod(k * 37.7, side * 0.5), 0, centre.z - side * 0.25 + fmod(k * 71.3, side * 0.5))
		inside_same = inside_same and gen.get_height(q) == nest.get_height(q)
		inside_diff = maxf(inside_diff, absf(nest.get_height(q) - nest.get_base_height(q)))
	check(same_out and inside_same, "the world reads the nest inside it and itself outside")
	# Across the edge: steps between 1 m samples on lines crossing it, against the world's own steepest step there.
	var worst := 0.0
	for k in 16:
		var z := r.position.y + side * (k + 0.5) / 16.0
		var prev := gen.get_height(Vector3(r.position.x - 4.0, 0, z))
		for j in range(-3, 40):
			var h := gen.get_height(Vector3(r.position.x + j, 0, z))
			worst = maxf(worst, absf(h - prev))
			prev = h
	check(worst < c, "the ground meets the nest without a step (largest 1 m step %.2f m)" % worst)
	var h1 := nest.sample_heights(Vector2(r.position.x, r.position.y), 3.0, Vector2i(64, 64)).get_data()
	nest.generate()
	check(nest.sample_heights(Vector2(r.position.x, r.position.y), 3.0, Vector2i(64, 64)).get_data() == h1, "a nest is deterministic")
	gen.generate()
	check(gen.get_nest_count() == 0 and not nest.is_nested(), "making the world again lets go of its nests")
	nest.queue_free()


func _run_checks() -> void:
	# Determinism: same settings and seed give the same bytes; another seed changes them.
	check(gen.generate(), "generate() runs")
	var g := gen.get_grid_size()
	print("     grid %dx%d, %d steps, %.0f ms, last step change %.2f m" % [g.x, g.y, gen.get_last_steps(), gen.get_last_generate_msec(), gen.get_last_change()])
	var h1 := gen.get_height_image()
	var first := _hash(h1)
	gen.generate()
	check(_hash(gen.get_height_image()) == first, "same seed gives the same terrain")
	gen.seed = 2
	gen.generate()
	check(_hash(gen.get_height_image()) != first, "another seed gives another terrain")
	gen.seed = int(args.get("seed", "1"))
	gen.generate()
	_nest_checks()

	# Shape: mountains along the range, low ground away from it, outlets at sea level.
	var hmax := -INF
	var w := g.x
	for z in g.y:
		for x in g.x:
			hmax = maxf(hmax, h1.get_pixel(x, z).r)
	var on_range := gen.get_height(Vector3(-300, 0, 100))
	var far := gen.get_height(Vector3(1600, 0, 1600))
	print("     highest %.0f m, on the range %.0f m, far corner %.0f m" % [hmax, on_range, far])
	check(hmax > 300.0, "mountains rise (highest %.0f m)" % hmax)
	check(on_range > far + 100.0, "the range stands above the plain")
	if args.has("coast"):
		# An island: every edge is seabed.
		check(h1.get_pixel(0, w / 2).r < gen.sea_level and h1.get_pixel(w - 1, w / 2).r < gen.sea_level and h1.get_pixel(w / 2, 0).r < gen.sea_level, "island edges under the sea")
	else:
		check(absf(h1.get_pixel(0, w / 2).r) < 1e-3 and absf(h1.get_pixel(w - 1, w / 2).r) < 1e-3, "outlet edges at sea level")

	# Cells near a waterfall: its lip and face are held vertical (fall_lips), so the slope checks leave them out
	# (an island's streams fall off its sea cliffs, some 200 falls).
	var near_fall := {}
	for f in gen.get_waterfalls(0.0, 1.0):
		var ft: Vector3 = f["top"]
		var fx := int(roundf((ft.x + WORLD * 0.5) / gen.cell_size))
		var fz := int(roundf((ft.z + WORLD * 0.5) / gen.cell_size))
		for dz in range(-6, 7):
			for dx in range(-6, 7):
				near_fall[Vector2i(fx + dx, fz + dz)] = true

	# Drainage: every node has a strictly lower neighbour or is an outlet (no closed basins left), and the largest
	# river carries a real share of the world.
	var pits := 0
	for z in range(1, g.y - 1):
		for x in range(1, g.x - 1):
			var c := h1.get_pixel(x, z).r
			if c <= gen.sea_level or _under_lake(x, z, c):
				continue # the seabed and lake beds need not drain
			var lower := false
			for dz in range(-1, 2):
				for dx in range(-1, 2):
					if (dx != 0 or dz != 0) and h1.get_pixel(x + dx, z + dz).r < c:
						lower = true
			if not lower:
				pits += 1
	check(pits == 0, "every node drains to an outlet (%d pits)" % pits)
	var area := gen.get_drainage_image()
	var amax := 0.0
	for z in g.y:
		for x in g.x:
			amax = maxf(amax, area.get_pixel(x, z).r)
	check(amax > 0.02 * WORLD * WORLD, "a trunk river drains %.1f%% of the world" % (100.0 * amax / (WORLD * WORLD)))

	# Critical slope: no grid step steeper than tan(40 deg) (plus a margin for the diagonal and float noise).
	var cell := gen.cell_size
	var smax := 0.0
	for z in range(0, g.y - 1):
		for x in range(0, g.x - 1):
			if near_fall.has(Vector2i(x, z)) or near_fall.has(Vector2i(x + 1, z)) or near_fall.has(Vector2i(x, z + 1)) or h1.get_pixel(x, z).r <= gen.sea_level:
				continue # (a plunging cliff runs on below the sea as rock: Sunamura 1992)
			var c := h1.get_pixel(x, z).r
			smax = maxf(smax, absf(h1.get_pixel(x + 1, z).r - c) / cell)
			smax = maxf(smax, absf(h1.get_pixel(x, z + 1).r - c) / cell)
	check(smax <= tan(deg_to_rad(gen.critical_slope)) * 1.42 + 0.01, "slopes held by the critical slope (max %.2f)" % smax)

	# Sediment fills basins only where the land was closed.
	var sed := gen.get_sediment_image()
	var smaxs := 0.0
	for z in g.y:
		for x in g.x:
			smaxs = maxf(smaxs, sed.get_pixel(x, z).r)
	check(smaxs >= 0.0, "sediment map present (deepest fill %.1f m)" % smaxs)

	# max_height rescales the relief.
	gen.max_height = 1500.0
	gen.generate()
	var hi2 := -INF
	var img2 := gen.get_height_image()
	for z in g.y:
		for x in g.x:
			hi2 = maxf(hi2, img2.get_pixel(x, z).r)
	check(absf(hi2 - 1500.0) < 0.5, "max_height scales the highest point to 1500 m (%.1f)" % hi2)
	gen.max_height = 0.0
	gen.generate()

	# Detail filter: carves gullies of metres to tens of metres, bounded, deterministic, off when disabled.
	var dmax := 0.0
	var dsum := 0.0
	var fp := PackedFloat32Array()
	for i in 2000:
		var p := Vector3(-2000.0 + 4000.0 * fposmod(i * 0.618034, 1.0), 0, -2000.0 + 4000.0 * fposmod(i * 0.414214, 1.0))
		var d := gen.get_height(p) - gen.get_base_height(p)
		dmax = maxf(dmax, absf(d))
		dsum += absf(d)
		fp.append(gen.get_height(p))
	var bound := gen.detail_depth / gen.detail_gully_weight * gen.detail_wavelength * (2.0 + gen.detail_crest)
	check(dmax > 1.0 and dmax < bound, "detail carves the ground (mean %.2f m, max %.1f m, bound %.1f m)" % [dsum / 2000.0, dmax, bound])
	var fp2 := PackedFloat32Array()
	for i in 2000:
		fp2.append(gen.get_height(Vector3(-2000.0 + 4000.0 * fposmod(i * 0.618034, 1.0), 0, -2000.0 + 4000.0 * fposmod(i * 0.414214, 1.0))))
	check(fp == fp2, "detail is a pure function of position")
	# Crests: the gullies fade to a share where opposite slopes meet (slope coherence), so they do not notch a crest
	# into a regular comb, and a ridged noise gives the crest irregular pinnacles and cols instead. The comb is
	# measured with the crest noise off: the second difference of the offset over 2 m steps along crests running
	# north to south, against the same across the gullies of slopes facing east or west (without the fade about 7
	# times as much). Then the crest noise must move the crests.
	var crest_amount := gen.detail_crest
	gen.detail_crest = 0.0
	var hgrid := gen.get_height_image()
	var gs := gen.get_grid_size()
	var cs := gen.cell_size
	var o := func(q: Vector3) -> float: return gen.get_height(q) - gen.get_base_height(q)
	var crest_bend := 0.0
	var crest_n := 0
	var slope_bend := 0.0
	var slope_n := 0
	for z in range(4, gs.y - 4):
		for x in range(4, gs.x - 4):
			var h0 := hgrid.get_pixel(x, z).r
			var dl := h0 - hgrid.get_pixel(x - 1, z).r
			var dr := h0 - hgrid.get_pixel(x + 1, z).r
			var dz := (hgrid.get_pixel(x, z + 1).r - hgrid.get_pixel(x, z - 1).r) * 0.5
			var pc := Vector3(-WORLD * 0.5 + x * cs, 0, -WORLD * 0.5 + z * cs)
			var bend := func() -> float: return absf(o.call(pc + Vector3(0, 0, 2)) - 2.0 * o.call(pc) + o.call(pc - Vector3(0, 0, 2)))
			if dl > 0.1 * cs and dr > 0.1 * cs and absf(dz) < 0.1 * cs:
				crest_bend += bend.call()
				crest_n += 1
			elif x % 3 == 0 and z % 3 == 0 and absf(dl + dr) < 0.02 * cs and absf(dl) > 0.15 * cs and absf(dz) < 0.05 * cs:
				slope_bend += bend.call()
				slope_n += 1
	crest_bend /= maxi(crest_n, 1)
	slope_bend /= maxi(slope_n, 1)
	check(crest_n >= 10 and slope_n > (50 if args.has("coast") else 100) and crest_bend < 4.0 * slope_bend, "gullies fade on crests, no comb (bend %.2f m along %d crest points, %.2f m across %d slope points)" % [crest_bend, crest_n, slope_bend, slope_n])
	var crest_pts: Array[Vector3] = []
	for z in range(4, gs.y - 4):
		for x in range(4, gs.x - 4):
			var h0 := hgrid.get_pixel(x, z).r
			if h0 - hgrid.get_pixel(x - 1, z).r > 0.1 * cs and h0 - hgrid.get_pixel(x + 1, z).r > 0.1 * cs:
				crest_pts.append(Vector3(-WORLD * 0.5 + x * cs, 0, -WORLD * 0.5 + z * cs))
	var before := PackedFloat32Array()
	for q in crest_pts:
		before.append(gen.get_height(q))
	gen.detail_crest = crest_amount
	# The noise is centred on its mean (raised as a whole it stood as needle spires on pointed summits), so where it
	# acts it must both raise pinnacles and cut cols, by a third of a metre or more on average (only rocky crests with
	# steep flanks get it). A mean over every crest point only counted that old raise.
	var moved := 0.0
	var acted := 0
	var raised := 0
	for i in crest_pts.size():
		var d := gen.get_height(crest_pts[i]) - before[i]
		if absf(d) > 0.05:
			acted += 1
			moved += absf(d)
			if d > 0.0:
				raised += 1
	moved /= maxi(acted, 1)
	var up_share := float(raised) / maxi(acted, 1)
	check(acted >= 20 and moved > 0.3 and up_share > 0.2 and up_share < 0.8, "crest noise shapes the crests (mean %.1f m at %d of %d crest points, %d%% raised)" % [moved, acted, crest_pts.size(), roundi(100.0 * up_share)])
	# sample_heights gives the same ground as get_height.
	var tile := gen.sample_heights(Vector2(-300, 200), 2.0, Vector2i(16, 8))
	var tile_worst := 0.0
	for z in 8:
		for x in 16:
			tile_worst = maxf(tile_worst, absf(tile.get_pixel(x, z).r - gen.get_height(Vector3(-300 + 2.0 * x, 0, 200 + 2.0 * z))))
	check(tile_worst < 1e-4, "sample_heights matches get_height (worst %.6f m)" % tile_worst)
	gen.detail_enabled = false
	check(gen.get_height(Vector3(100, 0, 100)) == gen.get_base_height(Vector3(100, 0, 100)), "detail_enabled off gives the simulated ground")
	gen.detail_enabled = true

	# Geology: rock bare on steep ground, soil on gentle ground, scree under cliffs.
	var geo := gen.get_geology_image()
	check(geo != null and geo.get_width() == gs.x and geo.get_format() == Image.FORMAT_RGBAF, "geology map present")
	var rock_steep := 0.0
	var n_steep := 0
	var rock_flat := 0.0
	var soil_flat := 0.0
	var soil_steep := 0.0
	var n_flat := 0
	var talus_n := 0
	var talus_slope := 0.0
	var bad := 0
	var repose := tan(deg_to_rad(gen.talus_angle))
	for z in range(1, gs.y - 1):
		for x in range(1, gs.x - 1):
			var c := geo.get_pixel(x, z)
			# Soil depth, or -1..0 on beach sand; rock 0..1; talus 0..1, or -1..0 on moraine till (terrain_geology).
			if c.r < -1.0 or c.g < 0.0 or c.g > 1.0 or c.b < -1.0 or c.b > 1.0:
				bad += 1
			var h0 := hgrid.get_pixel(x, z).r
			if h0 <= gen.sea_level + 0.5 or c.r < 0.0 or near_fall.has(Vector2i(x, z)):
				continue # the seabed, beach sand and fall faces are not hillslope soil
			var sl := maxf(maxf(absf(h0 - hgrid.get_pixel(x - 1, z).r), absf(h0 - hgrid.get_pixel(x + 1, z).r)), maxf(absf(h0 - hgrid.get_pixel(x, z - 1).r), absf(h0 - hgrid.get_pixel(x, z + 1).r))) / cs
			if sl > 0.6:
				rock_steep += c.g
				soil_steep += c.r
				n_steep += 1
			elif sl < 0.1:
				rock_flat += c.g
				soil_flat += c.r
				n_flat += 1
			if c.b > 0.3:
				talus_n += 1
				talus_slope += sl
	check(bad == 0, "geology values in range")
	rock_steep /= maxi(n_steep, 1)
	rock_flat /= maxi(n_flat, 1)
	soil_steep /= maxi(n_steep, 1)
	soil_flat /= maxi(n_flat, 1)
	# Steep ground (over 31 degrees) is mostly soil-mantled up to the critical slope (forested threshold hillslopes);
	# rock shows on sharp crests, cliffs and near the limit, so it is several times as common there as on gentle ground.
	check(rock_steep > 0.15 and rock_steep > 3.0 * rock_flat and rock_flat < 0.2, "rock commoner on steep ground (%.2f) than on gentle ground (%.2f)" % [rock_steep, rock_flat])
	var hist := _soil_histogram()
	var mid := 0
	var mid_soil := 0
	for b in range(4, 7):
		mid += int(hist["bins"][b][0])
		mid_soil += int(hist["bins"][b][3])
	check(mid > 100 and mid_soil > 0.5 * mid, "hillslopes of 20 to 35 degrees carry 0.2 m of soil or more on most cells (%.0f%% of %d)" % [100.0 * mid_soil / maxi(mid, 1), mid])
	check(soil_flat > 4.0 * soil_steep, "soil deeper on gentle ground (%.2f m) than steep (%.2f m)" % [soil_flat, soil_steep])
	talus_slope /= maxi(talus_n, 1)
	check(talus_n > 50 and talus_slope < repose, "scree lies below repose (%d cells, mean slope %.2f, repose %.2f)" % [talus_n, talus_slope, repose])
	# Fall sorting (Kirkby and Statham 1975): on scree, fines stop near the apex and big blocks run to the toe,
	# so get_scree_sorting rises downslope. Compare each talus cell with its lowest talus neighbour.
	var wr := gen.get_world_rect()
	var sort_pairs := 0
	var sort_down := 0
	var sort_bad := 0
	for z in range(1, gs.y - 1):
		for x in range(1, gs.x - 1):
			if geo.get_pixel(x, z).b <= 0.5:
				continue
			var h0 := hgrid.get_pixel(x, z).r
			var lo := Vector2i(-1, -1)
			var lo_h := h0
			for d in [Vector2i(1, 0), Vector2i(-1, 0), Vector2i(0, 1), Vector2i(0, -1)]:
				var q: Vector2i = Vector2i(x, z) + d
				var hq := hgrid.get_pixel(q.x, q.y).r
				if hq < lo_h - 0.05 and geo.get_pixel(q.x, q.y).b > 0.5:
					lo = q
					lo_h = hq
			var s0 := gen.get_scree_sorting(Vector3(wr.position.x + x * cs, 0, wr.position.y + z * cs))
			if s0 < 0.0 or s0 > 1.0:
				sort_bad += 1
			if lo.x < 0:
				continue
			sort_pairs += 1
			if gen.get_scree_sorting(Vector3(wr.position.x + lo.x * cs, 0, wr.position.y + lo.y * cs)) >= s0 - 0.02:
				sort_down += 1
	check(sort_bad == 0 and sort_pairs > 30 and sort_down > 0.8 * sort_pairs, "scree sorting rises downslope (%d of %d talus steps)" % [sort_down, sort_pairs])
	var gc := gen.get_geology_at(Vector3(100, 0, 100))
	check(absf(gc.r - gen.get_soil_depth(Vector3(100, 0, 100))) < 1e-5 and absf(gc.g - gen.get_rock_exposure(Vector3(100, 0, 100))) < 1e-5, "get_geology_at agrees with the single queries")

	# Rivers: trunk first, downhill, widening downstream, every tributary ending on the river it joins.
	var rivers := gen.get_rivers(5.0e5)
	check(rivers.size() > 3, "river network extracted (%d rivers over 0.5 km2)" % rivers.size())
	var trunk: Dictionary = rivers[0]
	var most := 0.0
	for r in rivers:
		most = maxf(most, r["discharge"])
	check(trunk["joins"] == -1 and is_equal_approx(trunk["discharge"], most), "the first river is the largest (%.3f m3/s)" % trunk["discharge"])
	var downhill := true
	var widening := true
	var joined := true
	var own_sum := 0.0
	for ri in rivers.size():
		var r: Dictionary = rivers[ri]
		var pts: PackedVector3Array = r["points"]
		var wd: PackedFloat32Array = r["widths"]
		if pts[pts.size() - 1].y > pts[0].y + 1.0:
			downhill = false
		for k in range(1, wd.size()):
			if wd[k] < wd[k - 1] - 1e-4:
				widening = false
		if r["joins"] >= 0:
			var parent: PackedVector3Array = rivers[r["joins"]]["points"]
			var end := pts[pts.size() - 1]
			var best := INF
			for q in parent:
				best = minf(best, Vector2(q.x - end.x, q.z - end.z).length())
			if best > cs:
				joined = false
		own_sum += r["own_discharge"]
	check(downhill, "every river ends lower than it starts")
	check(widening, "widths never shrink downstream")
	check(joined, "every tributary ends on the river it joins")
	# The rivers the water draws run in channels of their own: their surface never rises downstream, stands over the
	# bed at the centre and under the banks a width out (most points: a gorge or a junction can hold it level).
	var rises := 0
	var in_banks := 0
	var probed := 0
	for r in gen.get_rivers(gen.water_river_min_area):
		var pts: PackedVector3Array = r["points"]
		var wd: PackedFloat32Array = r["widths"]
		for k in range(1, pts.size()):
			if pts[k].y > pts[k - 1].y + 0.01:
				rises += 1
		for k in range(2, pts.size() - 2, 3):
			var t := Vector3(pts[k + 1] - pts[k - 1])
			t.y = 0.0
			if t.length() < 1e-3:
				continue
			var side := Vector3(-t.z, 0, t.x).normalized() * maxf(wd[k], 2.0)
			var c := gen.get_height(pts[k])
			var b := minf(gen.get_height(pts[k] + side), gen.get_height(pts[k] - side))
			if gen.get_water_level(pts[k]) > c + 0.5:
				continue # in a lake or the sea
			probed += 1
			if c < pts[k].y - 0.05 and b > pts[k].y + 0.05:
				in_banks += 1
	check(rises == 0, "the rivers' water never rises downstream (%d rises)" % rises)
	check(probed > 20 and in_banks > 0.8 * probed, "the rivers run in channels: bed under the water, banks over it a width out (%d of %d points)" % [in_banks, probed])
	var outlet_sum := 0.0
	for r in rivers:
		if r["joins"] == -1:
			outlet_sum += r["discharge"]
	check(absf(own_sum - outlet_sum) < 1e-3 * outlet_sum, "own discharges add up to the outlets' (%.3f vs %.3f m3/s)" % [own_sum, outlet_sum])
	var holder := Node3D.new()
	add_child(holder)
	# An island's streams are short: the largest drain under 2 km2.
	var big_area := 2.0e6 if gen.get_rivers(2.0e6).size() > 0 else 5.0e5
	var paths := gen.build_river_paths(holder, big_area)
	var n_big := gen.get_rivers(big_area).size()
	check(paths.size() == n_big and holder.get_child_count() == n_big and (paths[0] as Path3D).curve.point_count > 2, "build_river_paths makes one %s per river (%d)" % [(paths[0] as Node).get_class(), n_big])
	holder.queue_free()

	# Tile erosion (stage 4): droplet hydraulic and thermal erosion in overlapping tiles, cross-faded.
	gen.tile_erosion_enabled = true
	gen.tile_erosion_spacing = 4.0
	gen.tile_erosion_tile_size = 1024.0
	gen.tile_erosion_apron = 128.0
	gen.generate()
	print("     tile erosion %.0f ms" % gen.get_last_tile_erosion_msec())
	var t1 := gen.sample_heights(Vector2(-1500, -1500), 7.0, Vector2i(400, 400))
	gen.generate()
	var t2 := gen.sample_heights(Vector2(-1500, -1500), 7.0, Vector2i(400, 400))
	check(t1.get_data() == t2.get_data(), "tile erosion is deterministic")
	# On demand (tile_erosion_on_demand_side): tiles eroded where read give the whole-world pass's values exactly.
	var probes := PackedVector3Array()
	for i in 400:
		probes.append(Vector3(-1990.0 + fmod(i * 137.31, 3980.0), 0, -1990.0 + fmod(i * 291.73, 3980.0)))
	var eager := PackedFloat32Array()
	for q in probes:
		eager.append_array([gen.get_height(q), gen.get_tile_flow(q), gen.get_tile_deposit(q)])
	gen.tile_erosion_on_demand_side = 64
	var lazy_t := Time.get_ticks_msec()
	gen.generate()
	lazy_t = Time.get_ticks_msec() - lazy_t
	var lazy_vals := PackedFloat32Array()
	for q in probes:
		lazy_vals.append_array([gen.get_height(q), gen.get_tile_flow(q), gen.get_tile_deposit(q)])
	var t3 := gen.sample_heights(Vector2(-1500, -1500), 7.0, Vector2i(400, 400))
	var lazy_on := gen.is_tile_erosion_lazy()
	gen.tile_erosion_on_demand_side = 16384
	gen.generate()
	var mism := 0
	for i in eager.size():
		mism += 1 if eager[i] != lazy_vals[i] else 0
	check(lazy_on and mism == 0 and t3.get_data() == t1.get_data(), "droplet tiles on demand give the same heights, flow and deposit (%d of %d values differ, generate %d ms)" % [mism, eager.size(), lazy_t])
	var tmax := 0.0
	var tsum := 0.0
	var tcount := 0
	for z in 80:
		for x in 80:
			var q := Vector3(-1900 + x * 47.5, 0, -1900 + z * 47.5)
			var d := gen.get_height(q)
			gen.tile_erosion_enabled = false
			d -= gen.get_height(q)
			gen.tile_erosion_enabled = true
			tmax = maxf(tmax, absf(d))
			tsum += absf(d)
			tcount += 1
	check(tmax > 0.5 and tmax <= gen.tile_erosion_max_depth * 1.5, "tile erosion changes the ground, bounded (mean %.2f m, max %.1f m)" % [tsum / tcount, tmax])
	# Tile borders (x = -1024, 0, 1024 from the corner at -2048): steps across them no larger than elsewhere.
	var at_border := 0.0
	var off_border := 0.0
	for i in 200:
		var z := -1900.0 + i * 19.0
		for bxw in [-1024.0, 0.0, 1024.0]:
			at_border = maxf(at_border, absf(gen.get_height(Vector3(bxw + 1.0, 0, z)) - gen.get_height(Vector3(bxw - 1.0, 0, z))))
			off_border = maxf(off_border, absf(gen.get_height(Vector3(bxw + 513.0, 0, z)) - gen.get_height(Vector3(bxw + 511.0, 0, z))))
	check(at_border <= off_border * 1.5, "no seam at tile borders (largest 2 m step %.2f m across borders, %.2f m inside tiles)" % [at_border, off_border])
	var wet_valley := 0.0
	var wet_ridge := 0.0
	var nv := 0
	var nr := 0
	for z in range(4, gs.y - 4, 2):
		for x in range(4, gs.x - 4, 2):
			var q := Vector3(-WORLD * 0.5 + x * cs, 0, -WORLD * 0.5 + z * cs)
			var a := gen.get_drainage_area(q)
			if a > 2.0e5:
				wet_valley += gen.get_tile_flow(q)
				nv += 1
			elif a < 2.0 * cs * cs:
				wet_ridge += gen.get_tile_flow(q)
				nr += 1
	wet_valley /= maxi(nv, 1)
	wet_ridge /= maxi(nr, 1)
	check(wet_valley > 3.0 * wet_ridge, "droplet flow gathers in valleys (%.2f against %.2f on ridges)" % [wet_valley, wet_ridge])
	gen.tile_erosion_enabled = false
	gen.generate()

	await _coast_checks()
	await _climate_checks()
	_strata_checks()
	_runoff_checks()
	_deposition_checks()
	_stage_cache_checks()
	_import_checks()
	_plain_checks()
	_slack_checks()
	_sand_sea_checks()
	_landscape_checks()

	# Write into the ground, with a brush on the deformer that must survive the new ground.
	var plot := TerrainBrush3D.new()
	plot.shape = TerrainBrush3D.SHAPE_RECTANGLE
	plot.mode = TerrainBrush3D.MODE_FLATTEN
	plot.size = Vector2(60, 60)
	plot.falloff = 10.0
	add_child(plot)
	plot.global_position = Vector3(600, 120.0, -400)
	deformer.brushes = [deformer.get_path_to(plot)]
	deformer.apply()
	var written := gen.write_to_terrain()
	print("     wrote %d vertices in %.0f ms" % [written, gen.get_last_write_msec()])
	check(written > 0, "heights written")
	var worst := 0.0
	var samples := 0
	for i in 400:
		var p := Vector3(-1900.0 + 3800.0 * fposmod(i * 0.618034, 1.0), 0, -1900.0 + 3800.0 * fposmod(i * 0.414214, 1.0))
		if absf(p.x - 600) < 60 and absf(p.z + 400) < 60:
			continue
		var got := deformer.get_height(_snap(p))
		var want_s := gen.get_height(_snap(p))
		worst = maxf(worst, absf(got - want_s))
		samples += 1
	check(worst < 0.001, "ground written in parallel rows matches get_height() at %d vertices (worst %.4f m)" % [samples, worst])
	var plot_h := deformer.get_height(Vector3(600, 0, -400))
	check(absf(plot_h - 120.0) < 0.05, "deformer brush re-applied on the new ground (%.2f m)" % plot_h)
	var base_h := deformer.get_base_height(_snap(Vector3(600, 0, -400)))
	var gen_h := gen.get_height(_snap(Vector3(600, 0, -400)))
	check(absf(base_h - gen_h) < 0.05, "deformer's base height is the generated ground (%.3f vs %.3f)" % [base_h, gen_h])
	if terrain:
		# Region joins (4096 m regions meet at x = 0 and z = 0): the step across the border matches the generator's.
		var seam := 0.0
		for i in 64:
			var z := -1800.0 + i * 56.0
			var left := deformer.get_height(Vector3(-4, 0, z))
			var right := deformer.get_height(Vector3(0, 0, z))
			seam = maxf(seam, absf(right - left - (gen.get_height(Vector3(0, 0, z)) - gen.get_height(Vector3(-4, 0, z)))))
		check(seam < 0.01, "Terrain3D region border continuous (worst %.4f m)" % seam)
	await get_tree().process_frame


func _coast_checks() -> void:
	# Coast and lakes: an island (sea on every edge, no other outlet) with lakes behind natural dams.
	gen.ocean_edges = 15
	gen.outlet_edges = 0
	gen.lake_count = 4
	gen.lake_depth = 25.0
	gen.generate()
	print("     coast and lakes: generate %.0f ms (coast, lakes and routing %.1f ms), %d lakes" % [gen.get_last_generate_msec(), gen.get_last_water_msec(), gen.get_lake_result_count()])
	var sea := gen.sea_level + gen.height_offset
	check(gen.has_sea_result() and absf(gen.get_water_level(Vector3(-2040, 0, -2040)) - sea) < 0.001 and is_nan(gen.get_water_level(Vector3.ZERO)), "sea along the edges, at sea level; the middle is dry land")
	# Offshore the seabed deepens (Dean profile plus shelf): along rays in from each edge, the depth falls towards the
	# coast, and the first wet cell is shallow.
	var monotone := 0
	var rays := 0
	var first_wet := 0.0
	for e in 4:
		for t in [-0.25, 0.25]:
			var dir := [Vector3(1, 0, 0), Vector3(-1, 0, 0), Vector3(0, 0, 1), Vector3(0, 0, -1)][e] as Vector3
			var start: Vector3 = -dir * 2040.0 + Vector3(dir.z, 0, dir.x) * WORLD * float(t)
			var depths := []
			for k in 200:
				var q: Vector3 = start + dir * (k * 8.0)
				if is_nan(gen.get_water_level(q)):
					break
				depths.append(gen.get_water_depth(q))
			if depths.size() < 10:
				continue
			rays += 1
			first_wet = maxf(first_wet, depths[depths.size() - 1])
			var n := depths.size()
			if depths[0] > depths[n / 2] and depths[n / 2] > depths[n - 1]:
				monotone += 1
	check(rays >= 6 and monotone == rays, "seabed deepens offshore on %d of %d rays" % [monotone, rays])
	check(first_wet < 2.5, "water at the coastline is shallow (deepest %.2f m)" % first_wet)
	# Inland from the waterline, along the same rays: the land is never at sea level and rises as a beach.
	var lowest_near := 1.0e9
	var lowest_back := 1.0e9
	for e in 4:
		for t in [-0.3, -0.1, 0.1, 0.3]:
			var dir := [Vector3(1, 0, 0), Vector3(-1, 0, 0), Vector3(0, 0, 1), Vector3(0, 0, -1)][e] as Vector3
			var q: Vector3 = -dir * 2040.0 + Vector3(dir.z, 0, dir.x) * WORLD * float(t)
			for k in 400:
				if is_nan(gen.get_water_level(q)):
					break
				q += dir * 4.0
			for k in range(1, 31):
				var h := gen.get_height(q + dir * (k * 4.0)) - sea
				if k * 4.0 >= 20.0 and k * 4.0 <= 40.0:
					lowest_near = minf(lowest_near, h)
				elif k * 4.0 >= 100.0:
					if h < 1.0 and args.has("verbose"):
						print("     low beach ", q + dir * (k * 4.0), " ", h, " wet ", gen.get_water_level(q + dir * (k * 4.0)))
					lowest_back = minf(lowest_back, h)
	check(lowest_near > 0.1 and lowest_back > 0.5, "land above the sea at the waterline (lowest %.2f m from 20 to 40 m) and rising inland (lowest %.2f m at 100 to 120 m)" % [lowest_near, lowest_back])
	var bed_detail := 0.0
	var dry_detail := 0.0
	for i in 300:
		var q := Vector3(-2000.0 + 4000.0 * fposmod(i * 0.618034, 1.0), 0, -2000.0 + 4000.0 * fposmod(i * 0.414214, 1.0))
		var diff := absf(gen.get_height(q) - gen.get_base_height(q))
		if gen.get_water_depth(q) > 5.0:
			bed_detail = maxf(bed_detail, diff)
		elif is_nan(gen.get_water_level(q)):
			dry_detail = maxf(dry_detail, diff)
	check(bed_detail < 0.01 and dry_detail > 1.0, "erosion detail stays off the seabed (%.3f m under water, %.1f m on land)" % [bed_detail, dry_detail])
	var rivers := gen.get_rivers(2.0e5)
	var ends := {}
	for r in rivers:
		ends[r["ends_in"]] = ends.get(r["ends_in"], 0) + 1
	check(not ends.has("edge") and ends.get("sea", 0) >= 3, "every river reaches the sea, a lake or another river %s" % str(ends))
	# Beach mask and wave exposure for plant rules: along rays in from each edge, the first dry ground is open to the
	# ocean round an island (exposure high), some of it beach; the island's middle is neither.
	var ex_max := 0.0
	var ex_bad := 0
	var beach_hits := 0
	for e in 4:
		for t in [-0.25, 0.0, 0.25]:
			var dir := [Vector3(1, 0, 0), Vector3(-1, 0, 0), Vector3(0, 0, 1), Vector3(0, 0, -1)][e] as Vector3
			var start: Vector3 = -dir * 2040.0 + Vector3(dir.z, 0, dir.x) * WORLD * float(t)
			for k in 400:
				var q: Vector3 = start + dir * (k * 8.0)
				if is_nan(gen.get_water_level(q)):
					var shore := q + dir * 8.0
					var ex := gen.get_coast_exposure_at(shore)
					var b := gen.get_beach_at(shore)
					if ex < 0.0 or ex > 1.0 or b < 0.0 or b > 1.0:
						ex_bad += 1
					ex_max = maxf(ex_max, ex)
					if b > 0.0:
						beach_hits += 1
					break
	check(ex_bad == 0 and ex_max > 0.6 and gen.get_coast_exposure_at(Vector3.ZERO) == 0.0 and gen.get_beach_at(Vector3.ZERO) == 0.0, "coast exposure open on an island's shore (%.2f), none inland; beach at %d of 12 landfalls" % [ex_max, beach_hits])
	var lakes := gen.get_lake_results()
	check(lakes.size() >= 1, "lakes form behind natural dams (%d)" % lakes.size())
	var held := true
	var outflows := 0
	for k in lakes.size():
		var l: Dictionary = lakes[k]
		var dam: Vector3 = l["dam"]
		held = held and float(l["depth"]) > 2.0 and float(l["area"]) >= gen.lake_min_area and gen.get_height(dam) >= float(l["level"]) - 0.01
		if l.has("outlet"):
			# At a small threshold and at half the lake's catchment (where a stream joining at the outlet may have more
			# area than any other donor).
			var o: Vector3 = l["outlet"]
			var found := 0
			for min_area in [1.0e5, float(l["catchment"]) * 0.5]:
				for r in gen.get_rivers(min_area):
					if int(r["from_lake"]) == k and (r["points"][0] as Vector3).distance_to(Vector3(o.x, (r["points"][0] as Vector3).y, o.z)) < gen.cell_size * 0.5:
						found += 1
						break
			if found == 2:
				outflows += 1
	if not held or args.has("verbose"):
		for l in lakes:
			print("     lake depth %.1f area %.0f level %.2f dam %.2f center depth %.2f" % [l["depth"], l["area"], l["level"], gen.get_height(l["dam"]), gen.get_water_depth(l["center"])])
	check(held, "each lake is deeper than 2 m, at least lake_min_area, and its dam stands at its level")
	var centred := true
	for l in lakes:
		centred = centred and absf(gen.get_water_level(l["center"]) - float(l["level"])) < 0.001 and gen.get_water_depth(l["center"]) > 1.0
	check(centred, "each lake's center is on its water, over at least 1 m of it")
	var with_outlet := 0
	for l in lakes:
		if l.has("outlet"):
			with_outlet += 1
	check(outflows == with_outlet, "an outflow river starts at each lake's outlet (%d of %d)" % [outflows, with_outlet])
	var mouths_on_water := true
	var into_lakes := 0
	for r in gen.get_rivers(1.0e5):
		if r["ends_in"] == "lake":
			into_lakes += 1
			var pts: PackedVector3Array = r["points"]
			var off := absf(pts[pts.size() - 1].y - float(lakes[int(r["lake"])]["level"]))
			if off >= 0.01:
				print("     river into lake %d ends %.2f m off its level at %s (water depth there %.2f, level %.2f)" % [int(r["lake"]), off, pts[pts.size() - 1], gen.get_water_depth(pts[pts.size() - 1]), gen.get_water_level(pts[pts.size() - 1])])
			mouths_on_water = mouths_on_water and off < 0.01
	check(mouths_on_water, "rivers into lakes end on the water (%d)" % into_lakes)
	# Water balance: the first lake again, from a marker, with evaporation three times what its catchment can make up.
	if lakes.size() > 0:
		var l0: Dictionary = lakes[0]
		var marker := Marker3D.new()
		add_child(marker)
		marker.global_position = l0["dam"]
		gen.lake_count = 0
		gen.lakes = [gen.get_path_to(marker)]
		gen.generate()
		var again := gen.get_lake_results()
		check(again.size() == 1 and absf(float(again[0]["level"]) - float(l0["level"])) < 0.01, "a lake marker builds the same lake")
		gen.lake_evaporation = 3.0 * gen.river_runoff * float(l0["catchment"]) / float(l0["area"])
		gen.generate()
		again = gen.get_lake_results()
		check(again.size() == 0 or (again[0]["endorheic"] and not again[0].has("outlet") and float(again[0]["level"]) < float(l0["level"]) - 0.1), "a lake whose catchment cannot make up its evaporation stands lower with no outflow")
		gen.lake_evaporation = 1000.0
		gen.lakes = []
		marker.queue_free()
		gen.lake_count = 4
		gen.generate()
	var img_a := gen.get_water_image()
	gen.generate()
	check(_hash(img_a) == _hash(gen.get_water_image()), "coast and lakes deterministic")
	# The water nodes and the rivers into them.
	var holder := Node3D.new()
	add_child(holder)
	var nodes := gen.build_water(holder)
	var ok_nodes: bool = nodes.size() == 1 + lakes.size() and absf((nodes[0] as Node3D).global_position.y - sea) < 0.001
	if ClassDB.class_exists("PhysXWaterSurface3D"):
		ok_nodes = ok_nodes and (nodes[0] as Node).get_class() == "PhysXWaterSurface3D"
	for k in lakes.size():
		var lake_node := nodes[1 + k] as Node3D
		ok_nodes = ok_nodes and absf(lake_node.global_position.y - float(lakes[k]["level"])) < 0.001
		if ClassDB.class_exists("PhysXWaterSurface3D"):
			var outline: Mesh = lake_node.get("surface_mesh")
			ok_nodes = ok_nodes and outline != null and outline.get_surface_count() == 1
	check(ok_nodes, "build_water(): the sea at sea level and one surface per lake at its level, cut to its outline")
	var paths := gen.build_river_paths(holder, 2.0e5)
	var targeted := 0
	var to_water := 0
	var info := gen.get_rivers(2.0e5)
	for r in paths.size():
		if info[r]["ends_in"] == "sea" or info[r]["ends_in"] == "lake":
			to_water += 1
			if ClassDB.class_exists("PhysXRiver3D") and not (paths[r].get("mouth_target") as NodePath).is_empty():
				targeted += 1
	check(not ClassDB.class_exists("PhysXRiver3D") or targeted == to_water, "rivers ending in the sea or a lake get it as mouth_target (%d of %d)" % [targeted, to_water])
	holder.queue_free()
	gen.ocean_edges = 0
	gen.outlet_edges = 15
	gen.lake_count = 0
	gen.lake_depth = 20.0
	gen.generate()
	await get_tree().process_frame


func _snap(p: Vector3) -> Vector3:
	var sp: float = 4.0 if terrain else WORLD / (ground_shape.shape.map_width - 1)
	var o: Vector2 = Vector2(0, 0) if terrain else Vector2(-WORLD * 0.5, -WORLD * 0.5)
	return Vector3(o.x + roundf((p.x - o.x) / sp) * sp, 0, o.y + roundf((p.z - o.y) / sp) * sp)


func _time() -> void:
	for cell in [16.0, 8.0, 4.0]:
		_build_generator(cell)
		gen.generate()
		var g := gen.get_grid_size()
		print("%dx%d (%.0f m cells over %.0f m): %d steps in %.0f ms (%.2f ms per step)" % [g.x, g.y, cell, WORLD, gen.get_last_steps(), gen.get_last_generate_msec(), gen.get_last_generate_msec() / gen.get_last_steps()])
		gen.queue_free()


func _save_map(path: String) -> void:
	var g := gen.get_grid_size()
	var h := gen.get_height_image()
	var a := gen.get_drainage_image()
	var img := Image.create_empty(g.x, g.y, false, Image.FORMAT_RGB8)
	var cell := gen.cell_size
	var hmax := 1.0
	for z in g.y:
		for x in g.x:
			hmax = maxf(hmax, h.get_pixel(x, z).r)
	var sun := Vector3(-0.5, 0.7, -0.5).normalized()
	for z in g.y:
		for x in g.x:
			var hx := (h.get_pixel(mini(x + 1, g.x - 1), z).r - h.get_pixel(maxi(x - 1, 0), z).r) / (2.0 * cell)
			var hz := (h.get_pixel(x, mini(z + 1, g.y - 1)).r - h.get_pixel(x, maxi(z - 1, 0)).r) / (2.0 * cell)
			var n := Vector3(-hx, 1.0, -hz).normalized()
			var t := h.get_pixel(x, z).r / hmax
			var col := Color(0.32, 0.42, 0.24).lerp(Color(0.55, 0.5, 0.45), smoothstep(0.2, 0.6, t)).lerp(Color(0.92, 0.93, 0.95), smoothstep(0.75, 0.9, t))
			col = col * (0.3 + 0.9 * maxf(n.dot(sun), 0.0))
			var river := clampf((log(a.get_pixel(x, z).r) / log(10.0) - 5.3) / 1.2, 0.0, 1.0)
			col = col.lerp(Color(0.2, 0.4, 0.7), river)
			img.set_pixel(x, z, col)
	img.save_png(path)
	print("saved ", path)


const VIEW_SHADER := """
shader_type spatial;
// Grass on soil, bare rock, scree and snow, per pixel from the generator's geology map (terrain_geology(), published
// as shader globals), the world normal and height.
uniform float hmax = 1000.0;
uniform int detail_octaves = 0;
uniform float sea_level = -100000.0;
%s
%s
void fragment() {
	vec3 wn = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
	vec3 wp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	if (detail_octaves > 0) {
		// Erosion detail below the vertex spacing; octaves under two pixels fade out.
		float footprint = length(wp - CAMERA_POSITION_WORLD) * 2.0 / (PROJECTION_MATRIX[1][1] * VIEWPORT_SIZE.y);
		wn = terrain_detail_normal(wp, wn, detail_octaves, footprint);
		NORMAL = normalize((VIEW_MATRIX * vec4(wn, 0.0)).xyz);
	}
	vec4 geo = terrain_geology(wp);
	vec3 col = mix(vec3(0.2, 0.3, 0.12), vec3(0.36, 0.33, 0.29), max(geo.y, smoothstep(0.85, 0.7, wn.y)));
	col = mix(col, vec3(0.5, 0.45, 0.38), geo.z);
	col = mix(col, vec3(0.9, 0.9, 0.92), smoothstep(0.8, 0.92, wp.y / hmax) * smoothstep(0.6, 0.8, wn.y));
	// Sand on beaches, darker and greener sediment on the seabed.
	float shore = smoothstep(sea_level + 3.0, sea_level + 1.0, wp.y);
	col = mix(col, mix(vec3(0.72, 0.65, 0.5), vec3(0.2, 0.22, 0.17), smoothstep(sea_level - 0.5, sea_level - 4.0, wp.y)), shore * smoothstep(0.7, 0.9, wn.y));
	ALBEDO = pow(col, vec3(2.2));
	ROUGHNESS = 0.95;
}
"""


func _save_geology(path: String) -> void:
	# Geology map: soil (green, darker where deeper), bare rock (grey), scree (ochre), shaded by the relief; rivers
	# over 0.5 km2 drawn from get_rivers() at their widths times 20.
	var h := gen.get_height_image()
	var geo := gen.get_geology_image()
	var water := gen.get_water_image()
	var g := gen.get_grid_size()
	var cell := gen.cell_size
	var img := Image.create(g.x, g.y, false, Image.FORMAT_RGB8)
	var sun := Vector3(-1, 1.2, -1).normalized()
	for z in g.y:
		for x in g.x:
			var hx := (h.get_pixel(mini(x + 1, g.x - 1), z).r - h.get_pixel(maxi(x - 1, 0), z).r) / (2.0 * cell)
			var hz := (h.get_pixel(x, mini(z + 1, g.y - 1)).r - h.get_pixel(x, maxi(z - 1, 0)).r) / (2.0 * cell)
			var n := Vector3(-hx, 1.0, -hz).normalized()
			var c := geo.get_pixel(x, z)
			var col := Color(0.55, 0.62, 0.35).lerp(Color(0.3, 0.38, 0.18), clampf(c.r / 4.0, 0.0, 1.0))
			col = col.lerp(Color(0.62, 0.6, 0.58), c.g)
			col = col.lerp(Color(0.78, 0.6, 0.32), c.b)
			col = col * (0.35 + 0.8 * maxf(n.dot(sun), 0.0))
			var wd := water.get_pixel(x, z).r if water else 0.0
			if wd > 0.0:
				col = Color(0.55, 0.75, 0.85).lerp(Color(0.05, 0.15, 0.35), clampf(wd / 30.0, 0.0, 1.0))
			img.set_pixel(x, z, col)
	var half := Vector2(gen.size.x, gen.size.y) * 0.5
	for r in gen.get_rivers(5.0e5):
		var pts: PackedVector3Array = r["points"]
		var wd: PackedFloat32Array = r["widths"]
		for k in range(1, pts.size()):
			var a := (Vector2(pts[k - 1].x, pts[k - 1].z) + half) / cell
			var b := (Vector2(pts[k].x, pts[k].z) + half) / cell
			var rad := maxf(wd[k] * 20.0 / cell * 0.5, 0.5)
			for t in 8:
				var q := a.lerp(b, t / 8.0)
				for oz in range(-int(rad), int(rad) + 1):
					for ox in range(-int(rad), int(rad) + 1):
						var px := int(q.x) + ox
						var pz := int(q.y) + oz
						if px >= 0 and pz >= 0 and px < g.x and pz < g.y and ox * ox + oz * oz <= rad * rad + 0.5:
							img.set_pixel(px, pz, Color(0.15, 0.35, 0.75))
	img.resize(g.x * 2, g.y * 2, Image.INTERPOLATE_NEAREST)
	img.save_png(path)
	print("saved ", path)


func _build_view() -> void:
	# A display mesh of the generated ground; the close view uses a finer one. Heights come from sample_heights
	# (rows in parallel), normals from the neighbouring vertices.
	var res := int(args.get("view-res", "2048" if args.has("close") else "1024"))
	var step := WORLD / res
	var n := res + 1
	var heights := gen.sample_heights(Vector2(-WORLD * 0.5, -WORLD * 0.5), step, Vector2i(n, n)).get_data().to_float32_array()
	var hmax := 1.0
	for i in heights.size():
		if is_nan(heights[i]):
			heights[i] = 0.0
		hmax = maxf(hmax, heights[i])
	var verts := PackedVector3Array()
	verts.resize(n * n)
	var norms := PackedVector3Array()
	norms.resize(n * n)
	for z in n:
		var zu := maxi(z - 1, 0) * n
		var zd := mini(z + 1, n - 1) * n
		for x in n:
			var i := z * n + x
			var hx := heights[z * n + mini(x + 1, n - 1)] - heights[z * n + maxi(x - 1, 0)]
			var hz := heights[zd + x] - heights[zu + x]
			verts[i] = Vector3(-WORLD * 0.5 + x * step, heights[i], -WORLD * 0.5 + z * step)
			norms[i] = Vector3(-hx, 2.0 * step, -hz).normalized()
	var idx := PackedInt32Array()
	idx.resize(res * res * 6)
	var k := 0
	for z in res:
		for x in res:
			var i := z * n + x
			idx[k] = i
			idx[k + 1] = i + 1
			idx[k + 2] = i + n
			idx[k + 3] = i + 1
			idx[k + 4] = i + n + 1
			idx[k + 5] = i + n
			k += 6
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = verts
	arrays[Mesh.ARRAY_NORMAL] = norms
	arrays[Mesh.ARRAY_INDEX] = idx
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	var shader := Shader.new()
	shader.code = VIEW_SHADER % [TerrainGenerator3D.get_geology_shader_code(), gen.get_detail_shader_code()]
	var mat := ShaderMaterial.new()
	mat.shader = shader
	mat.set_shader_parameter("hmax", hmax)
	mat.set_shader_parameter("detail_octaves", int(args.get("mdetail", "0")))
	if gen.has_sea_result():
		mat.set_shader_parameter("sea_level", gen.sea_level + gen.height_offset)
	if args.has("landscape"):
		# The ground as a Landscape3D: chunk meshes with LODs at the given spacing (1 m by default).
		var ls := Landscape3D.new()
		ls.cliff_relief = 0.0 # on by default; this bench measures without it
		ls.spacing = float(args["landscape"]) if args["landscape"] != "1" else 1.0
		ls.lod_error = float(args.get("lod-error", "1.0"))
		ls.stream_heights = not args.has("no-stream")
		ls.material = mat
		add_child(ls)
		ls.source = ls.get_path_to(gen)
		ls.rebuild()
		landscape = ls
	else:
		var mi := MeshInstance3D.new()
		mi.mesh = mesh
		mi.material_override = mat
		add_child(mi)
	if ground_mesh:
		ground_mesh.visible = false
	if args.has("coast"):
		# The generator's own water: the sea and the lakes as water surfaces, rivers ending in them.
		var nodes := gen.build_water(self)
		var rivers := gen.build_river_paths(self, float(args.get("river-area", "3e5")))
		print("water nodes %d, rivers %d" % [nodes.size(), rivers.size()])
	else:
		var water := MeshInstance3D.new()
		var plane := PlaneMesh.new()
		plane.size = Vector2(WORLD, WORLD)
		water.mesh = plane
		var wm := StandardMaterial3D.new()
		wm.albedo_color = Color(0.1, 0.2, 0.28)
		wm.roughness = 0.1
		water.material_override = wm
		water.position.y = 2.0
		add_child(water)
	var env := Environment.new()
	# A procedural sky lights both renderers: skylight fills the shadowed slopes, raster through ambient, the path
	# tracer by sampling the sky shader.
	var sky_mat := ProceduralSkyMaterial.new()
	var sky := Sky.new()
	sky.sky_material = sky_mat
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	env.pathtracing_sky_shader_enabled = true
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	env.pathtracing_enabled = not args.has("raster")
	env.pathtracing_samples_per_pixel = int(args.get("spp", "16"))
	env.pathtracing_max_bounces = 2
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.light_energy = 1.6
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 9000.0
	add_child(sun)
	sun.look_at_from_position(Vector3(3000, 900, -2000), Vector3.ZERO)
	var cam := Camera3D.new()
	cam.far = 60000.0 if args.has("coast") else 20000.0
	cam.fov = 50.0
	if args.get("focus", "") == "lake" and gen.get_lake_result_count() > 0:
		# A lake, its dam and outflow, from above the valley below it.
		var l: Dictionary = gen.get_lake_results()[int(args.get("lake", "0"))]
		var c: Vector3 = l["center"]
		var dam: Vector3 = l["dam"]
		var away := Vector3(dam.x - c.x, 0.0, dam.z - c.z).normalized()
		cam.fov = 45.0
		cam.position = c + away * float(args.get("dist", "520")) + Vector3(0, float(args.get("dist", "520")) * 0.5, 0)
		add_child(cam)
		cam.look_at(c)
	elif args.get("focus", "") == "fall":
		# The tallest waterfall the layered rock made, from downstream, its river drawn.
		var falls := gen.get_waterfalls(float(args.get("river-area", "1e5")), 8.0)
		var best: Dictionary = {}
		for f in falls:
			if best.is_empty() or f["height"] * sqrt(f["discharge"]) > best["height"] * sqrt(best["discharge"]):
				best = f
		gen.build_river_paths(self, float(args.get("river-area", "1e5")))
		var top: Vector3 = best["top"]
		var foot: Vector3 = best["bottom"]
		var down := Vector3(foot.x - top.x, 0.0, foot.z - top.z).normalized()
		var d := float(args.get("dist", "160"))
		print("fall %.0f m at %s, %.2f m3/s" % [best["height"], top, best["discharge"]])
		cam.fov = 45.0
		cam.position = foot + down * d + Vector3(0, d * float(args.get("rise", "0.35")), 0)
		add_child(cam)
		cam.look_at((top + foot) * 0.5)
		# Low sun from behind the camera's left shoulder, so the face is lit.
		var back := (cam.position - (top + foot) * 0.5).normalized().rotated(Vector3.UP, 0.6)
		sun.look_at_from_position(foot + Vector3(back.x, 0.0, back.z).normalized() * 3000.0 + Vector3(0, 1600, 0), foot)
	elif args.get("focus", "") == "coast":
		# Low over the sea, looking along the coast at a beach and the shore waves.
		cam.fov = 45.0
		cam.position = Vector3(400, 120, 2350)
		add_child(cam)
		cam.look_at(Vector3(-300, 10, 1500))
	elif args.get("focus", "") == "ground":
		# Standing on a flank of the range, looking across the slope: where vertex spacing shows.
		var at := Vector3(float(args.get("x", "-300")), 0.0, float(args.get("z", "100")))
		at.y = gen.get_height(at) + float(args.get("eye", "3"))
		var to := at + Vector3(float(args.get("dx", "80")), 0.0, float(args.get("dz", "60")))
		to.y = gen.get_height(to)
		cam.fov = 60.0
		cam.near = 0.1
		cam.position = at
		add_child(cam)
		cam.look_at(to)
		# Low raking sun across the view, so facets show.
		var side := Vector3(to.x - at.x, 0.0, to.z - at.z).normalized().rotated(Vector3.UP, float(args.get("sun", "1.4")))
		sun.look_at_from_position(to + side * 3000.0 + Vector3(0, 700, 0), to)
	elif args.has("close"):
		# Close view of one flank, for raster and path traced crops at 100%.
		cam.fov = 40.0
		cam.position = Vector3(700, 900, 1100)
		add_child(cam)
		cam.look_at(Vector3(-200, 450, 200))
	else:
		cam.position = Vector3(1900, 1100, 2900)
		add_child(cam)
		cam.look_at(Vector3(-400, 250, -300))


func _hill_source(height: float, sigma: float) -> Node3D:
	# A round Gaussian hill as a plain height source (any node with get_height(Vector3)).
	var sc := GDScript.new()
	sc.source_code = "extends Node3D\nvar height := 0.0\nvar sigma := 1.0\nfunc get_height(p: Vector3) -> float:\n\treturn height * exp(-(p.x * p.x + p.z * p.z) / (2.0 * sigma * sigma))\n"
	sc.reload()
	var n := Node3D.new()
	n.set_script(sc)
	n.set("height", height)
	n.set("sigma", sigma)
	return n


func _tri_counts(tris: PackedVector3Array) -> Dictionary:
	var out := {}
	for i in range(0, tris.size(), 3):
		var k := "%s|%s|%s" % [tris[i], tris[i + 1], tris[i + 2]]
		out[k] = out.get(k, 0) + 1
	return out


func _edge_key(a: Vector3, b: Vector3) -> String:
	var ka := "%d,%d" % [roundi(a.x * 8.0), roundi(a.z * 8.0)]
	var kb := "%d,%d" % [roundi(b.x * 8.0), roundi(b.z * 8.0)]
	return ka + ";" + kb if ka < kb else kb + ";" + ka


# Edges not shared by exactly two triangles, but for the grid's outer border (shared by one).
func _bad_edges(edges: Dictionary, lo: float, hi: float) -> int:
	var bad := 0
	for k in edges:
		if edges[k] == 2:
			continue
		var pts: PackedStringArray = k.split(";")
		var a := pts[0].split(",")
		var b := pts[1].split(",")
		var ax := float(a[0]) / 8.0
		var az := float(a[1]) / 8.0
		var bx := float(b[0]) / 8.0
		var bz := float(b[1]) / 8.0
		var outer := (ax == bx and (ax == lo or ax == hi)) or (az == bz and (az == lo or az == hi))
		if not (outer and edges[k] == 1):
			bad += 1
	return bad


func _landscape_checks() -> void:
	# Landscape3D: chunk meshes with an LOD chain over the generated ground, coarse here so the checks stay fast.
	var ls := Landscape3D.new()
	ls.cliff_relief = 0.0 # on by default; this bench measures without it
	ls.spacing = float(args.get("spacing", "16"))
	ls.chunk_quads = int(args.get("quads", "16"))
	ls.lod_levels = 4
	ls.lod_error = float(args.get("lod-error", "8"))
	ls.lod_tree = false # the chunk checks first; the quadtree's own below
	add_child(ls)
	ls.source = ls.get_path_to(gen)
	check(ls.rebuild(), "Landscape3D builds from the generator")
	var grid := ls.get_chunk_grid()
	var st: Dictionary = ls.get_stats()
	print("     landscape %dx%d chunks, %d levels, %.1f ms" % [grid.x, grid.y, ls.get_lod_count(), st["build_msec"]])
	# Streaming: the 4 m grid first; a view reads in full only what it shows finer, and never shows coarser than
	# the same view over the ground read in full.
	var unread0: int = st["unread_chunks"]
	check(ls.is_streaming_heights() and unread0 > 0 and unread0 < grid.x * grid.y, "only the 4 m grid read at first (%d of %d chunks unread, detail estimate %.2f m)" % [unread0, grid.x * grid.y, st["detail_estimate"]])
	var sproj := Projection.create_perspective(50.0, 16.0 / 9.0, 0.1, 20000.0)
	var sprobe := Vector3(-300.0, 0.0, 100.0)
	var seye := Transform3D(Basis(), sprobe + Vector3(0, gen.get_height(sprobe) + 30.0, 0)).looking_at(Vector3(1500, 0, 1500))
	ls.update_lods(seye, sproj, 540.0)
	var fullls := Landscape3D.new()
	fullls.cliff_relief = 0.0 # on by default; this bench measures without it
	fullls.spacing = ls.spacing
	fullls.chunk_quads = ls.chunk_quads
	fullls.lod_levels = ls.lod_levels
	fullls.lod_error = ls.lod_error
	fullls.stream_heights = false
	fullls.lod_tree = false
	add_child(fullls)
	fullls.source = fullls.get_path_to(gen)
	fullls.rebuild()
	fullls.update_lods(seye, sproj, 540.0)
	var fine_ok := true
	var not_coarser := true
	var read := 0
	for cz in grid.y:
		for cx in grid.x:
			var c := Vector2i(cx, cz)
			read += 1 if ls.is_chunk_loaded(c) else 0
			fine_ok = fine_ok and (ls.get_chunk_lod(c) >= 2 or ls.is_chunk_loaded(c))
			not_coarser = not_coarser and ls.get_chunk_lod(c) <= fullls.get_chunk_lod(c)
	check(fine_ok and read < grid.x * grid.y, "the view reads in full only chunks it shows finer than 4 m (%d of %d read)" % [read, grid.x * grid.y])
	check(not_coarser, "no chunk is drawn coarser than over the ground read in full")
	fullls.queue_free()
	ls.load_all_heights()
	st = ls.get_stats()
	check(ls.is_fully_loaded() and int(st["unread_chunks"]) == 0, "load_all_heights reads the rest")
	var mono := true
	var coarse_err := 0.0
	for cz in grid.y:
		for cx in grid.x:
			var c := Vector2i(cx, cz)
			mono = mono and ls.get_chunk_lod_error(c, 0) == 0.0
			for l in range(1, ls.get_lod_count()):
				mono = mono and ls.get_chunk_lod_error(c, l) >= ls.get_chunk_lod_error(c, l - 1)
			coarse_err = maxf(coarse_err, ls.get_chunk_lod_error(c, ls.get_lod_count() - 1))
	check(mono, "each coarser level departs at least as far from the ground (worst %.1f m)" % coarse_err)
	var probe := Vector3(-300.0, 0.0, 100.0)
	check(absf(ls.get_height(Vector3(-2048.0 + 64 * ls.spacing, 0, -2048.0 + 64 * ls.spacing)) - gen.get_height(Vector3(-2048.0 + 64 * ls.spacing, 0, -2048.0 + 64 * ls.spacing))) < 0.01, "its heights are the generator's at the grid points")
	# A camera low over the range, looking along it.
	var proj := Projection.create_perspective(50.0, 16.0 / 9.0, 0.1, 20000.0)
	var eye := Transform3D(Basis(), probe + Vector3(0, gen.get_height(probe) + 30.0, 0)).looking_at(Vector3(1500, 0, 1500))
	ls.update_lods(eye, proj, 540.0)
	var lods := {}
	var apart := true
	var masks_ok := true
	for cz in grid.y:
		for cx in grid.x:
			var l := ls.get_chunk_lod(Vector2i(cx, cz))
			lods[l] = lods.get(l, 0) + 1
			var m := ls.get_chunk_edge_mask(Vector2i(cx, cz))
			var nbs := [Vector2i(cx, cz - 1), Vector2i(cx + 1, cz), Vector2i(cx, cz + 1), Vector2i(cx - 1, cz)]
			for s in 4:
				var nb: Vector2i = nbs[s]
				if nb.x < 0 or nb.y < 0 or nb.x >= grid.x or nb.y >= grid.y:
					masks_ok = masks_ok and (m & (1 << s)) == 0
					continue
				var nl := ls.get_chunk_lod(nb)
				apart = apart and absi(nl - l) <= 1
				masks_ok = masks_ok and (((m >> s) & 1) == 1) == (nl > l)
	print("     chunks per level ", lods)
	check(lods.size() >= 3, "near chunks fine, far ones coarse (%d levels in use)" % lods.size())
	check(apart, "neighbouring chunks are at most one level apart")
	check(masks_ok, "edges are stitched exactly where the neighbour is coarser")
	# A StreamingSource3D driving terrain far behind the camera: the ground round it takes the levels a viewer there
	# needs (the nearest view's distance), and goes back once the source is gone.
	var far_at := Vector3(1200.0, 0.0, -1200.0)
	var fc := Vector2i(floori((far_at.x + 2048.0) / (ls.chunk_quads * ls.spacing)), floori((far_at.z + 2048.0) / (ls.chunk_quads * ls.spacing)))
	var before_src := ls.get_chunk_lod(fc)
	var src := StreamingSource3D.new()
	src.systems = StreamingSource3D.SYSTEM_TERRAIN
	add_child(src)
	src.global_position = far_at + Vector3(0, gen.get_height(far_at) + 2.0, 0)
	ls.update_lods(eye, proj, 540.0)
	var with_src := ls.get_chunk_lod(fc)
	src.queue_free()
	remove_child(src)
	ls.update_lods(eye, proj, 540.0)
	check(with_src < before_src and with_src <= 1 and ls.get_chunk_lod(fc) == before_src, "a terrain streaming source far from the camera gets fine ground round it (level %d there, %d without it)" % [with_src, before_src])
	# Watertight: every triangle edge inside the ground is shared by exactly two triangles, at every level and mask.
	var edges := {}
	var tris := 0
	for cz in grid.y:
		for cx in grid.x:
			var t := ls.get_chunk_triangles(Vector2i(cx, cz))
			tris += t.size() / 3
			for i in range(0, t.size(), 3):
				for e in 3:
					var k := _edge_key(t[i + e], t[i + (e + 1) % 3])
					edges[k] = edges.get(k, 0) + 1
	var lo := -2048.0
	var hi := -2048.0 + grid.x * ls.chunk_quads * ls.spacing
	var bad := _bad_edges(edges, lo, hi)
	check(bad == 0, "no cracks: every inner edge is shared by two triangles (%d triangles, %d bad edges)" % [tris, bad])
	st = ls.get_stats()
	var full: int = grid.x * grid.y * ls.chunk_quads * ls.chunk_quads * 2
	check(int(st["triangles"]) < full * 3 / 4, "the LODs draw fewer triangles (%d against %d at full detail)" % [st["triangles"], full])
	# Turning on the spot changes nothing; flying away goes coarse; coming back reuses the kept meshes.
	var builds: int = st["mesh_builds"]
	var switches: int = st["lod_switches"]
	for a in 8:
		ls.update_lods(Transform3D(eye.basis.rotated(Vector3.UP, a * TAU / 8.0), eye.origin), proj, 540.0)
	st = ls.get_stats()
	check(int(st["mesh_builds"]) == builds and int(st["lod_switches"]) == switches, "turning the camera builds and switches nothing (behind keeps its level)")
	ls.update_lods(Transform3D(eye.basis, eye.origin + Vector3(0, 6000, 0)), proj, 540.0)
	var far_tris: int = ls.get_stats()["triangles"]
	ls.update_lods(eye, proj, 540.0)
	st = ls.get_stats()
	check(far_tris < int(st["triangles"]), "from high up it draws fewer triangles (%d against %d)" % [far_tris, st["triangles"]])
	var builds_back: int = st["mesh_builds"]
	ls.update_lods(Transform3D(eye.basis, eye.origin + Vector3(0, 6000, 0)), proj, 540.0)
	ls.update_lods(eye, proj, 540.0)
	check(int(ls.get_stats()["mesh_builds"]) == builds_back, "flying back and forth reuses the kept meshes (%d built in all)" % builds_back)
	# Hysteresis: a small step back and forth at a level boundary does not flip chunks.
	var sw0: int = ls.get_stats()["lod_switches"]
	for i in 6:
		ls.update_lods(Transform3D(eye.basis, eye.origin + Vector3(0, 0, 1.0 if i % 2 == 0 else 0.0)), proj, 540.0)
	check(int(ls.get_stats()["lod_switches"]) - sw0 <= 2, "a 1 m jiggle does not flip levels (%d switches)" % (int(ls.get_stats()["lod_switches"]) - sw0))
	# The quadtree over the coarsest chunks: from high up the far ground is a few tiles, fewer instances, still
	# watertight; low down near ground stays chunks.
	var high := Transform3D(eye.basis, eye.origin + Vector3(0, 6000, 0))
	ls.update_lods(high, proj, 540.0)
	var flat_inst: int = ls.get_stats()["instances"]
	ls.lod_tree = true
	ls.update_lods(high, proj, 540.0)
	var tst: Dictionary = ls.get_stats()
	check(int(tst["tiles"]) > 0 and int(tst["instances"]) < flat_inst, "the quadtree draws far ground as tiles (%d instances, %d tiles, against %d chunks)" % [tst["instances"], tst["tiles"], flat_inst])
	for cam in [high, eye]:
		ls.update_lods(cam, proj, 540.0)
		var tedges := {}
		var tt := ls.get_drawn_triangles()
		for i in range(0, tt.size(), 3):
			for e in 3:
				var k := _edge_key(tt[i + e], tt[i + (e + 1) % 3])
				tedges[k] = tedges.get(k, 0) + 1
		var tbad := _bad_edges(tedges, lo, hi)
		check(tbad == 0, "quadtree from %s: no cracks (%d triangles, %d tiles, %d bad edges)" % ["high up" if cam == high else "low down", tt.size() / 3, ls.get_drawn_tile_count(), tbad])
	# Batches: same-resolution neighbours share one instance and draw exactly the triangles they drew alone.
	for cam in [high, eye]:
		ls.update_lods(cam, proj, 540.0)
		var bst: Dictionary = ls.get_stats()
		var with_b := _tri_counts(ls.get_drawn_triangles())
		ls.batch_quads = 0
		ls.update_lods(cam, proj, 540.0)
		var ust: Dictionary = ls.get_stats()
		var without_b := _tri_counts(ls.get_drawn_triangles())
		ls.batch_quads = 32
		check(with_b == without_b and int(bst["batches"]) > 0 and int(bst["instances"]) < int(ust["instances"]), "batches from %s: the same triangles, fewer instances (%d against %d, %d batches)" % ["high up" if cam == high else "low down", bst["instances"], ust["instances"], bst["batches"]])
	# Paged heights: a pool far smaller than the grid. The 4 m grid stays whole, full pages come in for what the
	# view needs, the pool holds, and the ground drawn stays watertight.
	var pg := Landscape3D.new()
	pg.cliff_relief = 0.0
	pg.spacing = 2.0
	pg.chunk_quads = 32
	pg.lod_levels = 4
	pg.lod_error = 4.0
	pg.height_pool_mb = 0.125
	add_child(pg)
	pg.source = pg.get_path_to(gen)
	pg.rebuild()
	var peye := Transform3D(eye.basis, eye.origin + Vector3(0, 3000, 0)) # high enough that the view needs less than the pool
	pg.update_lods(peye, proj, 540.0)
	var ps: Dictionary = pg.get_stats()
	var pool_pages := int(0.125 * 1024 * 1024 / (4 * 33 * 33))
	check(bool(ps["paged"]) and int(ps["pages"]) > 0, "a grid over its pool is paged (%d pages, %.1f MB of heights for a %.1f MB grid)" % [ps["pages"], ps["height_mb"], pow(pg.get_chunk_grid().x * 32 + 1, 2) * 4.0 / 1048576.0])
	var first_view := pg.get_drawn_triangles()
	var pt := Vector3(-304.0, 0.0, 96.0) # a 4 m grid point: exact whether its chunk is read or not
	print("     paged: %d pages after the first view, %d needed by it" % [ps["pages"], ps["pages"]])
	check(absf(pg.get_height(pt) - gen.get_height(pt)) < 0.05, "paged heights on the 4 m grid are the generator's (%.3f against %.3f)" % [pg.get_height(pt), gen.get_height(pt)])
	for k in 6:
		pg.update_lods(Transform3D(peye.basis, peye.origin + Vector3(300.0 * k, 0, 250.0 * k)), proj, 540.0)
	ps = pg.get_stats()
	var dropped: int = ps["pages_dropped"]
	pg.update_lods(Transform3D(peye.basis, peye.origin + Vector3(1500.0, 0, 1250.0)), proj, 540.0)
	check(int(ps["pages"]) <= maxi(pool_pages, 16) * 3 / 2 and int(ps["pages_dropped"]) > 0, "flying keeps the pool near its size (%d pages, %d dropped, limit %d)" % [ps["pages"], ps["pages_dropped"], pool_pages])
	check(int(pg.get_stats()["pages_dropped"]) - dropped < pool_pages, "standing still drops no more than a pool's worth (%d)" % (int(pg.get_stats()["pages_dropped"]) - dropped))
	var pedges := {}
	var ptt := pg.get_drawn_triangles()
	for i in range(0, ptt.size(), 3):
		for e in 3:
			var k := _edge_key(ptt[i + e], ptt[i + (e + 1) % 3])
			pedges[k] = pedges.get(k, 0) + 1
	var pbad := _bad_edges(pedges, -2048.0, -2048.0 + pg.get_chunk_grid().x * 32 * 2.0)
	check(pbad == 0, "paged: no cracks (%d triangles, %d bad edges)" % [ptt.size() / 3, pbad])
	pg.queue_free()
	# The same ground again: the 4 m grid and the pages come from the world cache, and the view is the same.
	if ProjectSettings.get_setting("world/cache/enabled", true):
		var pc := Landscape3D.new()
		pc.cliff_relief = 0.0
		pc.spacing = 2.0
		pc.chunk_quads = 32
		pc.lod_levels = 4
		pc.lod_error = 4.0
		pc.height_pool_mb = 0.125
		add_child(pc)
		pc.source = pc.get_path_to(gen)
		pc.rebuild()
		pc.update_lods(peye, proj, 540.0)
		var cs: Dictionary = pc.get_stats()
		check(int(cs["pages_loaded"]) > 0 and int(cs["pages_computed"]) == 0 and pc.get_drawn_triangles() == first_view, "paged from the world cache: the same view (%d pages loaded, %d computed, %d triangles)" % [cs["pages_loaded"], cs["pages_computed"], first_view.size() / 3])
		pc.queue_free()
	# Full detail at 1 m over a 1 km square: build time and update cost.
	var big := Landscape3D.new()
	big.cliff_relief = 0.0 # on by default; this bench measures without it
	big.spacing = 1.0
	big.height_image = gen.sample_heights(Vector2(-500, -400), 1.0, Vector2i(1025, 1025))
	big.origin = Vector2(-500, -400)
	add_child(big)
	big.rebuild()
	big.update_lods(eye, proj, 1080.0)
	var first_update: float = big.get_stats()["update_usec"]
	big.update_lods(Transform3D(eye.basis.rotated(Vector3.UP, 0.5), eye.origin), proj, 1080.0)
	var bs: Dictionary = big.get_stats()
	print("     1 km at 1 m: first update with mesh builds %.0f ms" % (first_update / 1000.0))
	var med := []
	for l in big.get_lod_count():
		var e := PackedFloat32Array()
		for cz in big.get_chunk_grid().y:
			for cx in big.get_chunk_grid().x:
				e.append(big.get_chunk_lod_error(Vector2i(cx, cz), l))
		e.sort()
		med.append("%.2f" % e[e.size() / 2])
	print("     1 km at 1 m: median error per level (m) ", med)
	print("     1 km at 1 m: build %.0f ms, update %.0f us, %d triangles drawn, per level %s" % [bs["build_msec"], bs["update_usec"], bs["triangles"], bs["chunks_per_level"]])
	check(int(bs["triangles"]) > 0 and float(bs["update_usec"]) < 5000.0, "1 km at 1 m picks its levels (no builds) in under 5 ms (%.0f us)" % bs["update_usec"])
	big.queue_free()
	ls.queue_free()


func _landscape_collision_checks() -> void:
	# Ground collision: static heightfields at full detail around a target, split like the drawn level 0 mesh.
	var ls := Landscape3D.new()
	ls.cliff_relief = 0.0 # on by default; this bench measures without it
	ls.collision_relief = false # the bare triangles here (--walk-gap measures the drawn relief in the collision)
	ls.spacing = 2.0
	ls.chunk_quads = 32
	ls.collision_radius = 100.0
	ls.collision_layer = 1 << 5 # apart from the bench's own ground
	var target := Node3D.new()
	add_child(target)
	var probe := Vector3(-300.0, 0.0, 100.0)
	target.position = probe + Vector3(0, gen.get_height(probe) + 2.0, 0)
	add_child(ls)
	ls.source = ls.get_path_to(gen)
	ls.collision_target = ls.get_path_to(target)
	ls.rebuild()
	var st: Dictionary = ls.get_stats()
	var size := ls.chunk_quads * ls.spacing
	var o := Vector2(-2048.0, -2048.0)
	var tc := Vector2i(floori((probe.x - o.x) / size), floori((probe.z - o.y) / size))
	check(int(st["collision_tiles"]) > 0 and ls.is_chunk_loaded(tc) and ls.has_chunk_collision(tc), "ground collision built under the target at once, read in full (%d tiles, %.1f ms)" % [st["collision_tiles"], float(st["collision_usec"]) / 1000.0])
	ls.load_all_heights()
	ls.update_collision()
	var grid := ls.get_chunk_grid()
	var cover := true
	var tiles := 0
	for cz in grid.y:
		for cx in grid.x:
			var r := Rect2(o + Vector2(cx, cz) * size, Vector2(size, size))
			var q := Vector2(clampf(probe.x, r.position.x, r.end.x), clampf(probe.z, r.position.y, r.end.y))
			var d := q.distance_to(Vector2(probe.x, probe.z))
			var has := ls.has_chunk_collision(Vector2i(cx, cz))
			tiles += 1 if has else 0
			cover = cover and (has == (d <= ls.collision_radius) or (has and d <= ls.collision_radius * 1.25))
	check(cover, "tiles cover the chunks within the radius and none past 1.25 x (%d tiles)" % tiles)
	await get_tree().physics_frame
	await get_tree().physics_frame
	var space := get_world_3d().direct_space_state
	var h := func(i: int, j: int) -> float: return ls.get_height(Vector3(o.x + i * ls.spacing, 0, o.y + j * ls.spacing))
	var worst := 0.0
	var missed := 0
	var other := 0.0
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for k in 400:
		# Grid points, edge midpoints and cell centres, where the drawn triangles are known exactly.
		var i := floori((probe.x - o.x) / ls.spacing) + rng.randi_range(-40, 40)
		var j := floori((probe.z - o.y) / ls.spacing) + rng.randi_range(-40, 40)
		var kind := k % 3
		var fx := float(i) + (0.5 if kind != 0 else 0.0)
		var fz := float(j) + (0.5 if kind == 2 else 0.0)
		var want: float = h.call(i, j)
		if kind == 1:
			want = 0.5 * (h.call(i, j) + h.call(i + 1, j))
		elif kind == 2:
			want = 0.5 * (h.call(i, j) + h.call(i + 1, j + 1)) if (i + j) % 2 == 0 else 0.5 * (h.call(i + 1, j) + h.call(i, j + 1))
			other = maxf(other, absf(0.5 * (h.call(i, j) + h.call(i + 1, j + 1)) - 0.5 * (h.call(i + 1, j) + h.call(i, j + 1))))
		var p := Vector3(o.x + fx * ls.spacing, 0, o.y + fz * ls.spacing)
		var hit := space.intersect_ray(PhysicsRayQueryParameters3D.create(Vector3(p.x, want + 50.0, p.z), Vector3(p.x, want - 50.0, p.z), 1 << 5))
		if hit.is_empty():
			missed += 1
		else:
			worst = maxf(worst, absf(hit["position"].y - want))
	check(missed == 0 and worst < 0.01, "rays land on the drawn triangles, diagonals included (worst %.4f m, %d missed of 400; the other split is up to %.2f m off)" % [worst, missed, other])
	var far := probe + Vector3(600.0, 0, 0)
	var far_hit := space.intersect_ray(PhysicsRayQueryParameters3D.create(far + Vector3(0, 3000, 0), far - Vector3(0, 3000, 0), 1 << 5))
	check(far_hit.is_empty(), "no collision past the radius")
	# Moving on frees the old tiles and builds the new ones.
	target.position = far + Vector3(0, gen.get_height(far) + 2.0, 0)
	ls.update_collision()
	st = ls.get_stats()
	var ftc := Vector2i(floori((far.x - o.x) / size), floori((far.z - o.y) / size))
	check(ls.has_chunk_collision(ftc) and not ls.has_chunk_collision(tc), "the tiles follow the target (%d tiles, %.1f ms to move)" % [st["collision_tiles"], float(st["collision_usec"]) / 1000.0])
	ls.collision_enabled = false
	check(int(ls.get_stats()["collision_tiles"]) == 0, "collision off frees every tile")
	# Cost at game settings: 1 m spacing, 64-quad chunks, 192 m radius, ground read in full; a 64 m step.
	var game := Landscape3D.new()
	game.cliff_relief = 0.0 # on by default; this bench measures without it
	game.collision_target = NodePath()
	add_child(game)
	game.source = game.get_path_to(gen)
	game.stream_heights = false
	game.collision_enabled = false
	game.rebuild()
	game.collision_target = game.get_path_to(target)
	target.position = probe + Vector3(0, gen.get_height(probe) + 2.0, 0)
	game.collision_enabled = true
	game.update_collision()
	var first: float = game.get_stats()["collision_usec"]
	target.position += Vector3(64.0, 0, 0)
	game.update_collision()
	var gs: Dictionary = game.get_stats()
	print("     collision at 1 m, 192 m radius: %d tiles, %.1f ms all at once, %.1f ms for a 64 m step" % [gs["collision_tiles"], first / 1000.0, float(gs["collision_usec"]) / 1000.0])
	game.queue_free()
	ls.queue_free()
	target.queue_free()



func _walk_gap() -> void:
	# --walk-gap: what a foot stands on against what is drawn, along walks over the bench range. At each step: the
	# drawn ground (the heightfield's triangles, split as the mesh is, plus WorldGround.relief_at: the cliff, bank and
	# terracette relief the vertex shader adds) and the physics collision under it (a ray on the PhysX heightfield
	# tiles). Gaps by slope class: under 30 degrees (paths, meadows), 30 to 45 (steep grass, where the terracettes are;
	# a character controller's default floor limit is 45), over 45 (faces nobody walks). Run with the collision's relief
	# off (the bare heightfield, as before 3 Dec) and on (Landscape3D.collision_relief).
	for with_relief in [false, true]:
		var ls := Landscape3D.new()
		ls.collision_radius = 700.0
		ls.collision_layer = 1 << 5
		ls.collision_relief = with_relief
		ls.collision_relief_radius = 700.0 # the whole walk, to measure the gap (the default 64 m is the near ring)
		var target := Node3D.new()
		add_child(target)
		target.position = Vector3(0, gen.get_height(Vector3()) + 2.0, 0)
		add_child(ls)
		ls.source = ls.get_path_to(gen)
		ls.collision_target = ls.get_path_to(target)
		ls.stream_heights = false
		ls.rebuild()
		ls.load_all_heights()
		ls.collision_enabled = false
		var t0 := Time.get_ticks_usec()
		ls.collision_enabled = true
		ls.update_collision()
		var build_ms := (Time.get_ticks_usec() - t0) / 1000.0
		var tiles: int = ls.get_stats()["collision_tiles"]
		for i in 3:
			await get_tree().physics_frame
		var space := get_world_3d().direct_space_state
		var ground: Object = WorldContracts.get_ground()
		var o := Vector2(-2048.0, -2048.0)
		var sp := ls.spacing
		var gh := func(i: int, j: int) -> float: return ls.get_height(Vector3(o.x + i * sp, 0, o.y + j * sp))
		var tri := func(p: Vector3) -> float:
			var fx := (p.x - o.x) / sp
			var fz := (p.z - o.y) / sp
			var i := floori(fx)
			var j := floori(fz)
			var u := fx - i
			var v := fz - j
			var h00: float = gh.call(i, j)
			var h10: float = gh.call(i + 1, j)
			var h01: float = gh.call(i, j + 1)
			var h11: float = gh.call(i + 1, j + 1)
			if (i + j) % 2 == 0:
				# diagonal (i, j) to (i + 1, j + 1)
				return h00 + u * (h10 - h00) + v * (h11 - h10) if u >= v else h00 + v * (h01 - h00) + u * (h11 - h01)
			# diagonal (i + 1, j) to (i, j + 1)
			return h00 + u * (h10 - h00) + v * (h01 - h00) if u + v <= 1.0 else h11 + (1.0 - u) * (h01 - h11) + (1.0 - v) * (h10 - h11)
		var classes := ["under 30", "30 to 45", "over 45"]
		var worst := [0.0, 0.0, 0.0]
		var gsum := [0.0, 0.0, 0.0]
		var over5 := [0, 0, 0]
		var count := [0, 0, 0]
		var worst_at := [Vector3(), Vector3(), Vector3()]
		var missed := 0
		var step := float(args.get("walk-step", "0.5"))
		for w in 6:
			var a := deg_to_rad(30.0 * w + 7.0)
			var dir := Vector3(cos(a), 0, sin(a))
			var t := -600.0
			while t <= 600.0:
				var p := dir * t
				t += step
				var hf: float = tri.call(p)
				if is_nan(hf):
					continue
				var e := 0.5
				var gx: float = (ls.get_height(p + Vector3(e, 0, 0)) - ls.get_height(p - Vector3(e, 0, 0))) / (2.0 * e)
				var gz: float = (ls.get_height(p + Vector3(0, 0, e)) - ls.get_height(p - Vector3(0, 0, e))) / (2.0 * e)
				var slope := rad_to_deg(atan(sqrt(gx * gx + gz * gz)))
				var k := 0 if slope < 30.0 else (1 if slope < 45.0 else 2)
				var hit := space.intersect_ray(PhysicsRayQueryParameters3D.create(Vector3(p.x, hf + 30.0, p.z), Vector3(p.x, hf - 30.0, p.z), 1 << 5))
				if hit.is_empty():
					missed += 1
					continue
				var r: Vector2 = ground.relief_at(Vector3(p.x, hf, p.z), true, false) if ground else Vector2()
				var drawn := hf + (r.x if is_finite(r.x) else 0.0)
				var g := absf(drawn - float(hit["position"].y))
				count[k] += 1
				gsum[k] += g
				if g > 0.05:
					over5[k] += 1
				if g > worst[k]:
					worst[k] = g
					worst_at[k] = Vector3(p.x, hf, p.z)
		print("     collision relief %s: %d tiles in %.0f ms; 6 walks of 1.2 km at %.2f m steps, %d rays missed" % ["on" if with_relief else "off", tiles, build_ms, step, missed])
		for k in 3:
			print("       slope %s: %d steps, drawn vs collision worst %.3f m (at %s), mean %.3f m, %.1f%% over 5 cm" % [classes[k], count[k], worst[k], worst_at[k], gsum[k] / maxi(count[k], 1), 100.0 * over5[k] / maxi(count[k], 1)])
		ls.queue_free()
		target.queue_free()
		await get_tree().process_frame

func _deposition_checks() -> void:
	# Deposition (Yuan et al. 2019): off changes nothing. On, with the ranges rising out of ground that does not rise
	# (base_uplift 0), the rivers leaving the mountains drop sediment and build alluvial plains; where everything
	# rises, it steepens the rivers instead, so the range stands higher (relief grows with 1 + G).
	var before := _hash(gen.get_height_image())
	var r0 := _valley_report()
	gen.deposition = 0.0
	gen.generate()
	check(_hash(gen.get_height_image()) == before, "deposition 0 leaves the terrain byte for byte")
	gen.deposition = 0.5
	gen.generate()
	var r1 := _valley_report()
	check(r1["highest"] > r0["highest"], "where all the ground rises, deposition steepens the rivers (highest %.0f m against %.0f m)" % [r1["highest"], r0["highest"]])
	check(r1["msec"] < r0["msec"] * 1.6, "deposition costs under 60%% more time (%.0f against %.0f ms)" % [r1["msec"], r0["msec"]])
	gen.base_uplift = 0.0
	gen.deposition = 0.0
	gen.generate()
	var b0 := _valley_report()
	gen.deposition = 0.5
	gen.generate()
	var b1 := _valley_report()
	check(b1["alluvium_share"] > b0["alluvium_share"] + 0.05, "below ranges on still ground, deposition spreads alluvium (%.0f%% of the land on over 1 m, against %.0f%%)" % [100.0 * b1["alluvium_share"], 100.0 * b0["alluvium_share"]])
	gen.base_uplift = 0.1
	gen.deposition = 0.0
	gen.generate()


func _sand_sea_checks() -> void:
	# Sand seas (TerrainDuneSea, Paris et al. 2019): none while the rect is empty; over a rect, dunes with real relief,
	# the same for the same seed, and nothing outside it.
	var before := _hash(gen.get_height_image())
	gen.sand_seas_enabled = false
	gen.generate()
	check(_hash(gen.get_height_image()) == before, "an empty sand_sea_rect leaves the terrain byte for byte")
	gen.sand_seas_enabled = true
	gen.sand_sea_rect = Rect2(1000, 800, 900, 900)
	gen.sand_sea_scale = 4.0
	gen.sand_sea_depth = 12.0
	gen.sand_sea_steps = 120
	# The plain sea first (one scale of dunes); compound dunes are checked after.
	gen.sand_sea_compound = false
	gen.generate()
	var first := _hash(gen.get_height_image())
	var vals := PackedFloat32Array()
	for i in 400:
		var p := Vector3(1200 + (i % 20) * 25.0, 0, 1000 + (i / 20) * 25.0)
		vals.append(gen.get_sand_sea_height(p))
	var mean := 0.0
	for v in vals:
		mean += v
	mean /= vals.size()
	var dev := 0.0
	for v in vals:
		dev += (v - mean) * (v - mean)
	dev = sqrt(dev / vals.size())
	check(gen.get_last_sand_sea_max() > 12.0, "the sand sea builds dunes higher than its cover (%.1f m over 12 m, %.0f ms)" % [gen.get_last_sand_sea_max(), gen.get_last_sand_sea_msec()])
	check(dev > 2.0, "its dunes have relief (sand %.1f m, spread %.1f m)" % [mean, dev])
	check(gen.get_sand_sea_height(Vector3(0, 0, 0)) == 0.0 and gen.get_sand_sea_height(Vector3(1450, 0, 750)) == 0.0, "no sand outside the rect")
	# The cross-section along the wind (+x): long gentle stoss slopes and short slip faces at the repose (the shear
	# over the dunes), not ridges with the same slope both ways. Slopes over 8 m (two cells), where there is sand.
	var rising := 0
	var falling := 0
	var lee := PackedFloat32Array()
	for row in 13:
		var z := 1000.0 + row * 50.0
		for i in 125:
			var x := 1200.0 + i * 4.0
			var a := gen.get_sand_sea_height(Vector3(x - 4.0, 0, z))
			var b := gen.get_sand_sea_height(Vector3(x + 4.0, 0, z))
			if a + b < 1.0:
				continue
			var g := (b - a) / 8.0
			if g > 0.08:
				rising += 1
			elif g < -0.08:
				falling += 1
				lee.append(-g)
	lee.sort()
	var lee90 := rad_to_deg(atan(lee[int(lee.size() * 0.9)])) if lee.size() > 0 else 0.0
	var stoss_share := float(rising) / maxf(rising + falling, 1)
	check(stoss_share > 0.55 and lee90 > 25.0 and lee90 < 36.0, "the dunes rise gently into the wind and drop at the repose past the crest (stoss %.0f%% of the sloping sand, lee 90th percentile %.0f deg)" % [stoss_share * 100.0, lee90])
	gen.generate()
	check(_hash(gen.get_height_image()) == first, "the same seed gives the same sand sea")
	# Compound dunes: large dunes under the ordinary ones, so the sand varies more over a few hundred metres (the
	# spread of 200 m means) while the ordinary dunes keep their slip faces.
	# The large dunes take the full steps to grow apart.
	gen.sand_sea_steps = 300
	gen.sand_sea_edge = 60.0 # the default 300 m fade covers most of this small sea
	gen.generate()
	var plain_big := _sea_spread_big()
	gen.sand_sea_compound = true
	gen.generate()
	var comp_big := _sea_spread_big()
	var comp_hash := _hash(gen.get_height_image())
	gen.generate()
	check(_hash(gen.get_height_image()) == comp_hash, "the same seed gives the same compound sea")
	gen.sand_sea_steps = 120
	gen.sand_sea_edge = 300.0
	gen.generate()
	check(comp_big > plain_big * 1.3, "compound dunes: large dunes under the ordinary ones (power at 267-800 m over 80-200 m %.2f, against %.2f plain, %.0f ms)" % [comp_big, plain_big, gen.get_last_sand_sea_msec()])
	_nebkha_checks()
	_oasis_checks()
	_sun_horizon_checks()
	gen.sand_sea_rect = Rect2()
	gen.generate()


# How much the large dunes weigh against the ordinary ones: power of the sand along the wind (rows of 200 samples 4 m
# apart over the sea's middle, a direct Fourier sum) at wavelengths of 267-800 m over that at 80-200 m.
func _sea_spread_big() -> float:
	var big := 0.0
	var small := 0.0
	for row in 16:
		var z := 880.0 + row * 46.0
		var v := PackedFloat32Array()
		for i in 200:
			v.append(gen.get_sand_sea_height(Vector3(1050.0 + i * 4.0, 0, z)))
		for k in range(1, 11):
			var re := 0.0
			var im := 0.0
			for i in 200:
				var a := TAU * k * i / 200.0
				re += v[i] * cos(a)
				im += v[i] * sin(a)
			if k <= 3:
				big += re * re + im * im
			else:
				small += re * re + im * im
	return big / maxf(small, 0.001)


func _spread(p_v: PackedFloat32Array) -> float:
	var m := 0.0
	for v in p_v:
		m += v
	m /= p_v.size()
	var d := 0.0
	for v in p_v:
		d += (v - m) * (v - m)
	return sqrt(d / p_v.size())


func _oasis_checks() -> void:
	# Oases: springs on the sea's deepest interdune floors, and hollows carved to OasisSprings3D's pools: the bed
	# meets the water at 0.92 of the outline (the outline itself just above the water), deep in the middle.
	var springs := gen.get_springs()
	check(springs.size() > 0 and springs.size() <= gen.oasis_count, "springs on the sand sea's low floors (%d)" % springs.size())
	if springs.is_empty() or not ClassDB.class_exists("OasisSprings3D"):
		return
	var oasis: Node3D = ClassDB.instantiate("OasisSprings3D")
	oasis.seabed_from_floor = false
	add_child(oasis)
	oasis.spring_source = oasis.get_path_to(gen)
	gen.oasis_springs = gen.get_path_to(oasis)
	gen.generate()
	var ok: bool = oasis.get_pool_count() == gen.get_springs().size()
	var worst_in := -100.0
	var worst_out := 100.0
	var shallowest := 100.0
	for i in oasis.get_pool_count():
		var line: PackedVector2Array = oasis.get_outline(i)
		var c := Vector2.ZERO
		for q in line:
			c += q
		c /= line.size()
		var level: float = gen.get_springs()[i].y
		for q in line:
			var inner := c + (q - c) * 0.85
			worst_in = maxf(worst_in, gen.get_height(Vector3(inner.x, 0, inner.y)) - level)
			worst_out = minf(worst_out, gen.get_height(Vector3(q.x, 0, q.y)) - level)
		shallowest = minf(shallowest, level - gen.get_height(Vector3(c.x, 0, c.y)))
	check(ok and worst_in < 0.0 and worst_out > 0.0 and shallowest > 0.5, "oasis hollows meet the water inside the outline (bed at 0.85 of it %.2f m under the water at most, the outline %.2f m over it at least, %.1f m deep in the middle at least)" % [-worst_in, worst_out, shallowest])
	gen.oasis_springs = NodePath()
	oasis.queue_free()
	gen.generate()


func _sun_horizon_checks() -> void:
	# Far sun shadows: the horizon map toward a low sun matches a brute-force march over the ground (8 m steps).
	var to_sun := Vector3(cos(0.6), 0.25, sin(0.6)).normalized()
	check(gen.update_sun_horizon(to_sun), "the sun's horizon map builds (%.0f ms)" % gen.get_last_sun_horizon_msec())
	check(not gen.update_sun_horizon(to_sun), "and is not rebuilt while the azimuth holds")
	var img := gen.get_sun_horizon_image()
	if img == null:
		return
	var d := Vector2(to_sun.x, to_sun.z).normalized()
	var u := Vector2(-d.y, d.x)
	var rect := gen.get_world_rect()
	var s0 := INF
	var t0 := INF
	var s1 := -INF
	var t1 := -INF
	for k in 4:
		var q := rect.position + Vector2(rect.size.x if k & 1 else 0.0, rect.size.y if k & 2 else 0.0)
		s0 = minf(s0, q.dot(d))
		t0 = minf(t0, q.dot(u))
		s1 = maxf(s1, q.dot(d))
		t1 = maxf(t1, q.dot(u))
	var err := 0.0
	var n := 0
	for i in 40:
		var p := rect.position + rect.size * Vector2(0.2 + 0.6 * fmod(i * 0.618, 1.0), 0.2 + 0.6 * fmod(i * 0.382 + 0.1, 1.0))
		var h0 := gen.get_height(Vector3(p.x, 0, p.y))
		var best := -1.0
		var best_k := 0
		for k in range(1, 400):
			var q := p + d * (k * 8.0)
			if not rect.has_point(q):
				break
			var tq := (gen.get_height(Vector3(q.x, 0, q.y)) - h0) / (k * 8.0)
			if tq > best:
				best = tq
				best_k = k
		var px := (p.dot(d) - s0) / gen.sky_cell
		var py := (p.dot(u) - t0) / gen.sky_cell
		var m := img.get_pixel(clampi(roundi(px), 0, img.get_width() - 1), clampi(roundi(py), 0, img.get_height() - 1)).r
		# Shadows cast from 200 m and more (the far shadows' work; near the 8 m grid's own smoothing shows).
		if best > 0.02 and best_k >= 25:
			err += absf(atan(m) - atan(best))
			n += 1
	check(n > 5 and rad_to_deg(err / n) < 1.5, "its horizons match a march over the ground (mean %.2f deg over %d points shaded from 200 m or more)" % [rad_to_deg(err / maxf(n, 1)), n])


func _nebkha_checks() -> void:
	# Nebkhas (Hesp 1981; Tengberg 1995): mounds on the sea's thin sand only, 0.4 to 2 m, longer downwind (+x) than
	# upwind, part of get_height, and none at density 0. A sand_sea_mask keeps the sand inside it.
	var r := gen.sand_sea_rect
	var neb := gen.get_nebkhas(r)
	var thin := 0
	var sizes := true
	var lee_longer := 0
	var lone := 0
	var tailed := 0
	for n in neb:
		var p := Vector3(n.x, 0, n.z)
		if gen.get_sand_sea_height(p) < 3.0:
			thin += 1
		sizes = sizes and n.w >= 0.17 and n.w <= 3.51 and gen.get_nebkha_height(p) >= n.w - 0.01
		# Mounds standing alone (none within 20 m), so a neighbour's tail does not reach the samples.
		var alone := true
		for m in neb:
			if m != n and Vector2(m.x - n.x, m.z - n.z).length() < 20.0:
				alone = false
				break
		if not alone:
			continue
		lone += 1
		var up := gen.get_nebkha_height(p + Vector3(-1.5 * n.w, 0, 0))
		var down := gen.get_nebkha_height(p + Vector3(1.5 * n.w, 0, 0))
		if down >= up - 0.001:
			lee_longer += 1
		if down > up + 0.01:
			tailed += 1
	check(neb.size() > 20 and thin == neb.size(), "nebkhas lie on the sea's thin sand (%d mounds, %d on sand under 3 m)" % [neb.size(), thin])
	check(sizes and lone > 5 and lee_longer == lone and tailed * 3 >= lone, "each is 0.2 to 3.5 m high at its plant, never higher upwind, some with a tail downwind (sizes %s, %d of %d lone mounds never higher upwind, %d with a tail)" % [sizes, lee_longer, lone, tailed])
	if neb.size() > 0:
		var n0: Vector4 = neb[0]
		var p0 := Vector3(n0.x, 0, n0.z)
		var with_mound := gen.get_height(p0)
		var mound := gen.get_nebkha_height(p0) # its own or a neighbour's tail over it, whichever is higher
		gen.nebkha_density = 0.0
		gen.generate()
		var rise := with_mound - gen.get_height(p0)
		check(gen.get_nebkhas(r).is_empty() and absf(rise - mound) < 0.01, "get_height carries the mounds (%.2f m higher with them, mound sand %.2f m) and density 0 builds none" % [rise, mound])
		gen.nebkha_density = 1.0
	# A mask covering the left half only: no sand on the right.
	var mask := Image.create(64, 64, false, Image.FORMAT_R8)
	for y in 64:
		for x in 64:
			mask.set_pixel(x, y, Color(clampf((40.0 - x) / 16.0, 0.0, 1.0), 0, 0))
	gen.sand_sea_mask = mask
	gen.generate()
	var left := 0.0
	var right := 0.0
	for i in 100:
		var z := r.position.y + 100.0 + (i % 10) * 70.0
		left += gen.get_sand_sea_height(Vector3(r.position.x + 150.0 + (i / 10) * 25.0, 0, z))
		right += gen.get_sand_sea_height(Vector3(r.position.x + r.size.x * 0.75 + (i / 10) * 15.0, 0, z))
	check(left > 200.0 and right < 1.0, "a sand_sea_mask keeps the sand inside it (%.0f m summed inside, %.1f m outside)" % [left, right])
	gen.sand_sea_mask = null


# Valley floors: how much of the land below the mountains is flat, how deep its alluvium, by drainage area.
func _valley_report() -> Dictionary:
	var g := gen.get_grid_size()
	var cell := gen.cell_size
	var hi := gen.get_height_image().get_data().to_float32_array()
	var ar := gen.get_drainage_image().get_data().to_float32_array()
	var sd := gen.get_sediment_image().get_data().to_float32_array()
	var land := 0
	var flat := 0
	var floor_cells := 0
	var floor_flat := 0
	var floor_sed := 0.0
	var hmax := 0.0
	for i in hi.size():
		hmax = maxf(hmax, hi[i])
	for z in range(1, g.y - 1):
		for x in range(1, g.x - 1):
			var i := z * g.x + x
			if hi[i] <= gen.sea_level + 0.5:
				continue
			land += 1
			var sx := (hi[i + 1] - hi[i - 1]) / (2.0 * cell)
			var sz := (hi[i + g.x] - hi[i - g.x]) / (2.0 * cell)
			var slope := sqrt(sx * sx + sz * sz)
			if slope < 0.03:
				flat += 1
			if ar[i] > 2.0e6:
				floor_cells += 1
				floor_sed += sd[i]
				if slope < 0.03:
					floor_flat += 1
	var deep := 0
	var smax := 0.0
	for i in sd.size():
		smax = maxf(smax, sd[i])
		if sd[i] > 1.0 and hi[i] > gen.sea_level + 0.5:
			deep += 1
	var r := {
		"alluvium_share": float(deep) / maxi(land, 1),
		"alluvium_max": smax,
		"msec": gen.get_last_generate_msec(),
		"highest": hmax,
		"flat_land": float(flat) / maxi(land, 1),
		"valley_flat": float(floor_flat) / maxi(floor_cells, 1),
		"valley_alluvium": floor_sed / maxi(floor_cells, 1),
	}
	print("deposition %.2f: %.0f ms, highest %.0f m, land under 3%% slope %.1f%%, valley cells (>2 km2) under 3%% %.1f%%, mean alluvium on them %.1f m, land on over 1 m of sediment %.1f%% (deepest %.0f m)" % [gen.deposition, r["msec"], hmax, 100.0 * r["flat_land"], 100.0 * r["valley_flat"], r["valley_alluvium"], 100.0 * r["alluvium_share"], smax])
	return r


func _strata_checks() -> void:
	# Layered rock: rivers step down over hard bands as waterfalls; off, the strata settings change nothing.
	gen.generate()
	var base := gen.get_height_image().get_data()
	gen.strata_hardness = 50.0
	gen.generate()
	check(gen.get_height_image().get_data() == base and gen.get_waterfalls().is_empty(), "strata off: its settings leave the ground as it was, no waterfalls")
	gen.strata_hardness = 100.0
	gen.strata_enabled = true
	gen.generate()
	var t := gen.get_last_generate_msec()
	var falls := gen.get_waterfalls(1.0e5, 8.0)
	var tall := 0
	var in_band := 0
	# The river's own cells above each lip (get_river_sites numbers them as get_waterfalls does).
	var course := {}
	for s in gen.get_river_sites(1.0e5, 0.0, 100.0):
		course[Vector2i(s["river"], s["index"])] = s["position"]
	for f in falls:
		if f["height"] >= 15.0:
			tall += 1
		# The face cuts a hard band: hard rock within the face or just above the lip (a lip that has just broken
		# off stands on the soft rock under it for a while). Above the lip is up the river's own course, its last
		# three cells: a river that bends round the band's edge leaves it to one side of the face's straight line
		# back (a 16 m step below a band two cells up the bend read as no band).
		var hard := 0.0
		for k in 13:
			hard = maxf(hard, gen.get_rock_hardness(f["top"].lerp(f["bottom"], -2.0 + k / 4.0)))
		for k in range(1, 4):
			var up := Vector2i(f["river"], int(f["index"]) - k)
			if f["river"] >= 0 and course.has(up):
				hard = maxf(hard, gen.get_rock_hardness(course[up]))
		if hard > 0.5:
			in_band += 1
	check(tall >= 3, "strata: rivers step down over waterfalls (%d of 8 m or more, %d of 15 m or more)" % [falls.size(), tall])
	check(falls.size() > 0 and in_band == falls.size(), "strata: every waterfall cuts a hard band (%d of %d)" % [in_band, falls.size()])
	# River sites for lakes and falls: every waterfall lip shows up with its discharge and a drop at least its height.
	var sites := gen.get_river_sites(1.0e5, 0.0, 100.0)
	var found := 0
	for f in falls:
		for s in sites:
			if s["river"] == f["river"] and s["index"] == f["index"]:
				if absf(float(s["discharge"]) - float(f["discharge"])) < 1e-4 and float(s["drop"]) >= float(f["height"]) - 1.0:
					found += 1
				break
	var wet := gen.get_river_sites(1.0e5, 1.0, 100.0)
	var dry_ok := true
	for s in wet:
		dry_ok = dry_ok and float(s["discharge"]) >= 1.0
	check(falls.size() > 0 and found == falls.size() and wet.size() < sites.size() and dry_ok, "river sites list every fall lip with its discharge and drop, and filter by discharge (%d sites, %d over 1 m3/s)" % [sites.size(), wet.size()])
	# No hard pinnacles: ground steeper than 60 degrees stays rare (the river faces), as without the bands.
	var cs := 16.0
	var steep := 0
	var total := 0
	for z in range(4, 252, 2):
		for x in range(4, 252, 2):
			var q := Vector3(-WORLD * 0.5 + x * cs, 0, -WORLD * 0.5 + z * cs)
			var h0 := gen.get_base_height(q)
			var gx := (gen.get_base_height(q + Vector3(cs, 0, 0)) - gen.get_base_height(q - Vector3(cs, 0, 0))) / (2.0 * cs)
			var gz := (gen.get_base_height(q + Vector3(0, 0, cs)) - gen.get_base_height(q - Vector3(0, 0, cs))) / (2.0 * cs)
			if h0 > 5.0:
				total += 1
				if sqrt(gx * gx + gz * gz) > tan(deg_to_rad(60.0)):
					steep += 1
	check(steep < total / 200, "strata: no rock pinnacles (%.2f%% of the ground over 60 degrees)" % [100.0 * steep / maxi(total, 1)])
	var first := gen.get_height_image().get_data()
	gen.generate()
	check(gen.get_height_image().get_data() == first and gen.get_waterfalls(1.0e5, 8.0).size() == falls.size(), "strata: deterministic")
	print("     strata generate %.0f ms" % t)
	gen.strata_enabled = false
	gen.generate()
	check(gen.get_height_image().get_data() == base and gen.get_rock_hardness(Vector3.ZERO) == 0.0, "strata off again: the same ground, no hardness map")


func _peak_month(m: PackedFloat32Array) -> int:
	var best := 0
	for k in 12:
		if m[k] > m[best]:
			best = k
	return best


func _runoff_checks() -> void:
	# Rivers fed by rain and snowmelt from the climate (McCabe and Markstrom 2007 balance, Hock 1999 melt).
	gen.climate_recipe = null
	gen.generate()
	check(not gen.has_runoff() and is_equal_approx(gen.get_runoff_at(Vector3.ZERO), gen.river_runoff), "runoff: without a climate, rivers keep river_runoff")
	var cold := ClimateRecipe.new()
	cold.temperature_january = -4.0
	cold.temperature_july = 15.0
	cold.precipitation = 1100.0
	gen.climate_recipe = cold
	gen.generate()
	var rivers := gen.get_rivers(1.0e5)
	var trunk: Dictionary = rivers[0]
	var m: PackedFloat32Array = trunk["monthly_discharge"]
	var mean := 0.0
	var days := [31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31]
	for k in 12:
		mean += m[k] * days[k] / 365.0
	check(gen.has_runoff() and absf(mean - trunk["discharge"]) < 0.01 * trunk["discharge"], "runoff: annual discharge is the mean of the months (%.3f, %.3f m3/s)" % [trunk["discharge"], mean])
	var peak := _peak_month(m)
	check(peak >= 2 and peak <= 5 and m[peak] > 2.0 * m[7], "runoff: cold climate, the snowmelt flood in spring (peak month %d, %.3f against %.3f in August)" % [peak + 1, m[peak], m[7]])
	# Snow lies longer and deeper up the range.
	var low := Vector3.ZERO
	var high := Vector3.ZERO
	for z in range(-1900, 1900, 64):
		for x in range(-1900, 1900, 64):
			var q := Vector3(x, 0, z)
			q.y = gen.get_base_height(q)
			if low == Vector3.ZERO or q.y < low.y:
				low = q
			if q.y > high.y:
				high = q
	var months_low := 0
	var months_high := 0
	for k in 12:
		months_low += 1 if gen.get_snow_water_at(low, k) > 1.0 else 0
		months_high += 1 if gen.get_snow_water_at(high, k) > 1.0 else 0
	check(gen.get_snow_water_at(high, 2) > gen.get_snow_water_at(low, 2) and months_high >= months_low, "runoff: snow lies deeper and longer up the range (March %.0f mm at %.0f m, %.0f mm at %.0f m)" % [gen.get_snow_water_at(high, 2), high.y, gen.get_snow_water_at(low, 2), low.y])
	check(gen.get_mean_runoff() > 0.2 * cold.precipitation and gen.get_mean_runoff() < 1.5 * cold.precipitation, "runoff: mean runoff %.0f mm a year of %.0f mm of precipitation (more on the range)" % [gen.get_mean_runoff(), cold.precipitation])
	check(gen.get_last_runoff_msec() < 0.2 * gen.get_last_generate_msec(), "runoff: %.0f ms of %.0f ms generation" % [gen.get_last_runoff_msec(), gen.get_last_generate_msec()])
	gen.river_month = 3
	var april: Dictionary = gen.get_rivers(1.0e5)[0]
	check(is_equal_approx(april["discharge"], m[3]) and april["widths"][-2] > trunk["widths"][-2], "runoff: river_month picks April's flood for the rivers (%.3f m3/s, wider)" % april["discharge"])
	gen.river_month = -1
	# A mild winter with even precipitation: the high flows come in winter, when little evaporates.
	var mild := ClimateRecipe.new()
	mild.temperature_january = 8.0
	mild.temperature_july = 24.0
	gen.climate_recipe = mild
	gen.generate()
	var wm: PackedFloat32Array = gen.get_rivers(1.0e5)[0]["monthly_discharge"]
	var wp := _peak_month(wm)
	check(wp >= 10 or wp <= 2, "runoff: mild climate, high water in winter (peak month %d)" % (wp + 1))
	# Summer rain (a monsoon): precipitation_seasonality moves the high water to summer.
	mild.precipitation_seasonality = 0.9
	mild.precipitation_peak_month = 6
	gen.generate()
	var sp := _peak_month(gen.get_rivers(1.0e5)[0]["monthly_discharge"])
	check(sp >= 5 and sp <= 9, "runoff: summer rain brings the high water to summer (peak month %d)" % (sp + 1))
	gen.climate_recipe = null
	gen.generate()


func _climate_checks() -> void:
	# Climate maps on a 24 km square around a 1500 m Gaussian hill (sigma 3 km), westerly wet winds.
	var hill := _hill_source(1500.0, 3000.0)
	hill.name = "Hill"
	add_child(hill)
	var dm := TerrainDataMap3D.new()
	dm.bake_on_ready = false
	dm.size = 24000.0
	dm.resolution = 64
	add_child(dm)
	dm.height_source = dm.get_path_to(hill)
	var r := ClimateRecipe.new()
	r.sun_cell = 64.0
	r.precipitation_cell = 256.0
	dm.climate_recipe = r
	check(dm.bake_climate() == OK and dm.has_climate(), "bake_climate() runs on a plain height source (%.0f ms at %d cells)" % [dm.get_climate_bake_time_msec(), int(24000.0 / 64.0)])
	var top := Vector3(0, 0, 0)
	var t_jan := dm.get_temperature_at(top, 15.0)
	var t_jul := dm.get_climate_at(top)["temperature_july"] as float
	check(absf(t_jan - (3.0 - 4.5 * 1.5)) < 0.3 and absf(t_jul - (22.0 - 6.5 * 1.5)) < 0.3, "temperature at the top by the seasonal lapse rate (January %.2f C, July %.2f C)" % [t_jan, t_jul])
	var south := dm.get_winter_shortwave_at(Vector3(0, 0, 3000))
	var north := dm.get_winter_shortwave_at(Vector3(0, 0, -3000))
	var flat := dm.get_shortwave_at(Vector3(-11000, 0, -11000))
	print("     shortwave W/m2: flat year %.0f, winter south face %.0f, north face %.0f" % [flat, south, north])
	check(south > 1.5 * north, "south face gets more winter sun than the north face")
	check(flat > 100.0 and flat < 200.0, "annual mean shortwave on flat ground at 46 N with half cloud (%.0f W/m2)" % flat)
	check(dm.get_sky_view_at(Vector3(-11000, 0, -11000)) > 0.97, "open sky on flat ground (%.3f)" % dm.get_sky_view_at(Vector3(-11000, 0, -11000)))
	var sx_lee := dm.get_sx_at(Vector3(3000, 0, 0), 270.0)
	var sx_wind := dm.get_sx_at(Vector3(-3000, 0, 0), 270.0)
	check(sx_lee > 0.0 and sx_wind < 0.0, "Sx sheltered in the lee, exposed windward (%.1f, %.1f degrees)" % [sx_lee, sx_wind])
	check(dm.get_snow_fraction_at(top) > dm.get_snow_fraction_at(Vector3(-11000, 0, 0)) + 0.1, "more of the year's precipitation falls as snow on top (%.2f against %.2f)" % [dm.get_snow_fraction_at(top), dm.get_snow_fraction_at(Vector3(-11000, 0, 0))])
	var before := dm.get_precipitation_at(wind_probe())
	dm.bake()
	check(dm.has_climate() and dm.get_precipitation_at(wind_probe()) == before, "bake() keeps the climate")

	# Precipitation needs a range at its own scale: 2000 m, sigma 15 km, on 150 km (linear theory wants
	# N h / U near 1 or below; a 3 km hill only shifts its rain over the crest).
	hill.set("height", 2000.0)
	hill.set("sigma", 15000.0)
	dm.size = 150000.0
	r.sun_cell = 500.0
	r.precipitation_cell = 1000.0
	r.horizon_distance = 0.0
	dm.bake_climate()
	var far := dm.get_precipitation_at(Vector3(-60000, 0, 0))
	var foot := dm.get_precipitation_at(Vector3(-40000, 0, 0))
	var wind := dm.get_precipitation_at(Vector3(-15000, 0, 0))
	var lee := dm.get_precipitation_at(Vector3(15000, 0, 0))
	print("     range: precipitation mm/yr far upwind %.0f, foot %.0f, windward %.0f, top %.0f, lee %.0f" % [far, foot, wind, dm.get_precipitation_at(top), lee])
	check(wind > 2.0 * foot and lee < 0.6 * far, "windward slope wetter, rain shadow in the lee")
	check(absf(far - 900.0) < 0.35 * 900.0, "near the background far upwind (%.0f mm)" % far)
	check(lee >= 0.4 * 900.0 - 1.0, "rain shadow keeps the floor share of the background (%.0f mm)" % lee)
	var best_x := 0.0
	var best := -INF
	for i in 41:
		var x := -40000.0 + i * 2000.0
		var p := dm.get_precipitation_at(Vector3(x, 0, 0))
		if p > best:
			best = p
			best_x = x
	check(best_x < 0.0, "wettest point upwind of the crest (x %.0f m)" % best_x)
	check(dm.get_aridity_at(Vector3(15000, 0, 0)) < dm.get_aridity_at(Vector3(-15000, 0, 0)), "drier in the rain shadow (aridity index %.2f against %.2f)" % [dm.get_aridity_at(Vector3(15000, 0, 0)), dm.get_aridity_at(Vector3(-15000, 0, 0))])

	# The generated world (4 km at 16 m), its own sea and lakes as the air's floor.
	var dm2 := TerrainDataMap3D.new()
	dm2.bake_on_ready = false
	dm2.size = WORLD
	dm2.resolution = 64
	add_child(dm2)
	dm2.height_source = dm2.get_path_to(gen)
	dm2.geology_source = dm2.get_path_to(gen)
	dm2.climate_recipe = ClimateRecipe.new()
	check(dm2.bake_climate() == OK, "bake_climate() on the generated world: %.0f ms at 256 x 256 cells" % dm2.get_climate_bake_time_msec())
	# The bake's water depth counts the geology source's own sea and lakes (no water_sources listed): a small island.
	var isl := TerrainGenerator3D.new()
	isl.size = Vector2(1024, 1024)
	isl.cell_size = 16.0
	isl.generate_on_ready = false
	isl.water_on_ready = false
	isl.ocean_edges = 15
	isl.tile_erosion_enabled = false
	add_child(isl)
	isl.generate()
	var dm3 := TerrainDataMap3D.new()
	dm3.bake_on_ready = false
	dm3.size = 1024.0
	dm3.resolution = 64
	add_child(dm3)
	dm3.height_source = dm3.get_path_to(isl)
	dm3.geology_source = dm3.get_path_to(isl)
	var baked := dm3.bake() == OK
	var wet := 0
	var deep := 0
	for z in range(-496, 497, 32):
		for x in range(-496, 497, 32):
			var q := Vector3(x, 0, z)
			if isl.get_water_depth(q) > 2.0:
				wet += 1
				if dm3.get_water_depth_at(q) > 1.0:
					deep += 1
	check(baked and wet > 0 and deep == wet, "the data map's water depth holds the generator's sea and lakes (%d of %d wet points)" % [deep, wet])
	dm3.queue_free()
	isl.queue_free()
	dm.queue_free()
	dm2.queue_free()
	hill.queue_free()
	await get_tree().process_frame


func wind_probe() -> Vector3:
	return Vector3(-3000, 0, 0)



func _save_climate(path: String) -> void:
	var dm := TerrainDataMap3D.new()
	dm.bake_on_ready = false
	dm.size = WORLD
	add_child(dm)
	dm.height_source = dm.get_path_to(gen)
	dm.geology_source = dm.get_path_to(gen)
	var r := ClimateRecipe.new()
	r.wind_from = float(args.get("wind", "270"))
	dm.climate_recipe = r
	dm.bake_climate()
	print("climate %.0f ms" % dm.get_climate_bake_time_msec())
	var res := 384
	var img := Image.create(res * 2 + 8, res * 2 + 8, false, Image.FORMAT_RGB8)
	img.fill(Color.WHITE)
	var rect := dm.get_climate_rect()
	var ranges := [[INF, -INF], [INF, -INF], [INF, -INF], [INF, -INF]]
	var vals := []
	for z in res:
		for x in res:
			var p := Vector3(rect.position.x + (x + 0.5) * rect.size.x / res, 0, rect.position.y + (z + 0.5) * rect.size.y / res)
			var v := [dm.get_temperature_at(p), dm.get_precipitation_at(p), dm.get_winter_shortwave_at(p), dm.get_snow_fraction_at(p)]
			vals.append(v)
			for k in 4:
				ranges[k][0] = minf(ranges[k][0], v[k])
				ranges[k][1] = maxf(ranges[k][1], v[k])
	var lo := [Color(0.1, 0.2, 0.7), Color(0.75, 0.6, 0.35), Color(0.05, 0.05, 0.15), Color(0.25, 0.3, 0.2)]
	var hi := [Color(0.9, 0.25, 0.1), Color(0.1, 0.3, 0.85), Color(1.0, 0.85, 0.3), Color(1, 1, 1)]
	for z in res:
		for x in res:
			var v: Array = vals[z * res + x]
			var wet := gen.get_water_depth(Vector3(rect.position.x + (x + 0.5) * rect.size.x / res, 0, rect.position.y + (z + 0.5) * rect.size.y / res)) > 0.0
			for k in 4:
				var t: float = (v[k] - ranges[k][0]) / maxf(ranges[k][1] - ranges[k][0], 1e-6)
				var c: Color = (lo[k] as Color).lerp(hi[k], t)
				if wet:
					c = c.lerp(Color(0.15, 0.2, 0.3), 0.6)
				img.set_pixel((k % 2) * (res + 8) + x, (k / 2) * (res + 8) + z, c)
	img.save_png(path)
	var names := ["temperature C", "precipitation mm/yr", "winter shortwave W/m2", "snow fraction"]
	for k in 4:
		print("%s: %.2f to %.2f" % [names[k], ranges[k][0], ranges[k][1]])
	print("saved ", path)


func _stats() -> Dictionary:
	var g := gen.get_grid_size()
	var h := gen.get_height_image()
	var a := gen.get_drainage_image()
	var cell := gen.cell_size
	var hs: Array[float] = []
	var slope_sum := 0.0
	var steep := 0
	var channels := 0
	var crests := 0
	for z in range(1, g.y - 1):
		for x in range(1, g.x - 1):
			var v := h.get_pixel(x, z).r
			hs.append(v)
			var hx := (h.get_pixel(x + 1, z).r - h.get_pixel(x - 1, z).r) / (2.0 * cell)
			var hz := (h.get_pixel(x, z + 1).r - h.get_pixel(x, z - 1).r) / (2.0 * cell)
			var sl := rad_to_deg(atan(sqrt(hx * hx + hz * hz)))
			slope_sum += sl
			steep += 1 if sl > 35.0 else 0
			channels += 1 if a.get_pixel(x, z).r >= 1.0e5 else 0
			var dl := v - h.get_pixel(x - 1, z).r
			var dr := v - h.get_pixel(x + 1, z).r
			var du := v - h.get_pixel(x, z - 1).r
			var dd := v - h.get_pixel(x, z + 1).r
			crests += 1 if (dl > 0.1 * cell and dr > 0.1 * cell) or (du > 0.1 * cell and dd > 0.1 * cell) else 0
	hs.sort()
	var n := hs.size()
	return {
		"p10": hs[n / 10], "p50": hs[n / 2], "p90": hs[n * 9 / 10], "p99": hs[n * 99 / 100], "max": hs[n - 1],
		"slope": slope_sum / n, "steep": float(steep) / n, "channels": float(channels) / n, "crests": float(crests) / n,
		"img": h, "msec": gen.get_last_generate_msec(),
	}


func _blurred(img: Image, r: int) -> PackedFloat32Array:
	var w := img.get_width()
	var out := PackedFloat32Array()
	out.resize(w * w)
	for z in w:
		for x in w:
			var s := 0.0
			var c := 0
			for dz in range(-r, r + 1, maxi(r / 2, 1)):
				for dx in range(-r, r + 1, maxi(r / 2, 1)):
					s += img.get_pixel(clampi(x + dx, 0, w - 1), clampi(z + dz, 0, w - 1)).r
					c += 1
			out[z * w + x] = s / c
	return out


func _compare(prefix: String) -> void:
	gen.refine_steps = int(args.get("refine", "60"))
	gen.coarse_levels = 0
	gen.generate()
	var one := _stats()
	_save_map(prefix + "_one.png")
	gen.coarse_levels = int(args.get("levels", "-1"))
	gen.generate()
	var multi := _stats()
	_save_map(prefix + "_multi.png")
	print("levels %d, refine %d" % [gen.get_last_coarse_levels(), gen.refine_steps])
	for k in ["msec", "p10", "p50", "p90", "p99", "max", "slope", "steep", "channels", "crests"]:
		print("%-9s one %10.3f  multi %10.3f  ratio %.3f" % [k, one[k], multi[k], float(multi[k]) / maxf(absf(float(one[k])), 1e-9)])
	# Large-scale agreement: heights blurred over ~250 m.
	var r := int(round(128.0 / gen.cell_size))
	var b1 := _blurred(one["img"], r)
	var b2 := _blurred(multi["img"], r)
	var m1 := 0.0
	var m2 := 0.0
	for i in b1.size():
		m1 += b1[i]
		m2 += b2[i]
	m1 /= b1.size()
	m2 /= b2.size()
	var sxy := 0.0
	var sxx := 0.0
	var syy := 0.0
	var mad := 0.0
	for i in b1.size():
		sxy += (b1[i] - m1) * (b2[i] - m2)
		sxx += (b1[i] - m1) * (b1[i] - m1)
		syy += (b2[i] - m2) * (b2[i] - m2)
		mad += absf(b1[i] - b2[i])
	print("large-scale correlation %.4f, mean abs difference %.2f m" % [sxy / sqrt(sxx * syy), mad / b1.size()])


func _soil_histogram() -> Dictionary:
	# Hillslopes only (drainage under 1e5 m2, more than 40 m above the lowest ground): per 5 degree slope band, the
	# share of cells, mean soil depth and mean rock exposure.
	var g := gen.get_grid_size()
	var h := gen.get_height_image()
	var a := gen.get_drainage_image()
	var cell := gen.cell_size
	var r := gen.get_world_rect()
	var bins := []
	for b in 14:
		bins.append([0, 0.0, 0.0, 0])
	var total := 0
	var lo := INF
	for z in g.y:
		for x in g.x:
			lo = minf(lo, h.get_pixel(x, z).r)
	for z in range(1, g.y - 1):
		for x in range(1, g.x - 1):
			if a.get_pixel(x, z).r >= 1.0e5 or h.get_pixel(x, z).r < lo + 40.0:
				continue
			var hx := (h.get_pixel(x + 1, z).r - h.get_pixel(x - 1, z).r) / (2.0 * cell)
			var hz := (h.get_pixel(x, z + 1).r - h.get_pixel(x, z - 1).r) / (2.0 * cell)
			var sl := rad_to_deg(atan(sqrt(hx * hx + hz * hz)))
			var p := Vector3(r.position.x + x * cell, 0, r.position.y + z * cell)
			var b := mini(int(sl / 5.0), 13)
			bins[b][0] += 1
			bins[b][1] += gen.get_soil_depth(p)
			bins[b][2] += gen.get_rock_exposure(p)
			bins[b][3] += 1 if gen.get_soil_depth(p) >= 0.2 else 0
			total += 1
	print("slope band   share   soil m   rock   cells with >= 0.2 m soil")
	var out := {"total": total, "bins": bins}
	for b in 14:
		var c: int = bins[b][0]
		if c == 0:
			continue
		print("%2d-%2d deg   %5.1f%%   %5.2f   %5.2f   %5.1f%%" % [b * 5, b * 5 + 5, 100.0 * c / total, bins[b][1] / c, bins[b][2] / c, 100.0 * bins[b][3] / c])
	return out


func _print_waterfalls() -> void:
	var falls := gen.get_waterfalls(float(args.get("river-area", "1e5")), 5.0)
	print("waterfalls: %d" % falls.size())
	for f in falls:
		print("  %.0f m high at %s, %.1f m wide, %.2f m3/s, hardness %.2f" % [f["height"], f["top"], f["width"], f["discharge"], f["hardness"]])
	if args.has("profiles"):
		# Long profiles of every river: x, z, height, hardness, drainage area per point (CSV).
		var fd := FileAccess.open(args["profiles"], FileAccess.WRITE)
		var rivers := gen.get_rivers(float(args.get("river-area", "1e5")))
		for r in rivers.size():
			for p0 in rivers[r]["points"]:
				# On the grid node the river cell is at (the points are smoothed between them).
				var c := gen.cell_size
				var p := Vector3(snappedf(p0.x + WORLD * 0.5, c) - WORLD * 0.5, 0.0, snappedf(p0.z + WORLD * 0.5, c) - WORLD * 0.5)
				var g: Color = gen.get_geology_at(p)
				fd.store_line("%d,%.1f,%.1f,%.2f,%.2f,%.2f" % [r, p.x, p.z, gen.get_base_height(p), gen.get_rock_hardness(p), g.a])
		print("profiles ", args["profiles"])


func _runoff_recipe() -> ClimateRecipe:
	# A cool mountain climate: snow on the range in winter, melt in spring.
	var r := ClimateRecipe.new()
	r.temperature_january = float(args.get("jan", "-4"))
	r.temperature_july = float(args.get("jul", "15"))
	r.precipitation = float(args.get("precip", "1100"))
	r.precipitation_seasonality = float(args.get("season", "0"))
	r.precipitation_peak_month = float(args.get("peak", "0"))
	return r


func _runoff_report() -> void:
	gen.generate()
	var plain := gen.get_rivers(1.0e5)
	var t_plain := gen.get_last_generate_msec()
	gen.climate_recipe = _runoff_recipe()
	gen.generate()
	print("generate %.0f ms without climate, %.0f ms with (runoff %.0f ms); mean runoff %.0f mm a year" % [t_plain, gen.get_last_generate_msec(), gen.get_last_runoff_msec(), gen.get_mean_runoff()])
	var rivers := gen.get_rivers(1.0e5)
	var out: FileAccess = FileAccess.open(args["runoff"], FileAccess.WRITE) if args["runoff"] != "1" else null
	const MONTHS := ["J", "F", "M", "A", "M", "J", "J", "A", "S", "O", "N", "D"]
	for r in mini(rivers.size(), 6):
		var d: Dictionary = rivers[r]
		var pts: PackedVector3Array = d["points"]
		var m: PackedFloat32Array = d["monthly_discharge"]
		var line := ""
		for k in 12:
			line += "%s %.3f  " % [MONTHS[k], m[k]]
		print("river %d (head %.0f m): %.3f m3/s (was %.3f)  %s" % [r, pts[0].y, d["discharge"], plain[r]["discharge"] if r < plain.size() else 0.0, line])
		if out:
			out.store_line("river,%d,%s" % [r, ",".join(Array(m).map(func(v): return "%.4f" % v))])
	for h in [0.0, 150.0, 300.0, 450.0]:
		var best := Vector3.ZERO
		var bd := 1e9
		for z in range(-1900, 1900, 64):
			for x in range(-1900, 1900, 64):
				var q := Vector3(x, 0, z)
				var dh := absf(gen.get_base_height(q) - h)
				if dh < bd:
					bd = dh
					best = Vector3(x, gen.get_base_height(q), z)
		var sw := ""
		for k in 12:
			sw += "%.0f " % gen.get_snow_water_at(best, k)
		print("at %4.0f m: runoff %.0f mm a year; snow water by month end: %s" % [best.y, gen.get_runoff_at(best), sw])
		if out:
			var snow := []
			for k in 12:
				snow.append("%.1f" % gen.get_snow_water_at(best, k))
			out.store_line("snow,%.0f,%s" % [best.y, ",".join(snow)])


# Loading cost of Landscape3D at 1 m with a camera in place: rebuild (what the first frame needs), then frames
# with the per-frame streaming and off-thread mesh builds (main thread time per frame) until all is read, standing
# still and then flying 600 m; then the same view over ground read in full, level for level.
func _landscape_time() -> void:
	gen.generate()
	var at := Vector3(600, 0, -200)
	var eye := Transform3D(Basis(), at + Vector3(0, gen.get_height(at) + float(args.get("eye-height", "40")), 0)).looking_at(Vector3(0, gen.get_height(Vector3.ZERO), 0))
	get_viewport().size = Vector2i(1920, 1080)
	var cam := Camera3D.new()
	cam.fov = 50.0
	add_child(cam)
	cam.global_transform = eye
	cam.make_current()
	var ls := Landscape3D.new()
	ls.cliff_relief = 0.0 # on by default; this bench measures without it
	ls.spacing = float(args.get("spacing", "1"))
	ls.stream_heights = not args.has("no-stream")
	add_child(ls)
	var t := Time.get_ticks_usec()
	if args.has("baked"):
		# Heights baked once to a file, as a shipped world would load them.
		var path := "user://landscape_heights.exr"
		if not FileAccess.file_exists(path):
			var r: Rect2 = gen.get_world_rect()
			gen.sample_heights(r.position, ls.spacing, Vector2i(int(r.size.x / ls.spacing) + 1, int(r.size.y / ls.spacing) + 1)).save_exr(path, true)
		t = Time.get_ticks_usec()
		ls.height_image = Image.load_from_file(path)
		ls.origin = gen.get_world_rect().position
		print("load baked heights %.0f ms" % ((Time.get_ticks_usec() - t) / 1000.0))
	else:
		ls.source = ls.get_path_to(gen)
	ls.rebuild()
	print("rebuild with the first view %.0f ms " % ((Time.get_ticks_usec() - t) / 1000.0), ls.get_stats())
	var worst := 0.0
	var total := 0.0
	var frames := 0
	var exact_at := -1
	t = Time.get_ticks_usec()
	while frames < 6000:
		if frames >= 120 and frames < 420:
			cam.global_transform = Transform3D(eye.basis, eye.origin + Vector3(-2.0 * (frames - 120), 0, 2.0 * (frames - 120)))
		var f0 := Time.get_ticks_usec()
		await get_tree().process_frame
		var dt := (Time.get_ticks_usec() - f0) / 1000.0
		worst = maxf(worst, dt)
		total += dt
		frames += 1
		if frames == 120:
			print("standing 120 frames: %.1f s, %d chunks still unread" % [(Time.get_ticks_usec() - t) / 1e6, ls.get_stats()["unread_chunks"]])
		if frames >= 420 and ls.is_fully_loaded() and not ls.get_stats()["busy"]:
			exact_at = frames
			break
	print("all read after %d frames (%.1f s): frame worst %.1f ms, mean %.2f ms " % [exact_at, (Time.get_ticks_usec() - t) / 1e6, worst, total / frames], ls.get_stats())
	var probe_err := 0.0
	for i in 200:
		var p := Vector3(randf_range(-1900, 1900), 0, randf_range(-1900, 1900)).snapped(Vector3(ls.spacing, 1, ls.spacing))
		probe_err = maxf(probe_err, absf(ls.get_height(p) - gen.get_height(p)))
	print("heights against the generator at 200 grid points: worst %.4f m" % probe_err)


func _in(v: float, lo: float, hi: float, what: String) -> void:
	check(v >= lo and v <= hi, "%s = %s, measured %s to %s" % [what, str(v), str(lo), str(hi)])


func _measured_checks() -> void:
	var g := TerrainGenerator3D.new()
	# Rivers: stream power with concavity m/n 0.35 to 0.6 (Whipple 2004; Harel et al. 2016, about 0.45), K for
	# m = 0.5 from 1e-7 to 1e-4 /yr (Stock and Montgomery 1999).
	_in(g.area_exponent / g.flow_exponent, 0.35, 0.6, "concavity m/n")
	_in(g.erodibility, 1e-7, 1e-4, "erodibility K")
	# Uplift of active ranges, 0.5 to 10 mm/yr (Alps 1 to 2, Himalaya up to 10; Burbank and Anderson 2011).
	_in(g.uplift, 0.5, 10.0, "uplift mm/yr")
	# Soil creep diffusivity, 0.001 to 0.05 m2/yr (Fernandes and Dietrich 1997; Roering et al. 1999; Martin 2000).
	_in(g.hillslope_diffusion, 0.001, 0.05, "hillslope diffusion m2/yr")
	# Threshold hillslopes: modal slopes 30 to 40 degrees, critical 1.25 (51 degrees) in Oregon (Burbank et al. 1996;
	# Roering et al. 1999; Larsen and Montgomery 2012).
	_in(g.critical_slope, 30.0, 51.0, "critical slope deg")
	# Soil production: up to about 2.5 mm/yr on rapidly eroding ranges, e-folding depth 0.3 to 0.6 m (Heimsath et
	# al. 1997; Larsen et al. 2014).
	_in(g.soil_production, 0.01, 2.5, "soil production mm/yr")
	_in(g.soil_depth_scale, 0.3, 0.6, "soil production e-folding depth m")
	# Scree at its angle of repose, 32 to 38 degrees (Statham 1976; Carson 1977).
	_in(g.talus_angle, 32.0, 38.0, "talus angle deg")
	# Hard over soft rock erodibility: from rock tensile strength squared, 1 to 30 MPa (Sklar and Dietrich 2001).
	_in(g.strata_hardness, 1.0, 900.0, "strata erodibility ratio")
	# Glacial abrasion, e = Kg u^l with Kg 2.7e-7 and l 2.02 (Herman et al. 2015): the multiplier keeps it.
	_in(g.glacial_erosion, 0.5, 2.0, "glacial erosion multiplier")
	# River width w = a Q^0.5 with a about 7.2 (Moody and Troutman 2002; Leopold and Maddock 1953, 4 to 8).
	_in(g.river_width_coefficient, 4.0, 9.0, "river width coefficient")
	# Dean's equilibrium profile, A about 0.1 m^(1/3) for 0.2 mm sand (Dean 1991).
	_in(g.seabed_profile, 0.06, 0.15, "Dean A")
	# Past the surf zone: continental shelves average about 0.1 degree, 0.002 (Shepard 1973).
	_in(g.shelf_slope, 0.001, 0.005, "shelf slope")
	# Foreshore slopes of sand beaches, 0.01 to 0.1 (Bascom 1951).
	_in(g.beach_slope, 0.01, 0.1, "beach slope")
	# Baseflow recession constants of springs and aquifers, 10 to 200 days (Tallaksen 1995).
	_in(g.spring_recession, 10.0, 200.0, "spring recession days")
	# Open water evaporation in temperate climates, 400 to 1500 mm/yr (Shuttleworth 1993).
	_in(g.lake_evaporation, 400.0, 1500.0, "lake evaporation mm/yr")
	# Foredune sand volumes, 20 to 500 m3 per metre of beach (Hesp 2002; Davidson-Arnott 2010).
	_in(g.dune_supply, 20.0, 500.0, "dune supply m3/m")
	# The ice ages' ELA from the climate (Ohmura, Kasser and Funk 1992: P = 645 + 296 T + 9 T^2 at the ELA, T the June
	# to August mean): a summer of 0 C at sea level with 645 mm puts it at sea level; more snow puts it lower.
	var cr := ClimateRecipe.new()
	cr.reference_height = 0.0
	cr.temperature_january = 0.0
	cr.temperature_july = 0.0
	cr.precipitation = 645.0
	g.climate_recipe = cr
	_in(g.get_climate_ela(), -10.0, 10.0, "climate ELA m, 0 C summer and 645 mm")
	cr.temperature_july = 17.0
	cr.temperature_january = 1.0
	cr.precipitation = 1100.0
	var e1: float = g.get_climate_ela()
	cr.precipitation = 2200.0
	var e2: float = g.get_climate_ela()
	check(e2 < e1, "climate ELA lower with more snow (%.0f m at 1100 mm, %.0f m at 2200 mm)" % [e1, e2])
	g.glacial_ela_from_climate = true
	_in(e2 - g.get_glacial_ela_used(), 899.0, 901.0, "ice ages' ELA below today's, m (Hooke 2011, about 900)")
	g.free()
	var l := Landscape3D.new()
	# Slump scarps 0.3 to 1.5 m (Varnes 1978; Cruden and Varnes 1996); rock ledges of a few decimetres to a metre.
	_in(l.bank_relief, 0.3, 1.5, "bank relief m")
	_in(l.cliff_relief, 0.2, 1.5, "cliff relief m")
	l.free()
	# Terracettes: treads and risers generally under 1 m (Weihs and Shroder 2011), on slopes of about 25 to 51 degrees.
	var rise := 2.0 # WorldContracts::TERRACETTE_RISE
	var tread := 0.28 # WorldContracts::TERRACETTE_TREAD
	var s36 := tan(deg_to_rad(36.0))
	var spacing := rise / sin(atan(s36))
	_in(tread * spacing, 0.3, 1.0, "terracette tread m at 36 deg")
	var a: Vector3 = GrassField3D.get_terracette_at(Vector3(0, 100, 0), Vector2(0, tan(deg_to_rad(20.0))))
	var b: Vector3 = GrassField3D.get_terracette_at(Vector3(0, 100, 0), Vector2(0, tan(deg_to_rad(55.0))))
	check(a.z == 0.0 and b.z == 0.0, "terracettes none at 20 or 55 deg")


# In-place radix-2 FFT (re, im of length a power of two).
func _fft(re: PackedFloat64Array, im: PackedFloat64Array) -> void:
	var n := re.size()
	var j := 0
	for i in range(1, n):
		var bit := n >> 1
		while j & bit:
			j ^= bit
			bit >>= 1
		j ^= bit
		if i < j:
			var t := re[i]; re[i] = re[j]; re[j] = t
			t = im[i]; im[i] = im[j]; im[j] = t
	var ln := 2
	while ln <= n:
		var ang := -TAU / ln
		for i in range(0, n, ln):
			for k in ln / 2:
				var wr := cos(ang * k)
				var wi := sin(ang * k)
				var ar := re[i + k + ln / 2] * wr - im[i + k + ln / 2] * wi
				var ai := re[i + k + ln / 2] * wi + im[i + k + ln / 2] * wr
				re[i + k + ln / 2] = re[i + k] - ar
				im[i + k + ln / 2] = im[i + k] - ai
				re[i + k] += ar
				im[i + k] += ai
		ln <<= 1


# --spectrum: the generated ground's 1D power spectrum along rows (2 m samples over 2048 m, detrended, Hann windowed,
# averaged over rows across the range), and its log-log slope by band. Erosional topography measures S(k) ~ k^-2
# (Huang and Turcotte 1989; Pelletier 1997 reviews), steepening below the ridge-valley spacing where creep smooths
# the hillslopes (Perron, Kirchner and Dietrich 2008). --spectrum-full: the generator's own defaults (tile erosion,
# strata, glaciers) instead of this bench's fast ones.
func _spectrum() -> void:
	if args.has("spectrum-full"):
		gen.tile_erosion_enabled = true
		gen.strata_enabled = true
		gen.deposition = 0.5
	var t0 := Time.get_ticks_msec()
	gen.generate()
	print("generated in %d ms" % (Time.get_ticks_msec() - t0))
	var n := 1024
	var dx := float(args.get("spectrum-dx", "2"))
	var rows := int(args.get("spectrum-rows", "24"))
	var ps := PackedFloat64Array()
	ps.resize(n / 2)
	for r in rows:
		var z := -1000.0 + 2000.0 * float(r) / float(maxi(rows - 1, 1))
		var re := PackedFloat64Array()
		var im := PackedFloat64Array()
		re.resize(n)
		im.resize(n)
		var x0 := -0.5 * n * dx
		for i in n:
			re[i] = gen.get_height(Vector3(x0 + i * dx, 0.0, z))
		# Detrend (least squares line), then a Hann window.
		var sx := 0.0; var sy := 0.0; var sxx := 0.0; var sxy := 0.0
		for i in n:
			sx += i; sy += re[i]; sxx += i * i; sxy += i * re[i]
		var b := (n * sxy - sx * sy) / (n * sxx - sx * sx)
		var a := (sy - b * sx) / n
		for i in n:
			re[i] = (re[i] - a - b * i) * (0.5 - 0.5 * cos(TAU * i / (n - 1)))
		_fft(re, im)
		for k in range(1, n / 2):
			ps[k] += (re[k] * re[k] + im[k] * im[k]) / rows
	# Slopes by band (wavelength lo..hi m), least squares in log-log.
	var bands := [[8.0, 32.0], [32.0, 128.0], [128.0, 512.0], [512.0, 2048.0]]
	for bd in bands:
		var xs := []; var ys := []
		for k in range(1, n / 2):
			var wl := n * dx / k
			if wl >= bd[0] and wl <= bd[1] and ps[k] > 0.0:
				xs.append(log(1.0 / wl)); ys.append(log(ps[k]))
		if xs.size() < 2:
			continue
		var mx := 0.0; var my := 0.0
		for i in xs.size():
			mx += xs[i]; my += ys[i]
		mx /= xs.size(); my /= xs.size()
		var num := 0.0; var den := 0.0
		for i in xs.size():
			num += (xs[i] - mx) * (ys[i] - my); den += (xs[i] - mx) * (xs[i] - mx)
		print("spectrum %4.0f-%4.0f m: slope %.2f (%d bins)" % [bd[0], bd[1], num / den, xs.size()])
		if args.has("spectrum-full") and bd[0] == 32.0:
			# The gullies' band: measured -2 (Huang and Turcotte 1989), within the spread of measured profiles.
			_in(num / den, -2.6, -1.6, "spectrum slope 32-128 m")
	print("%d checks, %d failed" % [checks, failures])


func _rm_tree(p_dir: String) -> void:
	if not DirAccess.dir_exists_absolute(p_dir):
		return
	for sd in DirAccess.get_directories_at(p_dir):
		_rm_tree(p_dir.path_join(sd))
	for f in DirAccess.get_files_at(p_dir):
		DirAccess.remove_absolute(p_dir.path_join(f))
	DirAccess.remove_absolute(p_dir)


# Whether grid cell (x, z) at height p_h lies under one of the generator's lakes (inside its rect, below its level).
func _under_lake(x: int, z: int, p_h: float) -> bool:
	var p := Vector2(-WORLD * 0.5 + x * gen.cell_size, -WORLD * 0.5 + z * gen.cell_size)
	for l in gen.get_lake_results():
		var r: Rect2 = l["rect"]
		if r.has_point(p) and p_h < float(l["level"]):
			return true
	return false
