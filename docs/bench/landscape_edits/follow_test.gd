# Systems that keep their own copy of the ground follow a run-time edit (docs/ideas/landscape-runtime-edits.md,
# "Snow and water over edits"): the snow cover clears its pack over the bowl and the ejecta and keeps it past them;
# the weather re-reads its terrain heights; the ground patch re-reads its lattice; a river over the crater builds
# again and pools there (when the PhysX module is built); a ground query by collision ray takes the edit once.
# godot --headless --path docs/bench/landscape_edits --script follow_test.gd
extends SceneTree

var fails := 0
var world: Node3D


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


func _initialize() -> void:
	world = Node3D.new()
	get_root().add_child(world)
	await process_frame
	var gen := TerrainGenerator3D.new()
	gen.name = "Gen"
	gen.generate_on_ready = false
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.strata_enabled = false
	gen.dunes_enabled = false
	gen.size = Vector2(512, 512)
	gen.cell_size = 16.0
	gen.seed = 3
	gen.uplift = 0.1 # rolling ground: a stream runs down it in one channel
	world.add_child(gen)
	check(gen.generate(), "the generator runs")

	var land := Landscape3D.new()
	land.name = "Land"
	land.cliff_relief = 0.0
	land.bank_relief = 0.0
	land.terracette_relief = 0.0
	land.spacing = 1.0
	land.chunk_quads = 32
	world.add_child(land)
	land.source = land.get_path_to(gen)
	land.rebuild()
	land.load_all_heights()

	var p := Vector3(40.0, 0.0, 30.0)
	var target := Node3D.new()
	world.add_child(target)
	target.global_position = Vector3(p.x, land.get_height(p), p.z)
	land.collision_target = land.get_path_to(target)

	# Snow: 1 m cells over 128 m round the crater, 60 mm of water (about 0.6 m of new snow).
	var snow := SnowCover3D.new()
	snow.extent = 128.0
	snow.resolution = 128
	world.add_child(snow)
	snow.follow_target = snow.get_path_to(target)
	snow.height_source = snow.get_path_to(land)
	await process_frame
	snow.add_snow(60.0, 100.0, false)

	# A second cover without a height source: it reads the collision by rays.
	var snow_ray := SnowCover3D.new()
	world.add_child(snow_ray)
	snow_ray.follow_target = snow_ray.get_path_to(target)
	await process_frame
	snow_ray.add_snow(60.0, 100.0, false)

	var weather := WeatherMap3D.new()
	world.add_child(weather)
	weather.follow_target = weather.get_path_to(target)
	weather.terrain_source = weather.get_path_to(land)

	var ground := GroundSurface3D.new()
	ground.deform_extent = 64.0
	world.add_child(ground)
	ground.follow_target = ground.get_path_to(target)
	ground.height_source = ground.get_path_to(land)

	var river: Node = null
	var dir := Vector2(1, 0)
	if ClassDB.class_exists("PhysXRiver3D"):
		river = ClassDB.instantiate("PhysXRiver3D")
		# Down the slope through the crater's place (no cross slope: the stream's centre over the bowl).
		var e := 2.0
		var grad := Vector2(land.get_height(p + Vector3(e, 0, 0)) - land.get_height(p - Vector3(e, 0, 0)), land.get_height(p + Vector3(0, 0, e)) - land.get_height(p - Vector3(0, 0, e)))
		dir = -grad.normalized() if grad.length() > 1e-4 else Vector2(1, 0)
		var c := Curve3D.new()
		for k in 9:
			var q := p + Vector3(dir.x, 0.0, dir.y) * (-40.0 + k * 10.0)
			q.y = land.get_height(q)
			c.add_point(q)
		river.curve = c
		river.default_width = 3.0
		river.discharge = 0.5
		world.add_child(river)
		river.base_height_source = river.get_path_to(gen)
		river.rebuild()

	for i in 20:
		await physics_frame
	var g0: float = land.get_height(p)
	var far_at := p + Vector3(40.0, 0, 0)
	var lip_at := p + Vector3(5.0, 0, 0)
	var swe_far0: float = snow.get_swe_at(far_at)
	check(snow.get_swe_at(p) > 50.0 and swe_far0 > 50.0, "snow lies before the edit (%.1f, %.1f mm)" % [snow.get_swe_at(p), swe_far0])
	var reads0: int = weather.get_ground_edit_reads()
	var pts0: int = ground.get_ground_edit_points()

	var depth0 := 0.0
	var surface0 := 0.0
	var mid := -1
	if river:
		var best := 1e9
		for s in river.get_section_count():
			var d: float = (river.get_section(s)["centre"] as Vector3).distance_to(Vector3(p.x, river.get_section(s)["centre"].y, p.z))
			if d < best:
				best = d
				mid = s
		var dep: PackedFloat32Array = river.get_section(mid)["depths"]
		depth0 = dep[dep.size() / 2]
		surface0 = river.get_section(mid)["surface"]
		print("river before: sections %d, mid %d surface %.2f ground %.2f depths %s" % [river.get_section_count(), mid, river.get_section(mid)["surface"], land.get_height(river.get_section(mid)["centre"]), dep])

	land.add_crater(p, 4.0)
	land.flush_edits()
	await process_frame
	await physics_frame

	# Snow: gone over the bowl and the lip (thrown out or buried), kept past the ejecta.
	check(snow.get_ground_edit_cells() > 0, "the snow cover took the edit (%d cells)" % snow.get_ground_edit_cells())
	# 1 m cells read at their centres, interpolated between them over a curved bowl: within 0.15 m.
	check(absf(snow.get_ground_height_at(p) - land.get_height(p)) < 0.15, "the snow's ground follows the bowl (%.2f vs %.2f, was %.2f)" % [snow.get_ground_height_at(p), land.get_height(p), g0])
	check(snow.get_swe_at(p) < 0.01, "no snow left in the bowl (%.2f mm)" % snow.get_swe_at(p))
	check(snow.get_swe_at(lip_at) < 0.01, "the lip buries the snow (%.2f mm)" % snow.get_swe_at(lip_at))
	check(absf(snow.get_swe_at(far_at) - swe_far0) < 0.01, "the pack past the ejecta stays (%.1f mm)" % snow.get_swe_at(far_at))
	# Nothing cleared past the ejecta's end (2.15 radii, 8.6 m): a ring at 10.5 to 20 m (past the last cleared 1 m cell and its interpolation) keeps the pack.
	var ring_bare := 0
	for k in 72:
		for rr: float in [10.5, 12.0, 16.0, 20.0]:
			var q: Vector3 = p + Vector3(cos(k * TAU / 72.0), 0, sin(k * TAU / 72.0)) * rr
			if snow.get_swe_at(q) < swe_far0 - 0.01:
				ring_bare += 1
	check(ring_bare == 0, "the pack past the ejecta's end is whole (%d of 288 points short)" % ring_bare)

	# A query by collision ray: the edit once, not twice.
	var hit := false
	for i in 60:
		await physics_frame
		if land.has_chunk_collision(Vector2i(floori((p.x - land.origin.x) / 32.0), floori((p.z - land.origin.y) / 32.0))):
			hit = true
			break
	await physics_frame
	await physics_frame
	var ray_h: float = snow_ray.sample_ground_height(p)
	check(snow_ray.get_ground_edit_cells() > 0 and snow_ray.get_swe_at(p) < 0.01, "a cover reading by rays clears the bowl too (%d cells)" % snow_ray.get_ground_edit_cells())
	check(hit and absf(ray_h - land.get_height(p)) < 0.05, "a ray-read ground takes the crater once (%.2f vs %.2f)" % [ray_h, land.get_height(p)])

	check(weather.get_ground_edit_reads() > reads0, "the weather read its terrain heights again (%d)" % (weather.get_ground_edit_reads() - reads0))
	check(ground.get_ground_edit_points() > pts0, "the ground patch read its lattice again (%d points)" % (ground.get_ground_edit_points() - pts0))
	await process_frame
	var gs: float = ground.get_surface_height_at(p)
	check(absf(gs - land.get_height(p)) < 0.1, "the ground patch's surface is the bowl (%.2f vs %.2f)" % [gs, land.get_height(p)])

	if river:
		for i in 10:
			await physics_frame
		check(river.get_ground_edit_builds() > 0, "the river over the crater builds again")
		var dep: PackedFloat32Array = river.get_section(mid)["depths"]
		var depth1 := dep[dep.size() / 2]
		print("river after: sections %d, surface %.2f ground %.2f depths %s" % [river.get_section_count(), river.get_section(mid)["surface"], land.get_height(river.get_section(mid)["centre"]), dep])
		var surface1: float = river.get_section(mid)["surface"]
		# The bowl fills to its downstream lip (the sill: the highest ground on the centre line below the bowl).
		var sill := -INF
		for k in 41:
			sill = maxf(sill, land.get_height(p + Vector3(dir.x, 0.0, dir.y) * (k * 0.25)))
		check(depth1 > depth0 + 0.5 and surface1 > sill - 0.05, "the river pools over the bowl to its lip (depth %.2f, was %.2f; surface %.2f, sill %.2f, was %.2f)" % [depth1, depth0, surface1, sill, surface0])
	else:
		print("SKIP: no PhysX module, the river's checks")

	print("%d checks failed" % fails)
	print("FOLLOW_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(1 if fails > 0 else 0)
