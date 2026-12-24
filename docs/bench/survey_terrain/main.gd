extends Node3D
# Terrain from survey data (docs/ideas/survey-terrain.md, items 1 and 2): a surface class map on TerrainMaterial3D and
# a PlantSurvey on VegetationField3D, over a 64 m square of flat ground with a road (asphalt), a gravel verge and
# paving, the rest left to the material's own rules.
#
# godot --path docs/bench/survey_terrain --rendering-driver vulkan -- [options]
#   --test         run the checks, print PASS/FAIL, quit
#   --out=a.png    save raster and path-traced shots (a_raster.png, a_pt.png) of the road edge
#   --res=WxH      window size (default 960x540)
#   --pt-spp=N     path-traced samples per pixel (default 64)
#   --no-classes   the same scene without the class map (the before frame)
#   --lines        item 3 instead: a Landscape3D with a 2 m quay wall and an oblique 15 cm kerb as breaklines
#                  (with --test: heights either side, the wall mesh, collision rays; with --out: the shots)
#   --no-lines     with --lines: the same ground without its breaklines (the before frame)
#   --forest       a complete PlantSurvey of 4000 trees over 2 km, the camera at one end: past where the streamed trees
#                  stop, the far trees (VegetationField3D.far_trees) stand at the surveyed places and heights (with
#                  --test: checked; with --out: the shot; --forest=all: every tree in full instead, the reference)
#   --no-tail      with --forest: the trees go at their range's end (VegetationField3D.far_reach 1), not thinned past it
#   --showcase     with --out: one frame of all four together for the site, no stand-in plants: a marked asphalt road,
#                  a 15 cm kerb up to a paved walk, and a 2 m quay wall down to gravel (--res=1920x1080)

const SIZE := 64.0
const PX := 64 # class map texels a side: 1 m each
const CODE_GRASS := 30 # ESA WorldCover codes; 30 grassland is left to the rules
const CODE_ROAD := 50 # built-up, here mapped to asphalt
const CODE_GRAVEL := 60 # bare, here mapped to gravel
const CODE_PAVING := 51 # a code of the user's own for paving

var kv := {}
var fails := 0
var mat: TerrainMaterial3D
var field: VegetationField3D
var survey: PlantSurvey
var data_map: TerrainDataMap3D
var cam: Camera3D
var env: Environment

func check(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		fails += 1

func class_of(x: float, z: float) -> int:
	if x < -4.0:
		return CODE_ROAD if x > -14.0 else CODE_PAVING
	if x < 0.0:
		return CODE_GRAVEL
	return CODE_GRASS

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var p: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		kv[p[0]] = p[1] if p.size() > 1 else "1"
	var res: PackedStringArray = String(kv.get("res", "960x540")).split("x")
	get_window().size = Vector2i(int(res[0]), int(res[1]))

	env = Environment.new()
	env.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, -130, 0)
	sun.shadow_enabled = true
	add_child(sun)

	if kv.has("showcase"):
		await _showcase()
		get_tree().quit()
		return
	if kv.has("forest"):
		await _forest()
		get_tree().quit(1 if fails else 0)
		return
	if kv.has("lines"):
		await _lines()
		get_tree().quit(1 if fails else 0)
		return
	mat = TerrainMaterial3D.new()
	if not kv.has("no-classes"):
		var img := Image.create(PX, PX, false, Image.FORMAT_R8)
		for j in PX:
			for i in PX:
				var x := -SIZE * 0.5 + (i + 0.5) * SIZE / PX
				var z := -SIZE * 0.5 + (j + 0.5) * SIZE / PX
				img.set_pixel(i, j, Color8(class_of(x, z), 0, 0))
		mat.surface_class_rect = Rect2(-SIZE * 0.5, -SIZE * 0.5, SIZE, SIZE)
		mat.set_surface_class(CODE_GRASS, TerrainMaterial3D.TARGET_NONE)
		mat.set_surface_class(CODE_ROAD, TerrainMaterial3D.TARGET_ASPHALT)
		mat.set_surface_class(CODE_GRAVEL, TerrainMaterial3D.TARGET_GRAVEL)
		mat.set_surface_class(CODE_PAVING, TerrainMaterial3D.TARGET_PAVING)
		mat.surface_class_map = img
		# Item 4: a dashed centre line (3 m dashes, 9 m gaps) and solid 15 cm edge lines on the road.
		var centre := TerrainMarking.new()
		centre.points = PackedVector2Array([Vector2(-9, -32), Vector2(-9, 32)])
		centre.dash = Vector2(3, 9)
		var edge := TerrainMarking.new()
		edge.points = PackedVector2Array([Vector2(-4.6, -32), Vector2(-4.6, 32)])
		edge.width = 0.15
		# A double line on the paving: two 10 cm lines with a 10 cm gap.
		var d1 := TerrainMarking.new()
		d1.points = PackedVector2Array([Vector2(-20.1, -32), Vector2(-20.1, 32)])
		var d2 := TerrainMarking.new()
		d2.points = PackedVector2Array([Vector2(-19.9, -32), Vector2(-19.9, 32)])
		mat.markings = [centre, edge, d1, d2]
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(SIZE, SIZE)
	pm.subdivide_width = 63
	pm.subdivide_depth = 63
	ground.mesh = pm
	ground.material_override = mat
	add_child(ground)

	cam = Camera3D.new()
	cam.fov = 60.0
	add_child(cam)
	cam.position = Vector3(-2.0, 1.7, 10.0)
	cam.look_at(Vector3(-6.0, 0.0, 0.0))
	cam.make_current()

	_plants()
	if kv.has("test"):
		await _test()
		print("SURVEY_TERRAIN %s (%d failed)" % ["PASS" if fails == 0 else "FAIL", fails])
		get_tree().quit(1 if fails else 0)
		return
	if kv.has("out"):
		await _shots(String(kv["out"]))
	get_tree().quit()

