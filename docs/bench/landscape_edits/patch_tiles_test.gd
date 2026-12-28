# The ground patch round a walker (GroundSurface3D) draws its fine triangles only on the square metres that need them
# (ground/patch/fine_triangles_where_marked, docs/ideas/ground-deform.md, "Fine triangles where marked"): none on bare
# ground, those under a print from the frame it is pressed, all of them with the setting off or where the landscape's
# ledges move the ground; and two triangles for each block of the grid's quads where the ground is even and bare
# (ground/patch/large_triangles_where_even). After each change the mesh is closed: every edge inside it has a triangle on both sides, so no crack
# can open between fine and coarse.
# The fine triangles come with the print field on the graphics card, so not headless:
# godot --resolution 64x64 --path docs/bench/landscape_edits --rendering-driver vulkan --script patch_tiles_test.gd
extends SceneTree

const SETTING := "ground/patch/fine_triangles_where_marked"
const EVEN := "ground/patch/large_triangles_where_even"

var fails := 0
var ground: GroundSurface3D


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


func patch_mesh() -> ArrayMesh:
	for child in ground.get_children(true):
		if child is MeshInstance3D and child.mesh is ArrayMesh and child.mesh.get_surface_count() == 1:
			return child.mesh
	return null


# The patch's edges with one triangle only that do not lie on its border, and its area seen from above. Vertices are
# compared by place: where both grids meet, each has its own.
func open_edges() -> Array:
	var arrays := patch_mesh().surface_get_arrays(0)
	var v: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var idx: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
	var place := {}
	var id := PackedInt32Array()
	id.resize(v.size())
	var low := INF
	for i in v.size():
		id[i] = place.get_or_add(Vector2(v[i].x, v[i].z), i)
		low = minf(low, v[i].x)
	var edges := {}
	var area := 0.0
	for t in range(0, idx.size(), 3):
		var a := v[idx[t]]
		var b := v[idx[t + 1]]
		var c := v[idx[t + 2]]
		area += (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x)
		for e in 3:
			var from := id[idx[t + e]]
			var to := id[idx[t + (e + 1) % 3]]
			if not edges.erase(to * v.size() + from): # the neighbour's, run the other way
				edges[from * v.size() + to] = true
	var open := 0
	for e: int in edges:
		var p := v[e / v.size()]
		var q := v[e % v.size()]
		if not (absf(absf(p.x) + low) < 1e-3 and absf(absf(q.x) + low) < 1e-3) and not (absf(absf(p.z) + low) < 1e-3 and absf(absf(q.z) + low) < 1e-3):
			open += 1
	return [open, absf(area) * 0.5, 4.0 * low * low, idx.size() / 3]


func check_closed(what: String) -> void:
	var r := open_edges()
	check(r[0] == 0 and absf(r[1] - r[2]) < 0.01 * r[2] / 100.0, "%s: closed (%d open edges), %.3f of %.3f m2 covered" % [what, r[0], r[1], r[2]])
	check(r[3] == ground.get_patch_triangle_count(), "%s: %d triangles, as it says (%d)" % [what, r[3], ground.get_patch_triangle_count()])


# What the bench's GROUND_PATCH line says: every fine tile has one cause, and it is the one expected here.
func check_stats(cause: String) -> void:
	var st: Dictionary = ground.get_patch_stats()
	var sum := 0
	for k: String in ["fine_for_prints", "fine_for_ripples", "fine_for_cracks", "fine_for_ledges", "fine_settling"]:
		sum += st[k]
	check(sum == st["fine_tiles"] and st["triangles"] <= st["triangles_all_fine"], "the counts add up: %s" % [st])
	check(cause == "" and sum == 0 or cause != "" and st[cause] > 0, "fine for: %s" % ("nothing" if cause == "" else cause))


func frames(n: int) -> void:
	for i in n:
		await process_frame


