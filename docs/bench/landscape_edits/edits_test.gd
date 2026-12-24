# Run-time ground edits on Landscape3D (docs/ideas/landscape-runtime-edits.md): a crater in the mesh, the
# collision, get_height() and the ground contract; no cracks; the edit modes; saved edits giving the same ground;
# plants cleared; TerrainDeformer3D on a Landscape3D; the reference load (20 craters of 5 to 10 m) timed.
# godot --headless --path docs/bench/landscape_edits --script edits_test.gd
extends SceneTree

var fails := 0
var world: Node3D
var gen: TerrainGenerator3D
var dm: TerrainDataMap3D
var land: Landscape3D
var proj := Projection.create_perspective(50.0, 16.0 / 9.0, 0.1, 20000.0)


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


func _edge_key(a: Vector3, b: Vector3) -> String:
	var ka := "%d,%d" % [roundi(a.x * 8.0), roundi(a.z * 8.0)]
	var kb := "%d,%d" % [roundi(b.x * 8.0), roundi(b.z * 8.0)]
	return ka + ";" + kb if ka < kb else kb + ";" + ka


# Edges not shared by exactly two triangles, but for the grid's outer border (shared by one).
func _bad_edges(tris: PackedVector3Array, lo: Vector2, hi: Vector2) -> int:
	var edges := {}
	for i in range(0, tris.size(), 3):
		for e in 3:
			var k := _edge_key(tris[i + e], tris[i + (e + 1) % 3])
			edges[k] = edges.get(k, 0) + 1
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
		var outer := (ax == bx and (ax == lo.x or ax == hi.x)) or (az == bz and (az == lo.y or az == hi.y))
		if not (outer and edges[k] == 1):
			bad += 1
	return bad


func _no_cracks(ls: Landscape3D) -> int:
	var lo := ls.origin
	var hi := ls.origin + Vector2(ls.get_chunk_grid()) * ls.chunk_quads * ls.spacing
	return _bad_edges(ls.get_drawn_triangles(), lo, hi)


# The drawn surface at p (the triangle under it, interpolated).
func _drawn_height(ls: Landscape3D, p: Vector3) -> float:
	var tris := ls.get_drawn_triangles()
	var q := Vector2(p.x, p.z)
	for i in range(0, tris.size(), 3):
		var a := Vector2(tris[i].x, tris[i].z)
		var b := Vector2(tris[i + 1].x, tris[i + 1].z)
		var c := Vector2(tris[i + 2].x, tris[i + 2].z)
		var d := (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y)
		if absf(d) < 1e-9:
			continue
		var l1 := ((b.y - c.y) * (q.x - c.x) + (c.x - b.x) * (q.y - c.y)) / d
		var l2 := ((c.y - a.y) * (q.x - c.x) + (a.x - c.x) * (q.y - c.y)) / d
		var l3 := 1.0 - l1 - l2
		if l1 >= -1e-5 and l2 >= -1e-5 and l3 >= -1e-5:
			return l1 * tris[i].y + l2 * tris[i + 1].y + l3 * tris[i + 2].y
	return NAN


func _species(mesh: Mesh, spacing: float, footprint: float) -> PlantSpecies:
	var sp := PlantSpecies.new()
	sp.meshes = [mesh]
	sp.spacing = spacing
	sp.footprint = footprint
	sp.density = 1.0
	sp.slope_range = Vector2(0, 90)
	sp.height_range = Vector2(-10000, 10000)
	return sp


func _count(v: VegetationField3D, at: Vector3, r: float) -> int:
	var n := 0
	for p in v.get_placements(0):
		if Vector2(p.x - at.x, p.z - at.z).length() <= r:
			n += 1
	return n


# The path tracer's grass stand-ins under a node.
func _ray_shells(n: Node) -> int:
	var c := 1 if String(n.name).begins_with("RayShell") else 0
	for child in n.get_children(true):
		c += _ray_shells(child)
	return c