# A surveyed forest 2 km deep: stands with a 300 m clearing (a lake) in front of the camera's far shore. The surveyed
# species' own site rules keep it off this ground altogether, so only the survey can put a tree here. A second species
# grows by its rules, and the complete survey keeps it out too.
const FOREST := 2000.0
const FOREST_TREES := 4000
var forest_range := 300.0 # the trees' visibility range
var near_end := 1.53 # of the range: from where a streamed surveyed tree shrinks away (VegetationField3D::_far_known_end())
const STAND := Rect2(300, 0, 160, 160) # a closed stand inside it: crowns of 4 m radius side by side, 8 m apart

func _forest() -> void:
	var tree := PlantSpecies.new()
	tree.meshes = [_cone(10.0, 2.2)]
	tree.spacing = 6.0
	tree.footprint = 2.0
	tree.density = 0.7
	tree.canopy_radius = 2.2
	tree.canopy_opacity = 0.9
	if kv.has("no-tail"):
		forest_range = 330.0 # it shrinks from just past stream_radius
		near_end = 0.93
	tree.visibility_range = forest_range
	tree.far_color = Color(0.07, 0.16, 0.08, 0.8)
	tree.set_rule_range(PlantSpecies.RULE_SLOPE, Vector2(60, 90)) # cliffs only
	tree.set_rule_fade(PlantSpecies.RULE_SLOPE, 0.0)
	var other: PlantSpecies = tree.duplicate()
	other.meshes = [_cone(6.0, 1.5)]
	other.set_rule_range(PlantSpecies.RULE_SLOPE, Vector2(0, 90))
	survey = PlantSurvey.new()
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var truth := {}
	while survey.get_count() < FOREST_TREES:
		var x := rng.randf_range(-FOREST * 0.5, FOREST * 0.5)
		var z := rng.randf_range(-FOREST * 0.5, FOREST * 0.5)
		if z < -FOREST * 0.5 + 300.0 and absf(x) < 200.0:
			continue
		if STAND.has_point(Vector2(x, z)):
			continue
		var h := rng.randf_range(6.0, 18.0)
		survey.add_plant(Vector3(x, 0, z), h, 0.0, 0)
		var at := survey.get_position(survey.get_count() - 1) # as stored
		truth[Vector2(at.x, at.z).snapped(Vector2(0.01, 0.01))] = survey.get_height(survey.get_count() - 1)
	for i in 400:
		survey.add_plant(Vector3(STAND.position.x + 4.0 + (i % 20) * 8.0, 0, STAND.position.y + 4.0 + (i / 20) * 8.0), 12.0, 4.0, 0)
		var at := survey.get_position(survey.get_count() - 1)
		truth[Vector2(at.x, at.z).snapped(Vector2(0.01, 0.01))] = 12.0
	survey.complete = true
	var all: bool = kv["forest"] == "all"
	if all:
		tree.visibility_range = 0.0
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(FOREST, FOREST) * 1.2
	var gm := StandardMaterial3D.new()
	gm.albedo_color = Color(0.36, 0.38, 0.22)
	pm.material = gm
	ground.mesh = pm
	add_child(ground)
	var body := StaticBody3D.new()
	var cs := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(FOREST * 1.2, 1.0, FOREST * 1.2)
	cs.shape = box
	cs.position = Vector3(0, -0.5, 0)
	body.add_child(cs)
	add_child(body)
	cam = Camera3D.new()
	cam.fov = 50.0
	cam.far = 5000.0
	add_child(cam)
	cam.position = Vector3(0, 30.0, -FOREST * 0.5 + 5.0)
	cam.look_at(Vector3(0, 5.0, -FOREST * 0.5 + 700.0))
	cam.make_current()
	data_map = TerrainDataMap3D.new()
	data_map.size = FOREST * 1.1
	data_map.resolution = 256
	add_child(data_map)
	field = VegetationField3D.new()
	field.populate_on_ready = false
	field.far_shell = false # not under test here
	var b := Biome.new()
	b.species = [tree, other]
	field.biome = b
	field.plant_survey = survey
	add_child(field)
	field.data_map = field.get_path_to(data_map)
	field.stream_target = field.get_path_to(cam)
	field.stream_radius = 300.0
	field.far_trees_range = 4000.0
	if kv.has("no-tail"):
		field.far_reach = 1.0
	await get_tree().physics_frame
	await get_tree().physics_frame
	data_map.bake()
	if all:
		field.populate()
	else:
		field.streaming = true
		field.stream_budget_msec = 500.0
		var n := 0
		while (not field.is_stream_idle() or n < 20) and n < 3000:
			await get_tree().process_frame
			n += 1
		field.stream_budget_msec = 2.0
	if kv.has("test"):
		_forest_test(truth)
		await _forest_walk(truth)
		print("SURVEY_TERRAIN_FOREST %s (%d failed)" % ["PASS" if fails == 0 else "FAIL", fails])
		print("SURVEY_FOREST_RESULT ", "PASS" if fails == 0 else "FAIL")
	if kv.has("out"):
		await _shots(String(kv["out"]), false)