func _initialize() -> void:
	var world := Node3D.new()
	get_root().add_child(world)
	await process_frame
	var gen := TerrainGenerator3D.new()
	gen.generate_on_ready = false
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.strata_enabled = false
	gen.dunes_enabled = false
	gen.size = Vector2(512, 512)
	gen.cell_size = 16.0
	gen.seed = 3
	gen.uplift = 0.05
	world.add_child(gen)
	gen.generate()
	var land := Landscape3D.new()
	land.spacing = 1.0
	world.add_child(land)
	land.source = land.get_path_to(gen)
	land.rebuild()
	land.load_all_heights()

	var at := Vector3(40.0, 0.0, 30.0)
	at.y = land.get_height(at)
	var walker := Node3D.new()
	world.add_child(walker)
	walker.position = at
	ground = GroundSurface3D.new()
	ground.ground_type = GroundSurface3D.GROUND_SOIL
	ground.material = TerrainMaterial3D.new()
	ground.wind_ripples = false
	ground.keep_ruts = false # else the last run's prints come back
	world.add_child(ground)
	ground.follow_target = ground.get_path_to(walker)
	ground.height_source = ground.get_path_to(land)
	for i in 8:
		await physics_frame
	await frames(4)

	var bare: int = ground.get_patch_triangle_count()
	check(ground.get_fine_tile_count() == 0, "bare ground: no fine tile (%d)" % ground.get_fine_tile_count())
	check_closed("bare")
	check_stats("")

	ProjectSettings.set_setting(EVEN, false)
	await frames(2)
	var grid: int = ground.get_patch_triangle_count()
	check(bare * 3 < grid * 2, "even ground: %d triangles, %d with the grid whole" % [bare, grid])
	check_closed("grid whole")
	ProjectSettings.set_setting(SETTING, false)
	await frames(2)
	check_closed("both off")
	ProjectSettings.set_setting(EVEN, true)
	await frames(2)
	var tiles: int = ground.get_fine_tile_count()
	var full: int = ground.get_patch_triangle_count()
	check(tiles == 64, "setting off: every tile fine (%d)" % tiles)
	check(full > bare * 2, "setting off: %d triangles against %d" % [full, bare])
	check_closed("off")
	ProjectSettings.set_setting(SETTING, true)
	await frames(2)
	check(ground.get_patch_triangle_count() == bare, "on again: %d triangles" % ground.get_patch_triangle_count())
	check_closed("on again")

	# A print in one tile, one across the corner of four, and one at the edge of the fine part.
	var held := 0
	for step: Vector3 in [Vector3(0.5, 0, 0.5), Vector3(-2.0, 0, -1.0), Vector3(3.2, 0, 1.2)]:
		var p := at + step
		ground.press(p, 0.13, land.get_height(p) - 0.06)
		await physics_frame
		await frames(1)
		var now: int = ground.get_fine_tile_count()
		check(now > held and now <= held + 9, "a print at %s: %d fine tiles after %d" % [step, now, held])
		held = now
		check_closed("print at %s" % step)
		check_stats("fine_for_prints")

	# Up a crater's wall, as steep as a cliff but of soil just turned over, which has no ledges: the grid is enough.
	var hole := at + Vector3(60, 0, 0)
	land.add_crater(hole, 12.0)
	land.flush_edits()
	walker.position = hole + Vector3(9.0, 0, 0)
	walker.position.y = land.get_height(walker.position)
	for i in 12:
		await physics_frame
	await frames(8)
	check(ground.get_fine_tile_count() == 0, "the crater's wall: %d fine tiles, it has no ledges" % ground.get_fine_tile_count())
	check_closed("crater wall")
	check_stats("")

	# With wind ripples the fine grid follows their cells, 1.25 cm: five to a quad of the grid, so none at its centre.
	walker.position = at
	ground.ground_type = GroundSurface3D.GROUND_SAND
	ground.wind_ripples = true
	for i in 12:
		await physics_frame
	await frames(8)
	print("dry sand with ripples: %d fine tiles" % ground.get_fine_tile_count())
	check_closed("ripples")
	ProjectSettings.set_setting(SETTING, false)
	await frames(2)
	check(ground.get_patch_triangle_count() > full, "ripples, setting off: %d triangles" % ground.get_patch_triangle_count())
	ProjectSettings.set_setting(SETTING, true)

	# A fine part 8.5 m wide is not a whole number of tiles: the last ones are cut short.
	ground.ripple_extent = 8.5
	for i in 4:
		await physics_frame
	await frames(4)
	var cut: int = ground.get_fine_tile_count()
	check(cut > 0 and cut < 81, "8.5 m wide: %d of 81 tiles fine" % cut)
	check_closed("8.5 m wide")
	ground.press(at + Vector3(4.1, 0, 0.3), 0.13, at.y - 0.06)
	await physics_frame
	await frames(2)
	check_closed("8.5 m wide, a print in a short tile")
	ground.ripple_extent = 8.0

	# A puddle on clay soil that has dried and cracked: the cracks are in the vertices, so its tiles are fine.
	ground.ground_type = GroundSurface3D.GROUND_SOIL
	ground.wind_ripples = false
	ground.light_budget = true # a quarter of the texels
	ground.runoff_channels = false # its steps are most of this test on a software GPU
	ground.standing_water = true
	ground.desiccation_cracks = true
	var sky := WeatherMap3D.new()
	sky.cloud_cover = 0.0
	sky.rain_rate = 0.0
	sky.humidity = 0.3
	sky.temperature = 25.0
	world.add_child(sky)
	sky.snap_to_settings()
	walker.position = Vector3(80.0, 0, 24.0) # no print there, and the light budget's patch, which moves 8 m at a time, centres on it
	walker.position.y = land.get_height(walker.position)
	for i in 12:
		await physics_frame
	await frames(8)
	var pool := walker.position + Vector3(1.0, 0, 1.0)
	var before: int = ground.get_fine_tile_count()
	ground.add_puddle(pool, 0.8, 0.04)
	for i in 30:
		await physics_frame
	ground.runoff_time_scale = 1e5 # days of drying in seconds
	var stood := false # the water is read back from the graphics card some frames late
	for i in 400:
		await physics_frame
		stood = stood or ground.get_standing_water_at(pool) > 0.01
		if stood and ground.get_standing_water_at(pool) <= 0.0:
			break
	check(stood and ground.get_standing_water_at(pool) <= 0.0, "the puddle dried up")
	ground.standing_water = false # only the clay it left dries on
	ground.runoff_time_scale = 5e5
	for i in 600:
		await physics_frame
		if ground.get_crack_at(pool).x > 0.9:
			break
	ground.runoff_time_scale = 0.0
	check(ground.get_crack_at(pool).x > 0.0, "the dried puddle cracked: opening %.2f" % ground.get_crack_at(pool).x)
	await create_timer(1.5).timeout # a tile stays fine for a second
	await frames(4)
	var cracked: int = ground.get_fine_tile_count()
	check_stats("fine_for_cracks")
	check_closed("dried puddle")
	ground.desiccation_cracks = false
	for i in 30:
		await physics_frame
	await create_timer(1.5).timeout
	await frames(4)
	print("fine tiles: %d before the puddle, %d with its cracks, %d with cracks off" % [before, cracked, ground.get_fine_tile_count()])
	check(cracked > ground.get_fine_tile_count(), "the cracks keep their tiles fine")

	# Far from the camera the patch is hidden, and the counts say so.
	var eye := Camera3D.new()
	world.add_child(eye)
	eye.position = walker.position + Vector3.UP * 0.5 # (from 2 m the 64 pixel window no longer resolves it)
	eye.make_current()
	for i in 30:
		await physics_frame
	check(ground.get_patch_stats()["shown"] == 1, "near the camera: shown")
	eye.position.y += 20.0 # out of the patch's own box, and back before anything is worked out again
	eye.look_at(walker.position, Vector3.FORWARD)
	check(ground.get_patch_stats()["in_view"] == 1, "looking down: in view")
	eye.look_at(eye.position + Vector3.UP, Vector3.FORWARD)
	check(ground.get_patch_stats()["in_view"] == 0, "looking up: not in view")
	eye.position.y -= 20.0
	ground.press(walker.position + Vector3(0.5, 0, 0.5), 0.13, land.get_height(walker.position) - 0.06)
	await create_timer(0.5).timeout
	await frames(4)
	check(ground.get_fine_tile_count() > 0, "near the camera: %d fine tiles round a print" % ground.get_fine_tile_count())
	# Between the two its tiles draw the grid's triangles, whatever asks for finer ones: a grid quad is under two pixels.
	ground.wind_ripples = false
	ProjectSettings.set_setting("ground/patch/fine_triangles_where_marked", true)
	var view := get_root().get_visible_rect().size.y
	eye.position.y += view * ground.detail_spacing / (2.0 * tan(deg_to_rad(eye.fov) * 0.5)) # one pixel a quad
	await create_timer(1.5).timeout # a tile stays fine for a second
	await frames(4)
	var halfway: Dictionary = ground.get_patch_stats()
	check(halfway["shown"] == 1 and ground.get_fine_tile_count() == 0, "a pixel to a quad: shown, %d fine tiles" % ground.get_fine_tile_count())
	eye.position.y += 1000.0
	for i in 30:
		await physics_frame
	check(ground.get_patch_stats()["shown"] == 0, "1 km away: hidden")

	# On a mountain side the tiles whose ground the landscape's ledges move are fine, with no print there. As the foot of one
	# is reached some are and some are not.
	eye.free()
	gen.uplift = 4.0
	gen.generate()
	land.rebuild()
	land.load_all_heights()
	var least := 1.0
	var foot := Vector3.INF
	var deepest := 0.02
	var bank := Vector3.INF
	for z in range(-200, 201, 4):
		for x in range(-200, 201, 4):
			var p := Vector3(x, 0, z)
			p.y = land.get_height(p)
			var share := WorldContracts.get_ground().cliff_share_at(p)
			if share > 0.01 and share < least:
				least = share
				foot = p
			# A bank: the drawn ground moves there too, but no cliff is near the patch.
			var moved := land.get_cliff_point(p).distance_to(p)
			if share == 0.0 and moved > deepest:
				var clear := true
				for dz in range(-10, 11, 2):
					for dx in range(-10, 11, 2):
						clear = clear and WorldContracts.get_ground().cliff_share_at(p + Vector3(dx, 0, dz)) == 0.0
				if clear:
					deepest = moved
					bank = p
	check(bank.is_finite(), "a bank's slumps %.2f m deep at %s" % [deepest, bank])
	walker.position = bank
	for i in 30:
		await physics_frame
	await create_timer(1.5).timeout # fine tiles stay a second
	await frames(8)
	check(ground.get_fine_tile_count() == 0, "a bank: %d fine tiles, the grid follows its slumps" % ground.get_fine_tile_count())
	check(foot.is_finite(), "a cliff's share %.2f at %s" % [least, foot])
	walker.position = foot
	for i in 30:
		await physics_frame
	await frames(8)
	check(ground.get_fine_tile_count() > 0, "the foot of a cliff: %d fine tiles" % ground.get_fine_tile_count())
	check_closed("cliff")
	check_stats("fine_for_ledges")

	# The cliffs' relief off and on again while the player stands there: the patch reads its ground again each time.
	var with_ledges := ground.get_fine_tile_count()
	var reliefs := [land.cliff_relief, land.bank_relief, land.terracette_relief]
	land.cliff_relief = 0.0
	land.terracette_relief = 0.0
	ground.refresh_ground() # as a patch that comes there finds it
	await create_timer(2.5).timeout # looked at once a second, and fine tiles stay one
	await frames(8)
	check(ground.get_fine_tile_count() == 0, "cliffs off: %d fine tiles" % ground.get_fine_tile_count())
	land.cliff_relief = reliefs[0]
	land.terracette_relief = reliefs[2]
	await create_timer(2.5).timeout
	await frames(8)
	check(ground.get_fine_tile_count() == with_ledges, "cliffs on again, nobody moved: %d fine tiles of %d" % [ground.get_fine_tile_count(), with_ledges])
	check_closed("cliffs on again")

	print("PATCH_TILES_RESULT %s" % ("PASS" if fails == 0 else "FAIL (%d)" % fails))
	quit(0 if fails == 0 else 1)