func _landscape(name: String) -> Landscape3D:
	var ls := Landscape3D.new()
	ls.name = name
	ls.cliff_relief = 0.0
	ls.bank_relief = 0.0
	ls.terracette_relief = 0.0 # relief_at then carries only the edits
	ls.spacing = 1.0
	ls.chunk_quads = 32
	ls.lod_levels = 4
	world.add_child(ls)
	ls.source = ls.get_path_to(gen)
	ls.rebuild()
	ls.load_all_heights()
	return ls


# Frames until the ground under p has collision (the stream builds the tiles round the target).
func _collision_at(ls: Landscape3D, p: Vector3) -> bool:
	var size := ls.chunk_quads * ls.spacing
	var c := Vector2i(floori((p.x - ls.origin.x) / size), floori((p.z - ls.origin.y) / size))
	for i in 120:
		if ls.has_chunk_collision(c):
			return true
		await physics_frame
	return false


func _ray_y(p: Vector3) -> float:
	await physics_frame
	await physics_frame
	var space := world.get_world_3d().direct_space_state
	var hit := space.intersect_ray(PhysicsRayQueryParameters3D.create(Vector3(p.x, 2000.0, p.z), Vector3(p.x, -2000.0, p.z)))
	return hit.position.y if hit else NAN


func _initialize() -> void:
	world = Node3D.new()
	get_root().add_child(world)
	await process_frame
	gen = TerrainGenerator3D.new()
	gen.generate_on_ready = false
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.strata_enabled = false
	gen.dunes_enabled = false
	gen.deposition = 0.0
	gen.moraine_age = 0.0
	gen.scree_age = 0.0
	gen.meander_age = 0.0
	gen.outwash_age = 0.0
	gen.size = Vector2(512, 512)
	gen.cell_size = 16.0
	gen.seed = 3
	world.add_child(gen)
	check(gen.generate(), "the generator runs")

	land = _landscape("Land")
	land.material = TerrainMaterial3D.new()
	check(land.material.get_page_material(false).is_valid() and land.material.get_page_pick_material().is_valid(), "the ground's page shader and the one that picks its pixels are made")
	# The patch GroundSurface3D draws round a character: a copy that reads pages, and tries the small hit shader first.
	var patch_ground := TerrainMaterial3D.new()
	patch_ground.ground_deform_enabled = true
	var patch_copy: TerrainMaterial3D = patch_ground.duplicate()
	patch_copy.set_vt_driven(true)
	patch_copy.set_shader_parameter("ground_deform_patch", true)
	await process_frame
	var patch_code := patch_copy.shader.code
	check(patch_code.contains("tm_patch_touched(wp.xz)") and patch_code.contains("if (RAY_CHEAP_HIT || !ground_deform_patch"), "the ground round a character reads pages where nothing marked it")
	check(patch_copy.get_page_material(false).is_valid() and patch_copy.get_page_pick_material().is_valid(), "in raster it has a page shader and a pick of its own")
	var target := Node3D.new()
	world.add_child(target)
	land.collision_target = land.get_path_to(target)
	check(not land.has_height_edits() and land.get_height_edits().is_empty() and land.get_edit_tile_count() == 0, "off by default: no edits, nothing saved")

	# A 4 m crater (Glasstone and Dolan dry soil: 2 m deep, lip 0.5 m at 5 m).
	var p := Vector3(40.0, 0.0, 30.0)
	var h0 := land.get_height(p)
	var lip_at := p + Vector3(5.0, 0, 0)
	var lip0 := land.get_height(lip_at)
	var far_at := p + Vector3(30.0, 0, 0)
	var far0 := land.get_height(far_at)
	var eye := Transform3D(Basis(), p + Vector3(0, h0 + 25.0, 40.0)).looking_at(p + Vector3(0, h0, 0))
	land.update_lods(eye, proj, 540.0)
	var shot_tris := land.get_drawn_triangles()
	var seen := [Rect2()]
	land.heights_edited.connect(func(r: Rect2) -> void: seen[0] = r)
	var ground_seen := [Rect2()]
	var on_ground := func(r: Rect2) -> void: ground_seen[0] = r
	WorldContracts.get_ground().ground_edited.connect(on_ground)
	var albedo0: Color = WorldContracts.get_ground().albedo_at(p)
	var albedo_far0: Color = WorldContracts.get_ground().albedo_at(far_at)
	var relief0: float = WorldContracts.get_ground().relief_at(p).x
	land.add_crater(p, 4.0)
	land.flush_edits()
	var h1 := land.get_height(p)
	check(absf((h1 - h0) + 2.0) < 0.05, "the crater floor is 2 m down (%.3f m)" % (h1 - h0))
	check(absf((land.get_height(lip_at) - lip0) - 0.5) < 0.02, "the lip crest is 0.5 m up at 1.25 radii (%.3f m)" % (land.get_height(lip_at) - lip0))
	check(land.get_height(far_at) == far0, "ground past the ejecta is untouched")
	check(absf(land.get_source_height(p) - h0) < 1e-4 and absf(land.get_edit_offset(p) - (h1 - h0)) < 1e-4, "the source height is kept; the offset is the edit (%.3f)" % land.get_edit_offset(p))
	var marks := land.get_edit_marks(p)
	check(marks.x > 0.99 and marks.y > 0.5 and land.get_edit_marks(far_at) == Vector2(), "the bowl is marked disturbed and scorched (%s)" % marks)
	check(seen[0].has_point(Vector2(p.x, p.z)) and seen[0].size.x < 40.0, "heights_edited reports the changed rect (%s)" % seen[0])
	check(ground_seen[0].has_point(Vector2(p.x, p.z)), "the ground contract reports it too (%s)" % ground_seen[0])
	WorldContracts.get_ground().ground_edited.disconnect(on_ground) # the contract outlives this script
	var wg := WorldContracts.get_ground()
	var albedo1: Color = wg.albedo_at(p)
	check(albedo1.a >= 0.0 and not albedo1.is_equal_approx(albedo0) and wg.albedo_at(far_at) == albedo_far0, "the ground's albedo follows the marks (%s against %s), not past them" % [albedo1, albedo0])
	check(absf(wg.edit_at(p) - (h1 - h0)) < 1e-3, "WorldGround.edit_at gives the edit (%.3f)" % wg.edit_at(p))
	check(relief0 == 0.0 and absf(wg.relief_at(p).x - land.get_edit_offset(p)) < 1e-4, "relief_at carries the edit (%.3f; placers stand on the edited ground)" % wg.relief_at(p).x)
	land.update_lods(eye, proj, 540.0)
	var dh := _drawn_height(land, p)
	check(absf(dh - h1) < 0.2, "the drawn mesh has the crater (%.3f against %.3f)" % [dh, h1])
	check(land.get_drawn_triangles() != shot_tris, "the drawn triangles changed")
	var bad := _no_cracks(land)
	check(bad == 0, "no cracks after the edit (%d bad edges)" % bad)
	# Far away the crater is still there at the coarse level, still watertight.
	var high := Transform3D(Basis(), p + Vector3(0, 1500.0, 1500.0)).looking_at(p)
	land.update_lods(high, proj, 540.0)
	check(_no_cracks(land) == 0, "no cracks from far away")
	land.update_lods(eye, proj, 540.0)
	# Collision: the ray meets the crater floor.
	target.global_position = p + Vector3(0, h1, 0)
	var has_col: bool = await _collision_at(land, p)
	check(has_col, "collision round the crater")
	var ry: float = await _ray_y(p)
	check(absf(ry - h1) < 0.05, "a ray down hits the crater floor (%.3f against %.3f)" % [ry, h1])
	var ry_lip: float = await _ray_y(lip_at)
	check(absf(ry_lip - land.get_height(lip_at)) < 0.05, "and the lip (%.3f against %.3f)" % [ry_lip, land.get_height(lip_at)])

	# Modes. SET levels a pad; LOWER and RAISE only move ground the right way; NaN pixels are skipped.
	var pad_at := Vector3(-60.0, 0, -40.0)
	var pad_y := land.get_height(pad_at) + 1.5
	var img := Image.create_empty(9, 9, false, Image.FORMAT_RF)
	img.fill(Color(pad_y, 0, 0))
	img.set_pixel(0, 0, Color(NAN, 0, 0))
	land.edit_heights(Rect2(pad_at.x - 4.5, pad_at.z - 4.5, 9, 9), img, Landscape3D.EDIT_SET)
	land.flush_edits()
	check(absf(land.get_height(pad_at) - pad_y) < 1e-3 and absf(land.get_height(pad_at + Vector3(2, 0, 2)) - pad_y) < 1e-3, "SET levels a pad (%.3f against %.3f)" % [land.get_height(pad_at), pad_y])
	check(absf(land.get_height(pad_at + Vector3(-4, 0, -4)) - land.get_source_height(pad_at + Vector3(-4, 0, -4))) < 1e-3, "a NaN pixel leaves its ground")
	var lower := Image.create_empty(9, 9, false, Image.FORMAT_RF)
	lower.fill(Color(pad_y + 3.0, 0, 0))
	land.edit_heights(Rect2(pad_at.x - 4.5, pad_at.z - 4.5, 9, 9), lower, Landscape3D.EDIT_LOWER)
	land.flush_edits()
	check(absf(land.get_height(pad_at) - pad_y) < 1e-3, "LOWER to a higher level changes nothing")
	land.edit_heights(Rect2(pad_at.x - 4.5, pad_at.z - 4.5, 9, 9), lower, Landscape3D.EDIT_RAISE, 0.5)
	land.flush_edits()
	check(absf(land.get_height(pad_at) - (pad_y + 1.5)) < 1e-3, "RAISE at weight 0.5 goes half way (%.3f)" % (land.get_height(pad_at) - pad_y))

	# Saved edits applied on load give the same ground: a second landscape over the same source.
	var data := land.get_height_edits()
	check(data.size() > 16 and land.has_height_edits(), "the edits save (%d bytes, %d tiles)" % [data.size(), land.get_edit_tile_count()])
	var copy := Landscape3D.new()
	copy.cliff_relief = 0.0
	copy.bank_relief = 0.0
	copy.terracette_relief = 0.0
	copy.spacing = 1.0
	copy.chunk_quads = 32
	copy.lod_levels = 4
	copy.height_edits = data
	world.add_child(copy)
	copy.source = copy.get_path_to(gen)
	copy.rebuild()
	copy.load_all_heights()
	var same := true
	for z in range(-80, 80, 3):
		for x in range(-80, 80, 3):
			var q := Vector3(x + 0.25, 0, z + 0.75)
			same = same and land.get_height(q) == copy.get_height(q)
	check(same, "saved edits applied on load give the same ground")
	land.update_lods(eye, proj, 540.0)
	copy.update_lods(eye, proj, 540.0)
	check(land.get_drawn_triangles() == copy.get_drawn_triangles(), "and the same mesh")
	copy.queue_free()

	# Plants: a crater clears its own (the bowl and lip), the rest stay.
	dm = TerrainDataMap3D.new()
	dm.size = 512.0
	dm.resolution = 128
	dm.bake_on_ready = false
	world.add_child(dm)
	dm.height_source = dm.get_path_to(gen)
	dm.bake()
	var b := Biome.new()
	b.species = [_species(BoxMesh.new(), 2.0, 0.5)]
	var v := VegetationField3D.new()
	v.biome = b
	v.tile_size = 32.0
	v.populate_on_ready = false
	world.add_child(v)
	v.data_map = v.get_path_to(dm)
	var g_at := Vector3(100.0, 0, -100.0)
	v.populate()
	var before := _count(v, g_at, 4.0)
	var around := _count(v, g_at, 40.0) - _count(v, g_at, 25.0)
	land.add_crater(g_at, 6.0)
	land.flush_edits()
	v.populate()
	check(before > 0 and _count(v, g_at, 4.0) == 0, "plants go from the crater (%d before)" % before)
	check(around > 0 and _count(v, g_at, 40.0) - _count(v, g_at, 25.0) == around, "plants past it stay (%d)" % around)
	land.clear_edits()
	v.populate()
	check(_count(v, g_at, 4.0) == before and not land.has_height_edits(), "clear_edits brings the ground and the plants back")
	check(land.get_height(p) == h0, "and the crater goes")
	v.queue_free()

	# Grass: a crater past the near blades has the far rings' tiles over it built again, in a settled still_shot field too.
	OS.set_environment("BERLENGA_RAY_SHELL_SHOW", "1") # The stand-ins without a path tracer (headless).
	var g := GrassField3D.new()
	g.radius = 24.0
	g.far_ring_range = 80.0
	g.still_shot = true
	world.add_child(g)
	g.set_process(false)
	for i in 400:
		g.update_at(Vector3.ZERO)
		if g.is_still_frozen():
			break
	var settled := g.is_still_frozen()
	var rings: int = g.get_tile_builds().y
	land.add_crater(Vector3(50.0, 0, 0), 6.0)
	land.flush_edits()
	for i in 400:
		g.update_at(Vector3.ZERO)
		if g.is_still_frozen():
			break
	check(settled and rings > 0 and g.get_tile_builds().y > rings, "far grass over a crater is built again (%d ring tiles, then %d more)" % [rings, g.get_tile_builds().y - rings])
	# The far shell past the rings, and the path tracer's stand-ins for the near blades, drop the sward there as well.
	var shell: int = g.get_shell_column_count()
	var stand_ins: int = g.get_ray_shell_triangles()
	land.add_crater(Vector3(0, 0, 160.0), 10.0)
	land.add_crater(Vector3(8.0, 0, 0), 5.0)
	land.flush_edits()
	for i in 400:
		g.update_at(Vector3.ZERO)
		if g.is_still_frozen():
			break
	check(shell > 0 and g.get_shell_column_count() < shell, "the far shell leaves a crater bare (%d columns, then %d)" % [shell, g.get_shell_column_count()])
	check(stand_ins > 0 and g.get_ray_shell_triangles() < stand_ins, "the path tracer's grass stand-ins do too (%d triangles, then %d)" % [stand_ins, g.get_ray_shell_triangles()])
	# One wide enough to leave a stand-in's whole square bare: it comes back when the edit goes.
	land.add_crater(Vector3(8.0, 0, 8.0), 20.0)
	land.flush_edits()
	for i in 400:
		g.update_at(Vector3.ZERO)
		if g.is_still_frozen():
			break
	var bare: int = g.get_ray_shell_triangles()
	land.clear_edits()
	for i in 400:
		g.update_at(Vector3.ZERO)
		if g.is_still_frozen():
			break
	check(bare < stand_ins and g.get_ray_shell_triangles() >= stand_ins, "and stand there again once the edits are cleared (%d triangles, %d, then %d)" % [stand_ins, bare, g.get_ray_shell_triangles()])
	# A second field, whose map ends short of the first one's grass, leaves the first one's stand-ins to it.
	var far_map := TerrainDataMap3D.new()
	far_map.size = 32.0
	far_map.resolution = 16
	far_map.bake_on_ready = false
	far_map.position = Vector3(400.0, 0, 0)
	world.add_child(far_map)
	far_map.height_source = far_map.get_path_to(gen)
	far_map.bake()
	var other := GrassField3D.new()
	other.radius = 24.0
	world.add_child(other)
	other.set_process(false)
	other.data_map = other.get_path_to(far_map)
	g.data_map = g.get_path_to(dm)
	g.still_shot = false
	g.still_shot = true
	for i in 400:
		g.update_at(Vector3.ZERO)
		if g.is_still_frozen() and i > 0:
			break
	stand_ins = g.get_ray_shell_triangles()
	land.add_crater(Vector3(8.0, 0, 0), 5.0)
	land.flush_edits()
	var shells := _ray_shells(world)
	other.update_at(Vector3.ZERO)
	check(shells > 0 and _ray_shells(world) >= shells, "a second field's update deletes none of the first one's stand-ins (%d, then %d)" % [shells, _ray_shells(world)])
	for i in 400:
		g.update_at(Vector3.ZERO)
		if g.is_still_frozen():
			break
	check(g.get_ray_shell_triangles() > stand_ins / 2 and g.get_ray_shell_triangles() < stand_ins, "a second field's shorter map leaves them be (%d triangles, then %d)" % [stand_ins, g.get_ray_shell_triangles()])
	other.free()
	far_map.free()
	land.clear_edits()
	# An opening in the terrain (a cave mouth) as well: found through the data map's generator.
	g.data_map = g.get_path_to(dm)
	g.still_shot = false
	g.still_shot = true
	for i in 400:
		g.update_at(Vector3.ZERO)
		if g.is_still_frozen() and i > 0:
			break
	shell = g.get_shell_column_count()
	gen.add_hole(Transform3D(Basis().scaled(Vector3(12.0, 500.0, 12.0)), Vector3(160.0, 0, 0)))
	for i in 400:
		g.update_at(Vector3.ZERO)
		if g.is_still_frozen():
			break
	check(shell > 0 and g.get_shell_column_count() < shell, "the far shell leaves an opening in the terrain bare (%d columns, then %d)" % [shell, g.get_shell_column_count()])
	gen.clear_holes()
	g.queue_free()
	land.clear_edits()

	# TerrainDeformer3D on a Landscape3D: a bowl brush carves the landscape's heights.
	var def := TerrainDeformer3D.new()
	def.auto_apply = false
	world.add_child(def)
	var brush := TerrainBrush3D.new()
	brush.profile = TerrainBrush3D.PROFILE_BOWL
	brush.mode = TerrainBrush3D.MODE_LOWER
	brush.size = Vector2(12, 12)
	brush.depth = 3.0
	brush.falloff = 2.0
	world.add_child(brush)
	var bp := Vector3(-20.0, 0, 60.0)
	var bh := land.get_height(bp)
	brush.global_position = Vector3(bp.x, bh, bp.z)
	def.terrain = def.get_path_to(land)
	def.brushes = [def.get_path_to(brush)]
	check(def.get_backend() == TerrainDeformer3D.BACKEND_LANDSCAPE, "the deformer drives a Landscape3D")
	def.apply()
	check(land.get_height(bp) < bh - 2.0 and land.has_height_edits(), "its brush carves the landscape (%.2f m)" % (land.get_height(bp) - bh))
	def.queue_free()
	brush.queue_free()
	land.clear_edits()

	# Edits on ground not read yet (streamed heights): once read, the ground is the source plus the edit.
	var st := Landscape3D.new()
	st.cliff_relief = 0.0
	st.bank_relief = 0.0
	st.terracette_relief = 0.0
	st.spacing = 1.0
	st.chunk_quads = 32
	st.lod_levels = 4
	world.add_child(st)
	st.source = st.get_path_to(gen)
	st.rebuild()
	var sp := Vector3(-150.0, 0, 150.0)
	st.add_crater(sp, 5.0)
	st.flush_edits()
	st.load_all_heights()
	var exact := true
	for z in range(-14, 15, 2):
		for x in range(-14, 15, 2):
			var q := sp + Vector3(x, 0, z)
			exact = exact and absf(st.get_height(q) - (st.get_source_height(q) + st.get_edit_offset(q))) < 1e-4 and absf(st.get_source_height(q) - land.get_source_height(q)) < 1e-4
	check(exact, "streamed ground read after the edit is the source plus the edit")
	check(absf(st.get_edit_offset(sp) + 2.5) < 0.03, "and the crater is there (%.3f m)" % st.get_edit_offset(sp))
	st.queue_free()

	# Paged heights (a pool far smaller than the grid), the edit left to the frame loop: it applies between worker
	# batches within a few frames, and pages read later carry it.
	var pg := Landscape3D.new()
	pg.cliff_relief = 0.0
	pg.bank_relief = 0.0
	pg.terracette_relief = 0.0
	pg.spacing = 1.0
	pg.chunk_quads = 32
	pg.lod_levels = 4
	pg.height_pool_mb = 0.125
	world.add_child(pg)
	pg.source = pg.get_path_to(gen)
	pg.rebuild()
	var pq := Vector3(-120.0, 0, -120.0)
	var pages0: int = pg.get_stats()["pages"]
	pg.add_crater(pq, 5.0)
	pg.flush_edits()
	var pp := Vector3(120.0, 0, 120.0)
	var peye := Transform3D(Basis(), pp + Vector3(0, 60.0, 60.0)).looking_at(pp)
	pg.update_lods(peye, proj, 540.0)
	check(bool(pg.get_stats()["paged"]), "a paged grid (%d pages)" % pg.get_stats()["pages"])
	pg.add_crater(pp, 5.0)
	var frames := 0
	while pg.get_pending_edit_count() > 0 and frames < 10:
		pg.update_lods(peye, proj, 540.0)
		await process_frame
		frames += 1
	check(pg.get_pending_edit_count() == 0 and frames <= 4, "the edit applies at once with no worker reading the grid, else within a few frames (%d)" % frames)
	for k in 4:
		pg.update_lods(peye, proj, 540.0)
		await process_frame
	var pexact := true
	for z in range(-12, 13, 3):
		for x in range(-12, 13, 3):
			var q := pp + Vector3(x, 0, z)
			pexact = pexact and absf(pg.get_height(q) - (land.get_source_height(q) + pg.get_edit_offset(q))) < 0.01
	check(pexact, "paged ground is the source plus the edit (to the pages' 1/256 m)")
	check(absf(pg.get_edit_offset(pp) + 2.5) < 1e-3, "the crater is there (%.3f m)" % pg.get_edit_offset(pp))
	# The crater made before any page was read: the pages read afterwards (from the world cache) carry it.
	var qeye := Transform3D(Basis(), pq + Vector3(0, 60.0, 60.0)).looking_at(pq)
	for k in 6:
		pg.update_lods(qeye, proj, 540.0)
		await process_frame
	var later := true
	for z in range(-12, 13, 3):
		for x in range(-12, 13, 3):
			var q := pq + Vector3(x, 0, z)
			later = later and absf(pg.get_height(q) - (land.get_source_height(q) + pg.get_edit_offset(q))) < 0.01
	check(later and absf(pg.get_edit_offset(pq) + 2.5) < 1e-3, "pages read after the edit carry it (%d pages, then %d)" % [pages0, pg.get_stats()["pages"]])
	check(_no_cracks(pg) == 0, "paged: no cracks after the edit")
	pg.queue_free()
	# The world cache keeps the source: a fresh paged landscape there has no crater.
	var pc := Landscape3D.new()
	pc.cliff_relief = 0.0
	pc.spacing = 1.0
	pc.chunk_quads = 32
	pc.lod_levels = 4
	pc.height_pool_mb = 0.125
	world.add_child(pc)
	pc.source = pc.get_path_to(gen)
	pc.rebuild()
	for k in 4:
		pc.update_lods(peye, proj, 540.0)
		await process_frame
	check(absf(pc.get_height(pp) - land.get_source_height(pp)) < 0.01 and not pc.has_height_edits(), "the world cache keeps the unedited ground (%.3f against %.3f)" % [pc.get_height(pp), land.get_source_height(pp)])
	pc.queue_free()

	# The reference load: 20 craters of 5 to 10 m, one a frame, then all in one frame.
	var rng := RandomNumberGenerator.new()
	rng.seed = 612
	var worst := 0.0
	var total := 0.0
	var centres := []
	for i in 20:
		var c := Vector3(rng.randf_range(-200, 200), 0, rng.randf_range(-200, 200))
		var r := rng.randf_range(2.5, 5.0) # 5 to 10 m across
		centres.append([c, r])
		var t0 := Time.get_ticks_usec()
		land.add_crater(c, r)
		land.flush_edits()
		var ms := (Time.get_ticks_usec() - t0) / 1000.0
		worst = maxf(worst, ms)
		total += ms
		await process_frame
	print("     20 craters one a frame: %.1f ms in all, worst %.1f ms (applied %.1f ms, %d chunks last)" % [total, worst, land.get_stats()["last_edit_msec"], land.get_stats()["last_edit_chunks"]])
	check(total < 1000.0, "20 craters within a second (%.0f ms)" % total)
	land.update_lods(eye, proj, 540.0)
	check(_no_cracks(land) == 0, "no cracks after 20 craters")
	land.clear_edits()
	var t1 := Time.get_ticks_usec()
	for e in centres:
		land.add_crater(e[0], e[1])
	land.flush_edits()
	print("     20 craters in one frame: %.1f ms" % ((Time.get_ticks_usec() - t1) / 1000.0))

	print("%d checks failed" % fails)
	print("EDITS_RESULT %s" % ("FAIL" if fails else "PASS"))
	quit(1 if fails else 0)