func _forest_test(truth: Dictionary) -> void:
	var eye := Vector2(cam.position.x, cam.position.z)
	var area := survey.get_complete_area() # rule-grown trees belong outside it
	var far := {}
	var strays := 0
	var twice := 0
	var tall := 0
	for holder in field.get_children(true):
		if not String(holder.name).begins_with("FarTrees"):
			continue
		for mmi in holder.get_children():
			var mm: MultiMesh = mmi.multimesh
			for i in mm.instance_count:
				var t := mm.get_instance_transform(i)
				var at := Vector2(t.origin.x, t.origin.z).snapped(Vector2(0.01, 0.01))
				if not truth.has(at):
					strays += 1 if area.has_point(Vector2(t.origin.x, t.origin.z)) else 0
					continue
				twice += 1 if far.has(at) else 0
				# A thinned tree's survivor is widened, a third as much upward (_build_far_tree_tile).
				var wide := t.basis.x.length()
				var up := t.basis.y.length()
				var h: float = truth[at]
				tall += 1 if up * 10.0 < h * 0.98 or up * 10.0 > h * 1.22 or wide * 10.0 > h * 1.62 else 0
				far[at] = true
	print("INFO far trees %d (field counts %d), nearest %.0f m, farthest %.0f m" % [far.size(), field.get_far_tree_count(), far.keys().map(func(a): return a.distance_to(eye)).min() if far.size() > 0 else 0.0, far.keys().map(func(a): return a.distance_to(eye)).max() if far.size() > 0 else 0.0])
	check(far.size() > 0, "surveyed trees stand past the streamed ones")
	check(strays == 0, "every far tree is a surveyed one (%d are not)" % strays)
	check(twice == 0, "no surveyed tree drawn twice by the far tiles (%d)" % twice)
	check(tall == 0, "far trees at their surveyed heights (%d off)" % tall)
	var missing := 0
	for d in range(0, 2000, 200):
		var there := 0
		var drawn := 0
		for at in truth:
			var e: float = at.distance_to(eye)
			if e >= d and e < d + 200:
				there += 1
				drawn += 1 if far.has(at) else 0
		missing += there - drawn if d >= 400 else 0
		print("INFO %4d-%4d m: %d surveyed, %d far trees" % [d, d + 200, there, drawn])
	# Crowns side by side close the sum of their areas (pi / 4 of the ground, times the species' opacity of 0.9).
	var closure := 0.0
	for i in 25:
		var q := STAND.position + STAND.size * (Vector2(i % 5, i / 5) * 0.1 + Vector2(0.3, 0.3))
		closure += float(field.get_canopy_at(Vector3(q.x, 0, q.y)).get("closure", 0.0)) / 25.0
	check(absf(closure - PI / 4.0 * 0.9) < 0.05, "a closed stand closes %.2f of the canopy map (surveyed %.2f)" % [closure, PI / 4.0 * 0.9])
	check(missing == 0, "every surveyed tree past 400 m has its far tree (%d missing)" % missing)
	# Past stream_radius the streamed tiles still in the scene draw their trees whole, the far trees all others.
	var c := _drawn(truth)
	if not kv.has("no-tail"):
		check(c.past > 0, "streamed tiles reach past stream_radius (%d surveyed trees on them)" % c.past)
	_check_drawn(c, "standing still")

func _check_drawn(c: Dictionary, when: String) -> void:
	check(c.both == 0, "%s: no surveyed tree stands both streamed and as a far tree (%d do)" % [when, c.both])
	check(c.neither == 0, "%s: every surveyed tree past stream_radius is drawn (%d are not)" % [when, c.neither])

# The surveyed trees past stream_radius: on streamed tiles, drawn both ways, drawn neither way. A streamed tree is still
# most of its size a little past where it starts to shrink, so it is missed only from there.
func _drawn(truth: Dictionary) -> Dictionary:
	var eye := Vector2(cam.position.x, cam.position.z)
	var far := {}
	for holder in field.get_children(true):
		if String(holder.name).begins_with("FarTrees"):
			for mmi in holder.get_children():
				for i in mmi.multimesh.instance_count:
					var o: Vector3 = mmi.multimesh.get_instance_transform(i).origin
					far[Vector2(o.x, o.z).snapped(Vector2(0.01, 0.01))] = true
	var streamed := {}
	for s in 2:
		for q in field.get_placements(s):
			streamed[Vector2(q.x, q.z).snapped(Vector2(0.01, 0.01))] = true
	var c := { past = 0, both = 0, neither = 0 }
	var end := forest_range * near_end
	var missed_from := end * (1.02 if kv.has("no-tail") else 1.1)
	for at in truth:
		var e: float = at.distance_to(eye)
		if e < field.stream_radius:
			continue
		c.past += 1 if streamed.has(at) and e < end else 0
		c.both += 1 if streamed.has(at) and far.has(at) and e < end * 0.98 else 0
		c.neither += 1 if not far.has(at) and not (streamed.has(at) and e < missed_from) else 0
	return c

func _settle() -> void:
	var n := 0
	while (not field.is_stream_idle() or n < 3) and n < 2000:
		await get_tree().process_frame
		n += 1

# The camera forward and back through the forest, then a streaming source ahead of it that comes, moves on and goes.
func _forest_walk(truth: Dictionary) -> void:
	field.stream_budget_msec = 500.0
	var source := StreamingSource3D.new()
	for leg in ["camera forward", "camera back", "a source ahead", "the source gone"]:
		var worst := { past = 0, both = 0, neither = 0 }
		if leg == "a source ahead":
			source.position = Vector3(0, 0, cam.position.z + 600.0)
			add_child(source)
		elif leg == "the source gone":
			source.queue_free()
		for i in (1 if leg == "the source gone" else 100):
			match leg:
				"camera forward": cam.position.z += 3.0
				"camera back": cam.position.z -= 3.0
				"a source ahead": source.position.z += 3.0
			await _settle()
			if i % 4 == 0:
				var c := _drawn(truth)
				for k in c:
					worst[k] = maxi(worst[k], c[k])
		_check_drawn(worst, leg)

# A cone crown on a stem, its foot at the origin.
func _cone(h: float, r: float) -> ArrayMesh:
	var cone := CylinderMesh.new()
	cone.top_radius = 0.0
	cone.bottom_radius = r
	cone.height = h * 0.8
	cone.radial_segments = 8
	cone.rings = 1
	var stem := CylinderMesh.new()
	stem.top_radius = 0.12
	stem.bottom_radius = 0.2
	stem.height = h * 0.25
	stem.radial_segments = 6
	stem.rings = 1
	var st := SurfaceTool.new()
	st.append_from(cone, 0, Transform3D(Basis(), Vector3(0, h * 0.6, 0)))
	st.append_from(stem, 0, Transform3D(Basis(), Vector3(0, h * 0.125, 0)))
	var m := StandardMaterial3D.new()
	m.albedo_color = Color(0.07, 0.16, 0.08)
	m.roughness = 0.85
	st.set_material(m)
	return st.commit()

# One tree species with two forms, 8 m and 12 m tall, crowns 2 m and 2.5 m.
func _plants() -> void:
	var sp := PlantSpecies.new()
	var meshes := []
	for d in [[8.0, 2.0], [12.0, 2.5]]:
		var cm := CylinderMesh.new()
		cm.height = d[0]
		cm.top_radius = d[1]
		cm.bottom_radius = d[1]
		var am := ArrayMesh.new()
		var arrays := cm.get_mesh_arrays()
		var v: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		for k in v.size():
			v[k].y += d[0] * 0.5 # base on the ground, top at the height
		arrays[Mesh.ARRAY_VERTEX] = v
		am.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		meshes.append(am)
	sp.meshes = meshes
	sp.spacing = 5.0
	sp.footprint = 1.0
	sp.density = 1.0
	sp.canopy_radius = 2.0
	survey = PlantSurvey.new()
	survey.add_plant(Vector3(-9.0, 0.0, -10.0), 10.0, 0.0, 0) # on the road: only a survey puts it there
	survey.add_plant(Vector3(-20.0, 0.0, 8.0), 6.5, 1.5, 0)
	survey.add_plant(Vector3(12.0, 0.0, 3.0), 12.0, 3.0, 0)
	survey.add_plant(Vector3(20.0, 0.0, -15.0), 1.2, 0.0, 0) # under min_height: left out
	survey.complete = false
	field = VegetationField3D.new()
	field.populate_on_ready = false
	field.far_volume = false
	field.tile_size = 8.0
	var b := Biome.new()
	b.species = [sp]
	field.biome = b
	field.plant_survey = survey
	add_child(field)
	# The ground for the placement map: a flat collider under the plane.
	var body := StaticBody3D.new()
	var cs := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(SIZE + 8.0, 1.0, SIZE + 8.0)
	cs.shape = box
	cs.position = Vector3(0, -0.5, 0)
	body.add_child(cs)
	add_child(body)
	var dm := TerrainDataMap3D.new()
	dm.size = SIZE
	dm.resolution = 64
	add_child(dm)
	field.data_map = field.get_path_to(dm)
	data_map = dm

func _placed() -> Array:
	var out := []
	for p in field.get_placements(0):
		if absf(p.x) < SIZE * 0.5 and absf(p.z) < SIZE * 0.5:
			out.append(p)
	return out

func _test() -> void:
	await get_tree().process_frame
	# Item 1: the material's own reads (the CPU side of the contract).
	check(mat.has_surface_classes(), "class map set")
	check(mat.get_surface_class_at(Vector3(-9, 0, 0)) == CODE_ROAD, "class code read back on the road")
	var w: PackedFloat32Array = mat.get_surface_weights_at(Vector3(-9, 0, 0))
	check(w.size() == TerrainMaterial3D.TARGET_MAX + 1 and w[TerrainMaterial3D.TARGET_ASPHALT] > 0.99, "road is all asphalt: %s" % [w])
	w = mat.get_surface_weights_at(Vector3(10, 0, 0))
	check(w[TerrainMaterial3D.TARGET_MAX] > 0.99, "grass class left to the rules: %s" % [w])
	w = mat.get_surface_weights_at(Vector3(-4.0, 0, 0)) # the road and gravel edge
	check(w[TerrainMaterial3D.TARGET_ASPHALT] > 0.2 and w[TerrainMaterial3D.TARGET_GRAVEL] > 0.2, "edge blends road and gravel: %s" % [w])
	check(is_equal_approx(mat.get_surface_plant_share_at(Vector3(-9, 0, 0)), 0.0), "no plants on asphalt by default")
	check(is_equal_approx(mat.get_surface_plant_share_at(Vector3(10, 0, 0)), 1.0), "plants on the rules' ground")
	mat.set_surface_plant_share(TerrainMaterial3D.SURFACE_GRAVEL, 0.3)
	check(absf(mat.get_surface_plant_share_at(Vector3(-2, 0, 0)) - 0.3) < 0.01, "gravel share set to 0.3")
	# Through the world contract, as the plant fields read it.
	var g: WorldGround = WorldContracts.get_ground()
	check(absf(g.plant_share_at(Vector3(-9, 0, 0))) < 0.01, "WorldGround.plant_share_at on the road")
	check(g.surface_class_at(Vector3(-9, 0, 0)) == CODE_ROAD, "WorldGround.surface_class_at on the road")
	var c: Color = g.albedo_at(Vector3(-9, 0, 0))
	print("INFO asphalt albedo through WorldGround: %s" % [c])
	check(absf(c.r - 0.12) < 0.04, "asphalt albedo from the default (aged asphalt 0.12 linear)")
	# Item 4: the markings.
	check(mat.get_marking_coverage_at(Vector3(-9.0, 0, -30.5)) > 0.5, "inside a dash")
	check(mat.get_marking_coverage_at(Vector3(-9.0, 0, -26.0)) < 0.5, "in a gap")
	check(mat.get_marking_coverage_at(Vector3(-9.07, 0, -30.5)) < 0.5, "past the dash's edge (5 cm half width)")
	check(mat.get_marking_coverage_at(Vector3(-4.6, 0, 0)) > 0.5 and mat.get_marking_coverage_at(Vector3(-4.6, 0, 33)) < 0.5, "edge line, and its square end")
	var stray := 0
	for k in 200:
		var z := -30.0 + k * 0.3
		for x in [-4.2, -4.18, -4.0, -5.0, -5.02, -9.3, -8.7]:
			stray += 1 if mat.get_marking_coverage_at(Vector3(x, 0, z)) > 0.5 else 0
	check(stray == 0, "no paint past the strokes (%d stray points)" % stray)
	var gap := 0
	var lines := 0
	for k in 100:
		var z := -30.0 + k * 0.6
		gap += 1 if mat.get_marking_coverage_at(Vector3(-20.0, 0, z)) > 0.5 else 0
		lines += 1 if mat.get_marking_coverage_at(Vector3(-20.1, 0, z)) > 0.5 and mat.get_marking_coverage_at(Vector3(-19.9, 0, z)) > 0.5 else 0
	check(gap == 0 and lines == 100, "double line: both lines drawn (%d of 100), the gap between them clear (%d painted)" % [lines, gap])
	var pc: Color = g.albedo_at(Vector3(-4.6, 0, 0))
	check(absf(pc.r - 0.41) < 0.02, "paint albedo through WorldGround: %.3f" % pc.r)
	# Item 2: known plants.
	await get_tree().physics_frame
	await get_tree().physics_frame
	data_map.bake()
	field.populate()
	var placed := _placed()
	var known := [Vector3(-9, 0, -10), Vector3(-20, 0, 8), Vector3(12, 0, 3)]
	for k in known:
		var hit := false
		for p in placed:
			if Vector2(p.x - k.x, p.z - k.z).length() < 0.05:
				hit = true
		check(hit, "surveyed plant at %s placed" % [k])
	var short_hit := false
	for p in placed:
		if Vector2(p.x - 20.0, p.z + 15.0).length() < 0.05:
			short_hit = true
	check(not short_hit, "plant under min_height left out")
	var on_road := 0
	var near_known := 0
	for p in placed:
		var is_known := false
		for k in known:
			if Vector2(p.x - k.x, p.z - k.z).length() < 0.05:
				is_known = true
		if is_known:
			continue
		if p.x < -4.0:
			on_road += 1
		for k in known:
			if Vector2(p.x - k.x, p.z - k.z).length() < 2.0:
				near_known += 1
	check(on_road == 0, "no generated plants on asphalt or paving (%d)" % on_road)
	check(near_known == 0, "generated plants keep clear of surveyed ones (%d within 2 m)" % near_known)
	var generated := placed.size() - known.size()
	check(generated > 10, "generated plants on the grass: %d" % generated)
	# Scale from the measured height: the nearest form, scaled to it.
	var inst: Array = field.get_instances_near(0, Vector3(12, 0, 3), 0.5)
	if inst.size() > 0:
		print("INFO instance near the 12 m plant: %s" % [inst[0]])
	check(inst.size() > 0 and absf((inst[0].transform as Transform3D).basis.y.length() - 1.0) < 1e-3, "12 m plant: the 12 m form at scale 1")
	inst = field.get_instances_near(0, Vector3(-9, 0, -10), 0.5)
	check(inst.size() > 0 and absf((inst[0].transform as Transform3D).basis.y.length() - 10.0 / 12.0) < 1e-3, "10 m plant: the nearer 12 m form (by log height) scaled to 10 m")
	# A complete survey: no generated crowned plants inside its area.
	survey.complete = true
	survey.area = Rect2(-SIZE * 0.5, -SIZE * 0.5, SIZE, SIZE)
	field.populate()
	placed = _placed()
	check(placed.size() == known.size(), "complete survey: only the surveyed plants (%d)" % placed.size())

func _shots(out: String, place := true) -> void:
	var spp := int(kv.get("pt-spp", "64"))
	if field and place:
		await get_tree().physics_frame
		await get_tree().physics_frame
		data_map.bake()
		field.populate()
	for mode in ["raster", "pt"]:
		env.pathtracing_enabled = mode == "pt"
		env.pathtracing_samples_per_pixel = spp if mode == "pt" else 1
		ProjectSettings.settings_changed.emit()
		var mask := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
		var n := 0
		var start := Time.get_ticks_msec()
		while n < 2 or ((int(RenderingServer.get_rendering_not_ready_reasons()) & mask) != 0 and Time.get_ticks_msec() - start < 900000):
			await RenderingServer.frame_post_draw
			n += 1
		for f in (4 if mode == "pt" else 24):
			await get_tree().process_frame
		await RenderingServer.frame_post_draw
		var path: String = out.get_basename() + "_" + mode + ".png"
		get_viewport().get_texture().get_image().save_png(path)
		print("SURVEY_TERRAIN saved ", path)

# Item 3. A 129 x 129 grid at 1 m, 2 m high for z < 0 and 0 past it, as a surveyed grid has a quay: smeared over the
# cell it falls in. The quay's line runs at z = 0.3 (inside a cell), top 2 m on the -z side, bottom 0. A kerb runs
# obliquely across the low ground, 15 cm high on its positive side (left of its direction, seen with +z down).
const QUAY_Z := 0.3
func _lines() -> void:
	var land := Landscape3D.new()
	var img := Image.create(129, 129, false, Image.FORMAT_RF)
	for j in 129:
		for i in 129:
			var z := -64.0 + j
			img.set_pixel(i, j, Color(2.0 if z < QUAY_Z - 0.5 else (0.0 if z > QUAY_Z + 0.5 else 1.0), 0, 0))
	land.height_image = img
	land.origin = Vector2(-64, -64)
	land.spacing = 1.0
	land.chunk_quads = 32
	land.auto_rebuild = false
	if not kv.has("no-lines"):
		var quay := TerrainBreakline.new()
		quay.add_point(Vector2(60, QUAY_Z), 2.0, 0.0) # running towards -x: top on -z
		quay.add_point(Vector2(-60, QUAY_Z), 2.0, 0.0)
		var kerb := TerrainBreakline.new()
		kerb.add_point(Vector2(-30, 20), 0.15, 0.0) # towards +x and +z: top on the +z side of it
		kerb.add_point(Vector2(30, 41), 0.15, 0.0)
		var km := StandardMaterial3D.new()
		km.albedo_color = Color(0.53, 0.513, 0.497) # paving's default
		kerb.material = km
		land.breaklines = [quay, kerb]
	var tm := TerrainMaterial3D.new()
	land.material = tm
	add_child(land)
	cam = Camera3D.new()
	cam.fov = 60.0
	add_child(cam)
	cam.position = Vector3(6.0, 3.2, 9.0)
	cam.look_at(Vector3(0.0, 1.0, 0.0))
	cam.make_current()
	land.camera = land.get_path_to(cam)
	land.rebuild()
	for f in 6:
		await get_tree().process_frame
	if kv.has("test"):
		await _lines_test(land)
		await _bends_test()
		print("SURVEY_TERRAIN_LINES %s (%d failed)" % ["PASS" if fails == 0 else "FAIL", fails])
	elif kv.has("out"):
		await _shots(String(kv["out"]))

func _ray(from: Vector3) -> Dictionary:
	var q := PhysicsRayQueryParameters3D.create(from, from - Vector3(0, 10, 0))
	return get_world_3d().direct_space_state.intersect_ray(q)

func _lines_test(land: Landscape3D) -> void:
	check(land.get_breakline_segment_count() == 6, "six segments (two lines, each with a taper step at both ends): %d" % land.get_breakline_segment_count())
	# Either side of the quay, 5 cm from it and a grid step away.
	for d in [0.05, 0.5, 0.95]:
		var hi := land.get_height(Vector3(10.37, 0, QUAY_Z - d))
		var lo := land.get_height(Vector3(10.37, 0, QUAY_Z + d))
		check(absf(hi - 2.0) < 0.01, "quay top %.2f m in: %.3f" % [d, hi])
		check(absf(lo) < 0.01, "quay foot %.2f m out: %.3f" % [d, lo])
	# The kerb at its middle: 5 cm either side across it.
	var a := Vector2(-30, 20)
	var b := Vector2(30, 41)
	var m := (a + b) * 0.5
	var nrm := Vector2(-(b - a).y, (b - a).x).normalized() # the top side (positive cross)
	var kt := land.get_height(Vector3(m.x + nrm.x * 0.05, 0, m.y + nrm.y * 0.05))
	var kb := land.get_height(Vector3(m.x - nrm.x * 0.05, 0, m.y - nrm.y * 0.05))
	check(absf(kt - 0.15) < 0.005 and absf(kb) < 0.005, "kerb top %.3f, foot %.3f" % [kt, kb])
	# Away from the lines the grid is as it was.
	check(absf(land.get_height(Vector3(10, 0, -20)) - 2.0) < 1e-4 and absf(land.get_height(Vector3(-40, 0, 10))) < 1e-4, "ground away from the lines unchanged")
	# The wall drawn: some instance has a mesh with a surface whose normals are horizontal.
	var stats: Dictionary = land.get_stats()
	print("INFO stats: triangles %s" % [stats.get("triangles", "?")])
	# Collision: rays down either side of the quay, close in.
	for f in 4:
		await get_tree().physics_frame
	var r_top := _ray(Vector3(10.37, 5, QUAY_Z - 0.05))
	var r_bot := _ray(Vector3(10.37, 5, QUAY_Z + 0.05))
	check(not r_top.is_empty() and absf(r_top.position.y - 2.0) < 0.01, "collision on the quay top: %s" % [r_top.get("position", "none")])
	check(not r_bot.is_empty() and absf(r_bot.position.y) < 0.01, "collision at the quay foot: %s" % [r_bot.get("position", "none")])
	# A horizontal ray at 1 m from the water side hits the wall at the line.
	var q := PhysicsRayQueryParameters3D.create(Vector3(10.37, 1.0, 5.0), Vector3(10.37, 1.0, -5.0))
	var r_wall := get_world_3d().direct_space_state.intersect_ray(q)
	check(not r_wall.is_empty() and absf(r_wall.position.z - QUAY_Z) < 0.01, "collision wall at the line: %s" % [r_wall.get("position", "none")])

# A wall with sharp bends (a retaining wall round terraces, a natural rock step): every metre of it is there, right up
# to each corner, and the ground beside each corner is on its own side.
func _bends_test() -> void:
	const N := 65
	const AT := Vector2(200.0, 0.0) # clear of the other ground
	var pts := PackedVector2Array([Vector2(-22.3, 1.2), Vector2(-15.1, 1.4), Vector2(-13.2, 7.6), Vector2(-9.7, -5.3), Vector2(-6.4, 6.2),
			Vector2(-1.3, 6.4), Vector2(-1.1, -3.7), Vector2(4.6, -3.9), Vector2(5.3, -1.8), Vector2(6.9, -3.6), Vector2(8.2, -1.9),
			Vector2(9.7, -4.4), Vector2(11.5, 1.5), Vector2(13.5, 3.5), Vector2(15.5, 1.5), Vector2(17.5, -0.5), # along the cells' diagonals
			Vector2(22.7, 1.9)])
	var bl := TerrainBreakline.new()
	for p in pts:
		bl.add_point(p, 2.0, 0.0)
	# The ground as a 1 m survey has it: high on the line's top side.
	var above := PackedVector2Array([Vector2(60, 1.9), Vector2(60, 60), Vector2(-60, 60), Vector2(-60, 1.2)])
	above = pts + above
	var img := Image.create(N, N, false, Image.FORMAT_RF)
	for j in N:
		for i in N:
			img.set_pixel(i, j, Color(2.0 if Geometry2D.is_point_in_polygon(Vector2(i - 32, j - 32), above) else 0.0, 0, 0))
	var land := Landscape3D.new()
	land.height_image = img
	land.origin = Vector2(-32, -32)
	land.spacing = 1.0
	land.chunk_quads = 32
	land.auto_rebuild = false
	land.breaklines = [bl]
	land.position = Vector3(AT.x, 0, AT.y)
	add_child(land)
	cam.position = Vector3(AT.x, 12.0, AT.y + 1.0) # the collision is built round the camera
	land.camera = land.get_path_to(cam)
	land.rebuild()
	for f in 60:
		await get_tree().physics_frame
	var space := get_world_3d().direct_space_state
	var holes := 0
	var wrong := 0
	var rays := 0
	for k in range(1, pts.size() - 2): # the first and last segments taper to nothing at the line's ends
		var a := pts[k]
		var b := pts[k + 1]
		var d := (b - a).normalized()
		var up := Vector2(-d.y, d.x) # the top side
		var s := 0.06
		while s < a.distance_to(b) - 0.05:
			var p := AT + a + d * s
			var lo := p - up * 0.02
			var hi := p + up * 0.02
			rays += 1
			var hit := space.intersect_ray(PhysicsRayQueryParameters3D.create(Vector3(lo.x, 1.0, lo.y), Vector3(hi.x, 1.0, hi.y)))
			if hit.is_empty():
				holes += 1
			if absf(land.get_height(Vector3(hi.x, 0, hi.y)) - 2.0) > 0.01 or absf(land.get_height(Vector3(lo.x, 0, lo.y))) > 0.01:
				wrong += 1
			s += 0.1
	check(rays > 500 and holes == 0, "bends: %d of %d rays go through the wall" % [holes, rays])
	check(wrong == 0, "bends: ground on the wrong side at %d of %d places" % [wrong, rays])
	land.queue_free()

# The site frame: items 1, 3 and 4 on one Landscape3D (item 2 has no real plant meshes in this bench, so none in frame).
# Across x: an asphalt road (x -10..0) with 10 cm edge lines and a dashed centre line (3 m dashes, 9 m gaps), a 15 cm
# kerb at x = 0 up to a paved walk, a quay wall at x = 6 down 2 m to gravel. Heights as a 1 m survey grid would hold
# them; the breaklines give the sharp edges and the walls.
const SC_KERB_X := 0.0
const SC_QUAY_X := 6.0
const SC_N := 513 # grid points a side, 1 m apart: the walls run past the view's far end
const SC_HALF := 256.0
func _showcase() -> void:
	var land := Landscape3D.new()
	var img := Image.create(SC_N, SC_N, false, Image.FORMAT_RF)
	for j in SC_N:
		for i in SC_N:
			var x := -SC_HALF + i
			img.set_pixel(i, j, Color(0.0 if x < SC_KERB_X else (0.15 if x < SC_QUAY_X else -2.0), 0, 0))
	land.height_image = img
	land.origin = Vector2(-SC_HALF, -SC_HALF)
	land.spacing = 1.0
	land.chunk_quads = 32
	land.auto_rebuild = false
	# The top side is left of a line's direction (positive cross): the kerb runs towards -z (top on +x, the walk),
	# the quay towards +z (top on -x, the walk).
	var kerb := TerrainBreakline.new()
	kerb.add_point(Vector2(SC_KERB_X, SC_HALF - 4), 0.15, 0.0)
	kerb.add_point(Vector2(SC_KERB_X, -SC_HALF + 4), 0.15, 0.0)
	var km := StandardMaterial3D.new()
	km.albedo_color = Color(0.53, 0.513, 0.497) # paving's default
	km.roughness = 0.9
	kerb.material = km
	var quay := TerrainBreakline.new()
	quay.add_point(Vector2(SC_QUAY_X, -SC_HALF + 4), 0.15, -2.0)
	quay.add_point(Vector2(SC_QUAY_X, SC_HALF - 4), 0.15, -2.0)
	land.breaklines = [kerb, quay]
	land.breakline_levels = int(kv.get("bl-levels", "6")) # every level in view, so the wall runs to the horizon
	var tm := TerrainMaterial3D.new()
	var px := SC_N - 1
	var cimg := Image.create(px, px, false, Image.FORMAT_R8)
	for j in px:
		for i in px:
			var x := -SC_HALF + (i + 0.5)
			cimg.set_pixel(i, j, Color8(CODE_ROAD if x < SC_KERB_X and x > -10.0 else (CODE_PAVING if x >= SC_KERB_X and x < SC_QUAY_X else (CODE_GRAVEL if x >= SC_QUAY_X else CODE_GRASS)), 0, 0))
	tm.surface_class_rect = Rect2(-SC_HALF, -SC_HALF, 2.0 * SC_HALF, 2.0 * SC_HALF)
	tm.set_surface_class(CODE_GRASS, TerrainMaterial3D.TARGET_NONE)
	tm.set_surface_class(CODE_ROAD, TerrainMaterial3D.TARGET_ASPHALT)
	tm.set_surface_class(CODE_GRAVEL, TerrainMaterial3D.TARGET_GRAVEL)
	tm.set_surface_class(CODE_PAVING, TerrainMaterial3D.TARGET_PAVING)
	tm.surface_class_map = cimg
	var centre := TerrainMarking.new()
	centre.points = PackedVector2Array([Vector2(-5, -SC_HALF), Vector2(-5, SC_HALF)])
	centre.dash = Vector2(3, 9)
	var e1 := TerrainMarking.new()
	e1.points = PackedVector2Array([Vector2(-0.4, -SC_HALF), Vector2(-0.4, SC_HALF)])
	var e2 := TerrainMarking.new()
	e2.points = PackedVector2Array([Vector2(-9.6, -SC_HALF), Vector2(-9.6, SC_HALF)])
	tm.markings = [centre, e1, e2]
	land.material = tm
	add_child(land)
	cam = Camera3D.new()
	cam.fov = 55.0
	add_child(cam)
	# From the gravel below the quay, looking back up over the wall, the walk and the kerb to the road.
	cam.position = Vector3(16.0, 3.0, 12.0)
	cam.look_at(Vector3(0.0, -0.6, -6.0))
	# Low sun from across the gravel, so the wall's face takes it and the kerb casts a line of shadow.
	for c in get_children():
		if c is DirectionalLight3D:
			c.rotation_degrees = Vector3(-30, 65, 0)
	cam.make_current()
	land.camera = land.get_path_to(cam)
	land.rebuild()
	for f in 6:
		await get_tree().process_frame
	if kv.has("out"):
		await _shots(String(kv["out"]))
